// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
// Added in our engine implementation (issue #480): Griff's undo as its button shows it (src/platform/touch/Undo.h):
// 3 s after an order, one level, a tap once, the waiting mark.

#include <cmath>

#include "platform/touch/Undo.h"

#include <gtest/gtest.h>

namespace
{
  struct UndoFixture : ::testing::Test
  {
    platform::touch::Undo undo;
  };
} // namespace

TEST_F(
  UndoFixture,
  UndoThePillShowsForFiveSecondsAfterAnOrderWithItsTimeLeft
)
{
  // No order yet.
  EXPECT_FALSE(undo.Showing(0));
  undo.Ordered(1, 1000);
  EXPECT_TRUE(undo.Showing(1000));
  EXPECT_TRUE(undo.Showing(5999));
  EXPECT_FALSE(undo.Showing(6000));
  EXPECT_NEAR(undo.Left(1000), 1, 0);
  EXPECT_NEAR(undo.Left(3500), 0.5f, 1e-6);
  EXPECT_NEAR(undo.Left(6000), 0, 0);
  EXPECT_EQ(undo.Tap(6000), 0);
}

TEST_F(
  UndoFixture,
  UndoANewOrdersRecordReplacesTheLastWithItsOwnTime
)
{
  undo.Ordered(1, 1000);
  undo.Ordered(2, 2500);
  EXPECT_TRUE(undo.Showing(7000));
  EXPECT_EQ(undo.Tap(7000), 2);
}

TEST_F(
  UndoFixture,
  UndoTheLaddersAttackMoveKeepsTheMovesRecordAndTime
)
{
  undo.Ordered(1, 1000);
  undo.Ordered(1, 1300);
  EXPECT_TRUE(undo.Showing(5999));
  EXPECT_FALSE(undo.Showing(6000));
}

TEST_F(
  UndoFixture,
  UndoATapTakesTheRecordBackOnceAndWaitsTillItIs
)
{
  undo.Ordered(3, 0);
  // Not tapped.
  EXPECT_FALSE(undo.Waiting());
  EXPECT_EQ(undo.Tap(100), 3);
  EXPECT_TRUE(undo.Waiting());
  // Tapped already.
  EXPECT_EQ(undo.Tap(200), 0);
  // Another record's.
  EXPECT_FALSE(undo.Undone(2));
  EXPECT_TRUE(undo.Showing(300));
  EXPECT_TRUE(undo.Waiting());
  // The pill's.
  EXPECT_TRUE(undo.Undone(3));
  EXPECT_FALSE(undo.Showing(300));
  EXPECT_FALSE(undo.Waiting());
  EXPECT_EQ(undo.Tap(300), 0);
}

TEST_F(
  UndoFixture,
  UndoAWordThatChangedAfterAnUndoOverEarlierIsNoneOfThePillsRecord
)
{
  // The undo of record 9 said all of it went; FAF's assist-to-upgrade ordered an upgrade for one of its Guards only
  // after that, and the game tells the undo's word once more, now in part, while the pill shows the next record.
  undo.Ordered(9, 0);
  undo.Tap(100);
  EXPECT_TRUE(undo.Undone(9));
  undo.Ordered(10, 500);
  EXPECT_FALSE(undo.Undone(9));
  // The next record's pill stays.
  EXPECT_TRUE(undo.Showing(600));
  EXPECT_EQ(undo.Tap(600), 10);
  // Nor before any record.
  EXPECT_FALSE(platform::touch::Undo().Undone(9));
}

TEST_F(
  UndoFixture,
  UndoATappedPillStaysWhileItWaitsPastItsTime
)
{
  // The undo waits for the sim to take the gesture first, a network game's lag.
  undo.Ordered(4, 0);
  EXPECT_EQ(undo.Tap(4900), 4);
  EXPECT_TRUE(undo.Showing(5500));
  EXPECT_TRUE(undo.Waiting());
  // Tapped already.
  EXPECT_EQ(undo.Tap(5500), 0);
  undo.Undone(4);
  EXPECT_FALSE(undo.Showing(5600));
}

TEST_F(
  UndoFixture,
  UndoAnOrderThatEndsTheRecordTakesThePillAway
)
{
  // FAF's ghost, a key's order or the construction panel's: only the last order counts, and it is no gesture's.
  undo.Ordered(5, 0);
  undo.Ordered(0, 500);
  EXPECT_FALSE(undo.Showing(600));
  EXPECT_EQ(undo.Tap(600), 0);
  undo.Ordered(6, 700);
  EXPECT_TRUE(undo.Showing(800));
}

TEST_F(
  UndoFixture,
  UndoANewOrderAfterATapIsTheNewRecordsNotTapped
)
{
  undo.Ordered(1, 0);
  EXPECT_EQ(undo.Tap(100), 1);
  undo.Ordered(2, 200);
  EXPECT_FALSE(undo.Waiting());
  EXPECT_EQ(undo.Tap(300), 2);
}

// The next two characterize how the pill takes what the game tells after an undo that clicked nothing. They cannot
// pin the rule that such a record holds and is offered again: the game decides it (Griff.cpp FinishUndo and
// OfferAgain, which tell its undone and then its ordered anew), and Undo has always taken a record told after its undo
// as a new one, so they pass on Undo as it was before that rule too. They keep the pill to what the game relies on.
TEST_F(
  UndoFixture,
  UndoCharacterizationARecordNotUndoneThatTheGameTellsAgainIsOfferedForItsTimeOnceMore
)
{
  // Nothing of it was clicked (its clicks ended before their first step): the record holds, and the game tells it
  // anew after the undo's word.
  undo.Ordered(7, 0);
  EXPECT_EQ(undo.Tap(1000), 7);
  undo.Undone(7);
  EXPECT_FALSE(undo.Showing(1100));
  undo.Ordered(7, 5000);
  EXPECT_TRUE(undo.Showing(5000));
  // Not tapped.
  EXPECT_FALSE(undo.Waiting());
  EXPECT_NEAR(undo.Left(5000), 1, 0);
  EXPECT_TRUE(undo.Showing(9999));
  EXPECT_FALSE(undo.Showing(10000));
  // Tapped again.
  EXPECT_EQ(undo.Tap(6000), 7);
  EXPECT_TRUE(undo.Waiting());
}

TEST_F(
  UndoFixture,
  UndoCharacterizationARecordNotUndoneThatTheGameDroppedIsGone
)
{
  // A new order ended it while its undo waited for the sim, or the game did: the pill goes with the word.
  undo.Ordered(8, 0);
  EXPECT_EQ(undo.Tap(100), 8);
  undo.Undone(8);
  EXPECT_FALSE(undo.Showing(200));
  EXPECT_FALSE(undo.Waiting());
  EXPECT_EQ(undo.Tap(200), 0);
}

TEST_F(
  UndoFixture,
  UndoWithoutTheGameThereIsNoPill
)
{
  undo.Ordered(1, 0);
  undo.Tap(5);
  undo.Clear();
  EXPECT_FALSE(undo.Showing(10));
  EXPECT_FALSE(undo.Waiting());
  EXPECT_EQ(undo.Tap(10), 0);
}
