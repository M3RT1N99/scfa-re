// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
// The Windows half of platform/LoaderLift.h.
#include "platform/LoaderLift.h"

#include <mutex>

#include <Windows.h>

/// Shared, so that a waiting thread may outlive the loader; the open handle stays that thread's after its end.
struct platform::SLoader
{
  std::mutex lock;
  HANDLE thread = nullptr;
  int waiting = 0;
  int own = THREAD_PRIORITY_ERROR_RETURN; // the loader's priority from before a lift raised it; unset if none did

  SLoader() = default;
  SLoader(const SLoader&) = delete;
  SLoader& operator=(const SLoader&) = delete;

  ~SLoader()
  {
    if (thread != nullptr) {
      (void)::CloseHandle(thread);
    }
  }
};

namespace
{
  std::shared_ptr<platform::SLoader> OpenOwnLoader()
  {
    auto loader = std::make_shared<platform::SLoader>();
    const HANDLE process = ::GetCurrentProcess();
    if (!::DuplicateHandle(
          process,
          ::GetCurrentThread(),
          process,
          &loader->thread,
          THREAD_QUERY_LIMITED_INFORMATION | THREAD_SET_LIMITED_INFORMATION,
          FALSE,
          0
        )) {
      return nullptr;
    }
    return loader;
  }
} // namespace

platform::LoaderId platform::LoaderId::Current() noexcept
{
  try { // the thread's own state allocates on its first call; out of memory there must not throw past a claim flag
    thread_local const std::shared_ptr<SLoader> own = OpenOwnLoader();
    LoaderId id;
    id.mLoader = own;
    return id;
  } catch (...) {
    return {};
  }
}

platform::LoaderLift::LoaderLift(
  const LoaderId& loader
)
  : mLoader(loader.mLoader)
{
  if (mLoader == nullptr) { // no thread has begun
    return;
  }
  const std::lock_guard<std::mutex> guard(mLoader->lock);
  const int current = ::GetThreadPriority(mLoader->thread);
  ++mLoader->waiting;
  const int waiter = ::GetThreadPriority(::GetCurrentThread());
  if (
    current != THREAD_PRIORITY_ERROR_RETURN && waiter != THREAD_PRIORITY_ERROR_RETURN && waiter > current &&
    ::SetThreadPriority(mLoader->thread, waiter) && mLoader->own == THREAD_PRIORITY_ERROR_RETURN
  ) {
    mLoader->own = current;
  }
}

platform::LoaderLift::~LoaderLift()
{
  if (mLoader == nullptr) {
    return;
  }
  const std::lock_guard<std::mutex> guard(mLoader->lock);
  if (--mLoader->waiting == 0 && mLoader->own != THREAD_PRIORITY_ERROR_RETURN) {
    (void)::SetThreadPriority(mLoader->thread, mLoader->own);
    mLoader->own = THREAD_PRIORITY_ERROR_RETURN;
  }
}
