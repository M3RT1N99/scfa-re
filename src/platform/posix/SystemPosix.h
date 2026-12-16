// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
#pragma once

#include "../PlatformDefines.h"

// Added in our engine implementation (macOS milestone, #269): the operating-system services
// the POSIX Win32 shim (platform/posix/Win32Shim.cpp) and the diagnostics need, with one body
// per system in platform/posix/SystemPosix.cpp: Linux reads /proc, macOS asks Mach and the
// BSD calls.

#if SCFA_PLATFORM_POSIX

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace platform::posix
{
  /// The calling thread's system-wide id (Linux's tid; macOS's 64-bit thread id, low half).
  [[nodiscard]] std::uint32_t CurrentThreadId() noexcept;

  /// Whether a thread of this process has the id CurrentThreadId() gave it.
  [[nodiscard]] bool ThreadExists(std::uint32_t threadId) noexcept;

  /// The process's arguments as /proc/self/cmdline holds them, each ended by '\0', into `out`;
  /// the bytes written. Uses no heap: the allocator asks for the command line while it starts.
  [[nodiscard]] std::size_t ReadArguments(char* out, std::size_t capacity) noexcept;

  /// The usable size of a malloc block.
  [[nodiscard]] std::size_t AllocationSize(const void* block) noexcept;

  /// The CPU masks GetProcessAffinityMask reports, one bit per CPU (the first 64).
  struct CpuMasks
  {
    std::uint64_t process = 0; ///< the CPUs the process may run on
    std::uint64_t system = 0;  ///< every online CPU

    friend bool operator==(const CpuMasks&, const CpuMasks&) = default;
  };

  /// The masks now; Linux reads the online CPUs at every call (#633).
  [[nodiscard]] CpuMasks CurrentCpuMasks() noexcept;

#if SCFA_PLATFORM_LINUX // the online CPUs come from a sysfs file
  /**
   * The masks from the process's recorded set and the online CPUs just read (nothing when they can't be read): every
   * online CPU, and the set's online ones, none when no CPU of the set is online, as for a set above CPU 63.
   */
  [[nodiscard]] CpuMasks ReportedCpuMasks(std::uint64_t recorded, std::optional<std::uint64_t> online) noexcept;

  /// The masks with the online CPUs read from `onlineList`, a file in the kernel's CPU list format; CurrentCpuMasks
  /// reads /sys/devices/system/cpu/online.
  [[nodiscard]] CpuMasks CpuMasksFromOnlineList(const char* onlineList) noexcept;
#endif

  /// Restricts the process to `mask`; false when the system refused.
  [[nodiscard]] bool SetProcessCpuMask(std::uint64_t mask) noexcept;

  /**
   * Restricts the calling thread to `mask` and returns its previous mask (0 when refused). macOS has no CPU affinity:
   * the mask is recorded and reported back.
   */
  [[nodiscard]] std::uint64_t SetThreadCpuMask(std::uint64_t mask) noexcept;

#if SCFA_PLATFORM_LINUX // Linux keeps CPUs for each thread and rates their speed, macOS has neither
  /// The CPUs the calling thread may run on now.
  [[nodiscard]] std::uint64_t ThreadCpuMask() noexcept;

  /// Restricts every thread of the process to the mask `maskOf` has for its id, where SetProcessCpuMask reaches the
  /// calling thread and the ones it starts from then on.
  void SetThreadsCpuMasks(const std::function<std::uint64_t(std::uint32_t)>& maskOf);

  /// The kernel's rating of each CPU's speed, cpu0's first, the fastest 1024; empty where it rates none, as on a PC.
  /// `cpus` is the sysfs folder it is read from.
  [[nodiscard]] std::vector<unsigned> CpuSpeeds(const std::string& cpus = "/sys/devices/system/cpu");
#endif

  /// The logical CPUs of each physical core (SMT siblings share one), in CPU order.
  [[nodiscard]] std::vector<std::uint64_t> CoreCpuMasks();

  /// The logical CPUs of each NUMA node, indexed by node number; 0 for a number with no node (the
  /// numbers can have gaps). One node where the system has no NUMA.
  [[nodiscard]] std::vector<std::uint64_t> NumaNodeCpuMasks();

  /// The CPU the calling thread runs on, or 0 where the system doesn't say (macOS).
  [[nodiscard]] unsigned CurrentProcessorNumber() noexcept;

  struct MemoryRegion
  {
    std::uintptr_t begin = 0;
    std::uintptr_t end = 0;
    bool readable = false;
    bool writable = false;
    bool isPrivate = false;
  };

  /// The mapped region holding `address`; empty when nothing is mapped there.
  [[nodiscard]] std::optional<MemoryRegion> FindMemoryRegion(std::uintptr_t address) noexcept;

  /// Where the executable's image starts in memory (GetModuleHandle(nullptr)).
  [[nodiscard]] void* ExecutableImageBase() noexcept;

  /// The absolute path of the running executable, empty when unknown.
  [[nodiscard]] std::string ExecutablePath();

#if SCFA_PLATFORM_ANDROID // the client is a library in the app's process, whose executable is the app runtime's
  /**
   * The program's path ExecutablePath answers from now on: the client's entry (ClientMainPosix.cpp) sets the one
   * the app names, whose folder holds the engine's files as an install's does. Set before any other thread asks.
   */
  void SetExecutablePath(std::string path);
#endif

  /// The file system mount points, bind mounts included (Linux); empty when the system won't say.
  [[nodiscard]] std::vector<std::string> MountPoints();

  /// The process's environment, as `environ` (which macOS doesn't declare for executables) holds it,
  /// for posix_spawn.
  [[nodiscard]] char** Environment() noexcept;

  /**
   * Ends this process, without cleanup, once the process `parent` has exited, and at once when it already has or is not
   * this process's parent.
   */
  void ExitWithParent(int parent) noexcept;
} // namespace platform::posix

#endif
