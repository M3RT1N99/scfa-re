// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
#pragma once

#include "platform/PlatformDefines.h"

/**
 * Added in our engine implementation: the computer's power supply, on every platform
 * (src/platform/sdl/PowerSdl.cpp, SDL3's power information). Client only: the server and headless programs
 * don't build src/platform/sdl.
 */

namespace platform::power
{
  /**
   * Whether the computer has a system battery, running on it or charging: a laptop or a tablet. False for a computer
   * without one and when the system can't say.
   */
  [[nodiscard]] bool HasBattery() noexcept;

  /**
   * Whether the player set this game to save the battery: the game mode "battery saver" that Android 13 and later offer
   * for a game which says it knows the modes (android/app's game_mode_config.xml). The player changes it beside the
   * running game, so the phone is asked again each second, from the main thread alone.
   */
#if SCFA_PLATFORM_ANDROID // no other system has game modes
  [[nodiscard]] bool SavesBattery() noexcept;
#else
  [[nodiscard]] constexpr bool SavesBattery() noexcept
  {
    return false;
  }
#endif

#if SCFA_PLATFORM_ANDROID // no other system says it
  /**
   * How hot the phone is, as Android tells its apps: from 0, not at all, to 6, about to switch itself off. From 2 on it
   * slows the processor down. Negative when it doesn't say.
   */
  [[nodiscard]] int Heat() noexcept;
#endif
} // namespace platform::power
