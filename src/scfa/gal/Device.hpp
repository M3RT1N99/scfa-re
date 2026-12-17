// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
#pragma once

#include <cstdint>

#include <memory>
#include <string>
#include <vector>
#include "scfa/core/streams/MemBufferStream.h"
#include "scfa/gal/D3D9Utils.h"
#include "scfa/gal/GpuDriven.h"
#include "scfa/gal/Matrix.h"
#include "scfa/gal/OutputContext.hpp"
#include "scfa/gal/RayTracing.h"
#include "scfa/gal/Texture.hpp"
#include "legacy/containers/String.h"
#include "legacy/containers/Vector.h"

namespace scfa::gal
{
  class Device;
  class CubeRenderTargetContext;
  class DepthStencilTargetContext;
  class DeviceContext;
  class DrawContext;
  class DrawIndexedContext;
  class RenderTargetContext;
  class TextureContext;
  class Effect;
  class CursorContext;
  class EffectContext;
  class Head;
  struct HeadAdapterMode;
  class IndexBuffer;
  class IndexBufferContext;
  class PipelineState;
  class VertexBuffer;
  class VertexBufferContext;
  class VertexFormat;

  /**
   * Returns true when the OS foreground HWND matches any active GAL device
   * head window/handle lane.
   */
  [[nodiscard]] bool WindowIsForeground();

  /**
   * Added in our engine implementation: what `Device::GetRuntimeInfo` reports
   * about the running backend, its adapter and its memory (`ren_Info`). Fields
   * an API does not expose stay empty / zero.
   */
  struct DeviceRuntimeInfo
  {
    fa::string api;           // "D3D9", "D3D11", "D3D12", "Vulkan"
    fa::string adapter;       // adapter description
    fa::string driverVersion; // when the API exposes it
    fa::string featureLevel;  // "11_1", "SM3", Vulkan API version ...
    std::uint32_t vendorId = 0, deviceId = 0;
    std::uint64_t dedicatedVideoMemory = 0; // bytes
    std::uint64_t sharedSystemMemory = 0;
    std::uint64_t localBudget = 0, localUsage = 0; // DXGI QueryVideoMemoryInfo / VK_EXT_memory_budget
    std::uint64_t nonLocalBudget = 0, nonLocalUsage = 0;
    std::uint64_t availableTextureMemory = 0; // D3D9 GetAvailableTextureMem
    fa::string swapChain;                     // e.g. "1280x720 flip-discard 3 buffers, tearing"
    bool vsync = false;
    std::uint32_t gpuDrivenFeatures = 0;
    // The GPU shares the system's memory (an integrated or APU graphics chip): D3D12's UMA architecture, D3D11.3's
    // unified memory option, Vulkan's integrated device type. False where the API can't say (Direct3D 9).
    bool integratedGpu = false;
    // The GPU has the hardware to trace rays, whether the device set it up or not. Vulkan alone says it.
    bool rayTracingHardware = false;
  };

  /**
   * Two pairs are overloads, which MSVC lays out in reverse declaration order:
   * `GetHeadOutputContext` (slots 6/7) and `Reset` (25/26).
   */
  class Device
  {
  public:
    /**
     * Returns the global active device singleton pointer.
     */
    static Device* GetInstance();

    /**
     * Returns true when the global active device singleton is available.
     */
    static bool IsReady();

    /**
     * Destroys and clears the global active device singleton when present.
     */
    static void DestroyInstance();

    /**
     * Replaces the active device with a new backend for `context->mDeviceType` (`DeviceApi::Direct3D9` or `Direct3D10`;
     * anything else throws "unknown API requested"), brings it up for `context`, and returns it.
     */
    static Device* Create(DeviceContext* context);

    /**
     * Installs the base vtable and builds the empty output context.
     * Both backend constructors inline it.
     */
    Device();

    /**
     * Reinstalls the base vtable and destroys the output context. The slot holds the scalar deleting destructor, which
     * is what `DestroyInstance` dispatches through.
     */
    virtual ~Device() = 0;
    /**
     * Returns the backend's log sink.
     */
    virtual void* GetLog() = 0;
    /**
     * Returns the active device-context object for the backend device.
     */
    virtual DeviceContext* GetDeviceContext() = 0;
    /**
     * Returns the thread id the device was created on.
     */
    virtual int GetCurThreadId() = 0;
    /**
     * Per-call pre-hook every backend entry point runs first. It is `const`: the const `GetHeadOutputContext` overload
     * (slot 6) calls it too. Both shipped backends leave it empty.
     */
    virtual void Func1() const = 0;
    /** Replaces `outModes` with the display modes of adapter `adapterIndex` as `{width, height, refresh}` triples. */
    virtual void GetModesForAdapter(fa::vector<HeadAdapterMode>& outModes, int adapterIndex) = 0;
    /**
     * Returns the output context of head `headIndex` - its back-buffer colour target and depth/stencil target - or
     * throws "invalid head index specified". Slots 6 and 7 are one overloaded name.
     */
    virtual OutputContext* GetHeadOutputContext(unsigned int headIndex) = 0;
    /**
     * The const overload of slot 7; identical body.
     */
    virtual const OutputContext* GetHeadOutputContext(unsigned int headIndex) const = 0;
    /**
     * Returns the device's pipeline state (its fixed-function and default
     * render state). `EffectD3D9::OnReset` reaches it through this slot.
     */
    virtual std::shared_ptr<PipelineState> GetPipelineState() = 0;
    /**
     * Builds the backend effect `context` describes. `Effect::Create` forwards its own return slot to it, so the
     * backend constructs straight into the caller's `shared_ptr`.
     */
    virtual std::shared_ptr<Effect> CreateEffect(const EffectContext& context) = 0;
    /**
     * Creates one texture from `context` (in-memory file data, or an empty
     * texture of a given size and format). `Texture::Create` dispatches it.
     */
    virtual std::shared_ptr<Texture> CreateTexture(const TextureContext* context) = 0;
    /**
     * Creates one colour render target described by `context`.
     */
    virtual std::shared_ptr<RenderTarget> CreateRenderTarget(const RenderTargetContext* context) = 0;
    /**
     * Creates one six-face cube render target described by `context`.
     */
    virtual std::shared_ptr<CubeRenderTarget> CreateCubeRenderTarget(const CubeRenderTargetContext* context) = 0;
    /**
     * Creates one depth/stencil target described by `context`.
     */
    virtual std::shared_ptr<DepthStencilTarget> CreateDepthStencilTarget(const DepthStencilTargetContext* context) = 0;
    /**
     * Creates the vertex format for gal vertex-format code `formatCode`. The hardware vertex formatters call it on
     * the active device.
     */
    virtual std::shared_ptr<VertexFormat> CreateVertexFormat(std::uint32_t formatCode) = 0;
    /**
     * Creates one vertex buffer described by `context`.
     */
    virtual std::shared_ptr<VertexBuffer> CreateVertexBuffer(const VertexBufferContext* context) = 0;
    /**
     * Creates one index buffer described by `context`.
     */
    virtual std::shared_ptr<IndexBuffer> CreateIndexBuffer(const IndexBufferContext* context) = 0;
    /**
     * Reads one colour target back into a texture.
     */
    virtual void
    GetRenderTargetData(const std::shared_ptr<RenderTarget>& source, const std::shared_ptr<Texture>& destination) = 0;
    /**
     * Copies (and scales) a rectangle of one colour target into another. `CD3DDevice::SetViewRect` calls it,
     * passing the addresses of the two `shared_ptr` temporaries its `GetSurface` calls returned.
     */
    virtual void StretchRect(
      const std::shared_ptr<RenderTarget>& source,
      const std::shared_ptr<RenderTarget>& destination,
      const RECT* sourceRect,
      const RECT* destinationRect
    ) = 0;
    /**
     * Copies a rectangle of one texture's top level into another; null rects
     * mean the whole surface.
     */
    virtual void UpdateSurface(
      const std::shared_ptr<Texture>& source,
      const std::shared_ptr<Texture>& destination,
      const RECT* sourceRect,
      const RECT* destinationRect
    ) = 0;
    /**
     * Writes one cube render target to `filePath` as a DDS file.
     */
    virtual void
    SaveCubeRenderTarget(const std::shared_ptr<CubeRenderTarget>& cubeTarget, const fa::string& filePath) = 0;
    /**
     * Writes one colour target's surface to `filePath` in image format
     * `fileFormat`.
     */
    virtual void
    SaveRenderTarget(const std::shared_ptr<RenderTarget>& renderTarget, const fa::string& filePath, int fileFormat) = 0;
    /**
     * Encodes one texture in image format `fileFormat`, into `outBuffer`
     * when it is non-null and to `filePath` otherwise.
     */
    virtual void SaveTexture(
      const std::shared_ptr<Texture>& texture,
      const fa::string& filePath,
      int fileFormat,
      scfa::MemBuffer<char>* outBuffer
    ) = 0;
    /**
     * Decodes one texture payload from memory and exports the block-compressed
     * bytes plus its dimensions.
     */
    virtual void GetTexture2D(
      const void* sourceData,
      std::uint32_t sourceBytes,
      scfa::MemBuffer<char>* outTextureData,
      std::uint32_t* outWidth,
      int* outHeight
    ) = 0;
    /**
     * Takes one handle by value and returns an empty one: both backends leave it unimplemented, and nothing in reach
     * calls it, so the handle types are not known.
     */
    virtual std::weak_ptr<void>*
    Func7(std::weak_ptr<void>* outWeakHandle, std::shared_ptr<void> temporarySharedHandle) = 0;
    /**
     * Resets the native device for `context` and rebuilds everything that hangs off it (D3D10 leaves it empty).
     * Declared before its no-argument overload, which MSVC therefore puts at slot 25.
     */
    virtual void Reset(DeviceContext* context) = 0;
    virtual void Reset() = 0;
    /**
     * Reports whether the device is usable, lost, or needs a reset.
     */
    virtual int TestCooperativeLevel() = 0;
    /**
     * Opens a scene.
     */
    virtual void BeginScene() = 0;
    /**
     * Closes the open scene.
     */
    virtual void EndScene() = 0;
    /**
     * Presents the back buffer.
     */
    virtual void Present() = 0;
    /**
     * Uploads the hardware cursor image.
     */
    virtual void SetCursor(const CursorContext* context) = 0;
    /**
     * Re-applies the hardware cursor. D3D9 leaves it empty; D3D10 forwards to
     * its cursor. `D3D_InitCursor` calls it for the viewport's WM_SETCURSOR.
     */
    virtual void InitCursor() = 0;
    /**
     * Shows or hides the hardware cursor.
     */
    virtual int ShowCursor(bool show) = 0;
    /**
     * Binds one viewport. The interface takes the D3D9 structure - the same way slot 18 takes Win32 `RECT`s - and the
     * D3D10 backend copies its six fields into a `D3D10_VIEWPORT`.
     */
    virtual void SetViewport(const D3DVIEWPORT9* viewport) = 0;
    /**
     * Reads the bound viewport back into `outViewport`.
     */
    virtual void GetViewport(D3DVIEWPORT9* outViewport) = 0;

    /**
     * Copies the caller-provided output-target context into the device's active output context.
     */
    virtual void ClearTarget(const OutputContext* context);

    /**
     * Writes the device's active output-target context to the caller-provided context object.
     */
    virtual void GetContext(OutputContext* outContext);

    /**
     * Clears the bound target, depth and stencil.
     */
    virtual void
    Clear(bool clearTarget, bool clearZbuffer, bool clearStencil, std::uint32_t color, float depth, int stencil) = 0;
    /**
     * Unbinds every texture stage. Both backends tail-call their pipeline state's loop, and D3D10's ends in
     * `PSSetShaderResources`, which returns nothing.
     */
    virtual void ClearTextures() = 0;
    /**
     * Binds `vertexFormat` as the vertex declaration for the next draws.
     */
    virtual void SetVertexDeclaration(std::shared_ptr<VertexFormat> vertexFormat) = 0;
    /**
     * Binds `vertexBuffer` on vertex stream `streamSlot`, starting `startVertex` vertices in. `streamFrequencyToken` is
     * the instance count a geometry stream repeats for; per-instance streams advance once per instance regardless.
     */
    virtual void SetVertexBuffer(
      std::uint32_t streamSlot,
      std::shared_ptr<VertexBuffer> vertexBuffer,
      int streamFrequencyToken,
      int startVertex
    ) = 0;
    /**
     * Binds `indexBuffer` as the index source for the next indexed draws.
     */
    virtual void SetBufferIndices(std::shared_ptr<IndexBuffer> indexBuffer) = 0;
    /**
     * Sets the fixed-function fog parameters.
     */
    virtual void SetFogState(bool enable, const Matrix* projection, float fogStart, float fogEnd, int fogColor) = 0;
    /**
     * Switches between filled and wireframe fill mode.
     */
    virtual void SetWireframeState(bool enabled) = 0;
    /**
     * Sets the colour-write mask.
     */
    virtual void SetColorWriteState(bool writeColor, bool writeAlpha) = 0;
    /**
     * Issues one indexed draw. Nothing reads a result, and every caller discards it.
     */
    virtual void DrawIndexedPrimitive(const DrawIndexedContext* context) = 0;
    /**
     * Issues one non-indexed draw (no result, as slot 46).
     */
    virtual void DrawPrimitive(const DrawContext* context) = 0;
    /**
     * Begins the selected effect technique.
     */
    virtual void BeginTechnique() = 0;
    /**
     * Ends the active effect technique.
     */
    virtual void EndTechnique() = 0;

    // ------------------------------------------------------------------------
    // Each has a base body that reports "not supported" (GpuDriven.h), so every
    // backend compiles unchanged and a caller that asks `GetGpuDrivenFeatures()`
    // first keeps its original path.

    /** The `GpuDrivenFeature` bits this backend implements; 0 here. */
    [[nodiscard]] virtual std::uint32_t GetGpuDrivenFeatures() const;
    /** The `GpuDrivenPath` bits this backend has passed parity on (auto turns those on); 0 here. */
    [[nodiscard]] virtual std::uint32_t GetGpuDrivenVerified() const;
    /** A buffer shaders read (and, with `shaderWrite`, compute shaders write); empty here. */
    virtual std::shared_ptr<GpuBuffer> CreateGpuBuffer(const GpuBufferDesc& desc);
    /** Overwrites elements [firstElement, firstElement + count) of `buffer` from `data`. */
    virtual void UpdateGpuBuffer(GpuBuffer& buffer, std::uint32_t firstElement, std::uint32_t count, const void* data);
    /** Compiles an engine-owned HLSL program; empty here and on a compile error. */
    virtual std::shared_ptr<GpuProgram> CreateGpuProgram(const GpuProgramDesc& desc);
    /** One vertex-pulling draw (GpuDrivenFeature::kGpuFeatureVertexPulling); no-op here. */
    virtual void DrawGpuProgram(const GpuDrawCall& call);
    /** One compute dispatch (GpuDrivenFeature::kGpuFeatureCompute); no-op here. */
    virtual void DispatchGpuProgram(const GpuDispatch& dispatch);
    /**
     * Brackets one `RenderProfiler` region with GPU timestamps (GpuDrivenFeature::kGpuFeatureTimestamps); the backend
     * reports the times back to `RenderProfiler::AddGpuTime`. No-ops here.
     */
    virtual void BeginProfileRegion(std::uint32_t region);
    virtual void EndProfileRegion(std::uint32_t region);
    /** Fills `out` with the backend, adapter and memory state (`ren_Info`); false here. */
    virtual bool GetRuntimeInfo(DeviceRuntimeInfo& out);
    /**
     * Copies elements [firstElement, firstElement + count) of `buffer` into `out`, waiting for the GPU to finish
     * writing them. Diagnostics only (self-checks of GPU-driven passes); false here.
     */
    virtual bool ReadGpuBuffer(GpuBuffer& buffer, std::uint32_t firstElement, std::uint32_t count, void* out);
    /**
     * Copies `byteCount` bytes from `source` at `sourceOffset` to `destination` at `destinationOffset` on the GPU, in
     * command order (the copy sees every earlier write to `source`, later draws see the copy).
     */
    virtual bool CopyVertexBufferRegion(
      VertexBuffer& destination,
      std::uint32_t destinationOffset,
      VertexBuffer& source,
      std::uint32_t sourceOffset,
      std::uint32_t byteCount
    );

    /**
     * Added in our engine implementation: copies the whole of `source` (a depth/stencil target) into `destination`
     * (same size and format family) on the GPU, in command order. `destination` should have been created sampled.
     */
    virtual bool CopyDepthStencil(DepthStencilTarget& destination, DepthStencilTarget& source);

    /**
     * Added in our engine implementation: the owner won't lock this static buffer again, so a backend that keeps a CPU
     * copy of it can free that. Nothing here.
     */
    virtual void ReleaseBufferCopy(VertexBuffer& buffer);
    virtual void ReleaseBufferCopy(IndexBuffer& buffer);

    /**
     * Added in our engine implementation: draws of this dynamic buffer only read what its latest locks wrote, so a
     * backend renaming it needs to copy only those bytes. Nothing here.
     */
    virtual void CopyLockedRangeOnly(VertexBuffer& buffer);
    virtual void CopyLockedRangeOnly(IndexBuffer& buffer);

    /**
     * Added in our engine implementation (ren_CopyWrittenOnly): draws of this dynamic buffer only read bytes written
     * since its last discard lock, which may be several frames old.
     */
    virtual void CopyWrittenOnly(VertexBuffer& buffer);

    /**
     * Added in our engine implementation (ren_RayTracedShadows, RayTracing.h; GpuDrivenFeature::kGpuFeatureRayQuery):
     * builds the ray-tracing structure of one piece of geometry and returns its handle, or 0 (here, and when it fails).
     */
    virtual RayGeometryId CreateRayGeometry(const RayGeometryDesc& desc);
    /** Frees a piece once no frame in flight still reads it; nothing here. */
    virtual void DestroyRayGeometry(RayGeometryId geometry);
    /**
     * The placed pieces the next draws trace against, replacing the last list; `count` 0 empties the scene. False when
     * the scene could not be built (out of memory): the draws then have no scene to trace. Nothing here (false).
     */
    virtual bool SetRayInstances(
      const RayInstance* instances,
      std::uint32_t count,
      const std::shared_ptr<Texture>* textures = nullptr,
      std::uint32_t textureCount = 0U
    );
    /**
     * Issue #566: the graphics cards this backend can draw on, by the names `AdapterChoice::name` matches, in
     * the order `DeviceContext::mAdapter` counts them. Empty here.
     */
    virtual void GetAdapterNames(std::vector<std::string>& outNames) const;

  protected:
    OutputContext outputContext_{}; // the bound targets (`ClearTarget` / `GetContext`)
  };

  /**
   * Asks the active backend whether vertex shaders can read a texture of gal format `textureFormat` (the FAF skinning
   * palette texture). The backends answer through a member of their own rather than a `Device` slot.
   */
  [[nodiscard]] bool SupportsVertexTextureFormat(std::uint32_t textureFormat);

  /**
   * Added in our engine implementation (issue #566): the graphics card the next device is made on. `byIndex`:
   * the one `DeviceContext::mAdapter` counts to (the `/adapter` switch). Otherwise the card named `name` (the
   * Graphics card option), and when none has that name or it is empty, the backend's fastest: a discrete card
   * before an integrated one.
   */
  struct AdapterChoice
  {
    bool byIndex = false;
    std::string name;
  };
  void SetAdapterChoice(const AdapterChoice& choice);
  [[nodiscard]] const AdapterChoice& GetAdapterChoice();
} // namespace scfa::gal
