// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
#pragma once

#include "platform/PlatformDefines.h"

/**
 * Added in our engine implementation: what has to go on once the player has left the app on a phone. Android cuts the
 * network of an app that isn't on the screen within seconds and ends it when it wants the memory, and SDL holds the
 * game's thread there. A computer runs a program whose window isn't on the screen like any other, so only Android has
 * Set (src/platform/posix/WindowSdlPosix.cpp).
 */
namespace platform::background
{
  /** In the order of the app's own (android/app's KeepRunning.Need), which gets the number. */
  enum class Need : int
  {
    Nothing, ///< the game is held, and Android may end it
    Moment,  ///< goes on for a moment: the engine starts, or what the player asked for last may not have begun
    Kept,    ///< held, but not ended: the player comes back to it
    Work,    ///< goes on until it is done
    Network, ///< goes on: others wait for this phone, or the launcher for an answer
  };

#if SCFA_PLATFORM_ANDROID // see above
  /** What the player would leave behind now. Called each frame, on the main thread; only a change does anything. */
  void Set(Need need);
  /** Whether the player is in the app, on the main thread. */
  [[nodiscard]] bool PlayerIsHere() noexcept;
  /** Once: whether they came back from Reset graphics in the app icon's menu, on the main thread. */
  [[nodiscard]] bool TakeGraphicsReset();
#endif
} // namespace platform::background
