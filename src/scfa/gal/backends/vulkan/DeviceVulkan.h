// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

// Added in our engine implementation.
//
// The Vulkan gal backend. Effects go through the engine's effect layer
// (scfa/gal/effects) exactly as on Direct3D 12, compiled to SPIR-V by DXC:
//
//   - descriptor set 0 holds an effect's texture views (bindings 0..63) and
//     samplers (64..127); set 1 holds $Globals, one uniform buffer per pass;
//   - a pipeline cache keyed by the pass's shaders, the vertex format, the
//     blend / depth / rasterizer state, the target formats and the topology;
//     vertex inputs and the vertex-to-pixel interface are matched by HLSL
//     semantic (Vulkan matches locations, which DXC numbers per shader);
//   - dynamic rendering (Vulkan 1.3; Vulkan11.h on an older device),
//     timeline-semaphore frame pacing,
//     kFramesInFlight frames of command pools and descriptor pools;
//   - the window surface comes from VulkanSurface (the one platform unit).
//
// Selected with /vulkan; any failure in `Setup` throws a gal Error and
// CScApp::CreateDevice falls back to Direct3D 9.

#include <atomic>
#include <chrono>
#include <cstdint>
#include "scfa/gal/backends/vulkan/PipelineCacheVulkan.h"
#include <deque>
#include <future>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

#include "ResourcesVulkan.h"
#include "VulkanCore.h"
#include "VulkanPassClear.h"
#include "GpuDrivenVulkan.h"
#include "VulkanSurfaceLifecycle.h"
#include <memory>
#include <memory>
#include "scfa/core/streams/MemBufferStream.h"
#include "scfa/gal/Device.hpp"
#include "scfa/gal/DeviceContext.hpp"
#include "scfa/gal/OutputContext.hpp"
#include "scfa/gal/PipelineBuildWatch.h"
#include "scfa/gal/PipelineList.h"
#include "scfa/gal/backends/common/PipelineMemo.h"
#include "scfa/gal/backends/common/UsedTextureTable.h"
#include "scfa/gal/backends/common/WindowsCursor.h"
#include "scfa/gal/effects/EffectRuntime.h"
#include "scfa/gal/effects/SpirvReflect.h"
#include "legacy/containers/String.h"
#include "legacy/containers/Vector.h"

namespace scfa::gal
{
  namespace imaging
  {
    struct Image;
  }

  class DeviceVulkan final : public Device, public effects::PassBinder
  {
  public:
    DeviceVulkan();
    ~DeviceVulkan() override;

    /** Brings the device up for `context`; throws a gal Error on any failure. */
    void Setup(DeviceContext* context);

    void* GetLog() override;
    DeviceContext* GetDeviceContext() override;
    int GetCurThreadId() override;
    void Func1() const override;
    void GetModesForAdapter(fa::vector<HeadAdapterMode>& outModes, int adapterIndex) override;
    OutputContext* GetHeadOutputContext(unsigned int headIndex) override;
    const OutputContext* GetHeadOutputContext(unsigned int headIndex) const override;
    std::shared_ptr<PipelineState> GetPipelineState() override;
    std::shared_ptr<Effect> CreateEffect(const EffectContext& context) override;
    std::shared_ptr<Texture> CreateTexture(const TextureContext* context) override;
    std::shared_ptr<RenderTarget> CreateRenderTarget(const RenderTargetContext* context) override;
    std::shared_ptr<CubeRenderTarget> CreateCubeRenderTarget(const CubeRenderTargetContext* context) override;
    std::shared_ptr<DepthStencilTarget> CreateDepthStencilTarget(const DepthStencilTargetContext* context) override;
    std::shared_ptr<VertexFormat> CreateVertexFormat(std::uint32_t formatCode) override;
    std::shared_ptr<VertexBuffer> CreateVertexBuffer(const VertexBufferContext* context) override;
    std::shared_ptr<IndexBuffer> CreateIndexBuffer(const IndexBufferContext* context) override;
    void GetRenderTargetData(
      const std::shared_ptr<RenderTarget>& source,
      const std::shared_ptr<Texture>& destination
    ) override;
    void StretchRect(
      const std::shared_ptr<RenderTarget>& source,
      const std::shared_ptr<RenderTarget>& destination,
      const RECT* sourceRect,
      const RECT* destinationRect
    ) override;
    void UpdateSurface(
      const std::shared_ptr<Texture>& source,
      const std::shared_ptr<Texture>& destination,
      const RECT* sourceRect,
      const RECT* destinationRect
    ) override;
    void SaveCubeRenderTarget(const std::shared_ptr<CubeRenderTarget>& cubeTarget, const fa::string& filePath) override;
    void SaveRenderTarget(
      const std::shared_ptr<RenderTarget>& renderTarget,
      const fa::string& filePath,
      int fileFormat
    ) override;
    void SaveTexture(
      const std::shared_ptr<Texture>& texture,
      const fa::string& filePath,
      int fileFormat,
      scfa::MemBuffer<char>* outBuffer
    ) override;
    void GetTexture2D(
      const void* sourceData,
      std::uint32_t sourceBytes,
      scfa::MemBuffer<char>* outTextureData,
      std::uint32_t* outWidth,
      int* outHeight
    ) override;
    std::weak_ptr<void>*
    Func7(std::weak_ptr<void>* outWeakHandle, std::shared_ptr<void> temporarySharedHandle) override;
    void Reset(DeviceContext* context) override;
    void Reset() override;
    int TestCooperativeLevel() override;
    void BeginScene() override;
    void EndScene() override;
    void Present() override;
    void SetCursor(const CursorContext* context) override;
    void InitCursor() override;
    int ShowCursor(bool show) override;
    void SetViewport(const D3DVIEWPORT9* viewport) override;
    void GetViewport(D3DVIEWPORT9* outViewport) override;
    void ClearTarget(const OutputContext* context) override;
    void Clear(
      bool clearColor,
      bool clearDepth,
      bool clearStencil,
      std::uint32_t packedColor,
      float depth,
      int stencil
    ) override;
    void ClearTextures() override;
    void SetVertexDeclaration(std::shared_ptr<VertexFormat> vertexFormat) override;
    void SetVertexBuffer(
      std::uint32_t streamSlot,
      std::shared_ptr<VertexBuffer> vertexBuffer,
      int streamFrequencyToken,
      int startVertex
    ) override;
    void SetBufferIndices(std::shared_ptr<IndexBuffer> indexBuffer) override;
    void SetFogState(bool enable, const Matrix* projection, float fogStart, float fogEnd, int fogColor) override;
    void SetWireframeState(bool enabled) override;
    void SetColorWriteState(bool writeColor, bool writeAlpha) override;
    void DrawIndexedPrimitive(const DrawIndexedContext* context) override;
    void DrawPrimitive(const DrawContext* context) override;
    void BeginTechnique() override;
    void EndTechnique() override;
    bool GetRuntimeInfo(DeviceRuntimeInfo& out) override;
    void GetAdapterNames(std::vector<std::string>& outNames) const override;

    // GPU-driven additions (GpuDrivenVulkan.cpp)
    [[nodiscard]] std::uint32_t GetGpuDrivenFeatures() const override;
    [[nodiscard]] std::uint32_t GetGpuDrivenVerified() const override;
    std::shared_ptr<GpuBuffer> CreateGpuBuffer(const GpuBufferDesc& desc) override;
    void UpdateGpuBuffer(GpuBuffer& buffer, std::uint32_t firstElement, std::uint32_t count, const void* data) override;
    std::shared_ptr<GpuProgram> CreateGpuProgram(const GpuProgramDesc& desc) override;
    void DrawGpuProgram(const GpuDrawCall& call) override;
    void DispatchGpuProgram(const GpuDispatch& dispatch) override;
    void BeginProfileRegion(std::uint32_t region) override;
    void EndProfileRegion(std::uint32_t region) override;
    bool ReadGpuBuffer(GpuBuffer& buffer, std::uint32_t firstElement, std::uint32_t count, void* out) override;
    void ReleaseBufferCopy(VertexBuffer& buffer) override;
    void ReleaseBufferCopy(IndexBuffer& buffer) override;
    void CopyWrittenOnly(VertexBuffer& buffer) override;
    void PrepareToRead(RenderTarget& target) override;
    void CopyLockedRangeOnly(VertexBuffer& buffer) override;
    void CopyLockedRangeOnly(IndexBuffer& buffer) override;
    bool CopyDepthStencil(DepthStencilTarget& destination, DepthStencilTarget& source) override;
    bool CopyVertexBufferRegion(
      VertexBuffer& destination,
      std::uint32_t destinationOffset,
      VertexBuffer& source,
      std::uint32_t sourceOffset,
      std::uint32_t byteCount
    ) override;
    /** Destroys a GPU program's modules and pipelines once the GPU is done with them. */
    void RetireProgram(GpuProgramVulkan& program);
    // Ray tracing (RayTracingVulkan.cpp)
    RayGeometryId CreateRayGeometry(const RayGeometryDesc& desc) override;
    void DestroyRayGeometry(RayGeometryId geometry) override;
    bool SetRayInstances(
      const RayInstance* instances,
      std::uint32_t count,
      const std::shared_ptr<Texture>* textures,
      std::uint32_t textureCount
    ) override;

    // effects::PassBinder
    void BindPass(effects::EffectProgram& program, std::uint32_t technique, std::uint32_t pass) override;
    void UnbindPass() override;

    [[nodiscard]] bool SupportsVertexTextureFormat(std::uint32_t textureFormat);

    // ---- services for the resources ----------------------------------------
    [[nodiscard]] VkDevice Native() const noexcept
    {
      return mDevice;
    }
    [[nodiscard]] std::recursive_mutex& Mutex() noexcept
    {
      return mMutex;
    }
    [[nodiscard]] std::uint64_t RecordingSerial() const noexcept
    {
      return mSubmittedSerial + 1U;
    }
    /** The image of swap chain `swapChain` the frame draws into. */
    [[nodiscard]] std::uint32_t AcquiredImage(std::uint32_t swapChain);
    /** Whether swap chain `swapChain` has an image the frame draws into (not after a failed acquire). */
    [[nodiscard]] bool HasAcquiredImage(std::uint32_t swapChain) const noexcept;

    [[nodiscard]] vulkan::UploadAllocation AllocateUpload(VkDeviceSize bytes, VkDeviceSize alignment);
    [[nodiscard]] vulkan::TrackedBuffer CreateDeviceBuffer(
      VkDeviceSize bytes,
      VkBufferUsageFlags usage,
      VkMemoryPropertyFlags memory = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT
    );
    void UploadBuffer(vulkan::TrackedBuffer& destination, VkDeviceSize offset, const void* data, VkDeviceSize bytes);
    /** Uploads one level of one layer; `data` holds tightly packed rows (blocks for BC formats). */
    void UploadImageLevel(
      vulkan::TrackedImage& destination,
      DXGI_FORMAT format,
      std::uint32_t level,
      std::uint32_t layer,
      const void* data
    );
    void ReadImageLevel(
      vulkan::TrackedImage& source,
      DXGI_FORMAT format,
      std::uint32_t level,
      std::uint32_t layer,
      std::vector<std::uint8_t>& bytes
    );
    void ReadImage(vulkan::TrackedImage& source, DXGI_FORMAT format, imaging::Image& image);
    /** Destroys the image (and its view) once the GPU is done with the commands recorded so far. */
    void Retire(vulkan::TrackedImage& image, VkImageView view);
    void Retire(vulkan::TrackedBuffer& buffer);

  private:
    struct RenderState
    {
      effects::BlendDesc blend;
      float blendFactor[4]{};
      std::uint32_t sampleMask = 0xFFFFFFFFU;
      effects::DepthStencilDesc depthStencil;
      std::uint32_t stencilRef = 0;
      effects::RasterizerDesc rasterizer;
    };

    struct BoundPass
    {
      bool valid = false;
      effects::EffectProgram* program = nullptr;
      const effects::CompiledEntry* vertexShader = nullptr;
      const effects::CompiledEntry* pixelShader = nullptr;
      const effects::CompiledEntry* hullShader =
        nullptr; // Added in our engine implementation: a tessellated pass (both set)
      const effects::CompiledEntry* domainShader = nullptr;
      RenderState state;
      VkDescriptorSet textures = VK_NULL_HANDLE;
      VkDescriptorSet constants = VK_NULL_HANDLE;
      std::uint32_t constantsOffset = 0;          // ren_VulkanDynamicConstants: the bind offset in `constants`
      const std::uint8_t* constantsCpu = nullptr; // the same snapshot, CPU side (upload memory)
      std::uint32_t constantsBytes = 0;
      std::uint64_t constantsSerial = 0;                             // the submission whose upload memory holds it
      const std::vector<effects::TextureBinding>* sampled = nullptr; // in the effect's state
    };

    struct ProgramState;

    struct SwapChain
    {
      VkSurfaceKHR surface = VK_NULL_HANDLE;
      VkSwapchainKHR swapchain = VK_NULL_HANDLE;
      VkFormat format = VK_FORMAT_UNDEFINED;
      VkExtent2D extent{};
      VkPresentModeKHR presentMode = VK_PRESENT_MODE_FIFO_KHR;
      VkSurfaceTransformFlagBitsKHR preTransform = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR; // SwapChainPreTransform's
      std::vector<VkImage> images;
      std::vector<VkSemaphore> renderFinished; // one per image
      std::uint32_t acquired = 0;
      bool hasImage = false;
      bool acquireWaitPending = false; // the next submission waits for the acquire
      // Added in our engine implementation (`ren_VulkanScaledPresent`): the head draws into an image of its
      // own at the size the engine made it, and Present copies that into the acquired image, scaled to the
      // window. The swap chain can then follow the window's size while the engine's targets keep theirs, as
      // on Direct3D 12.
      bool scaled = false;
      std::uint32_t headWidth = 0; // the size the engine draws the head at
      std::uint32_t headHeight = 0;
      // Out of date for the window, or suboptimal where SuboptimalSwapChainIsStale says so: made again at the
      // window's size before the next acquire.
      bool stale = false;
      // The surface went (VK_ERROR_SURFACE_LOST_KHR from an acquire, a present or a surface query), or no swap
      // chain could be made again for it: TestCooperativeLevel lets go of it and takes the next. It goes with the
      // surface (DestroySwapChain).
      bool surfaceLost = false;
      void* window = nullptr;
    };

    struct Frame
    {
      VkCommandPool pool = VK_NULL_HANDLE;
      std::vector<VkCommandBuffer> buffers;
      std::uint32_t used = 0;
      std::uint64_t serial = 0;
      std::vector<VkDescriptorPool> descriptorPools;
      std::uint32_t descriptorPool = 0;
      std::vector<VkSemaphore> acquire;       // one per swap chain
      std::vector<VkDescriptorPool> gpuPools; // GPU-driven sets (GpuDrivenVulkan.cpp)
      std::uint32_t gpuPool = 0;
      /// ren_VulkanDynamicConstants: one dynamic constant set per (upload page, range), from this frame's pools.
      struct ConstantSetEntry
      {
        std::uint64_t page = 0; // the upload page's id: a page made after one was destroyed can take its handle
        VkDeviceSize range = 0;
        VkDescriptorSet set = VK_NULL_HANDLE;
      };
      std::vector<ConstantSetEntry> constantSets;
    };

    struct Garbage
    {
      std::uint64_t serial = 0;
      VkImage image = VK_NULL_HANDLE;
      VkImageView view = VK_NULL_HANDLE;
      VkBuffer buffer = VK_NULL_HANDLE;
      vulkan::Allocation memory;
    };

    void CreateInstance();
    void PickPhysicalDevice(std::int32_t adapter);
    void CreateLogicalDevice();
    void CreateFrames();
    void CreateLayouts();
    void CreateNullImages();
    void CreateSwapChains(const DeviceContext& context);
    /** False when the window has no area (minimised): the swap chain is left as it is. */
    bool CreateSwapChain(SwapChain& swapChain, std::uint32_t width, std::uint32_t height);
    /** The present modes to try for the swap chain, best first (vsync asks for FIFO only); FIFO is always last. */
    [[nodiscard]] std::vector<VkPresentModeKHR> SelectPresentModes(const SwapChain& swapChain) const;
    /** The extent a swap chain made now would get; 0 x 0 for a minimised window. */
    [[nodiscard]] VkExtent2D SurfaceExtent(const SwapChain& swapChain, std::uint32_t width, std::uint32_t height) const;
    void DestroySwapChain(SwapChain& swapChain, bool keepSurface) noexcept;
    /** Makes the head's surface, once its window has one (VulkanSurface.h's WaitForWindowSurface). */
    void TakeSurface(SwapChain& swapChain);
    /**
     * A stale scaled swap chain made again at the window's current size; false while the window has no area, and
     * when the surface went or refused the swap chain (surfaceLost, the swap chain destroyed).
     */
    bool RecreateStaleSwapChain(SwapChain& swapChain);
    /**
     * Copies a scaled head's image into its acquired swap-chain image and leaves that ready to present. `keepShape`:
     * the image keeps its shape in one of another, with black bars beside it, instead of filling it.
     */
    void CopyHeadToSwapChain(vulkan::TrackedImage& head, SwapChain& swapChain, bool keepShape);
    /**
     * Whether a scaled head's swap chain that an acquire or a present answered VK_SUBOPTIMAL_KHR is made again
     * (VulkanSwapChain.h's RemakeSuboptimalSwapChain); also when its surface does not say what it supports.
     */
    [[nodiscard]] bool SuboptimalSwapChainIsStale(const SwapChain& swapChain);
    /** A device-local colour image with a view, usable as a target, a texture and a copy source or destination. */
    RenderTargetVulkan::Buffer CreateColorTargetImage(VkFormat format, std::uint32_t width, std::uint32_t height);
    /** The heads' targets. `sizes`: the size asked for each head; none at the start, when it is its window's. */
    void CreateRenderTargets(const std::vector<VkExtent2D>& sizes = {});
    void BindDefaultOutput();
    void ReleaseRenderTargets() noexcept;
    /** A back buffer target's buffers for a swap chain's images: one empty buffer of their size without any. */
    [[nodiscard]] std::vector<RenderTargetVulkan::Buffer> SwapChainBuffers(const SwapChain& swapChain);
    /** Points a head that draws into its swap chain's images at the ones it has now (TestCooperativeLevel). */
    void RebindSwapChainImages(std::size_t headIndex);
    /** TestCooperativeLevel: lets go of a head's surface and swap chain; AttachSurface takes the next ones. */
    void ReleaseSurface(std::size_t headIndex);
    /**
     * TestCooperativeLevel: makes a head without a surface its window's next one and a swap chain for it. True when the
     * head has both; false while the window has none, is minimised.
     */
    [[nodiscard]] bool AttachSurface(std::size_t headIndex);
    void CheckAvailableFormats(DeviceContext* context);
    void Shutdown() noexcept;
    void ResetState();

    /**
     * The result of a call the frame stands on: getting, beginning, ending, submitting or waiting for a command buffer,
     * and VK_ERROR_DEVICE_LOST from an acquire or a present.
     */
    void CheckFrame(int line, VkResult result, const char* during);
    /** Logs what the driver says the GPU faulted on, when a lost device has VK_EXT_device_fault. */
    void ReportDeviceFault() noexcept;
    void BeginCommandBuffer();
    /** A command buffer of the frame's pool, begun. */
    [[nodiscard]] VkCommandBuffer NextCommandBuffer();
    /**
     * The commands that run before the frame's own (ren_VulkanWorkAhead), for work on buffers that all say
     * `MayGoAhead`. They start after everything submitted before; `wait` puts the next one after those already there.
     */
    [[nodiscard]] VkCommandBuffer WorkAhead(bool wait);
    void Submit(bool wait, bool present);
    void WaitForSerial(std::uint64_t serial);
    void CollectCompleted();
    void AcquireNextImages();

    /** The views the bound targets are drawn in through, null for one there isn't, and a pass's size. */
    struct PassTargets
    {
      VkImageView color = VK_NULL_HANDLE;
      VkImageView depth = VK_NULL_HANDLE;
      vulkan::TrackedImage* colorImage = nullptr;
      vulkan::TrackedImage* depthImage = nullptr;
      std::uint32_t width = 1U;
      std::uint32_t height = 1U;
    };

    [[nodiscard]] PassTargets BoundTargets();
    /** Whether the pass that is being recorded draws in `targets`. */
    [[nodiscard]] bool RendersTo(const PassTargets& targets) const noexcept;
    void EndRendering();
    /**
     * Begins a pass in the bound targets unless one goes on there; a new one begins with `clear`, when given.
     * `writesDepth`: what comes next writes depth or stencil, which a pass that was begun without it doesn't store.
     */
    void BeginRendering(bool writesDepth, const vulkan::PassClear* clear = nullptr);
    /** Puts an attachment into its layout, or orders its writes before those of the pass that comes. */
    void PrepareAttachment(vulkan::TrackedImage* image, VkImageLayout layout);
    /** Notes the clear of an image that a pass's area is all of; false where it can't be only noted. */
    [[nodiscard]] static bool
    NoteClear(vulkan::TrackedImage& image, const PassTargets& targets, const vulkan::PassClear& clear);
    /** Writes a clear that was only noted into the image's memory, for a use other than a pass. */
    void StoreClear(vulkan::TrackedImage& image);
    void Transition(vulkan::TrackedImage& image, VkImageLayout layout);
    /** To TRANSFER_DST for a copy into `image`, or a barrier after the transfer write that left it there. */
    void TransitionForTransferWrite(vulkan::TrackedImage& image);
    void TransitionSampled(const std::vector<effects::TextureBinding>& bindings);
    void TransferBarrier(VkCommandBuffer commands);
    void TransferBarrier()
    {
      TransferBarrier(mCommands);
    }
    /** Makes the transfer writes recorded so far visible to the host, for a readback the next submission waits for. */
    void HostReadBarrier();

    [[nodiscard]] ProgramState& StateFor(effects::EffectProgram& program);
    [[nodiscard]] VkDescriptorSet AllocateSet(VkDescriptorSetLayout layout);
    [[nodiscard]] VkDeviceSize ConstantAlignment() const noexcept;
    /** A set 1 ($Globals) descriptor set reading `bytes` of `upload`. */
    /** A set for $Globals in `upload`; with dynamic constants `offset` is the bind offset, otherwise 0. */
    [[nodiscard]] VkDescriptorSet
    ConstantSet(const vulkan::UploadAllocation& upload, VkDeviceSize bytes, std::uint32_t& offset);
    /** Binds set 1 (the pass's $Globals) with the layout and offset of the frame's constant mode. */
    void BindConstantSet(VkDescriptorSet set, std::uint32_t offset);
    [[nodiscard]] VkPipelineLayout EffectPipelineLayout() const noexcept
    {
      return mDynamicConstants ? mDynamicPipelineLayout : mPipelineLayout;
    }
    /**
     * Copies the bound pass's constant snapshot into the submission now being recorded; called after a submission,
     * before CollectCompleted can hand out the upload memory the snapshot was taken into.
     */
    void CarryBoundPass();
    [[nodiscard]] VkSampler SamplerFor(const effects::SamplerDesc& desc);
    [[nodiscard]] VkShaderModule ModuleFor(const effects::CompiledEntry& entry, const effects::CompiledEntry* vertex);
    [[nodiscard]] const effects::SpirvInterface& InterfaceOf(const effects::CompiledEntry& entry);
    [[nodiscard]] VkPipeline PipelineFor(const BoundPass& pass, VkPrimitiveTopology topology);
    struct PipelineInputs;
    struct PipelineJob;
    /** The key of mPipelines and mPendingPipelines. */
    [[nodiscard]] std::string PipelineKey(const PipelineInputs& inputs) const;
    /** The pipeline `inputs` describe, ready to build; `pass` has their shaders and program. */
    [[nodiscard]] std::shared_ptr<PipelineJob> MakePipelineJob(const PipelineInputs& inputs, const BoundPass& pass);
    [[nodiscard]] std::future<VkPipeline> BuildInBackground(std::shared_ptr<PipelineJob> job);
    /** Added in our engine implementation (ren_PipelineList): `inputs` with the shaders of `pass`, for any device. */
    [[nodiscard]] ListedPipeline DescribePipeline(const PipelineInputs& inputs, const BoundPass& pass) const;
    /** Added in our engine implementation: blames a build that takes the process's memory (PipelineBuildWatch.h). */
    void WatchPipelineBuilds();
    /** Added in our engine implementation (ren_PipelineList): starts the next listed builds, once a frame. */
    void BuildListedPipelines();
    /** Whether the device can draw to `format`, or there is none. */
    [[nodiscard]] bool CanDrawTo(VkFormat format, VkFormatFeatureFlags feature) const;
    [[nodiscard]] bool PrepareDraw(std::uint32_t topologyToken, bool indexed);
    [[nodiscard]] VkImageView
    TargetView(VkFormat& format, vulkan::TrackedImage*& image, std::uint32_t& width, std::uint32_t& height);
    /** Whether the bound colour target is a back buffer whose head has no image (TestCooperativeLevel). */
    [[nodiscard]] bool TargetIsImagelessBackBuffer();
    void Trace(const char* format, ...);
    void DumpBackBufferIfDue();
    void LogMemoryIfDue();
    // ---- GPU-driven programs (GpuDrivenVulkan.cpp) ------------------------------
    void CreateGpuDrivenObjects();
    void ReleaseGpuDrivenObjects() noexcept;
    /**
     * Writes one descriptor set (b0 uploaded, t0..t5, u0..u1, s0) for a GPU-driven call, and notes its buffers as
     * worked with, `ahead` of the frame or in its order.
     */
    [[nodiscard]] VkDescriptorSet
    PrepareGpuBindings(const GpuBindings& bindings, GpuSampler sampler, bool compute, bool ahead);
    /** Whether a dispatch with these bindings can run before the frame's own commands (ren_VulkanWorkAhead). */
    [[nodiscard]] bool DispatchMayGoAhead(const GpuBindings& bindings);
    [[nodiscard]] VkPipeline GpuPipelineFor(GpuProgramVulkan& program);
    /** A full memory barrier: what the GPU-driven call wrote is visible to everything after it. */
    void GpuWriteBarrier();
    /** Closes the frame's timestamps (before the frame's last submission) and collects finished frames. */
    void EndProfileFrame();
    void CollectProfileFrames();

    void CopyImage(
      vulkan::TrackedImage& source,
      vulkan::TrackedImage& destination,
      const RECT* sourceRect,
      const RECT* destinationRect,
      bool scale
    );

    // ---- core objects --------------------------------------------------------
    int mCurThreadId = 0;
    fa::vector<fa::string> mLog{};
    DeviceContext mDeviceContext{DeviceApi::Unset};
    std::recursive_mutex mMutex;
    VkInstance mInstance = VK_NULL_HANDLE;
    VkDebugUtilsMessengerEXT mMessenger = VK_NULL_HANDLE;
    VkPhysicalDevice mPhysical = VK_NULL_HANDLE;
    VkPhysicalDeviceProperties mProperties{};
    std::vector<VkPhysicalDevice> mPhysicalDevices;
    VkDevice mDevice = VK_NULL_HANDLE;
    std::uint32_t mQueueFamily = 0;
    VkQueue mQueue = VK_NULL_HANDLE;
    VkSemaphore mTimeline = VK_NULL_HANDLE;
    std::uint64_t mSubmittedSerial = 0;
    bool mAnisotropy = false;
    bool mBlockCompression = false; // BC textures; without, BC1 to BC3 decode on the CPU (CreateTexture)
    bool mWireframeSupported = false;
    bool mTessellationSupported = false; // Added in our engine implementation: tessellated passes draw only with it
    bool mDepthBiasClamp = false;        // the depthBiasClamp feature: pipelines keep the rasterizer state's clamp
    bool mMemoryBudget = false;          // VK_EXT_memory_budget enabled
    PFN_vkGetDeviceFaultInfoEXT mDeviceFaultInfo = nullptr; // VK_EXT_device_fault enabled
    bool mSetUp = false;     // Setup is done: a failed frame ends the program (CheckFrame)
    std::string mDriverName; // VkPhysicalDeviceDriverProperties driverName + driverInfo
    VkFormat mDepthStencilFormat = VK_FORMAT_D24_UNORM_S8_UINT;

    vulkan::MemoryAllocator mMemory;
    vulkan::UploadAllocator mUpload;
    Frame mFrames[vulkan::kFramesInFlight];
    std::uint32_t mFrameIndex = 0;
    std::uint64_t mFrameCount = 0;
    VkCommandBuffer mCommands = VK_NULL_HANDLE;
    VkCommandBuffer mAhead = VK_NULL_HANDLE; ///< submitted before mCommands; null without work for it (WorkAhead)
    std::vector<Garbage> mGarbage;

    VkDescriptorSetLayout mTextureLayout = VK_NULL_HANDLE;
    VkDescriptorSetLayout mConstantLayout = VK_NULL_HANDLE;
    VkPipelineLayout mPipelineLayout = VK_NULL_HANDLE;
    // Added in our engine implementation (ren_VulkanDynamicConstants): set 1 as a dynamic uniform buffer,
    // bound with an offset.
    VkDescriptorSetLayout mDynamicConstantLayout = VK_NULL_HANDLE;
    VkPipelineLayout mDynamicPipelineLayout = VK_NULL_HANDLE;
    bool mDynamicConstants = false; ///< latched from gVulkanDynamicConstants between frames
    VkPipelineCache mPipelineCache = VK_NULL_HANDLE;
    vulkan::PipelineCacheFile mPipelineCacheFile; // its file in the shader cache (gPipelineDiskCache)
    vulkan::TrackedImage mNullImages[3];          // 2D, cube, 3D
    VkImageView mNullViews[3]{};
    vulkan::TrackedBuffer mZeroBuffer; // feeds the vertex inputs a format lacks
    VkSampler mDefaultSampler = VK_NULL_HANDLE;
    std::map<std::string, VkSampler> mSamplers;
    std::unordered_map<std::uint64_t, VkShaderModule> mModules;
    std::map<std::pair<std::uint64_t, std::uint64_t>, VkShaderModule> mLinkedModules;
    std::unordered_map<std::uint64_t, effects::SpirvInterface> mInterfaces;
    std::unordered_map<std::string, VkPipeline> mPipelines;
    // Added in our engine implementation (ren_AsyncPipelines, scfa/gal/PipelineDefer.h): pipelines building on
    // worker threads, by key.
    std::unordered_map<std::string, std::future<VkPipeline>> mPendingPipelines;
    void CollectPendingPipelines() noexcept;
    // Added in our engine implementation (ren_PipelineList, scfa/gal/PipelineList.h): the listed pipelines' builds
    // have their own places, so that they never keep a draw's from starting.
    PipelineList mPipelineList;
    PipelineBuildWatch mBuildWatch;
    std::mutex mOneBuild; // kOnePipelineAtATime
    std::chrono::steady_clock::time_point mBuildsWatched{};
    std::int32_t mListFidelity = -1; // what mPipelineList was sorted for
    std::unordered_map<std::string, std::future<VkPipeline>> mListedPipelines;
    std::unordered_map<std::string, std::weak_ptr<effects::EffectProgram>> mListPrograms; // by the effect's file name
    std::chrono::steady_clock::time_point mListStarted{};
    std::uint32_t mListedBuilds = 0;               // since mListStarted
    std::atomic<std::uint32_t> mSlowestBuildMs{0}; // of all pipelines since the device was made
    /** Everything mPipelines' string key is built from; see PipelineMemo. */
    struct PipelineInputs
    {
      std::uint64_t vertexKey;
      std::uint64_t pixelKey;
      std::uint64_t hullKey; // 0 when the pass is not tessellated
      std::uint64_t domainKey;
      std::uint32_t format;
      std::uint32_t sampleMask;
      std::uint32_t strides[16];
      effects::BlendDesc blend;
      effects::DepthStencilDesc depth;
      effects::RasterizerDesc rasterizer;
      VkFormat colorFormat;
      VkFormat depthFormat;
      VkPrimitiveTopology topology;
      VkPipelineLayout layout;
    };
    PipelineMemo<PipelineInputs, VkPipeline> mPipelineMemo;

    // ---- heads ---------------------------------------------------------------
    std::vector<SwapChain> mSwapChains;
    vulkan::SurfaceLifecycle mSurfaceLifecycle; // TestCooperativeLevel's rules for the heads' window surfaces
    std::vector<OutputContext> mHeadOutputContexts;
    std::shared_ptr<PipelineStateVulkan> mPipelineState;
    WindowsCursor mCursor;

    // ---- state ---------------------------------------------------------------
    RenderState mCurrent;
    BoundPass mPass;
    std::uint8_t mColorWriteMask = 0x0F;
    bool mWireframe = false;
    D3DVIEWPORT9 mViewport{};
    std::uint32_t mBoundFormat = 0xFFFFFFFFU;
    struct StreamBinding
    {
      std::shared_ptr<VertexBuffer> buffer;
      std::uint32_t offset = 0;
      std::uint32_t stride = 0;
    };
    StreamBinding mStreams[16];
    std::int32_t mStreamFrequencies[16]{};
    std::uint32_t mDrawInstanceLimit = ~0U; ///< set by PrepareDraw: the instances the bound instance streams hold
    std::shared_ptr<IndexBuffer> mIndexBuffer;
    bool mPreparingDraw = false;

    // Dynamic rendering: what the open rendering scope draws into.
    bool mRendering = false;
    bool mPassDropsDepth = false; ///< the pass doesn't store its depth, which no draw of it has written
    VkImageView mRenderingColor = VK_NULL_HANDLE;
    VkImageView mRenderingDepth = VK_NULL_HANDLE;
    std::uint32_t mRenderingWidth = 0;
    std::uint32_t mRenderingHeight = 0;
    bool mViewportDirty = true;

    // ---- GPU-driven programs -------------------------------------------------
    std::uint32_t mGpuFeatures = 0U;

    // ---- ray tracing (RayTracingVulkan.cpp) -----------------------------------
    struct RayBuffer
    {
      VkBuffer buffer = VK_NULL_HANDLE;
      VkDeviceMemory memory = VK_NULL_HANDLE;
      VkDeviceSize size = 0U;
      VkDeviceAddress address = 0U;
      std::uint8_t* mapped = nullptr;
    };
    struct RayRange
    {
      std::uint32_t chunk = 0U;
      VkDeviceSize offset = 0U;
      VkDeviceSize bytes = 0U;
    };
    struct RayChunk
    {
      RayBuffer buffer;
      std::map<VkDeviceSize, VkDeviceSize> holes; // offset -> bytes
    };
    struct RayInputChunk
    {
      RayBuffer buffer;
      VkDeviceSize used = 0U;
      std::uint64_t serial = 0U;
    };
    struct RayGeometryVulkan
    {
      VkAccelerationStructureKHR structure = VK_NULL_HANDLE;
      VkDeviceAddress address = 0U;
      RayRange range;
      // Added in our engine implementation (ren_RayAlphaMeshes): where an alpha-tested piece's indices and texture
      // coordinates sit in mRayAttributes; ~0 for an opaque piece.
      VkDeviceSize indexOffset = ~0ULL;
      VkDeviceSize uvOffset = ~0ULL;
    };
    struct RayGarbage
    {
      std::uint64_t serial = 0U;
      VkAccelerationStructureKHR structure = VK_NULL_HANDLE;
      RayBuffer buffer;
      RayRange range;
      VkDescriptorSet set = VK_NULL_HANDLE;
      std::vector<std::shared_ptr<Texture>> textures; // a retired set's alpha textures
    };
    [[nodiscard]] bool CreateRayBuffer(VkDeviceSize bytes, VkBufferUsageFlags usage, bool host, RayBuffer& out);
    void DestroyRayBuffer(RayBuffer& buffer) noexcept;
    void RetireRay(VkAccelerationStructureKHR structure, const RayBuffer& buffer, VkDescriptorSet set);
    void CollectRayGarbage(bool all);
    [[nodiscard]] bool RayArenaAllocate(VkDeviceSize bytes, RayRange& out);
    void RayArenaFree(const RayRange& range);
    [[nodiscard]] std::uint8_t*
    RayInput(VkDeviceSize bytes, VkDeviceAddress& address, VkBuffer* buffer = nullptr, VkDeviceSize* offset = nullptr);
    [[nodiscard]] bool EnsureRayScratch(VkDeviceSize bytes);
    void RayBarrier(
      VkPipelineStageFlags2 sourceStages,
      VkAccessFlags2 sourceAccess,
      VkPipelineStageFlags2 destinationStages,
      VkAccessFlags2 destinationAccess
    );
    void CreateRayTracingObjects();
    void ReleaseRayTracingObjects() noexcept;
    bool BuildRayScene();

    bool mRayTracingHardware = false; // ray queries are there, set up (mRayQuery) or not
    bool mRayQuery = false;
    VkDescriptorSetLayout mRayLayout = VK_NULL_HANDLE;
    // mRayLayout's bindings (CreateLayouts), which the pipeline layouts that hold it count against the limits;
    // none without ray queries.
    std::vector<VkDescriptorSetLayoutBinding> mRaySceneBindings;
    VkDescriptorPool mRayPool = VK_NULL_HANDLE;
    VkDescriptorSet mRaySet = VK_NULL_HANDLE;
    // Added in our engine implementation (ren_RayAlphaMeshes): set 2's bindings 1-4 (RayTracingVulkan.cpp
    // WriteRaySet): the alpha-tested pieces' indices and texture coordinates (host-visible storage buffer), one record
    // per scene instance (index offset, uv offset, texture slot, 1 when alpha-tested), their textures, a linear
    // wrapping sampler.
    RayBuffer mRayAttributes;
    std::vector<RayBuffer> mRayAttributesOld; // grown out of; retired once set 2 no longer points at them
    VkDeviceSize mRayAttributesUsed = 0U;
    std::vector<std::uint32_t> mRayRecords;
    std::vector<std::shared_ptr<Texture>> mRayTextures;
    std::vector<std::shared_ptr<Texture>> mRaySetTextures;
    VkSampler mRaySampler = VK_NULL_HANDLE;
    RayInputChunk* mRayRecordsChunk = nullptr;
    bool AppendRayAttributes(const void* data, VkDeviceSize bytes, VkDeviceSize& offset);
    /** A new set 2 for the current scene, records and textures; the previous one is retired. */
    bool WriteRaySet();
    VkAccelerationStructureKHR mTlas = VK_NULL_HANDLE;
    RayBuffer mTlasBuffer;
    RayBuffer mRayScratch;
    VkDeviceSize mRayScratchAlignment = 256U;
    std::vector<RayChunk> mRayChunks;
    std::deque<RayInputChunk> mRayInputs;
    RayInputChunk* mRayInputCurrent = nullptr;
    std::vector<RayGarbage> mRayGarbage;
    std::unordered_map<RayGeometryId, RayGeometryVulkan> mRayGeometries;
    RayGeometryId mNextRayGeometry = 1U;
    std::vector<VkAccelerationStructureInstanceKHR> mRayInstances;
    // The top-level structure is kept while nothing it was built from changed: the instance list, the records and
    // the textures of the last build, and a count of the pieces made or destroyed since (a piece's memory can be
    // reused by another one at the same address, which the instance list alone would not show).
    std::uint64_t mRayGeometryChanges = 0U;
    std::uint64_t mRayBuiltChanges = ~0ULL;
    std::vector<VkAccelerationStructureInstanceKHR> mRayBuiltInstances;
    std::vector<std::uint32_t> mRayBuiltRecords;
    std::vector<std::shared_ptr<Texture>> mRayBuiltTextures;
    VkDescriptorSetLayout mGpuSetLayout = VK_NULL_HANDLE;
    VkDescriptorSetLayout mGpuEmptySetLayout = VK_NULL_HANDLE; // set 1 of mGpuPipelineLayout, which no program uses
    VkPipelineLayout mGpuPipelineLayout = VK_NULL_HANDLE;
    VkSampler mGpuSamplers[3]{};          // by GpuSampler
    vulkan::TrackedBuffer mGpuNullBuffer; // unbound t0..t3 and u0..u1

    struct TimedRegion
    {
      std::uint32_t region = 0U;
      std::uint32_t pair = 0U;
    };
    struct ProfileFrame
    {
      std::vector<TimedRegion> regions;
      std::uint32_t usedPairs = 0U; // pair 0 is the frame itself
      std::uint64_t serial = 0U;
      bool open = false;
      bool pending = false;
    };
    static constexpr std::uint32_t kProfileFrames = 4U;
    static constexpr std::uint32_t kMaxTimedRegionsPerFrame = 160U;
    VkQueryPool mTimestampPool = VK_NULL_HANDLE;
    double mTimestampToMilliseconds = 0.0;
    ProfileFrame mProfileFrames[kProfileFrames];
    std::uint32_t mProfileFrame = 0U;
    std::vector<std::uint32_t> mOpenRegions;

    // ---- diagnostics ---------------------------------------------------------
    std::uint32_t mFrameNumber = 0;
    bool mTracing = false;
    DWORD mFirstDumpTick = 0;
    DWORD mLastDumpTick = 0;
    std::uint32_t mSkippedDraws = 0;
    bool mPipelineDeferred = false; // PipelineFor's last null was a deferral
  };
} // namespace scfa::gal
