// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "platform/PlatformDefines.h"

#include <memory>

namespace platform
{
  /** What a thread that loads and the threads that wait for it share; each system's own. */
  struct SLoader;

  /** @brief The thread at work on a file or a shader, kept beside the flag that says so. */
  class LoaderId
  {
  public:
    /// Empty when the memory for this thread's own state is out: a failed claim must not throw past the flag it guards.
    [[nodiscard]] static LoaderId Current() noexcept;

  private:
    friend class LoaderLift;
    std::shared_ptr<SLoader> mLoader;
  };

  /**
   * @brief While it lives, `loader` is as urgent as the calling thread, which waits for its work.
   *
   * Without it the wait would last as long as the simulation keeps the processor from the loader. The last of several
   * waiting threads ends the lift, and a loader that has ended meanwhile is left alone.
   *
   * - macOS: the caller's quality-of-service class: https://developer.apple.com/videos/play/tech-talks/110147/
   * - Linux and Android: the ordinary policy in place of the batch one (platform::posix::SetThreadWork).
   * - Windows: the caller's thread priority, where it is the higher one. The system lifts the owner of a lock by
   *   itself, not a thread one waits for with a condition variable, as here:
   *   https://learn.microsoft.com/windows/win32/procthread/priority-inversion
   */
  class LoaderLift
  {
  public:
    explicit LoaderLift(const LoaderId& loader);
    ~LoaderLift();
    LoaderLift(const LoaderLift&) = delete;
    LoaderLift& operator=(const LoaderLift&) = delete;

  private:
    std::shared_ptr<SLoader> mLoader;
#if SCFA_PLATFORM_MACOS // quality-of-service overrides
    /// The override.
    void* mLift = nullptr;
#endif
  };
} // namespace platform
