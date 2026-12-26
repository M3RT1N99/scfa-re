// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
// scfa/core/diagnostics/FrameSampler (Windows only): with SCFA_FRAME_SAMPLER=<ms> the first FrameSamplerMark starts a
// thread that samples the marking thread's stack once a millisecond, and every frame of at least <ms> is reported as
// [FRAMESAMPLE] log lines; with SCFA_FRAME_SAMPLER_DUMP=<path> each non-zero dbg_FrameSamplerPhase's whole stacks are
// appended to <path>.<phase>.folded when the phase changes. ctest sets both variables for this program
// (tests/diagnostics/CMakeLists.txt), since the threshold is read once per process.
// Also checked: the sampled thread may load libraries while it is sampled, and no sample is taken once the process
// exits, so none can leave the thread suspended.

#include "scfa/core/diagnostics/FrameSampler.h"
#include "platform/EnvNames.h"
#include "scfa/core/utils/Logging.h"

#include <gtest/gtest.h>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace
{
  /** Collects [FRAMESAMPLE] lines; the sampler logs from its own thread. */
  class SampleLines final : public scfa::LogTarget
  {
  public:
    SampleLines()
      : scfa::LogTarget(true)
    {}

    void OnMessage(
      scfa::LogSeverity,
      const fa::string& message,
      const fa::vector<fa::string>&,
      int
    ) override
    {
      const std::string text = message.c_str();
      if (text.rfind("[FRAMESAMPLE]", 0) == 0) {
        const std::lock_guard<std::mutex> lock(mLock);
        mLines.push_back(text);
      }
    }

    std::vector<std::string> Lines()
    {
      const std::lock_guard<std::mutex> lock(mLock);
      return mLines;
    }

  private:
    std::mutex mLock;
    std::vector<std::string> mLines;
  };

  /** Keeps the CPU busy for `ms`, in a function of its own so it shows in the sampled stacks. */
  [[gnu::noinline]] void BusyFrame(
    const int ms
  )
  {
    std::atomic<unsigned> sink{0};
    const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
    while (std::chrono::steady_clock::now() < end) {
      sink.fetch_add(1, std::memory_order_relaxed);
    }
  }

  bool Contains(
    const std::vector<std::string>& lines,
    const std::string& part
  )
  {
    for (const std::string& line : lines) {
      if (line.contains(part)) {
        return true;
      }
    }
    return false;
  }

  /** Starts the sampler, once per process whichever test comes first; true when it said so. */
  bool SamplerStarted()
  {
    static const bool started = [] {
      SampleLines lines;
      scfa::diag::FrameSamplerMark();
      return Contains(lines.Lines(), "sampling this thread");
    }();
    return started;
  }

  std::string DumpFile(
    const int phase
  )
  {
    return std::string(std::getenv(SCFA_ENV("FRAME_SAMPLER_DUMP"))) + "." + std::to_string(phase) + ".folded";
  }

  /** The lines of a folded file so far; empty while it does not exist. */
  std::vector<std::string> FileLines(
    const std::filesystem::path& path
  )
  {
    std::ifstream in(path);
    std::vector<std::string> lines;
    for (std::string line; std::getline(in, line);) {
      lines.push_back(line);
    }
    return lines;
  }

  /** True when one stack goes from `main` down into `BusyFrame`. */
  [[maybe_unused]] bool WalkedIntoBusyFrame(
    const std::vector<std::string>& stacks
  )
  {
    return std::ranges::any_of(stacks, [](const std::string& stack) {
      return stack.contains(";main;") && stack.contains("BusyFrame");
    });
  }

  /** Runs at exit after the sampler's own handler: a sample taken now would write phase 2's file. */
  void CheckNoSampleAtExit()
  {
    scfa::diag::dbg_FrameSamplerPhase = 2;
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    scfa::diag::dbg_FrameSamplerPhase = 0;
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    if (std::filesystem::exists(DumpFile(2))) {
      std::fputs("FrameSampler still samples while the process exits\n", stderr);
      _exit(1);
    }
  }

  // Registered before main, so before the first FrameSamplerMark: atexit runs the handlers last in, first out.
  const bool gExitCheck = [] {
    if (std::getenv(SCFA_ENV("FRAME_SAMPLER_DUMP")) == nullptr) {
      return false;
    }
    std::filesystem::remove(DumpFile(2));
    return std::atexit(&CheckNoSampleAtExit) == 0;
  }();
} // namespace

TEST(
  FrameSampler,
  ReportsSlowFramesAndDumpsEachPhase
)
{
  const char* const dump = std::getenv(SCFA_ENV("FRAME_SAMPLER_DUMP"));
  ASSERT_NE(std::getenv(SCFA_ENV("FRAME_SAMPLER")), nullptr) << "run through ctest, which sets SCFA_FRAME_SAMPLER";
  ASSERT_NE(dump, nullptr);
  const std::filesystem::path folded = DumpFile(1);
  std::filesystem::remove(folded);

  SampleLines lines;
  ASSERT_TRUE(SamplerStarted());
  ASSERT_TRUE(gExitCheck) << "the check at exit is not registered";

  // The sampler reports and flushes on its own schedule, and on a busy machine it may still be reporting one slow frame
  // while the next phase 1 passes, or flush a phase 1 whose only sample is outside BusyFrame: make slow frames until
  // all that is checked below is there. Loading symbols alone can take more than 10 s there.
  const auto complete = [&] {
    bool all = Contains(lines.Lines(), "frame of") && Contains(lines.Lines(), "phase 1:");
#if SCFA_ARCH_X64
    all = all && WalkedIntoBusyFrame(FileLines(folded));
#endif
    return all;
  };
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(60);
  while (std::chrono::steady_clock::now() < deadline && !complete()) {
    scfa::diag::dbg_FrameSamplerPhase = 1;
    BusyFrame(40);
    scfa::diag::FrameSamplerMark();
    scfa::diag::dbg_FrameSamplerPhase = 0;
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
  }

  const std::vector<std::string> seen = lines.Lines();
  EXPECT_TRUE(Contains(seen, "frame of")) << "a 40 ms frame is over the 10 ms threshold";
  EXPECT_TRUE(Contains(seen, "phase 1:")) << "leaving phase 1 writes its stacks";

  const std::vector<std::string> stacks = FileLines(folded);
  ASSERT_FALSE(stacks.empty()) << folded.string();
  EXPECT_NE(stacks.front().find(' '), std::string::npos) << "a folded line is '<stack> <count>': " << stacks.front();
#if SCFA_ARCH_X64
  // Frames far below the sampled one: the unwinding over the copy gets through the whole stack.
  EXPECT_TRUE(WalkedIntoBusyFrame(stacks)) << stacks.front();
#endif
}

TEST(
  FrameSampler,
  SamplesAThreadThatLoadsLibraries
)
{
  ASSERT_NE(std::getenv(SCFA_ENV("FRAME_SAMPLER")), nullptr) << "run through ctest, which sets SCFA_FRAME_SAMPLER";
  ASSERT_TRUE(SamplerStarted());
  const char* library = nullptr;
  for (const char* const name : {"msimg32.dll", "cabinet.dll", "avifil32.dll", "version.dll"}) {
    if (::GetModuleHandleA(name) != nullptr) {
      continue;
    }
    HMODULE const probe = ::LoadLibraryA(name);
    if (probe != nullptr && ::FreeLibrary(probe) != FALSE && ::GetModuleHandleA(name) == nullptr) {
      library = name;
      break;
    }
  }
  ASSERT_NE(library, nullptr) << "no candidate library can be loaded and freed again";

  // A sampler that looks up unwind data while this thread is suspended inside LoadLibrary waits for ever.
  const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(1);
  while (std::chrono::steady_clock::now() < end) {
    HMODULE const loaded = ::LoadLibraryA(library);
    ASSERT_NE(loaded, nullptr) << library;
    ::FreeLibrary(loaded);
    ASSERT_EQ(::GetModuleHandleA(library), nullptr) << library << " stays loaded";
    scfa::diag::FrameSamplerMark();
  }
}
