// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
// Added in our engine implementation: the Vulkan gal device.

#include "DeviceVulkan.h"
#include "platform/EnvNames.h"

#include <psapi.h> // the POSIX shim provides it too

#include <algorithm>
#include <bit>
#include <cctype>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>
#include <type_traits>
#include <vector>

#if SCFA_PLATFORM_WINDOWS
#include <d3dcompiler.h>
#include <wrl/client.h>
#else
// The Linux client (issue #255): effects are preprocessed by DXC's preprocessor, not D3DPreprocess.
#include "platform/posix/dxc/DxcGlue.h"
#endif

#include "platform/PictureFit.h"
#include "scfa/core/utils/Global.h"
#include "scfa/core/utils/Logging.h"
#include "scfa/gal/backends/common/AdapterPick.h"
#include "scfa/gal/backends/common/BackendErrors.h"
#include "scfa/gal/backends/common/BlockCompression.h"
#include "scfa/gal/backends/common/CopyRegion.h"
#include "scfa/gal/backends/common/DynamicResolution.h"
#include "scfa/gal/backends/common/ImageCodec.h"
#include "scfa/gal/backends/common/ImageCodecDirectXTex.h"
#include "scfa/gal/backends/common/RuntimeInfo.h"
#include "scfa/gal/backends/d3d11/D3D11VertexLayouts.h"
#include "scfa/gal/backends/d3d11/EffectSourceD3D11.h"
#include "scfa/gal/backends/dxgi/DxgiFormats.h"
#include "scfa/gal/CubeRenderTargetContext.hpp"
#include "scfa/gal/CursorContext.hpp"
#include "scfa/gal/DepthStencilTargetContext.hpp"
#include "scfa/gal/DrawContext.hpp"
#include "scfa/gal/DrawIndexedContext.hpp"
#include "scfa/gal/DrawStatistics.h"
#include "scfa/gal/EffectContext.hpp"
#include "scfa/gal/EffectMacro.hpp"
#include "scfa/gal/effects/RayTracedShadows.h"
#include "scfa/gal/effects/ShadowCascades.h"
#include "scfa/gal/effects/TextureFiltering.h"
#include "scfa/gal/Error.hpp"
#include "scfa/gal/Head.hpp"
#include "scfa/gal/IndexBufferContext.hpp"
#include "scfa/gal/PipelineDefer.h"
#include "scfa/gal/PlacedResources.h"
#include "scfa/gal/RenderProfiler.h"
#include "scfa/gal/RenderTargetContext.hpp"
#include "scfa/gal/TextureContext.h"
#include "scfa/gal/VertexBufferContext.hpp"
#include "Vulkan11.h"
#include "VulkanFrameFailure.h"
#include "VulkanAttachmentBarrier.h"
#include "VulkanLimits.h"
#include "VulkanSurface.h"
#include "VulkanSwapChain.h"

namespace scfa::gal
{
  using backend::CheckHresult;
  using backend::ThrowError;
  using vulkan::CheckVk;
  using vulkan::Vk;

  namespace
  {
    struct MacroPair
    {
      const char* name;
      const char* value;
    };

    // Android's queue takes a picture only when the card is done with the one before it, so a slow card holds the frame
    // thread in the present, before a frame slot runs out.
    constexpr bool kPresentWaitsForCard = SCFA_PLATFORM_ANDROID != 0;

    // The Direct3D 10 effect dialect (see DeviceD3D12), plus one naming this backend.
    constexpr MacroPair kInjectedMacros[] = {
      {"technique", "technique10"},
      {"VERSION", "DIRECT3D10"},
      {"vs_1_1", "vs_4_0"},
      {"vs_1_3", "vs_4_0"},
      {"vs_1_4", "vs_4_0"},
      {"vs_2_0", "vs_4_0"},
      {"vs_3_0", "vs_4_0"},
      {"ps_1_1", "ps_4_0"},
      {"ps_1_3", "ps_4_0"},
      {"ps_1_4", "ps_4_0"},
      {"ps_2_0", "ps_4_0"},
      {"ps_2_a", "ps_4_0"},
      {"ps_2_b", "ps_4_0"},
      {"ps_3_0", "ps_4_0"},
      {"MipFilter", "Filter"},
      {"MinFilter", "Filter"},
      {"MagFilter", "Filter"},
      {"NONE", "MIN_MAG_MIP_POINT"},
      {"LINEAR", "MIN_MAG_MIP_LINEAR"},
      {"POINT", "MIN_MAG_MIP_POINT"},
      {"VULKAN", "1"},
    };

    // D3D10's primitive topology per gal token.
    constexpr VkPrimitiveTopology kTopologyByToken[15] = {
      VK_PRIMITIVE_TOPOLOGY_MAX_ENUM,
      VK_PRIMITIVE_TOPOLOGY_POINT_LIST,
      VK_PRIMITIVE_TOPOLOGY_LINE_LIST,
      VK_PRIMITIVE_TOPOLOGY_LINE_STRIP,
      VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST,
      VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP,
      VK_PRIMITIVE_TOPOLOGY_LINE_LIST_WITH_ADJACENCY,
      VK_PRIMITIVE_TOPOLOGY_LINE_STRIP_WITH_ADJACENCY,
      VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST_WITH_ADJACENCY,
      VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP_WITH_ADJACENCY,
      VK_PRIMITIVE_TOPOLOGY_MAX_ENUM,
      VK_PRIMITIVE_TOPOLOGY_POINT_LIST,
      VK_PRIMITIVE_TOPOLOGY_LINE_STRIP,
      VK_PRIMITIVE_TOPOLOGY_LINE_STRIP,
      VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST,
    };

    constexpr std::uint32_t kTextureBindings = effects::kMaxTextureSlots; // set 0, bindings 0..63
    constexpr std::uint32_t kSamplerBindings = effects::kMaxSamplerSlots; // set 0, bindings 64..127
    constexpr std::uint32_t kZeroBinding = 15U;                           // vertex binding of missing inputs

    /** Diagnostics: SCFA_GAL_VULKAN_11=1 has a device with more than Vulkan 1.1 go the way of one without. */
    [[nodiscard]] bool OnlyVulkan11()
    {
      static const char* const asked = std::getenv(SCFA_ENV("GAL_VULKAN_11"));
      return asked != nullptr && asked[0] == '1';
    }

    /** The Vulkan version the backend uses `device` with. */
    [[nodiscard]] std::uint32_t DeviceVersion(
      const VkPhysicalDevice device
    )
    {
      VkPhysicalDeviceProperties properties{};
      Vk().vkGetPhysicalDeviceProperties(device, &properties);
      return OnlyVulkan11() ? std::min(properties.apiVersion, vulkan::kOldestVulkan) : properties.apiVersion;
    }

    /** Whether a device below Vulkan 1.3 has the two things Vulkan11.h has no stand-in for. */
    [[nodiscard]] bool ServesBefore13(
      const VkPhysicalDevice device
    )
    {
      if (DeviceVersion(device) < vulkan::kOldestVulkan) {
        return false;
      }
      VkPhysicalDeviceTimelineSemaphoreFeatures timeline{};
      timeline.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_TIMELINE_SEMAPHORE_FEATURES;
      VkPhysicalDeviceScalarBlockLayoutFeatures scalar{};
      scalar.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SCALAR_BLOCK_LAYOUT_FEATURES;
      scalar.pNext = &timeline;
      VkPhysicalDeviceFeatures2 features{};
      features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
      features.pNext = &scalar;
      Vk().vkGetPhysicalDeviceFeatures2(device, &features); // a driver without them leaves them false
      return timeline.timelineSemaphore == VK_TRUE && scalar.scalarBlockLayout == VK_TRUE;
    }

    [[nodiscard]] bool CommandLineHas(
      const char* const option
    )
    {
      std::string commandLine = ::GetCommandLineA();
      std::string needle = option;
      const auto lower = [](std::string& text) {
        std::transform(text.begin(), text.end(), text.begin(), [](const unsigned char c) {
          return static_cast<char>(std::tolower(c));
        });
      };
      lower(commandLine);
      lower(needle);
      return commandLine.contains(needle);
    }

    [[nodiscard]] bool IsRgbaTexture(
      Texture& texture
    )
    {
      const DXGI_FORMAT format = static_cast<TextureVulkan&>(texture).DxgiFormat();
      return format == DXGI_FORMAT_R8G8B8A8_UNORM || format == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
    }

    /** See DeviceD3D12: plain counts, D3DSTREAMSOURCE_INDEXEDDATA | count, or an instance-data stream. */
    [[nodiscard]] std::uint32_t InstanceCount(
      const std::int32_t token
    ) noexcept
    {
      const auto bits = static_cast<std::uint32_t>(token);
      if ((bits & 0x80000000U) != 0U) {
        return 1U;
      }
      return std::max<std::uint32_t>(bits & 0x3FFFFFFFU, 1U);
    }

    // D3D11/12 enumerators (as the effect description keeps them) -> Vulkan.
    [[nodiscard]] VkBlendFactor BlendFactor(
      const std::uint8_t blend
    ) noexcept
    {
      switch (blend) {
      case 1:
        return VK_BLEND_FACTOR_ZERO;
      case 2:
        return VK_BLEND_FACTOR_ONE;
      case 3:
        return VK_BLEND_FACTOR_SRC_COLOR;
      case 4:
        return VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR;
      case 5:
        return VK_BLEND_FACTOR_SRC_ALPHA;
      case 6:
        return VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
      case 7:
        return VK_BLEND_FACTOR_DST_ALPHA;
      case 8:
        return VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA;
      case 9:
        return VK_BLEND_FACTOR_DST_COLOR;
      case 10:
        return VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR;
      case 11:
        return VK_BLEND_FACTOR_SRC_ALPHA_SATURATE;
      case 14:
        return VK_BLEND_FACTOR_CONSTANT_COLOR;
      case 15:
        return VK_BLEND_FACTOR_ONE_MINUS_CONSTANT_COLOR;
      default:
        return VK_BLEND_FACTOR_ONE;
      }
    }

    [[nodiscard]] VkBlendOp BlendOp(
      const std::uint8_t op
    ) noexcept
    {
      switch (op) {
      case 2:
        return VK_BLEND_OP_SUBTRACT;
      case 3:
        return VK_BLEND_OP_REVERSE_SUBTRACT;
      case 4:
        return VK_BLEND_OP_MIN;
      case 5:
        return VK_BLEND_OP_MAX;
      default:
        return VK_BLEND_OP_ADD;
      }
    }

    [[nodiscard]] VkCompareOp CompareOp(
      const std::uint8_t func
    ) noexcept
    {
      return (func >= 1U && func <= 8U) ? static_cast<VkCompareOp>(func - 1U) : VK_COMPARE_OP_ALWAYS;
    }

    [[nodiscard]] VkStencilOp StencilOp(
      const std::uint8_t op
    ) noexcept
    {
      return (op >= 1U && op <= 8U) ? static_cast<VkStencilOp>(op - 1U) : VK_STENCIL_OP_KEEP;
    }

    [[nodiscard]] VkSamplerAddressMode AddressMode(
      const std::uint8_t mode
    ) noexcept
    {
      switch (mode) {
      case 1:
        return VK_SAMPLER_ADDRESS_MODE_REPEAT;
      case 2:
        return VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT;
      case 4:
        return VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
      case 5:
        return VK_SAMPLER_ADDRESS_MODE_MIRROR_CLAMP_TO_EDGE;
      default:
        return VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
      }
    }

    class KeyWriter
    {
    public:
      template <class T>
      void Add(
        const T& value
      )
      {
        mKey.append(reinterpret_cast<const char*>(&value), sizeof(T));
      }
      [[nodiscard]] std::string& Key() noexcept
      {
        return mKey;
      }

    private:
      std::string mKey;
    };

    /**
     * Calls `visit` with each number a pipeline is made from besides its shaders. The lines of ren_PipelineList hold
     * them in this order.
     */
    template <class Inputs, class Visit>
    void VisitPipelineNumbers(
      Inputs& inputs,
      const Visit& visit
    )
    {
      visit(inputs.format);
      visit(inputs.topology);
      visit(inputs.colorFormat);
      visit(inputs.depthFormat);
      visit(inputs.sampleMask);
      for (auto& stride : inputs.strides) {
        visit(stride);
      }
      auto& blend = inputs.blend;
      visit(blend.alphaToCoverage);
      visit(blend.enable);
      visit(blend.srcBlend);
      visit(blend.destBlend);
      visit(blend.blendOp);
      visit(blend.srcBlendAlpha);
      visit(blend.destBlendAlpha);
      visit(blend.blendOpAlpha);
      visit(blend.writeMask);
      auto& depth = inputs.depth;
      visit(depth.depthEnable);
      visit(depth.depthWrite);
      visit(depth.depthFunc);
      visit(depth.stencilEnable);
      visit(depth.stencilReadMask);
      visit(depth.stencilWriteMask);
      for (auto* const face : {&depth.front, &depth.back}) {
        visit(face->failOp);
        visit(face->depthFailOp);
        visit(face->passOp);
        visit(face->func);
      }
      auto& rasterizer = inputs.rasterizer;
      visit(rasterizer.fillMode);
      visit(rasterizer.cullMode);
      visit(rasterizer.frontCounterClockwise);
      visit(rasterizer.depthBias);
      visit(rasterizer.depthBiasClamp);
      visit(rasterizer.slopeScaledDepthBias);
    }

    /** A listed pipeline's format: the back buffer's or the depth buffer's, which each device picks for itself. */
    constexpr VkFormat kOwnFormat = VK_FORMAT_MAX_ENUM;

    /** The stages of a listed pipeline's entry points. */
    constexpr effects::ShaderStage kListStages[4] = {
      effects::ShaderStage::Vertex,
      effects::ShaderStage::Pixel,
      effects::ShaderStage::Hull,
      effects::ShaderStage::Domain
    };

    [[nodiscard]] VkImageAspectFlags AspectOf(
      const VkFormat format
    ) noexcept
    {
      if (vulkan::IsDepthFormat(format)) {
        return VK_IMAGE_ASPECT_DEPTH_BIT | (vulkan::HasStencil(format) ? VK_IMAGE_ASPECT_STENCIL_BIT : 0U);
      }
      return VK_IMAGE_ASPECT_COLOR_BIT;
    }

    void WriteBmp(
      const char* const path,
      const imaging::Image& image
    )
    {
      if (
        image.subresources.empty() || dxgi::FormatElementBytes(image.format) != 4U ||
        dxgi::IsBlockCompressed(image.format)
      ) {
        return;
      }
      const imaging::Image::Subresource& top = image.subresources.front();
      BITMAPFILEHEADER fileHeader{};
      BITMAPINFOHEADER infoHeader{};
      infoHeader.biSize = sizeof(infoHeader);
      infoHeader.biWidth = static_cast<LONG>(top.width);
      infoHeader.biHeight = -static_cast<LONG>(top.height);
      infoHeader.biPlanes = 1;
      infoHeader.biBitCount = 32;
      infoHeader.biCompression = BI_RGB;
      fileHeader.bfType = 0x4D42;
      fileHeader.bfOffBits = sizeof(fileHeader) + sizeof(infoHeader);
      fileHeader.bfSize = fileHeader.bfOffBits + top.width * top.height * 4U;
      if (FILE* const file = std::fopen(path, "wb")) {
        std::fwrite(&fileHeader, sizeof(fileHeader), 1U, file);
        std::fwrite(&infoHeader, sizeof(infoHeader), 1U, file);
        for (std::uint32_t row = 0U; row < top.height; ++row) {
          std::fwrite(
            image.bytes.data() + top.offset + static_cast<std::size_t>(row) * top.rowPitch, 4U, top.width, file
          );
        }
        std::fclose(file);
        scfa::Logf("Vulkan: dump %s", path);
      }
    }

    VKAPI_ATTR VkBool32 VKAPI_CALL DebugMessage(
      VkDebugUtilsMessageSeverityFlagBitsEXT severity,
      VkDebugUtilsMessageTypeFlagsEXT,
      const VkDebugUtilsMessengerCallbackDataEXT* data,
      void*
    )
    {
      static std::set<std::int32_t> seen;
      static std::mutex mutex;
      const std::lock_guard<std::mutex> lock(mutex);
      if (
        severity >= VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT && data != nullptr && seen.size() < 300U &&
        seen.insert(data->messageIdNumber).second
      ) {
        scfa::Warnf("Vulkan validation: %s", (data->pMessage != nullptr) ? data->pMessage : "");
      }
      return VK_FALSE;
    }
  } // namespace

  namespace
  {
    const effects::TextureBinding kNoTextureBinding{};

    // A slot's handles are copied only when they changed: each copy is an atomic increment, and a
    // decal draw keeps all but a few of its effect's textures.
    void KeepBinding(
      effects::TextureBinding& slot,
      const effects::TextureBinding& binding
    )
    {
      if (slot.texture.get() != binding.texture.get()) {
        slot.texture = binding.texture;
      }
      if (slot.renderTarget.get() != binding.renderTarget.get()) {
        slot.renderTarget = binding.renderTarget;
      }
      if (slot.depthStencil.get() != binding.depthStencil.get()) {
        slot.depthStencil = binding.depthStencil;
      }
    }
  } // namespace

  struct DeviceVulkan::ProgramState
  {
    std::vector<VkSampler> samplers;
    int samplerAnisotropy = -1; // effects::gTextureAnisotropy the samplers were made for (ren_TextureAnisotropy)
    std::int32_t viewportParameter = -1;
    float lastViewport[4]{-1.0f, -1.0f, -1.0f, -1.0f};
    std::int32_t shadowCascadeParameter = -1; // scfa_ShadowCascades (ren_ShadowCascades)
    std::uint64_t shadowCascadeVersion = 0;
    std::int32_t rayShadowParameter = -1; // scfa_RayShadows (ren_RayTracing)
    std::uint64_t rayShadowVersion = 0;

    std::uint64_t constantsVersion = 0;
    std::uint64_t constantsSerial = 0;
    std::uint64_t constantsFrame = ~0ULL;
    VkDescriptorSet constants = VK_NULL_HANDLE;
    std::uint32_t constantsOffset = 0; // ren_VulkanDynamicConstants
    const std::uint8_t* constantsCpu = nullptr;

    std::uint64_t tableFrame = ~0ULL;
    std::uint64_t textureVersion = 0;
    const RenderTarget* tableSurface = nullptr;
    const DepthStencilTarget* tableDepth = nullptr;
    VkDescriptorSet table = VK_NULL_HANDLE;
    std::vector<effects::TextureBinding> tableBindings;
  };

  // ---------------------------------------------------------------------------
  // Construction and setup

  DeviceVulkan::DeviceVulkan()
    : mCursor(&IsRgbaTexture)
  {}

  DeviceVulkan::~DeviceVulkan()
  {
    Shutdown();
  }

  void DeviceVulkan::Shutdown() noexcept
  {
    if (mDevice != VK_NULL_HANDLE) {
      Vk().vkDeviceWaitIdle(mDevice);
    }
    ReleaseGpuDrivenObjects();
    ReleaseRayTracingObjects();
    outputContext_ = OutputContext();
    mHeadOutputContexts.clear();
    mPass = BoundPass{};
    for (StreamBinding& stream : mStreams) {
      stream = StreamBinding{};
    }
    mIndexBuffer.reset();
    mPipelineState.reset();
    mCursor.Destroy();
    if (mDevice != VK_NULL_HANDLE) {
      mSubmittedSerial = ~0ULL >> 1U; // everything retired below is complete
      for (Garbage& garbage : mGarbage) {
        garbage.serial = 0U;
      }
      CollectCompleted();
      mPipelineMemo.Clear();
      CollectPendingPipelines(); // into mPipelines, destroyed below
      for (auto& [key, pipeline] : mPipelines) {
        if (pipeline != VK_NULL_HANDLE) {
          Vk().vkDestroyPipeline(mDevice, pipeline, nullptr);
        }
      }
      mPipelines.clear();
      for (auto& [key, module] : mModules) {
        Vk().vkDestroyShaderModule(mDevice, module, nullptr);
      }
      mModules.clear();
      for (auto& [key, module] : mLinkedModules) {
        Vk().vkDestroyShaderModule(mDevice, module, nullptr);
      }
      mLinkedModules.clear();
      for (auto& [key, sampler] : mSamplers) {
        Vk().vkDestroySampler(mDevice, sampler, nullptr);
      }
      mSamplers.clear();
      for (int index = 0; index < 3; ++index) {
        if (mNullViews[index] != VK_NULL_HANDLE) {
          Vk().vkDestroyImageView(mDevice, mNullViews[index], nullptr);
        }
        if (mNullImages[index].image != VK_NULL_HANDLE) {
          Vk().vkDestroyImage(mDevice, mNullImages[index].image, nullptr);
          mMemory.Free(mNullImages[index].memory);
        }
      }
      if (mZeroBuffer.buffer != VK_NULL_HANDLE) {
        Vk().vkDestroyBuffer(mDevice, mZeroBuffer.buffer, nullptr);
        mMemory.Free(mZeroBuffer.memory);
      }
      for (SwapChain& swapChain : mSwapChains) {
        DestroySwapChain(swapChain, false);
      }
      mSwapChains.clear();
      for (Frame& frame : mFrames) {
        for (VkDescriptorPool pool : frame.descriptorPools) {
          Vk().vkDestroyDescriptorPool(mDevice, pool, nullptr);
        }
        frame.descriptorPools.clear();
        for (VkSemaphore semaphore : frame.acquire) {
          Vk().vkDestroySemaphore(mDevice, semaphore, nullptr);
        }
        frame.acquire.clear();
        if (frame.pool != VK_NULL_HANDLE) {
          Vk().vkDestroyCommandPool(mDevice, frame.pool, nullptr);
        }
        frame = Frame{};
      }
      mAhead = VK_NULL_HANDLE; // gone with its pool
      if (mPipelineCache != VK_NULL_HANDLE) {
        mPipelineCacheFile.Close(mDevice, mPipelineCache);
        Vk().vkDestroyPipelineCache(mDevice, mPipelineCache, nullptr);
      }
      if (mPipelineLayout != VK_NULL_HANDLE) {
        Vk().vkDestroyPipelineLayout(mDevice, mPipelineLayout, nullptr);
      }
      if (mTextureLayout != VK_NULL_HANDLE) {
        Vk().vkDestroyDescriptorSetLayout(mDevice, mTextureLayout, nullptr);
      }
      if (mConstantLayout != VK_NULL_HANDLE) {
        Vk().vkDestroyDescriptorSetLayout(mDevice, mConstantLayout, nullptr);
      }
      if (mDynamicPipelineLayout != VK_NULL_HANDLE) {
        Vk().vkDestroyPipelineLayout(mDevice, mDynamicPipelineLayout, nullptr);
      }
      if (mDynamicConstantLayout != VK_NULL_HANDLE) {
        Vk().vkDestroyDescriptorSetLayout(mDevice, mDynamicConstantLayout, nullptr);
      }
      if (mTimeline != VK_NULL_HANDLE) {
        Vk().vkDestroySemaphore(mDevice, mTimeline, nullptr);
      }
      mUpload.Release();
      mMemory.Release();
      Vk().vkDestroyDevice(mDevice, nullptr);
      mDevice = VK_NULL_HANDLE;
    } else {
      for (SwapChain& swapChain : mSwapChains) {
        if (swapChain.surface != VK_NULL_HANDLE && mInstance != VK_NULL_HANDLE) {
          vulkan::DestroyWindowSurface(mInstance, swapChain.surface);
        }
      }
      mSwapChains.clear();
    }
    if (mInstance != VK_NULL_HANDLE) {
      if (mMessenger != VK_NULL_HANDLE && Vk().vkDestroyDebugUtilsMessengerEXT != nullptr) {
        Vk().vkDestroyDebugUtilsMessengerEXT(mInstance, mMessenger, nullptr);
      }
      Vk().vkDestroyInstance(mInstance, nullptr);
      mInstance = VK_NULL_HANDLE;
    }
    mDeviceContext = DeviceContext(DeviceApi::Unset);
  }

  void DeviceVulkan::CreateInstance()
  {
    std::uint32_t version = VK_API_VERSION_1_0;
    if (Vk().vkEnumerateInstanceVersion != nullptr) {
      Vk().vkEnumerateInstanceVersion(&version);
    }
    if (version < vulkan::kOldestVulkan) {
      ThrowError("DeviceVulkan.cpp", __LINE__, "the Vulkan loader is older than 1.1");
    }

    std::vector<const char*> extensions{VK_KHR_SURFACE_EXTENSION_NAME, vulkan::PlatformSurfaceExtension()};
    // A Vulkan loader lists portability drivers (MoltenVK on macOS) only to an instance that asks for
    // them. MoltenVK loaded directly doesn't offer the extension and lists itself anyway.
    VkInstanceCreateFlags instanceFlags = 0;
    {
      std::uint32_t count = 0U;
      Vk().vkEnumerateInstanceExtensionProperties(nullptr, &count, nullptr);
      std::vector<VkExtensionProperties> available(count);
      Vk().vkEnumerateInstanceExtensionProperties(nullptr, &count, available.data());
      for (const VkExtensionProperties& extension : available) {
        if (std::strcmp(extension.extensionName, VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME) == 0) {
          extensions.push_back(VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME);
          instanceFlags |= VK_INSTANCE_CREATE_ENUMERATE_PORTABILITY_BIT_KHR;
        }
      }
    }
    std::vector<const char*> layers;
    const bool debug = CommandLineHas("/vulkandebug");
    if (debug) {
      std::uint32_t count = 0U;
      Vk().vkEnumerateInstanceLayerProperties(&count, nullptr);
      std::vector<VkLayerProperties> available(count);
      Vk().vkEnumerateInstanceLayerProperties(&count, available.data());
      for (const VkLayerProperties& layer : available) {
        if (std::strcmp(layer.layerName, "VK_LAYER_KHRONOS_validation") == 0) {
          layers.push_back("VK_LAYER_KHRONOS_validation");
          extensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
        }
      }
      if (layers.empty()) {
        scfa::Warnf("Vulkan: the validation layer is not installed");
      }
    }

    VkApplicationInfo application{};
    application.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    application.pApplicationName = "Forged Alliance";
    application.pEngineName = "Moho";
    application.apiVersion = OnlyVulkan11() ? VK_API_VERSION_1_1 : VK_API_VERSION_1_3;
    VkInstanceCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    info.flags = instanceFlags;
    info.pApplicationInfo = &application;
    info.enabledExtensionCount = static_cast<std::uint32_t>(extensions.size());
    info.ppEnabledExtensionNames = extensions.data();
    info.enabledLayerCount = static_cast<std::uint32_t>(layers.size());
    info.ppEnabledLayerNames = layers.data();
    CheckVk("DeviceVulkan.cpp", __LINE__, Vk().vkCreateInstance(&info, nullptr, &mInstance));
    if (!Vk().LoadInstance(mInstance)) {
      ThrowError("DeviceVulkan.cpp", __LINE__, "the Vulkan instance lacks required functions");
    }
    if (!layers.empty() && Vk().vkCreateDebugUtilsMessengerEXT != nullptr) {
      VkDebugUtilsMessengerCreateInfoEXT messenger{};
      messenger.sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT;
      messenger.messageSeverity =
        VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
      messenger.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT |
        VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;
      messenger.pfnUserCallback = &DebugMessage;
      Vk().vkCreateDebugUtilsMessengerEXT(mInstance, &messenger, nullptr, &mMessenger);
    }
  }

  void DeviceVulkan::PickPhysicalDevice(
    const std::int32_t adapter
  )
  {
    std::uint32_t count = 0U;
    Vk().vkEnumeratePhysicalDevices(mInstance, &count, nullptr);
    mPhysicalDevices.resize(count);
    Vk().vkEnumeratePhysicalDevices(mInstance, &count, mPhysicalDevices.data());
    if (count == 0U) {
      ThrowError("DeviceVulkan.cpp", __LINE__, "no Vulkan device");
    }

    // A device with Vulkan 1.3, or with what the backend needs of an older one, and a queue that draws and
    // presents to head 0.
    const auto usable = [&](const VkPhysicalDevice device, std::uint32_t& family) {
      if (DeviceVersion(device) < VK_API_VERSION_1_3 && !ServesBefore13(device)) {
        return false;
      }
      std::uint32_t families = 0U;
      Vk().vkGetPhysicalDeviceQueueFamilyProperties(device, &families, nullptr);
      std::vector<VkQueueFamilyProperties> queues(families);
      Vk().vkGetPhysicalDeviceQueueFamilyProperties(device, &families, queues.data());
      for (std::uint32_t index = 0U; index < families; ++index) {
        VkBool32 present = VK_TRUE;
        if (!mSwapChains.empty()) {
          Vk().vkGetPhysicalDeviceSurfaceSupportKHR(device, index, mSwapChains.front().surface, &present);
        }
        if ((queues[index].queueFlags & VK_QUEUE_GRAPHICS_BIT) != 0U && present == VK_TRUE) {
          family = index;
          return true;
        }
      }
      return false;
    };

    // Issue #566: DeviceContext::mAdapter is 0 unless `/adapter` set it, so it names a device only then
    // (AdapterChoice::byIndex). Taking device 0 whenever it could draw put hybrid laptops on the integrated GPU,
    // which the loader often lists first. The Graphics card option names one by name; otherwise a discrete GPU
    // comes before the others.
    std::vector<AdapterCandidate> candidates;
    std::vector<std::uint32_t> families;
    std::string cards; // for the player, when none can draw
    for (const VkPhysicalDevice device : mPhysicalDevices) {
      VkPhysicalDeviceProperties properties{};
      Vk().vkGetPhysicalDeviceProperties(device, &properties);
      std::uint32_t family = 0U;
      const bool canDraw = usable(device, family);
      // Every card the loader lists, so a log without the dedicated card says the driver didn't offer it (no
      // Vulkan driver for it, or an offload layer that hides it) rather than that the game passed it over.
      const char* type = "other";
      switch (properties.deviceType) {
      case VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU:
        type = "discrete";
        break;
      case VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU:
        type = "integrated";
        break;
      case VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU:
        type = "virtual";
        break;
      case VK_PHYSICAL_DEVICE_TYPE_CPU:
        type = "cpu";
        break;
      default:
        break;
      }
      scfa::Logf(
        "Vulkan: graphics card %u: '%s' (%s, vendor 0x%04X device 0x%04X, API %u.%u), %s",
        static_cast<unsigned>(candidates.size()),
        properties.deviceName,
        type,
        properties.vendorID,
        properties.deviceID,
        VK_API_VERSION_MAJOR(properties.apiVersion),
        VK_API_VERSION_MINOR(properties.apiVersion),
        canDraw ? "can draw to the game's window"
                : "can't draw to the game's window (needs present support and Vulkan 1.3, or 1.1 with timeline "
                  "semaphores and scalar block layout)"
      );
      if (properties.apiVersion < VK_API_VERSION_1_3) {
        // Which parts of 1.3 the driver has all the same.
        std::uint32_t count = 0U;
        Vk().vkEnumerateDeviceExtensionProperties(device, nullptr, &count, nullptr);
        std::vector<VkExtensionProperties> extensions(count);
        Vk().vkEnumerateDeviceExtensionProperties(device, nullptr, &count, extensions.data());
        std::string names;
        for (const VkExtensionProperties& extension : extensions) {
          names.append(" ").append(extension.extensionName);
        }
        scfa::Logf(
          "Vulkan: '%s', driver 0x%08X, has%s", properties.deviceName, properties.driverVersion, names.c_str()
        );
      }
      cards.append(cards.empty() ? "" : ", ").append(properties.deviceName).append(" has Vulkan ");
      cards.append(std::to_string(VK_API_VERSION_MAJOR(properties.apiVersion))).append(".");
      cards.append(std::to_string(VK_API_VERSION_MINOR(properties.apiVersion)));
      if (!canDraw && properties.apiVersion >= VK_API_VERSION_1_3) {
        cards.append(" but can't show a picture in the game's window");
      }
      candidates.push_back(
        AdapterCandidate{properties.deviceName, properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU, canDraw}
      );
      families.push_back(family);
    }
    const AdapterChoice& choice = GetAdapterChoice();
    const AdapterPick pick = PickAdapter(candidates, choice.byIndex, adapter, choice.name, true);
    if (pick.nameMissing) {
      scfa::Warnf("Vulkan: the chosen graphics card '%s' is not here or can't draw; choosing one", choice.name.c_str());
    }
    if (pick.index >= 0) {
      mPhysical = mPhysicalDevices[static_cast<std::size_t>(pick.index)];
      mQueueFamily = families[static_cast<std::size_t>(pick.index)];
      // A discrete card that can't present to the game's window (a hybrid laptop's display driven by the other
      // card, without the driver's offload support) is passed over: the log says so, as the frame rate will.
      for (const AdapterCandidate& candidate : candidates) {
        if (candidate.discrete && !candidate.usable && !candidates[static_cast<std::size_t>(pick.index)].discrete) {
          scfa::Warnf(
            "Vulkan: '%s' can't present to the game's window; drawing on '%s'",
            candidate.name.c_str(),
            candidates[static_cast<std::size_t>(pick.index)].name.c_str()
          );
        }
      }
    }
    if (mPhysical == VK_NULL_HANDLE) {
      ThrowError(
        "DeviceVulkan.cpp",
        __LINE__,
        ("no graphics card has what the game draws with (Vulkan 1.3, or 1.1 with timeline semaphores and scalar block "
         "layout): " +
         cards)
          .c_str()
      );
    }
    Vk().vkGetPhysicalDeviceProperties(mPhysical, &mProperties);
    mProperties.apiVersion = DeviceVersion(mPhysical);

    // The driver's own name and version text (Vulkan 1.2); driverVersion's
    // encoding is vendor-specific.
    VkPhysicalDeviceDriverProperties driver{};
    driver.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES;
    VkPhysicalDeviceProperties2 properties2{};
    properties2.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2;
    properties2.pNext = &driver;
    Vk().vkGetPhysicalDeviceProperties2(mPhysical, &properties2);
    mDriverName = std::string(driver.driverName) + " " + driver.driverInfo;
  }

  void DeviceVulkan::CreateLogicalDevice()
  {
    const bool before13 = mProperties.apiVersion < VK_API_VERSION_1_3;
    VkPhysicalDeviceVulkan13Features available13{};
    available13.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES;
    // Added in our engine implementation (ren_RayTracing): inline ray queries need these two, and
    // buffer device addresses.
    VkPhysicalDeviceRayQueryFeaturesKHR availableRayQuery{};
    availableRayQuery.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_QUERY_FEATURES_KHR;
    VkPhysicalDeviceAccelerationStructureFeaturesKHR availableAcceleration{};
    availableAcceleration.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR;
    availableAcceleration.pNext = &availableRayQuery;
    available13.pNext = &availableAcceleration;
    VkPhysicalDeviceVulkan12Features available12{};
    available12.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES;
    available12.pNext = &available13;
    VkPhysicalDeviceFeatures2 available{};
    available.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
    available.pNext = before13 ? nullptr : &available12;
    Vk().vkGetPhysicalDeviceFeatures2(mPhysical, &available);
    // scalarBlockLayout: $Globals keeps Direct3D's constant-buffer packing
    // (-fvk-use-dx-layout), which std140 rules do not allow.
    if (
      !before13 && // else ServesBefore13 has looked
      (available13.dynamicRendering != VK_TRUE || available13.synchronization2 != VK_TRUE ||
       available12.timelineSemaphore != VK_TRUE || available12.scalarBlockLayout != VK_TRUE)
    ) {
      ThrowError(
        "DeviceVulkan.cpp",
        __LINE__,
        "the Vulkan device lacks dynamic rendering, synchronization2, timeline semaphores or scalar block layout"
      );
    }

    VkPhysicalDeviceVulkan13Features features13{};
    features13.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES;
    features13.dynamicRendering = VK_TRUE;
    features13.synchronization2 = VK_TRUE;
    VkPhysicalDeviceVulkan12Features features12{};
    features12.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES;
    features12.pNext = &features13;
    features12.timelineSemaphore = VK_TRUE;
    features12.scalarBlockLayout = VK_TRUE;
    features12.samplerMirrorClampToEdge = available12.samplerMirrorClampToEdge;
    VkPhysicalDeviceTimelineSemaphoreFeatures timelineFeature{};
    timelineFeature.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_TIMELINE_SEMAPHORE_FEATURES;
    timelineFeature.timelineSemaphore = VK_TRUE;
    VkPhysicalDeviceScalarBlockLayoutFeatures scalarFeature{};
    scalarFeature.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SCALAR_BLOCK_LAYOUT_FEATURES;
    scalarFeature.pNext = &timelineFeature;
    scalarFeature.scalarBlockLayout = VK_TRUE;
    VkPhysicalDeviceFeatures2 features{};
    features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
    features.pNext = before13 ? static_cast<void*>(&scalarFeature) : &features12;
    features.features.samplerAnisotropy = available.features.samplerAnisotropy;
    features.features.fillModeNonSolid = available.features.fillModeNonSolid;
    // Without BC textures (phones' GPUs mostly: the Galaxy S22's Xclipse 920 has ETC2 and ASTC), BC1 to BC3,
    // the game's DXT1 to DXT5, are held as R8G8B8A8 and decoded on the CPU (CreateTexture). Diagnostics:
    // SCFA_GAL_NO_BC=1 takes that route on a device that has them, which is then made without them.
    const char* const noBc = std::getenv(SCFA_ENV("GAL_NO_BC"));
    mBlockCompression = available.features.textureCompressionBC == VK_TRUE && (noBc == nullptr || noBc[0] != '1');
    features.features.textureCompressionBC = mBlockCompression ? VK_TRUE : VK_FALSE;
    features.features.tessellationShader = available.features.tessellationShader;
    mAnisotropy = available.features.samplerAnisotropy == VK_TRUE;
    mWireframeSupported = available.features.fillModeNonSolid == VK_TRUE;
    mTessellationSupported = available.features.tessellationShader == VK_TRUE;
    if (!mBlockCompression) {
      scfa::Logf(
        "Vulkan: no BC textures%s: BC1 to BC3 textures decode on the CPU, other BC formats don't load",
        (available.features.textureCompressionBC == VK_TRUE) ? " (SCFA_GAL_NO_BC)" : ""
      );
    }
    // A software rasterizer (llvmpipe, as in a virtual machine without 3D, issue #256) gets no ray
    // queries below: the rays would be traced on the CPU that already rasterizes every pixel.
    const bool softwareDevice = mProperties.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU;
    // A rasterizer state's depth bias clamp needs the feature; without it a pipeline's clamp must be 0
    // (CreatePipeline). Desktop GPUs have it, a phone's need not.
    features.features.depthBiasClamp = available.features.depthBiasClamp;
    mDepthBiasClamp = available.features.depthBiasClamp == VK_TRUE;

    const float priority = 1.0f;
    VkDeviceQueueCreateInfo queue{};
    queue.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
    queue.queueFamilyIndex = mQueueFamily;
    queue.queueCount = 1U;
    queue.pQueuePriorities = &priority;
    // VK_EXT_memory_budget is optional: ren_Info reports heap budgets with it,
    // and only heap sizes without it.
    std::uint32_t extensionCount = 0U;
    Vk().vkEnumerateDeviceExtensionProperties(mPhysical, nullptr, &extensionCount, nullptr);
    std::vector<VkExtensionProperties> available_extensions(extensionCount);
    Vk().vkEnumerateDeviceExtensionProperties(mPhysical, nullptr, &extensionCount, available_extensions.data());
    mMemoryBudget =
      std::any_of(available_extensions.begin(), available_extensions.end(), [](const VkExtensionProperties& extension) {
      return std::strcmp(extension.extensionName, VK_EXT_MEMORY_BUDGET_EXTENSION_NAME) == 0;
    });
    std::vector<const char*> extensions{VK_KHR_SWAPCHAIN_EXTENSION_NAME};
    if (mMemoryBudget) {
      extensions.push_back(VK_EXT_MEMORY_BUDGET_EXTENSION_NAME);
    }
    const auto hasExtension = [&](const char* const name) {
      return std::any_of(
        available_extensions.begin(), available_extensions.end(), [name](const VkExtensionProperties& extension) {
        return std::strcmp(extension.extensionName, name) == 0;
      }
      );
    };
    // A device that implements Vulkan only in part (MoltenVK) names its gaps through this extension,
    // which the specification requires an application to enable when the device offers it.
    if (hasExtension("VK_KHR_portability_subset")) {
      extensions.push_back("VK_KHR_portability_subset");
    }
    if (before13) { // what features12 asks for, as the extensions it came from
      for (const char* const name :
           {VK_KHR_TIMELINE_SEMAPHORE_EXTENSION_NAME,
            VK_EXT_SCALAR_BLOCK_LAYOUT_EXTENSION_NAME,
            VK_KHR_SAMPLER_MIRROR_CLAMP_TO_EDGE_EXTENSION_NAME}) {
        if (hasExtension(name)) {
          extensions.push_back(name);
        }
      }
    }
    VkPhysicalDeviceRayQueryFeaturesKHR rayQueryFeatures{};
    rayQueryFeatures.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_QUERY_FEATURES_KHR;
    rayQueryFeatures.rayQuery = VK_TRUE;
    VkPhysicalDeviceAccelerationStructureFeaturesKHR accelerationFeatures{};
    accelerationFeatures.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR;
    accelerationFeatures.accelerationStructure = VK_TRUE;
    accelerationFeatures.pNext = &rayQueryFeatures;
    mRayTracingHardware = !softwareDevice && hasExtension(VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME) &&
      hasExtension(VK_KHR_RAY_QUERY_EXTENSION_NAME) && availableAcceleration.accelerationStructure == VK_TRUE &&
      availableRayQuery.rayQuery == VK_TRUE;
    mRayQuery = effects::RayTracingWanted() && mRayTracingHardware &&
      hasExtension(VK_KHR_DEFERRED_HOST_OPERATIONS_EXTENSION_NAME) && available12.bufferDeviceAddress == VK_TRUE &&
      // ren_RayAlphaMeshes: the ray code indexes the alpha textures per hit (NonUniformResourceIndex).
      available12.shaderSampledImageArrayNonUniformIndexing == VK_TRUE;
    if (mRayQuery) {
      extensions.push_back(VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME);
      extensions.push_back(VK_KHR_RAY_QUERY_EXTENSION_NAME);
      extensions.push_back(VK_KHR_DEFERRED_HOST_OPERATIONS_EXTENSION_NAME);
      features12.bufferDeviceAddress = VK_TRUE;
      features12.shaderSampledImageArrayNonUniformIndexing = VK_TRUE;
      features13.pNext = &accelerationFeatures;
    }
    // VK_EXT_device_fault: a lost device names what the GPU faulted on (ReportDeviceFault).
    VkPhysicalDeviceFaultFeaturesEXT faultFeatures{};
    faultFeatures.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FAULT_FEATURES_EXT;
    if (hasExtension(VK_EXT_DEVICE_FAULT_EXTENSION_NAME)) {
      VkPhysicalDeviceFeatures2 query{};
      query.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
      query.pNext = &faultFeatures;
      Vk().vkGetPhysicalDeviceFeatures2(mPhysical, &query);
      if (faultFeatures.deviceFault == VK_TRUE) {
        faultFeatures.deviceFaultVendorBinary = VK_FALSE;
        faultFeatures.pNext = features.pNext;
        features.pNext = &faultFeatures;
        extensions.push_back(VK_EXT_DEVICE_FAULT_EXTENSION_NAME);
      }
    }
    VkDeviceCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
    info.pNext = &features;
    info.queueCreateInfoCount = 1U;
    info.pQueueCreateInfos = &queue;
    info.enabledExtensionCount = static_cast<std::uint32_t>(extensions.size());
    info.ppEnabledExtensionNames = extensions.data();
    CheckVk("DeviceVulkan.cpp", __LINE__, Vk().vkCreateDevice(mPhysical, &info, nullptr, &mDevice));
    if (!Vk().LoadDevice(mDevice, mProperties.apiVersion)) {
      ThrowError("DeviceVulkan.cpp", __LINE__, "the Vulkan device lacks required functions");
    }
    if (faultFeatures.deviceFault == VK_TRUE) {
      mDeviceFaultInfo =
        reinterpret_cast<PFN_vkGetDeviceFaultInfoEXT>(Vk().vkGetDeviceProcAddr(mDevice, "vkGetDeviceFaultInfoEXT"));
    }
    if (before13) {
      scfa::Logf("Vulkan: older than 1.3: render passes and Vulkan 1.0's barriers stand in for what it lacks");
    }
    if (mRayQuery && !Vk().LoadRay(mDevice)) {
      mRayQuery = false;
    }
    effects::gRayQueryShaders = mRayQuery;
    scfa::Logf(
      mRayQuery                        ? "Vulkan: inline ray queries available"
        : !effects::RayTracingWanted() ? "Vulkan: ray tracing off (ren_RayTracing -1 at device creation)"
                                       : "Vulkan: no inline ray queries; ray tracing off"
    );
    Vk().vkGetDeviceQueue(mDevice, mQueueFamily, 0U, &mQueue);

    VkSemaphoreTypeCreateInfo timelineType{};
    timelineType.sType = VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO;
    timelineType.semaphoreType = VK_SEMAPHORE_TYPE_TIMELINE;
    timelineType.initialValue = 0U;
    VkSemaphoreCreateInfo semaphore{};
    semaphore.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
    semaphore.pNext = &timelineType;
    CheckVk("DeviceVulkan.cpp", __LINE__, Vk().vkCreateSemaphore(mDevice, &semaphore, nullptr, &mTimeline));

    mMemory.Initialize(mPhysical, mDevice);
    mUpload.Initialize(mMemory, mDevice);

    // D24S8 where it exists (NVIDIA, Intel); D32S8 otherwise (AMD).
    VkFormatProperties properties{};
    Vk().vkGetPhysicalDeviceFormatProperties(mPhysical, VK_FORMAT_D24_UNORM_S8_UINT, &properties);
    mDepthStencilFormat = ((properties.optimalTilingFeatures & VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT) != 0U)
      ? VK_FORMAT_D24_UNORM_S8_UINT
      : VK_FORMAT_D32_SFLOAT_S8_UINT;

    scfa::Logf(
      "Vulkan: device created on '%s' (vendor 0x%04X device 0x%04X, API %u.%u.%u, driver 0x%08X), depth-stencil %s",
      mProperties.deviceName,
      mProperties.vendorID,
      mProperties.deviceID,
      VK_API_VERSION_MAJOR(mProperties.apiVersion),
      VK_API_VERSION_MINOR(mProperties.apiVersion),
      VK_API_VERSION_PATCH(mProperties.apiVersion),
      mProperties.driverVersion,
      (mDepthStencilFormat == VK_FORMAT_D24_UNORM_S8_UINT) ? "D24S8" : "D32S8"
    );
  }

  void DeviceVulkan::CreateFrames()
  {
    for (Frame& frame : mFrames) {
      VkCommandPoolCreateInfo pool{};
      pool.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
      pool.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
      pool.queueFamilyIndex = mQueueFamily;
      CheckVk("DeviceVulkan.cpp", __LINE__, Vk().vkCreateCommandPool(mDevice, &pool, nullptr, &frame.pool));
    }
  }

  void DeviceVulkan::CreateLayouts()
  {
    // Tessellated passes (added in our engine implementation) read textures and constants in their hull and
    // domain shaders too.
    const VkShaderStageFlags stages = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT |
      (mTessellationSupported ? VK_SHADER_STAGE_TESSELLATION_CONTROL_BIT | VK_SHADER_STAGE_TESSELLATION_EVALUATION_BIT
                              : 0U);
    std::vector<VkDescriptorSetLayoutBinding> bindings;
    for (std::uint32_t index = 0U; index < kTextureBindings + kSamplerBindings; ++index) {
      VkDescriptorSetLayoutBinding binding{};
      binding.binding = index;
      binding.descriptorType =
        (index < kTextureBindings) ? VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE : VK_DESCRIPTOR_TYPE_SAMPLER;
      binding.descriptorCount = 1U;
      binding.stageFlags = stages;
      bindings.push_back(binding);
    }
    VkDescriptorSetLayoutCreateInfo layout{};
    layout.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    layout.bindingCount = static_cast<std::uint32_t>(bindings.size());
    layout.pBindings = bindings.data();
    CheckVk("DeviceVulkan.cpp", __LINE__, Vk().vkCreateDescriptorSetLayout(mDevice, &layout, nullptr, &mTextureLayout));

    VkDescriptorSetLayoutBinding constants{};
    constants.binding = 0U;
    constants.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
    constants.descriptorCount = 1U;
    constants.stageFlags = stages;
    layout.bindingCount = 1U;
    layout.pBindings = &constants;
    CheckVk(
      "DeviceVulkan.cpp", __LINE__, Vk().vkCreateDescriptorSetLayout(mDevice, &layout, nullptr, &mConstantLayout)
    );

    // Added in our engine implementation (ren_RayTracing): the ray-traced scene is set 2
    // (RayTracingVulkan.cpp).
    if (mRayQuery) {
      // Added in our engine implementation (ren_RayAlphaMeshes): the alpha-tested pieces' resources
      // (RayTracingVulkan.cpp WriteRaySet).
      VkSamplerCreateInfo sampler{};
      sampler.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
      sampler.magFilter = VK_FILTER_LINEAR;
      sampler.minFilter = VK_FILTER_LINEAR;
      sampler.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
      sampler.addressModeU = VK_SAMPLER_ADDRESS_MODE_REPEAT;
      sampler.addressModeV = VK_SAMPLER_ADDRESS_MODE_REPEAT;
      sampler.addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT;
      sampler.maxLod = VK_LOD_CLAMP_NONE;
      CheckVk("DeviceVulkan.cpp", __LINE__, Vk().vkCreateSampler(mDevice, &sampler, nullptr, &mRaySampler));
      // Compute too: ren_RayAo's dispatch reads the scene (GpuDrivenVulkan.cpp's layouts share this set layout).
      const VkShaderStageFlags rayStages = stages | VK_SHADER_STAGE_COMPUTE_BIT;
      VkDescriptorSetLayoutBinding scene[5]{};
      scene[0] = {0U, VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR, 1U, rayStages, nullptr};
      scene[1] = {1U, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1U, rayStages, nullptr};
      scene[2] = {2U, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1U, rayStages, nullptr};
      scene[3] = {3U, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, kRayTextureSlots, rayStages, nullptr};
      scene[4] = {4U, VK_DESCRIPTOR_TYPE_SAMPLER, 1U, rayStages, &mRaySampler};
      layout.bindingCount = 5U;
      layout.pBindings = scene;
      CheckVk("DeviceVulkan.cpp", __LINE__, Vk().vkCreateDescriptorSetLayout(mDevice, &layout, nullptr, &mRayLayout));
      mRaySceneBindings.assign(std::begin(scene), std::end(scene));
      layout.bindingCount = 1U;
      layout.pBindings = &constants;
    } else {
      mRaySceneBindings.clear();
    }
    // Set 0 gives every stage all of an effect's texture and sampler slots, and the ray-traced scene 64 textures
    // more, where Vulkan promises a stage only 16 of each; desktop GPUs have hundreds. A layout beyond the device's
    // limits is invalid, which a driver need not refuse, nor say why when it does: this names the limit. The layout
    // is made all the same, as the effects draw with no other.
    const std::string beyond = vulkan::LayoutBeyondLimits(
      mProperties.limits,
      {{bindings.data(), static_cast<std::uint32_t>(bindings.size())},
       {&constants, 1U},
       {mRaySceneBindings.data(), static_cast<std::uint32_t>(mRaySceneBindings.size())}}
    );
    if (!beyond.empty()) {
      scfa::Warnf("Vulkan: the effects' pipeline layout holds %s", beyond.c_str());
    }
    const std::uint32_t setCount = mRayQuery ? 3U : 2U;
    const VkDescriptorSetLayout sets[3] = {mTextureLayout, mConstantLayout, mRayLayout};
    VkPipelineLayoutCreateInfo pipeline{};
    pipeline.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    pipeline.setLayoutCount = setCount;
    pipeline.pSetLayouts = sets;
    CheckVk("DeviceVulkan.cpp", __LINE__, Vk().vkCreatePipelineLayout(mDevice, &pipeline, nullptr, &mPipelineLayout));

    // Added in our engine implementation (ren_VulkanDynamicConstants): the same with $Globals as a dynamic
    // uniform buffer, so a draw whose constants changed binds the page's one set with an offset instead of
    // allocating and writing a set.
    constants.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
    CheckVk(
      "DeviceVulkan.cpp", __LINE__, Vk().vkCreateDescriptorSetLayout(mDevice, &layout, nullptr, &mDynamicConstantLayout)
    );
    const VkDescriptorSetLayout dynamicSets[3] = {mTextureLayout, mDynamicConstantLayout, mRayLayout};
    pipeline.pSetLayouts = dynamicSets;
    CheckVk(
      "DeviceVulkan.cpp", __LINE__, Vk().vkCreatePipelineLayout(mDevice, &pipeline, nullptr, &mDynamicPipelineLayout)
    );
    mDynamicConstants = gVulkanDynamicConstants;

    // Added in our engine implementation (gPipelineDiskCache): the cache starts from the last session's
    // pipelines for this device.
    const std::vector<std::uint8_t> savedPipelines =
      mPipelineCacheFile.Open(mProperties, effects::ShaderCacheDirectory());
    VkPipelineCacheCreateInfo cache{};
    cache.sType = VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO;
    cache.initialDataSize = savedPipelines.size();
    cache.pInitialData = savedPipelines.empty() ? nullptr : savedPipelines.data();
    if (savedPipelines.empty() || Vk().vkCreatePipelineCache(mDevice, &cache, nullptr, &mPipelineCache) != VK_SUCCESS) {
      mPipelineCache = VK_NULL_HANDLE;
      cache.initialDataSize = 0U;
      cache.pInitialData = nullptr;
      CheckVk("DeviceVulkan.cpp", __LINE__, Vk().vkCreatePipelineCache(mDevice, &cache, nullptr, &mPipelineCache));
    }

    effects::SamplerDesc defaults;
    mDefaultSampler = SamplerFor(defaults);
  }

  void DeviceVulkan::CreateNullImages()
  {
    for (int kind = 0; kind < 3; ++kind) {
      vulkan::TrackedImage& image = mNullImages[kind];
      VkImageCreateInfo info{};
      info.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
      info.imageType = (kind == 2) ? VK_IMAGE_TYPE_3D : VK_IMAGE_TYPE_2D;
      info.format = VK_FORMAT_R8G8B8A8_UNORM;
      info.extent = {1U, 1U, 1U};
      info.mipLevels = 1U;
      info.arrayLayers = (kind == 1) ? 6U : 1U;
      info.flags = (kind == 1) ? VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT : 0U;
      info.samples = VK_SAMPLE_COUNT_1_BIT;
      info.tiling = VK_IMAGE_TILING_OPTIMAL;
      info.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
      CheckVk("DeviceVulkan.cpp", __LINE__, Vk().vkCreateImage(mDevice, &info, nullptr, &image.image));
      VkMemoryRequirements requirements{};
      Vk().vkGetImageMemoryRequirements(mDevice, image.image, &requirements);
      image.memory = mMemory.Allocate(requirements, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, false);
      CheckVk(
        "DeviceVulkan.cpp",
        __LINE__,
        Vk().vkBindImageMemory(mDevice, image.image, image.memory.memory, image.memory.offset)
      );
      image.format = info.format;
      image.width = image.height = image.depth = 1U;
      image.layers = info.arrayLayers;
      const std::uint32_t zero = 0U;
      for (std::uint32_t layer = 0U; layer < image.layers; ++layer) {
        UploadImageLevel(image, DXGI_FORMAT_R8G8B8A8_UNORM, 0U, layer, &zero);
      }
      Transition(image, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
      VkImageViewCreateInfo view{};
      view.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
      view.image = image.image;
      view.viewType = (kind == 0) ? VK_IMAGE_VIEW_TYPE_2D
        : (kind == 1)             ? VK_IMAGE_VIEW_TYPE_CUBE
                                  : VK_IMAGE_VIEW_TYPE_3D;
      view.format = info.format;
      view.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0U, 1U, 0U, info.arrayLayers};
      CheckVk("DeviceVulkan.cpp", __LINE__, Vk().vkCreateImageView(mDevice, &view, nullptr, &mNullViews[kind]));
    }
    mZeroBuffer = CreateDeviceBuffer(256U, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT);
    std::uint8_t zeros[256]{};
    UploadBuffer(mZeroBuffer, 0U, zeros, sizeof(zeros));
  }

  namespace
  {
    /**
     * The size to ask for a head's swap chain, which counts where the window's surface leaves it to the swap chain
     * (Wayland's): the head's, but for a scaled one (Head::mScaled) the window's, as the bars beside its picture are
     * in those images.
     */
    [[nodiscard]] VkExtent2D AskedSwapChainSize(
      const Head& head,
      const VkExtent2D headSize
    )
    {
      RECT client{};
      if (
        !head.mScaled || ::GetClientRect(static_cast<HWND>(head.mWindow), &client) == FALSE ||
        client.right <= client.left || client.bottom <= client.top
      ) {
        return headSize;
      }
      return {
        static_cast<std::uint32_t>(client.right - client.left), static_cast<std::uint32_t>(client.bottom - client.top)
      };
    }
  } // namespace

  bool DeviceVulkan::CreateSwapChain(
    SwapChain& swapChain,
    std::uint32_t width,
    std::uint32_t height
  )
  {
    // A lost surface throws here; the callers let go of it, and TestCooperativeLevel takes the next one.
    VkSurfaceCapabilitiesKHR capabilities{};
    CheckVk(
      "DeviceVulkan.cpp",
      __LINE__,
      Vk().vkGetPhysicalDeviceSurfaceCapabilitiesKHR(mPhysical, swapChain.surface, &capabilities)
    );
    // A minimised window has an extent of 0 x 0, which no swap chain can have: keep what there is (if anything)
    // until the window is back.
    if (capabilities.currentExtent.width == 0U || capabilities.currentExtent.height == 0U) {
      scfa::Logf("Vulkan: the window has no area (minimised); the swap chain is left as it is");
      return false;
    }
    std::uint32_t count = 0U;
    Vk().vkGetPhysicalDeviceSurfaceFormatsKHR(mPhysical, swapChain.surface, &count, nullptr);
    std::vector<VkSurfaceFormatKHR> formats(count);
    Vk().vkGetPhysicalDeviceSurfaceFormatsKHR(mPhysical, swapChain.surface, &count, formats.data());
    // Android's window surfaces have R8G8B8A8 where desktop ones have B8G8R8A8. Diagnostics: SCFA_GAL_NO_BGRA=1
    // leaves B8G8R8A8 out, which takes Android's route on a desktop surface that has both.
    static const bool noBgra = [] {
      const char* const value = std::getenv(SCFA_ENV("GAL_NO_BGRA"));
      return value != nullptr && value[0] == '1';
    }();
    const VkSurfaceFormatKHR chosen = vulkan::ChooseSurfaceFormat(formats, !noBgra);
    if (chosen.format == VK_FORMAT_UNDEFINED) {
      ThrowError(
        "DeviceVulkan.cpp",
        __LINE__,
        noBgra ? "the window surface has no R8G8B8A8_UNORM format, and SCFA_GAL_NO_BGRA leaves B8G8R8A8_UNORM out"
               : "the window surface has neither B8G8R8A8_UNORM nor R8G8B8A8_UNORM"
      );
    }
    // A swap chain may ask only for usage its surface supports; the engine draws into, copies from and into, and
    // samples a back buffer.
    const VkImageUsageFlags missingUsage = vulkan::MissingSwapChainUsage(capabilities);
    if (missingUsage != 0U) {
      char message[128]{};
      std::snprintf(
        message, sizeof(message), "the window surface lacks image usage 0x%X, which the back buffer needs", missingUsage
      );
      ThrowError("DeviceVulkan.cpp", __LINE__, message);
    }
    const std::vector<VkPresentModeKHR> tryModes = SelectPresentModes(swapChain);
    const auto modeName = [](const VkPresentModeKHR presentMode) {
      return (presentMode == VK_PRESENT_MODE_FIFO_KHR) ? "FIFO (vsync)"
        : (presentMode == VK_PRESENT_MODE_MAILBOX_KHR) ? "mailbox"
                                                       : "immediate";
    };

    const VkExtent2D extent = vulkan::SwapChainExtent(capabilities, width, height);

    VkSwapchainCreateInfoKHR info{};
    info.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
    info.surface = swapChain.surface;
    info.minImageCount = std::max(vulkan::kFramesInFlight, capabilities.minImageCount);
    if (capabilities.maxImageCount != 0U) {
      info.minImageCount = std::min(info.minImageCount, capabilities.maxImageCount);
    }
    info.imageFormat = chosen.format;
    info.imageColorSpace = chosen.colorSpace;
    info.imageExtent = extent;
    info.imageArrayLayers = 1U;
    info.imageUsage = vulkan::kSwapChainUsage;
    info.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    info.preTransform = vulkan::SwapChainPreTransform(capabilities);
    info.compositeAlpha = vulkan::SwapChainCompositeAlpha(capabilities);
    info.clipped = VK_TRUE;
    info.oldSwapchain = swapChain.swapchain;
    VkSwapchainKHR created = VK_NULL_HANDLE;
    VkPresentModeKHR mode = tryModes.back();
    VkResult result = VK_ERROR_INITIALIZATION_FAILED;
    // Added in our engine implementation: a driver can refuse a mode it lists. An NVIDIA TITAN RTX (driver
    // 0x8F118000) refused the vsync-off one with VK_ERROR_OUT_OF_DEVICE_MEMORY for a 1600x1000 window while
    // FIFO worked, and the whole renderer fell back to Direct3D 9. A refused mode now falls back to the next,
    // ending with FIFO.
    const auto createWithModes = [&] {
      for (const VkPresentModeKHR candidate : tryModes) {
        info.presentMode = candidate;
        result = Vk().vkCreateSwapchainKHR(mDevice, &info, nullptr, &created);
        if (result == VK_SUCCESS) {
          mode = candidate;
          break;
        }
        scfa::Warnf("Vulkan: the driver refused a %s swap chain (%d)", modeName(candidate), static_cast<int>(result));
        // A failed create has already retired the old swap chain, and a retired one can't be passed again.
        info.oldSwapchain = VK_NULL_HANDLE;
      }
    };
    createWithModes();
    if (result != VK_SUCCESS && result != VK_ERROR_SURFACE_LOST_KHR) {
      // Every mode failed: the old swap chain (a retired one still holds the window on some drivers) is the usual
      // cause. Drop it and go through the modes once more. A lost surface throws below instead: the callers let go
      // of it, and TestCooperativeLevel takes the next one (VulkanSurfaceLifecycle.h).
      scfa::Warnf(
        "Vulkan: creating the swap chain failed (%s); trying again without the old one", vulkan::ResultName(result)
      );
      Vk().vkDeviceWaitIdle(mDevice);
      DestroySwapChain(swapChain, true);
      createWithModes();
    }
    CheckVk("DeviceVulkan.cpp", __LINE__, result);
    if (swapChain.swapchain != VK_NULL_HANDLE) {
      Vk().vkDestroySwapchainKHR(mDevice, swapChain.swapchain, nullptr);
    }
    swapChain.swapchain = created;
    swapChain.format = chosen.format;
    swapChain.extent = extent;
    swapChain.presentMode = mode;
    swapChain.preTransform = info.preTransform;
    Vk().vkGetSwapchainImagesKHR(mDevice, created, &count, nullptr);
    swapChain.images.resize(count);
    Vk().vkGetSwapchainImagesKHR(mDevice, created, &count, swapChain.images.data());
    for (VkSemaphore semaphore : swapChain.renderFinished) {
      Vk().vkDestroySemaphore(mDevice, semaphore, nullptr);
    }
    swapChain.renderFinished.assign(count, VK_NULL_HANDLE);
    VkSemaphoreCreateInfo semaphore{};
    semaphore.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
    for (VkSemaphore& finished : swapChain.renderFinished) {
      CheckVk("DeviceVulkan.cpp", __LINE__, Vk().vkCreateSemaphore(mDevice, &semaphore, nullptr, &finished));
    }
    swapChain.hasImage = false;
    swapChain.stale = false;
    scfa::Logf(
      "Vulkan: swap chain %ux%u, %u images, %s, %s",
      extent.width,
      extent.height,
      count,
      (chosen.format == VK_FORMAT_B8G8R8A8_UNORM) ? "B8G8R8A8" : "R8G8B8A8",
      modeName(mode)
    );
    return true;
  }

  std::vector<VkPresentModeKHR> DeviceVulkan::SelectPresentModes(
    const SwapChain& swapChain
  ) const
  {
    std::uint32_t count = 0U;
    Vk().vkGetPhysicalDeviceSurfacePresentModesKHR(mPhysical, swapChain.surface, &count, nullptr);
    std::vector<VkPresentModeKHR> modes(count);
    Vk().vkGetPhysicalDeviceSurfacePresentModesKHR(mPhysical, swapChain.surface, &count, modes.data());
    // Without vsync, the modes that don't wait, in order; FIFO, which every driver has, comes last in any case.
    std::vector<VkPresentModeKHR> tryModes;
    if (!mDeviceContext.mVSync) {
      for (const VkPresentModeKHR candidate : {VK_PRESENT_MODE_MAILBOX_KHR, VK_PRESENT_MODE_IMMEDIATE_KHR}) {
        if (std::find(modes.begin(), modes.end(), candidate) != modes.end()) {
          tryModes.push_back(candidate);
        }
      }
    }
    tryModes.push_back(VK_PRESENT_MODE_FIFO_KHR);
    return tryModes;
  }

  VkExtent2D DeviceVulkan::SurfaceExtent(
    const SwapChain& swapChain,
    const std::uint32_t width,
    const std::uint32_t height
  ) const
  {
    VkSurfaceCapabilitiesKHR capabilities{};
    if (Vk().vkGetPhysicalDeviceSurfaceCapabilitiesKHR(mPhysical, swapChain.surface, &capabilities) != VK_SUCCESS) {
      return VkExtent2D{width, height};
    }
    return vulkan::SwapChainExtent(capabilities, width, height);
  }

  void DeviceVulkan::DestroySwapChain(
    SwapChain& swapChain,
    const bool keepSurface
  ) noexcept
  {
    for (VkSemaphore semaphore : swapChain.renderFinished) {
      Vk().vkDestroySemaphore(mDevice, semaphore, nullptr);
    }
    swapChain.renderFinished.clear();
    if (swapChain.swapchain != VK_NULL_HANDLE) {
      Vk().vkDestroySwapchainKHR(mDevice, swapChain.swapchain, nullptr);
      swapChain.swapchain = VK_NULL_HANDLE;
    }
    swapChain.images.clear();
    swapChain.hasImage = false;
    if (!keepSurface && swapChain.surface != VK_NULL_HANDLE) {
      vulkan::DestroyWindowSurface(mInstance, swapChain.surface);
      swapChain.surface = VK_NULL_HANDLE;
      swapChain.surfaceLost = false;
    }
  }

  void DeviceVulkan::TakeSurface(
    SwapChain& swapChain
  )
  {
    // A window can be without a surface (an Android activity in the back): it is waited for, and may go
    // again before it is taken.
    VkResult result = VK_SUCCESS;
    do {
      vulkan::WaitForWindowSurface(swapChain.window);
      swapChain.surface = vulkan::CreateWindowSurface(mInstance, swapChain.window, result);
    } while (result == VK_ERROR_SURFACE_LOST_KHR);
    CheckVk("DeviceVulkan.cpp", __LINE__, result);
  }

  void DeviceVulkan::CreateSwapChains(
    const DeviceContext& context
  )
  {
    for (int headIndex = 0; headIndex < context.GetHeadCount(); ++headIndex) {
      const Head& head = context.GetHead(static_cast<std::uint32_t>(headIndex));
      std::uint32_t width = head.mWidth;
      std::uint32_t height = head.mHeight;
      if (width == 0U || height == 0U) {
        RECT client{};
        ::GetClientRect(static_cast<HWND>(head.mWindow), &client);
        width = static_cast<std::uint32_t>(std::max<LONG>(client.right - client.left, 1));
        height = static_cast<std::uint32_t>(std::max<LONG>(client.bottom - client.top, 1));
      }
      // A surface that went since Setup took it (an Android activity's first can be the one before it turned)
      // is waited out as the first was. Any other failure stands.
      SwapChain& swapChain = mSwapChains[static_cast<std::size_t>(headIndex)];
      const VkExtent2D asked = AskedSwapChainSize(head, {width, height});
      for (;;) {
        try {
          if (!CreateSwapChain(swapChain, asked.width, asked.height)) {
            ThrowError(
              "DeviceVulkan.cpp",
              __LINE__,
              "no swap chain for a window without area (start the game with the window shown)"
            );
          }
          break;
        } catch (const Error&) {
          if (vulkan::WindowSurfaceIsCurrent(swapChain.window)) {
            throw;
          }
          DestroySwapChain(swapChain, false);
          TakeSurface(swapChain);
        }
      }
    }
    VkSemaphoreCreateInfo semaphore{};
    semaphore.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
    for (Frame& frame : mFrames) {
      while (frame.acquire.size() < mSwapChains.size()) {
        VkSemaphore acquire = VK_NULL_HANDLE;
        CheckVk("DeviceVulkan.cpp", __LINE__, Vk().vkCreateSemaphore(mDevice, &semaphore, nullptr, &acquire));
        frame.acquire.push_back(acquire);
      }
    }
  }

  bool DeviceVulkan::RecreateStaleSwapChain(
    SwapChain& swapChain
  )
  {
    VkSurfaceCapabilitiesKHR capabilities{};
    const VkResult queried =
      Vk().vkGetPhysicalDeviceSurfaceCapabilitiesKHR(mPhysical, swapChain.surface, &capabilities);
    if (queried != VK_SUCCESS) {
      // A surface that went: TestCooperativeLevel lets go of it and takes the next.
      swapChain.surfaceLost = swapChain.surfaceLost || queried == VK_ERROR_SURFACE_LOST_KHR;
      return false;
    }
    // A minimised window reports no area, and a swap chain can't be made for it: wait until it has one.
    if (capabilities.currentExtent.width == 0U || capabilities.currentExtent.height == 0U) {
      return false;
    }
    // The presentation engine may still read the old images, and CreateSwapChain replaces the semaphores the
    // last presents wait on. A resize is rare: wait for the device.
    Vk().vkDeviceWaitIdle(mDevice);
    CollectCompleted();
    const VkExtent2D before = swapChain.extent;
    const auto headIndex = static_cast<std::uint32_t>(&swapChain - mSwapChains.data());
    const VkExtent2D asked = AskedSwapChainSize(mDeviceContext.GetHead(headIndex), before);
    try {
      if (!CreateSwapChain(swapChain, asked.width, asked.height)) {
        return false;
      }
    } catch (const Error& error) {
      // The surface can be going (an Android activity on its way to the back), and a failed create has retired
      // the old swap chain: the head gives that up, and TestCooperativeLevel lets go of the surface as of one
      // that went and takes the next one, or ends the program if this one stays and keeps refusing.
      scfa::Warnf("Vulkan: the swap chain could not be made again for the window (%s)", error.what());
      DestroySwapChain(swapChain, true);
      swapChain.surfaceLost = true;
      return false;
    }
    scfa::Logf(
      "Vulkan: swap chain made again for the window, %ux%u -> %ux%u (the head stays %ux%u)",
      before.width,
      before.height,
      swapChain.extent.width,
      swapChain.extent.height,
      swapChain.headWidth,
      swapChain.headHeight
    );
    return true;
  }

  bool DeviceVulkan::SuboptimalSwapChainIsStale(
    const SwapChain& swapChain
  )
  {
    VkSurfaceCapabilitiesKHR capabilities{};
    return Vk().vkGetPhysicalDeviceSurfaceCapabilitiesKHR(mPhysical, swapChain.surface, &capabilities) != VK_SUCCESS ||
      vulkan::RemakeSuboptimalSwapChain(capabilities, swapChain.preTransform, swapChain.extent);
  }

  void DeviceVulkan::CopyHeadToSwapChain(
    vulkan::TrackedImage& head,
    SwapChain& swapChain,
    const bool keepShape
  )
  {
    EndRendering();
    Transition(head, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    // The whole image is written: its old contents don't matter.
    vulkan::TrackedImage window;
    window.image = swapChain.images[swapChain.acquired];
    window.owned = false;
    window.format = swapChain.format;
    window.width = swapChain.extent.width;
    window.height = swapChain.extent.height;
    window.layout = VK_IMAGE_LAYOUT_UNDEFINED;
    Transition(window, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    VkImageBlit region{};
    region.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0U, 0U, 1U};
    region.srcOffsets[1] = {static_cast<std::int32_t>(head.width), static_cast<std::int32_t>(head.height), 1};
    region.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0U, 0U, 1U};
    region.dstOffsets[1] = {static_cast<std::int32_t>(window.width), static_cast<std::int32_t>(window.height), 1};
    if (keepShape) {
      // Head::mScaled: the picture where the window layer takes the mouse to be over it (the same FitPicture), black
      // beside it.
      const platform::window::PictureFit fit = platform::window::FitPicture(
        region.dstOffsets[1].x, region.dstOffsets[1].y, region.srcOffsets[1].x, region.srcOffsets[1].y
      );
      if (fit.width != region.dstOffsets[1].x || fit.height != region.dstOffsets[1].y) {
        constexpr VkClearColorValue black{{0.0f, 0.0f, 0.0f, 1.0f}};
        constexpr VkImageSubresourceRange whole{VK_IMAGE_ASPECT_COLOR_BIT, 0U, 1U, 0U, 1U};
        Vk().vkCmdClearColorImage(mCommands, window.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &black, 1U, &whole);
        TransferBarrier(); // the blit writes over it
        region.dstOffsets[0] = {fit.x, fit.y, 0};
        region.dstOffsets[1] = {fit.x + fit.width, fit.y + fit.height, 1};
      }
    }
    const bool sameSize = head.width == window.width && head.height == window.height;
    Vk().vkCmdBlitImage(
      mCommands,
      head.image,
      VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
      window.image,
      VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
      1U,
      &region,
      sameSize ? VK_FILTER_NEAREST : VK_FILTER_LINEAR
    );
    Transition(window, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
  }

  RenderTargetVulkan::Buffer DeviceVulkan::CreateColorTargetImage(
    const VkFormat format,
    const std::uint32_t width,
    const std::uint32_t height
  )
  {
    RenderTargetVulkan::Buffer buffer;
    VkImageCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    info.imageType = VK_IMAGE_TYPE_2D;
    info.format = format;
    info.extent = {std::max(width, 1U), std::max(height, 1U), 1U};
    info.mipLevels = 1U;
    info.arrayLayers = 1U;
    info.samples = VK_SAMPLE_COUNT_1_BIT;
    info.tiling = VK_IMAGE_TILING_OPTIMAL;
    info.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
      VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    CheckVk("DeviceVulkan.cpp", __LINE__, Vk().vkCreateImage(mDevice, &info, nullptr, &buffer.image.image));
    VkMemoryRequirements requirements{};
    Vk().vkGetImageMemoryRequirements(mDevice, buffer.image.image, &requirements);
    buffer.image.memory = mMemory.Allocate(requirements, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, false);
    CheckVk(
      "DeviceVulkan.cpp",
      __LINE__,
      Vk().vkBindImageMemory(mDevice, buffer.image.image, buffer.image.memory.memory, buffer.image.memory.offset)
    );
    buffer.image.format = format;
    buffer.image.width = info.extent.width;
    buffer.image.height = info.extent.height;
    VkImageViewCreateInfo view{};
    view.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    view.image = buffer.image.image;
    view.viewType = VK_IMAGE_VIEW_TYPE_2D;
    view.format = format;
    view.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0U, 1U, 0U, 1U};
    CheckVk("DeviceVulkan.cpp", __LINE__, Vk().vkCreateImageView(mDevice, &view, nullptr, &buffer.view));
    return buffer;
  }

  std::vector<RenderTargetVulkan::Buffer> DeviceVulkan::SwapChainBuffers(
    const SwapChain& swapChain
  )
  {
    RenderTargetVulkan::Buffer blank;
    blank.image.owned = false;
    blank.image.format = swapChain.format;
    blank.image.width = swapChain.extent.width;
    blank.image.height = swapChain.extent.height;
    blank.image.layout = VK_IMAGE_LAYOUT_UNDEFINED;
    std::vector<RenderTargetVulkan::Buffer> buffers;
    for (const VkImage image : swapChain.images) {
      RenderTargetVulkan::Buffer buffer = blank;
      buffer.image.image = image;
      VkImageViewCreateInfo view{};
      view.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
      view.image = image;
      view.viewType = VK_IMAGE_VIEW_TYPE_2D;
      view.format = swapChain.format;
      view.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0U, 1U, 0U, 1U};
      CheckVk("DeviceVulkan.cpp", __LINE__, Vk().vkCreateImageView(mDevice, &view, nullptr, &buffer.view));
      buffers.push_back(buffer);
    }
    if (buffers.empty()) {
      buffers.push_back(blank);
    }
    return buffers;
  }

  void DeviceVulkan::CreateRenderTargets(
    const std::vector<VkExtent2D>& sizes
  )
  {
    mHeadOutputContexts.clear();
    mHeadOutputContexts.resize(mSwapChains.size());
    for (std::size_t headIndex = 0U; headIndex < mSwapChains.size(); ++headIndex) {
      SwapChain& swapChain = mSwapChains[headIndex];
      VkFormatProperties properties{};
      Vk().vkGetPhysicalDeviceFormatProperties(mPhysical, swapChain.format, &properties);
      constexpr VkFormatFeatureFlags kBlit = VK_FORMAT_FEATURE_BLIT_SRC_BIT | VK_FORMAT_FEATURE_BLIT_DST_BIT;
      swapChain.scaled = scfa::gal::gVulkanScaledPresent && (properties.optimalTilingFeatures & kBlit) == kBlit;
      // The head keeps this size until the next Reset; a resize of the window only remakes the swap chain.
      const VkExtent2D extent = vulkan::HeadExtent(
        swapChain.scaled, headIndex < sizes.size() ? sizes[headIndex] : swapChain.extent, swapChain.extent
      );
      swapChain.headWidth = extent.width;
      swapChain.headHeight = extent.height;
      Head& head = mDeviceContext.GetHead(static_cast<std::uint32_t>(headIndex));
      if (head.mWidth != 0U && head.mHeight != 0U) { // 0: the window's, whatever it is at each Reset
        head.mWidth = extent.width;
        head.mHeight = extent.height;
      }
      std::vector<RenderTargetVulkan::Buffer> buffers;
      if (swapChain.scaled) {
        buffers.push_back(CreateColorTargetImage(swapChain.format, swapChain.headWidth, swapChain.headHeight));
      } else {
        buffers = SwapChainBuffers(swapChain);
      }
      OutputContext& output = mHeadOutputContexts[headIndex];
      auto* const target =
        new RenderTargetVulkan(std::move(buffers), DXGI_FORMAT_B8G8R8A8_UNORM, static_cast<int>(headIndex));
      output.surface.reset(target);
      // Changed in our engine implementation: readable by shaders, for ren_Ao
      // (GpuBindings::readBoundDepth).
      const DepthStencilTargetContext depthContext(swapChain.headWidth, swapChain.headHeight, 3U, true);
      output.depthStencil = CreateDepthStencilTarget(&depthContext);
      scfa::Logf(
        "Vulkan: head %u back buffer target %p (%ux%u%s)",
        static_cast<unsigned>(headIndex),
        target,
        swapChain.headWidth,
        swapChain.headHeight,
        swapChain.scaled ? ", copied to the window at present" : ""
      );
    }
    BindDefaultOutput();
  }

  void DeviceVulkan::BindDefaultOutput()
  {
    // What a Reset leaves bound, as D3D9's does: head 0 and a viewport over all of it.
    if (!mHeadOutputContexts.empty()) {
      ClearTarget(&mHeadOutputContexts.front());
      D3DVIEWPORT9 viewport{};
      const RenderTargetContext* const context = mHeadOutputContexts.front().surface->GetContext();
      viewport.Width = context->width_;
      viewport.Height = context->height_;
      viewport.MaxZ = 1.0f;
      SetViewport(&viewport);
    }
  }

  void DeviceVulkan::ReleaseRenderTargets() noexcept
  {
    outputContext_ = OutputContext();
    mHeadOutputContexts.clear();
    try {
      Submit(true, false);
      Submit(true, false);
    } catch (...) {}
  }

  void DeviceVulkan::CheckAvailableFormats(
    DeviceContext* const context
  )
  {
    const DeviceApi api = context->mDeviceType;
    mDeviceContext = *context;
    mDeviceContext.mDeviceType = api;
    mDeviceContext.mMaxPrimitiveCount = 0x10000U;
    mDeviceContext.mMaxVertexCount = 0xFFFFU;
    mDeviceContext.mHWBasedInstancing = true;
    mDeviceContext.mVertexShaderProfile = 4;
    mDeviceContext.mPixelShaderProfile = 8;

    // A format's textures as the device holds them: without BC textures, BC1 to BC3 as R8G8B8A8.
    const auto supports = [&](const DXGI_FORMAT format, const VkFormatFeatureFlags wanted) {
      const vulkan::TextureFormat mapped = vulkan::HeldTextureFormat(format, mBlockCompression);
      if (mapped.format == VK_FORMAT_UNDEFINED) {
        return false;
      }
      VkFormatProperties properties{};
      Vk().vkGetPhysicalDeviceFormatProperties(mPhysical, mapped.format, &properties);
      return (properties.optimalTilingFeatures & wanted) == wanted;
    };
    for (int headIndex = 0; headIndex < mDeviceContext.GetHeadCount(); ++headIndex) {
      Head& head = mDeviceContext.GetHead(static_cast<std::uint32_t>(headIndex));
      head.adapterModes.clear();
      head.validFormats1.clear();
      for (std::int32_t format = 1; format < 8; ++format) {
        if (
          supports(
            dxgi::RenderTargetFormatToDxgi(static_cast<std::uint32_t>(format)), VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT
          )
        ) {
          head.validFormats1.push_back(format);
        }
      }
      head.validFormats2.clear();
      for (std::int32_t format = 1; format < 20; ++format) {
        if (
          supports(dxgi::TextureFormatToDxgi(static_cast<std::uint32_t>(format)), VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT)
        ) {
          head.validFormats2.push_back(format);
        }
      }
      head.mStrs.clear();
    }
  }

  void DeviceVulkan::Setup(
    DeviceContext* const context
  )
  {
    // Added in our engine implementation (ren_RayTracing): no ray queries on this device yet; a
    // Direct3D 12 device made earlier in the session may have set it.
    effects::gRayQueryShaders = false;
    mCurThreadId = static_cast<int>(::GetCurrentThreadId());
    mLog.clear();
    if (backend::SetupFailureRequested("vulkan")) {
      ThrowError("DeviceVulkan.cpp", __LINE__, "device creation failed on request (SCFA_GAL_FAIL_SETUP)");
    }
    if (!Vk().LoadGlobal()) {
      ThrowError("DeviceVulkan.cpp", __LINE__, "Vulkan is not available (vulkan-1.dll)");
    }
    effects::ShaderCompiler& compiler = effects::ShaderCompiler::Instance();
    if (!compiler.Available()) {
      ThrowError("DeviceVulkan.cpp", __LINE__, compiler.LoadError().c_str());
    }
    if (imaging::ImageCodec::Instance() == nullptr) {
      ThrowError("DeviceVulkan.cpp", __LINE__, "no texture decoder (d3dx11_43.dll and a WARP device are needed)");
    }
    mDeviceContext = *context;

    CreateInstance();
    mSwapChains.resize(static_cast<std::size_t>(context->GetHeadCount()));
    mSurfaceLifecycle.SetHeadCount(mSwapChains.size());
    for (int headIndex = 0; headIndex < context->GetHeadCount(); ++headIndex) {
      SwapChain& swapChain = mSwapChains[static_cast<std::size_t>(headIndex)];
      swapChain.window = context->GetHead(static_cast<std::uint32_t>(headIndex)).mWindow;
      TakeSurface(swapChain);
    }
    PickPhysicalDevice(context->mAdapter);
    CreateLogicalDevice();
    CreateFrames();
    BeginCommandBuffer();
    CreateLayouts();
    CreateNullImages();
    CreateGpuDrivenObjects();
    CreateRayTracingObjects();
    CreateSwapChains(*context);
    AcquireNextImages();

    std::fill(std::begin(mStreamFrequencies), std::end(mStreamFrequencies), 0);
    mPipelineState.reset(new PipelineStateVulkan());
    ResetState();
    CheckAvailableFormats(context);
    CreateRenderTargets();
    scfa::Logf(
      "Vulkan: ready (%d head(s), effects through the FAF effect layer, %s SPIR-V, shader cache %s, vsync %s)",
      mDeviceContext.GetHeadCount(),
      compiler.Version().c_str(),
      effects::ShaderCacheDirectory().empty() ? "off" : effects::ShaderCacheDirectory().c_str(),
      mDeviceContext.mVSync ? "on" : "off"
    );
    // ren_Info's facts, logged once here until the console command lands.
    DeviceRuntimeInfo runtimeInfo;
    if (GetRuntimeInfo(runtimeInfo)) {
      common::LogRuntimeInfo("Vulkan", runtimeInfo);
    }
    mSetUp = true;
  }

  bool DeviceVulkan::GetRuntimeInfo(
    DeviceRuntimeInfo& out
  )
  {
    if (mPhysical == VK_NULL_HANDLE || mDevice == VK_NULL_HANDLE) {
      return false;
    }
    out.api = "Vulkan";
    out.adapter = mProperties.deviceName;
    out.vendorId = mProperties.vendorID;
    out.deviceId = mProperties.deviceID;
    char text[160]{};
    std::snprintf(text, sizeof(text), "%s (0x%08X)", mDriverName.c_str(), mProperties.driverVersion);
    out.driverVersion = text;
    std::snprintf(
      text,
      sizeof(text),
      "Vulkan %u.%u.%u",
      VK_API_VERSION_MAJOR(mProperties.apiVersion),
      VK_API_VERSION_MINOR(mProperties.apiVersion),
      VK_API_VERSION_PATCH(mProperties.apiVersion)
    );
    out.featureLevel = text;
    out.integratedGpu = mProperties.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU;
    out.rayTracingHardware = mRayTracingHardware;

    // Device-local heaps count as video memory, the rest as shared system
    // memory; the budget extension adds what the driver allows and uses now.
    VkPhysicalDeviceMemoryBudgetPropertiesEXT budget{};
    budget.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_BUDGET_PROPERTIES_EXT;
    VkPhysicalDeviceMemoryProperties2 memory{};
    memory.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_PROPERTIES_2;
    memory.pNext = mMemoryBudget ? &budget : nullptr;
    Vk().vkGetPhysicalDeviceMemoryProperties2(mPhysical, &memory);
    for (std::uint32_t heap = 0U; heap < memory.memoryProperties.memoryHeapCount; ++heap) {
      const bool local = (memory.memoryProperties.memoryHeaps[heap].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT) != 0U;
      (local ? out.dedicatedVideoMemory : out.sharedSystemMemory) += memory.memoryProperties.memoryHeaps[heap].size;
      if (mMemoryBudget) {
        (local ? out.localBudget : out.nonLocalBudget) += budget.heapBudget[heap];
        (local ? out.localUsage : out.nonLocalUsage) += budget.heapUsage[heap];
      }
    }

    if (!mSwapChains.empty()) {
      const SwapChain& swapChain = mSwapChains.front();
      const VkPresentModeKHR mode = swapChain.presentMode;
      std::snprintf(
        text,
        sizeof(text),
        "%ux%u %s %u images%s",
        swapChain.extent.width,
        swapChain.extent.height,
        (mode == VK_PRESENT_MODE_FIFO_KHR)        ? "FIFO"
          : (mode == VK_PRESENT_MODE_MAILBOX_KHR) ? "mailbox"
                                                  : "immediate",
        static_cast<unsigned>(swapChain.images.size()),
        (mSwapChains.size() > 1U) ? ", more heads" : ""
      );
      out.swapChain = text;
    }
    out.vsync = mDeviceContext.mVSync;
    out.gpuDrivenFeatures = GetGpuDrivenFeatures();
    return true;
  }

  void DeviceVulkan::ResetState()
  {
    mCurrent = RenderState{};
    mCurrent.rasterizer.cullMode = 1U;
    mCurrent.rasterizer.frontCounterClockwise = true;
    mCurrent.depthStencil.depthFunc = 8U;
  }

  // ---------------------------------------------------------------------------
  // Submission

  void DeviceVulkan::CheckFrame(
    const int line,
    const VkResult result,
    const char* const during
  )
  {
    switch (vulkan::JudgeFrameResult(result, mSetUp)) {
    case vulkan::FrameFailure::None:
      return;
    case vulkan::FrameFailure::Throw:
      CheckVk("DeviceVulkan.cpp", line, result);
      return;
    case vulkan::FrameFailure::End:
      if (result == VK_ERROR_DEVICE_LOST) {
        ReportDeviceFault();
      }
      scfa::Die("%s", vulkan::FrameEndMessage(result, vulkan::ResultName(result), during, line).c_str());
    }
  }

  void DeviceVulkan::ReportDeviceFault() noexcept
  {
    if (mDeviceFaultInfo == nullptr) {
      return;
    }
    VkDeviceFaultCountsEXT counts{};
    counts.sType = VK_STRUCTURE_TYPE_DEVICE_FAULT_COUNTS_EXT;
    if (mDeviceFaultInfo(mDevice, &counts, nullptr) != VK_SUCCESS) {
      scfa::Logf("Vulkan: the driver gave no fault report for the lost device");
      return;
    }
    std::vector<VkDeviceFaultAddressInfoEXT> addresses(counts.addressInfoCount);
    std::vector<VkDeviceFaultVendorInfoEXT> vendor(counts.vendorInfoCount);
    counts.vendorBinarySize = 0U;
    VkDeviceFaultInfoEXT info{};
    info.sType = VK_STRUCTURE_TYPE_DEVICE_FAULT_INFO_EXT;
    info.pAddressInfos = addresses.empty() ? nullptr : addresses.data();
    info.pVendorInfos = vendor.empty() ? nullptr : vendor.data();
    const VkResult result = mDeviceFaultInfo(mDevice, &counts, &info);
    if (result != VK_SUCCESS && result != VK_INCOMPLETE) {
      scfa::Logf("Vulkan: the driver gave no fault report for the lost device (%s)", vulkan::ResultName(result));
      return;
    }
    scfa::Logf("Vulkan: device fault: %s", info.description);
    static constexpr const char* kAddressTypes[] = {
      "none",
      "read",
      "write",
      "execute",
      "instruction pointer unknown",
      "instruction pointer invalid",
      "instruction pointer fault"
    };
    for (std::uint32_t index = 0U; index < counts.addressInfoCount; ++index) {
      const VkDeviceFaultAddressInfoEXT& address = addresses[index];
      const auto type = static_cast<std::size_t>(address.addressType);
      scfa::Logf(
        "Vulkan: device fault address %u: %s at 0x%llX (+-0x%llX)",
        index,
        type < std::size(kAddressTypes) ? kAddressTypes[type] : "unknown",
        static_cast<unsigned long long>(address.reportedAddress),
        static_cast<unsigned long long>(address.addressPrecision)
      );
    }
    for (std::uint32_t index = 0U; index < counts.vendorInfoCount; ++index) {
      const VkDeviceFaultVendorInfoEXT& entry = vendor[index];
      scfa::Logf(
        "Vulkan: device fault vendor info %u: %s (code 0x%llX, data 0x%llX)",
        index,
        entry.description,
        static_cast<unsigned long long>(entry.vendorFaultCode),
        static_cast<unsigned long long>(entry.vendorFaultData)
      );
    }
  }

  VkCommandBuffer DeviceVulkan::NextCommandBuffer()
  {
    Frame& frame = mFrames[mFrameIndex];
    if (frame.used == frame.buffers.size()) {
      VkCommandBufferAllocateInfo info{};
      info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
      info.commandPool = frame.pool;
      info.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
      info.commandBufferCount = 1U;
      VkCommandBuffer buffer = VK_NULL_HANDLE;
      CheckFrame(__LINE__, Vk().vkAllocateCommandBuffers(mDevice, &info, &buffer), "allocating a command buffer");
      frame.buffers.push_back(buffer);
    }
    const VkCommandBuffer next = frame.buffers[frame.used++];
    VkCommandBufferBeginInfo begin{};
    begin.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    CheckFrame(__LINE__, Vk().vkBeginCommandBuffer(next, &begin), "beginning a command buffer");
    return next;
  }

  VkCommandBuffer DeviceVulkan::WorkAhead(
    const bool wait
  )
  {
    const bool first = mAhead == VK_NULL_HANDLE;
    if (first) {
      mAhead = NextCommandBuffer();
    }
    if (first || wait) {
      TransferBarrier(mAhead);
    }
    return mAhead;
  }

  void DeviceVulkan::BeginCommandBuffer()
  {
    mCommands = NextCommandBuffer();
    mViewportDirty = true;
  }

  void DeviceVulkan::Submit(
    const bool wait,
    const bool present
  )
  {
    EndRendering();
    CheckFrame(__LINE__, Vk().vkEndCommandBuffer(mCommands), "ending a command buffer");
    const VkCommandBuffer ahead = std::exchange(mAhead, nullptr);
    if (ahead != VK_NULL_HANDLE) {
      TransferBarrier(ahead);
      CheckFrame(__LINE__, Vk().vkEndCommandBuffer(ahead), "ending the work ahead");
    }

    std::vector<VkSemaphoreSubmitInfo> waits;
    std::vector<VkSemaphoreSubmitInfo> signals;
    Frame& frame = mFrames[mFrameIndex];
    for (std::size_t index = 0U; index < mSwapChains.size(); ++index) {
      SwapChain& swapChain = mSwapChains[index];
      if (swapChain.acquireWaitPending && index < frame.acquire.size() && frame.acquire[index] != VK_NULL_HANDLE) {
        // The first submission after an acquire waits for the image.
        VkSemaphoreSubmitInfo semaphore{};
        semaphore.sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO;
        semaphore.semaphore = frame.acquire[index];
        semaphore.stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
        waits.push_back(semaphore);
      }
      if (present && swapChain.hasImage) {
        VkSemaphoreSubmitInfo semaphore{};
        semaphore.sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO;
        semaphore.semaphore = swapChain.renderFinished[swapChain.acquired];
        semaphore.stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
        signals.push_back(semaphore);
      }
    }
    const std::uint64_t serial = ++mSubmittedSerial;
    VkSemaphoreSubmitInfo timeline{};
    timeline.sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO;
    timeline.semaphore = mTimeline;
    timeline.value = serial;
    timeline.stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    signals.push_back(timeline);

    VkCommandBufferSubmitInfo commands[2]{};
    std::uint32_t commandCount = 0U;
    for (const VkCommandBuffer buffer : {ahead, mCommands}) {
      if (buffer != VK_NULL_HANDLE) {
        commands[commandCount].sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO;
        commands[commandCount++].commandBuffer = buffer;
      }
    }
    VkSubmitInfo2 submit{};
    submit.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO_2;
    submit.waitSemaphoreInfoCount = static_cast<std::uint32_t>(waits.size());
    submit.pWaitSemaphoreInfos = waits.data();
    submit.commandBufferInfoCount = commandCount;
    submit.pCommandBufferInfos = commands;
    submit.signalSemaphoreInfoCount = static_cast<std::uint32_t>(signals.size());
    submit.pSignalSemaphoreInfos = signals.data();
    CheckFrame(__LINE__, Vk().vkQueueSubmit2(mQueue, 1U, &submit, VK_NULL_HANDLE), "submitting");
    frame.serial = serial;
    // Waited once; later submissions of the frame need not wait again.
    for (SwapChain& swapChain : mSwapChains) {
      swapChain.acquireWaitPending = false;
    }
    if (wait) {
      WaitForSerial(serial);
    }
    // ren_VulkanDynamicConstants changes only between frames, before the carried pass takes its set.
    if (present) {
      mDynamicConstants = gVulkanDynamicConstants;
    }
    // A submission in the middle of a pass (an upload between BeginPass and
    // the draw) leaves the pass's draws for the next command buffer. Its upload memory and set are taken before
    // that one is begun: once the device is set up, a failure there ends the program, as the next frame would
    // record into the command buffer just submitted (CheckFrame).
    try {
      CarryBoundPass();
    } catch (const Error& error) {
      if (!mSetUp) {
        throw;
      }
      scfa::Die(
        "Vulkan: %s while carrying a pass into the next command buffer (%s(%d)), so the game cannot continue.",
        error.what(),
        error.GetFile(),
        error.GetLine()
      );
    }
    CollectCompleted();
    if (!present) {
      BeginCommandBuffer();
    }
  }

  void DeviceVulkan::WaitForSerial(
    const std::uint64_t serial
  )
  {
    if (serial == 0U) {
      return;
    }
    VkSemaphoreWaitInfo info{};
    info.sType = VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO;
    info.semaphoreCount = 1U;
    info.pSemaphores = &mTimeline;
    info.pValues = &serial;
    CheckFrame(__LINE__, Vk().vkWaitSemaphores(mDevice, &info, ~0ULL), "waiting for a submission");
  }

  void DeviceVulkan::CollectCompleted()
  {
    std::uint64_t completed = 0U;
    Vk().vkGetSemaphoreCounterValue(mDevice, mTimeline, &completed);
    mUpload.Retire(completed);
    std::size_t kept = 0U;
    for (std::size_t index = 0U; index < mGarbage.size(); ++index) {
      Garbage& garbage = mGarbage[index];
      if (garbage.serial <= completed) {
        if (garbage.view != VK_NULL_HANDLE) {
          Vk().vkDestroyImageView(mDevice, garbage.view, nullptr);
        }
        if (garbage.image != VK_NULL_HANDLE) {
          Vk().vkDestroyImage(mDevice, garbage.image, nullptr);
        }
        if (garbage.buffer != VK_NULL_HANDLE) {
          Vk().vkDestroyBuffer(mDevice, garbage.buffer, nullptr);
        }
        mMemory.Free(garbage.memory);
        continue;
      }
      if (kept != index) {
        mGarbage[kept] = garbage;
      }
      ++kept;
    }
    mGarbage.resize(kept);
  }

  void DeviceVulkan::AcquireNextImages()
  {
    Frame& frame = mFrames[mFrameIndex];
    for (std::size_t index = 0U; index < mSwapChains.size(); ++index) {
      SwapChain& swapChain = mSwapChains[index];
      swapChain.hasImage = false;
      if (swapChain.swapchain == VK_NULL_HANDLE) {
        continue;
      }
      // A scaled head's swap chain follows the window: made again once it's out of date (only the window's
      // images change; the engine's targets keep their size). Until the window has an area again, the frame
      // isn't presented.
      if (swapChain.scaled && swapChain.stale && !RecreateStaleSwapChain(swapChain)) {
        continue;
      }
      const auto acquire = [&] {
        return Vk().vkAcquireNextImageKHR(
          mDevice, swapChain.swapchain, ~0ULL, frame.acquire[index], VK_NULL_HANDLE, &swapChain.acquired
        );
      };
      VkResult result = acquire();
      if (result == VK_ERROR_OUT_OF_DATE_KHR && swapChain.scaled) {
        // Nothing was acquired, so the acquire semaphore wasn't signalled and may be used again.
        swapChain.stale = true;
        if (!RecreateStaleSwapChain(swapChain)) {
          continue;
        }
        result = acquire();
      }
      if (result == VK_SUCCESS || result == VK_SUBOPTIMAL_KHR) {
        swapChain.hasImage = true;
        swapChain.acquireWaitPending = true;
        // Suboptimal still presents this image. The swap chain is made again before the next acquire, unless a new
        // one would take its size and pre-transform again and that pre-transform is not the surface's current
        // transform (RemakeSuboptimalSwapChain).
        if (result == VK_SUBOPTIMAL_KHR && swapChain.scaled) {
          swapChain.stale = swapChain.stale || SuboptimalSwapChainIsStale(swapChain);
        }
      } else if (result == VK_ERROR_OUT_OF_DATE_KHR && swapChain.scaled) {
        swapChain.stale = true;
      } else if (result == VK_ERROR_DEVICE_LOST) {
        CheckFrame(__LINE__, result, "acquiring a swap-chain image");
      } else {
        scfa::Warnf(
          "Vulkan: acquiring head %u's image failed (%s)", static_cast<unsigned>(index), vulkan::ResultName(result)
        );
        // A surface that went: TestCooperativeLevel lets go of it and takes the next.
        swapChain.surfaceLost = swapChain.surfaceLost || result == VK_ERROR_SURFACE_LOST_KHR;
      }
    }
  }

  std::uint32_t DeviceVulkan::AcquiredImage(
    const std::uint32_t swapChain
  )
  {
    return (swapChain < mSwapChains.size()) ? mSwapChains[swapChain].acquired : 0U;
  }

  bool DeviceVulkan::HasAcquiredImage(
    const std::uint32_t swapChain
  ) const noexcept
  {
    return swapChain < mSwapChains.size() && mSwapChains[swapChain].hasImage;
  }

  vulkan::UploadAllocation DeviceVulkan::AllocateUpload(
    const VkDeviceSize bytes,
    const VkDeviceSize alignment
  )
  {
    const std::lock_guard<std::recursive_mutex> lock(mMutex);
    static std::uint64_t sinceSubmit = 0U;
    sinceSubmit += mUpload.TakeAllocatedBytes();
    if (sinceSubmit > (96ULL << 20U) && !mPreparingDraw) {
      sinceSubmit = 0U;
      Submit(mUpload.BusyBytes() > (384ULL << 20U), false);
    }
    return mUpload.Allocate(bytes, std::max<VkDeviceSize>(alignment, 16U), RecordingSerial());
  }

  vulkan::TrackedBuffer DeviceVulkan::CreateDeviceBuffer(
    const VkDeviceSize bytes,
    const VkBufferUsageFlags usage,
    const VkMemoryPropertyFlags memory
  )
  {
    const std::lock_guard<std::recursive_mutex> lock(mMutex);
    vulkan::TrackedBuffer buffer;
    VkBufferCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    info.size = bytes;
    info.usage = usage;
    info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    CheckVk("DeviceVulkan.cpp", __LINE__, Vk().vkCreateBuffer(mDevice, &info, nullptr, &buffer.buffer));
    VkMemoryRequirements requirements{};
    Vk().vkGetBufferMemoryRequirements(mDevice, buffer.buffer, &requirements);
    buffer.memory = mMemory.Allocate(requirements, memory, true);
    CheckVk(
      "DeviceVulkan.cpp",
      __LINE__,
      Vk().vkBindBufferMemory(mDevice, buffer.buffer, buffer.memory.memory, buffer.memory.offset)
    );
    buffer.size = bytes;
    return buffer;
  }

  void DeviceVulkan::TransferBarrier(
    const VkCommandBuffer commands
  )
  {
    // Copies just recorded are visible to everything after (vertex input, shaders, later copies).
    VkMemoryBarrier2 barrier{};
    barrier.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2;
    barrier.srcStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    barrier.srcAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT;
    barrier.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    barrier.dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
    VkDependencyInfo dependency{};
    dependency.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
    dependency.memoryBarrierCount = 1U;
    dependency.pMemoryBarriers = &barrier;
    Vk().vkCmdPipelineBarrier2(commands, &dependency);
  }

  void DeviceVulkan::HostReadBarrier()
  {
    // Waiting for the submission on the host does not make the device's writes visible to it: the wait's
    // scope covers only device accesses (the specification's "host access types"). A GPU whose caches a
    // submission's end does not flush, as a phone's can be, would hand the host stale bytes without this.
    VkMemoryBarrier2 barrier{};
    barrier.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2;
    barrier.srcStageMask = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;
    barrier.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
    barrier.dstStageMask = VK_PIPELINE_STAGE_2_HOST_BIT;
    barrier.dstAccessMask = VK_ACCESS_2_HOST_READ_BIT;
    VkDependencyInfo dependency{};
    dependency.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
    dependency.memoryBarrierCount = 1U;
    dependency.pMemoryBarriers = &barrier;
    Vk().vkCmdPipelineBarrier2(mCommands, &dependency);
  }

  void DeviceVulkan::UploadBuffer(
    vulkan::TrackedBuffer& destination,
    const VkDeviceSize offset,
    const void* const data,
    const VkDeviceSize bytes
  )
  {
    const std::lock_guard<std::recursive_mutex> lock(mMutex);
    const vulkan::UploadAllocation upload = AllocateUpload(bytes, 16U);
    std::memcpy(upload.cpu, data, static_cast<std::size_t>(bytes));
    const VkBufferCopy region{upload.offset, offset, bytes};
    if (gVulkanWorkAhead && destination.order.MayGoAhead(RecordingSerial())) {
      // The render pass the caller is in goes on.
      const VkCommandBuffer ahead = WorkAhead(destination.order.WorkAhead(RecordingSerial()));
      Vk().vkCmdCopyBuffer(ahead, upload.buffer, destination.buffer, 1U, &region);
      return;
    }
    destination.order.WorkInOrder(RecordingSerial());
    EndRendering();
    // Earlier draws may still read the old contents (write-after-read).
    TransferBarrier();
    Vk().vkCmdCopyBuffer(mCommands, upload.buffer, destination.buffer, 1U, &region);
    TransferBarrier();
  }

  void DeviceVulkan::ReleaseBufferCopy(
    VertexBuffer& buffer
  )
  {
    static_cast<VertexBufferVulkan&>(buffer).Storage().ReleaseCopy();
  }

  void DeviceVulkan::ReleaseBufferCopy(
    IndexBuffer& buffer
  )
  {
    static_cast<IndexBufferVulkan&>(buffer).Storage().ReleaseCopy();
  }

  void DeviceVulkan::CopyWrittenOnly(
    VertexBuffer& buffer
  )
  {
    static_cast<VertexBufferVulkan&>(buffer).Storage().MarkWrittenOnly();
  }

  void DeviceVulkan::CopyLockedRangeOnly(
    VertexBuffer& buffer
  )
  {
    static_cast<VertexBufferVulkan&>(buffer).Storage().CopyLockedRangeOnly();
  }

  void DeviceVulkan::CopyLockedRangeOnly(
    IndexBuffer& buffer
  )
  {
    static_cast<IndexBufferVulkan&>(buffer).Storage().CopyLockedRangeOnly();
  }

  void DeviceVulkan::PrepareToRead(
    RenderTarget& target
  )
  {
    const std::lock_guard<std::recursive_mutex> lock(mMutex);
    Transition(static_cast<RenderTargetVulkan&>(target).Current().image, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
  }

  bool DeviceVulkan::CopyVertexBufferRegion(
    VertexBuffer& destination,
    const std::uint32_t destinationOffset,
    VertexBuffer& source,
    const std::uint32_t sourceOffset,
    const std::uint32_t byteCount
  )
  {
    BufferStorageVulkan& to = static_cast<VertexBufferVulkan&>(destination).Storage();
    BufferStorageVulkan& from = static_cast<VertexBufferVulkan&>(source).Storage();
    vulkan::TrackedBuffer* const target = to.CopyDestination();
    // A dynamic destination lives in upload memory the CPU rewrites; only
    // device-local buffers take GPU copies.
    if (
      &to == &from || byteCount == 0U || target == nullptr || target->buffer == VK_NULL_HANDLE ||
      static_cast<std::uint64_t>(destinationOffset) + byteCount > to.ByteWidth() ||
      static_cast<std::uint64_t>(sourceOffset) + byteCount > from.ByteWidth()
    ) {
      return false;
    }
    const std::lock_guard<std::recursive_mutex> lock(mMutex);
    // The source first: a dynamic buffer may take a new upload copy.
    VkBuffer sourceBuffer = VK_NULL_HANDLE;
    VkDeviceSize sourceBase = 0U;
    from.PrepareForDraw(*this, sourceBuffer, sourceBase);
    if (sourceBuffer == VK_NULL_HANDLE) {
      return false;
    }
    target->order.WorkInOrder(RecordingSerial());
    // Copies are not allowed inside dynamic rendering; the barriers order the
    // copy after earlier draws and writes (write-after-read on the
    // destination, read-after-write on the source) and before later draws.
    EndRendering();
    TransferBarrier();
    const VkBufferCopy region{sourceBase + sourceOffset, destinationOffset, byteCount};
    Vk().vkCmdCopyBuffer(mCommands, sourceBuffer, target->buffer, 1U, &region);
    TransferBarrier();
    return true;
  }

  bool DeviceVulkan::CopyDepthStencil(
    DepthStencilTarget& destination,
    DepthStencilTarget& source
  )
  {
    auto& to = static_cast<DepthStencilTargetVulkan&>(destination);
    auto& from = static_cast<DepthStencilTargetVulkan&>(source);
    vulkan::TrackedImage& target = to.Image();
    vulkan::TrackedImage& origin = from.Image();
    if (
      &to == &from || target.image == VK_NULL_HANDLE || origin.image == VK_NULL_HANDLE ||
      target.format != origin.format || target.width != origin.width || target.height != origin.height
    ) {
      return false;
    }
    const std::lock_guard<std::recursive_mutex> lock(mMutex);
    // Copies are not allowed inside dynamic rendering; the barriers of Transition order it after the draws that wrote
    // the depth.
    EndRendering();
    Transition(origin, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    TransitionForTransferWrite(target);
    VkImageCopy region{};
    region.srcSubresource = {AspectOf(origin.format), 0U, 0U, 1U};
    region.dstSubresource = {AspectOf(target.format), 0U, 0U, 1U};
    region.extent = {origin.width, origin.height, 1U};
    Vk().vkCmdCopyImage(
      mCommands,
      origin.image,
      VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
      target.image,
      VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
      1U,
      &region
    );
    return true;
  }

  void DeviceVulkan::TransitionForTransferWrite(
    vulkan::TrackedImage& image
  )
  {
    // Already TRANSFER_DST - an upload or copy wrote it earlier and nothing
    // read it since: Transition records no barrier then, so order the two
    // transfer writes here (write-after-write).
    if (
      image.image != VK_NULL_HANDLE && image.layout == VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL &&
      !image.contents.OnlyNoted()
    ) {
      image.contents.Overwritten();
      EndRendering();
      TransferBarrier();
      return;
    }
    Transition(image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
  }

  void DeviceVulkan::Transition(
    vulkan::TrackedImage& image,
    const VkImageLayout layout
  )
  {
    const bool forPass =
      layout == VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL || layout == VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    if (image.image != VK_NULL_HANDLE && image.contents.OnlyNoted() && !forPass) {
      StoreClear(image);
    }
    if (image.image == VK_NULL_HANDLE || image.layout == layout) {
      return;
    }
    if (layout == VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL || layout == VK_IMAGE_LAYOUT_GENERAL) {
      image.contents.Overwritten(); // what comes next writes it
    }
    EndRendering();
    VkImageMemoryBarrier2 barrier{};
    barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2;
    barrier.srcStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    barrier.srcAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT;
    barrier.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    barrier.dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
    // Added in our engine implementation (ren_VulkanPreciseBarriers): wait only for the stages that
    // used the image and hold only the ones that use it next, instead of draining the GPU at every
    // switch.
    if (gVulkanPreciseBarriers) {
      VkPipelineStageFlags2 srcStages = 0U;
      VkAccessFlags2 srcAccess = 0U;
      VkPipelineStageFlags2 dstStages = 0U;
      VkAccessFlags2 dstAccess = 0U;
      if (
        vulkan::LayoutScope(image.layout, true, srcStages, srcAccess) &&
        vulkan::LayoutScope(layout, false, dstStages, dstAccess)
      ) {
        barrier.srcStageMask = srcStages;
        barrier.srcAccessMask = srcAccess;
        barrier.dstStageMask = dstStages;
        barrier.dstAccessMask = dstAccess;
      }
    }
    barrier.oldLayout = image.layout;
    barrier.newLayout = layout;
    barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.image = image.image;
    barrier.subresourceRange = {AspectOf(image.format), 0U, VK_REMAINING_MIP_LEVELS, 0U, VK_REMAINING_ARRAY_LAYERS};
    VkDependencyInfo dependency{};
    dependency.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
    dependency.imageMemoryBarrierCount = 1U;
    dependency.pImageMemoryBarriers = &barrier;
    Vk().vkCmdPipelineBarrier2(mCommands, &dependency);
    image.layout = layout;
  }

  void DeviceVulkan::UploadImageLevel(
    vulkan::TrackedImage& destination,
    const DXGI_FORMAT format,
    const std::uint32_t level,
    const std::uint32_t layer,
    const void* const data
  )
  {
    const std::lock_guard<std::recursive_mutex> lock(mMutex);
    const std::uint32_t width = std::max(1U, destination.width >> level);
    const std::uint32_t height = std::max(1U, destination.height >> level);
    const std::uint32_t depth = std::max(1U, destination.depth >> level);
    const dxgi::LevelLayout layout = dxgi::ComputeLevelLayout(format, width, height);
    // BC data for an R8G8B8A8 image goes up as the texels a device with BC textures samples.
    const bool decoded = vulkan::DecodedOnCpu(format, destination.format);
    const VkDeviceSize bytes =
      decoded ? static_cast<VkDeviceSize>(width) * height * 4U : static_cast<VkDeviceSize>(layout.ByteSize()) * depth;
    const vulkan::UploadAllocation upload = AllocateUpload(bytes, 16U);
    if (decoded) {
      imaging::DecodeBc123(format, data, layout.rowPitch, width, height, upload.cpu);
    } else {
      std::memcpy(upload.cpu, data, static_cast<std::size_t>(bytes));
    }
    EndRendering();
    TransitionForTransferWrite(destination);
    VkBufferImageCopy region{};
    region.bufferOffset = upload.offset;
    region.imageSubresource = {AspectOf(destination.format) & VK_IMAGE_ASPECT_COLOR_BIT, level, layer, 1U};
    region.imageExtent = {width, height, depth};
    Vk().vkCmdCopyBufferToImage(
      mCommands, upload.buffer, destination.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1U, &region
    );
  }

  void DeviceVulkan::ReadImageLevel(
    vulkan::TrackedImage& source,
    const DXGI_FORMAT format,
    const std::uint32_t level,
    const std::uint32_t layer,
    std::vector<std::uint8_t>& bytes
  )
  {
    const std::lock_guard<std::recursive_mutex> lock(mMutex);
    const std::uint32_t width = std::max(1U, source.width >> level);
    const std::uint32_t height = std::max(1U, source.height >> level);
    const dxgi::LevelLayout layout = dxgi::ComputeLevelLayout(format, width, height);
    // BC data an R8G8B8A8 image holds comes back compressed again (lossy, as D3DX would compress it).
    const bool decoded = vulkan::DecodedOnCpu(format, source.format);
    vulkan::TrackedBuffer readback;
    VkBufferCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    info.size = decoded ? static_cast<VkDeviceSize>(width) * height * 4U : layout.ByteSize();
    info.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    CheckVk("DeviceVulkan.cpp", __LINE__, Vk().vkCreateBuffer(mDevice, &info, nullptr, &readback.buffer));
    VkMemoryRequirements requirements{};
    Vk().vkGetBufferMemoryRequirements(mDevice, readback.buffer, &requirements);
    readback.memory =
      mMemory.Allocate(requirements, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, true);
    CheckVk(
      "DeviceVulkan.cpp",
      __LINE__,
      Vk().vkBindBufferMemory(mDevice, readback.buffer, readback.memory.memory, readback.memory.offset)
    );

    EndRendering();
    Transition(source, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    VkBufferImageCopy region{};
    region.imageSubresource = {AspectOf(source.format) & VK_IMAGE_ASPECT_COLOR_BIT, level, layer, 1U};
    region.imageExtent = {width, height, 1U};
    Vk().vkCmdCopyImageToBuffer(
      mCommands, source.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, readback.buffer, 1U, &region
    );
    HostReadBarrier();
    Submit(true, false);
    HRESULT encoded = S_OK;
    if (decoded) {
      bytes.resize(layout.ByteSize());
      encoded = imaging::EncodeBc123WithDirectXTex(
        format, readback.memory.mapped, width, height, bytes.data(), layout.rowPitch
      );
    } else {
      bytes.assign(readback.memory.mapped, readback.memory.mapped + layout.ByteSize());
    }
    Vk().vkDestroyBuffer(mDevice, readback.buffer, nullptr);
    mMemory.Free(readback.memory);
    CheckHresult("DeviceVulkan.cpp", __LINE__, encoded);
  }

  void DeviceVulkan::ReadImage(
    vulkan::TrackedImage& source,
    const DXGI_FORMAT format,
    imaging::Image& image
  )
  {
    const std::lock_guard<std::recursive_mutex> lock(mMutex);
    if (source.image == VK_NULL_HANDLE) {
      ThrowError("DeviceVulkan.cpp", __LINE__, "the back buffer has no image (the window has no surface)");
    }
    image.Allocate(format, source.width, source.height, source.mipLevels, source.layers);
    for (std::uint32_t layer = 0U; layer < source.layers; ++layer) {
      for (std::uint32_t level = 0U; level < source.mipLevels; ++level) {
        std::vector<std::uint8_t> bytes;
        ReadImageLevel(source, format, level, layer, bytes);
        const imaging::Image::Subresource& subresource = image.subresources[layer * source.mipLevels + level];
        std::memcpy(
          image.bytes.data() + subresource.offset,
          bytes.data(),
          std::min<std::size_t>(bytes.size(), subresource.slicePitch)
        );
      }
    }
    // A back buffer of an R8G8B8A8 swap chain (CreateSwapChain), read as the engine's B8G8R8A8.
    if (vulkan::OtherChannelOrder(source.format, vulkan::ToVulkanTexture(format).format)) {
      for (std::size_t pixel = 0U; pixel + 3U < image.bytes.size(); pixel += 4U) {
        std::swap(image.bytes[pixel], image.bytes[pixel + 2U]);
      }
    }
  }

  void DeviceVulkan::Retire(
    vulkan::TrackedImage& image,
    const VkImageView view
  )
  {
    const std::lock_guard<std::recursive_mutex> lock(mMutex);
    Garbage garbage;
    garbage.serial = RecordingSerial();
    garbage.view = view;
    if (image.owned) {
      garbage.image = image.image;
      garbage.memory = image.memory;
    }
    mGarbage.push_back(garbage);
  }

  void DeviceVulkan::Retire(
    vulkan::TrackedBuffer& buffer
  )
  {
    const std::lock_guard<std::recursive_mutex> lock(mMutex);
    Garbage garbage;
    garbage.serial = RecordingSerial();
    garbage.buffer = buffer.buffer;
    garbage.memory = buffer.memory;
    mGarbage.push_back(garbage);
    buffer = vulkan::TrackedBuffer{};
  }

  // ---------------------------------------------------------------------------
  // Rendering scope

  VkImageView DeviceVulkan::TargetView(
    VkFormat& format,
    vulkan::TrackedImage*& image,
    std::uint32_t& width,
    std::uint32_t& height
  )
  {
    if (outputContext_.surface == nullptr) {
      format = VK_FORMAT_UNDEFINED;
      image = nullptr;
      return VK_NULL_HANDLE;
    }
    auto* const target = static_cast<RenderTargetVulkan*>(outputContext_.surface.get());
    RenderTargetVulkan::Buffer& buffer = target->Current();
    // A back buffer whose head has no image (TestCooperativeLevel, a failed acquire): what would draw into it
    // draws into none, as a lost Direct3D 9 device's draws do nothing. The draws are left out
    // (TargetIsImagelessBackBuffer); a clear clears the depth target alone.
    if (buffer.view == VK_NULL_HANDLE) {
      format = VK_FORMAT_UNDEFINED;
      image = nullptr;
      return VK_NULL_HANDLE;
    }
    format = buffer.image.format;
    image = &buffer.image;
    width = buffer.image.width;
    height = buffer.image.height;
    return buffer.view;
  }

  bool DeviceVulkan::TargetIsImagelessBackBuffer()
  {
    return outputContext_.surface != nullptr &&
      static_cast<RenderTargetVulkan*>(outputContext_.surface.get())->Current().view == VK_NULL_HANDLE;
  }

  void DeviceVulkan::EndRendering()
  {
    if (mRendering) {
      Vk().vkCmdEndRendering(mCommands);
      mRendering = false;
    }
  }

  DeviceVulkan::PassTargets DeviceVulkan::BoundTargets()
  {
    PassTargets targets;
    VkFormat colorFormat = VK_FORMAT_UNDEFINED;
    std::uint32_t width = 0x7FFFFFFFU;
    std::uint32_t height = 0x7FFFFFFFU;
    targets.color = TargetView(colorFormat, targets.colorImage, width, height);
    if (outputContext_.depthStencil != nullptr) {
      auto* const target = static_cast<DepthStencilTargetVulkan*>(outputContext_.depthStencil.get());
      targets.depth = target->View();
      targets.depthImage = &target->Image();
      width = std::min(width, targets.depthImage->width);
      height = std::min(height, targets.depthImage->height);
    }
    if (width != 0x7FFFFFFFU) {
      targets.width = width;
      targets.height = height;
    }
    return targets;
  }

  bool DeviceVulkan::RendersTo(
    const PassTargets& targets
  ) const noexcept
  {
    return mRendering && targets.color == mRenderingColor && targets.depth == mRenderingDepth;
  }

  void DeviceVulkan::PrepareAttachment(
    vulkan::TrackedImage* const image,
    const VkImageLayout layout
  )
  {
    if (image == nullptr || image->image == VK_NULL_HANDLE) {
      return;
    }
    if (image->layout != layout) {
      Transition(*image, layout);
      return;
    }
    // A new dynamic-rendering instance has no implicit dependency on the previous instance. A layout change supplies
    // one through Transition; an attachment kept in the same layout still needs its stores made visible to this
    // instance's load, depth tests and blending.
    const VkImageMemoryBarrier2 barrier = vulkan::AttachmentWriteBarrier(image->image, layout, AspectOf(image->format));
    VkDependencyInfo dependency{};
    dependency.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
    dependency.imageMemoryBarrierCount = 1U;
    dependency.pImageMemoryBarriers = &barrier;
    Vk().vkCmdPipelineBarrier2(mCommands, &dependency);
  }

  bool DeviceVulkan::NoteClear(
    vulkan::TrackedImage& image,
    const PassTargets& targets,
    const vulkan::PassClear& clear
  )
  {
    if (image.wholeView == VK_NULL_HANDLE || image.width != targets.width || image.height != targets.height) {
      return false;
    }
    const VkImageAspectFlags aspects = AspectOf(image.format);
    if ((aspects & VK_IMAGE_ASPECT_COLOR_BIT) != 0U) {
      VkClearValue value{};
      value.color = clear.color;
      image.contents.Clear(value);
      return true;
    }
    // The depth without its stencil, or the other way round: the rest has to be known too.
    if ((aspects & ~clear.aspects) != 0U && !image.contents.Cleared()) {
      return false;
    }
    VkClearValue value = image.contents.Cleared().value_or(VkClearValue{});
    if ((clear.aspects & VK_IMAGE_ASPECT_DEPTH_BIT) != 0U) {
      value.depthStencil.depth = clear.depthStencil.depth;
    }
    if ((clear.aspects & VK_IMAGE_ASPECT_STENCIL_BIT) != 0U) {
      value.depthStencil.stencil = clear.depthStencil.stencil;
    }
    image.contents.Clear(value);
    return true;
  }

  void DeviceVulkan::StoreClear(
    vulkan::TrackedImage& image
  )
  {
    EndRendering();
    const bool color = AspectOf(image.format) == VK_IMAGE_ASPECT_COLOR_BIT;
    PrepareAttachment(
      &image, color ? VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL : VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL
    );
    VkRenderingAttachmentInfo attachment{};
    attachment.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    attachment.imageView = image.wholeView;
    attachment.imageLayout = image.layout;
    attachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    attachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    attachment.clearValue = *image.contents.Cleared();
    VkRenderingInfo info{};
    info.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
    info.renderArea = {{0, 0}, {image.width, image.height}};
    info.layerCount = 1U;
    info.colorAttachmentCount = color ? 1U : 0U;
    info.pColorAttachments = color ? &attachment : nullptr;
    info.pDepthAttachment = color ? nullptr : &attachment;
    info.pStencilAttachment = (!color && vulkan::HasStencil(image.format)) ? &attachment : nullptr;
    Vk().vkCmdBeginRendering(mCommands, &info);
    Vk().vkCmdEndRendering(mCommands);
    image.contents.Stored();
  }

  void DeviceVulkan::BeginRendering(
    const bool writesDepth,
    const vulkan::PassClear* const clear
  )
  {
    const PassTargets targets = BoundTargets();
    if (RendersTo(targets) && !(writesDepth && mPassDropsDepth)) {
      return;
    }
    const auto& [color, depth, colorImage, depthImage, width, height] = targets;
    EndRendering();
    // What the pass does with each image's memory. A pass over a part of an image, or one that begins with a clear that
    // couldn't be noted, works on the memory: what was only noted goes there first.
    const auto opsFor = [&](vulkan::TrackedImage* const image, const bool written, const bool cleared) {
      if (image == nullptr) {
        return vulkan::PassOps{};
      }
      if (!cleared && image->width == width && image->height == height) {
        return image->contents.BeginPass(written);
      }
      if (image->contents.OnlyNoted()) {
        StoreClear(*image);
      }
      if (written) {
        image->contents.Overwritten();
      }
      return vulkan::PassOps{};
    };
    const VkImageAspectFlags clears = (clear != nullptr) ? clear->aspects : 0U;
    const vulkan::PassOps colorOps = opsFor(colorImage, true, (clears & VK_IMAGE_ASPECT_COLOR_BIT) != 0U);
    const vulkan::PassOps depthOps =
      opsFor(depthImage, writesDepth, (clears & ~VkImageAspectFlags{VK_IMAGE_ASPECT_COLOR_BIT}) != 0U);
    PrepareAttachment(colorImage, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    PrepareAttachment(depthImage, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
    VkRenderingAttachmentInfo colorAttachment{};
    colorAttachment.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    colorAttachment.imageView = color;
    colorAttachment.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    colorAttachment.loadOp = colorOps.load;
    colorAttachment.storeOp = colorOps.store;
    colorAttachment.clearValue = colorOps.cleared;
    VkRenderingAttachmentInfo depthAttachment{};
    depthAttachment.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    depthAttachment.imageView = depth;
    depthAttachment.imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    depthAttachment.loadOp = depthOps.load;
    depthAttachment.storeOp = depthOps.store;
    depthAttachment.clearValue = depthOps.cleared;
    VkRenderingAttachmentInfo stencilAttachment = depthAttachment;
    if ((clears & VK_IMAGE_ASPECT_COLOR_BIT) != 0U) {
      colorAttachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
      colorAttachment.clearValue.color = clear->color;
    }
    if ((clears & ~VkImageAspectFlags{VK_IMAGE_ASPECT_COLOR_BIT}) != 0U) {
      depthAttachment.loadOp = vulkan::LoadOpFor(clear, VK_IMAGE_ASPECT_DEPTH_BIT);
      stencilAttachment.loadOp = vulkan::LoadOpFor(clear, VK_IMAGE_ASPECT_STENCIL_BIT);
      depthAttachment.clearValue.depthStencil = stencilAttachment.clearValue.depthStencil = clear->depthStencil;
    }
    VkRenderingInfo info{};
    info.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
    info.renderArea = {{0, 0}, {width, height}};
    info.layerCount = 1U;
    info.colorAttachmentCount = (color != VK_NULL_HANDLE) ? 1U : 0U;
    info.pColorAttachments = (color != VK_NULL_HANDLE) ? &colorAttachment : nullptr;
    info.pDepthAttachment = (depth != VK_NULL_HANDLE) ? &depthAttachment : nullptr;
    info.pStencilAttachment =
      (depth != VK_NULL_HANDLE && depthImage != nullptr && vulkan::HasStencil(depthImage->format)) ? &stencilAttachment
                                                                                                   : nullptr;
    Vk().vkCmdBeginRendering(mCommands, &info);
    mRendering = true;
    mPassDropsDepth = depth != VK_NULL_HANDLE && depthOps.store == VK_ATTACHMENT_STORE_OP_DONT_CARE;
    mRenderingColor = color;
    mRenderingDepth = depth;
    mRenderingWidth = width;
    mRenderingHeight = height;
    mViewportDirty = true;
  }

  // ---------------------------------------------------------------------------
  // Device slots

  void* DeviceVulkan::GetLog()
  {
    return &mLog;
  }

  DeviceContext* DeviceVulkan::GetDeviceContext()
  {
    return &mDeviceContext;
  }

  int DeviceVulkan::GetCurThreadId()
  {
    return mCurThreadId;
  }

  void DeviceVulkan::Func1() const {}

  void DeviceVulkan::GetAdapterNames(
    std::vector<std::string>& outNames
  ) const
  {
    outNames.clear();
    for (const VkPhysicalDevice device : mPhysicalDevices) {
      VkPhysicalDeviceProperties properties{};
      Vk().vkGetPhysicalDeviceProperties(device, &properties);
      // The CPU's software renderer (llvmpipe, lavapipe) is never a card to choose.
      if (properties.deviceType != VK_PHYSICAL_DEVICE_TYPE_CPU) {
        outNames.emplace_back(properties.deviceName);
      }
    }
  }

  void DeviceVulkan::GetModesForAdapter(
    fa::vector<HeadAdapterMode>& outModes,
    const int adapterIndex
  )
  {
    static_cast<void>(adapterIndex);
    outModes.clear(); // windowed and borderless only: no exclusive modes on this backend
  }

  OutputContext* DeviceVulkan::GetHeadOutputContext(
    const unsigned int headIndex
  )
  {
    if (headIndex >= mHeadOutputContexts.size()) {
      ThrowError("DeviceVulkan.cpp", __LINE__, "head index given is not valid");
    }
    return &mHeadOutputContexts[headIndex];
  }

  const OutputContext* DeviceVulkan::GetHeadOutputContext(
    const unsigned int headIndex
  ) const
  {
    if (headIndex >= mHeadOutputContexts.size()) {
      ThrowError("DeviceVulkan.cpp", __LINE__, "head index given is not valid");
    }
    return &mHeadOutputContexts[headIndex];
  }

  std::shared_ptr<PipelineState> DeviceVulkan::GetPipelineState()
  {
    return mPipelineState;
  }

  std::shared_ptr<Effect> DeviceVulkan::CreateEffect(
    const EffectContext& context
  )
  {
    if (context.mSourceType != 2U) {
      ThrowError("DeviceVulkan.cpp", __LINE__, "effect source is not valid");
    }
    SettlePipelines(); // ren_PipelineSettle: the effect's draws all need new pipelines
    EffectContext localContext(context);
    for (const MacroPair& macro : kInjectedMacros) {
      localContext.DefineMacro(macro.name, macro.value);
    }
#if !SCFA_PLATFORM_WINDOWS
    std::vector<std::pair<std::string, std::string>> defines;
    for (const EffectMacro& macro : localContext.mMacros) {
      defines.emplace_back(macro.keyText_.c_str(), macro.valueText_.c_str());
    }
    const DWORD started = ::GetTickCount();
    const char* const sourceName = context.mSourcePath.c_str();
    const std::size_t sourceBytes = static_cast<std::size_t>(context.mSourceBuffer.mEnd - context.mSourceBuffer.mBegin);
    const platform::posix::dxc::Output preprocessed = platform::posix::dxc::Preprocess(
      std::string_view(context.mSourceBuffer.mBegin, sourceBytes), sourceName, defines
    );
    if (!preprocessed.succeeded) {
      const std::string message =
        std::string("unable to preprocess effect: ") + sourceName + " reason: " + preprocessed.messages;
      ThrowError("DeviceVulkan.cpp", __LINE__, message.c_str());
    }
    d3d11::TranslatedEffectSource translated =
      d3d11::TranslateEffectSource(std::string_view(preprocessed.text), true, std::string_view{});
#else
    std::vector<D3D_SHADER_MACRO> defines;
    for (const EffectMacro& macro : localContext.mMacros) {
      defines.push_back(D3D_SHADER_MACRO{macro.keyText_.c_str(), macro.valueText_.c_str()});
    }
    defines.push_back(D3D_SHADER_MACRO{nullptr, nullptr});

    const DWORD started = ::GetTickCount();
    const char* const sourceName = context.mSourcePath.c_str();
    const std::size_t sourceBytes = static_cast<std::size_t>(context.mSourceBuffer.mEnd - context.mSourceBuffer.mBegin);
    Microsoft::WRL::ComPtr<ID3DBlob> preprocessed;
    Microsoft::WRL::ComPtr<ID3DBlob> errors;
    if (
      FAILED(
        ::D3DPreprocess(
          context.mSourceBuffer.mBegin, sourceBytes, sourceName, defines.data(), nullptr, &preprocessed, &errors
        )
      )
    ) {
      const std::string message = std::string("unable to preprocess effect: ") + sourceName + " reason: " +
        ((errors != nullptr)
           ? std::string(static_cast<const char*>(errors->GetBufferPointer()), errors->GetBufferSize())
           : std::string());
      ThrowError("DeviceVulkan.cpp", __LINE__, message.c_str());
    }
    d3d11::TranslatedEffectSource translated = d3d11::TranslateEffectSource(
      std::string_view(static_cast<const char*>(preprocessed->GetBufferPointer()), preprocessed->GetBufferSize() - 1U),
      true,
      std::string_view{}
    );
#endif
    std::shared_ptr<effects::EffectProgram> program;
    try {
      program = std::make_shared<effects::EffectProgram>(
        sourceName,
        std::move(translated.source),
        effects::ShaderTarget::Spirv,
        std::string_view(context.mSourceBuffer.mBegin, sourceBytes)
      );
    } catch (const std::exception& error) {
      const std::string message =
        std::string("failed to create the effect: ") + sourceName + " reason: " + error.what();
      ThrowError("DeviceVulkan.cpp", __LINE__, message.c_str());
    }
    if (mListPrograms.empty()) {
      const std::string& directory = effects::ShaderCacheDirectory();
      mPipelineList.Open(gGamePipelineList, directory.empty() ? std::string() : directory + "pipelines-vulkan.txt");
      const std::vector<std::string> endedIn = mBuildWatch.Open(
        directory.empty() ? std::string() : directory + "pipelines-vulkan.builds",
        mDriverName + " " + std::to_string(mProperties.driverVersion)
      );
      for (const std::string& line : endedIn) {
        scfa::Warnf("Vulkan: the last run ended while the driver built the pipeline %s", line.c_str());
      }
    }
    mListPrograms[ListedEffectName(sourceName)] = program;
    if (
      const char* const precompile = std::getenv(SCFA_ENV("SHADER_PRECOMPILE"));
      precompile != nullptr && precompile[0] == '1'
    ) {
      program->CompileAll();
    } else if (effects::gBackgroundShaders) {
      effects::EffectProgram::PrepareInBackground(program); // Added in our engine implementation: ren_BackgroundShaders
    }
    scfa::Logf(
      "Vulkan: effect %s: %u techniques, %u entry points, %u bytes of parameters (%lu ms)",
      sourceName,
      static_cast<unsigned>(program->Description().techniques.size()),
      static_cast<unsigned>(program->Modern().entries.size()),
      static_cast<unsigned>(program->Parameters().Constants().size()),
      ::GetTickCount() - started
    );
    return std::shared_ptr<Effect>(new ProgramEffect(context, program, *this));
  }

  std::shared_ptr<Texture> DeviceVulkan::CreateTexture(
    const TextureContext* const context
  )
  {
    const std::lock_guard<std::recursive_mutex> lock(mMutex);
    imaging::Image image;
    DXGI_FORMAT dxgiFormat = DXGI_FORMAT_UNKNOWN;
    bool cube = false;
    bool contentsFromEngine = false;
    std::uint32_t width = 1U;
    std::uint32_t height = 1U;
    std::uint32_t depth = 1U;
    std::uint32_t levels = 1U;
    std::uint32_t layers = 1U;

    if (context->source_ == 2U) {
      dxgiFormat = dxgi::TextureFormatToDxgi(context->format_);
      width = std::max(context->width_, 1U);
      height = std::max(context->height_, 1U);
      levels = (context->mipmapLevels_ != 0U) ? context->mipmapLevels_ : 1U;
      contentsFromEngine = true;
    } else if (context->source_ == 1U) {
      if (context->dataBuffer_.mEnd == context->dataBuffer_.mBegin) {
        ThrowError("DeviceVulkan.cpp", __LINE__, "texture creation from uninitialised memory was attempted");
      }
      imaging::DecodeOptions options;
      options.skipMipLevels = context->reserved0x44_ & 0x1FU;
      const HRESULT result =
        imaging::ImageCodec::Instance()->Decode(context->dataBuffer_.mBegin, context->DataSizeBytes(), options, image);
      if (FAILED(result)) {
        char message[640]{};
        std::snprintf(
          message,
          sizeof(message),
          "unable to load texture %s: HRESULT 0x%08lX",
          context->location_.c_str(),
          static_cast<unsigned long>(result)
        );
        ThrowError("DeviceVulkan.cpp", __LINE__, message);
      }
      dxgiFormat = image.format;
      width = image.width;
      height = image.height;
      depth = image.volume ? image.depth : 1U;
      levels = image.mipLevels;
      layers = image.volume ? 1U : image.arraySize;
      cube = image.cube;
    } else {
      ThrowError("DeviceVulkan.cpp", __LINE__, "texture data source is not valid");
    }
    // A device without BC textures (CreateLogicalDevice) holds BC1 to BC3 as R8G8B8A8, which the uploads
    // decode into (UploadImageLevel); the engine still sees the BC format and its bytes.
    const vulkan::TextureFormat format = vulkan::HeldTextureFormat(dxgiFormat, mBlockCompression);
    if (format.format == VK_FORMAT_UNDEFINED) {
      char message[128]{};
      std::snprintf(message, sizeof(message), "unsupported texture format (DXGI %d)", static_cast<int>(dxgiFormat));
      ThrowError("DeviceVulkan.cpp", __LINE__, message);
    }
    if (!mBlockCompression && dxgi::IsBlockCompressed(dxgiFormat) && (!imaging::IsBc123(dxgiFormat) || depth > 1U)) {
      char message[640]{};
      std::snprintf(
        message,
        sizeof(message),
        "texture %s is BC compressed (DXGI %d), which this device cannot sample",
        context->location_.c_str(),
        static_cast<int>(dxgiFormat)
      );
      ThrowError("DeviceVulkan.cpp", __LINE__, message);
    }

    vulkan::TrackedImage tracked;
    VkImageCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    info.imageType = (depth > 1U) ? VK_IMAGE_TYPE_3D : VK_IMAGE_TYPE_2D;
    info.format = format.format;
    info.extent = {width, height, depth};
    info.mipLevels = levels;
    info.arrayLayers = layers;
    info.flags = cube ? VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT : 0U;
    info.samples = VK_SAMPLE_COUNT_1_BIT;
    info.tiling = VK_IMAGE_TILING_OPTIMAL;
    info.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    CheckVk("DeviceVulkan.cpp", __LINE__, Vk().vkCreateImage(mDevice, &info, nullptr, &tracked.image));
    VkMemoryRequirements requirements{};
    Vk().vkGetImageMemoryRequirements(mDevice, tracked.image, &requirements);
    tracked.memory = mMemory.Allocate(requirements, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, false);
    CheckVk(
      "DeviceVulkan.cpp",
      __LINE__,
      Vk().vkBindImageMemory(mDevice, tracked.image, tracked.memory.memory, tracked.memory.offset)
    );
    tracked.format = format.format;
    tracked.width = width;
    tracked.height = height;
    tracked.depth = depth;
    tracked.mipLevels = levels;
    tracked.layers = layers;

    if (contentsFromEngine) {
      // Zeroed levels, matching the CPU copy TextureVulkan starts from.
      for (std::uint32_t level = 0U; level < levels; ++level) {
        const dxgi::LevelLayout layout =
          dxgi::ComputeLevelLayout(dxgiFormat, std::max(1U, width >> level), std::max(1U, height >> level));
        const std::vector<std::uint8_t> zeros(layout.ByteSize(), 0U);
        UploadImageLevel(tracked, dxgiFormat, level, 0U, zeros.data());
      }
    } else {
      for (std::uint32_t layer = 0U; layer < layers; ++layer) {
        for (std::uint32_t level = 0U; level < levels; ++level) {
          const imaging::Image::Subresource& subresource = image.subresources[layer * levels + level];
          UploadImageLevel(tracked, dxgiFormat, level, layer, image.bytes.data() + subresource.offset);
        }
      }
    }

    VkImageViewCreateInfo view{};
    view.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    view.image = tracked.image;
    view.viewType = (depth > 1U) ? VK_IMAGE_VIEW_TYPE_3D
      : cube                     ? VK_IMAGE_VIEW_TYPE_CUBE
      : (layers > 1U)            ? VK_IMAGE_VIEW_TYPE_2D_ARRAY
                                 : VK_IMAGE_VIEW_TYPE_2D;
    view.format = format.format;
    view.components = format.swizzle;
    view.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0U, levels, 0U, layers};
    VkImageView imageView = VK_NULL_HANDLE;
    CheckVk("DeviceVulkan.cpp", __LINE__, Vk().vkCreateImageView(mDevice, &view, nullptr, &imageView));
    return std::shared_ptr<Texture>(
      new TextureVulkan(*context, tracked, imageView, dxgiFormat, cube, contentsFromEngine)
    );
  }

  std::shared_ptr<RenderTarget> DeviceVulkan::CreateRenderTarget(
    const RenderTargetContext* const context
  )
  {
    const std::lock_guard<std::recursive_mutex> lock(mMutex);
    const DXGI_FORMAT dxgiFormat = dxgi::RenderTargetFormatToDxgi(context->format_);
    const vulkan::TextureFormat format = vulkan::ToVulkanTexture(dxgiFormat);
    if (format.format == VK_FORMAT_UNDEFINED) {
      ThrowError("DeviceVulkan.cpp", __LINE__, "unsupported render target format");
    }
    const RenderTargetVulkan::Buffer buffer = CreateColorTargetImage(format.format, context->width_, context->height_);

    D3DVIEWPORT9 viewport{};
    viewport.Width = buffer.image.width;
    viewport.Height = buffer.image.height;
    viewport.MaxZ = 1.0f;
    SetViewport(&viewport);

    std::vector<RenderTargetVulkan::Buffer> buffers{buffer};
    return std::shared_ptr<RenderTarget>(new RenderTargetVulkan(std::move(buffers), dxgiFormat, -1));
  }

  std::shared_ptr<CubeRenderTarget> DeviceVulkan::CreateCubeRenderTarget(
    const CubeRenderTargetContext* const context
  )
  {
    return std::shared_ptr<CubeRenderTarget>(new CubeRenderTargetVulkan(*context));
  }

  std::shared_ptr<DepthStencilTarget> DeviceVulkan::CreateDepthStencilTarget(
    const DepthStencilTargetContext* const context
  )
  {
    const std::lock_guard<std::recursive_mutex> lock(mMutex);
    VkFormat format = mDepthStencilFormat;
    if (context->format_ == 1U) {
      format = VK_FORMAT_D32_SFLOAT;
    } else if (context->format_ == 6U) {
      format = VK_FORMAT_D16_UNORM;
    }
    vulkan::TrackedImage image;
    VkImageCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    info.imageType = VK_IMAGE_TYPE_2D;
    info.format = format;
    info.extent = {std::max(context->width_, 1U), std::max(context->height_, 1U), 1U};
    info.mipLevels = 1U;
    info.arrayLayers = 1U;
    info.samples = VK_SAMPLE_COUNT_1_BIT;
    info.tiling = VK_IMAGE_TILING_OPTIMAL;
    // A readable target that this format can't sample stays a plain attachment, with no sampled view.
    bool sampled = context->field0x10_;
    if (sampled) {
      VkFormatProperties properties{};
      Vk().vkGetPhysicalDeviceFormatProperties(mPhysical, format, &properties);
      sampled = (properties.optimalTilingFeatures & VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT) != 0U;
    }
    // Transfer both ways: CopyDepthStencil copies the scene depth to a sampled twin.
    info.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
      VK_IMAGE_USAGE_TRANSFER_DST_BIT | (sampled ? VK_IMAGE_USAGE_SAMPLED_BIT : 0U);
    CheckVk("DeviceVulkan.cpp", __LINE__, Vk().vkCreateImage(mDevice, &info, nullptr, &image.image));
    VkMemoryRequirements requirements{};
    Vk().vkGetImageMemoryRequirements(mDevice, image.image, &requirements);
    image.memory = mMemory.Allocate(requirements, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, false);
    CheckVk(
      "DeviceVulkan.cpp",
      __LINE__,
      Vk().vkBindImageMemory(mDevice, image.image, image.memory.memory, image.memory.offset)
    );
    image.format = format;
    image.aspect = AspectOf(format);
    image.width = info.extent.width;
    image.height = info.extent.height;
    VkImageViewCreateInfo view{};
    view.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    view.image = image.image;
    view.viewType = VK_IMAGE_VIEW_TYPE_2D;
    view.format = format;
    view.subresourceRange = {AspectOf(format), 0U, 1U, 0U, 1U};
    VkImageView imageView = VK_NULL_HANDLE;
    CheckVk("DeviceVulkan.cpp", __LINE__, Vk().vkCreateImageView(mDevice, &view, nullptr, &imageView));
    // Shaders read depth alone (GpuBindings::readBoundDepth): a view of the depth aspect.
    VkImageView sampledView = VK_NULL_HANDLE;
    if (sampled) {
      view.subresourceRange.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
      CheckVk("DeviceVulkan.cpp", __LINE__, Vk().vkCreateImageView(mDevice, &view, nullptr, &sampledView));
    }
    return std::shared_ptr<DepthStencilTarget>(new DepthStencilTargetVulkan(*context, image, imageView, sampledView));
  }

  std::shared_ptr<VertexFormat> DeviceVulkan::CreateVertexFormat(
    const std::uint32_t formatCode
  )
  {
    if (formatCode >= d3d11::kVertexFormatCount || d3d11::VertexLayoutElements(formatCode).empty()) {
      ThrowError("DeviceVulkan.cpp", __LINE__, "vertex format not valid");
    }
    return std::shared_ptr<VertexFormat>(new VertexFormatVulkan(formatCode));
  }

  std::shared_ptr<VertexBuffer> DeviceVulkan::CreateVertexBuffer(
    const VertexBufferContext* const context
  )
  {
    const std::lock_guard<std::recursive_mutex> lock(mMutex);
    return std::shared_ptr<VertexBuffer>(new VertexBufferVulkan(*context));
  }

  std::shared_ptr<IndexBuffer> DeviceVulkan::CreateIndexBuffer(
    const IndexBufferContext* const context
  )
  {
    const std::lock_guard<std::recursive_mutex> lock(mMutex);
    return std::shared_ptr<IndexBuffer>(new IndexBufferVulkan(*context));
  }

  void DeviceVulkan::CopyImage(
    vulkan::TrackedImage& source,
    vulkan::TrackedImage& destination,
    const RECT* const sourceRect,
    const RECT* const destinationRect,
    const bool scale
  )
  {
    // A back buffer whose head has no image (TestCooperativeLevel): nothing to copy from or into.
    if (source.image == VK_NULL_HANDLE || destination.image == VK_NULL_HANDLE) {
      return;
    }
    EndRendering();
    Transition(source, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    TransitionForTransferWrite(destination);
    if (!scale) {
      VkImageCopy region{};
      region.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0U, 0U, 1U};
      region.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0U, 0U, 1U};
      // The box is cut to both images (a copy past one is invalid in Vulkan, as in Direct3D 12): the whole source, or
      // the source rectangle, at the destination rectangle's corner.
      CopyRegion area{0, 0, source.width, source.height, 0, 0};
      if (sourceRect != nullptr) {
        area.left = sourceRect->left;
        area.top = sourceRect->top;
        area.right = sourceRect->right;
        area.bottom = sourceRect->bottom;
      }
      if (destinationRect != nullptr) {
        area.x = destinationRect->left;
        area.y = destinationRect->top;
      }
      if (!ClampCopyRegion(area, source.width, source.height, destination.width, destination.height)) {
        return;
      }
      region.srcOffset = {static_cast<std::int32_t>(area.left), static_cast<std::int32_t>(area.top), 0};
      region.dstOffset = {static_cast<std::int32_t>(area.x), static_cast<std::int32_t>(area.y), 0};
      region.extent = {
        static_cast<std::uint32_t>(area.right - area.left), static_cast<std::uint32_t>(area.bottom - area.top), 1U
      };
      if (vulkan::OtherChannelOrder(source.format, destination.format)) {
        // A back buffer of an R8G8B8A8 swap chain (CreateSwapChain) and a B8G8R8A8 image: vkCmdCopyImage would
        // copy the bits, a blit of the same size puts the channels in order.
        VkImageBlit blit{};
        blit.srcSubresource = region.srcSubresource;
        blit.dstSubresource = region.dstSubresource;
        blit.srcOffsets[0] = region.srcOffset;
        blit.srcOffsets[1] = {
          region.srcOffset.x + static_cast<std::int32_t>(region.extent.width),
          region.srcOffset.y + static_cast<std::int32_t>(region.extent.height),
          1
        };
        blit.dstOffsets[0] = region.dstOffset;
        blit.dstOffsets[1] = {
          region.dstOffset.x + static_cast<std::int32_t>(region.extent.width),
          region.dstOffset.y + static_cast<std::int32_t>(region.extent.height),
          1
        };
        Vk().vkCmdBlitImage(
          mCommands,
          source.image,
          VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
          destination.image,
          VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
          1U,
          &blit,
          VK_FILTER_NEAREST
        );
      } else {
        Vk().vkCmdCopyImage(
          mCommands,
          source.image,
          VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
          destination.image,
          VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
          1U,
          &region
        );
      }
    } else {
      // A stretch of the source rect over the destination rect, linear
      // filtered; a null rect is the whole image.
      VkImageBlit region{};
      region.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0U, 0U, 1U};
      region.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0U, 0U, 1U};
      region.srcOffsets[1] = {static_cast<std::int32_t>(source.width), static_cast<std::int32_t>(source.height), 1};
      region.dstOffsets[1] = {
        static_cast<std::int32_t>(destination.width), static_cast<std::int32_t>(destination.height), 1
      };
      if (sourceRect != nullptr) {
        region.srcOffsets[0] = {sourceRect->left, sourceRect->top, 0};
        region.srcOffsets[1] = {sourceRect->right, sourceRect->bottom, 1};
      }
      if (destinationRect != nullptr) {
        region.dstOffsets[0] = {destinationRect->left, destinationRect->top, 0};
        region.dstOffsets[1] = {destinationRect->right, destinationRect->bottom, 1};
      }
      Vk().vkCmdBlitImage(
        mCommands,
        source.image,
        VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
        destination.image,
        VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
        1U,
        &region,
        VK_FILTER_LINEAR
      );
    }
  }

  void DeviceVulkan::GetRenderTargetData(
    const std::shared_ptr<RenderTarget>& source,
    const std::shared_ptr<Texture>& destination
  )
  {
    if (source == nullptr) {
      ThrowError("DeviceVulkan.cpp", __LINE__, "Source texture is missing");
    }
    if (destination == nullptr) {
      ThrowError("DeviceVulkan.cpp", __LINE__, "Dest   texture is missing");
    }
    const std::lock_guard<std::recursive_mutex> lock(mMutex);
    auto* const target = static_cast<TextureVulkan*>(destination.get());
    CopyImage(
      static_cast<RenderTargetVulkan*>(source.get())->Current().image, target->Image(), nullptr, nullptr, false
    );
    target->DiscardCpuCopy();
  }

  void DeviceVulkan::StretchRect(
    const std::shared_ptr<RenderTarget>& source,
    const std::shared_ptr<RenderTarget>& destination,
    const RECT* const sourceRect,
    const RECT* const destinationRect
  )
  {
    if (source == nullptr) {
      ThrowError("DeviceVulkan.cpp", __LINE__, "Source texture is missing");
    }
    if (destination == nullptr) {
      ThrowError("DeviceVulkan.cpp", __LINE__, "Dest   texture is missing");
    }
    const std::lock_guard<std::recursive_mutex> lock(mMutex);
    auto* const from = static_cast<RenderTargetVulkan*>(source.get());
    auto* const to = static_cast<RenderTargetVulkan*>(destination.get());
    vulkan::TrackedImage& fromImage = from->Current().image;
    vulkan::TrackedImage& toImage = to->Current().image;

    // As D3D9 StretchRect: a null rect is the whole surface, and the source
    // rect is stretched over the destination rect. The refraction copy of a
    // split-screen view relies on this: it passes the view's rect and no
    // destination rect, and the particle shaders sample the copy with
    // view-relative coordinates.
    const RECT fromRect = (sourceRect != nullptr)
      ? *sourceRect
      : RECT{0, 0, static_cast<LONG>(fromImage.width), static_cast<LONG>(fromImage.height)};
    const RECT toRect = (destinationRect != nullptr)
      ? *destinationRect
      : RECT{0, 0, static_cast<LONG>(toImage.width), static_cast<LONG>(toImage.height)};
    const bool copy = fromRect.right - fromRect.left == toRect.right - toRect.left &&
      fromRect.bottom - fromRect.top == toRect.bottom - toRect.top && fromImage.format == toImage.format;
    CopyImage(fromImage, toImage, &fromRect, &toRect, !copy);
  }

  void DeviceVulkan::UpdateSurface(
    const std::shared_ptr<Texture>& source,
    const std::shared_ptr<Texture>& destination,
    const RECT* const sourceRect,
    const RECT* const destinationRect
  )
  {
    if (source == nullptr) {
      ThrowError("DeviceVulkan.cpp", __LINE__, "Source texture is missing");
    }
    if (destination == nullptr) {
      ThrowError("DeviceVulkan.cpp", __LINE__, "Dest   texture is missing");
    }
    const std::lock_guard<std::recursive_mutex> lock(mMutex);
    auto* const from = static_cast<TextureVulkan*>(source.get());
    auto* const to = static_cast<TextureVulkan*>(destination.get());
    if (
      from->Image().width == to->Image().width && from->Image().height == to->Image().height &&
      from->DxgiFormat() == to->DxgiFormat()
    ) {
      CopyImage(from->Image(), to->Image(), sourceRect, destinationRect, false);
      to->DiscardCpuCopy();
      return;
    }
    // Re-encoded and reloaded in the destination's shape (see DeviceD3D11::UpdateSurface).
    imaging::ImageCodec* const codec = imaging::ImageCodec::Instance();
    imaging::Image sourceImage;
    ReadImage(from->Image(), from->DxgiFormat(), sourceImage);
    std::vector<std::uint8_t> encoded;
    CheckHresult("DeviceVulkan.cpp", __LINE__, codec->Encode(sourceImage, imaging::FileFormat::Dds, encoded));
    imaging::DecodeOptions options;
    options.format = to->DxgiFormat();
    options.width = to->Image().width;
    options.height = to->Image().height;
    options.mipLevels = to->Image().mipLevels;
    imaging::Image converted;
    CheckHresult("DeviceVulkan.cpp", __LINE__, codec->Decode(encoded.data(), encoded.size(), options, converted));
    for (std::uint32_t level = 0U; level < converted.mipLevels && level < to->Image().mipLevels; ++level) {
      UploadImageLevel(
        to->Image(), to->DxgiFormat(), level, 0U, converted.bytes.data() + converted.subresources[level].offset
      );
    }
    to->DiscardCpuCopy();
  }

  void DeviceVulkan::SaveCubeRenderTarget(
    const std::shared_ptr<CubeRenderTarget>& cubeTarget,
    const fa::string& filePath
  )
  {
    static_cast<void>(cubeTarget);
    static_cast<void>(filePath);
  }

  void DeviceVulkan::SaveRenderTarget(
    const std::shared_ptr<RenderTarget>& renderTarget,
    const fa::string& filePath,
    const int fileFormat
  )
  {
    const std::lock_guard<std::recursive_mutex> lock(mMutex);
    auto* const target = static_cast<RenderTargetVulkan*>(renderTarget.get());
    imaging::Image image;
    ReadImage(target->Current().image, target->DxgiFormat(), image);
    CheckHresult(
      "DeviceVulkan.cpp",
      __LINE__,
      imaging::ImageCodec::Instance()->EncodeToFile(
        image, imaging::ImageCodec::FromGalFormat(fileFormat), filePath.c_str()
      )
    );
  }

  void DeviceVulkan::SaveTexture(
    const std::shared_ptr<Texture>& texture,
    const fa::string& filePath,
    const int fileFormat,
    scfa::MemBuffer<char>* const outBuffer
  )
  {
    const std::lock_guard<std::recursive_mutex> lock(mMutex);
    auto* const source = static_cast<TextureVulkan*>(texture.get());
    imaging::Image image;
    ReadImage(source->Image(), source->DxgiFormat(), image);
    image.cube = source->IsCube();
    imaging::ImageCodec* const codec = imaging::ImageCodec::Instance();
    if (outBuffer == nullptr) {
      CheckHresult(
        "DeviceVulkan.cpp",
        __LINE__,
        codec->EncodeToFile(image, imaging::ImageCodec::FromGalFormat(fileFormat), filePath.c_str())
      );
      return;
    }
    std::vector<std::uint8_t> encoded;
    CheckHresult(
      "DeviceVulkan.cpp", __LINE__, codec->Encode(image, imaging::ImageCodec::FromGalFormat(fileFormat), encoded)
    );
    if (outBuffer->Size() != encoded.size()) {
      *outBuffer = scfa::AllocMemBuffer(encoded.size());
    }
    std::copy(encoded.begin(), encoded.end(), outBuffer->GetPtr(0U, 0U));
  }

  void DeviceVulkan::GetTexture2D(
    const void* const sourceData,
    const std::uint32_t sourceBytes,
    scfa::MemBuffer<char>* const outTextureData,
    std::uint32_t* const outWidth,
    int* const outHeight
  )
  {
    if (sourceData == nullptr) {
      return;
    }
    imaging::DecodeOptions options;
    options.format = DXGI_FORMAT_BC3_UNORM;
    options.mipLevels = 1U;
    // Padded to whole blocks, not stretched over them: D3D9 converts with D3DX_FILTER_NONE.
    options.filter = imaging::ResizeFilter::None;
    imaging::Image image;
    CheckHresult(
      "DeviceVulkan.cpp", __LINE__, imaging::ImageCodec::Instance()->Decode(sourceData, sourceBytes, options, image)
    );
    // The file's size, as D3D9 reports it; `image` is padded to whole BC3
    // blocks.
    std::uint32_t sourceHeight = 0U;
    CheckHresult(
      "DeviceVulkan.cpp",
      __LINE__,
      imaging::ImageCodec::Instance()->GetImageSize(sourceData, sourceBytes, *outWidth, sourceHeight)
    );
    *outHeight = static_cast<int>(sourceHeight);
    const imaging::Image::Subresource& top = image.subresources.front();
    if (outTextureData->Size() != top.slicePitch) {
      *outTextureData = scfa::AllocMemBuffer(top.slicePitch);
    }
    std::memcpy(outTextureData->GetPtr(0U, 0U), image.bytes.data() + top.offset, top.slicePitch);
  }

  std::weak_ptr<void>* DeviceVulkan::Func7(
    std::weak_ptr<void>* const outWeakHandle,
    std::shared_ptr<void> temporarySharedHandle
  )
  {
    static_cast<void>(temporarySharedHandle);
    outWeakHandle->reset();
    return outWeakHandle;
  }

  void DeviceVulkan::Reset(
    DeviceContext* const context
  )
  {
    if (mDevice == VK_NULL_HANDLE) {
      return;
    }
    const std::lock_guard<std::recursive_mutex> lock(mMutex);
    // The size asked for each head. mDeviceContext names the one a head has, by which the engine lays out and follows
    // the window (CreateRenderTargets).
    std::vector<VkExtent2D> sizes(mSwapChains.size());
    for (std::size_t headIndex = 0U; headIndex < sizes.size(); ++headIndex) {
      const Head& head = mDeviceContext.GetHead(static_cast<std::uint32_t>(headIndex));
      sizes[headIndex] = VkExtent2D{head.mWidth, head.mHeight};
    }
    if (context != nullptr && context != &mDeviceContext) {
      mDeviceContext.mVSync = context->mVSync;
      const int heads = std::min(context->GetHeadCount(), mDeviceContext.GetHeadCount());
      for (int headIndex = 0; headIndex < heads; ++headIndex) {
        const Head& requested = context->GetHead(static_cast<std::uint32_t>(headIndex));
        Head& head = mDeviceContext.GetHead(static_cast<std::uint32_t>(headIndex));
        head.mWindowed = requested.mWindowed;
        head.mScaled = requested.mScaled;
        head.framesPerSecond = requested.framesPerSecond;
        sizes[static_cast<std::size_t>(headIndex)] = VkExtent2D{requested.mWidth, requested.mHeight};
      }
    }

    // Which heads differ from what is asked for: another size, or another present mode (the vsync switch; Vulkan
    // fixes the mode when the chain is made). An option that does not concern them changes nothing, and nothing is
    // rebuilt then; a minimised window (extent 0) keeps its chain.
    std::vector<bool> rebuild(mSwapChains.size(), false);
    bool anyChange = false;
    for (std::size_t headIndex = 0U; headIndex < mSwapChains.size(); ++headIndex) {
      if (mSwapChains[headIndex].surface == VK_NULL_HANDLE) {
        continue; // TestCooperativeLevel gives it a swap chain with its next surface
      }
      VkExtent2D& size = sizes[headIndex];
      if (size.width == 0U || size.height == 0U) {
        const Head& head = mDeviceContext.GetHead(static_cast<std::uint32_t>(headIndex));
        RECT client{};
        ::GetClientRect(static_cast<HWND>(head.mWindow), &client);
        size.width = static_cast<std::uint32_t>(std::max<LONG>(client.right - client.left, 1));
        size.height = static_cast<std::uint32_t>(std::max<LONG>(client.bottom - client.top, 1));
      }
      const SwapChain& swapChain = mSwapChains[headIndex];
      const VkExtent2D asked = AskedSwapChainSize(mDeviceContext.GetHead(static_cast<std::uint32_t>(headIndex)), size);
      const VkExtent2D extent = SurfaceExtent(swapChain, asked.width, asked.height);
      if (extent.width == 0U || extent.height == 0U) {
        continue; // minimised
      }
      const VkExtent2D headExtent = vulkan::HeadExtent(swapChain.scaled, size, extent);
      rebuild[headIndex] = swapChain.swapchain == VK_NULL_HANDLE || extent.width != swapChain.extent.width ||
        extent.height != swapChain.extent.height || headExtent.width != swapChain.headWidth ||
        headExtent.height != swapChain.headHeight || SelectPresentModes(swapChain).front() != swapChain.presentMode;
      anyChange = anyChange || rebuild[headIndex];
    }
    if (!anyChange) {
      scfa::Logf("Vulkan: Reset requested, swap chains unchanged: nothing to rebuild");
      // The swap chain stays (and with it the image acquired for this frame); the state a Reset hands back does not.
      ResetState();
      BindDefaultOutput();
      return;
    }
    scfa::Logf("Vulkan: Reset requested");

    ReleaseRenderTargets();
    Vk().vkDeviceWaitIdle(mDevice);
    CollectCompleted();
    for (std::size_t headIndex = 0U; headIndex < mSwapChains.size(); ++headIndex) {
      if (!rebuild[headIndex]) {
        continue;
      }
      try {
        const VkExtent2D asked =
          AskedSwapChainSize(mDeviceContext.GetHead(static_cast<std::uint32_t>(headIndex)), sizes[headIndex]);
        static_cast<void>(CreateSwapChain(mSwapChains[headIndex], asked.width, asked.height));
      } catch (const Error& error) {
        // The surface can be going (an Android activity on its way to the back): TestCooperativeLevel takes
        // the next one, or ends the program if this one stays and keeps refusing.
        scfa::Warnf("Vulkan: head %u's swap chain failed (%s)", static_cast<unsigned>(headIndex), error.what());
        DestroySwapChain(mSwapChains[headIndex], false);
      }
    }
    // The acquire semaphores of the old images may be signalled: start the frame over.
    Submit(true, false);
    AcquireNextImages();
    ResetState();
    CreateRenderTargets(sizes);
  }

  void DeviceVulkan::Reset()
  {
    Reset(&mDeviceContext);
  }

  void DeviceVulkan::RebindSwapChainImages(
    const std::size_t headIndex
  )
  {
    auto* const target = static_cast<RenderTargetVulkan*>(mHeadOutputContexts[headIndex].surface.get());
    for (RenderTargetVulkan::Buffer& buffer : target->Buffers()) {
      Retire(buffer.image, buffer.view);
    }
    target->Buffers() = SwapChainBuffers(mSwapChains[headIndex]);
  }

  void DeviceVulkan::ReleaseSurface(
    const std::size_t headIndex
  )
  {
    SwapChain& swapChain = mSwapChains[headIndex];
    // What is recorded goes to the GPU, unshown; it waits for the acquired image, whose semaphore is then free
    // for the next swap chain. A head that draws into the swap chain's images gives them up first.
    swapChain.hasImage = false;
    if (!swapChain.scaled) {
      swapChain.images.clear();
      RebindSwapChainImages(headIndex);
    }
    Submit(true, false);
    Vk().vkDeviceWaitIdle(mDevice);
    CollectCompleted();
    DestroySwapChain(swapChain, false);
  }

  bool DeviceVulkan::AttachSurface(
    const std::size_t headIndex
  )
  {
    using Attach = vulkan::SurfaceLifecycle::Attach;
    SwapChain& swapChain = mSwapChains[headIndex];
    Attach outcome = Attach::Attached;
    bool newSize = false;
    std::string failure;
    VkResult result = VK_SUCCESS;
    swapChain.surface = vulkan::CreateWindowSurface(mInstance, swapChain.window, result);
    if (swapChain.surface == VK_NULL_HANDLE) {
      // VK_ERROR_SURFACE_LOST_KHR: the window has none to make one from yet (VulkanSurface.h).
      outcome = (result == VK_ERROR_SURFACE_LOST_KHR) ? Attach::NoSurface : Attach::Refused;
      failure = vulkan::ResultName(result);
    } else {
      VkSurfaceCapabilitiesKHR capabilities{};
      const VkResult queried =
        Vk().vkGetPhysicalDeviceSurfaceCapabilitiesKHR(mPhysical, swapChain.surface, &capabilities);
      if (
        queried == VK_SUCCESS && (capabilities.currentExtent.width == 0U || capabilities.currentExtent.height == 0U)
      ) {
        outcome = Attach::NoArea;
      } else {
        const VkExtent2D previous = swapChain.extent;
        try {
          if (!CreateSwapChain(swapChain, swapChain.extent.width, swapChain.extent.height)) {
            // The window lost its area since the query above: the head waits for it as for one minimised.
            outcome = Attach::NoArea;
          } else {
            newSize = vulkan::SurfaceLifecycle::NewSize(
              swapChain.scaled, previous.width, previous.height, swapChain.extent.width, swapChain.extent.height
            );
            if (!swapChain.scaled) {
              // The head draws into the new images, at the size the platform gave its surface, which the engine
              // lays out by (CD3DDevice::GetHeadWidth) once TestCooperativeLevel answers 1.
              RebindSwapChainImages(headIndex);
              Head& head = mDeviceContext.GetHead(static_cast<std::uint32_t>(headIndex));
              head.mWidth = swapChain.extent.width;
              head.mHeight = swapChain.extent.height;
            }
          }
        } catch (const Error& error) {
          // One that went again in the meantime is waited for, as one not there yet.
          outcome = vulkan::WindowSurfaceIsCurrent(swapChain.window) ? Attach::Refused : Attach::NoSurface;
          failure = error.what();
        }
      }
      if (outcome != Attach::Attached) {
        DestroySwapChain(swapChain, false);
      }
    }
    const auto now = static_cast<std::uint64_t>(
      std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count()
    );
    switch (mSurfaceLifecycle.Attempted(headIndex, outcome, newSize, now)) {
    case vulkan::SurfaceLifecycle::Verdict::Warn:
      scfa::Warnf("Vulkan: head %u's surface failed (%s)", static_cast<unsigned>(headIndex), failure.c_str());
      break;
    case vulkan::SurfaceLifecycle::Verdict::End:
      scfa::Die(
        "Vulkan: head %u's surface failed for 5 s (%s); the game cannot draw on",
        static_cast<unsigned>(headIndex),
        failure.c_str()
      );
      break;
    case vulkan::SurfaceLifecycle::Verdict::Continue:
      break;
    }
    return outcome == Attach::Attached;
  }

  int DeviceVulkan::TestCooperativeLevel()
  {
    // Added in our engine implementation: a window whose surface can go (an Android activity's goes when the
    // activity goes to the back, and can change its size in place; a desktop window keeps its own, see
    // VulkanSurface.h). A head lets go of a surface that went at a frame's edge, as here, and takes the next
    // one as soon as there is one. Until then the engine sees a lost device, as Direct3D 9's when the display
    // is taken from it (2), and Paint draws nothing. Vulkan loses only the swap chain, so nothing of the
    // engine's is made anew: a head that draws into the swap chain's images and has them at a new size goes
    // through Paint's InitContext (1), with the head at that size. A scaled head (ren_VulkanScaledPresent)
    // keeps its own image and size.
    if (mDevice == VK_NULL_HANDLE) {
      return 0;
    }
    const std::lock_guard<std::recursive_mutex> lock(mMutex);
    bool everyHeadHasSurface = true;
    for (std::size_t headIndex = 0U; headIndex < mSwapChains.size(); ++headIndex) {
      SwapChain& swapChain = mSwapChains[headIndex];
      if (
        swapChain.surface != VK_NULL_HANDLE &&
        vulkan::SurfaceLifecycle::Releases(swapChain.surfaceLost, vulkan::WindowSurfaceIsCurrent(swapChain.window))
      ) {
        ReleaseSurface(headIndex);
      }
      if (swapChain.surface == VK_NULL_HANDLE && !AttachSurface(headIndex)) {
        everyHeadHasSurface = false;
      }
    }
    return mSurfaceLifecycle.Answer(everyHeadHasSurface);
  }

  void DeviceVulkan::BeginScene() {}

  void DeviceVulkan::EndScene() {}

  void DeviceVulkan::Trace(
    const char* const format,
    ...
  )
  {
    char line[512];
    va_list arguments;
    va_start(arguments, format);
    std::vsnprintf(line, sizeof(line), format, arguments);
    va_end(arguments);
    scfa::Logf("Vulkan trace f%u: %s", mFrameNumber, line);
  }

  void DeviceVulkan::DumpBackBufferIfDue()
  {
    static const char* const directory = std::getenv(SCFA_ENV("GAL_DUMP_DIR"));
    if (directory == nullptr || directory[0] == 0 || mHeadOutputContexts.empty() || !mSwapChains.front().hasImage) {
      return;
    }
    // SCFA_GAL_DUMP_MS (diagnostics): an interval in milliseconds, which also numbers the files 0, 1, 2, ... instead of
    // by the second.
    static const long intervalMs = [] {
      const char* const milliseconds = std::getenv(SCFA_ENV("GAL_DUMP_MS"));
      return (milliseconds != nullptr) ? std::strtol(milliseconds, nullptr, 10) : 0L;
    }();
    static const DWORD interval = [] {
      if (intervalMs > 0L) {
        return static_cast<DWORD>(intervalMs);
      }
      const char* const seconds = std::getenv(SCFA_ENV("GAL_DUMP_SECONDS"));
      const long value = (seconds != nullptr) ? std::strtol(seconds, nullptr, 10) : 10L;
      return static_cast<DWORD>((value > 0L) ? value * 1000L : 10000L);
    }();
    static unsigned long dumpIndex = 0UL;
    const DWORD now = ::GetTickCount();
    if (mLastDumpTick != 0U && now - mLastDumpTick < interval) {
      return;
    }
    if (mLastDumpTick == 0U) {
      mFirstDumpTick = now;
    }
    mLastDumpTick = now;
    char path[MAX_PATH]{};
    std::snprintf(
      path,
      sizeof(path),
      "%s/vulkan_%06lu.bmp",
      directory,
      (intervalMs > 0L) ? dumpIndex++ : static_cast<unsigned long>((now - mFirstDumpTick) / 1000U)
    );
    auto* const target = static_cast<RenderTargetVulkan*>(mHeadOutputContexts.front().surface.get());
    imaging::Image image;
    ReadImage(target->Current().image, DXGI_FORMAT_B8G8R8A8_UNORM, image);
    WriteBmp(path, image);
  }

  void DeviceVulkan::LogMemoryIfDue()
  {
    // Diagnostics: with SCFA_GAL_MEMORY_LOG=<seconds>, as Direct3D 12 logs it.
    static const DWORD interval = [] {
      const char* const value = std::getenv(SCFA_ENV("GAL_MEMORY_LOG"));
      const long seconds = (value != nullptr) ? std::strtol(value, nullptr, 10) : 0L;
      return static_cast<DWORD>((seconds > 0L) ? seconds * 1000L : 0L);
    }();
    static DWORD last = 0U;
    const DWORD now = ::GetTickCount();
    if (interval == 0U || (last != 0U && now - last < interval)) {
      return;
    }
    last = now;
    constexpr double kMiB = 1.0 / (1024.0 * 1024.0);
    scfa::Logf(
      "Vulkan memory: buffer copies %.1f MB, upload pages %.1f MB (%zu), device memory blocks %.1f MB",
      static_cast<double>(backend::LockShadow::TotalBytes()) * kMiB,
      static_cast<double>(mUpload.PageBytes()) * kMiB,
      mUpload.PageCount(),
      static_cast<double>(mMemory.BlockBytes()) * kMiB
    );
  }

  void DeviceVulkan::Present()
  {
    const std::lock_guard<std::recursive_mutex> lock(mMutex);
    ++mFrameNumber;
    mPipelineCacheFile.OnFrame(mDevice, mPipelineCache);
    {
      static const long start = [] {
        const char* const value = std::getenv(SCFA_ENV("GAL_TRACE_START"));
        return (value != nullptr) ? std::strtol(value, nullptr, 10) : -1L;
      }();
      static const long frames = [] {
        const char* const value = std::getenv(SCFA_ENV("GAL_TRACE_FRAMES"));
        return (value != nullptr) ? std::strtol(value, nullptr, 10) : 1L;
      }();
      mTracing =
        start >= 0L && static_cast<long>(mFrameNumber) >= start && static_cast<long>(mFrameNumber) < start + frames;
    }
    DumpBackBufferIfDue();
    LogMemoryIfDue();

    for (std::size_t index = 0U; index < mHeadOutputContexts.size(); ++index) {
      SwapChain& swapChain = mSwapChains[index];
      if (!swapChain.hasImage) {
        continue;
      }
      vulkan::TrackedImage& head =
        static_cast<RenderTargetVulkan*>(mHeadOutputContexts[index].surface.get())->Current().image;
      if (swapChain.scaled) {
        CopyHeadToSwapChain(head, swapChain, mDeviceContext.GetHead(static_cast<std::uint32_t>(index)).mScaled);
      } else {
        Transition(head, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
      }
    }
    EndProfileFrame();
    Submit(false, true);

    // The time the frame thread stands still for the card (ren_RenderScaleFps reads it): the wait for the next frame
    // slot, and the present where that waits for the card too. A wait for the display, when the next image is acquired,
    // is not part of it.
    std::chrono::steady_clock::time_point waitStart = std::chrono::steady_clock::now();
    for (std::size_t index = 0U; index < mSwapChains.size(); ++index) {
      SwapChain& swapChain = mSwapChains[index];
      if (!swapChain.hasImage) {
        continue;
      }
      VkPresentInfoKHR present{};
      present.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
      present.waitSemaphoreCount = 1U;
      present.pWaitSemaphores = &swapChain.renderFinished[swapChain.acquired];
      present.swapchainCount = 1U;
      present.pSwapchains = &swapChain.swapchain;
      present.pImageIndices = &swapChain.acquired;
      const VkResult result = Vk().vkQueuePresentKHR(mQueue, &present);
      if (result == VK_ERROR_DEVICE_LOST) {
        CheckFrame(__LINE__, result, "presenting");
      } else if (swapChain.scaled && (result == VK_ERROR_OUT_OF_DATE_KHR || result == VK_SUBOPTIMAL_KHR)) {
        swapChain.stale =
          swapChain.stale || result == VK_ERROR_OUT_OF_DATE_KHR || SuboptimalSwapChainIsStale(swapChain);
      } else if (result != VK_SUCCESS && result != VK_SUBOPTIMAL_KHR) {
        // A surface that went: TestCooperativeLevel lets go of it and takes the next.
        swapChain.surfaceLost = swapChain.surfaceLost || result == VK_ERROR_SURFACE_LOST_KHR;
        static int logged = 0;
        if (logged++ < 8) {
          scfa::Warnf("Vulkan: present of head %u: %s", static_cast<unsigned>(index), vulkan::ResultName(result));
        }
      }
    }

    // The next frame slot: wait for what the GPU last did with it.
    mFrameIndex = (mFrameIndex + 1U) % vulkan::kFramesInFlight;
    ++mFrameCount;
    Frame& frame = mFrames[mFrameIndex];
    if constexpr (!kPresentWaitsForCard) {
      waitStart = std::chrono::steady_clock::now();
    }
    WaitForSerial(frame.serial);
    NoteFramePresented(waitStart);
    CollectCompleted();
    CheckFrame(__LINE__, Vk().vkResetCommandPool(mDevice, frame.pool, 0U), "resetting a command pool");
    frame.used = 0U;
    for (VkDescriptorPool pool : frame.descriptorPools) {
      Vk().vkResetDescriptorPool(mDevice, pool, 0U);
    }
    frame.descriptorPool = 0U;
    frame.constantSets.clear(); // their sets came from the pools just reset
    for (VkDescriptorPool pool : frame.gpuPools) {
      Vk().vkResetDescriptorPool(mDevice, pool, 0U);
    }
    frame.gpuPool = 0U;
    // The next frame's command buffer first: whatever the acquire meets, the frame records into one that is begun.
    BeginCommandBuffer();
    AcquireNextImages();
    EndPipelineSettleFrame();
    WatchPipelineBuilds();
    BuildListedPipelines();
    gPipelineListBuilding = gPipelineList && (mPipelineList.Next() != nullptr || !mListedPipelines.empty());
    if (mSkippedDraws != 0U) {
      static int logged = 0;
      if (logged++ < 10) {
        scfa::Warnf(
          "Vulkan: %u draw(s) skipped in frame %u (pass without shaders or pipeline)", mSkippedDraws, mFrameNumber
        );
      }
      mSkippedDraws = 0U;
    }
  }

  void DeviceVulkan::SetCursor(
    const CursorContext* const context
  )
  {
    static_cast<void>(mCursor.SetCursor(*context));
  }

  void DeviceVulkan::InitCursor()
  {
    static_cast<void>(mCursor.InitCursor());
  }

  int DeviceVulkan::ShowCursor(
    const bool show
  )
  {
    return mCursor.ShowCursor(show);
  }

  void DeviceVulkan::SetViewport(
    const D3DVIEWPORT9* const viewport
  )
  {
    mViewport = *viewport;
    mViewportDirty = true;
  }

  void DeviceVulkan::GetViewport(
    D3DVIEWPORT9* const outViewport
  )
  {
    *outViewport = mViewport;
  }

  void DeviceVulkan::ClearTarget(
    const OutputContext* const context
  )
  {
    const RenderTarget* const previousSurface = outputContext_.surface.get();
    Device::ClearTarget(context);
    // D3D9's SetRenderTarget resets the viewport to the whole new target, and
    // DeviceD3D9::ClearTarget calls it only when the colour target changes. The
    // engine relies on both: it clears the 1024x1024 shadow map before setting
    // any viewport, and it rebinds a target it is already drawing into while
    // keeping its own viewport. D3D10 dropped this.
    std::uint32_t width = 0U;
    std::uint32_t height = 0U;
    if (outputContext_.surface != nullptr && outputContext_.surface.get() != previousSurface) {
      width = outputContext_.surface->GetContext()->width_;
      height = outputContext_.surface->GetContext()->height_;
    }
    if (width != 0U && height != 0U) {
      D3DVIEWPORT9 viewport{};
      viewport.Width = width;
      viewport.Height = height;
      viewport.MinZ = 0.0f;
      viewport.MaxZ = 1.0f;
      SetViewport(&viewport);
    }
  }

  void DeviceVulkan::Clear(
    const bool clearColor,
    const bool clearDepth,
    const bool clearStencil,
    const std::uint32_t packedColor,
    const float depth,
    const int stencil
  )
  {
    const std::lock_guard<std::recursive_mutex> lock(mMutex);
    const PassTargets targets = BoundTargets();
    vulkan::PassClear clear;
    if (clearColor && targets.color != VK_NULL_HANDLE) {
      constexpr float kScale = 1.0f / 255.0f;
      clear.aspects |= VK_IMAGE_ASPECT_COLOR_BIT;
      clear.color.float32[0] = static_cast<float>((packedColor >> 16U) & 0xFFU) * kScale;
      clear.color.float32[1] = static_cast<float>((packedColor >> 8U) & 0xFFU) * kScale;
      clear.color.float32[2] = static_cast<float>(packedColor & 0xFFU) * kScale;
      clear.color.float32[3] = static_cast<float>((packedColor >> 24U) & 0xFFU) * kScale;
    }
    if (targets.depth != VK_NULL_HANDLE) {
      clear.aspects |= (clearDepth ? VK_IMAGE_ASPECT_DEPTH_BIT : 0U) |
        ((clearStencil && vulkan::HasStencil(targets.depthImage->format)) ? VK_IMAGE_ASPECT_STENCIL_BIT : 0U);
      clear.depthStencil = {depth, static_cast<std::uint32_t>(stencil & 0xFF)};
    }
    // The engine binds a target by a clear of nothing (CD3DDevice::SetRenderTarget1): that begins no pass, which a
    // phone's GPU would load and store whole.
    if (clear.aspects == 0U) {
      return;
    }
    // D3D9's Clear covers the viewport, clipped to the targets.
    const std::int32_t left =
      std::min<std::int32_t>(static_cast<std::int32_t>(mViewport.X), static_cast<std::int32_t>(targets.width));
    const std::int32_t top =
      std::min<std::int32_t>(static_cast<std::int32_t>(mViewport.Y), static_cast<std::int32_t>(targets.height));
    const std::int32_t right = std::min<std::int32_t>(
      static_cast<std::int32_t>(mViewport.X + mViewport.Width), static_cast<std::int32_t>(targets.width)
    );
    const std::int32_t bottom = std::min<std::int32_t>(
      static_cast<std::int32_t>(mViewport.Y + mViewport.Height), static_cast<std::int32_t>(targets.height)
    );
    if (right <= left || bottom <= top) {
      return;
    }
    VkClearRect rect{};
    rect.rect = {{left, top}, {static_cast<std::uint32_t>(right - left), static_cast<std::uint32_t>(bottom - top)}};
    rect.baseArrayLayer = 0U;
    rect.layerCount = 1U;
    const VkImageAspectFlags depthAspects = clear.aspects & ~VkImageAspectFlags{VK_IMAGE_ASPECT_COLOR_BIT};
    if (!RendersTo(targets) && vulkan::CoversPass(rect.rect, targets.width, targets.height)) {
      // The draws of a pass that goes on in one of the two came before this clear.
      if (mRendering && (targets.color == mRenderingColor || targets.depth == mRenderingDepth)) {
        EndRendering();
      }
      if ((clear.aspects & VK_IMAGE_ASPECT_COLOR_BIT) != 0U && NoteClear(*targets.colorImage, targets, clear)) {
        clear.aspects &= ~VkImageAspectFlags{VK_IMAGE_ASPECT_COLOR_BIT};
      }
      if (depthAspects != 0U && NoteClear(*targets.depthImage, targets, clear)) {
        clear.aspects &= ~depthAspects;
      }
      if (clear.aspects != 0U) {
        BeginRendering(depthAspects != 0U, &clear);
      }
      return;
    }
    BeginRendering(depthAspects != 0U);
    VkClearAttachment attachments[2]{};
    std::uint32_t count = 0U;
    if ((clear.aspects & VK_IMAGE_ASPECT_COLOR_BIT) != 0U) {
      attachments[count].aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
      attachments[count].colorAttachment = 0U;
      attachments[count++].clearValue.color = clear.color;
    }
    if (depthAspects != 0U) {
      attachments[count].aspectMask = depthAspects;
      attachments[count++].clearValue.depthStencil = clear.depthStencil;
    }
    Vk().vkCmdClearAttachments(mCommands, count, attachments, 1U, &rect);
  }

  void DeviceVulkan::ClearTextures() {}

  void DeviceVulkan::SetVertexDeclaration(
    const std::shared_ptr<VertexFormat> vertexFormat
  )
  {
    RecordStateChange();
    mBoundFormat = vertexFormat->formatCode_;
  }

  void DeviceVulkan::SetVertexBuffer(
    const std::uint32_t streamSlot,
    const std::shared_ptr<VertexBuffer> vertexBuffer,
    const int streamFrequencyToken,
    const int startVertex
  )
  {
    RecordStateChange();
    if (streamSlot >= std::size(mStreams)) {
      ThrowError("DeviceVulkan.cpp", __LINE__, "invalid vertex stream");
    }
    StreamBinding& stream = mStreams[streamSlot];
    stream.buffer = vertexBuffer;
    stream.stride = vertexBuffer->GetContext()->stride_;
    stream.offset = static_cast<std::uint32_t>(startVertex) * stream.stride;
    mStreamFrequencies[streamSlot] = streamFrequencyToken;
  }

  void DeviceVulkan::SetBufferIndices(
    const std::shared_ptr<IndexBuffer> indexBuffer
  )
  {
    RecordStateChange();
    mIndexBuffer = indexBuffer;
  }

  void DeviceVulkan::SetFogState(
    const bool,
    const Matrix* const,
    const float,
    const float,
    const int
  )
  {}

  void DeviceVulkan::SetWireframeState(
    const bool enabled
  )
  {
    mWireframe = enabled;
  }

  void DeviceVulkan::SetColorWriteState(
    const bool writeColor,
    const bool writeAlpha
  )
  {
    if (writeColor) {
      mColorWriteMask = writeAlpha ? 0x0FU : 0x07U;
    } else {
      mColorWriteMask = writeAlpha ? 0x08U : 0x0FU;
    }
  }

  void DeviceVulkan::BeginTechnique()
  {
    mCurrent.blend = effects::BlendDesc{};
    mCurrent.depthStencil = effects::DepthStencilDesc{};
    mCurrent.rasterizer = effects::RasterizerDesc{};
    // Direct3D 9's begin state culls nothing (see backend::Direct3D10TechniqueCull).
    if (!backend::Direct3D10TechniqueCull()) {
      mCurrent.rasterizer.cullMode = 1U; // NONE
    }
    std::fill(std::begin(mCurrent.blendFactor), std::end(mCurrent.blendFactor), 0.0f);
    mCurrent.sampleMask = 0xFFFFFFFFU;
    mCurrent.stencilRef = 0U;
  }

  void DeviceVulkan::EndTechnique() {}

  // ---------------------------------------------------------------------------
  // Passes and draws

  VkSampler DeviceVulkan::SamplerFor(
    const effects::SamplerDesc& desc
  )
  {
    KeyWriter key;
    key.Add(desc.filter);
    key.Add(desc.addressU);
    key.Add(desc.addressV);
    key.Add(desc.addressW);
    key.Add(desc.maxAnisotropy);
    key.Add(desc.mipLodBias);
    key.Add(desc.borderColor);
    key.Add(desc.minLod);
    key.Add(desc.maxLod);
    const auto found = mSamplers.find(key.Key());
    if (found != mSamplers.end()) {
      return found->second;
    }
    // D3D11_FILTER: bit 0 mip linear, bit 2 mag linear, bit 4 min linear,
    // 0x40 anisotropic, 0x80 comparison.
    VkSamplerCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    const bool anisotropic = (desc.filter & 0x40U) != 0U;
    info.magFilter = (anisotropic || (desc.filter & 0x04U) != 0U) ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
    info.minFilter = (anisotropic || (desc.filter & 0x10U) != 0U) ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
    info.mipmapMode =
      (anisotropic || (desc.filter & 0x01U) != 0U) ? VK_SAMPLER_MIPMAP_MODE_LINEAR : VK_SAMPLER_MIPMAP_MODE_NEAREST;
    info.addressModeU = AddressMode(desc.addressU);
    info.addressModeV = AddressMode(desc.addressV);
    info.addressModeW = AddressMode(desc.addressW);
    info.mipLodBias = desc.mipLodBias;
    info.anisotropyEnable = (anisotropic && mAnisotropy) ? VK_TRUE : VK_FALSE;
    info.maxAnisotropy =
      std::clamp(static_cast<float>(desc.maxAnisotropy), 1.0f, mProperties.limits.maxSamplerAnisotropy);
    info.compareEnable = VK_FALSE;
    info.minLod = std::max(desc.minLod, 0.0f);
    info.maxLod = std::max(desc.maxLod, info.minLod);
    // Vulkan has three border colours; the nearest stands in.
    const float brightness = desc.borderColor[0] + desc.borderColor[1] + desc.borderColor[2];
    info.borderColor = (brightness > 1.5f) ? VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE
      : (desc.borderColor[3] > 0.5f)       ? VK_BORDER_COLOR_FLOAT_OPAQUE_BLACK
                                           : VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK;
    VkSampler sampler = VK_NULL_HANDLE;
    CheckVk("DeviceVulkan.cpp", __LINE__, Vk().vkCreateSampler(mDevice, &info, nullptr, &sampler));
    mSamplers.emplace(key.Key(), sampler);
    return sampler;
  }

  DeviceVulkan::ProgramState& DeviceVulkan::StateFor(
    effects::EffectProgram& program
  )
  {
    std::shared_ptr<void>& slot = program.BackendState();
    if (slot == nullptr) {
      auto state = std::make_shared<ProgramState>();
      state->viewportParameter = program.FindParameter("scfa_ViewportSize");
      state->shadowCascadeParameter = program.FindParameter(effects::kShadowCascadeParameter);
      state->rayShadowParameter = program.FindParameter(effects::kRayShadowParameter);
      slot = state;
    }
    ProgramState& state = *static_cast<ProgramState*>(slot.get());
    // Added in our engine implementation (ren_TextureAnisotropy): the samplers follow the switch; the
    // descriptor table holding the old ones is rebuilt on the next bind.
    if (state.samplerAnisotropy != effects::gTextureAnisotropy) {
      state.samplerAnisotropy = effects::gTextureAnisotropy;
      state.samplers.clear();
      for (const effects::SamplerDesc& sampler : program.Description().samplers) {
        state.samplers.push_back(SamplerFor(effects::WithTextureAnisotropy(sampler)));
      }
      state.tableFrame = ~0ULL;
    }
    return state;
  }

  VkDescriptorSet DeviceVulkan::AllocateSet(
    const VkDescriptorSetLayout layout
  )
  {
    Frame& frame = mFrames[mFrameIndex];
    for (;;) {
      if (frame.descriptorPool == frame.descriptorPools.size()) {
        const VkDescriptorPoolSize sizes[4] = {
          {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 4096U},
          {VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 4096U * 8U},
          {VK_DESCRIPTOR_TYPE_SAMPLER, 4096U * 8U},
          {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 256U}, // ren_VulkanDynamicConstants
        };
        VkDescriptorPoolCreateInfo info{};
        info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
        info.maxSets = 4096U;
        info.poolSizeCount = 4U;
        info.pPoolSizes = sizes;
        VkDescriptorPool pool = VK_NULL_HANDLE;
        CheckVk("DeviceVulkan.cpp", __LINE__, Vk().vkCreateDescriptorPool(mDevice, &info, nullptr, &pool));
        frame.descriptorPools.push_back(pool);
      }
      VkDescriptorSetAllocateInfo info{};
      info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
      info.descriptorPool = frame.descriptorPools[frame.descriptorPool];
      info.descriptorSetCount = 1U;
      info.pSetLayouts = &layout;
      VkDescriptorSet set = VK_NULL_HANDLE;
      const VkResult result = Vk().vkAllocateDescriptorSets(mDevice, &info, &set);
      if (result == VK_SUCCESS) {
        return set;
      }
      if (result != VK_ERROR_OUT_OF_POOL_MEMORY && result != VK_ERROR_FRAGMENTED_POOL) {
        CheckVk("DeviceVulkan.cpp", __LINE__, result);
      }
      ++frame.descriptorPool; // this pool is full: the next one
    }
  }

  VkDeviceSize DeviceVulkan::ConstantAlignment() const noexcept
  {
    return std::max<VkDeviceSize>(mProperties.limits.minUniformBufferOffsetAlignment, 16U);
  }

  VkDescriptorSet DeviceVulkan::ConstantSet(
    const vulkan::UploadAllocation& upload,
    const VkDeviceSize bytes,
    std::uint32_t& offset
  )
  {
    offset = 0U;
    Frame& frame = mFrames[mFrameIndex];
    if (mDynamicConstants) {
      // Changed in our engine implementation (ren_VulkanDynamicConstants): one set per upload page and range for the
      // frame. Matched by the page's id: a mid-frame submission can destroy an idle page, and the driver may give the
      // next page its VkBuffer handle, so a set found by handle would point at the destroyed buffer.
      offset = static_cast<std::uint32_t>(upload.offset);
      for (const Frame::ConstantSetEntry& entry : frame.constantSets) {
        if (entry.page == upload.page && entry.range == bytes) {
          return entry.set;
        }
      }
    }
    const VkDescriptorSet set = AllocateSet(mDynamicConstants ? mDynamicConstantLayout : mConstantLayout);
    VkDescriptorBufferInfo buffer{upload.buffer, mDynamicConstants ? 0U : upload.offset, bytes};
    VkWriteDescriptorSet write{};
    write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    write.dstSet = set;
    write.dstBinding = 0U;
    write.descriptorCount = 1U;
    write.descriptorType =
      mDynamicConstants ? VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC : VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
    write.pBufferInfo = &buffer;
    Vk().vkUpdateDescriptorSets(mDevice, 1U, &write, 0U, nullptr);
    if (mDynamicConstants) {
      frame.constantSets.push_back({upload.page, bytes, set});
    }
    return set;
  }

  void DeviceVulkan::BindConstantSet(
    const VkDescriptorSet set,
    const std::uint32_t offset
  )
  {
    Vk().vkCmdBindDescriptorSets(
      mCommands,
      VK_PIPELINE_BIND_POINT_GRAPHICS,
      EffectPipelineLayout(),
      1U,
      1U,
      &set,
      mDynamicConstants ? 1U : 0U,
      &offset
    );
  }

  void DeviceVulkan::CarryBoundPass()
  {
    // The pass's $Globals snapshot sits in upload memory tagged with the
    // submission it was taken in; once that one completes the page is handed
    // out again, while the pass's remaining draws, now in the next command
    // buffer, still read it. D3D9 keeps the snapshot BeginPass took for every
    // draw of the pass; so does this copy (see DeviceD3D12::CarryBoundPass).
    if (!mPass.valid || mPass.constantsCpu == nullptr || mPass.constantsSerial == RecordingSerial()) {
      return;
    }
    const vulkan::UploadAllocation upload =
      mUpload.Allocate(mPass.constantsBytes, ConstantAlignment(), RecordingSerial());
    std::memcpy(upload.cpu, mPass.constantsCpu, mPass.constantsBytes);
    mPass.constants = ConstantSet(upload, mPass.constantsBytes, mPass.constantsOffset);
    mPass.constantsCpu = upload.cpu;
    mPass.constantsSerial = RecordingSerial();
  }

  void DeviceVulkan::BindPass(
    effects::EffectProgram& program,
    const std::uint32_t technique,
    const std::uint32_t pass
  )
  {
    RecordStateChange();
    const std::lock_guard<std::recursive_mutex> lock(mMutex);
    const effects::Pass& passDesc = program.Description().techniques[technique].passes[pass];
    if (passDesc.blend.has_value()) {
      mCurrent.blend = *passDesc.blend;
      std::copy(std::begin(passDesc.blendFactor), std::end(passDesc.blendFactor), std::begin(mCurrent.blendFactor));
      mCurrent.sampleMask = passDesc.sampleMask;
    }
    if (passDesc.depthStencil.has_value()) {
      mCurrent.depthStencil = *passDesc.depthStencil;
      mCurrent.stencilRef = passDesc.stencilRef;
    }
    if (passDesc.rasterizer.has_value()) {
      mCurrent.rasterizer = *passDesc.rasterizer;
    }

    BoundPass bound;
    bound.program = &program;
    bound.state = mCurrent;
    if (!passDesc.blend.has_value() && mColorWriteMask != 0x0FU && bound.state.blend.writeMask == 0x0FU) {
      bound.state.blend.writeMask = mColorWriteMask;
    }
    if (!passDesc.rasterizer.has_value() && mWireframe && bound.state.rasterizer.fillMode == 3U) {
      bound.state.rasterizer.fillMode = 2U;
    }
    const effects::PassEntries& entries = program.Entries(technique, pass);
    if (entries.vertex >= 0) {
      bound.vertexShader = &program.Shader(static_cast<std::uint32_t>(entries.vertex));
    }
    if (entries.pixel >= 0) {
      bound.pixelShader = &program.Shader(static_cast<std::uint32_t>(entries.pixel));
    }
    const bool tessellated = entries.hull >= 0 && entries.domain >= 0;
    if (tessellated && mTessellationSupported) {
      bound.hullShader = &program.Shader(static_cast<std::uint32_t>(entries.hull));
      bound.domainShader = &program.Shader(static_cast<std::uint32_t>(entries.domain));
    }
    // A tessellated pass on a device without tessellation draws nothing (its vertex
    // shader writes control points, not positions).
    bound.valid = bound.vertexShader != nullptr && bound.vertexShader->succeeded &&
      (bound.pixelShader == nullptr || bound.pixelShader->succeeded) && (!tessellated || mTessellationSupported) &&
      (bound.hullShader == nullptr || (bound.hullShader->succeeded && bound.domainShader->succeeded));

    ProgramState& state = StateFor(program);
    effects::ParameterStore& parameters = program.Parameters();
    if (state.viewportParameter >= 0) {
      // The fixed-function vertex emulation adds the D3D10 half pixel itself,
      // so the origin takes the viewport's shift too.
      const float shift = backend::Direct3D9PixelCentreShift();
      const float size[4] = {
        static_cast<float>(mViewport.X) + shift,
        static_cast<float>(mViewport.Y) + shift,
        (mViewport.Width != 0U) ? 1.0f / static_cast<float>(mViewport.Width) : 0.0f,
        (mViewport.Height != 0U) ? 1.0f / static_cast<float>(mViewport.Height) : 0.0f,
      };
      if (!std::equal(std::begin(size), std::end(size), std::begin(state.lastViewport))) {
        std::copy(std::begin(size), std::end(size), std::begin(state.lastViewport));
        parameters.SetVector(static_cast<std::uint32_t>(state.viewportParameter), size);
      }
    }
    if (state.shadowCascadeParameter >= 0 && state.shadowCascadeVersion != effects::gShadowCascades.version) {
      state.shadowCascadeVersion = effects::gShadowCascades.version;
      parameters.SetVectorArray(
        static_cast<std::uint32_t>(state.shadowCascadeParameter),
        &effects::gShadowCascades.vectors[0][0],
        effects::kShadowCascadeVectors
      );
    }
    if (state.rayShadowParameter >= 0 && state.rayShadowVersion != effects::gRayShadows.version) {
      state.rayShadowVersion = effects::gRayShadows.version;
      parameters.SetVectorArray(
        static_cast<std::uint32_t>(state.rayShadowParameter),
        &effects::gRayShadows.vectors[0][0],
        effects::kRayShadowVectors
      );
    }

    // $Globals in set 1, snapshotted as D3D9's BeginPass does.
    const std::span<const std::uint8_t> constants = parameters.Constants();
    if (!constants.empty()) {
      if (
        state.constants == VK_NULL_HANDLE || state.constantsVersion != parameters.Version() ||
        state.constantsSerial != RecordingSerial() || state.constantsFrame != mFrameCount
      ) {
        const vulkan::UploadAllocation upload = AllocateUpload(constants.size(), ConstantAlignment());
        std::memcpy(upload.cpu, constants.data(), constants.size());
        state.constants = ConstantSet(upload, constants.size(), state.constantsOffset);
        state.constantsCpu = upload.cpu;
        state.constantsVersion = parameters.Version();
        state.constantsSerial = RecordingSerial();
        state.constantsFrame = mFrameCount;
      }
      bound.constants = state.constants;
      bound.constantsOffset = state.constantsOffset;
      bound.constantsCpu = state.constantsCpu;
      bound.constantsBytes = static_cast<std::uint32_t>(constants.size());
      bound.constantsSerial = state.constantsSerial;
    }

    // Changed in our engine implementation (ren_UsedTextureTable): a change only in bindings the pass's shaders
    // don't read keeps the set. The version is left as it is, so every later pass checks its own registers against
    // the set again.
    bool keepTable = false;
    if (
      gUsedTextureTable && state.table != VK_NULL_HANDLE && state.tableFrame == mFrameCount &&
      state.tableSurface == outputContext_.surface.get() && state.tableDepth == outputContext_.depthStencil.get() &&
      state.textureVersion != parameters.TextureVersion()
    ) {
      keepTable = UsedTextureBindingsKept(
        program,
        parameters,
        state.tableBindings,
        PassTextureSlots(bound.vertexShader, bound.pixelShader, bound.hullShader, bound.domainShader)
      );
    }
    // Textures and samplers in set 0, rebuilt when a binding changed or the frame moved on.
    if (
      !keepTable &&
      (state.table == VK_NULL_HANDLE || state.tableFrame != mFrameCount ||
       state.textureVersion != parameters.TextureVersion() || state.tableSurface != outputContext_.surface.get() ||
       state.tableDepth != outputContext_.depthStencil.get())
    ) {
      const auto& slots = program.Modern().textures;
      const auto& slotParameters = program.TextureSlotParameters();
      std::vector<effects::TextureBinding>& bindings = state.tableBindings;
      bindings.resize(std::min<std::size_t>(slots.size(), kTextureBindings));
      const VkDescriptorSet set = AllocateSet(mTextureLayout);
      VkDescriptorImageInfo images[kTextureBindings];
      VkDescriptorImageInfo samplers[kSamplerBindings];
      VkWriteDescriptorSet writes[kTextureBindings + kSamplerBindings];
      std::uint32_t writeCount = 0U;
      for (std::size_t index = 0U; index < slots.size() && index < kTextureBindings; ++index) {
        const effects::TextureSlot& slot = slots[index];
        const std::int32_t parameter = slotParameters[index];
        const effects::TextureBinding& binding =
          (parameter >= 0) ? parameters.Binding(static_cast<std::uint32_t>(parameter)) : kNoTextureBinding;
        const effects::TextureBinding* kept = &binding;
        VkImageView view = mNullViews[static_cast<int>(slot.dimension)];
        if (binding.texture != nullptr) {
          auto* const texture = static_cast<TextureVulkan*>(binding.texture.get());
          const bool matches = (slot.dimension == effects::TextureDimension::TextureCube) ? texture->IsCube()
            : (slot.dimension == effects::TextureDimension::Texture3D) ? texture->IsVolume()
                                                                       : (!texture->IsCube() && !texture->IsVolume());
          if (matches) {
            view = texture->View();
          } else {
            kept = &kNoTextureBinding;
          }
        } else if (binding.renderTarget != nullptr && slot.dimension == effects::TextureDimension::Texture2D) {
          const VkImageView targetView = static_cast<RenderTargetVulkan*>(binding.renderTarget.get())->Current().view;
          if (binding.renderTarget.get() == outputContext_.surface.get() || targetView == VK_NULL_HANDLE) {
            // A pass sampling its own target reads zero (D3D10/11), and so does a back buffer whose head has no image.
            kept = &kNoTextureBinding;
          } else {
            view = targetView;
          }
        } else if (binding.depthStencil != nullptr && slot.dimension == effects::TextureDimension::Texture2D) {
          // A sampled depth target (EffectVariable::SetDepthStencil); never the one bound as the depth output.
          const VkImageView depthView =
            static_cast<DepthStencilTargetVulkan*>(binding.depthStencil.get())->SampledView();
          if (depthView != VK_NULL_HANDLE && binding.depthStencil.get() != outputContext_.depthStencil.get()) {
            view = depthView;
          } else {
            kept = &kNoTextureBinding;
          }
        } else {
          kept = &kNoTextureBinding;
        }
        images[index] = VkDescriptorImageInfo{VK_NULL_HANDLE, view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        VkWriteDescriptorSet write{};
        write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        write.dstSet = set;
        write.dstBinding = static_cast<std::uint32_t>(index);
        write.descriptorCount = 1U;
        write.descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
        write.pImageInfo = &images[index];
        writes[writeCount++] = write;
        KeepBinding(bindings[index], *kept);
      }
      for (std::size_t index = 0U; index < state.samplers.size() && index < kSamplerBindings; ++index) {
        samplers[index] = VkDescriptorImageInfo{state.samplers[index], VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED};
        VkWriteDescriptorSet write{};
        write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        write.dstSet = set;
        write.dstBinding = kTextureBindings + static_cast<std::uint32_t>(index);
        write.descriptorCount = 1U;
        write.descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER;
        write.pImageInfo = &samplers[index];
        writes[writeCount++] = write;
      }
      if (writeCount != 0U) {
        Vk().vkUpdateDescriptorSets(mDevice, writeCount, writes, 0U, nullptr);
      }
      state.table = set;
      state.tableFrame = mFrameCount;
      state.textureVersion = parameters.TextureVersion();
      state.tableSurface = outputContext_.surface.get();
      state.tableDepth = outputContext_.depthStencil.get();
    }
    bound.textures = state.table;
    bound.sampled = &state.tableBindings;
    if (mTracing) {
      Trace(
        "BindPass %s technique %s pass %u valid %d",
        program.Name().c_str(),
        program.Description().techniques[technique].name.c_str(),
        pass,
        bound.valid ? 1 : 0
      );
    }
    mPass = std::move(bound);
  }

  void DeviceVulkan::UnbindPass() {}

  void DeviceVulkan::TransitionSampled(
    const std::vector<effects::TextureBinding>& bindings
  )
  {
    for (const effects::TextureBinding& binding : bindings) {
      if (binding.texture != nullptr) {
        Transition(
          static_cast<TextureVulkan*>(binding.texture.get())->Image(), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL
        );
      } else if (binding.renderTarget != nullptr) {
        Transition(
          static_cast<RenderTargetVulkan*>(binding.renderTarget.get())->Current().image,
          VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL
        );
      } else if (binding.depthStencil != nullptr) {
        auto* const depth = static_cast<DepthStencilTargetVulkan*>(binding.depthStencil.get());
        if (depth->SampledView() != VK_NULL_HANDLE && binding.depthStencil.get() != outputContext_.depthStencil.get()) {
          Transition(depth->Image(), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        }
      }
    }
  }

  const effects::SpirvInterface& DeviceVulkan::InterfaceOf(
    const effects::CompiledEntry& entry
  )
  {
    auto found = mInterfaces.find(entry.key);
    if (found == mInterfaces.end()) {
      found = mInterfaces.emplace(entry.key, effects::ReflectSpirvInterface(entry.code)).first;
    }
    return found->second;
  }

  VkShaderModule DeviceVulkan::ModuleFor(
    const effects::CompiledEntry& entry,
    const effects::CompiledEntry* const vertex
  )
  {
    const auto create = [&](const std::vector<std::uint8_t>& code) {
      const std::vector<std::uint8_t> stripped = effects::StripSpirvReflection(code);
      VkShaderModuleCreateInfo info{};
      info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
      info.codeSize = stripped.size();
      info.pCode = reinterpret_cast<const std::uint32_t*>(stripped.data());
      VkShaderModule module = VK_NULL_HANDLE;
      CheckVk("DeviceVulkan.cpp", __LINE__, Vk().vkCreateShaderModule(mDevice, &info, nullptr, &module));
      return module;
    };
    if (vertex == nullptr) {
      auto found = mModules.find(entry.key);
      if (found == mModules.end()) {
        found = mModules.emplace(entry.key, create(entry.code)).first;
      }
      return found->second;
    }

    // A pixel shader: its inputs moved onto the vertex shader's output
    // locations, matched by semantic as Direct3D links stages.
    const std::pair<std::uint64_t, std::uint64_t> key{vertex->key, entry.key};
    auto found = mLinkedModules.find(key);
    if (found != mLinkedModules.end()) {
      return found->second;
    }
    // An input the vertex shader doesn't write is invalid in Vulkan, where Direct3D reads an undefined value; it
    // counts down from the device's last location, so that its location at least is one the device has: Vulkan
    // promises 16 (64 components), and a phone's GPU may have no more.
    const std::map<std::uint32_t, std::uint32_t> locations = effects::LinkPixelInputLocations(
      InterfaceOf(*vertex), InterfaceOf(entry), vulkan::LastFragmentInputLocation(mProperties.limits)
    );
    const VkShaderModule module = create(effects::PatchSpirvInputLocations(entry.code, locations));
    mLinkedModules.emplace(key, module);
    return module;
  }

  /** What the process has in use, in bytes. */
  static std::size_t ProcessMemory()
  {
    PROCESS_MEMORY_COUNTERS counters{};
    counters.cb = sizeof(counters);
    return (::GetProcessMemoryInfo(::GetCurrentProcess(), &counters, sizeof(counters)) != FALSE)
      ? counters.WorkingSetSize
      : 0U;
  }

  /** Everything the create info of a pipeline points at, so that a worker thread can build it. */
  struct DeviceVulkan::PipelineJob
  {
    std::string line;     // PipelineList.h's, for the log
    std::string recorded; // the same behind its shaders' code, for the record of builds
    VkGraphicsPipelineCreateInfo info{};
    VkPipelineShaderStageCreateInfo stages[4]{};
    std::string names[4];
    VkPipelineTessellationStateCreateInfo tessellation{};
    VkPipelineVertexInputStateCreateInfo vertexInput{};
    std::vector<VkVertexInputBindingDescription> bindings;
    std::vector<VkVertexInputAttributeDescription> attributes;
    VkPipelineInputAssemblyStateCreateInfo inputAssembly{};
    VkPipelineViewportStateCreateInfo viewport{};
    VkPipelineRasterizationStateCreateInfo raster{};
    VkPipelineMultisampleStateCreateInfo multisample{};
    VkSampleMask sampleMask = 0U;
    VkPipelineDepthStencilStateCreateInfo depthStencil{};
    VkPipelineColorBlendAttachmentState attachment{};
    VkPipelineColorBlendStateCreateInfo colorBlend{};
    VkDynamicState dynamicStates[4]{};
    VkPipelineDynamicStateCreateInfo dynamic{};
    VkFormat colorFormat = VK_FORMAT_UNDEFINED;
    VkPipelineRenderingCreateInfo rendering{};

    /**
     * Any thread (the pipeline cache synchronizes itself). Null when the driver refuses it, or ended runs in it before;
     * `slowestMs` is raised.
     */
    [[nodiscard]] VkPipeline Build(
      const VkDevice device,
      const VkPipelineCache cache,
      PipelineBuildWatch& watch,
      std::atomic<std::uint32_t>& slowestMs
    )
    {
      PipelineBuildWay way = watch.WayFor(recorded);
      if (way == PipelineBuildWay::Never) {
        scfa::Warnf("Vulkan: the driver can't build the pipeline %s: what it draws is missing", line.c_str());
        return VK_NULL_HANDLE;
      }
      const auto started = std::chrono::steady_clock::now();
      const std::size_t memory = ProcessMemory();
      VkPipeline pipeline = VK_NULL_HANDLE;
      const auto build = [&] {
        info.flags = (way == PipelineBuildWay::Unoptimized) ? VK_PIPELINE_CREATE_DISABLE_OPTIMIZATION_BIT : 0U;
        return Vk().vkCreateGraphicsPipelines(device, cache, 1U, &info, nullptr, &pipeline);
      };
      VkResult result = VK_SUCCESS;
      {
        const PipelineBuildScope watched(watch, recorded, memory);
        result = build();
        if (result != VK_SUCCESS && way == PipelineBuildWay::Normal) {
          watch.Blame(recorded);
          scfa::Warnf(
            "Vulkan: pipeline %s failed: %s; trying without the driver's optimizer",
            line.c_str(),
            vulkan::ResultName(result)
          );
          way = PipelineBuildWay::Unoptimized;
          result = build();
        }
      }
      if (result != VK_SUCCESS) {
        watch.Blame(recorded);
      }
      const auto spent =
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started).count();
      std::uint32_t slowest = slowestMs.load(std::memory_order_relaxed);
      while (spent > slowest && !slowestMs.compare_exchange_weak(slowest, static_cast<std::uint32_t>(spent))) {}
      // One that cost much is named: a driver that ends the game in one often is slow or greedy over it.
      constexpr std::size_t kMuchMemory = std::size_t{256} << 20U;
      const std::size_t after = ProcessMemory();
      static std::atomic<int> logged{0};
      if (
        (result != VK_SUCCESS || way != PipelineBuildWay::Normal || spent >= 2000 || after > memory + kMuchMemory) &&
        logged++ < 32
      ) {
        scfa::Warnf(
          "Vulkan: pipeline %s%s: %s after %.1f s, the game's memory %zu -> %zu MB",
          line.c_str(),
          (way == PipelineBuildWay::Unoptimized) ? " (unoptimized)" : "",
          (result == VK_SUCCESS) ? "built" : vulkan::ResultName(result),
          static_cast<double>(spent) / 1000.0,
          memory >> 20U,
          after >> 20U
        );
      }
      return (result == VK_SUCCESS) ? pipeline : VK_NULL_HANDLE;
    }
  };

  VkPipeline DeviceVulkan::PipelineFor(
    const BoundPass& pass,
    const VkPrimitiveTopology topology
  )
  {
    VkFormat colorFormat = VK_FORMAT_UNDEFINED;
    vulkan::TrackedImage* colorImage = nullptr;
    std::uint32_t width = 0U;
    std::uint32_t height = 0U;
    static_cast<void>(TargetView(colorFormat, colorImage, width, height));
    VkFormat depthFormat = VK_FORMAT_UNDEFINED;
    if (outputContext_.depthStencil != nullptr) {
      depthFormat = static_cast<DepthStencilTargetVulkan*>(outputContext_.depthStencil.get())->Image().format;
    }

    // Only the streams the bound vertex format reads shape the pipeline (its bindings, below): a stride an earlier
    // draw left in another slot must not give the same pipeline a second key, and a second build.
    std::uint32_t formatSlots = 0U;
    if (mBoundFormat < d3d11::kVertexFormatCount) {
      for (const D3D11_INPUT_ELEMENT_DESC& element : d3d11::VertexLayoutElements(mBoundFormat)) {
        if (element.InputSlot < 16U) {
          formatSlots |= 1U << element.InputSlot;
        }
      }
    }
    const auto keyStride = [&](const std::uint32_t slot) {
      return ((formatSlots >> slot) & 1U) != 0U ? mStreams[slot].stride : 0U;
    };

    // Changed in our engine implementation (ren_PipelineMemo): recent pipelines are found without
    // building the string key below.
    PipelineInputs inputs;
    std::memset(static_cast<void*>(&inputs), 0, sizeof(inputs));
    inputs.vertexKey = pass.vertexShader->key;
    inputs.pixelKey = (pass.pixelShader != nullptr) ? pass.pixelShader->key : 0ULL;
    inputs.hullKey = (pass.hullShader != nullptr) ? pass.hullShader->key : 0ULL;
    inputs.domainKey = (pass.domainShader != nullptr) ? pass.domainShader->key : 0ULL;
    inputs.format = mBoundFormat;
    inputs.sampleMask = pass.state.sampleMask;
    for (std::uint32_t slot = 0U; slot < 16U; ++slot) {
      inputs.strides[slot] = keyStride(slot);
    }
    inputs.blend = pass.state.blend;
    inputs.depth = pass.state.depthStencil;
    inputs.rasterizer = pass.state.rasterizer;
    inputs.colorFormat = colorFormat;
    inputs.depthFormat = depthFormat;
    inputs.topology = topology;
    inputs.layout = EffectPipelineLayout();
    if (gPipelineMemo) {
      const VkPipeline known = mPipelineMemo.Find(inputs);
      if (known != VK_NULL_HANDLE) {
        return known;
      }
    }

    std::string key = PipelineKey(inputs);
    auto found = mPipelines.find(key);
    if (found != mPipelines.end()) {
      mPipelineMemo.Store(inputs, found->second);
      return found->second;
    }
    // Added in our engine implementation (ren_AsyncPipelines): one a worker is building is taken once it is done;
    // until then the draw is skipped.
    const bool defer = PipelinesMayDefer();
    for (auto* const builds : {&mPendingPipelines, &mListedPipelines}) {
      const auto pending = builds->find(key);
      if (pending == builds->end()) {
        continue;
      }
      // A draw that can't wait (a thumbnail, a bake) waits for the worker instead of being skipped.
      if (defer && pending->second.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
        mPipelineDeferred = true;
        return VK_NULL_HANDLE;
      }
      const PipelineSettleTimer settleTimer; // ren_PipelineSettle: a wait for the worker counts
      const VkPipeline built = TakeBuiltPipeline(pending->second);
      builds->erase(pending);
      mPipelines.emplace(std::move(key), built);
      return built;
    }
    if (defer && mPendingPipelines.size() >= MaxPendingPipelines()) {
      CollectFinishedPipelines(mPendingPipelines, mPipelines); // finished builds free their slots
    }
    if (defer && mPendingPipelines.size() >= MaxPendingPipelines()) {
      mPipelineDeferred = true;
      return VK_NULL_HANDLE; // the workers are busy: asked again next frame
    }

    std::shared_ptr<PipelineJob> job = MakePipelineJob(inputs, pass);
    if (gPipelineList && !mSwapChains.empty()) {
      mPipelineList.Add(DescribePipeline(inputs, pass));
    }
    if (defer) {
      mPendingPipelines.emplace(std::move(key), BuildInBackground(std::move(job)));
      mPipelineDeferred = true;
      return VK_NULL_HANDLE;
    }
    const PipelineSettleTimer settleTimer; // ren_PipelineSettle: an in-place build counts
    const VkPipeline pipeline = job->Build(mDevice, mPipelineCache, mBuildWatch, mSlowestBuildMs);
    mPipelines.emplace(std::move(key), pipeline);
    return pipeline;
  }

  std::string DeviceVulkan::PipelineKey(
    const PipelineInputs& inputs
  ) const
  {
    KeyWriter key;
    key.Add(inputs.vertexKey);
    key.Add(inputs.pixelKey);
    key.Add(inputs.hullKey);
    key.Add(inputs.domainKey);
    key.Add(
      static_cast<std::uint32_t>(mDynamicConstants ? 1U : 0U)
    ); // the pipeline layout (ren_VulkanDynamicConstants)
    VisitPipelineNumbers(inputs, [&](const auto& number) {
      key.Add(number);
    });
    return std::move(key.Key());
  }

  std::shared_ptr<DeviceVulkan::PipelineJob> DeviceVulkan::MakePipelineJob(
    const PipelineInputs& inputs,
    const BoundPass& pass
  )
  {
    auto job = std::make_shared<PipelineJob>();
    job->line = WritePipelineLine(DescribePipeline(inputs, pass));
    char code[80]{};
    std::snprintf(
      code,
      sizeof(code),
      "%llx-%llx-%llx-%llx ",
      static_cast<unsigned long long>(inputs.vertexKey),
      static_cast<unsigned long long>(inputs.pixelKey),
      static_cast<unsigned long long>(inputs.hullKey),
      static_cast<unsigned long long>(inputs.domainKey)
    );
    job->recorded = code + job->line;

    // Vertex input: each shader input (by semantic) from the format's
    // element of that semantic, or from the zero buffer.
    const effects::SpirvInterface& vertexInterface = InterfaceOf(*pass.vertexShader);
    const std::span<const D3D11_INPUT_ELEMENT_DESC> elements = (inputs.format < d3d11::kVertexFormatCount)
      ? d3d11::VertexLayoutElements(inputs.format)
      : std::span<const D3D11_INPUT_ELEMENT_DESC>{};
    std::map<std::uint32_t, VkVertexInputBindingDescription> bindings;
    for (const effects::SpirvInterfaceVariable& input : vertexInterface.inputs) {
      if (input.builtIn) {
        continue;
      }
      for (std::uint32_t element = 0U; element < input.locations; ++element) {
        const std::uint32_t semanticIndex = input.semanticIndex + element;
        const D3D11_INPUT_ELEMENT_DESC* match = nullptr;
        for (const D3D11_INPUT_ELEMENT_DESC& candidate : elements) {
          if (
            candidate.SemanticIndex == semanticIndex && ::_stricmp(candidate.SemanticName, input.semantic.c_str()) == 0
          ) {
            match = &candidate;
          }
        }
        VkVertexInputAttributeDescription attribute{};
        attribute.location = input.location + element;
        if (match != nullptr && vulkan::ToVulkanVertex(match->Format) != VK_FORMAT_UNDEFINED) {
          attribute.binding = match->InputSlot;
          attribute.format = vulkan::ToVulkanVertex(match->Format);
          attribute.offset = match->AlignedByteOffset;
          VkVertexInputBindingDescription& binding = bindings[match->InputSlot];
          binding.binding = match->InputSlot;
          binding.stride = inputs.strides[match->InputSlot];
          binding.inputRate = (match->InputSlotClass == D3D11_INPUT_PER_INSTANCE_DATA) ? VK_VERTEX_INPUT_RATE_INSTANCE
                                                                                       : VK_VERTEX_INPUT_RATE_VERTEX;
        } else {
          attribute.binding = kZeroBinding;
          attribute.format = (input.component == effects::SpirvInterfaceVariable::Component::Uint)
            ? VK_FORMAT_R32G32B32A32_UINT
            : (input.component == effects::SpirvInterfaceVariable::Component::Sint) ? VK_FORMAT_R32G32B32A32_SINT
                                                                                    : VK_FORMAT_R32G32B32A32_SFLOAT;
          attribute.offset = 0U;
          VkVertexInputBindingDescription& binding = bindings[kZeroBinding];
          binding.binding = kZeroBinding;
          binding.stride = 0U;
          binding.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;
        }
        job->attributes.push_back(attribute);
      }
    }
    for (const auto& [slot, binding] : bindings) {
      job->bindings.push_back(binding);
    }

    VkPipelineShaderStageCreateInfo(&stages)[4] = job->stages;
    stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = ModuleFor(*pass.vertexShader, nullptr);
    stages[0].pName = pass.vertexShader->entryName.c_str(); // DXC keeps the HLSL entry name
    std::uint32_t stageCount = 1U;
    // Added in our engine implementation: a tessellated pass's control points go
    // through its hull and domain shaders (one struct on both sides, so their
    // locations agree as DXC assigns them), and its pixel shader reads what the
    // domain shader writes.
    const bool tessellated = pass.hullShader != nullptr;
    if (tessellated) {
      stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
      stages[1].stage = VK_SHADER_STAGE_TESSELLATION_CONTROL_BIT;
      stages[1].module = ModuleFor(*pass.hullShader, nullptr);
      stages[1].pName = pass.hullShader->entryName.c_str();
      stages[2].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
      stages[2].stage = VK_SHADER_STAGE_TESSELLATION_EVALUATION_BIT;
      stages[2].module = ModuleFor(*pass.domainShader, nullptr);
      stages[2].pName = pass.domainShader->entryName.c_str();
      stageCount = 3U;
    }
    if (pass.pixelShader != nullptr) {
      VkPipelineShaderStageCreateInfo& pixel = stages[stageCount];
      pixel.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
      pixel.stage = VK_SHADER_STAGE_FRAGMENT_BIT;
      pixel.module = ModuleFor(*pass.pixelShader, tessellated ? pass.domainShader : pass.vertexShader);
      pixel.pName = pass.pixelShader->entryName.c_str();
      ++stageCount;
    }
    // The shader modules are the device's and outlive the job: teardown collects pending ones first. Each stage keeps
    // its entry point's name, as an effect can be rebuilt meanwhile.
    for (std::uint32_t stage = 0U; stage < stageCount; ++stage) {
      job->names[stage] = stages[stage].pName;
      stages[stage].pName = job->names[stage].c_str();
    }
    job->tessellation.sType = VK_STRUCTURE_TYPE_PIPELINE_TESSELLATION_STATE_CREATE_INFO;
    job->tessellation.patchControlPoints = 3U;

    VkPipelineVertexInputStateCreateInfo& vertexInput = job->vertexInput;
    vertexInput.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    vertexInput.vertexBindingDescriptionCount = static_cast<std::uint32_t>(job->bindings.size());
    vertexInput.pVertexBindingDescriptions = job->bindings.data();
    vertexInput.vertexAttributeDescriptionCount = static_cast<std::uint32_t>(job->attributes.size());
    vertexInput.pVertexAttributeDescriptions = job->attributes.data();
    job->inputAssembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
    job->inputAssembly.topology = inputs.topology;
    job->viewport.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
    job->viewport.viewportCount = 1U;
    job->viewport.scissorCount = 1U;
    const effects::RasterizerDesc& rasterizer = inputs.rasterizer;
    VkPipelineRasterizationStateCreateInfo& raster = job->raster;
    raster.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    raster.depthClampEnable = VK_FALSE; // D3D9 clips to the near and far planes (see DeviceD3D12)
    raster.polygonMode =
      (rasterizer.fillMode == 2U && mWireframeSupported) ? VK_POLYGON_MODE_LINE : VK_POLYGON_MODE_FILL;
    raster.cullMode = (rasterizer.cullMode == 2U) ? VK_CULL_MODE_FRONT_BIT
      : (rasterizer.cullMode == 3U)               ? VK_CULL_MODE_BACK_BIT
                                                  : VK_CULL_MODE_NONE;
    // -fvk-invert-y keeps D3D's screen positions, so D3D's winding carries over.
    raster.frontFace = rasterizer.frontCounterClockwise ? VK_FRONT_FACE_COUNTER_CLOCKWISE : VK_FRONT_FACE_CLOCKWISE;
    raster.depthBiasEnable =
      (rasterizer.depthBias != 0 || rasterizer.slopeScaledDepthBias != 0.0f) ? VK_TRUE : VK_FALSE;
    raster.depthBiasConstantFactor = static_cast<float>(rasterizer.depthBias);
    raster.depthBiasClamp = vulkan::PipelineDepthBiasClamp(mDepthBiasClamp, rasterizer.depthBiasClamp);
    raster.depthBiasSlopeFactor = rasterizer.slopeScaledDepthBias;
    raster.lineWidth = 1.0f;
    const effects::BlendDesc& blend = inputs.blend;
    VkPipelineMultisampleStateCreateInfo& multisample = job->multisample;
    multisample.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    multisample.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    job->sampleMask = inputs.sampleMask;
    multisample.pSampleMask = &job->sampleMask;
    multisample.alphaToCoverageEnable = blend.alphaToCoverage ? VK_TRUE : VK_FALSE;
    const effects::DepthStencilDesc& depth = inputs.depth;
    const VkFormat depthFormat = inputs.depthFormat;
    VkPipelineDepthStencilStateCreateInfo& depthStencil = job->depthStencil;
    depthStencil.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    if (depthFormat != VK_FORMAT_UNDEFINED) {
      depthStencil.depthTestEnable = depth.depthEnable ? VK_TRUE : VK_FALSE;
      depthStencil.depthWriteEnable = (depth.depthEnable && depth.depthWrite) ? VK_TRUE : VK_FALSE;
      depthStencil.depthCompareOp = CompareOp(depth.depthFunc);
      depthStencil.stencilTestEnable = (depth.stencilEnable && vulkan::HasStencil(depthFormat)) ? VK_TRUE : VK_FALSE;
      const auto face = [&](const effects::StencilFaceDesc& source) {
        VkStencilOpState state{};
        state.failOp = StencilOp(source.failOp);
        state.passOp = StencilOp(source.passOp);
        state.depthFailOp = StencilOp(source.depthFailOp);
        state.compareOp = CompareOp(source.func);
        state.compareMask = depth.stencilReadMask;
        state.writeMask = depth.stencilWriteMask;
        return state;
      };
      depthStencil.front = face(depth.front);
      depthStencil.back = face(depth.back);
    }
    VkPipelineColorBlendAttachmentState& attachment = job->attachment;
    attachment.blendEnable = blend.enable ? VK_TRUE : VK_FALSE;
    attachment.srcColorBlendFactor = BlendFactor(blend.srcBlend);
    attachment.dstColorBlendFactor = BlendFactor(blend.destBlend);
    attachment.colorBlendOp = BlendOp(blend.blendOp);
    attachment.srcAlphaBlendFactor = BlendFactor(blend.srcBlendAlpha);
    attachment.dstAlphaBlendFactor = BlendFactor(blend.destBlendAlpha);
    attachment.alphaBlendOp = BlendOp(blend.blendOpAlpha);
    attachment.colorWriteMask = blend.writeMask;
    VkPipelineColorBlendStateCreateInfo& colorBlend = job->colorBlend;
    colorBlend.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    colorBlend.attachmentCount = (inputs.colorFormat != VK_FORMAT_UNDEFINED) ? 1U : 0U;
    colorBlend.pAttachments = &attachment;
    job->dynamicStates[0] = VK_DYNAMIC_STATE_VIEWPORT;
    job->dynamicStates[1] = VK_DYNAMIC_STATE_SCISSOR;
    job->dynamicStates[2] = VK_DYNAMIC_STATE_BLEND_CONSTANTS;
    job->dynamicStates[3] = VK_DYNAMIC_STATE_STENCIL_REFERENCE;
    job->dynamic.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
    job->dynamic.dynamicStateCount = 4U;
    job->dynamic.pDynamicStates = job->dynamicStates;
    job->colorFormat = inputs.colorFormat;
    VkPipelineRenderingCreateInfo& rendering = job->rendering;
    rendering.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
    rendering.colorAttachmentCount = (inputs.colorFormat != VK_FORMAT_UNDEFINED) ? 1U : 0U;
    rendering.pColorAttachmentFormats = &job->colorFormat;
    rendering.depthAttachmentFormat = depthFormat;
    rendering.stencilAttachmentFormat = vulkan::HasStencil(depthFormat) ? depthFormat : VK_FORMAT_UNDEFINED;

    VkGraphicsPipelineCreateInfo& info = job->info;
    info.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
    info.pNext = &rendering;
    info.stageCount = stageCount;
    info.pStages = stages;
    info.pVertexInputState = &vertexInput;
    info.pInputAssemblyState = &job->inputAssembly;
    info.pTessellationState = tessellated ? &job->tessellation : nullptr;
    info.pViewportState = &job->viewport;
    info.pRasterizationState = &raster;
    info.pMultisampleState = &multisample;
    info.pDepthStencilState = &depthStencil;
    info.pColorBlendState = &colorBlend;
    info.pDynamicState = &job->dynamic;
    info.layout = inputs.layout;
    return job;
  }

  std::future<VkPipeline> DeviceVulkan::BuildInBackground(
    std::shared_ptr<PipelineJob> job
  )
  {
    return std::async(std::launch::async, [job = std::move(job), device = mDevice, cache = mPipelineCache, this] {
      std::unique_lock<std::mutex> alone(mOneBuild, std::defer_lock);
      if (kOnePipelineAtATime) {
        alone.lock();
      }
      return job->Build(device, cache, mBuildWatch, mSlowestBuildMs);
    });
  }

  ListedPipeline DeviceVulkan::DescribePipeline(
    const PipelineInputs& inputs,
    const BoundPass& pass
  ) const
  {
    const VkFormat backBufferFormat = mSwapChains.empty() ? VK_FORMAT_UNDEFINED : mSwapChains.front().format;
    ListedPipeline listed;
    listed.effect = ListedEffectName(pass.program->Name());
    const effects::CompiledEntry* const shaders[4] = {
      pass.vertexShader, pass.pixelShader, pass.hullShader, pass.domainShader
    };
    for (std::size_t stage = 0U; stage < std::size(shaders); ++stage) {
      if (shaders[stage] != nullptr) {
        listed.shaders[stage] = pass.program->EntryCall(shaders[stage]->entryName);
      }
    }
    PipelineInputs anyDevice = inputs;
    if (anyDevice.colorFormat == backBufferFormat && backBufferFormat != VK_FORMAT_UNDEFINED) {
      anyDevice.colorFormat = kOwnFormat;
    }
    if (anyDevice.depthFormat == mDepthStencilFormat) {
      anyDevice.depthFormat = kOwnFormat;
    }
    VisitPipelineNumbers(anyDevice, [&]<class Number>(const Number& number) {
      if constexpr (std::is_same_v<Number, float>) {
        listed.state.push_back(std::bit_cast<std::uint32_t>(number));
      } else {
        listed.state.push_back(static_cast<std::uint32_t>(number));
      }
    });
    return listed;
  }

  void DeviceVulkan::WatchPipelineBuilds()
  {
    constexpr std::chrono::milliseconds kEvery{250};
    const auto now = std::chrono::steady_clock::now();
    if (!kOnePipelineAtATime || now - mBuildsWatched < kEvery) {
      return;
    }
    mBuildsWatched = now;
    const std::size_t memory = ProcessMemory();
    if (const std::string line = mBuildWatch.Look(memory); !line.empty()) {
      scfa::Warnf(
        "Vulkan: the driver takes too much memory to build the pipeline %s: the game has %zu MB now",
        line.c_str(),
        memory >> 20U
      );
    }
  }

  bool DeviceVulkan::CanDrawTo(
    const VkFormat format,
    const VkFormatFeatureFlags feature
  ) const
  {
    VkFormatProperties properties{};
    Vk().vkGetPhysicalDeviceFormatProperties(mPhysical, format, &properties);
    return format == VK_FORMAT_UNDEFINED || (properties.optimalTilingFeatures & feature) != 0U;
  }

  void DeviceVulkan::BuildListedPipelines()
  {
    const VkFormat backBufferFormat = mSwapChains.empty() ? VK_FORMAT_UNDEFINED : mSwapChains.front().format;
    if (
      const std::int32_t fidelity = (gPipelineListFidelity != nullptr) ? *gPipelineListFidelity : -1;
      fidelity != mListFidelity
    ) {
      mListFidelity = fidelity;
      mPipelineList.TakeBack();
    }
    if (
      !gPipelineList || backBufferFormat == VK_FORMAT_UNDEFINED ||
      (mPipelineList.Next() == nullptr && mListedPipelines.empty())
    ) {
      return;
    }
    CollectFinishedPipelines(mListedPipelines, mPipelines);
    if (kOnePipelineAtATime) {
      CollectFinishedPipelines(mPendingPipelines, mPipelines);
      if (!mPendingPipelines.empty()) {
        return; // a draw's first
      }
    }
    // The game keeps a processor for itself and one for its sound and the system. Where one builds at a time, a second
    // waits its turn, so that the driver always has one, and no more: what a draw needs would wait behind them all.
    static const std::size_t atOnce =
      kOnePipelineAtATime ? 2U : std::clamp(std::thread::hardware_concurrency(), 4U, 10U) - 2U;
    constexpr int kLooksPerFrame = 16; // past the ones whose shaders aren't there yet, or of another fidelity
    for (int look = 0; look < kLooksPerFrame && mListedPipelines.size() < atOnce; ++look) {
      const ListedPipeline* const listed = mPipelineList.Next();
      if (listed == nullptr) {
        break;
      }
      const auto named = mListPrograms.find(listed->effect);
      const std::shared_ptr<effects::EffectProgram> program =
        (named != mListPrograms.end()) ? named->second.lock() : nullptr;
      if (program == nullptr) {
        mPipelineList.Drop(); // an effect this game doesn't have
        continue;
      }
      BoundPass pass;
      pass.program = program.get();
      const effects::CompiledEntry** const shaders[4] = {
        &pass.vertexShader, &pass.pixelShader, &pass.hullShader, &pass.domainShader
      };
      if (
        mListFidelity >= 0 && listed->shaders[2].empty() && !listed->shaders[1].empty() &&
        !program->DrawsAtFidelity(
          program->FindEntry(effects::ShaderStage::Vertex, listed->shaders[0]),
          program->FindEntry(effects::ShaderStage::Pixel, listed->shaders[1]),
          mListFidelity
        )
      ) {
        mPipelineList.SetAside();
        continue;
      }
      bool possible = !listed->shaders[0].empty() && (listed->shaders[2].empty() || mTessellationSupported);
      bool prepared = true;
      for (std::size_t stage = 0U; stage < std::size(shaders) && possible; ++stage) {
        if (listed->shaders[stage].empty()) {
          continue;
        }
        const std::int32_t entry = program->FindEntry(kListStages[stage], listed->shaders[stage]);
        *shaders[stage] = (entry >= 0) ? program->PreparedShader(static_cast<std::uint32_t>(entry)) : nullptr;
        possible = entry >= 0 && (*shaders[stage] == nullptr || (*shaders[stage])->succeeded);
        prepared = prepared && *shaders[stage] != nullptr;
        if (possible && *shaders[stage] == nullptr && effects::gBackgroundShaders) {
          effects::EffectProgram::PrepareSoon(program, static_cast<std::uint32_t>(entry));
        }
      }
      if (possible && !prepared) {
        mPipelineList.Postpone();
        continue;
      }
      PipelineInputs inputs;
      std::memset(static_cast<void*>(&inputs), 0, sizeof(inputs));
      std::size_t numbers = 0U;
      VisitPipelineNumbers(inputs, [&]<class Number>(Number& number) {
        const std::uint32_t value = (numbers < listed->state.size()) ? listed->state[numbers] : 0U;
        ++numbers;
        if constexpr (std::is_same_v<Number, float>) {
          number = std::bit_cast<float>(value);
        } else {
          number = static_cast<Number>(value);
        }
      });
      possible = possible && numbers == listed->state.size();
      mPipelineList.Drop();
      if (inputs.colorFormat == kOwnFormat) {
        inputs.colorFormat = backBufferFormat;
      }
      if (inputs.depthFormat == kOwnFormat) {
        inputs.depthFormat = mDepthStencilFormat;
      }
      if (
        !possible || !CanDrawTo(inputs.colorFormat, VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT) ||
        !CanDrawTo(inputs.depthFormat, VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT)
      ) {
        continue;
      }
      inputs.vertexKey = pass.vertexShader->key;
      inputs.pixelKey = (pass.pixelShader != nullptr) ? pass.pixelShader->key : 0ULL;
      inputs.hullKey = (pass.hullShader != nullptr) ? pass.hullShader->key : 0ULL;
      inputs.domainKey = (pass.domainShader != nullptr) ? pass.domainShader->key : 0ULL;
      inputs.layout = EffectPipelineLayout();
      std::string key = PipelineKey(inputs);
      if (mPipelines.contains(key) || mPendingPipelines.contains(key) || mListedPipelines.contains(key)) {
        continue;
      }
      if (mListedBuilds++ == 0U) {
        mListStarted = std::chrono::steady_clock::now();
      }
      mListedPipelines.emplace(std::move(key), BuildInBackground(MakePipelineJob(inputs, pass)));
    }
    if (mPipelineList.Next() == nullptr && mListedPipelines.empty() && mListedBuilds != 0U) {
      scfa::Logf(
        "Vulkan: %u listed pipelines built in the background in %.1f s, the slowest in %u ms",
        mListedBuilds,
        std::chrono::duration<double>(std::chrono::steady_clock::now() - mListStarted).count(),
        mSlowestBuildMs.load(std::memory_order_relaxed)
      );
      mListedBuilds = 0U;
    }
  }

  void DeviceVulkan::CollectPendingPipelines() noexcept
  {
    for (auto* const builds : {&mPendingPipelines, &mListedPipelines}) {
      for (auto& [key, pending] : *builds) {
        if (pending.valid()) {
          mPipelines.emplace(key, TakeBuiltPipeline(pending));
        }
      }
      builds->clear();
    }
  }

  bool DeviceVulkan::PrepareDraw(
    const std::uint32_t topologyToken,
    const bool indexed
  )
  {
    if (topologyToken == 0U || topologyToken >= std::size(kTopologyByToken)) {
      ThrowError("DeviceVulkan.cpp", __LINE__, "topology not valid");
    }
    if (!mPass.valid) {
      ++mSkippedDraws;
      return false;
    }
    // A back buffer whose head has no image shows nothing: its draws are left out, as a lost Direct3D 9 device's
    // draws do nothing, and make no pipeline without a colour attachment for the frame alone.
    if (TargetIsImagelessBackBuffer()) {
      return false;
    }
    VkPrimitiveTopology topology = kTopologyByToken[topologyToken];
    if (mPass.hullShader != nullptr) {
      // A tessellated pass draws each triangle of a list as one 3-point patch.
      if (topology != VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST) {
        ++mSkippedDraws;
        return false;
      }
      topology = VK_PRIMITIVE_TOPOLOGY_PATCH_LIST;
    }

    // Buffers first (uploads), then image layouts, then the rendering scope.
    VkBuffer vertexBuffers[16]{};
    VkDeviceSize vertexOffsets[16]{};
    std::uint32_t slotCount = 0U;
    const std::span<const D3D11_INPUT_ELEMENT_DESC> elements = (mBoundFormat < d3d11::kVertexFormatCount)
      ? d3d11::VertexLayoutElements(mBoundFormat)
      : std::span<const D3D11_INPUT_ELEMENT_DESC>{};
    std::uint32_t instanceSlots = 0U;
    for (const D3D11_INPUT_ELEMENT_DESC& element : elements) {
      slotCount = std::max<std::uint32_t>(slotCount, element.InputSlot + 1U);
      if (element.InputSlotClass == D3D11_INPUT_PER_INSTANCE_DATA) {
        instanceSlots |= 1U << element.InputSlot;
      }
    }
    // The instances the per-instance streams hold from their bound offset.
    // Direct3D 12 binds each stream with its exact size and reads zeros past
    // it; here a stream runs on to the end of its buffer (an upload page for a
    // dynamic one), so an instance count larger than the data - the vision
    // pass replays the total circle count for every ring batch - would read
    // whatever follows and draw it. Those instances are not drawn instead.
    mDrawInstanceLimit = ~0U;
    for (std::uint32_t slot = 0U; slot < slotCount; ++slot) {
      const StreamBinding& stream = mStreams[slot];
      if ((instanceSlots & (1U << slot)) == 0U || stream.buffer == nullptr || stream.stride == 0U) {
        continue;
      }
      const std::uint32_t width = static_cast<VertexBufferVulkan*>(stream.buffer.get())->Storage().ByteWidth();
      mDrawInstanceLimit =
        std::min(mDrawInstanceLimit, (width > stream.offset) ? (width - stream.offset) / stream.stride : 0U);
    }
    for (std::uint32_t slot = 0U; slot < 16U; ++slot) {
      vertexBuffers[slot] = mZeroBuffer.buffer;
    }
    for (std::uint32_t slot = 0U; slot < slotCount; ++slot) {
      StreamBinding& stream = mStreams[slot];
      if (stream.buffer == nullptr) {
        continue;
      }
      VkBuffer buffer = VK_NULL_HANDLE;
      VkDeviceSize offset = 0U;
      static_cast<VertexBufferVulkan*>(stream.buffer.get())->Storage().PrepareForDraw(*this, buffer, offset);
      vertexBuffers[slot] = buffer;
      vertexOffsets[slot] = offset + stream.offset;
    }
    VkBuffer indexBuffer = VK_NULL_HANDLE;
    VkDeviceSize indexOffset = 0U;
    if (indexed) {
      static_cast<IndexBufferVulkan*>(mIndexBuffer.get())->Storage().PrepareForDraw(*this, indexBuffer, indexOffset);
    }
    if (mPass.sampled != nullptr) {
      TransitionSampled(*mPass.sampled);
    }
    mPipelineDeferred = false;
    const VkPipeline pipeline = PipelineFor(mPass, topology);
    if (pipeline == VK_NULL_HANDLE) {
      // Waiting for a worker's pipeline (ren_AsyncPipelines) is expected, not the broken pass the warning reports.
      ++(mPipelineDeferred ? gDeferredDraws : mSkippedDraws);
      if (mPipelineDeferred) {
        SCFA_PROFILE_COUNT("pipelines.waitingdraws", 1);
      }
      return false;
    }
    BeginRendering(mCurrent.depthStencil.Writes());

    Vk().vkCmdBindPipeline(mCommands, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
    Vk().vkCmdBindDescriptorSets(
      mCommands, VK_PIPELINE_BIND_POINT_GRAPHICS, EffectPipelineLayout(), 0U, 1U, &mPass.textures, 0U, nullptr
    );
    if (mRaySet != VK_NULL_HANDLE) {
      Vk().vkCmdBindDescriptorSets(
        mCommands, VK_PIPELINE_BIND_POINT_GRAPHICS, EffectPipelineLayout(), 2U, 1U, &mRaySet, 0U, nullptr
      );
      if (mRayRecordsChunk != nullptr) {
        mRayRecordsChunk->serial = RecordingSerial();
      }
    }
    if (mPass.constants != VK_NULL_HANDLE) {
      BindConstantSet(mPass.constants, mPass.constantsOffset);
    }
    Vk().vkCmdBindVertexBuffers(mCommands, 0U, 16U, vertexBuffers, vertexOffsets);
    if (indexed) {
      Vk().vkCmdBindIndexBuffer(
        mCommands, indexBuffer, indexOffset, static_cast<IndexBufferVulkan*>(mIndexBuffer.get())->IndexType()
      );
    }
    VkViewport viewport{
      static_cast<float>(mViewport.X),
      static_cast<float>(mViewport.Y),
      static_cast<float>(mViewport.Width),
      static_cast<float>(mViewport.Height),
      mViewport.MinZ,
      mViewport.MaxZ,
    };
    if (viewport.width <= 0.0f || viewport.height <= 0.0f) {
      viewport.width = static_cast<float>(mRenderingWidth);
      viewport.height = static_cast<float>(mRenderingHeight);
    }
    // Shifted by half a pixel: Direct3D 9's pixel centres (Direct3D9PixelCentreShift).
    viewport.x += backend::Direct3D9PixelCentreShift();
    viewport.y += backend::Direct3D9PixelCentreShift();
    Vk().vkCmdSetViewport(mCommands, 0U, 1U, &viewport);
    const std::int32_t right = std::min<std::int32_t>(
      static_cast<std::int32_t>(mViewport.X + mViewport.Width), static_cast<std::int32_t>(mRenderingWidth)
    );
    const std::int32_t bottom = std::min<std::int32_t>(
      static_cast<std::int32_t>(mViewport.Y + mViewport.Height), static_cast<std::int32_t>(mRenderingHeight)
    );
    VkRect2D scissor{};
    scissor.offset = {static_cast<std::int32_t>(mViewport.X), static_cast<std::int32_t>(mViewport.Y)};
    scissor.extent = {
      static_cast<std::uint32_t>(std::max(right - scissor.offset.x, 0)),
      static_cast<std::uint32_t>(std::max(bottom - scissor.offset.y, 0)),
    };
    Vk().vkCmdSetScissor(mCommands, 0U, 1U, &scissor);
    Vk().vkCmdSetBlendConstants(mCommands, mPass.state.blendFactor);
    Vk().vkCmdSetStencilReference(mCommands, VK_STENCIL_FACE_FRONT_AND_BACK, mPass.state.stencilRef);
    return true;
  }

  void DeviceVulkan::DrawIndexedPrimitive(
    const DrawIndexedContext* const context
  )
  {
    const std::lock_guard<std::recursive_mutex> lock(mMutex);
    if (mIndexBuffer == nullptr) {
      return;
    }
    mPreparingDraw = true;
    const bool ready = PrepareDraw(static_cast<std::uint32_t>(context->topology_), true);
    mPreparingDraw = false;
    const std::uint32_t instances = std::min(InstanceCount(mStreamFrequencies[0]), mDrawInstanceLimit);
    if (!ready || instances == 0U) {
      return;
    }
    Vk().vkCmdDrawIndexed(
      mCommands, context->indexCount_, instances, context->startIndex_, context->baseVertexIndex_, 0U
    );
    RecordDraw(context->GetPrimitiveCount(), context->vertexCount_);
  }

  void DeviceVulkan::DrawPrimitive(
    const DrawContext* const context
  )
  {
    const std::lock_guard<std::recursive_mutex> lock(mMutex);
    mPreparingDraw = true;
    const bool ready = PrepareDraw(static_cast<std::uint32_t>(context->topology_), false);
    mPreparingDraw = false;
    const std::uint32_t instances = std::min(InstanceCount(mStreamFrequencies[0]), mDrawInstanceLimit);
    if (!ready || instances == 0U) {
      return;
    }
    Vk().vkCmdDraw(mCommands, context->vertexCount_, instances, context->startVertex_, 0U);
    RecordDraw(context->GetPrimitiveCount(), context->vertexCount_);
  }

  bool DeviceVulkan::SupportsVertexTextureFormat(
    const std::uint32_t textureFormat
  )
  {
    const vulkan::TextureFormat format = vulkan::ToVulkanTexture(dxgi::TextureFormatToDxgi(textureFormat));
    if (mPhysical == VK_NULL_HANDLE || format.format == VK_FORMAT_UNDEFINED) {
      return false;
    }
    VkFormatProperties properties{};
    Vk().vkGetPhysicalDeviceFormatProperties(mPhysical, format.format, &properties);
    return (properties.optimalTilingFeatures & VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT) != 0U;
  }
} // namespace scfa::gal
