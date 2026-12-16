// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
// Added in our engine implementation: the POSIX GetProcessAffinityMask reports the system mask as
// Windows does: a superset of the process's set that doesn't follow it, and narrowing the process
// with SetProcessAffinityMask changes the process mask alone. On Linux both masks come from the
// online CPUs read at every call (#633), so a CPU that goes offline leaves them. And the main thread's pin stays
// off the threads it starts, as on Windows. What keeps the game on a phone's fast cores (moho/core/ThreadPlacement.h)
// is tested here too: setting the CPUs of threads that run already, and reading the kernel's rating of each CPU.

#include <gtest/gtest.h>

#include <Windows.h>

#include <thread>

#include "moho/core/Thread.h"
#include "platform/PlatformDefines.h"

#if SCFA_PLATFORM_LINUX // the online CPUs come from a sysfs file
#include <bit>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <latch>
#include <optional>
#include <string>
#include <unistd.h>
#include <vector>

#include "platform/posix/SystemPosix.h"
#endif

TEST(
  Win32ShimAffinity,
  TheSystemMaskHoldsTheProcessSet
)
{
  DWORD_PTR process = 0;
  DWORD_PTR system = 0;
  ASSERT_TRUE(GetProcessAffinityMask(GetCurrentProcess(), &process, &system));
  ASSERT_NE(process, 0u);
  EXPECT_EQ(system & process, process);

  DWORD_PTR processAgain = 0;
  DWORD_PTR systemAgain = 0;
  ASSERT_TRUE(GetProcessAffinityMask(GetCurrentProcess(), &processAgain, &systemAgain));
  EXPECT_EQ(processAgain, process);
  EXPECT_EQ(systemAgain, system);
}

TEST(
  Win32ShimAffinity,
  ANarrowedProcessSetKeepsTheSystemMask
)
{
  DWORD_PTR process = 0;
  DWORD_PTR system = 0;
  ASSERT_TRUE(GetProcessAffinityMask(GetCurrentProcess(), &process, &system));
  ASSERT_NE(process, 0u);

  // The lowest CPU of the process's set; restored at the end.
  const DWORD_PTR one = process & (~process + 1u);
  ASSERT_TRUE(SetProcessAffinityMask(GetCurrentProcess(), one));

  DWORD_PTR narrowed = 0;
  DWORD_PTR systemNarrowed = 0;
  ASSERT_TRUE(GetProcessAffinityMask(GetCurrentProcess(), &narrowed, &systemNarrowed));
  EXPECT_EQ(narrowed, one);
  EXPECT_EQ(systemNarrowed, system);

  ASSERT_TRUE(SetProcessAffinityMask(GetCurrentProcess(), process));
  DWORD_PTR restored = 0;
  DWORD_PTR systemRestored = 0;
  ASSERT_TRUE(GetProcessAffinityMask(GetCurrentProcess(), &restored, &systemRestored));
  EXPECT_EQ(restored, process);
  EXPECT_EQ(systemRestored & restored, restored);
}

// A Linux thread starts with the CPUs of the thread that starts it, where Windows gives it the process's: once the main
// thread was pinned as the Windows game pins it, every thread of the game ran on that one CPU.
TEST(
  ThreadAffinity,
  TheMainThreadsPinStaysOffTheThreadsItStarts
)
{
  DWORD_PTR process = 0;
  DWORD_PTR system = 0;
  ASSERT_TRUE(GetProcessAffinityMask(GetCurrentProcess(), &process, &system));
  if ((process & (process - 1)) == 0) {
    GTEST_SKIP() << "the process has one CPU";
  }

  DWORD_PTR started = 0;
  // In a thread of its own, so that a pin ends with the test.
  std::thread([&] {
    moho::THREAD_SetAffinity(true);
    std::thread([&] {
      started = SetThreadAffinityMask(GetCurrentThread(), process);
    }).join();
  }).join();
  EXPECT_EQ(started, process);
}

#if SCFA_PLATFORM_LINUX // the online CPUs come from a sysfs file
TEST(
  Win32ShimAffinity,
  TheMasksFollowEachOnlineList
)
{
  using platform::posix::CpuMasks;
  using platform::posix::ReportedCpuMasks;
  // The process was given CPUs 0 and 1 of 0-3; the online lists come one after another.
  constexpr std::uint64_t kRecorded = 0b0011;
  struct Step
  {
    std::optional<std::uint64_t> online;
    CpuMasks reported;
  };
  const Step steps[] = {
    {0b1111, {0b0011, 0b1111}},       // all online
    {0b1101, {0b0001, 0b1101}},       // CPU 1 goes offline: it leaves both masks
    {0b1100, {0, 0b1100}},            // none of the set online
    {0b0111, {0b0011, 0b0111}},       // CPUs 0 and 1 come back, CPU 3 goes
    {0, {0, 0}},                      // only CPUs above 63 online
    {std::nullopt, {0b0011, 0b0011}}, // the list can't be read: the set is all the process can tell
  };
  for (const Step& step : steps) {
    EXPECT_EQ(ReportedCpuMasks(kRecorded, step.online), step.reported) << "online " << step.online.value_or(~0ull);
  }
  // A set above CPU 63 records nothing, and stays empty rather than becoming every CPU.
  EXPECT_EQ(ReportedCpuMasks(0, 0b1111), (CpuMasks{0, 0b1111}));
}

TEST(
  Win32ShimAffinity,
  EachCallReadsTheOnlineListAgain
)
{
  using platform::posix::CpuMasks;
  using platform::posix::CpuMasksFromOnlineList;
  std::string folder = testing::TempDir() + "scfa_online_cpus_XXXXXX";
  ASSERT_NE(::mkdtemp(folder.data()), nullptr);
  const std::string list = folder + "/online";
  const auto write = [&list](const std::string& text) {
    std::ofstream(list, std::ios::trunc) << text << '\n';
  };

  // Unread, the process's set is all it can tell.
  const CpuMasks unread = CpuMasksFromOnlineList(list.c_str());
  const std::uint64_t recorded = unread.process;
  ASSERT_NE(recorded, 0u);
  EXPECT_EQ(unread, (CpuMasks{recorded, recorded}));

  write("0-63");
  EXPECT_EQ(CpuMasksFromOnlineList(list.c_str()), (CpuMasks{recorded, ~std::uint64_t{0}}));

  const std::uint64_t lowest = recorded & (~recorded + 1u);
  write(std::to_string(std::countr_zero(lowest)));
  EXPECT_EQ(CpuMasksFromOnlineList(list.c_str()), (CpuMasks{lowest, lowest}));

  if (~recorded != 0) {
    // None of the set online.
    const std::uint64_t outside = ~recorded & (recorded + 1u);
    write(std::to_string(std::countr_zero(outside)));
    EXPECT_EQ(CpuMasksFromOnlineList(list.c_str()), (CpuMasks{0, outside}));
  }

  write("64-71");
  EXPECT_EQ(CpuMasksFromOnlineList(list.c_str()), (CpuMasks{0, 0}));

  (void)std::remove(list.c_str());
  EXPECT_EQ(CpuMasksFromOnlineList(list.c_str()), (CpuMasks{recorded, recorded}));
  (void)::rmdir(folder.c_str());
}

TEST(
  ThreadAffinity,
  EveryThreadGetsItsCpusWhileItRuns
)
{
  const std::uint64_t all = platform::posix::ThreadCpuMask();
  const std::uint64_t lowest = all & (~all + 1u);
  if (all == lowest) {
    GTEST_SKIP() << "the process has one CPU";
  }

  std::latch running{1};
  std::latch set{1};
  std::uint64_t given = 0;
  std::thread other([&] {
    running.count_down();
    set.wait();
    given = platform::posix::ThreadCpuMask();
  });
  running.wait();
  platform::posix::SetEveryThreadsCpuMask(lowest);
  const std::uint64_t own = platform::posix::ThreadCpuMask();
  set.count_down();
  other.join();
  platform::posix::SetEveryThreadsCpuMask(all);

  EXPECT_EQ(given, lowest);
  EXPECT_EQ(own, lowest);
  EXPECT_EQ(platform::posix::ThreadCpuMask(), all);
}

TEST(
  CpuSpeeds,
  AreReadInTheirOrderUpToTheLastCpu
)
{
  std::string cpus = testing::TempDir() + "scfa_cpus_XXXXXX";
  ASSERT_NE(::mkdtemp(cpus.data()), nullptr);
  EXPECT_TRUE(platform::posix::CpuSpeeds(cpus).empty()); // as on a PC, whose kernel rates none

  const std::vector<unsigned> speeds{355, 355, 715, 1024};
  for (std::size_t cpu = 0; cpu < speeds.size(); ++cpu) {
    const std::filesystem::path folder = cpus + "/cpu" + std::to_string(cpu);
    ASSERT_TRUE(std::filesystem::create_directory(folder));
    std::ofstream(folder / "cpu_capacity") << speeds[cpu] << '\n';
  }
  ASSERT_TRUE(std::filesystem::create_directory(cpus + "/cpufreq")); // the kernel's own folder beside them
  EXPECT_EQ(platform::posix::CpuSpeeds(cpus), speeds);
  std::filesystem::remove_all(cpus);
}
#endif
