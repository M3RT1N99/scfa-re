// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
// Added in our engine implementation: platform/Memory.h on SDL3. SDL_GetSystemRAM needs no SDL_Init.

#include "platform/Memory.h"

#include <SDL3/SDL_cpuinfo.h>

namespace platform::memory
{
  std::uint64_t Installed() noexcept
  {
    const int mebibytes = SDL_GetSystemRAM();
    return mebibytes > 0 ? static_cast<std::uint64_t>(mebibytes) << 20U : 0U;
  }
} // namespace platform::memory
