// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
// Engine addition (issue #480): Griff's rail, Box and Plus (src/platform/touch/Rail.h): a tap lights a button for the
// next action, a hold counts while held; how they look.

#include "platform/touch/Rail.h"
#include "platform/touch/TouchInput.h"

#include <gtest/gtest.h>

namespace
{
  using platform::touch::Millis;
  using platform::touch::Rail;

  struct RailFixture : ::testing::Test
  {
    static constexpr int kBox = platform::touch::TouchInput::kRailBox;
    static constexpr int kPlus = platform::touch::TouchInput::kRailQueue;

    Rail rail;

    void Tap(
      const int bit,
      const Millis time
    )
    {
      rail.Press(bit, time);
      rail.Release(bit, time + 100, true);
    }
  };
} // namespace

TEST_F(
  RailFixture,
  RailATapLightsItForTheNextActionWhichPutsItOut
)
{
  Tap(kPlus, 0);
  EXPECT_EQ(rail.Counting(5000), kPlus);
  EXPECT_EQ(rail.Shown(), kPlus);
  rail.Used(kPlus);
  EXPECT_EQ(rail.Counting(5000), 0);
  EXPECT_EQ(rail.Shown(), 0);
}

TEST_F(
  RailFixture,
  RailASecondTapPutsItOut
)
{
  Tap(kBox, 0);
  Tap(kBox, 1000);
  EXPECT_EQ(rail.Counting(5000), 0);
}

TEST_F(
  RailFixture,
  RailHeldItCountsUntilItGoesUpAndAMomentAfter
)
{
  rail.Press(kPlus, 0);
  EXPECT_TRUE(rail.Held(kPlus));
  EXPECT_EQ(rail.Counting(2000), kPlus);
  rail.Release(kPlus, 2000, true);
  EXPECT_FALSE(rail.Held(kPlus));
  EXPECT_EQ(rail.Counting(2000 + Rail::kLiftMilliseconds - 1), kPlus);
  EXPECT_EQ(rail.Counting(2000 + Rail::kLiftMilliseconds), 0);
  EXPECT_EQ(rail.Shown(), 0);
}

TEST_F(
  RailFixture,
  RailAHoldThatAnActionUsedLightsNothingAndItsMomentAfterStillCounts
)
{
  rail.Press(kPlus, 0);
  rail.Used(kPlus);
  EXPECT_EQ(rail.Counting(50), kPlus);
  rail.Release(kPlus, 100, true);
  EXPECT_EQ(rail.Shown(), 0);
  // A finger that lifts with the thumb.
  EXPECT_EQ(rail.Counting(101), kPlus);
  rail.Used(kPlus);
  // One action takes the moment.
  EXPECT_EQ(rail.Counting(102), 0);
}

TEST_F(
  RailFixture,
  RailAShortPressThatAnActionUsedLightsNothing
)
{
  rail.Press(kPlus, 0);
  rail.Used(kPlus);
  rail.Release(kPlus, 100, true);
  EXPECT_EQ(rail.Counting(5000), 0);
}

TEST_F(
  RailFixture,
  RailALongPressLeavesALitButtonLit
)
{
  Tap(kBox, 0);
  rail.Press(kBox, 1000);
  rail.Release(kBox, 1000 + Rail::kTapMilliseconds, true);
  EXPECT_EQ(rail.Shown(), kBox);
}

TEST_F(
  RailFixture,
  RailACancelLightsNothingAndLeavesALitButtonLit
)
{
  rail.Press(kBox, 0);
  rail.Cancel(kBox);
  EXPECT_EQ(rail.Counting(1), 0);
  Tap(kBox, 1000);
  rail.Press(kBox, 2000);
  rail.Cancel(kBox);
  EXPECT_EQ(rail.Shown(), kBox);
}

TEST_F(
  RailFixture,
  RailAFingerThatSlidOffIsNoTap
)
{
  rail.Press(kBox, 0);
  rail.Release(kBox, 100, false);
  EXPECT_EQ(rail.Shown(), 0);
}

TEST_F(
  RailFixture,
  RailATapGivesNoMomentAfter
)
{
  Tap(kPlus, 0);
  Tap(kPlus, 1000);
  EXPECT_EQ(rail.Counting(1101), 0);
}

TEST_F(
  RailFixture,
  RailTheButtonsCountEachForItself
)
{
  Tap(kBox, 0);
  rail.Press(kPlus, 0);
  EXPECT_EQ(rail.Counting(500), kBox | kPlus);
  rail.Used(kBox);
  EXPECT_EQ(rail.Counting(500), kPlus);
}

TEST_F(
  RailFixture,
  RailAButtonLooksIdleThenHeldThenLitUntilAnActionUsesIt
)
{
  EXPECT_EQ(rail.Look(kPlus), Rail::kIdle);
  rail.Press(kPlus, 0);
  EXPECT_EQ(rail.Look(kPlus), Rail::kHeld);
  rail.Release(kPlus, 100, true);
  EXPECT_EQ(rail.Look(kPlus), Rail::kLit);
  rail.Used(kPlus);
  EXPECT_EQ(rail.Look(kPlus), Rail::kIdle);
}

TEST_F(
  RailFixture,
  RailALitButtonLooksHeldWhileAFingerIsOnItAndLitAgainAfterALongPress
)
{
  Tap(kBox, 0);
  rail.Press(kBox, 1000);
  EXPECT_EQ(rail.Look(kBox), Rail::kHeld);
  rail.Release(kBox, 1000 + Rail::kTapMilliseconds, true);
  EXPECT_EQ(rail.Look(kBox), Rail::kLit);
}

TEST_F(
  RailFixture,
  RailTheMomentAfterALiftCountsButLooksIdle
)
{
  rail.Press(kPlus, 0);
  rail.Release(kPlus, 2000, false);
  EXPECT_EQ(rail.Counting(2001), kPlus);
  EXPECT_EQ(rail.Look(kPlus), Rail::kIdle);
}

TEST_F(
  RailFixture,
  RailEachButtonLooksAsItIs
)
{
  Tap(kBox, 0);
  EXPECT_EQ(rail.Look(kBox), Rail::kLit);
  EXPECT_EQ(rail.Look(kPlus), Rail::kIdle);
  rail.Press(kPlus, 0);
  EXPECT_EQ(rail.Look(kBox), Rail::kLit);
  EXPECT_EQ(rail.Look(kPlus), Rail::kHeld);
}

TEST_F(
  RailFixture,
  RailAllOutLeavesNothingCounting
)
{
  Tap(kBox, 0);
  rail.Press(kPlus, 0);
  rail.Clear();
  EXPECT_EQ(rail.Counting(1), 0);
  EXPECT_EQ(rail.Shown(), 0);
  EXPECT_FALSE(rail.Held(kPlus));
}
