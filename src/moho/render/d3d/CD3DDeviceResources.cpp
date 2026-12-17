// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
#include "CD3DDeviceResources.h"

#include <Windows.h>

#include <cstring>
#include <string.h>
#include <stdexcept>
#include <string>
#include <typeinfo>

#include "scfa/core/containers/String.h"
#include "scfa/core/reflection/Reflection.h"
#include "scfa/core/utils/SharedPtrUtils.h"
#include "scfa/core/utils/Global.h"
#include "scfa/core/utils/Logging.h"
// The Direct3D 9 backend is Windows-only (the Linux client, issue #255).
#if SCFA_PLATFORM_WINDOWS
#include "scfa/gal/backends/d3d9/DeviceD3D9.hpp"
#endif
#include "scfa/gal/Effect.hpp"
#include "scfa/gal/PipelineList.h"
#include "scfa/gal/RenderTarget.hpp"
#include "scfa/gal/VertexFormat.hpp"
#include "scfa/gal/Device.hpp"
// The Direct3D 9 backend is Windows-only (the Linux client, issue #255).
#if SCFA_PLATFORM_WINDOWS
#include "scfa/gal/backends/d3d9/TextureD3D9.hpp"
#include "scfa/gal/backends/d3d9/VertexFormatD3D9.hpp"
#endif
#include "moho/misc/FileWaitHandleSet.h"
#include "moho/misc/StartupHelpers.h"
#include "moho/render/ID3DRenderTarget.h"
#include "moho/render/d3d/CD3DDevice.h"
#include "moho/render/d3d/CD3DEffectTechnique.h"
#include "moho/render/d3d/CD3DTextureResourceFactory.h"
#include "moho/render/d3d/RD3DTextureResource.h"
#include "moho/resource/CResourceWatcher.h"
#include "moho/resource/ResourceManager.h"
#include "moho/resource/ResourceReflectionHelpers.h"
#include "moho/serialization/PrefetchHandleBase.h"

namespace moho
{
  namespace
  {
    constexpr const char* kTextureWatchPattern = "*.dds;*.tga;*.bmp;*.jpg;*.png;*.fx";
    constexpr const char* kFallbackTexturePath = "/textures/engine/b_fails_to_load.dds";
    constexpr const char* kEffectsDirectory = "/effects";
    constexpr const char* kEffectsPattern = "*.fx";
    constexpr std::uint32_t kIndexContextTypeStatic = 1u;
    constexpr std::uint32_t kTextureFormatRenderTarget = 2u;
    constexpr std::uint32_t kTextureUsageRenderTargetCopy = 3u;
    constexpr int kDiskActionAdded = 1;
    constexpr int kDiskActionModified = 3;
    constexpr int kDiskActionRenamedNewName = 5;

    void EnsureTextureTypeRegistered()
    {
      (void)resource_reflection::ResolveRD3DTextureResourceType();
    }

    CD3DTextureResourceFactory* GetTextureFactory()
    {
      return &gTextureResourceFactory;
    }

    /**
     * Returns true when one effect's source file path equals the requested path.
     */
    [[nodiscard]] bool EffectFilePathMatches(
      const CD3DEffect* const effect,
      const fa::string& path
    )
    {
      return effect != nullptr && effect->mFile == path;
    }

    /**
     * Loads one `RD3DTextureResource` handle for a path through the active
     * texture factory lane.
     */
    /**
     * Resolves one texture resource by path through the resource manager, caching the `RD3DTextureResource` RType on
     * first use.
     */
    CD3DDeviceResources::TextureResourceHandle& GetD3DTextureResourceFromPath(
      CD3DDeviceResources::TextureResourceHandle& outTexture,
      const char* const path,
      CResourceWatcher* const resourceWatcher
    )
    {
      scfa::RType* const resourceType = resource_reflection::ResolveRD3DTextureResourceType();
      outTexture = std::static_pointer_cast<RD3DTextureResource>(
        RES_GetResource(path != nullptr ? path : "", resourceWatcher, resourceType)
      );
      return outTexture;
    }

    /** Loads one texture resource straight from the factory, bypassing the resource manager. Only `Func7` does this. */
    CD3DDeviceResources::TextureResourceHandle& LoadD3DTextureResourceFromFactory(
      CD3DDeviceResources::TextureResourceHandle& outTexture,
      const char* const path,
      CD3DTextureResourceFactory* const textureFactory
    )
    {
      outTexture.reset();
      if (textureFactory != nullptr) {
        outTexture = textureFactory->LoadImpl(path);
      }
      return outTexture;
    }

    /**
     * Resolves one texture prefetch payload by path and throws when the payload
     * cannot be resolved.
     */
    CD3DDeviceResources::PrefetchDataHandle& RES_LoadPrefetchData(
      CD3DDeviceResources::PrefetchDataHandle& outPrefetchData,
      const char* const path
    )
    {
      EnsureTextureTypeRegistered();

      const PrefetchHandleBase handle = RES_PrefetchResource(path, RD3DTextureResource::sType);
      if (!handle.mPtr) {
        const fa::string errorText = scfa::STR_Printf("Prefetch could not locate file %s", path != nullptr ? path : "");
        throw std::runtime_error(errorText.c_str());
      }

      outPrefetchData = handle.mPtr;
      return outPrefetchData;
    }

    /**
     * Scans one contiguous `CD3DEffect*` iterator range and returns the first
     * iterator whose `mFile` path equals the requested path.
     */
    CD3DEffect*** FindEffectPathIteratorCore(
      CD3DEffect*** const outIteratorSlot,
      CD3DEffect** const begin,
      CD3DEffect** const end,
      const fa::string& path
    )
    {
      CD3DEffect** it = begin;
      while (it != end) {
        if (EffectFilePathMatches(*it, path)) {
          break;
        }
        ++it;
      }

      *outIteratorSlot = it;
      return outIteratorSlot;
    }

    /**
     * Materializes one local path-copy lane and forwards to the core effect-path
     * iterator search helper.
     */
    CD3DEffect*** FindEffectPathIterator(
      CD3DEffect*** const outIteratorSlot,
      CD3DEffect** const begin,
      CD3DEffect** const end,
      fa::string path
    )
    {
      fa::string localPath(path);
      return FindEffectPathIteratorCore(outIteratorSlot, begin, end, localPath);
    }

  } // namespace

  /**
   * Initializes D3D resource-owner state, embedded list heads/wrappers, and
   * vertex/effect cache vectors.
   */
  CD3DDeviceResources::CD3DDeviceResources()
    : CDiskWatchListener(kTextureWatchPattern)
    , mMipSkipLevels(0)
    , mDevice(nullptr)
    , mVertexSheet1(nullptr, nullptr, 0, 0, nullptr)
    , mVertexSheet2(nullptr, nullptr, 0, 0, nullptr)
    , mIndexSheet1(nullptr, 0, false)
    , mIndexSheet2(nullptr, 0, false)
    , mRenderTarget()
    , mDepthStencil()
    , mTextureList()
    , mTextureSheet(nullptr, false, 0, 0, 0, false)
    , mVertexFormats()
    , mEffects()
  {}

  /**
   * Releases embedded sheet/target wrappers and clears vector storage.
   */
  CD3DDeviceResources::~CD3DDeviceResources() = default;

  /**
   * Stores one global mip-skip level and reloads all tracked texture resources.
   */
  void CD3DDeviceResources::SetSkipMipLevels(
    const int mipSkipLevels
  )
  {
    mMipSkipLevels = mipSkipLevels;

    for (auto* textureResource : mTextureList.owners_member<RD3DTextureResource, &RD3DTextureResource::mResources>()) {
      textureResource->ReloadTexture();
    }
  }

  /**
   * Returns the current global mip-skip level.
   */
  int CD3DDeviceResources::GetSkipMipLevels() const
  {
    return mMipSkipLevels;
  }

  /**
   * Creates one render-target wrapper and links it into the render-target lane.
   */
  CD3DDeviceResources::RenderTargetHandle& CD3DDeviceResources::CreateRenderTarget(
    RenderTargetHandle& outTarget,
    const int width,
    const int height,
    const int format
  )
  {
    outTarget.reset();

    CD3DRenderTarget* const renderTarget = new CD3DRenderTarget();
    if (renderTarget->ConfigureAndRecreate(mDevice, width, height, format)) {
      renderTarget->mLink.ListLinkAfter(&mRenderTarget.mLink);
      outTarget.reset(renderTarget);
      return outTarget;
    }

    delete renderTarget;
    return outTarget;
  }

  /**
   * Compatibility lane that forwards context payload into `CreateRenderTarget`.
   */
  CD3DDeviceResources::RenderTargetHandle& CD3DDeviceResources::Func3(
    RenderTargetHandle& outTarget,
    const scfa::gal::RenderTargetContext& context
  )
  {
    return CreateRenderTarget(
      outTarget, static_cast<int>(context.width_), static_cast<int>(context.height_), static_cast<int>(context.format_)
    );
  }

  /**
   * Creates one depth-stencil wrapper and links it into depth-stencil lane.
   */
  CD3DDeviceResources::DepthStencilHandle& CD3DDeviceResources::CreateDepthStencil(
    DepthStencilHandle& outDepthStencil,
    const int width,
    const int height,
    const int format
  )
  {
    outDepthStencil.reset();

    CD3DDepthStencil* const depthStencil = new CD3DDepthStencil();
    if (depthStencil->ConfigureAndRecreate(mDevice, width, height, format)) {
      depthStencil->mLink.ListLinkAfter(&mDepthStencil.mLink);
      outDepthStencil.reset(depthStencil);
      return outDepthStencil;
    }

    delete depthStencil;
    return outDepthStencil;
  }

  /**
   * Returns cached vertex format by token or creates/stores one on miss.
   */
  CD3DVertexFormat* CD3DDeviceResources::GetVertexFormat(
    const int formatToken
  )
  {
    const auto desiredFormat = static_cast<std::uint32_t>(formatToken);
    for (CD3DVertexFormat* const vertexFormat : mVertexFormats) {
      if (vertexFormat == nullptr) {
        continue;
      }

      const auto* const d3dVertexFormat = vertexFormat->mFormat.get();
      if (d3dVertexFormat != nullptr && d3dVertexFormat->formatCode_ == desiredFormat) {
        return vertexFormat;
      }
    }

    CD3DVertexFormat* const createdVertexFormat = new CD3DVertexFormat(desiredFormat);
    mVertexFormats.push_back(createdVertexFormat);
    return createdVertexFormat;
  }

  /**
   * Creates one vertex sheet with internally-owned stream lanes and links it
   * into the matching availability list.
   */
  CD3DVertexSheet* CD3DDeviceResources::NewVertexSheet(
    const std::uint32_t streamUsageToken,
    const int streamFrequencyToken,
    CD3DVertexFormat* const vertexFormat
  )
  {
    CD3DVertexSheet* const vertexSheet =
      new CD3DVertexSheet(vertexFormat, mDevice, streamFrequencyToken, streamUsageToken, nullptr);
    LinkVertexSheet(vertexSheet);
    return vertexSheet;
  }

  /**
   * Creates one vertex-stream wrapper from format lane metadata.
   */
  CD3DVertexStream* CD3DDeviceResources::Func5(
    const std::uint32_t dynamicUsageToken,
    const int formatElementIndex,
    const int streamWidth,
    CD3DVertexFormat* const vertexFormat
  )
  {
    std::uint32_t streamStrideToken = 0;
    if (vertexFormat != nullptr) {
      streamStrideToken = vertexFormat->GetElement(static_cast<std::uint32_t>(formatElementIndex));
    }

    CD3DVertexStream* const vertexStream = new CD3DVertexStream(
      mDevice, static_cast<std::uint32_t>(streamWidth), streamStrideToken, dynamicUsageToken != 0u
    );
    vertexStream->CreateBuffer();
    return vertexStream;
  }

  /**
   * Creates one vertex sheet from caller-provided stream lanes and links it
   * into the matching availability list.
   */
  CD3DVertexSheet* CD3DDeviceResources::Func6(
    const std::uint32_t streamUsageToken,
    const int streamFrequencyToken,
    CD3DVertexFormat* const vertexFormat,
    CD3DVertexStream** const streams
  )
  {
    CD3DVertexSheet* const vertexSheet =
      new CD3DVertexSheet(vertexFormat, mDevice, streamFrequencyToken, streamUsageToken, streams);
    LinkVertexSheet(vertexSheet);
    return vertexSheet;
  }

  /**
   * Creates one index-sheet wrapper and links it into static/dynamic lane.
   */
  CD3DIndexSheet* CD3DDeviceResources::CreateIndexSheet(
    const bool dynamicUsage,
    const int size
  )
  {
    CD3DIndexSheet* const indexSheet = new CD3DIndexSheet(mDevice, static_cast<std::uint32_t>(size), dynamicUsage);
    if (indexSheet == nullptr) {
      scfa::Die("CD3DDeviceResource: Could not create index sheet");
    }

    LinkIndexSheet(indexSheet);
    return indexSheet;
  }

  /**
   * Loads one texture resource by path, with optional fallback, and moves the
   * resolved resource node to the tracked texture list head.
   */
  CD3DDeviceResources::TextureResourceHandle& CD3DDeviceResources::GetTexture(
    TextureResourceHandle& outTexture,
    const char* const path,
    CResourceWatcher* const resourceWatcher,
    const bool allowFallback
  )
  {
    GetD3DTextureResourceFromPath(outTexture, path, resourceWatcher);

    if (!outTexture && allowFallback) {
      scfa::Logf("Cannot locate texture \"%s\" -- trying fallback.", path != nullptr ? path : "");
      GetD3DTextureResourceFromPath(outTexture, kFallbackTexturePath, nullptr);
    }

    TrackTextureResource(outTexture.get());
    return outTexture;
  }

  /**
   * Resolves one prefetch payload for a texture path.
   */
  CD3DDeviceResources::PrefetchDataHandle& CD3DDeviceResources::LoadPrefetchData(
    PrefetchDataHandle& outPrefetchData,
    const char* const path
  )
  {
    return RES_LoadPrefetchData(outPrefetchData, path);
  }

  /**
   * Legacy texture-load lane that performs fallback loading and list relink.
   */
  CD3DDeviceResources::TextureResourceHandle& CD3DDeviceResources::Func7(
    TextureResourceHandle& outTexture,
    const char* const path
  )
  {
    if (CD3DTextureResourceFactory* const textureFactory = GetTextureFactory(); textureFactory != nullptr) {
      LoadD3DTextureResourceFromFactory(outTexture, path, textureFactory);

      if (!outTexture) {
        scfa::Logf("Cannot locate texture \"%s\" -- trying fallback.", path != nullptr ? path : "");
        GetD3DTextureResourceFromPath(outTexture, kFallbackTexturePath, nullptr);
      }
    } else {
      outTexture.reset();
    }

    TrackTextureResource(outTexture.get());
    return outTexture;
  }

  /**
   * Creates one in-memory texture resource wrapper from location+blob payload.
   */
  CD3DDeviceResources::TextureResourceHandle& CD3DDeviceResources::GetTextureSheet(
    TextureResourceHandle& outTexture,
    const char* const location,
    void* const data,
    const std::size_t size
  )
  {
    outTexture.reset(new RD3DTextureResource(location, data, size));
    return outTexture;
  }

  /**
   * Creates one dynamic texture sheet, links it into tracking list, and
   * recreates the backing texture.
   */
  CD3DDeviceResources::DynamicTextureSheetHandle& CD3DDeviceResources::CreateDynamicTextureSheet2(
    DynamicTextureSheetHandle& outSheet,
    const int width,
    const int height,
    const int format
  )
  {
    outSheet.reset(new CD3DDynamicTextureSheet(
      mDevice,
      false,
      static_cast<std::uint32_t>(width),
      static_cast<std::uint32_t>(height),
      static_cast<std::uint32_t>(format),
      true
    ));

    if (CD3DDynamicTextureSheet* const sheet = outSheet.get(); sheet != nullptr) {
      sheet->mLink.ListLinkAfter(&mTextureSheet.mLink);
      sheet->CreateTexture();
    }
    return outSheet;
  }

  /**
   * Creates one non-archive dynamic texture sheet and recreates its texture.
   */
  CD3DDeviceResources::DynamicTextureSheetHandle& CD3DDeviceResources::NewDynamicTextureSheet(
    DynamicTextureSheetHandle& outSheet,
    const int width,
    const int height,
    const int format
  )
  {
    outSheet.reset(new CD3DDynamicTextureSheet(
      mDevice,
      false,
      static_cast<std::uint32_t>(width),
      static_cast<std::uint32_t>(height),
      static_cast<std::uint32_t>(format),
      false
    ));

    if (CD3DDynamicTextureSheet* const sheet = outSheet.get(); sheet != nullptr) {
      sheet->CreateTexture();
    }
    return outSheet;
  }

  /**
   * Creates one archive-mode dynamic texture sheet and recreates its texture.
   */
  CD3DDeviceResources::DynamicTextureSheetHandle& CD3DDeviceResources::CreateDynamicTextureSheet(
    DynamicTextureSheetHandle& outSheet,
    const int width,
    const int height,
    const int format
  )
  {
    outSheet.reset(new CD3DDynamicTextureSheet(
      mDevice,
      true,
      static_cast<std::uint32_t>(width),
      static_cast<std::uint32_t>(height),
      static_cast<std::uint32_t>(format),
      false
    ));

    if (CD3DDynamicTextureSheet* const sheet = outSheet.get(); sheet != nullptr) {
      sheet->CreateTexture();
    }
    return outSheet;
  }

  /**
   * Accepts a shader fill request and returns success. The original backend
   * leaves the texture unchanged and releases its copied strong handle.
   */
  bool CD3DDeviceResources::FillDynamicTexture(
    const char* const shaderName,
    const char* const shaderSource,
    DynamicTextureSheetHandle sheet
  )
  {
    (void)shaderName;
    (void)shaderSource;
    (void)sheet;
    return true;
  }

  /**
   * Copies one render-target surface into a dynamic texture sheet, allocating
   * a replacement sheet when current dimensions do not match.
   */
  CD3DDeviceResources::DynamicTextureSheetHandle& CD3DDeviceResources::Func10(
    DynamicTextureSheetHandle& outSheet,
    ID3DRenderTarget* const sourceRenderTarget,
    DynamicTextureSheetHandle currentSheet
  )
  {
    scfa::gal::RenderTargetContext sourceContext{};
    ID3DRenderTarget::SurfaceHandle sourceSurface{};
    sourceRenderTarget->GetSurface(sourceSurface);
    sourceContext = *sourceSurface->GetContext();

    CD3DDynamicTextureSheet* sheet = currentSheet.get();
    bool needsReplacement = sheet == nullptr;
    if (!needsReplacement) {
      CD3DDynamicTextureSheet::TextureHandle texture{};
      sheet->GetTexture(texture);
      const scfa::gal::TextureContext* const textureContext = texture->GetContext();
      needsReplacement =
        textureContext->width_ != sourceContext.width_ || textureContext->height_ != sourceContext.height_;
    }

    if (needsReplacement) {
      CD3DDynamicTextureSheet* const replacementSheet = new CD3DDynamicTextureSheet(
        mDevice, false, sourceContext.width_, sourceContext.height_, kTextureFormatRenderTarget, false
      );
      currentSheet.reset(replacementSheet);
      sheet = currentSheet.get();
      if (sheet != nullptr) {
        sheet->mContext.usage_ = kTextureUsageRenderTargetCopy;
        sheet->CreateTexture();
      }
    }

    if (sheet != nullptr) {
      scfa::gal::Device* const deviceD3D9 = mDevice->GetGalDevice();
      if (deviceD3D9 != nullptr) {
        CD3DDynamicTextureSheet::TextureHandle destinationTexture{};
        sheet->GetTexture(destinationTexture);

        ID3DRenderTarget::SurfaceHandle sourceSurfaceForCopy{};
        sourceRenderTarget->GetSurface(sourceSurfaceForCopy);

        deviceD3D9->GetRenderTargetData(sourceSurfaceForCopy, destinationTexture);
      }
    }

    outSheet = currentSheet;
    return outSheet;
  }

  /**
   * Finds one compiled effect by exact name.
   */
  CD3DEffect* CD3DDeviceResources::FindEffect(
    const char* const effectName
  )
  {
    if (effectName == nullptr) {
      return nullptr;
    }

    const fa::string query(effectName);
    for (CD3DEffect* const effect : mEffects) {
      if (effect != nullptr && effect->mName == query) {
        return effect;
      }
    }

    return nullptr;
  }

  /**
   * Reacts to watched file changes by hot-reloading effect/texture resources.
   */
  void CD3DDeviceResources::OnDiskWatchEvent(
    const SDiskWatchEvent& event
  )
  {
    if (
      event.mActionCode != kDiskActionAdded && event.mActionCode != kDiskActionModified &&
      event.mActionCode != kDiskActionRenamedNewName
    ) {
      return;
    }

    const char* const eventPath = event.mPath.c_str();
    const char* const extension = FILE_Ext(eventPath);
    if (extension != nullptr && _stricmp(extension, "fx") == 0) {
      scfa::Logf("Refreshing shader: %s", eventPath);
      ReloadEffectFile(event.mPath);
      return;
    }

    for (auto* textureResource : mTextureList.owners_member<RD3DTextureResource, &RD3DTextureResource::mResources>()) {
      if (_stricmp(eventPath, textureResource->mContext.location_.c_str()) == 0) {
        scfa::Logf("Refreshing texture: %s", eventPath);
        textureResource->ReloadTexture();
      }
    }
  }

  /**
   * Rebuilds one effect from disk for hot-reload and replaces the previous
   * effect object in the active effect vector.
   */
  void CD3DDeviceResources::ReloadEffectFile(
    const fa::string& effectPath
  )
  {
    CD3DEffect** matchedEffect = mEffects.end();
    FindEffectPathIterator(&matchedEffect, mEffects.begin(), mEffects.end(), effectPath);

    if (matchedEffect == mEffects.end()) {
      return;
    }

    ::Sleep(100u);

    CD3DEffect* const replacementEffect = new CD3DEffect();
    if (!replacementEffect->InitEffectFromFile(effectPath.c_str())) {
      delete replacementEffect;
      return;
    }

    (void)mDevice->SetCurEffect(nullptr);

    if (*matchedEffect != nullptr) {
      delete *matchedEffect;
    }
    mEffects.erase(matchedEffect);
    mEffects.push_back(replacementEffect);
  }

  // It goes through ReloadEffectFile. Fine at a map load; it is not for a per-frame path (a terrain rebuild, a map with
  // water bodies after one without, or toggling ren_TerrainWaterLevels, pays it once).
  bool CD3DDeviceResources::ReloadEffectNamed(
    const char* const effectName
  )
  {
    const CD3DEffect* const before = FindEffect(effectName);
    if (before == nullptr) {
      return false;
    }
    const fa::string path = before->mFile; // the effect is deleted by the reload: keep its path
    ReloadEffectFile(path);
    // the reload puts the new effect last (it is allocated while the old one lives, so never at its address)
    return !mEffects.empty() && mEffects.back() != before && FindEffect(effectName) == mEffects.back();
  }

  /**
   * Clears existing effects and compiles all `/effects/ *.fx` resources.
   */
  void CD3DDeviceResources::DevResInitResources()
  {
    for (CD3DEffect* const effect : mEffects) {
      delete effect;
    }
    mEffects.clear();

    (void)mDevice->SetCurEffect(nullptr);

    FILE_EnsureWaitHandleSet();
    FWaitHandleSet* const waitHandleSet = FILE_GetWaitHandleSet();
    if (waitHandleSet == nullptr || waitHandleSet->mHandle == nullptr) {
      scfa::Die("Could not load FX files from local store [/effects/*.fx]");
    }

    fa::vector<fa::string> effectPaths{};
    waitHandleSet->mHandle->EnumerateFiles(kEffectsDirectory, kEffectsPattern, true, &effectPaths);
    if (effectPaths.empty()) {
      scfa::Die("Could not load FX files from local store [/effects/*.fx]");
    }

    // Added in our engine implementation (ren_PipelineList): the device takes the list with the first effect.
    fa::string pipelineList{};
    waitHandleSet->mHandle->FindFile(&pipelineList, "/scfa/effects/pipelines-vulkan.txt", nullptr);
    if (!pipelineList.empty()) {
      const scfa::MemBuffer<const char> text = DISK_MemoryMapFile(pipelineList.c_str());
      if (text.GetPtr(0U, 0U) != nullptr) {
        scfa::gal::gGamePipelineList.assign(text.GetPtr(0U, 0U), text.Size());
        scfa::gal::gPipelineListFidelity = &graphics_Fidelity;
      }
    }

    for (const fa::string& effectPath : effectPaths) {
      CD3DEffect* const effect = new CD3DEffect();

      fa::string mountedPath{};
      waitHandleSet->mHandle->FindFile(&mountedPath, effectPath.c_str(), nullptr);
      if (!effect->InitEffectFromFile(mountedPath.c_str())) {
        delete effect;
        scfa::Die("CD3DDeviceResources::DevResInitResources: Could not load effect file %s", effectPath.c_str());
      }

      scfa::Logf("Built shader: %s", effectPath.c_str());
      mEffects.push_back(effect);
    }

    scfa::Logf("ALL SHADERS BUILT");
  }

  /**
   * Writes preloaded texture byte usage lines plus one total summary line.
   */
  void CD3DDeviceResources::DumpPreloadedTextures(
    scfa::Stream* const stream
  )
  {
    if (stream == nullptr) {
      return;
    }

    int totalBytes = 0;

    for (auto* textureResource : mTextureList.owners_member<RD3DTextureResource, &RD3DTextureResource::mResources>()) {
      const int byteCount = static_cast<int>(textureResource->mContext.DataSizeBytes());
      if (byteCount == 0) {
        continue;
      }

      const fa::string line = scfa::STR_Printf("%12i: %s\n", byteCount, textureResource->mContext.location_.c_str());
      stream->Write(line.c_str(), line.size());
      totalBytes += byteCount;
    }

    const fa::string summary = scfa::STR_Printf("\nTOTAL: %i\n", totalBytes);
    stream->Write(summary.c_str(), summary.size());
  }

  /**
   * Binds owning device pointer used by resource creation lanes.
   */
  void CD3DDeviceResources::SetDevice(
    CD3DDevice* const device
  )
  {
    mDevice = device;
  }

  /**
   * bool devInit Recreates the device objects of every tracked resource after a device reset - vertex-sheet streams,
   * index sheets, render targets, depth/stencil surfaces, dynamic textures, in that order.
   */
  void CD3DDeviceResources::InitResources(
    const bool devInit
  )
  {
    for (auto* vertexSheet : mVertexSheet2.mLink.owners_member<CD3DVertexSheet, &CD3DVertexSheet::mLink>()) {
      vertexSheet->CreateOwnedStreamBuffers();
    }

    for (auto* indexSheet : mIndexSheet2.mLink.owners_member<CD3DIndexSheet, &CD3DIndexSheet::mLink>()) {
      indexSheet->CreateBuffer();
    }

    for (auto* renderTarget : mRenderTarget.mLink.owners_member<CD3DRenderTarget, &CD3DRenderTarget::mLink>()) {
      renderTarget->RecreateFromContext();
    }

    for (auto* depthStencil : mDepthStencil.mLink.owners_member<CD3DDepthStencil, &CD3DDepthStencil::mLink>()) {
      depthStencil->RecreateFromContext();
    }

    for (auto* dynamicSheet :
         mTextureSheet.mLink.owners_member<CD3DDynamicTextureSheet, &CD3DDynamicTextureSheet::mLink>()) {
      dynamicSheet->CreateTexture();
    }

    if (devInit) {
      DevResInitResources();
    } else {
      for (CD3DEffect* const effect : mEffects) {
        effect->mEffect->OnReset();
      }
    }
  }

  /**
   * Deletes cached vertex-format wrappers and resets the active cache range.
   */
  void CD3DDeviceResources::ClearCachedVertexFormats()
  {
    for (CD3DVertexFormat* const vertexFormat : mVertexFormats) {
      SCFA_NONVIRTUAL_DESTROY(delete vertexFormat);
    }
    mVertexFormats.clear();
  }

  /**
   * Moves one vertex-sheet node into the static/dynamic ownership lane.
   */
  void CD3DDeviceResources::LinkVertexSheet(
    CD3DVertexSheet* const vertexSheet
  )
  {
    if (vertexSheet == nullptr) {
      return;
    }

    TDatListItem<CD3DVertexSheet, void>* const listHead =
      vertexSheet->HasVertexStreamAvailable() ? &mVertexSheet1.mLink : &mVertexSheet2.mLink;
    vertexSheet->mLink.ListLinkAfter(listHead);
  }

  /**
   * Moves one index-sheet node into the static/dynamic ownership lane.
   */
  void CD3DDeviceResources::LinkIndexSheet(
    CD3DIndexSheet* const indexSheet
  )
  {
    if (indexSheet == nullptr) {
      return;
    }

    TDatListItem<CD3DIndexSheet, void>* const listHead =
      indexSheet->mContext.type_ != kIndexContextTypeStatic ? &mIndexSheet2.mLink : &mIndexSheet1.mLink;
    indexSheet->mLink.ListLinkAfter(listHead);
  }

  void CD3DDeviceResources::TrackTextureResource(
    RD3DTextureResource* const textureResource
  )
  {
    if (textureResource == nullptr) {
      return;
    }
    textureResource->mResources.ListLinkAfter(&mTextureList);
  }
} // namespace moho
