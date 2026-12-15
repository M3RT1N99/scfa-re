// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
// Engine addition (issue #480): the ground buildings take beside the touch scheme Griff's draft
// (src/moho/ui/GriffSkirts.h): which colour a structure's skirt shows and which of the draft's buildings it lights, by
// the rule FAF's build mode has for its build drag's meshes (CUIWorldView.cpp DrawBuildDragAdjacencyHighlights).
// Whether a building gains adjacency from a structure is the engine's (AreSkirtsAdjacent and FAF's
// OnDetectAdjacencyBonus); here each test says which do.

#include <algorithm>
#include <cstdint>
#include <initializer_list>
#include <utility>
#include <vector>

#include "moho/ui/GriffSkirts.h"

#include <gtest/gtest.h>

namespace
{
  using moho::griff::skirts::Building;
  using moho::griff::skirts::kAdjacent;
  using moho::griff::skirts::kFree;
  using moho::griff::skirts::kRefused;
  using moho::griff::skirts::Light;

  /// The draft's buildings in these colours, each at the x of its index, by which a test says which gain adjacency.
  std::vector<Building> Buildings(
    const std::initializer_list<std::uint32_t> colors
  )
  {
    std::vector<Building> buildings;
    for (const std::uint32_t color : colors) {
      Building building;
      building.x = static_cast<float>(buildings.size());
      building.color = color;
      buildings.push_back(building);
    }
    return buildings;
  }

  /// A structure that the buildings at these x gain adjacency from.
  auto Beside(
    std::vector<float> xs
  )
  {
    return [xs = std::move(xs)](const Building& building) {
      return std::find(xs.begin(), xs.end(), building.x) != xs.end();
    };
  }
} // namespace

TEST(
  GriffSkirts,
  AStructureBesideAFreePlanShowsBrightAndLightsIt
)
{
  std::vector<Building> buildings = Buildings({kFree});
  EXPECT_EQ(Light(buildings, Beside({0})), kAdjacent);
  EXPECT_EQ(buildings[0].color, kAdjacent);
}

TEST(
  GriffSkirts,
  AStructureThatNoPlanGainsFromShowsAFreePlacesColour
)
{
  std::vector<Building> buildings = Buildings({kFree, kFree});
  EXPECT_EQ(Light(buildings, Beside({})), kFree);
  EXPECT_EQ(buildings[0].color, kFree);
  EXPECT_EQ(buildings[1].color, kFree);
}

TEST(
  GriffSkirts,
  APlanOnTakenGroundLightsNothingAndIsNotAsked
)
{
  // FAF passes over a mesh in the refused colour before it asks gamemain.lua whether it gains adjacency.
  std::vector<Building> buildings = Buildings({kRefused});
  int asked = 0;
  const auto gains = [&asked](const Building&) {
    ++asked;
    return true;
  };
  EXPECT_EQ(Light(buildings, gains), kFree);
  EXPECT_EQ(buildings[0].color, kRefused);
  EXPECT_EQ(asked, 0);
}

TEST(
  GriffSkirts,
  AStructureLightsTheFirstPlanThatGainsFromItAlone
)
{
  std::vector<Building> buildings = Buildings({kRefused, kFree, kFree, kFree});
  EXPECT_EQ(Light(buildings, Beside({0, 2, 3})), kAdjacent);
  EXPECT_EQ(buildings[0].color, kRefused);
  EXPECT_EQ(buildings[1].color, kFree);
  EXPECT_EQ(buildings[2].color, kAdjacent);
  EXPECT_EQ(buildings[3].color, kFree);
}

TEST(
  GriffSkirts,
  APlanIsLitByTheFirstStructureBesideItAlone
)
{
  // Three structures beside the first plan, the second also beside the second plan: the camera's first lights the first
  // plan; the second passes over it and lights the second plan; the third, beside the first plan alone, stays in a free
  // place's colour.
  std::vector<Building> buildings = Buildings({kFree, kFree});
  EXPECT_EQ(Light(buildings, Beside({0})), kAdjacent);
  EXPECT_EQ(Light(buildings, Beside({0, 1})), kAdjacent);
  EXPECT_EQ(buildings[1].color, kAdjacent);
  EXPECT_EQ(Light(buildings, Beside({0})), kFree);
  EXPECT_EQ(buildings[0].color, kAdjacent);
}
