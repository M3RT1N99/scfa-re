// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
#pragma once

// Added in our engine implementation (see scfa/gal/PipelineDiskCache.h).

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "platform/PlatformDefines.h"
#include "scfa/gal/backends/vulkan/PipelineCacheSchedule.h"
#include "scfa/gal/backends/vulkan/VulkanLoader.h"

namespace scfa::gal::vulkan
{
  /**
   * The Vulkan side of `gPipelineDiskCache`: the device's VkPipelineCache starts from one file in the shader cache
   * directory, so the next session's pipelines come from it instead of the driver building each one again. The file
   * is written as `PipelineCacheSchedule` says (from `OnFrame`, on a background thread): once the cache stops growing,
   * while it grows every `kLongestUnsaved`, and when the device closes. A file from another device or driver, or a
   * damaged one, is left out before the driver sees it.
   */
  class PipelineCacheFile
  {
  public:
    /** The saved data for the device `properties` describes, or nothing (another device, the cache off, no file). */
    [[nodiscard]] std::vector<std::uint8_t>
    Open(const VkPhysicalDeviceProperties& properties, const std::string& directory);

    /** Once a frame: writes the cache when `mSchedule` says it is due. */
    void OnFrame(VkDevice device, VkPipelineCache cache);

    /** Writes the cache if it changed, before the device destroys it. */
    void Close(VkDevice device, VkPipelineCache cache) noexcept;

  private:
    static constexpr std::chrono::seconds kCheckEvery{2};
    /**
     * A phone's driver builds the pipeline list (ren_PipelineList) for a minute or more without a pause, and the app
     * may end at any time meanwhile: by Android, or in the driver. What it has built by then would be built anew.
     */
    static constexpr std::chrono::seconds kLongestUnsaved{SCFA_PLATFORM_ANDROID ? 5 : 60};

    void Save(VkDevice device, VkPipelineCache cache, bool inBackground) noexcept;

    std::string mPath; // empty: the cache isn't kept on disk
    std::chrono::steady_clock::time_point mLastCheck{};
    PipelineCacheSchedule mSchedule{kLongestUnsaved};
  };
} // namespace scfa::gal::vulkan
