// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
// Engine addition (issue #480): the touch scheme Griff's groups (src/moho/ui/GriffGroups.h): which group a unit is in,
// by the gesture that ordered it last or the run of the factory that made it, and where it goes back to when an undo
// takes that gesture back; which units a factory's run holds; from which zoom the game draws a unit's strategic icon,
// which a group's icon follows; and which icon a tap is on.

#include <cmath>
#include <cstdint>
#include <limits>
#include <vector>

#include "moho/ui/GriffGroups.h"

#include <gtest/gtest.h>

namespace
{
  using moho::griff::groups::Book;
  using moho::griff::groups::DrawsIcon;
  using moho::griff::groups::Earlier;
  using moho::griff::groups::Icon;
  using moho::griff::groups::IconAt;
  using moho::griff::groups::IconReach;
  using moho::griff::groups::IconTakesTap;
  using moho::griff::groups::Origin;

  /// The units' kinds, as the game's blueprints tell them apart.
  struct Kind
  {};

  using Runs = moho::griff::groups::Runs<Kind>;

  /// The groups of a book, as the icons go by them: the units of each origin that holds two or more, in the book's
  /// order.
  std::vector<std::vector<int>> Groups(
    const Book& book
  )
  {
    std::vector<std::vector<int>> groups;
    for (const auto& [origin, units] : book.UnitsByOrigin()) {
      if (units.size() >= moho::griff::groups::kGroupUnits) {
        groups.push_back(units);
      }
    }
    return groups;
  }

  using Units = std::vector<std::vector<int>>;
} // namespace

TEST(
  GriffGroups,
  TheUnitsOfAGesturesOrdersAreOneGroup
)
{
  Book book;
  // A route's waypoints are orders of their own, each to all the units the gesture ordered.
  book.Ordered(4, {10, 11, 12});
  book.Ordered(4, {10, 11, 12});
  book.Ordered(5, {20, 21});
  EXPECT_TRUE(Groups(book) == (Units{{10, 11, 12}, {20, 21}}));
}

TEST(
  GriffGroups,
  AUnitAnotherGestureOrdersLeavesItsGroup
)
{
  Book book;
  book.Ordered(4, {10, 11, 12});
  book.Ordered(5, {12, 13});
  EXPECT_TRUE(Groups(book) == (Units{{10, 11}, {12, 13}}));
  // A group left with one unit is none: no icon, nothing to tap.
  book.Ordered(6, {11, 13});
  EXPECT_TRUE(Groups(book) == (Units{{11, 13}}));
  EXPECT_TRUE(book.Holds(10));
  EXPECT_TRUE(book.Holds(12));
}

TEST(
  GriffGroups,
  TheUnitsOfAFactorysRunAreOneGroupUntilAGestureOrdersThem
)
{
  Book book;
  book.Made(30, 1);
  EXPECT_TRUE(Groups(book).empty());
  book.Made(31, 1);
  book.Made(40, 2);
  EXPECT_TRUE(Groups(book) == (Units{{30, 31}}));
  // A unit the order makes after a gesture took the others joins those the gesture left.
  book.Ordered(7, {30, 31});
  book.Made(32, 1);
  book.Made(41, 2);
  EXPECT_TRUE(Groups(book) == (Units{{30, 31}, {40, 41}}));
  book.Made(33, 1);
  EXPECT_TRUE(Groups(book) == (Units{{30, 31}, {32, 33}, {40, 41}}));
}

TEST(
  GriffGroups,
  AUnitIsMadeOnce
)
{
  Book book;
  book.Ordered(4, {10, 11});
  book.Made(10, 1);
  book.Made(50, 1);
  EXPECT_TRUE(Groups(book) == (Units{{10, 11}}));
}

TEST(
  GriffGroups,
  AGoneUnitLeavesItsGroup
)
{
  Book book;
  book.Ordered(4, {10, 11, 12});
  book.Gone(11);
  EXPECT_TRUE(Groups(book) == (Units{{10, 12}}));
  book.Gone(12);
  EXPECT_TRUE(Groups(book).empty());
  EXPECT_FALSE(book.Holds(12));
  // One it never held, and one gone before.
  book.Gone(99);
  book.Gone(12);
  book.Gone(10);
  EXPECT_TRUE(book.UnitsByOrigin().empty());
}

TEST(
  GriffGroups,
  ClearForgetsAll
)
{
  Book book;
  book.Ordered(4, {10, 11});
  book.Made(30, 1);
  book.Clear();
  EXPECT_TRUE(book.UnitsByOrigin().empty());
  EXPECT_FALSE(book.Holds(10));
  EXPECT_FALSE(book.Holds(30));
}

TEST(
  GriffGroups,
  TheGesturesComeBeforeTheFactoryOrders
)
{
  const Origin gesture1{false, 1};
  const Origin gesture2{false, 2};
  const Origin gesture9{false, 9};
  const Origin factory1{true, 1};
  const Origin factory3{true, 3};
  EXPECT_TRUE(gesture9 < factory1);
  EXPECT_TRUE(gesture1 < gesture2);
  EXPECT_FALSE((factory1 < gesture9));
  EXPECT_TRUE(factory3 == (Origin{true, 3}));
  EXPECT_FALSE((factory3 == (Origin{false, 3})));
}

TEST(
  GriffGroups,
  TheGameDrawsAnIconFromItsMeshsFadeInZoom
)
{
  // CWldSession::RenderStrategicIcons: the mesh while min(IconFadeInZoom, 0.89 of the farthest zoom) > the zoom.
  EXPECT_FALSE(DrawsIcon(129.9f, 130, 1000));
  EXPECT_TRUE(DrawsIcon(130, 130, 1000));
  EXPECT_TRUE(DrawsIcon(400, 130, 1000));
  // A large unit's fade-in zoom past the camera's reach: from 0.89 of the farthest zoom on.
  EXPECT_FALSE(DrawsIcon(800, 5000, 1000));
  EXPECT_TRUE(DrawsIcon(890, 5000, 1000));
}

TEST(
  GriffGroups,
  ATapIsOnTheNearestIconWithinItsReach
)
{
  const std::vector<Icon> icons{{100, 100, 10}, {140, 100, 10}, {300, 300, 10}};
  EXPECT_EQ(IconAt(icons, 100, 100, 26), 0);
  EXPECT_EQ(IconAt(icons, 125, 100, 26), 1);
  // Within its radius and the reach of the middle: 36 pixels, not 37.
  EXPECT_EQ(IconAt(icons, 336, 300, 26), 2);
  EXPECT_EQ(IconAt(icons, 337, 300, 26), -1);
  EXPECT_EQ(IconAt({}, 100, 100, 26), -1);
}

TEST(
  GriffGroups,
  OfIconsAsNearTheOneDrawnLastTakesTheTap
)
{
  const std::vector<Icon> icons{{100, 100, 10}, {140, 100, 10}, {100, 100, 10}};
  EXPECT_EQ(IconAt(icons, 120, 100, 26), 2);
  EXPECT_EQ(IconAt(icons, 100, 100, 26), 2);
}

TEST(
  GriffGroups,
  AnIconWithoutAPlaceIsNeverTapped
)
{
  const float none = std::numeric_limits<float>::quiet_NaN();
  const std::vector<Icon> icons{{none, 100, 10}, {100, none, 10}};
  EXPECT_EQ(IconAt(icons, 100, 100, 26), -1);
}

TEST(
  GriffGroups,
  WithTroopsSelectedAnIconTakesATapOnlyWithinFafsPickForThem
)
{
  // A phone's picture: the tap help 26 pixels, FAF's pick with troops selected 21 (2 mm), an icon's disc 10.
  const std::vector<Icon> icons{{100, 100, 10}};
  EXPECT_EQ(IconReach(false, 26, 21), 26.0f);
  EXPECT_EQ(IconReach(true, 26, 21), 21.0f);
  // Nothing selected that takes orders: the tap help's reach beside the disc.
  EXPECT_EQ(IconAt(icons, 135, 100, IconReach(false, 26, 21)), 0);
  // Troops selected: a tap 35 pixels from the middle is a move beside the group, 31 still the icon's.
  EXPECT_EQ(IconAt(icons, 135, 100, IconReach(true, 26, 21)), -1);
  EXPECT_EQ(IconAt(icons, 131, 100, IconReach(true, 26, 21)), 0);
}

TEST(
  GriffGroups,
  AnEnemyUnderTheCursorKeepsTheOrderOfATapOnAnIcon
)
{
  EXPECT_TRUE(IconTakesTap(false, false));
  EXPECT_TRUE(IconTakesTap(true, false));
  // Nothing selected that takes orders: the icon selects, whatever stands there.
  EXPECT_TRUE(IconTakesTap(false, true));
  // Troops selected and another's unit under FAF's cursor: the tap's order (an attack) goes on it.
  EXPECT_FALSE(IconTakesTap(true, true));
}

TEST(
  GriffGroups,
  AGesturesOrderSaysWhereItsUnitsWereBefore
)
{
  Book book;
  book.Made(30, 1);
  book.Made(31, 1);
  book.Ordered(4, {10, 11});
  const std::vector<Earlier> moved = book.Ordered(5, {11, 30, 50});
  EXPECT_EQ(moved.size(), std::size_t{3});
  EXPECT_TRUE(moved[0].held && moved[0].unit == 11 && moved[0].origin == (Origin{false, 4}));
  EXPECT_TRUE(moved[1].held && moved[1].unit == 30 && moved[1].origin == (Origin{true, 1}));
  EXPECT_FALSE(moved[2].held && moved[2].unit == 50);
  // The gesture's next order (a route's next waypoint) moves nobody.
  EXPECT_TRUE(book.Ordered(5, {11, 30, 50}).empty());
}

TEST(
  GriffGroups,
  AnUndoPutsTheGesturesUnitsBackInTheirGroups
)
{
  Book book;
  book.Made(30, 1);
  book.Made(31, 1);
  book.Ordered(4, {10, 11, 12});
  const std::vector<Earlier> earlier = book.Ordered(5, {12, 30, 50});
  EXPECT_TRUE(Groups(book) == (Units{{10, 11}, {12, 30, 50}}));
  book.Undone({5}, earlier);
  EXPECT_TRUE(Groups(book) == (Units{{10, 11, 12}, {31, 30}}));
  // A unit that was in no group is in none again.
  EXPECT_FALSE(book.Holds(50));
}

TEST(
  GriffGroups,
  AnUndoLeavesUnitsAnotherGestureOrderedSince
)
{
  Book book;
  book.Ordered(4, {10, 11, 12});
  const std::vector<Earlier> earlier = book.Ordered(5, {11, 12});
  book.Ordered(6, {12, 13});
  book.Gone(11);
  book.Undone({5}, earlier);
  EXPECT_TRUE(Groups(book) == (Units{{12, 13}}));
  EXPECT_FALSE(book.Holds(11));
  EXPECT_TRUE(book.Holds(10));
}

TEST(
  GriffGroups,
  TheLaddersAttackMoveIsUndoneWithItsMove
)
{
  Book book;
  book.Ordered(4, {10, 11});
  // The move's watch, then the attack-move's, which joins the move's record.
  std::vector<Earlier> earlier = book.Ordered(5, {10, 11});
  const std::vector<Earlier> attack = book.Ordered(6, {10, 11});
  earlier.insert(earlier.end(), attack.begin(), attack.end());
  book.Undone({5, 6}, earlier);
  EXPECT_TRUE(Groups(book) == (Units{{10, 11}}));
  EXPECT_TRUE(book.UnitsByOrigin().count(Origin{false, 4}) == 1);
}

TEST(
  GriffGroups,
  AFactorysUnitsOfOneKindAreOneRun
)
{
  const Kind tank;
  Runs runs;
  runs.Ordered(1);
  runs.Building(1, 30);
  // Not finished yet: no run.
  EXPECT_EQ(runs.Built(), (std::vector<int>{30}));
  const std::uint32_t first = runs.Finished(30, &tank);
  EXPECT_TRUE(first != 0);
  runs.Building(1, 31);
  EXPECT_EQ(runs.Finished(31, &tank), first);
  runs.Building(1, 32);
  EXPECT_EQ(runs.Finished(32, &tank), first);
  EXPECT_TRUE(runs.Built().empty());
}

TEST(
  GriffGroups,
  AnotherKindBeginsAFactorysNextRun
)
{
  const Kind tank;
  const Kind scout;
  Runs runs;
  runs.Ordered(1);
  runs.Building(1, 30);
  const std::uint32_t tanks = runs.Finished(30, &tank);
  runs.Building(1, 31);
  const std::uint32_t scouts = runs.Finished(31, &scout);
  runs.Building(1, 32);
  const std::uint32_t tanksAgain = runs.Finished(32, &tank);
  EXPECT_TRUE(tanks != scouts);
  EXPECT_TRUE(tanksAgain != tanks);
  EXPECT_TRUE(tanksAgain != scouts);
}

TEST(
  GriffGroups,
  ARepeatingQueueIsOneRunPerKind
)
{
  // FAF's repeat build puts each finished order back at the queue's end: the queue never runs empty.
  const Kind tank;
  const Kind scout;
  Runs runs;
  runs.Ordered(1);
  std::vector<std::uint32_t> made;
  int unit = 30;
  for (int round = 0; round < 3; ++round) {
    runs.Building(1, unit);
    made.push_back(runs.Finished(unit++, &tank));
  }
  EXPECT_TRUE(made[0] == made[1] && made[1] == made[2]);
  // A repeated queue of two kinds: each change of kind begins a run, as FAF's construction panel shows each entry.
  runs.Building(1, unit);
  const std::uint32_t scouts = runs.Finished(unit++, &scout);
  runs.Building(1, unit);
  const std::uint32_t tanks = runs.Finished(unit++, &tank);
  EXPECT_TRUE(scouts != made[0]);
  EXPECT_TRUE(tanks != scouts && tanks != made[0]);
}

TEST(
  GriffGroups,
  AnEmptyQueueEndsTheRunAfterItsLastUnit
)
{
  const Kind tank;
  Runs runs;
  runs.Ordered(1);
  runs.Building(1, 30);
  const std::uint32_t first = runs.Finished(30, &tank);
  runs.Building(1, 31);
  // The sync shows the queue empty a frame before the last unit is finished: that unit is still the run's.
  runs.Emptied(1);
  EXPECT_EQ(runs.Finished(31, &tank), first);
  // The next order of the same kind is a run of its own.
  runs.Building(1, 32);
  const std::uint32_t next = runs.Finished(32, &tank);
  EXPECT_TRUE(next != 0 && next != first);
}

TEST(
  GriffGroups,
  AQueueEmptyAsItsLastUnitIsFinishedEndsTheRun
)
{
  const Kind tank;
  Runs runs;
  runs.Ordered(1);
  runs.Building(1, 30);
  const std::uint32_t first = runs.Finished(30, &tank);
  runs.Building(1, 31);
  EXPECT_EQ(runs.Finished(31, &tank), first);
  runs.Emptied(1);
  runs.Emptied(1);
  runs.Building(1, 32);
  EXPECT_TRUE(runs.Finished(32, &tank) != first);
}

TEST(
  GriffGroups,
  AUnitThatWentCountsForNoRunAndChangesNone
)
{
  const Kind tank;
  Runs runs;
  runs.Ordered(1);
  runs.Building(1, 30);
  const std::uint32_t first = runs.Finished(30, &tank);
  runs.Building(1, 31);
  EXPECT_EQ(runs.Finished(31, nullptr), std::uint32_t{0});
  runs.Building(1, 32);
  EXPECT_EQ(runs.Finished(32, &tank), first);
}

TEST(
  GriffGroups,
  OnlyTheFactoriesGivenBuildsHaveRuns
)
{
  const Kind tank;
  Runs runs;
  runs.Building(1, 30);
  EXPECT_TRUE(runs.Built().empty());
  EXPECT_EQ(runs.Finished(30, &tank), std::uint32_t{0});
  runs.Ordered(1);
  runs.Ordered(2);
  EXPECT_EQ(runs.Factories().size(), std::size_t{2});
  runs.Building(1, 31);
  runs.Gone(1);
  // A factory that went leaves its unit to no run.
  EXPECT_EQ(runs.Finished(31, &tank), std::uint32_t{0});
  EXPECT_EQ(runs.Factories(), (std::vector<int>{2}));
  runs.Clear();
  EXPECT_TRUE(runs.Factories().empty());
}
