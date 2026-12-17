// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
// Added in our engine implementation: when the Vulkan pipeline cache's file is written
// (src/scfa/gal/backends/vulkan/PipelineCacheSchedule.h), played as PipelineCacheFile::OnFrame measures the cache every
// two seconds, without a device.
#include "scfa/gal/backends/vulkan/PipelineCacheSchedule.h"

#include <chrono>
#include <cstddef>
#include <vector>

#include <gtest/gtest.h>

namespace
{
  using scfa::gal::vulkan::PipelineCacheSchedule;
  using Clock = PipelineCacheSchedule::Clock;
  using std::chrono::seconds;

  constexpr seconds kCheckEvery{2};

  [[nodiscard]] Clock::time_point At(
    const seconds since
  )
  {
    return Clock::time_point{} + std::chrono::hours(1) + since;
  }

  /**
   * The seconds at which the file is written while the cache measures `sizes`, one each check after `from`; a write
   * takes the cache's size at once, as PipelineCacheFile::Save does.
   */
  [[nodiscard]] std::vector<long long> Writes(
    PipelineCacheSchedule& schedule,
    const std::vector<std::size_t>& sizes,
    const seconds from = seconds(0)
  )
  {
    std::vector<long long> writes;
    for (std::size_t check = 0U; check < sizes.size(); ++check) {
      const seconds now = from + kCheckEvery * static_cast<long long>(check + 1U);
      if (schedule.Due(sizes[check], At(now))) {
        writes.push_back(now.count());
        schedule.Saved(sizes[check]);
      }
    }
    return writes;
  }

  /** A cache that grows at every check for `checks` checks. */
  [[nodiscard]] std::vector<std::size_t> Growing(
    const std::size_t checks
  )
  {
    std::vector<std::size_t> sizes;
    for (std::size_t check = 0U; check < checks; ++check) {
      sizes.push_back(1000U * (check + 1U));
    }
    return sizes;
  }
} // namespace

TEST(
  VulkanPipelineCacheSchedule,
  ACacheThatStopsGrowingIsWrittenOnceItWasQuietForFiveSeconds
)
{
  PipelineCacheSchedule schedule(seconds(60));
  schedule.Start(0U, At(seconds(0)));
  // Grows at 2 and 4 s, then stays: quiet from 4 s, written at the first check 5 s later.
  EXPECT_EQ(Writes(schedule, {100U, 200U, 200U, 200U, 200U, 200U, 200U}), (std::vector<long long>{10}));
  EXPECT_EQ(schedule.SavedSize(), 200U);
}

TEST(
  VulkanPipelineCacheSchedule,
  ACacheThatKeepsGrowingIsWrittenEveryLongestUnsaved
)
{
  PipelineCacheSchedule phone(seconds(5));
  phone.Start(0U, At(seconds(0)));
  EXPECT_EQ(Writes(phone, Growing(10)), (std::vector<long long>{6, 12, 18}));

  PipelineCacheSchedule desktop(seconds(60));
  desktop.Start(0U, At(seconds(0)));
  EXPECT_EQ(Writes(desktop, Growing(70)), (std::vector<long long>{60, 120})) << "a desktop's cache is larger";
}

TEST(
  VulkanPipelineCacheSchedule,
  ACacheTheFileAlreadyHoldsIsNotWrittenAgain
)
{
  PipelineCacheSchedule schedule(seconds(5));
  schedule.Start(0U, At(seconds(0)));
  schedule.Saved(4096U); // the file it opened
  EXPECT_TRUE(Writes(schedule, std::vector<std::size_t>(40U, 4096U)).empty());
  // The wait for the next write counts from the last check that found the file whole, not from the start.
  EXPECT_EQ(Writes(schedule, {5000U, 6000U, 7000U, 8000U}, seconds(80)), (std::vector<long long>{86}));
}

TEST(
  VulkanPipelineCacheSchedule,
  AWriteThatFailedIsTriedAgain
)
{
  PipelineCacheSchedule schedule(seconds(60));
  schedule.Start(0U, At(seconds(0)));
  EXPECT_FALSE(schedule.Due(300U, At(seconds(2))));
  EXPECT_TRUE(schedule.Due(300U, At(seconds(8))));
  // No Saved: the copy or the write failed. The quiet cache is due at the next check.
  EXPECT_TRUE(schedule.Due(300U, At(seconds(10))));
  schedule.Saved(300U);
  EXPECT_FALSE(schedule.Due(300U, At(seconds(12))));
}

TEST(
  VulkanPipelineCacheSchedule,
  AWriteKeepsWhatTheCacheHeldByTheCopy
)
{
  PipelineCacheSchedule schedule(seconds(60));
  schedule.Start(0U, At(seconds(0)));
  EXPECT_FALSE(schedule.Due(1000U, At(seconds(2))));
  EXPECT_TRUE(schedule.Due(1000U, At(seconds(8))));
  schedule.Saved(1200U); // the cache grew between the check and the copy
  EXPECT_EQ(schedule.SavedSize(), 1200U) << "what Close compares with before the device goes";
  EXPECT_FALSE(schedule.Due(1200U, At(seconds(10))));
  EXPECT_FALSE(schedule.Due(1300U, At(seconds(12)))) << "grown since the copy: quiet for five seconds first";
  EXPECT_TRUE(schedule.Due(1300U, At(seconds(18))));
}
