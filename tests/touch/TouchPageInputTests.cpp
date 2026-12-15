// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
// Engine addition (issue #480): PageInput's gestures (src/platform/touch/PageInput.h), as what reaches the game.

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
