// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
#include "moho/core/ThreadPlacement.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <string>
#include <vector>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>

#include "scfa/core/utils/Logging.h"
#include "moho/console/CConCommand.h"
#include "moho/core/CpuBudget.h"
#include "moho/misc/StartupHelpers.h"

#if SCFA_PLATFORM_ANDROID // KeepToFastCores
#include <chrono>
#include <cstdint>
#include <ctime>

#include "moho/core/FastCores.h"
#include "platform/posix/SystemPosix.h"
#endif

namespace moho
{
  namespace
  {
    // Placement used when neither `/threadplacement` nor the console variable says otherwise.
    constexpr int kDefaultThreadPlacement = 0;

    struct SLogicalCpu
    {
      WORD mGroup = 0;
      BYTE mNumber = 0;
    };

    /// One physical core: its logical processors (SMT siblings), first one first.
    struct SPhysicalCore
    {
      std::vector<SLogicalCpu> mLogical;
      DWORD mNode = 0;
    };

    struct SPlacementPlan
    {
      bool mValid = false;
      SLogicalCpu mMain;
      SLogicalCpu mSim;
      SLogicalCpu mIssue;
      std::vector<SPhysicalCore> mWorkerCores; // what is left, in preference order
    };

    std::once_flag sPlanOnce;
    SPlacementPlan sPlan;
    bool sProcessCpusLocked = false;

    /// The `RelationProcessorCore` / `RelationNumaNode` records, or an empty buffer.
    [[nodiscard]] std::vector<unsigned char> QueryProcessorRelation(
      const LOGICAL_PROCESSOR_RELATIONSHIP relation
    )
    {
      DWORD length = 0;
      (void)::GetLogicalProcessorInformationEx(relation, nullptr, &length);
      std::vector<unsigned char> buffer(length);
      if (
        length == 0 ||
        !::GetLogicalProcessorInformationEx(
          relation, reinterpret_cast<SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX*>(buffer.data()), &length
        )
      ) {
        buffer.clear();
      }
      return buffer;
    }

    template <class Visitor>
    void ForEachProcessorRecord(
      const std::vector<unsigned char>& buffer,
      Visitor&& visit
    )
    {
      std::size_t offset = 0;
      while (offset + sizeof(DWORD) * 2u <= buffer.size()) {
        const auto* const record =
          reinterpret_cast<const SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX*>(buffer.data() + offset);
        if (record->Size == 0u) {
          break;
        }
        visit(*record);
        offset += record->Size;
      }
    }

    [[nodiscard]] std::string FormatCpu(
      const SLogicalCpu& cpu,
      const bool multiGroup
    )
    {
      char text[32];
      if (multiGroup) {
        std::snprintf(text, sizeof(text), "%u:%u", cpu.mGroup, cpu.mNumber);
      } else {
        std::snprintf(text, sizeof(text), "%u", cpu.mNumber);
      }
      return text;
    }

    /// Reads the topology and makes the plan; logs it once.
    void BuildPlan()
    {
      // Only the processors this process may run on, in the group the process started in.
      PROCESSOR_NUMBER current{};
      ::GetCurrentProcessorNumberEx(&current);
      DWORD_PTR processMask = 0;
      DWORD_PTR systemMask = 0;
      if (!::GetProcessAffinityMask(::GetCurrentProcess(), &processMask, &systemMask) || processMask == 0) {
        processMask = ~DWORD_PTR{0};
      }

      std::vector<SPhysicalCore> cores;
      int logicalCount = 0;
      bool multiGroup = false;
      ForEachProcessorRecord(QueryProcessorRelation(RelationProcessorCore), [&](const auto& record) {
        if (record.Relationship != RelationProcessorCore) {
          return;
        }
        SPhysicalCore core;
        for (WORD g = 0; g < record.Processor.GroupCount; ++g) {
          const GROUP_AFFINITY& mask = record.Processor.GroupMask[g];
          multiGroup = multiGroup || mask.Group != 0;
          if (mask.Group != current.Group) {
            continue;
          }
          for (BYTE bit = 0; bit < sizeof(KAFFINITY) * 8u; ++bit) {
            const KAFFINITY one = KAFFINITY{1} << bit;
            if ((mask.Mask & one) != 0u && (processMask & one) != 0u) {
              core.mLogical.push_back(SLogicalCpu{mask.Group, bit});
            }
          }
        }
        if (!core.mLogical.empty()) {
          logicalCount += static_cast<int>(core.mLogical.size());
          cores.push_back(std::move(core));
        }
      });

      // NUMA node of each core, so the dedicated threads and the first workers share a node.
      ForEachProcessorRecord(QueryProcessorRelation(RelationNumaNode), [&](const auto& record) {
        if (record.Relationship != RelationNumaNode) {
          return;
        }
        const GROUP_AFFINITY& mask = record.NumaNode.GroupMask;
        for (SPhysicalCore& core : cores) {
          const SLogicalCpu& first = core.mLogical.front();
          if (first.mGroup == mask.Group && (mask.Mask & (KAFFINITY{1} << first.mNumber)) != 0u) {
            core.mNode = record.NumaNode.NodeNumber;
          }
        }
      });
      std::stable_sort(cores.begin(), cores.end(), [](const SPhysicalCore& a, const SPhysicalCore& b) {
        return a.mNode < b.mNode;
      });

      if (cores.size() < 4u) {
        scfa::Logf(
          "ThreadPlacement: %zu physical cores / %d logical processors: too few to give the main, sim and issue "
          "threads a core each, threads stay where the OS puts them",
          cores.size(),
          logicalCount
        );
        return;
      }

      // Core 0 takes most interrupts and DPCs: the dedicated threads start at core 1, and core 0 is
      // the last physical core the workers get.
      sPlan.mMain = cores[1].mLogical.front();
      sPlan.mSim = cores[2].mLogical.front();
      sPlan.mIssue = cores[3].mLogical.front();
      sPlan.mWorkerCores.assign(cores.begin() + 4, cores.end());
      sPlan.mWorkerCores.push_back(cores[0]);
      sPlan.mValid = true;

      std::string workers;
      for (const SPhysicalCore& core : sPlan.mWorkerCores) {
        workers += workers.empty() ? "" : " ";
        workers += FormatCpu(core.mLogical.front(), multiGroup);
        for (std::size_t i = 1; i < core.mLogical.size(); ++i) {
          workers += "/" + FormatCpu(core.mLogical[i], multiGroup);
        }
      }
      scfa::Logf(
        "ThreadPlacement: mode %d, %zu physical cores / %d logical processors; main cpu %s, sim cpu %s, issue cpu %s "
        "(their SMT siblings left idle); worker cores (sim workers from the left, user workers from the right, "
        "siblings after '/'): %s",
        sys_ThreadPlacement,
        cores.size(),
        logicalCount,
        FormatCpu(sPlan.mMain, multiGroup).c_str(),
        FormatCpu(sPlan.mSim, multiGroup).c_str(),
        FormatCpu(sPlan.mIssue, multiGroup).c_str(),
        workers.c_str()
      );
    }

    [[nodiscard]] int ResolvePlacementMode()
    {
      if (sys_ThreadPlacement < 0) {
        fa::vector<fa::string> args;
        if (CFG_GetArgOption("/threadplacement", 1u, &args) && !args.empty()) {
          sys_ThreadPlacement = static_cast<int>(std::strtol(args[0].c_str(), nullptr, 10));
        } else {
          sys_ThreadPlacement = kDefaultThreadPlacement;
        }
      }
      return sys_ThreadPlacement;
    }

    /// Worker `index` of a pool: one physical core per worker while cores last, then their siblings.
    [[nodiscard]] SLogicalCpu WorkerCpu(
      const bool simPool,
      const unsigned int index
    )
    {
      const std::size_t coreCount = sPlan.mWorkerCores.size();
      const std::size_t slot = index % coreCount;
      const SPhysicalCore& core = sPlan.mWorkerCores[simPool ? slot : coreCount - 1u - slot];
      return core.mLogical[(index / coreCount) % core.mLogical.size()];
    }
  } // namespace

  int sys_ThreadPlacement = -1;

  TConVar<int> gTConVar_sys_ThreadPlacement(
    "sys_ThreadPlacement",
    "Where threads run: 0 lets the OS decide, 1 gives the main, sim and issue threads and the workers "
    "ideal processors on separate physical cores, 2 pins them there. Applies to threads as they start.",
    &sys_ThreadPlacement
  );

  bool AssignProcessCpus(
    const char* const cpuList
  )
  {
    DWORD_PTR wanted = 0;
    const char* cursor = cpuList;
    const unsigned long bitCount = sizeof(DWORD_PTR) * 8u;
    while (*cursor != '\0') {
      char* end = nullptr;
      const unsigned long first = std::strtoul(cursor, &end, 10);
      if (end == cursor) {
        return false;
      }
      unsigned long last = first;
      cursor = end;
      if (*cursor == '-') {
        last = std::strtoul(cursor + 1, &end, 10);
        if (end == cursor + 1) {
          return false;
        }
        cursor = end;
      }
      if (last < first || last >= bitCount) {
        return false;
      }
      for (unsigned long cpu = first; cpu <= last; ++cpu) {
        wanted |= DWORD_PTR{1} << cpu;
      }
      if (*cursor == ',') {
        ++cursor;
      } else if (*cursor != '\0') {
        return false;
      }
    }
    if (wanted == 0 || !SetProcessCpus(wanted)) {
      return false;
    }
    // Read back: inside a Windows job with its own CPU limit the call reports success and changes nothing,
    // and on Linux a CPU outside the container's set just drops out.
    DWORD_PTR processMask = 0;
    DWORD_PTR systemMask = 0;
    return ::GetProcessAffinityMask(::GetCurrentProcess(), &processMask, &systemMask) && processMask == wanted;
  }

  void LockAssignedProcessCpus()
  {
    DWORD_PTR processMask = 0;
    DWORD_PTR systemMask = 0;
    if (::GetProcessAffinityMask(::GetCurrentProcess(), &processMask, &systemMask) && processMask != systemMask) {
      sProcessCpusLocked = true;
    }
  }

  bool ProcessCpusAreLocked() noexcept
  {
    return sProcessCpusLocked;
  }

#if SCFA_PLATFORM_ANDROID // see the header
  namespace
  {
    bool sys_FastCores = true;

    TConVar<bool> gTConVar_sys_FastCores(
      "sys_FastCores",
      "The game runs on a phone's fast cores alone (1, the default) or on all of them (0). Read once a second.",
      &sys_FastCores
    );

    [[nodiscard]] std::uint64_t ReadFastCores()
    {
      const std::vector<unsigned> speeds = platform::posix::CpuSpeeds();
      std::string rated;
      for (const unsigned speed : speeds) {
        rated += " " + std::to_string(speed);
      }
      const std::uint64_t fast = FastCores(speeds);
      scfa::Logf(
        "ThreadPlacement: the kernel rates this phone's CPUs%s; the fast ones are %#llx (0: nothing to choose)",
        rated.c_str(),
        static_cast<unsigned long long>(fast)
      );
      return fast;
    }
  } // namespace

  [[nodiscard]] int REN_GetGameTick(); // CD3DDevice.h

  // Test build only: while a game runs, the fast cores alone and all cores take turns of 30 seconds, and each turn's
  // frames, sim speed and processor time go to the log.
  static void CompareCores()
  {
    using Clock = std::chrono::steady_clock;
    static Clock::time_point sStart = Clock::now();
    static Clock::time_point sLast = sStart;
    static int sFrames = 0;
    static int sLong = 0;
    static double sLongest = 0.0;
    static int sTick = REN_GetGameTick();
    static std::clock_t sCpu = std::clock();

    const Clock::time_point now = Clock::now();
    const double frame = std::chrono::duration<double, std::milli>(now - sLast).count();
    sLast = now;
    if (frame > 2000.0) {
      sStart = now; // the app was away or loading
      sFrames = 0;
    }
    ++sFrames;
    sLong += frame > 50.0 ? 1 : 0;
    sLongest = std::max(sLongest, frame);
    const double seconds = std::chrono::duration<double>(now - sStart).count();
    if (seconds < 30.0) {
      return;
    }
    const int tick = REN_GetGameTick();
    const std::clock_t cpu = std::clock();
    if (tick > sTick) {
      scfa::Logf(
        "CoresTest: %s, %.1f s: %.1f frames a second, longest %.0f ms, %d over 50 ms, %.1f sim ticks a second, "
        "%.2f cores busy",
        sys_FastCores ? "fast cores" : "all cores ",
        seconds,
        sFrames / seconds,
        sLongest,
        sLong,
        (tick - sTick) / seconds,
        static_cast<double>(cpu - sCpu) / CLOCKS_PER_SEC / seconds
      );
      static int sCompared = 0; // eight turns of half a minute, then the fast cores for good
      sys_FastCores = ++sCompared >= 8 || !sys_FastCores;
    }
    sStart = now;
    sFrames = 0;
    sLong = 0;
    sLongest = 0.0;
    sTick = tick;
    sCpu = cpu;
  }

  void KeepToFastCores()
  {
    CompareCores();
    using Clock = std::chrono::steady_clock;
    static const std::uint64_t sFast = ReadFastCores();
    static Clock::time_point sNextLook;
    static std::uint64_t sWanted = 0;
    static std::uint64_t sGiven = 0;

    const Clock::time_point now = Clock::now();
    if (sFast == 0 || now < sNextLook) {
      return;
    }
    sNextLook = now + std::chrono::seconds(1);

    const std::uint64_t wanted = sys_FastCores ? sFast : ~std::uint64_t{0};
    const std::uint64_t found = platform::posix::ThreadCpuMask();
    if (wanted == sWanted && found == sGiven) {
      return;
    }
    (void)SetProcessCpus(wanted); // refused while Android leaves an app that isn't on the screen slow cores alone
    platform::posix::SetEveryThreadsCpuMask(wanted);
    sGiven = platform::posix::ThreadCpuMask();
    if (wanted != sWanted || (found & ~wanted) != 0) {
      scfa::Logf(
        "ThreadPlacement: the game's threads were on CPUs %#llx, now %#llx",
        static_cast<unsigned long long>(found),
        static_cast<unsigned long long>(sGiven)
      );
    }
    sWanted = wanted;
  }
#endif

  void PlaceCurrentThread(
    const EThreadRole role,
    const unsigned int index
  )
  {
    const int mode = ResolvePlacementMode();
    if (mode != 1 && mode != 2) {
      return;
    }
    std::call_once(sPlanOnce, BuildPlan);
    if (!sPlan.mValid) {
      return;
    }

    SLogicalCpu cpu;
    switch (role) {
    case EThreadRole::Main:
      cpu = sPlan.mMain;
      break;
    case EThreadRole::Sim:
      cpu = sPlan.mSim;
      break;
    case EThreadRole::Issue:
      cpu = sPlan.mIssue;
      break;
    case EThreadRole::SimWorker:
      cpu = WorkerCpu(true, index);
      break;
    case EThreadRole::UserWorker:
      cpu = WorkerCpu(false, index);
      break;
    }

    if (mode == 2) {
      GROUP_AFFINITY affinity{};
      affinity.Group = cpu.mGroup;
      affinity.Mask = KAFFINITY{1} << cpu.mNumber;
      if (!::SetThreadGroupAffinity(::GetCurrentThread(), &affinity, nullptr)) {
        scfa::Warnf("ThreadPlacement: SetThreadGroupAffinity failed (%lu)", ::GetLastError());
      }
    } else {
      PROCESSOR_NUMBER ideal{};
      ideal.Group = cpu.mGroup;
      ideal.Number = cpu.mNumber;
      if (!::SetThreadIdealProcessorEx(::GetCurrentThread(), &ideal, nullptr)) {
        scfa::Warnf("ThreadPlacement: SetThreadIdealProcessorEx failed (%lu)", ::GetLastError());
      }
    }
  }
} // namespace moho
