// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
// Added in our engine implementation (issue #480): PageInput's gestures (src/platform/touch/PageInput.h), as
// what reaches the game.

#include <string>
#include <vector>

#include "platform/touch/PageInput.h"

#include <gtest/gtest.h>

namespace
{
  using platform::touch::Millis;
  using platform::touch::PageInput;
  using platform::touch::TouchInput;

  std::string I(
    const float value
  )
  {
    return std::to_string(platform::touch::ToInt(value));
  }

  /// Writes down what the game gets, and runs the timer when a test says time has passed.
  struct Recorder final : PageInput::Mouse
  {
    std::vector<std::string> events;
    Millis timer = -1;
    bool leaving = false;

    void Move(
      const float x,
      const float y
    ) override
    {
      events.push_back("move " + I(x) + " " + I(y));
    }

    void Press(
      const float x,
      const float y
    ) override
    {
      events.push_back("press " + I(x) + " " + I(y));
    }

    void Release(
      const float x,
      const float y
    ) override
    {
      events.push_back("release " + I(x) + " " + I(y));
    }

    void Tap(
      const float x,
      const float y
    ) override
    {
      events.push_back("tap " + I(x) + " " + I(y));
    }

    void RightClick(
      const float x,
      const float y
    ) override
    {
      events.push_back("right " + I(x) + " " + I(y));
    }

    void LookForList(
      const float x,
      const float y
    ) override
    {
      events.push_back("list? " + I(x) + " " + I(y));
    }

    void Scroll(
      const float dy
    ) override
    {
      events.push_back("scroll " + I(dy));
    }

    void Held() override
    {
      events.push_back("held");
    }

    void Leave() override
    {
      events.push_back("leave");
    }

    void LeaveSoon() override
    {
      leaving = true;
    }

    void Stay() override
    {
      leaving = false;
    }

    void StartTimer(
      const Millis milliseconds
    ) override
    {
      timer = milliseconds;
    }

    void StopTimer() override
    {
      timer = -1;
    }
  };

  struct PageFixture : ::testing::Test
  {
    static constexpr float kSlop = 10;
    static constexpr int kFinger = 3;
    static constexpr int kOther = 4;

    Recorder mouse;
    PageInput input{mouse, kSlop};

    void MoveTo(
      const float x,
      const float y
    )
    {
      input.Move(kFinger, x, y);
      input.Moved(0);
    }
  };
} // namespace

#define EXPECT_EVENTS(...) EXPECT_EQ(mouse.events, (std::vector<std::string>{__VA_ARGS__}))

TEST_F(
  PageFixture,
  PageAFingerThatLandsShowsWhatItIsOverAndAsksForTheList
)
{
  input.Down(kFinger, 100, 200, 0, true);
  EXPECT_EVENTS("move 100 200", "list? 100 200");
  EXPECT_EQ(mouse.timer, PageInput::kRestMilliseconds);
}

TEST_F(
  PageFixture,
  PageAQuickTapClicksWhenTheCursorHasSettled
)
{
  input.Down(kFinger, 100, 200, 0, true);
  mouse.events.clear();
  input.Up(kFinger, 50, true);
  EXPECT_EVENTS();
  EXPECT_EQ(mouse.timer, TouchInput::kSettleMilliseconds - 50);
  input.Timer();
  EXPECT_EVENTS("tap 100 200");
  EXPECT_EQ(mouse.timer, -1);
  EXPECT_TRUE(mouse.leaving);
}

TEST_F(
  PageFixture,
  PageASlopGivenAnewHoldsForTheNextFinger
)
{
  // The host gives the slop anew when the picture's size changes (TouchSdl.cpp, Picture): at twice as many pixels a
  // move that would have scrolled stays a tap.
  input.SetSlop(2 * kSlop);
  input.Down(kFinger, 100, 200, 0, true);
  mouse.events.clear();
  MoveTo(100, 215);
  input.Up(kFinger, 50, true);
  input.Timer();
  EXPECT_EVENTS("tap 100 200");
}

TEST_F(
  PageFixture,
  PageATapAfterARestIsAClickAtOnce
)
{
  input.Down(kFinger, 100, 200, 0, true);
  input.Timer();
  mouse.events.clear();
  input.Up(kFinger, 400, true);
  EXPECT_EVENTS("tap 100 200");
  // The right click's time goes.
  EXPECT_EQ(mouse.timer, -1);
}

TEST_F(
  PageFixture,
  PageARestIsFeltAndALongerRestIsFeltAgain
)
{
  input.Down(kFinger, 100, 200, 0, true);
  mouse.events.clear();
  input.Timer();
  EXPECT_EVENTS("held");
  EXPECT_EQ(mouse.timer, PageInput::kRightClickMilliseconds - PageInput::kRestMilliseconds);
  input.Timer();
  EXPECT_EVENTS("held", "held");
}

TEST_F(
  PageFixture,
  PageNothingMoreIsFeltAfterTheSecondTime
)
{
  input.Down(kFinger, 100, 200, 0, true);
  input.Timer();
  input.Timer();
  mouse.events.clear();
  input.Timer();
  EXPECT_EVENTS();
}

TEST_F(
  PageFixture,
  PageALongRestThatLiftsIsARightClickWhereItRests
)
{
  input.Down(kFinger, 100, 200, 0, true);
  input.Timer();
  input.Timer();
  mouse.events.clear();
  input.Up(kFinger, 600, true);
  EXPECT_EVENTS("right 100 200");
  EXPECT_TRUE(mouse.leaving);
}

TEST_F(
  PageFixture,
  PageWanderingWithinTheSlopIsStillARightClick
)
{
  input.Down(kFinger, 100, 200, 0, true);
  input.Timer();
  MoveTo(106, 206);
  input.Timer();
  mouse.events.clear();
  input.Up(kFinger, 600, true);
  EXPECT_EVENTS("right 100 200");
}

TEST_F(
  PageFixture,
  PageALongRestThatMovesStaysADrag
)
{
  input.Down(kFinger, 100, 200, 0, true);
  input.Timer();
  input.Timer();
  mouse.events.clear();
  MoveTo(100, 240);
  input.Up(kFinger, 800, true);
  EXPECT_EVENTS("press 100 200", "move 100 240", "release 100 240");
}

TEST_F(
  PageFixture,
  PageARestThatMovesBeforeItIsLongLeavesNoRightClickBehind
)
{
  input.Down(kFinger, 100, 200, 0, true);
  input.Timer();
  MoveTo(100, 240);
  // The right click's time goes.
  EXPECT_EQ(mouse.timer, -1);
  mouse.events.clear();
  input.Timer();
  input.Up(kFinger, 800, true);
  EXPECT_EVENTS("release 100 240");
}

TEST_F(
  PageFixture,
  PageASecondFingerTakesTheRightClickBack
)
{
  input.Down(kFinger, 100, 200, 0, true);
  input.Timer();
  input.Timer();
  input.Down(kOther, 300, 200, 600, false);
  mouse.events.clear();
  input.Up(kOther, 700, false);
  input.Up(kFinger, 800, true);
  EXPECT_EVENTS();
}

TEST_F(
  PageFixture,
  PageWhenTheSystemTakesAFingerThatRestedNoRightClickComes
)
{
  input.Down(kFinger, 100, 200, 0, true);
  input.Timer();
  input.Timer();
  mouse.events.clear();
  input.Cancel();
  input.Up(kFinger, 800, true);
  EXPECT_EVENTS();
}

TEST_F(
  PageFixture,
  PageARightClickLeavesNothingForTheNextTapToPairWith
)
{
  input.Down(kFinger, 100, 200, 0, true);
  input.Timer();
  input.Timer();
  input.Up(kFinger, 600, true);
  input.Down(kFinger, 110, 205, 650, true);
  mouse.events.clear();
  input.Up(kFinger, 800, true);
  EXPECT_EVENTS("tap 110 205");
}

TEST_F(
  PageFixture,
  PageWanderingWithinTheSlopIsAStillATap
)
{
  input.Down(kFinger, 100, 200, 0, true);
  MoveTo(106, 206);
  mouse.events.clear();
  input.Up(kFinger, 200, true);
  EXPECT_EVENTS("tap 100 200");
}

TEST_F(
  PageFixture,
  PageAFingerThatGoesDownScrollsAndPressesNothing
)
{
  input.Down(kFinger, 100, 200, 0, true);
  mouse.events.clear();
  MoveTo(102, 215);
  EXPECT_EVENTS("leave");
  // The rest's timer goes.
  EXPECT_EQ(mouse.timer, -1);
  MoveTo(103, 240);
  MoveTo(103, 230);
  input.Up(kFinger, 300, true);
  EXPECT_EVENTS("leave", "scroll 25", "scroll -10");
  EXPECT_EQ(mouse.timer, -1);
  EXPECT_TRUE(mouse.leaving);
}

TEST_F(
  PageFixture,
  PageAScrollThatPausesGoesOnAsAScroll
)
{
  input.Down(kFinger, 100, 200, 0, true);
  MoveTo(100, 220);
  input.Timer();
  mouse.events.clear();
  MoveTo(100, 230);
  EXPECT_EVENTS("scroll 10");
}

TEST_F(
  PageFixture,
  PageAFingerThatGoesSidewaysDragsFromWhereItLanded
)
{
  input.Down(kFinger, 100, 200, 0, true);
  mouse.events.clear();
  MoveTo(120, 203);
  MoveTo(150, 240);
  input.Up(kFinger, 300, true);
  EXPECT_EVENTS("press 100 200", "move 120 203", "move 150 240", "release 150 240");
  EXPECT_EQ(mouse.timer, -1);
}

TEST_F(
  PageFixture,
  PageAFingerThatRestedAndThenGoesDownDrags
)
{
  input.Down(kFinger, 100, 200, 0, true);
  input.Timer();
  mouse.events.clear();
  MoveTo(100, 240);
  MoveTo(100, 260);
  input.Up(kFinger, 800, true);
  EXPECT_EVENTS("press 100 200", "move 100 240", "move 100 260", "release 100 260");
}

TEST_F(
  PageFixture,
  PageTwoFingersDoNothing
)
{
  input.Down(kFinger, 100, 200, 0, true);
  input.Down(kOther, 300, 200, 50, false);
  EXPECT_EQ(mouse.timer, -1);
  mouse.events.clear();
  MoveTo(100, 300);
  input.Move(kOther, 300, 300);
  input.Moved(0);
  input.Timer();
  input.Up(kOther, 400, false);
  input.Up(kFinger, 500, true);
  EXPECT_EVENTS();
  EXPECT_TRUE(mouse.leaving);
}

TEST_F(
  PageFixture,
  PageASecondFingerLeavesAScrollAsItIs
)
{
  input.Down(kFinger, 100, 200, 0, true);
  MoveTo(100, 230);
  input.Down(kOther, 300, 200, 50, false);
  mouse.events.clear();
  MoveTo(100, 240);
  input.Move(kOther, 400, 200);
  input.Moved(0);
  EXPECT_EVENTS("scroll 10");
  input.Up(kFinger, 200, false);
  MoveTo(100, 300);
  input.Up(kOther, 300, true);
  EXPECT_EVENTS("scroll 10");
}

TEST_F(
  PageFixture,
  PageASecondFingerLeavesADragAsItIs
)
{
  input.Down(kFinger, 100, 200, 0, true);
  MoveTo(150, 200);
  input.Down(kOther, 300, 200, 50, false);
  mouse.events.clear();
  MoveTo(170, 200);
  input.Up(kOther, 100, false);
  MoveTo(190, 200);
  input.Up(kFinger, 200, true);
  EXPECT_EVENTS("move 170 200", "move 190 200", "release 190 200");
}

TEST_F(
  PageFixture,
  PageAPalmIsAsIfItHadNotComeDown
)
{
  input.Down(kFinger, 100, 200, 0, true);
  input.Down(kOther, 300, 200, 50, false);
  mouse.events.clear();
  input.Forget(kOther, 60);
  EXPECT_EQ(mouse.timer, PageInput::kRestMilliseconds);
  mouse.events.clear();
  input.Up(kFinger, 300, true);
  EXPECT_EVENTS("tap 100 200");
}

TEST_F(
  PageFixture,
  PageWhenTheSystemTakesTheFingersWhatIsHeldGoesUp
)
{
  input.Down(kFinger, 100, 200, 0, true);
  MoveTo(150, 200);
  mouse.events.clear();
  input.Cancel();
  EXPECT_EVENTS("release 150 200");
  EXPECT_TRUE(mouse.leaving);
  mouse.events.clear();
  MoveTo(200, 200);
  EXPECT_EVENTS();
}

TEST_F(
  PageFixture,
  PageWhenTheSystemTakesAFingerThatDidNothingNoClickComes
)
{
  input.Down(kFinger, 100, 200, 0, true);
  mouse.events.clear();
  input.Cancel();
  input.Timer();
  EXPECT_EVENTS();
}

TEST_F(
  PageFixture,
  PageANewFingerSendsTheWaitingClickFirst
)
{
  input.Down(kFinger, 100, 200, 0, true);
  input.Up(kFinger, 20, true);
  mouse.events.clear();
  input.Down(kFinger, 300, 400, 40, true);
  EXPECT_EVENTS("tap 100 200", "move 300 400", "list? 300 400");
}

TEST_F(
  PageFixture,
  PageTwoTapsNearEachOtherGoToTheSamePlaceForTheDoubleClick
)
{
  input.Down(kFinger, 100, 200, 0, true);
  input.Up(kFinger, 150, true);
  input.Down(kFinger, 110, 205, 250, true);
  mouse.events.clear();
  input.Up(kFinger, 400, true);
  EXPECT_EVENTS("tap 100 200");
}

TEST_F(
  PageFixture,
  PageTwoTapsFarApartStayWhereTheyLanded
)
{
  input.Down(kFinger, 100, 200, 0, true);
  input.Up(kFinger, 150, true);
  input.Down(kFinger, 200, 205, 250, true);
  mouse.events.clear();
  input.Up(kFinger, 400, true);
  EXPECT_EVENTS("tap 200 205");
}

TEST_F(
  PageFixture,
  PageAComingFingerTakesTheLeaveBack
)
{
  input.Down(kFinger, 100, 200, 0, true);
  input.Up(kFinger, 150, true);
  EXPECT_TRUE(mouse.leaving);
  input.Down(kFinger, 100, 200, 250, true);
  EXPECT_FALSE(mouse.leaving);
}

TEST_F(
  PageFixture,
  PageAMoveOfAFingerThatDoesNotCountIsNoMove
)
{
  input.Down(kFinger, 100, 200, 0, true);
  mouse.events.clear();
  input.Move(kOther, 500, 500);
  input.Moved(0);
  EXPECT_EVENTS();
}

namespace
{
  struct ScrollEndRecorder final : PageInput::Mouse
  {
    std::vector<float> scrollEnds;

    void Move(
      float,
      float
    ) override
    {}
    void Press(
      float,
      float
    ) override
    {}
    void Release(
      float,
      float
    ) override
    {}
    void Tap(
      float,
      float
    ) override
    {}
    void RightClick(
      float,
      float
    ) override
    {}
    void LookForList(
      float,
      float
    ) override
    {}
    void Scroll(
      float
    ) override
    {}
    void ScrollEnd(
      const float velocityY
    ) override
    {
      scrollEnds.push_back(velocityY);
    }
    void Held() override {}
    void Leave() override {}
    void LeaveSoon() override {}
    void Stay() override {}
    void StartTimer(
      Millis
    ) override
    {}
    void StopTimer() override {}
  };
} // namespace

TEST(
  PageScrollVelocity,
  FastUpwardSwipeEmitsNegativeFlingVelocity
)
{
  ScrollEndRecorder mouse;
  PageInput input{mouse, 10};
  input.Down(3, 100, 300, 0, true);
  input.Move(3, 100, 280);
  input.Moved(16);
  input.Move(3, 100, 250);
  input.Moved(32);
  input.Up(3, 40, true);
  ASSERT_EQ(mouse.scrollEnds.size(), 1u);
  EXPECT_LT(mouse.scrollEnds[0], -100.0f);
}

TEST(
  PageScrollVelocity,
  FastDownwardSwipeEmitsPositiveFlingVelocity
)
{
  ScrollEndRecorder mouse;
  PageInput input{mouse, 10};
  input.Down(3, 100, 200, 0, true);
  input.Move(3, 100, 220);
  input.Moved(16);
  input.Move(3, 100, 260);
  input.Moved(32);
  input.Up(3, 40, true);
  ASSERT_EQ(mouse.scrollEnds.size(), 1u);
  EXPECT_GT(mouse.scrollEnds[0], 100.0f);
}

TEST(
  PageScrollVelocity,
  PausedScrollEmitsZeroFlingVelocity
)
{
  ScrollEndRecorder mouse;
  PageInput input{mouse, 10};
  input.Down(3, 100, 200, 0, true);
  input.Move(3, 100, 220);
  input.Moved(16);
  input.Move(3, 100, 260);
  input.Moved(32);
  input.Up(3, 32 + PageInput::kFlingMilliseconds, true);
  ASSERT_EQ(mouse.scrollEnds.size(), 1u);
  EXPECT_FLOAT_EQ(mouse.scrollEnds[0], 0.0f);
}

TEST(
  PageScrollVelocity,
  ShortLiftWithinFlingWindowStillEmitsVelocity
)
{
  ScrollEndRecorder mouse;
  PageInput input{mouse, 10};
  input.Down(3, 100, 200, 0, true);
  input.Move(3, 100, 220);
  input.Moved(16);
  input.Move(3, 100, 260);
  input.Moved(32);
  input.Up(3, 32 + 80, true);
  ASSERT_EQ(mouse.scrollEnds.size(), 1u);
  EXPECT_GT(mouse.scrollEnds[0], 100.0f);
}

TEST(
  PageScrollVelocity,
  SwipeVelocityIsConsistentBetween60HzAnd240Hz
)
{
  const auto swipeAt = [](const Millis stepMs) {
    ScrollEndRecorder mouse;
    PageInput input{mouse, 10};
    input.Down(3, 100, 200, 0, true);
    float lastY = 200.0f;
    Millis lastT = 0;
    for (Millis t = stepMs; t <= 100; t += stepMs) {
      lastY = 200.0f + 2.0f * static_cast<float>(t); // 2000 px/s downward
      lastT = t;
      input.Move(3, 100, lastY);
      input.Moved(t);
    }
    input.Up(3, lastT + 8, true);
    return mouse.scrollEnds.empty() ? 0.0f : mouse.scrollEnds[0];
  };

  const float v60 = swipeAt(16);
  const float v240 = swipeAt(4);
  EXPECT_GT(v60, 1500.0f);
  EXPECT_GT(v240, 1500.0f);
  EXPECT_NEAR(v60, v240, v60 * 0.15f);
}

TEST(
  PageScrollVelocity,
  CancelMidScrollEmitsZeroFlingVelocity
)
{
  ScrollEndRecorder mouse;
  PageInput input{mouse, 10};
  input.Down(3, 100, 200, 0, true);
  input.Move(3, 100, 220);
  input.Moved(16);
  input.Move(3, 100, 260);
  input.Moved(32);
  input.Cancel();
  ASSERT_EQ(mouse.scrollEnds.size(), 1u);
  EXPECT_FLOAT_EQ(mouse.scrollEnds[0], 0.0f);
}

TEST(
  PageScrollVelocity,
  SameMillisecondMovesContributeToFlingVelocity
)
{
  // Batched same-ms move (-30 at t=16, another -30 at t=16, -30 at t=32) should match a single -60 at t=32.
  ScrollEndRecorder batchedMouse;
  PageInput batched{batchedMouse, 10};
  batched.Down(3, 100, 300, 0, true);
  batched.Move(3, 100, 270);
  batched.Moved(16);
  batched.Move(3, 100, 240);
  batched.Moved(16);
  batched.Move(3, 100, 210);
  batched.Moved(32);
  batched.Up(3, 36, true);

  ScrollEndRecorder singleMouse;
  PageInput single{singleMouse, 10};
  single.Down(3, 100, 300, 0, true);
  single.Move(3, 100, 270);
  single.Moved(16);
  single.Move(3, 100, 210);
  single.Moved(32);
  single.Up(3, 36, true);

  ASSERT_EQ(batchedMouse.scrollEnds.size(), 1u);
  ASSERT_EQ(singleMouse.scrollEnds.size(), 1u);
  EXPECT_FLOAT_EQ(batchedMouse.scrollEnds[0], singleMouse.scrollEnds[0]);

  // Trailing same-ms move folded at lift time (t=24 > mScrollTime=16) must contribute too.
  ScrollEndRecorder trailingMouse;
  PageInput trailing{trailingMouse, 10};
  trailing.Down(3, 100, 300, 0, true);
  trailing.Move(3, 100, 280);
  trailing.Moved(16);
  trailing.Move(3, 100, 240);
  trailing.Moved(16);
  trailing.Up(3, 24, true);

  ScrollEndRecorder noTrailingMouse;
  PageInput noTrailing{noTrailingMouse, 10};
  noTrailing.Down(3, 100, 300, 0, true);
  noTrailing.Move(3, 100, 280);
  noTrailing.Moved(16);
  noTrailing.Up(3, 24, true);

  ASSERT_EQ(trailingMouse.scrollEnds.size(), 1u);
  ASSERT_EQ(noTrailingMouse.scrollEnds.size(), 1u);
  EXPECT_LT(trailingMouse.scrollEnds[0], noTrailingMouse.scrollEnds[0] * 1.5f);

  // Same-ms moves followed by a pause >= kFlingMilliseconds must NOT trigger a phantom fling.
  for (const Millis liftTime : {16 + PageInput::kFlingMilliseconds, static_cast<Millis>(516)}) {
    ScrollEndRecorder pausedMouse;
    PageInput paused{pausedMouse, 10};
    paused.Down(3, 100, 300, 0, true);
    paused.Move(3, 100, 280);
    paused.Moved(16);
    paused.Move(3, 100, 220);
    paused.Moved(16);
    paused.Up(3, liftTime, true);
    ASSERT_EQ(pausedMouse.scrollEnds.size(), 1u);
    EXPECT_FLOAT_EQ(pausedMouse.scrollEnds[0], 0.0f);
  }
}

TEST(
  PageScrollVelocity,
  ShortPauseDecaysFlingVelocitySmoothly
)
{
  const auto liftAfter = [](const Millis pauseMs) {
    ScrollEndRecorder mouse;
    PageInput input{mouse, 10};
    input.Down(3, 100, 200, 0, true);
    input.Move(3, 100, 230);
    input.Moved(16);
    input.Move(3, 100, 260);
    input.Moved(32);
    input.Up(3, 32 + pauseMs, true);
    return mouse.scrollEnds.empty() ? 0.0f : mouse.scrollEnds[0];
  };

  const float vImmediate = liftAfter(8);
  const float vShortPause = liftAfter(50);
  EXPECT_GT(vShortPause, 0.0f);
  EXPECT_LT(vShortPause, vImmediate);

  // Non-monotonic lift timestamp before last move must emit 0 velocity.
  ScrollEndRecorder backMouse;
  PageInput backInput{backMouse, 10};
  backInput.Down(3, 100, 200, 0, true);
  backInput.Move(3, 100, 230);
  backInput.Moved(16);
  backInput.Move(3, 100, 260);
  backInput.Moved(32);
  backInput.Up(3, 20, true);
  ASSERT_EQ(backMouse.scrollEnds.size(), 1u);
  EXPECT_FLOAT_EQ(backMouse.scrollEnds[0], 0.0f);
}
