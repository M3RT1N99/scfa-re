// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
#include "scfa/gal/RenderScalePass.h"

#include <algorithm>
#include <iterator>
#include <string>

#include "scfa/core/utils/Logging.h"
#include "scfa/gal/DepthStencilTargetContext.hpp"
#include "scfa/gal/Device.hpp"
#include "scfa/gal/RenderTargetContext.hpp"

namespace scfa::gal
{
  namespace
  {
    // gal render target format 2: B8G8R8A8, the back buffer's format (CD3DDevice's head targets use it too). Depth:
    // format 3 (D24S8).
    constexpr std::uint32_t kColorFormat = 2U;
    constexpr std::uint32_t kDepthFormat = 3U;

    D3DVIEWPORT9 MakeViewport(
      const RenderScaleRect& rect
    )
    {
      D3DVIEWPORT9 viewport{};
      viewport.X = static_cast<DWORD>(std::max(rect.x, 0));
      viewport.Y = static_cast<DWORD>(std::max(rect.y, 0));
      viewport.Width = static_cast<DWORD>(std::max(rect.width, 1));
      viewport.Height = static_cast<DWORD>(std::max(rect.height, 1));
      viewport.MinZ = 0.0f;
      viewport.MaxZ = 1.0f;
      return viewport;
    }
  } // namespace

  RenderScalePass& RenderScalePass::Instance()
  {
    static RenderScalePass instance;
    return instance;
  }

  void RenderScalePass::ReleaseTargets()
  {
    for (HeadTargets& targets : mHeads) {
      targets = {};
    }
  }

  void RenderScalePass::Release()
  {
    ReleaseTargets();
    mUpscale.reset();
    mSharpen.reset();
    mFast.reset();
    mFastTried = false;
    mDevice = nullptr;
    mFailed = false;
    mLoggedRefusal = false;
  }

  bool RenderScalePass::EnsureProgram(
    Device& device
  )
  {
    if (mDevice != &device) {
      Release();
      mDevice = &device;
    }
    if (mUpscale != nullptr && mSharpen != nullptr) {
      return true;
    }
    const std::string source = RenderScaleSource();
    const auto make = [&](const char* const name, const char* const pixelEntry) {
      GpuProgramDesc desc;
      desc.name = name;
      desc.source = source.c_str();
      desc.sourceBytes = source.size();
      desc.vertexEntry = "ScaleVS";
      desc.pixelEntry = pixelEntry;
      desc.sampler = GpuSampler::PointClamp;
      desc.blend = GpuBlend::Opaque;
      desc.colorWriteMask = 0x0FU; // alpha too: the world's glow, which bloom reads from the finished frame
      return device.CreateGpuProgram(desc);
    };
    mUpscale = make("RenderScaleUpscale", "UpscalePS");
    mSharpen = make("RenderScaleSharpen", "SharpenPS");
    if (mUpscale == nullptr || mSharpen == nullptr) {
      mUpscale.reset();
      mSharpen.reset();
      mFailed = true;
      scfa::Warnf("Render scale disabled: its GPU programs did not compile");
      return false;
    }
    return true;
  }

  bool RenderScalePass::PrepareFastScale(
    Device& device
  )
  {
    if (
      (device.GetGpuDrivenFeatures() & kGpuFeatureVertexPulling) == 0U || (mFailed && mDevice == &device) ||
      !EnsureProgram(device)
    ) {
      return false;
    }
    if (!mFastTried) {
      mFastTried = true;
      const std::string source = RenderScaleSource() + kFastScaleSource;
      GpuProgramDesc desc;
      desc.name = "RenderScaleFast";
      desc.source = source.c_str();
      desc.sourceBytes = source.size();
      desc.vertexEntry = "ScaleVS";
      desc.pixelEntry = "FastScalePS";
      desc.sampler = GpuSampler::LinearClamp;
      desc.blend = GpuBlend::Opaque;
      desc.colorWriteMask = 0x0FU; // as above
      mFast = device.CreateGpuProgram(desc);
      if (!mFast) {
        scfa::Warnf("Render scale: no program for Fast scaling, the usual passes stay");
      }
    }
    return mFast != nullptr;
  }

  bool RenderScalePass::Prepare(
    Device& device,
    const std::uint32_t head,
    const std::uint32_t windowWidth,
    const std::uint32_t windowHeight,
    const float factor
  )
  {
    if (head >= std::size(mHeads) || (mFailed && mDevice == &device)) {
      return false;
    }
    if ((device.GetGpuDrivenFeatures() & kGpuFeatureVertexPulling) == 0U) {
      if (!mLoggedRefusal) {
        mLoggedRefusal = true;
        scfa::Warnf(
          "Render scale is not available: this render API has no GPU programs; the world is drawn at full size"
        );
      }
      return false;
    }
    if (!EnsureProgram(device)) {
      return false;
    }
    mHead = head;
    HeadTargets& targets = mHeads[head];
    if (
      targets.color != nullptr && targets.depth != nullptr && targets.windowWidth == windowWidth &&
      targets.windowHeight == windowHeight && targets.width == RenderScaleExtent(windowWidth, factor) &&
      targets.height == RenderScaleExtent(windowHeight, factor)
    ) {
      return true;
    }

    const std::uint32_t width = RenderScaleExtent(windowWidth, factor);
    const std::uint32_t height = RenderScaleExtent(windowHeight, factor);
    // The heads are drawn one after the other, so two of one size take the same pair.
    for (const HeadTargets& other : mHeads) {
      if (
        &other != &targets && other.color != nullptr && other.depth != nullptr && other.width == width &&
        other.height == height
      ) {
        targets.color = other.color;
        targets.depth = other.depth;
        targets.width = width;
        targets.height = height;
        targets.windowWidth = windowWidth;
        targets.windowHeight = windowHeight;
        return true;
      }
    }
    if (targets.failedWidth == width && targets.failedHeight == height) {
      return false; // not tried again every frame
    }
    // Creating a target resets the device's viewport on some backends; the caller sets its own afterwards.
    D3DVIEWPORT9 savedViewport{};
    device.GetViewport(&savedViewport);
    targets.color.reset();
    targets.depth.reset();
    const RenderTargetContext colorContext(width, height, kColorFormat);
    targets.color = device.CreateRenderTarget(&colorContext);
    // Created sampled (field 0x10), like the head's: the passes that read the bound depth (ren_Ao, the lights) still
    // can.
    const DepthStencilTargetContext depthContext(width, height, kDepthFormat, true);
    targets.depth = device.CreateDepthStencilTarget(&depthContext);
    device.SetViewport(&savedViewport);
    if (targets.color == nullptr || targets.depth == nullptr) {
      targets.color.reset();
      targets.depth.reset();
      targets.failedWidth = width;
      targets.failedHeight = height;
      scfa::Warnf("Render scale disabled on display %u: no %ux%u render target", head + 1U, width, height);
      return false;
    }
    targets.width = width;
    targets.height = height;
    targets.windowWidth = windowWidth;
    targets.windowHeight = windowHeight;
    scfa::Logf(
      "Render scale: world drawn at %ux%u for a %ux%u window (%.0f%%)",
      width,
      height,
      windowWidth,
      windowHeight,
      factor * 100.0f
    );
    return true;
  }

  bool RenderScalePass::Resolve(
    Device& device,
    const std::uint32_t head,
    const RenderScaleRect& source,
    const RenderScaleRect& dest,
    const float sharpness,
    const bool fast
  )
  {
    if (head >= std::size(mHeads)) {
      return false;
    }
    HeadTargets& targets = mHeads[head];
    if (
      mFailed || targets.color == nullptr || mUpscale == nullptr || source.width < 1 || source.height < 1 ||
      dest.width < 1 || dest.height < 1
    ) {
      return false;
    }
    const OutputContext* const headContext = device.GetHeadOutputContext(head);
    if (headContext == nullptr || headContext->surface == nullptr) {
      return false;
    }
    const std::shared_ptr<RenderTarget> back = headContext->surface;
    const bool useFast = fast && mFast != nullptr;
    const bool sharpen = !useFast && sharpness > 0.001f;

    OutputContext saved;
    device.GetContext(&saved);
    D3DVIEWPORT9 savedViewport{};
    device.GetViewport(&savedViewport);

    if (sharpen) {
      const std::uint32_t backWidth = back->GetContext()->width_;
      const std::uint32_t backHeight = back->GetContext()->height_;
      if (targets.middle == nullptr || targets.middleWidth != backWidth || targets.middleHeight != backHeight) {
        targets.middle.reset();
        const RenderTargetContext context(backWidth, backHeight, kColorFormat);
        targets.middle = device.CreateRenderTarget(&context);
        targets.middleWidth = backWidth;
        targets.middleHeight = backHeight;
        if (targets.middle == nullptr) {
          scfa::Warnf(
            "Render scale: no %ux%u target for the sharpening pass; drawing without it", backWidth, backHeight
          );
        }
      }
    }

    // Into the back buffer with the depth buffer that is bound with it, though the pass uses none: what is drawn over
    // the world next has both bound, and a phone's GPU would load and store the whole back buffer between the two.
    const std::shared_ptr<DepthStencilTarget> noDepth;
    const std::shared_ptr<DepthStencilTarget>& backDepth = (saved.surface == back) ? saved.depthStencil : noDepth;
    RenderScaleConstants constants = BuildRenderScaleConstants(source, dest, sharpness);
    if (useFast) {
      constants.params[1] = 1.0f / static_cast<float>(targets.width);
      constants.params[2] = 1.0f / static_cast<float>(targets.height);
    }
    const bool twoPasses = sharpen && targets.middle != nullptr;

    const auto draw =
      [&](GpuProgram* const program, const std::shared_ptr<RenderTarget>& output, RenderTarget* const input) {
      const OutputContext target(output, (output == back) ? backDepth : noDepth);
      device.ClearTarget(&target);
      const D3DVIEWPORT9 viewport = MakeViewport(dest);
      device.SetViewport(&viewport);
      GpuDrawCall call;
      call.program = program;
      call.bindings.constants = &constants;
      call.bindings.constantBytes = sizeof(constants);
      call.bindings.targets[0] = input;
      call.vertexCountPerInstance = 3U;
      call.instanceCount = 1U;
      device.DrawGpuProgram(call);
    };

    draw(useFast ? mFast.get() : mUpscale.get(), twoPasses ? targets.middle : back, targets.color.get());
    if (twoPasses) {
      draw(mSharpen.get(), back, targets.middle.get());
    }

    device.ClearTarget(&saved);
    device.SetViewport(&savedViewport);
    ++mResolves;
    return true;
  }
} // namespace scfa::gal
