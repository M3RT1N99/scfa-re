// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
// Added in our engine implementation: when PipelineCacheFile writes the Vulkan pipeline cache, apart from the Vulkan
// calls that measure and copy it, so that tests/vulkan/PipelineCacheScheduleTests.cpp checks it without a device.
#pragma once

#include <chrono>
#include <cstddef>

namespace scfa::gal::vulkan
{
  /**
   * The cache's file is written once the cache stopped growing for `kQuiet`, and while it grows every `longestUnsaved`,
   * so that an app that ends without closing the device keeps what the driver built until then.
   */
  class PipelineCacheSchedule
  {
  public:
    using Clock = std::chrono::steady_clock;

    static constexpr std::chrono::seconds kQuiet{5};

    explicit PipelineCacheSchedule(
      const Clock::duration longestUnsaved
    ) noexcept
      : mLongestUnsaved(longestUnsaved)
    {}

    /** A device starts: its file has `size` bytes of the cache (0: none) as of `now`. */
    void Start(
      const std::size_t size,
      const Clock::time_point now
    ) noexcept
    {
      mSavedSize = size;
      mLastSize = size;
      mLastGrowth = now;
      mLastSaved = now;
    }

    /** The cache measured `size` bytes at `now`: true when the file is to be written now. */
    [[nodiscard]] bool Due(
      const std::size_t size,
      const Clock::time_point now
    ) noexcept
    {
      if (size != mLastSize) {
        mLastSize = size;
        mLastGrowth = now;
      }
      if (size == mSavedSize) {
        mLastSaved = now;
        return false;
      }
      if (now - mLastGrowth >= kQuiet || now - mLastSaved >= mLongestUnsaved) {
        mLastSaved = now; // while the cache grows, the next write waits `mLongestUnsaved` from here
        return true;
      }
      return false;
    }

    /** The file is being written with the cache's `size` bytes. */
    void Saved(
      const std::size_t size
    ) noexcept
    {
      mSavedSize = size;
      mLastSize = size;
    }

    [[nodiscard]] std::size_t SavedSize() const noexcept
    {
      return mSavedSize;
    }

  private:
    Clock::duration mLongestUnsaved;
    std::size_t mSavedSize = 0U;
    std::size_t mLastSize = 0U;
    Clock::time_point mLastGrowth{};
    Clock::time_point mLastSaved{}; // when the file last had all of the cache, or a write of it began
  };
} // namespace scfa::gal::vulkan
