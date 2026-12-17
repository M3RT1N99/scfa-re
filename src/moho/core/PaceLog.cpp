// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.

#include "moho/core/PaceLog.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <mutex>
#include <numeric>
#include <vector>

#include "platform/PlatformDefines.h"

#if SCFA_PLATFORM_LINUX // the kernel counts how long each thread ran and waited
#include <fstream>

#include "platform/posix/SystemPosix.h"
#endif

namespace moho
{
  namespace
  {
    constexpr float kSecondsPerLine = 60.0f;

    // The main thread's; the sim's ticks are behind the mutex.
    std::vector<float> sFrames;
    std::vector<float> sBeats;
    float sSeconds = 0.0f;

    std::mutex sTicksMutex;
    std::vector<float> sTicks;
    std::uint32_t sSimThread = 0;

    /// `times` in milliseconds, as "1512 of 39.7 ms (5 % over 71.3, the longest 214.0)".
    [[nodiscard]] std::string Summary(
      std::vector<float> times
    )
    {
      if (times.empty()) {
        return "none";
      }
      std::ranges::sort(times);
      const float average = std::accumulate(times.begin(), times.end(), 0.0f) / static_cast<float>(times.size());
      char text[96];
      std::snprintf(
        text,
        sizeof(text),
        "%zu of %.1f ms (5 %% over %.1f, the longest %.1f)",
        times.size(),
        average,
        times[times.size() * 95 / 100],
        times.back()
      );
      return text;
    }

#if SCFA_PLATFORM_LINUX // see above
    struct SThreadTime
    {
      double mRan = 0.0;    // seconds
      double mWaited = 0.0; // seconds
    };

    std::array<unsigned, 64> sFramesOnCpu{};

    [[nodiscard]] SThreadTime TimeOf(
      const std::uint32_t thread
    )
    {
      std::ifstream file("/proc/self/task/" + std::to_string(thread) + "/schedstat");
      double ran = 0.0;
      double waited = 0.0;
      if (!(file >> ran >> waited)) {
        return {};
      }
      return {ran * 1e-9, waited * 1e-9};
    }

    /// What `thread` did since `last`, which takes its times now.
    [[nodiscard]] std::string Since(
      SThreadTime& last,
      const std::uint32_t thread
    )
    {
      const SThreadTime now = TimeOf(thread);
      char text[64];
      std::snprintf(
        text,
        sizeof(text),
        "%.0f %% running and %.0f %% waiting for a CPU",
        100.0 * (now.mRan - last.mRan) / sSeconds,
        100.0 * (now.mWaited - last.mWaited) / sSeconds
      );
      last = now;
      return text;
    }

    [[nodiscard]] std::string Threads(
      const std::uint32_t simThread
    )
    {
      static SThreadTime sMain;
      static SThreadTime sSim;
      static std::uint32_t sSimBefore = 0;
      if (simThread != sSimBefore) { // a new match's
        sSim = {};
        sSimBefore = simThread;
      }
      std::string text = "; main thread " + Since(sMain, platform::posix::CurrentThreadId());
      if (simThread != 0) {
        text += ", sim thread " + Since(sSim, simThread);
      }
      text += "; frames by CPU";
      for (std::size_t cpu = 0; cpu < sFramesOnCpu.size(); ++cpu) {
        if (sFramesOnCpu[cpu] != 0) {
          text += " " + std::to_string(cpu) + ":" + std::to_string(100 * sFramesOnCpu[cpu] / sFrames.size()) + " %";
        }
      }
      sFramesOnCpu = {};
      return text;
    }
#endif
  } // namespace

  std::string PACE_Frame(
    const bool inMatch,
    const float seconds
  )
  {
    if (inMatch) {
      sFrames.push_back(seconds * 1000.0f);
      sSeconds += seconds;
#if SCFA_PLATFORM_LINUX // see above
      ++sFramesOnCpu[platform::posix::CurrentProcessorNumber() % sFramesOnCpu.size()];
#endif
      if (sSeconds < kSecondsPerLine) {
        return {};
      }
    } else if (sFrames.empty()) {
      return {};
    }

    std::vector<float> ticks;
    std::uint32_t simThread = 0;
    {
      const std::lock_guard<std::mutex> lock(sTicksMutex);
      ticks.swap(sTicks);
      simThread = sSimThread;
    }
    std::string line;
    if (inMatch) {
      line = "frames " + Summary(sFrames) + ", beats taken over " + Summary(sBeats) + ", sim ticks " +
        Summary(std::move(ticks));
#if SCFA_PLATFORM_LINUX // see above
      line += Threads(simThread);
#endif
    }
    sFrames.clear();
    sBeats.clear();
    sSeconds = 0.0f;
    return line;
  }

  CPaceBeat::~CPaceBeat()
  {
    sBeats.push_back(std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - mStart).count());
  }

  void PACE_SimTick(
    const float milliseconds
  )
  {
    const std::lock_guard<std::mutex> lock(sTicksMutex);
    if (sTicks.size() >= 100'000) { // nothing draws, as in a server: no line takes them
      sTicks.clear();
    }
    sTicks.push_back(milliseconds);
#if SCFA_PLATFORM_LINUX // see above
    sSimThread = platform::posix::CurrentThreadId();
#endif
  }
} // namespace moho
