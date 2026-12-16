// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
// Added in our engine implementation: what goes on when the player leaves the app on a phone
// (moho/app/BackgroundRule.h).

#include <gtest/gtest.h>

#include <chrono>

#include "moho/app/BackgroundRule.h"

namespace
{
  using moho::BackgroundRule;
  using moho::UnderWay;
  using platform::background::Need;
  using namespace std::chrono_literals;

  constexpr BackgroundRule::Clock::time_point kStart{};

  [[nodiscard]] Need NeedOf(
    const UnderWay& underWay
  )
  {
    return BackgroundRule().NeedOf(underWay, kStart);
  }
} // namespace

// The player taps a replay and leaves: the battle behind the launcher ends first, and then the replay loads.
TEST(
  BackgroundRule,
  TheLauncherAloneGoesOnForAMomentAfterThePlayerLeft
)
{
  BackgroundRule rule;
  EXPECT_EQ(rule.NeedOf({.here = true}, kStart), Need::Moment);
  EXPECT_EQ(rule.NeedOf({}, kStart + 7s), Need::Moment);
  EXPECT_EQ(rule.NeedOf({}, kStart + BackgroundRule::kLeadsOn), Need::Nothing);
  EXPECT_EQ(rule.NeedOf({.here = true}, kStart + 1h), Need::Moment);
}

TEST(
  BackgroundRule,
  AGamePlayedAloneIsKept
)
{
  EXPECT_EQ(NeedOf({.here = true, .playing = true}), Need::Kept);
  // The launcher's download beside it goes on in its own thread, and the game doesn't play on for it.
  EXPECT_EQ(NeedOf({.playing = true, .downloading = true}), Need::Kept);
}

TEST(
  BackgroundRule,
  LoadingAndDownloadsGoOn
)
{
  EXPECT_EQ(NeedOf({.loading = true}), Need::Work);
  EXPECT_EQ(NeedOf({.downloading = true}), Need::Work);
}

TEST(
  BackgroundRule,
  WhatOthersWaitForGoesOn
)
{
  EXPECT_EQ(NeedOf({.network = true}), Need::Network); // a lobby
  EXPECT_EQ(NeedOf({.loading = true, .network = true}), Need::Network);
  EXPECT_EQ(NeedOf({.playing = true, .network = true}), Need::Network);
  EXPECT_EQ(NeedOf({.asking = true}), Need::Network);
}

// A replay's map comes while the player is away, and then the replay loads: the launcher sees the download's end a bit
// later. A found match leads to its game in the same way.
TEST(
  BackgroundRule,
  OneThingLeadsToTheNext
)
{
  BackgroundRule rule;
  EXPECT_EQ(rule.NeedOf({.downloading = true}, kStart), Need::Work);
  EXPECT_EQ(rule.NeedOf({}, kStart + 2s), Need::Moment);
  EXPECT_EQ(rule.NeedOf({.loading = true}, kStart + 3s), Need::Work);
  EXPECT_EQ(rule.NeedOf({.playing = true}, kStart + 4s), Need::Kept); // loaded: the game doesn't play on by itself

  EXPECT_EQ(rule.NeedOf({.asking = true}, kStart + 1min), Need::Network);
  EXPECT_EQ(rule.NeedOf({}, kStart + 1min + 1s), Need::Moment);
  EXPECT_EQ(rule.NeedOf({.network = true}, kStart + 1min + 2s), Need::Network);
  EXPECT_EQ(rule.NeedOf({}, kStart + 2min), Need::Nothing);
}
