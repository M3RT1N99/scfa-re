// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
#pragma once

/**
 * Added in our engine implementation: the computer's memory, on every platform (src/platform/sdl/MemorySdl.cpp). Client
 * only, as platform/Power.h.
 */

#include <cstdint>

namespace platform::memory
{
  /**
   * The memory the system has for programs, in bytes: what is installed less what the firmware and integrated graphics
   * keep. 0 when the system can't say.
   */
  [[nodiscard]] std::uint64_t Installed() noexcept;
} // namespace platform::memory
