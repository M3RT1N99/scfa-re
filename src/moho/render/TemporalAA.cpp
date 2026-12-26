// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
#include "moho/render/TemporalAA.h"
#include "moho/render/camera/EyeRelative.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>

#include "scfa/core/utils/Logging.h"
#include "scfa/gal/Device.hpp"
#include "scfa/gal/DeviceContext.hpp"
#include "scfa/gal/GpuDriven.h"
#include "scfa/gal/RenderProfiler.h"
#include "scfa/gal/backends/common/RenderScale.h"
#include "moho/console/CConCommand.h"
#include "moho/math/VMatrix4.h"
#include "moho/render/Backdrop.h"
#include "moho/render/BoundDepthSupport.h"
#include "moho/render/DynamicResolution.h"
#include "moho/render/TemporalAAShader.h"

namespace moho
{
  class IWldTerrainRes;
  // Defined in moho/app/WxRuntimeTypes.cpp and WRenViewport.cpp.
  [[nodiscard]] IWldTerrainRes* REN_GetTerrainRes();
  [[nodiscard]] int REN_GetGameTick();

  // Added in our engine implementation (ren_Taa): see TemporalAA.h.
  int ren_Taa = 0;
  float ren_TaaHistory = 0.9f;
  float ren_RenderScale = 1.0f;
  int ren_TaaReject = 1;
  // Added in our engine implementation: the size of the history. See TemporalAAShader.h.
  int ren_TaaPack = 1;
  int ren_TaaTiles = 1;

  namespace
  {
    TConVar<int> gTConVar_ren_TaaPack(
      "ren_TaaPack",
      "ren_Taa: 1 (the default) the last frames are kept at 16 bits a channel, half the graphics memory and half of "
      "what the resolve reads and writes a pixel; 0 four floats a pixel, as before.",
      &ren_TaaPack
    );

    TConVar<int> gTConVar_ren_TaaTiles(
      "ren_TaaTiles",
      "ren_Taa: 1 (the default) the resolve reads the pixels round a group of 8x8 once for the group; 0 every pixel "
      "reads its own neighbours. The same picture; not while the world is drawn smaller than the view.",
      &ren_TaaTiles
    );

    TConVar<int> gTConVar_ren_Taa(
      "ren_Taa",
      "Direct3D 12 and Vulkan: temporal anti-aliasing - each frame the world is drawn a fraction of a pixel apart and "
      "blended with the last frames, so edges, thin lines and far detail stop crawling. Replaces FXAA while on. 1 on, "
      "0 "
      "off (default).",
      &ren_Taa
    );
    TConVar<float> gTConVar_ren_TaaHistory(
      "ren_TaaHistory",
      "ren_Taa: how much of the last frames a pixel keeps, 0 to 0.97 (0.9 the default); more is smoother and softer.",
      &ren_TaaHistory
    );

    TConVar<int> gTConVar_ren_TaaReject(
      "ren_TaaReject",
      "ren_Taa: where the point a pixel shows was at another distance from the camera in the last frame (a unit moved "
      "away from it or onto it), the last frames are not blended in there, so moving units leave no trail. 1 on (the "
      "default), 0 off.",
      &ren_TaaReject
    );

    TConVar<float> gTConVar_ren_RenderScale(
      "ren_RenderScale",
      "The world is drawn at this share of the view's width and height (0.5 to 1; 1 is full size; -1, Default, is "
      "75% but at least 1920x1080 or the full size, where a new profile on most computers starts; 0, Automatic, is the "
      "share that leaves about 1.5 million pixels, full size on a smaller view). With ren_Taa its "
      "pass rebuilds the full view from it and the last frames (temporal upscaling), otherwise it is scaled up. Lower "
      "is faster on a slow graphics card and softer. The interface and strategic icons stay full size.",
      &ren_RenderScale
    );

    struct TaaConstants
    {
      scfa::gal::Matrix inverseViewProjection;
      scfa::gal::Matrix prevViewProjection;
      float viewRect[4];
      float params[4];
      float lowRect[4];
      float jitter[4];
      float viewW[4];
      float eye[4];
    };
    static_assert(sizeof(TaaConstants) == 224, "TaaConstants matches the shader's cbuffer");

    /** The radical inverse of `index` in `base`: the Halton sequence, 0 to 1. */
    [[nodiscard]] float Halton(
      std::uint32_t index,
      const std::uint32_t base
    )
    {
      float fraction = 1.0f;
      float result = 0.0f;
      while (index > 0U) {
        fraction /= static_cast<float>(base);
        result += fraction * static_cast<float>(index % base);
        index /= base;
      }
      return result;
    }

  } // namespace

  TemporalAA& TemporalAA::Get()
  {
    static TemporalAA sTemporalAA;
    return sTemporalAA;
  }

  bool TemporalAA::IsActive()
  {
    if (ren_Taa <= 0) {
      mHistoryValid = false;
      mPending = false;
      return false;
    }
    scfa::gal::Device* const device = scfa::gal::Device::GetInstance();
    if (device == nullptr) {
      return false;
    }
    const bool packed = ren_TaaPack != 0;
    if (device != mDevice || packed != mPacked) {
      mDevice = device;
      mPacked = packed;
      mSupported = false;
      mCompute.reset();
      mTilesCompute.reset();
      mComposite.reset();
      mHistory[0].reset();
      mHistory[1].reset();
      mHistoryDistance[0].reset();
      mHistoryDistance[1].reset();
      mHistoryCapacity = 0U;
      mHistoryValid = false;
      constexpr std::uint32_t kNeeded = scfa::gal::kGpuFeatureVertexPulling | scfa::gal::kGpuFeatureCompute;
      if (BackendReadsBoundDepth(*device) && (device->GetGpuDrivenFeatures() & kNeeded) == kNeeded) {
        const std::string source = std::string(packed ? "#define TAA_PACKED 1\n" : "") + kTemporalAAShaderSource;
        scfa::gal::GpuProgramDesc compute{};
        compute.name = packed ? "TemporalAAPacked" : "TemporalAA";
        compute.source = source.c_str();
        compute.sourceBytes = source.size();
        compute.computeEntry = "TaaCS";
        mCompute = device->CreateGpuProgram(compute);
        const std::string tiles = "#define TAA_TILES 1\n" + source;
        compute.name = packed ? "TemporalAATilesPacked" : "TemporalAATiles";
        compute.source = tiles.c_str();
        compute.sourceBytes = tiles.size();
        mTilesCompute = device->CreateGpuProgram(compute);

        scfa::gal::GpuProgramDesc composite{};
        composite.name = packed ? "TemporalAACompositePacked" : "TemporalAAComposite";
        composite.source = source.c_str();
        composite.sourceBytes = source.size();
        composite.vertexEntry = "TaaCompositeVS";
        composite.pixelEntry = "TaaCompositePS";
        composite.blend = scfa::gal::GpuBlend::Opaque;
        composite.colorWriteMask = 0x0FU; // alpha is the glow amount
        composite.depthTest = false;
        composite.depthWrite = false;
        composite.cullBackFaces = false;
        mComposite = device->CreateGpuProgram(composite);
      }
      mSupported = mCompute != nullptr && mComposite != nullptr;
      if (mSupported) {
        scfa::Logf("TAA: on this renderer (ren_Taa)");
      }
    }
    return mSupported;
  }

  GeomCamera3* TemporalAA::Jitter(
    const GeomCamera3& camera,
    const bool allowScale,
    const int windowWidth,
    const int windowHeight
  )
  {
    // The history is another picture after a map change, a replay going back, another camera, or a camera jump
    // (the eye moved more than a tenth of its height in one frame: a minimap click, a jump to a unit).
    const void* const map = REN_GetTerrainRes();
    const int tick = REN_GetGameTick();
    const float eye[3] = {camera.inverseView.r[3].x, camera.inverseView.r[3].y, camera.inverseView.r[3].z};
    const float dx = eye[0] - mHistoryEye[0];
    const float dy = eye[1] - mHistoryEye[1];
    const float dz = eye[2] - mHistoryEye[2];
    const float jump = 0.1f * std::max(std::abs(eye[1]), 10.0f);
    if (
      &camera != mHistoryCamera || map != mHistoryMap || tick < mHistoryTick ||
      dx * dx + dy * dy + dz * dz > jump * jump
    ) {
      mHistoryValid = false;
    }
    mHistoryCamera = &camera;
    mHistoryMap = map;
    mHistoryTick = tick;
    std::copy(eye, eye + 3, mHistoryEye);

    mJittered = camera;
    const float fullWidth = std::max(camera.viewport.r[3].z, 1.0f);
    const float fullHeight = std::max(camera.viewport.r[3].w, 1.0f);
    // Without the post passes or the history buffers the resolve can't run: an offset nothing takes back would
    // shake the picture by a fraction of a pixel every frame, so the world is drawn as it is.
    if (!allowScale || !EnsureHistory(static_cast<int>(fullWidth), static_cast<int>(fullHeight))) {
      mPending = false;
      mHistoryValid = false;
      return &mJittered;
    }
    // ren_RenderScale: the world is drawn into the top-left share of the view; the resolve rebuilds the rest (only
    // with the history for the full view, so a resolve that couldn't run never leaves the world in a corner).
    // or ren_BackdropScale; with ren_RenderScaleFps, the share that holds that frame rate, up to this one
    mScale = REN_DynamicRenderScale(
      scfa::gal::RenderScaleWithin(
        REN_RequestedRenderScale(fullWidth, fullHeight, windowWidth, windowHeight),
        REN_PictureShare(windowWidth, windowHeight)
      )
    );
    // Default promises a size (REN_DefaultPictureText), so it is rounded up as there; the other shares round down.
    const auto side = [this](const float full) {
      return ren_RenderScale < 0.0f
        ? static_cast<float>(scfa::gal::RenderScaleExtent(static_cast<std::uint32_t>(full), mScale))
        : std::max(std::floor(full * mScale), 1.0f);
    };
    const float width = side(fullWidth);
    const float height = side(fullHeight);
    // 8 offsets of the Halton (2, 3) sequence, within the pixel; in clip space x grows right and y up.
    const std::uint32_t step = (mFrame++ % 8U) + 1U;
    mJitterPixels[0] = Halton(step, 2U) - 0.5f;
    mJitterPixels[1] = Halton(step, 3U) - 0.5f;
    const float jitterX = mJitterPixels[0] * 2.0f / width;
    const float jitterY = -mJitterPixels[1] * 2.0f / height;
    // Row vectors: clip.x += jitter * clip.w, for perspective (w from z, row 2) and orthographic (w = 1, row 3).
    scfa::gal::Matrix projection = camera.projection;
    projection.r[2].x += jitterX * projection.r[2].w;
    projection.r[3].x += jitterX * projection.r[3].w;
    projection.r[2].y += jitterY * projection.r[2].w;
    projection.r[3].y += jitterY * projection.r[3].w;
    mJittered.SetProjection(projection);
    // SetProjection rebuilds the viewport rows without the LOD scale; the rest of the camera stays the view's.
    mJittered.viewport = camera.viewport;
    mJittered.lodScale = camera.lodScale;
    if (width < fullWidth || height < fullHeight) {
      // A smaller viewport, as a split view has: the passes size themselves from it (WRenViewport's local screen,
      // the terrain's water mapping). The per-pixel rows (r[0..2]) stay the full view's, so markers sized in pixels
      // (selection brackets, footprints) come out their size on screen once the picture is scaled up.
      mJittered.viewport.r[3].z = width;
      mJittered.viewport.r[3].w = height;
    }
    mLowWidth = static_cast<int>(width);
    mLowHeight = static_cast<int>(height);
    mFullRect[0] = static_cast<int>(camera.viewport.r[3].x);
    mFullRect[1] = static_cast<int>(camera.viewport.r[3].y);
    mFullRect[2] = static_cast<int>(fullWidth);
    mFullRect[3] = static_cast<int>(fullHeight);
    mViewProjection = camera.viewProjection;
    mInverseViewProjection = EyeRelativeInverseViewProjection(camera);
    mEye[0] = camera.inverseView.r[3].x;
    mEye[1] = camera.inverseView.r[3].y;
    mEye[2] = camera.inverseView.r[3].z;
    mPending = true;
    return &mJittered;
  }

  bool TemporalAA::EnsureHistory(
    const int width,
    const int height
  )
  {
    if (!mSupported || width < 8 || height < 8) {
      return false;
    }
    const std::uint32_t needed = static_cast<std::uint32_t>(width) * static_cast<std::uint32_t>(height);
    const auto allMade = [this] {
      return mHistory[0] != nullptr && mHistory[1] != nullptr && mHistoryDistance[0] != nullptr &&
        mHistoryDistance[1] != nullptr;
    };
    if (allMade() && needed <= mHistoryCapacity) {
      return true;
    }
    for (int index = 0; index < 2; ++index) {
      scfa::gal::GpuBufferDesc desc{};
      desc.name = "TemporalAAHistory";
      desc.stride = mPacked ? 2U * sizeof(std::uint32_t) : 4U * sizeof(float);
      desc.capacity = needed;
      desc.shaderWrite = true;
      mHistory[index] = mDevice->CreateGpuBuffer(desc);
      desc.name = "TemporalAAHistoryDistance";
      desc.stride = sizeof(float);
      mHistoryDistance[index] = mDevice->CreateGpuBuffer(desc);
    }
    mHistoryCapacity = allMade() ? needed : 0U;
    mHistoryValid = false;
    return mHistoryCapacity != 0U;
  }

  bool TemporalAA::Resolve(
    scfa::gal::RenderTarget& copy,
    const int x,
    const int y,
    const int width,
    const int height,
    const bool composite
  )
  {
    if (!mPending) {
      return false;
    }
    mPending = false;
    if (!mSupported || width < 8 || height < 8) {
      mHistoryValid = false;
      return false;
    }
    if (!EnsureHistory(width, height)) {
      return false;
    }
    if (width != mHistoryWidth || height != mHistoryHeight) {
      mHistoryWidth = width;
      mHistoryHeight = height;
      mHistoryValid = false;
    }

    TaaConstants constants{};
    // The unmoved camera: a still point lands on the same pixel centre as last frame, so the history isn't
    // resampled (and blurred) every frame by the offset.
    constants.inverseViewProjection = mInverseViewProjection;
    constants.prevViewProjection = mPrevViewProjection;
    constants.eye[0] = mEye[0];
    constants.eye[1] = mEye[1];
    constants.eye[2] = mEye[2];
    constants.viewRect[0] = static_cast<float>(x);
    constants.viewRect[1] = static_cast<float>(y);
    constants.viewRect[2] = static_cast<float>(width);
    constants.viewRect[3] = static_cast<float>(height);
    constants.params[0] = std::clamp(ren_TaaHistory, 0.0f, 0.97f);
    constants.params[1] = mHistoryValid ? 1.0f : 0.0f;
    const bool upscaled = mLowWidth < width || mLowHeight < height;
    constants.params[2] = upscaled ? 1.0f : 0.0f;
    constants.lowRect[0] = static_cast<float>(x);
    constants.lowRect[1] = static_cast<float>(y);
    constants.lowRect[2] = static_cast<float>(std::min(mLowWidth, width));
    constants.lowRect[3] = static_cast<float>(std::min(mLowHeight, height));
    constants.jitter[0] = mJitterPixels[0];
    constants.jitter[1] = mJitterPixels[1];
    constants.jitter[2] = (ren_TaaReject > 0) ? 1.0f : 0.0f;
    // Row vectors: clip w = x * m[0].w + y * m[1].w + z * m[2].w + m[3].w.
    constants.viewW[0] = mViewProjection.r[0].w;
    constants.viewW[1] = mViewProjection.r[1].w;
    constants.viewW[2] = mViewProjection.r[2].w;
    constants.viewW[3] = mViewProjection.r[3].w;

    const int read = mCurrent;
    const int write = 1 - mCurrent;
    scfa::gal::GpuDispatch dispatch{};
    dispatch.program = (ren_TaaTiles != 0 && !upscaled && mTilesCompute != nullptr ? mTilesCompute : mCompute).get();
    dispatch.bindings.constants = &constants;
    dispatch.bindings.constantBytes = sizeof(constants);
    dispatch.bindings.readBuffers[0] = mHistory[read].get();
    dispatch.bindings.readBuffers[1] = mHistoryDistance[read].get();
    dispatch.bindings.writeBuffers[0] = mHistory[write].get();
    dispatch.bindings.writeBuffers[1] = mHistoryDistance[write].get();
    dispatch.bindings.targets[0] = &copy;
    dispatch.bindings.readBoundDepth = true;
    dispatch.groupsX = (static_cast<std::uint32_t>(width) + 7U) / 8U;
    dispatch.groupsY = (static_cast<std::uint32_t>(height) + 7U) / 8U;
    {
      const scfa::gal::RenderProfileScope profile("TaaBlend");
      mDevice->DispatchGpuProgram(dispatch);
    }

    mCurrent = write;
    mHistoryValid = true;
    mPrevViewProjection = mViewProjection;
    if (composite) {
      DrawResult(x, y, width, height);
    }
    return true;
  }

  void TemporalAA::DrawResult(
    const int x,
    const int y,
    const int width,
    const int height
  )
  {
    const scfa::gal::RenderProfileScope profile("TaaCopy");
    TaaConstants constants{};
    constants.viewRect[0] = static_cast<float>(x);
    constants.viewRect[1] = static_cast<float>(y);
    constants.viewRect[2] = static_cast<float>(width);
    constants.viewRect[3] = static_cast<float>(height);
    scfa::gal::GpuDrawCall draw{};
    draw.program = mComposite.get();
    draw.bindings.constants = &constants;
    draw.bindings.constantBytes = sizeof(constants);
    draw.bindings.readBuffers[0] = mHistory[mCurrent].get();
    draw.vertexCountPerInstance = 3U;
    draw.instanceCount = 1U;
    mDevice->DrawGpuProgram(draw);
  }
} // namespace moho
