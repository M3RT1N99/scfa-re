// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
#pragma once

#include <chrono>

#include "platform/Background.h"

namespace moho
{
  /** Added in our engine implementation: what the game and its launcher have under way, for BackgroundRule. */
  struct UnderWay
  {
    bool here = false;        ///< the player is in the app
    bool loading = false;     ///< a game loads
    bool playing = false;     ///< a game runs; the battle behind the launcher is none
    bool network = false;     ///< a lobby or a game with other computers is open, and the game isn't over
    bool asking = false;      ///< the launcher waits for an answer: a sign-in in the browser, a match, a server's lobby
    bool downloading = false; ///< the launcher downloads or unpacks
  };

  /** Added in our engine implementation: what has to go on when the player leaves the app (platform/Background.h). */
  class BackgroundRule
  {
  public:
    using Clock = std::chrono::steady_clock;

    /// One thing leads to the next: a tap to the load it asks for, which waits for the battle behind the launcher to
    /// end, a map's download to the replay that needs it, a match to its game. So the game goes on for this long after
    /// the last of them, and after the player left. Android shows a service's notification only after ten seconds.
    static constexpr std::chrono::seconds kLeadsOn{8};

    [[nodiscard]] platform::background::Need NeedOf(
      const UnderWay& underWay,
      const Clock::time_point now
    ) noexcept
    {
      using platform::background::Need;
      if (underWay.here || underWay.loading || underWay.network || underWay.asking || underWay.downloading) {
        mLast = now;
      }
      if (underWay.network || underWay.asking) {
        return Need::Network;
      }
      if (underWay.loading) {
        return Need::Work;
      }
      // Before a download: a game played alone doesn't play on without its player because one runs beside it. That one
      // has a thread of its own, which goes on.
      if (underWay.playing) {
        return Need::Kept;
      }
      if (underWay.downloading) {
        return Need::Work;
      }
      return now - mLast < kLeadsOn ? Need::Moment : Need::Nothing;
    }

  private:
    Clock::time_point mLast; ///< when something that may lead on was last under way
  };
} // namespace moho
