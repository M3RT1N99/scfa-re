// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
// Added in our engine implementation: see VulkanLoader.h.

#include "VulkanLoader.h"

#include "Vulkan11.h"

#if SCFA_PLATFORM_MACOS // MoltenVK's path beside the executable
#include <filesystem>

#include "platform/posix/SystemPosix.h"
#endif

namespace scfa::gal::vulkan
{
  Functions& Vk()
  {
    static Functions functions;
    return functions;
  }

  bool Functions::LoadGlobal()
  {
    if (module != nullptr) {
      return true;
    }
#if SCFA_PLATFORM_WINDOWS
    module = ::LoadLibraryA("vulkan-1.dll");
#elif SCFA_PLATFORM_MACOS   // MoltenVK, Vulkan over Metal: macOS has no system Vulkan
    // The macOS client (issue #263): MoltenVK beside the executable is the whole Vulkan API, with no
    // loader in between; a system loader (the Vulkan SDK's or Homebrew's) when it isn't there.
    // LoadLibraryA is dlopen here.
    const std::filesystem::path beside = std::filesystem::path(platform::posix::ExecutablePath()).parent_path();
    module = ::LoadLibraryA((beside / "libMoltenVK.dylib").c_str());
    if (module == nullptr) {
      module = ::LoadLibraryA("libvulkan.1.dylib");
    }
#elif SCFA_PLATFORM_ANDROID // the system's loader, whose name has no version there
    module = ::LoadLibraryA("libvulkan.so");
#else
    // The Linux client (issue #255): the Vulkan loader's soname; LoadLibraryA is dlopen there.
    module = ::LoadLibraryA("libvulkan.so.1");
#endif
    if (module == nullptr) {
      return false;
    }
    vkGetInstanceProcAddr =
      reinterpret_cast<PFN_vkGetInstanceProcAddr>(::GetProcAddress(module, "vkGetInstanceProcAddr"));
    if (vkGetInstanceProcAddr == nullptr) {
      Unload();
      return false;
    }
#define SCFA_VK_LOAD_GLOBAL(name) name = reinterpret_cast<PFN_##name>(vkGetInstanceProcAddr(nullptr, #name));
    SCFA_VK_GLOBAL_FUNCTIONS(SCFA_VK_LOAD_GLOBAL)
#undef SCFA_VK_LOAD_GLOBAL
    return vkCreateInstance != nullptr && vkEnumerateInstanceExtensionProperties != nullptr;
  }

  bool Functions::LoadInstance(
    const VkInstance instance
  )
  {
    bool complete = true;
#define SCFA_VK_LOAD_INSTANCE(name)                                                                                    \
  name = reinterpret_cast<PFN_##name>(vkGetInstanceProcAddr(instance, #name));                                         \
  complete = complete && (name != nullptr);
    SCFA_VK_INSTANCE_FUNCTIONS(SCFA_VK_LOAD_INSTANCE)
#undef SCFA_VK_LOAD_INSTANCE
#define SCFA_VK_LOAD_OPTIONAL(name) name = reinterpret_cast<PFN_##name>(vkGetInstanceProcAddr(instance, #name));
    SCFA_VK_DEBUG_FUNCTIONS(SCFA_VK_LOAD_OPTIONAL)
#undef SCFA_VK_LOAD_OPTIONAL
    return complete;
  }

  bool Functions::LoadDevice(
    const VkDevice device,
    const std::uint32_t version
  )
  {
    bool complete = true;
#define SCFA_VK_LOAD_DEVICE(name)                                                                                      \
  name = reinterpret_cast<PFN_##name>(vkGetDeviceProcAddr(device, #name));                                             \
  complete = complete && (name != nullptr);
#define SCFA_VK_LOAD_KHR(name)                                                                                         \
  name = reinterpret_cast<PFN_##name>(vkGetDeviceProcAddr(device, #name "KHR"));                                       \
  complete = complete && (name != nullptr);
    SCFA_VK_DEVICE_FUNCTIONS(SCFA_VK_LOAD_DEVICE)
    if (version >= VK_API_VERSION_1_2) {
      SCFA_VK_TIMELINE_FUNCTIONS(SCFA_VK_LOAD_DEVICE)
    } else {
      SCFA_VK_TIMELINE_FUNCTIONS(SCFA_VK_LOAD_KHR)
    }
    if (version >= VK_API_VERSION_1_3) {
      SCFA_VK_13_FUNCTIONS(SCFA_VK_LOAD_DEVICE)
    } else {
      SCFA_VK_BEFORE_13_FUNCTIONS(SCFA_VK_LOAD_DEVICE)
      StandInForVulkan13(*this, device);
    }
#undef SCFA_VK_LOAD_KHR
#undef SCFA_VK_LOAD_DEVICE
    return complete;
  }

  bool Functions::LoadRay(
    const VkDevice device
  )
  {
    bool complete = true;
#define SCFA_VK_LOAD_RAY(name)                                                                                         \
  name = reinterpret_cast<PFN_##name>(vkGetDeviceProcAddr(device, #name));                                             \
  complete = complete && (name != nullptr);
    SCFA_VK_RAY_FUNCTIONS(SCFA_VK_LOAD_RAY)
#undef SCFA_VK_LOAD_RAY
    return complete;
  }

  void Functions::Unload() noexcept
  {
    if (module != nullptr) {
      ::FreeLibrary(module);
    }
    *this = Functions{};
  }
} // namespace scfa::gal::vulkan
