// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
// Where an engineer stands to build its queued buildings (src/moho/unit/tasks/BuildReach.h,
// EScfaSimFix::BuildFromReach).

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <vector>

#include "moho/unit/tasks/BuildReach.h"

namespace
{
  using moho::buildreach::Site;
  using moho::buildreach::Spot;
  using moho::buildreach::SpotsFor;

  constexpr std::int32_t kSize = 1; // a T1 engineer's footprint

  /** A `skirt` cells wide building at (x, z) for a T1 engineer: build distance 5, its own size 1 and the skirt. */
  [[nodiscard]] Site Building(
    const float x,
    const float z,
    const float skirt
  )
  {
    const float half = skirt * 0.5f;
    return {x, z, 5.0f + 1.0f + skirt, {x - half, z - half, x + half, z + half}};
  }

  [[nodiscard]] float Centre(
    const std::int16_t cell
  )
  {
    return static_cast<float>(cell) + 0.5f;
  }

  [[nodiscard]] float DistanceTo(
    const Spot& spot,
    const Site& site
  )
  {
    return std::hypot(Centre(spot.cell.x) - site.x, Centre(spot.cell.z) - site.z);
  }
} // namespace

TEST(
  BuildReach,
  OneBuildingIsBuiltFromTheEdgeOfTheRangeOnTheEngineersSide
)
{
  const std::vector<Site> sites{Building(100.0f, 100.0f, 8.0f)};
  const std::vector<Spot> spots = SpotsFor(sites, 60.0f, 100.0f, kSize, kSize);
  ASSERT_FALSE(spots.empty());
  EXPECT_EQ(spots.front().sites, 1);
  EXPECT_LT(Centre(spots.front().cell.x), 88.0f);
  EXPECT_NEAR(Centre(spots.front().cell.z), 100.0f, 1.0f);
  for (const Spot& spot : spots) {
    EXPECT_LE(DistanceTo(spot, sites.front()), sites.front().reach - moho::buildreach::kReachMargin);
  }
}

TEST(
  BuildReach,
  ARowIsBuiltFromTheSpotThatReachesMostOfItInItsOrder
)
{
  std::vector<Site> row;
  for (int i = 0; i < 20; ++i) {
    row.push_back(Building(100.0f + (2.0f * static_cast<float>(i)), 100.0f, 2.0f));
  }
  const std::vector<Spot> spots = SpotsFor(row, 85.0f, 90.0f, kSize, kSize);
  ASSERT_FALSE(spots.empty());
  const Spot& best = spots.front();
  // Alone, the nearest edge of the first one's range reaches one or two.
  EXPECT_GE(best.sites, 4);
  for (std::int32_t i = 0; i < best.sites; ++i) {
    EXPECT_LE(DistanceTo(best, row[static_cast<std::size_t>(i)]), row[static_cast<std::size_t>(i)].reach);
  }
  // Two buildings it can't reach together: it goes to the first, however near the second one is.
  const std::vector<Site> apart{Building(100.0f, 100.0f, 2.0f), Building(60.0f, 100.0f, 2.0f)};
  const std::vector<Spot> first = SpotsFor(apart, 60.0f, 90.0f, kSize, kSize);
  ASSERT_FALSE(first.empty());
  EXPECT_EQ(first.front().sites, 1);
  EXPECT_LE(DistanceTo(first.front(), apart.front()), apart.front().reach);
}

TEST(
  BuildReach,
  TheFirstBuildingIsNotReachedLaterForTheOnesBehindIt
)
{
  // A factory and six power plants behind it: the spot that reaches the most of them lies beyond the factory.
  std::vector<Site> sites{Building(100.0f, 100.0f, 8.0f)};
  for (int i = 0; i < 6; ++i) {
    sites.push_back(Building(105.0f, 95.0f + (2.0f * static_cast<float>(i)), 2.0f));
  }
  const std::vector<Spot> spots = SpotsFor(sites, 70.0f, 100.0f, kSize, kSize);
  ASSERT_FALSE(spots.empty());
  const float edge = 26.0f; // from 70 to the factory's skirt at 96, where the engineer would walk without this
  EXPECT_LE(std::hypot(Centre(spots.front().cell.x) - 70.0f, Centre(spots.front().cell.z) - 100.0f), edge);
  // Of the ones within that way it is the best one, and no spot beyond comes before one of them.
  std::int32_t most = 0;
  bool beyond = false;
  for (const Spot& spot : spots) {
    const bool onTheWay = spot.distanceSq <= edge * edge;
    EXPECT_FALSE(onTheWay && beyond);
    beyond = beyond || !onTheWay;
    most = onTheWay ? std::max(most, spot.sites) : most;
  }
  EXPECT_EQ(spots.front().sites, most);
  EXPECT_TRUE(beyond);
  EXPECT_GT(std::ranges::max(spots, {}, &Spot::sites).sites, most);

  // On the building's own place every spot is further away than its edge: the nearest one, whatever else it reaches.
  const std::vector<Spot> off = SpotsFor(sites, 100.0f, 100.0f, kSize, kSize);
  ASSERT_FALSE(off.empty());
  for (const Spot& spot : off) {
    EXPECT_GE(spot.distanceSq, off.front().distanceSq);
  }
}

TEST(
  BuildReach,
  ATreeOnALaterPlaceIsAStepThatTheSpotHasToReach
)
{
  // Two factories, and a tree on the far side of the second one, which the engineer reaches less far than a building.
  const Site tree{113.0f, 100.0f, 5.0f + 1.0f + 1.0f, {113.0f, 100.0f, 113.0f, 100.0f}};
  const std::vector<Site> sites{Building(100.0f, 100.0f, 8.0f), tree, Building(108.0f, 100.0f, 8.0f)};
  for (const Spot& spot : SpotsFor(sites, 70.0f, 100.0f, kSize, kSize)) {
    EXPECT_EQ(spot.sites > 1, DistanceTo(spot, tree) <= tree.reach - moho::buildreach::kReachMargin);
  }
}

TEST(
  BuildReach,
  TheSpotIsOnNoneOfTheQueuedPlaces
)
{
  // Four storages round an extractor, and a building behind them that is out of reach but in the way.
  const std::vector<Site> sites{
    Building(102.0f, 100.0f, 2.0f),
    Building(100.0f, 102.0f, 2.0f),
    Building(98.0f, 100.0f, 2.0f),
    Building(100.0f, 98.0f, 2.0f),
    Building(88.0f, 100.0f, 8.0f),
  };
  const std::vector<Spot> spots = SpotsFor(sites, 80.0f, 100.0f, kSize, kSize);
  ASSERT_FALSE(spots.empty());
  EXPECT_GE(spots.front().sites, 4);
  for (const Spot& spot : spots) {
    for (const Site& site : sites) {
      const float x = static_cast<float>(spot.cell.x);
      const float z = static_cast<float>(spot.cell.z);
      EXPECT_FALSE(x + 1.0f > site.skirt.x0 && x < site.skirt.x1 && z + 1.0f > site.skirt.z0 && z < site.skirt.z1)
        << x << ", " << z;
    }
  }
}

TEST(
  BuildReach,
  NothingToStandOnGivesNoSpot
)
{
  EXPECT_TRUE(SpotsFor({}, 0.0f, 0.0f, kSize, kSize).empty());
  Site without = Building(100.0f, 100.0f, 2.0f);
  without.reach = 0.5f;
  const std::vector<Site> sites{without};
  EXPECT_TRUE(SpotsFor(sites, 90.0f, 100.0f, kSize, kSize).empty());
}
