// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
#pragma once

#include <memory>
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <functional>
#include "moho/math/AxisAlignedBox3.h"
#include <winsock2.h>
#include <Windows.h>

namespace moho
{
  /**
   * Exact mask used by FA (MSVC8 era): THREAD_ALL_ACCESS
   */
  constexpr DWORD kThreadAccessFa = STANDARD_RIGHTS_REQUIRED // 0x000F0000
    | SYNCHRONIZE                                            // 0x00100000
    | 0x000003FF;                                            // thread-specific rights bits [0..9]

  /**
   * Captures the current thread id as the process main-thread lane used by
   * thread-invoke helpers.
   */
  void THREAD_InitInvoke();

  /**
   * Returns the cached main-thread id lane.
   */
  uint32_t THREAD_GetMainThreadId();

  /**
   * boost::function<void(),std::allocator<void>>,uint32_t
   *
   * Clones one callback and queues it as an APC to the resolved target thread.
   */
  void THREAD_InvokeAsync(std::function<void()> fn, uint32_t threadId);

  /**
   * Pins the current thread to one processor selected from the current process
   * affinity mask. Not on Linux and Android: the threads it starts would be pinned with it.
   */
  void THREAD_SetAffinity(bool preferLowest) noexcept;

  /**
   * What THREAD_InvokeAsync queues: the callback, in one allocation.
   */
  struct InvokePayload
  {
    std::function<void()> fn;
  };

  /**
   * APC thunk that runs one queued callback payload and frees it.
   */
  VOID CALLBACK pfnAPC(ULONG_PTR dwData);

  DWORD ResolveTid(std::uint32_t threadId) noexcept;
} // namespace moho
