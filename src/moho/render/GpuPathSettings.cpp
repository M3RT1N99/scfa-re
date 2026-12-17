// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
// Added in our engine implementation (see GpuPathSettings.h).

#include "moho/render/GpuPathSettings.h"

#include "scfa/gal/backends/common/ImageCodec.h"
#include "scfa/gal/backends/common/PipelineMemo.h"
#include "scfa/gal/backends/common/WindowsCursor.h"
#include "scfa/gal/backends/d3d11/EffectSourceD3D11.h"
#include "scfa/gal/Device.hpp"
#include "scfa/gal/effects/EffectRuntime.h"
#include "scfa/gal/effects/RayTracedShadows.h"
#include "scfa/gal/effects/TextureFiltering.h"
#include "scfa/gal/GpuDriven.h"
#include "scfa/gal/PipelineDefer.h"
#include "scfa/gal/PipelineDiskCache.h"
#include "scfa/gal/PipelineList.h"
#include "scfa/gal/PlacedResources.h"
#include "moho/console/CConCommand.h"
#include "moho/render/ProjectileIconRenderer.h"
#include "moho/render/RangeGpuRenderer.h"
#include "moho/render/SelectionBracketGpuRenderer.h"
#include "moho/render/StrategicIconRenderer.h"
#include "moho/render/WorldShapeGpuRenderer.h"

namespace moho
{
  namespace
  {
    /**
     * Added in our engine implementation: `d3d_PipelineCache` switches the on-disk pipeline cache (see
     * scfa/gal/PipelineDiskCache.h).
     */
    TConVar<bool> gTConVar_d3d_PipelineCache(
      "d3d_PipelineCache",
      "Keep Direct3D 12 and Vulkan pipeline states on disk across sessions, so they are not compiled again in the "
      "frame that first draws them (1, the default) or create every one in that frame (0). /nopipelinecache turns it "
      "off at startup.",
      &scfa::gal::gPipelineDiskCache
    );

    /**
     * Added in our engine implementation: `ren_CursorIconCache` (see
     * scfa/gal/backends/common/WindowsCursor.h).
     */
    TConVar<bool> gTConVar_ren_CursorIconCache(
      "ren_CursorIconCache",
      "Direct3D 12 and Vulkan: each mouse cursor image is read from the GPU once and kept (1, the default), or read "
      "again at every cursor change, which waits for the GPU to finish its queued frames (0). Read at each cursor "
      "change.",
      &scfa::gal::gCursorIconCache
    );

    // The Direct3D 12 backend's switches; it is Windows-only (the Linux client, issue #255).
#if SCFA_PLATFORM_WINDOWS

    /** Added in our engine implementation: `d3d_PlacedResources` (see scfa/gal/PlacedResources.h). */
    TConVar<bool> gTConVar_d3d_PlacedResources(
      "d3d_PlacedResources",
      "Direct3D 12: place file textures and static buffers in large heaps created ahead of time (1, the default), "
      "or give each its own committed resource, which costs a driver allocation and a fence wait each (0). Read at "
      "each creation.",
      &scfa::gal::gPlacedResources
    );

    /** Added in our engine implementation: `d3d_SharedBuffers` (see scfa/gal/PlacedResources.h). */
    TConVar<bool> gTConVar_d3d_SharedBuffers(
      "d3d_SharedBuffers",
      "Direct3D 12: small static buffers sit at offsets inside large buffers (1, the default), or each takes at "
      "least 64 KB of a heap (0). Needs d3d_PlacedResources. Read at each creation.",
      &scfa::gal::gSharedBuffers
    );
#endif

    /** Added in our engine implementation: `ren_AsyncPipelines` (see scfa/gal/PipelineDefer.h). */
    TConVar<bool> gTConVar_ren_AsyncPipelines(
      "ren_AsyncPipelines",
      "Direct3D 12 and Vulkan: a pipeline the world's meshes, terrain or decals need for the first time is built on a "
      "worker thread and the draw waits a frame or two for it (1, the default), instead of the frame stalling while "
      "the "
      "driver builds it (0). Read at each draw.",
      &scfa::gal::gAsyncPipelines
    );

    /** Added in our engine implementation: `ren_PipelineSettle` (see scfa/gal/PipelineDefer.h). */
    TConVar<bool> gTConVar_ren_PipelineSettle(
      "ren_PipelineSettle",
      "Direct3D 12 and Vulkan: for two frames after the world's pipelines were all replaced (a live video option "
      "rebuilt the effects, or HDR lighting went on or off), missing pipelines are built in place, up to 250 ms a "
      "frame, and past that 16 build at once (1, the default): a longer frame instead of a black one and units "
      "popping in; 0 lets those draws wait for workers as any other.",
      &scfa::gal::gPipelineSettle
    );

    /** Added in our engine implementation: `ren_PipelineList` (see scfa/gal/PipelineList.h). */
    TConVar<bool> gTConVar_ren_PipelineList(
      "ren_PipelineList",
      "Vulkan: the pipelines a match draws with are built on worker threads while the player is still in the menus, "
      "from the game's list of them and the player's own of what it lacked (1, the default), or each when a draw first "
      "needs it, which leaves the draw out until then (0).",
      &scfa::gal::gPipelineList
    );

    /**
     * Added in our engine implementation: `ren_PipelineMemo` (see
     * scfa/gal/backends/common/PipelineMemo.h).
     */
    TConVar<bool> gTConVar_ren_PipelineMemo(
      "ren_PipelineMemo",
      "Direct3D 12 / Vulkan: a draw finds its pipeline in a small table of recent ones (1, the default), or always "
      "builds "
      "the full key (0). Read at each draw.",
      &scfa::gal::gPipelineMemo
    );

    /**
     * Added in our engine implementation: `ren_UsedTextureTable` (see
     * scfa/gal/backends/common/PipelineMemo.h).
     */
    TConVar<bool> gTConVar_ren_UsedTextureTable(
      "ren_UsedTextureTable",
      "Direct3D 12 / Vulkan: an effect pass keeps its texture table when only bindings its shaders don't read changed "
      "(1, "
      "the default), or rebuilds it on any change (0). Read at each pass.",
      &scfa::gal::gUsedTextureTable
    );

    /**
     * Added in our engine implementation: `ren_VulkanDynamicConstants` (see
     * scfa/gal/backends/common/PipelineMemo.h).
     */
    TConVar<bool> gTConVar_ren_VulkanDynamicConstants(
      "ren_VulkanDynamicConstants",
      "Vulkan: a draw whose shader constants changed binds one set per upload buffer with its constants' offset (1, "
      "the "
      "default), or allocates and writes a new set (0). Read between frames.",
      &scfa::gal::gVulkanDynamicConstants
    );

    /** Added in our engine implementation: `ren_LockedRangeOnly` (see scfa/gal/PlacedResources.h). */
    TConVar<bool> gTConVar_ren_LockedRangeOnly(
      "ren_LockedRangeOnly",
      "Direct3D 12 / Vulkan: a dynamic buffer whose owner reads only what it just wrote copies only those bytes when "
      "it is renamed (1, the default), or copies all of it (0). Read at each unlock.",
      &scfa::gal::gLockedRangeOnly
    );

    /** Changed in our engine implementation: `ren_CopyWrittenOnly` (see scfa/gal/PlacedResources.h). */
    TConVar<bool> gTConVar_ren_CopyWrittenOnly(
      "ren_CopyWrittenOnly",
      "Direct3D 12 / Vulkan: a dynamic buffer drawn reading only what was written since its last discard, such as the "
      "particle instances, copies only those bytes when a new recording needs it (1, the default), or all of it (0).",
      &scfa::gal::gCopyWrittenOnly
    );

    /** Added in our engine implementation: `ren_ReleaseBufferCopies` (see scfa/gal/PlacedResources.h). */
    TConVar<bool> gTConVar_ren_ReleaseBufferCopies(
      "ren_ReleaseBufferCopies",
      "Direct3D 12 / Vulkan: free the CPU copy of a static buffer its owner won't lock again, such as a mesh's (1, the "
      "default), or keep every copy (0). Read when the owner releases it.",
      &scfa::gal::gReleaseBufferCopies
    );

    /** Added in our engine implementation: `ren_VulkanScaledPresent` (see scfa/gal/PlacedResources.h). */
    TConVar<bool> gTConVar_ren_VulkanScaledPresent(
      "ren_VulkanScaledPresent",
      "Vulkan: each head draws into an image of its own that is copied into the window's image at present, so a "
      "resized window keeps showing the game (1, the default), or draws straight into the window's images (0), "
      "which stop presenting after a resize. Read when the device makes its head targets.",
      &scfa::gal::gVulkanScaledPresent
    );

    /** Added in our engine implementation: `ren_VulkanPreciseBarriers` (see scfa/gal/PlacedResources.h). */
    TConVar<bool> gTConVar_ren_VulkanPreciseBarriers(
      "ren_VulkanPreciseBarriers",
      "Vulkan: a target switching between being drawn into, sampled and copied waits only for the work that used it "
      "(1, the default), or for all earlier work on the GPU (0). Read at each switch.",
      &scfa::gal::gVulkanPreciseBarriers
    );

    /**
     * Added in our engine implementation: `ren_TextureAnisotropy` (see
     * scfa/gal/effects/TextureFiltering.h).
     */
    TConVar<int> gTConVar_ren_TextureAnisotropy(
      "ren_TextureAnisotropy",
      "Direct3D 11, 12 and Vulkan: anisotropic filtering (2-16) for the tiled textures the effects sample trilinearly "
      "- "
      "terrain layers, unit albedo, normal and specular maps - so ground and hulls seen at a slant stay sharp; 0 keeps "
      "the effects' own filtering. 8 by default. Applies at the next draw of each effect.",
      &scfa::gal::effects::gTextureAnisotropy
    );

    /**
     * Added in our engine implementation: `ren_RayTracedShadows` (see scfa/gal/effects/RayTracedShadows.h,
     * moho/render/RayScene.h).
     */
    TConVar<int> gTConVar_ren_RayTracedShadows(
      "ren_RayTracedShadows",
      "Direct3D 12 and Vulkan with ray tracing (DXR 1.1 / VK_KHR_ray_query): sun shadows of the ground, units and "
      "buildings by a ray towards the sun from every lit point, instead of the shadow map (trees and other "
      "alpha-tested meshes stay in the map). 1 on, 0 off (default, live); -1 at startup keeps the device from "
      "setting ray tracing up at all, as a phone or tablet starts (ren_DeviceClass).",
      &scfa::gal::effects::gRayTracedShadows
    );

    /** Added in our engine implementation: `d3d_UploadIdleMB` (see scfa/gal/PlacedResources.h). */
    TConVar<int> gTConVar_d3d_UploadIdleMB(
      "d3d_UploadIdleMB",
      "Direct3D 12: megabytes of idle upload pages kept for reuse; past it they are given back. Each page is 8 MB of "
      "committed process memory. Read at each retire.",
      &scfa::gal::gUploadIdleMB
    );

    /**
     * Added in our engine implementation: `ren_DdsDirectLoad` (see
     * scfa/gal/backends/common/ImageCodec.h).
     */
    TConVar<bool> gTConVar_ren_DdsDirectLoad(
      "ren_DdsDirectLoad",
      "Direct3D 12 / Vulkan: read DXT1/3/5 DDS textures straight from the file (1, the default) instead of decoding "
      "every texture through D3DX11 on a software device (0), which takes 25-45 ms per 1024x1024 texture.",
      &scfa::gal::imaging::gDdsDirectLoad
    );

    /** Added in our engine implementation: `ren_PrepareDuringLoading` (see REN_PrepareGpuPaths). */
    TConVar<bool> gTConVar_ren_PrepareDuringLoading(
      "ren_PrepareDuringLoading",
      "Build the GPU-driven render paths and the map's sky dome while the loading screen waits for the sim (1, the "
      "default) instead of in the first frame of play that draws them (0), where they took some 120 ms.",
      &moho::ren_PrepareDuringLoading
    );

    /**
     * Added in our engine implementation: `ren_EffectFastScan` (see
     * scfa/gal/backends/d3d11/EffectSourceD3D11.h).
     */
    TConVar<bool> gTConVar_ren_EffectFastScan(
      "ren_EffectFastScan",
      "Read effect source with plain scans (1, the default) or with the std::regex searches they replaced (0), which "
      "took about half of the time from process start to the lobby; same result. /fxregex turns it off at startup. "
      "Read when an effect is created.",
      &scfa::gal::d3d11::gEffectFastScan
    );

    /**
     * Added in our engine implementation: `ren_BackgroundShaders` (see
     * EffectProgram::PrepareInBackground).
     */
    TConVar<bool> gTConVar_ren_BackgroundShaders(
      "ren_BackgroundShaders",
      "Direct3D 12 / Vulkan: prepare every shader of an effect on low-priority background threads when the effect is "
      "created, reading the cached ones and compiling the rest into the cache (1, the default), instead of opening the "
      "cache file or compiling in the frame that first draws with a shader (0). Read when an effect is created.",
      &scfa::gal::effects::gBackgroundShaders
    );

    /**
     * Added in our engine implementation: `ren_TextureDecodeCache` (see
     * scfa/gal/backends/common/ImageCodec.h).
     */
    TConVar<bool> gTConVar_ren_TextureDecodeCache(
      "ren_TextureDecodeCache",
      "Direct3D 12 / Vulkan: keep textures that took D3DX11 more than 8 ms to decode (the original game's textures "
      "without mip levels) in the shader cache directory and read them back in later sessions (1, the default), or "
      "decode every time (0).",
      &scfa::gal::imaging::gTextureDecodeCache
    );

    /**
     * Added in our engine implementation: `ren_TextureCacheWarm` (see
     * scfa/gal/backends/common/ImageCodec.h).
     */
    TConVar<bool> gTConVar_ren_TextureCacheWarm(
      "ren_TextureCacheWarm",
      "Direct3D 12 / Vulkan on Windows: open every cached texture once on a background thread when the cache is first "
      "read (1, the default), so the virus scanner's check of each file (5-10 ms) is not paid by the frame that first "
      "draws it (0). Read once.",
      &scfa::gal::imaging::gTextureCacheWarm
    );
  } // namespace

  extern int ren_GpuIcons;
  extern int ren_GpuIconClassify;
  extern int ren_GpuFog;
  extern int ren_GpuSelectBrackets;
  extern int ren_ParticleBatch;
  extern int ren_GpuProjectileIcons;
  extern int ren_GpuShapes;
  extern int ren_GpuRanges;
  extern int ren_GpuText;
  extern int ren_GpuFontCook;

  namespace
  {
    struct GpuPathEntry
    {
      const char* name;
      const int* setting;
      std::uint32_t path;
      std::uint32_t features;
    };

    const GpuPathEntry kGpuPaths[] = {
      {"ren_GpuIcons", &ren_GpuIcons, scfa::gal::kGpuPathStrategicIcons, scfa::gal::kGpuFeatureVertexPulling},
      {"ren_GpuIconClassify",
       &ren_GpuIconClassify,
       scfa::gal::kGpuPathIconClassify,
       scfa::gal::kGpuFeatureVertexPulling | scfa::gal::kGpuFeatureCompute | scfa::gal::kGpuFeatureIndirectDraw},
      {"ren_GpuFog", &ren_GpuFog, scfa::gal::kGpuPathFogOfWar, scfa::gal::kGpuFeatureVertexPulling},
      {"ren_GpuSelectBrackets",
       &ren_GpuSelectBrackets,
       scfa::gal::kGpuPathSelectBrackets,
       scfa::gal::kGpuFeatureVertexPulling},
      {"ren_ParticleBatch", &ren_ParticleBatch, scfa::gal::kGpuPathParticleBatch, scfa::gal::kGpuFeatureBufferCopy},
      {"ren_GpuProjectileIcons",
       &ren_GpuProjectileIcons,
       scfa::gal::kGpuPathProjectileIcons,
       scfa::gal::kGpuFeatureVertexPulling},
      {"ren_GpuShapes", &ren_GpuShapes, scfa::gal::kGpuPathWorldShapes, scfa::gal::kGpuFeatureVertexPulling},
      {"ren_GpuRanges", &ren_GpuRanges, scfa::gal::kGpuPathRanges, scfa::gal::kGpuFeatureVertexPulling},
      {"ren_GpuText", &ren_GpuText, scfa::gal::kGpuPathMsdfText, scfa::gal::kGpuFeatureVertexPulling},
      {"ren_GpuFontCook",
       &ren_GpuFontCook,
       scfa::gal::kGpuPathMsdfCook,
       scfa::gal::kGpuFeatureVertexPulling | scfa::gal::kGpuFeatureCompute},
    };
  } // namespace

  bool GpuPathEnabled(
    const int setting,
    const std::uint32_t path,
    const std::uint32_t requiredFeatures
  )
  {
    if (setting == 0) {
      return false;
    }
    const scfa::gal::Device* const device = scfa::gal::Device::GetInstance();
    if (device == nullptr || (device->GetGpuDrivenFeatures() & requiredFeatures) != requiredFeatures) {
      return false;
    }
    return setting > 0 || (device->GetGpuDrivenVerified() & path) != 0U;
  }

  std::string DescribeGpuPaths()
  {
    std::string text;
    for (const GpuPathEntry& entry : kGpuPaths) {
      const int setting = *entry.setting;
      const bool enabled = GpuPathEnabled(setting, entry.path, entry.features);
      text += text.empty() ? "" : ", ";
      text += entry.name;
      text += setting < 0 ? "=auto:" : setting == 0 ? "=0:" : "=1:";
      text += enabled ? "on" : "off";
    }
    return text;
  }
} // namespace moho

bool moho::ren_PrepareDuringLoading = true;

int moho::REN_PrepareGpuPaths()
{
  // `IsActive` builds a path's program on its first call, as the first frame that draws it would.
  int active = 0;
  active += StrategicIconRenderer::Get().IsActive() ? 1 : 0;
  active += StrategicIconRenderer::Get().IsClassifyActive() ? 1 : 0;
  active += ProjectileIconRenderer::Get().IsActive() ? 1 : 0;
  active += SelectionBracketGpuRenderer::Get().IsActive() ? 1 : 0;
  active += WorldShapeGpuRenderer::Get().IsActive() ? 1 : 0;
  active += RangeGpuRenderer::Get().IsActive() ? 1 : 0;
  active += REN_PrepareGpuVisionCaster() ? 1 : 0;
  return active;
}
