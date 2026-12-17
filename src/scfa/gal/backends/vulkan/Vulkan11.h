// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
#pragma once

// Added in our engine implementation.
//
// What the Vulkan gal backend calls of Vulkan 1.3, made of Vulkan 1.1's functions for a device that has no more: the
// GPUs of many phones and tablets, as a Mali-G77 with the drivers of 2021 to 2025. The backend is written for 1.3
// alone. On an older device Functions::LoadDevice puts these functions in its table: a render pass and a framebuffer
// stand in for dynamic rendering, Vulkan 1.0's barriers, submissions and timestamps for synchronization2's.
//
// They do what the backend asks for, not all of Vulkan 1.3: one colour attachment, loaded and stored as the depth
// attachment is, both in their attachment layouts (DeviceVulkan::BeginRendering), and timestamps after all commands.
//
// Two more things the backend needs have no stand-in. Both are extensions older than Vulkan 1.3, which a driver has or
// hasn't: timeline semaphores and scalar block layout.

#include <cstdint>

#include <vulkan/vulkan_core.h>

namespace scfa::gal::vulkan
{
  struct Functions;

  /** The oldest Vulkan the backend runs on. */
  inline constexpr std::uint32_t kOldestVulkan = VK_API_VERSION_1_1;

  /** Puts this file's functions in `functions`, whose Vulkan 1.1 ones are loaded from `device`. */
  void StandInForVulkan13(Functions& functions, VkDevice device);
} // namespace scfa::gal::vulkan
