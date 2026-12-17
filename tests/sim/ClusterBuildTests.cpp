// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
#include "scfa/core/algorithms/Cluster.h"

#include <gtest/gtest.h>

#include <utility>
#include <vector>

namespace
{
  // Open interior, every other cell open along each border: five runs per edge, 20 boundary contacts before
  // duplicates are removed, more than the 16 the node list holds inline.
  scfa::HaStar::OccupationData AlternatingBorderWindow()
  {
    scfa::HaStar::OccupationData data{};
    for (int z = 0; z < 9; ++z) {
      if (z == 0 || z == 8) {
        data.mRows[z] = 0x155u; // x = 0, 2, 4, 6, 8
      } else if (z % 2 == 0) {
        data.mRows[z] = 0x1FFu; // whole row, both border cells open
      } else {
        data.mRows[z] = 0x0FEu; // interior only, both border cells closed
      }
    }
    return data;
  }
} // namespace

// The node list grows past its inline storage while the contacts are collected (a crash in replays before the fix).
TEST(
  ClusterBuild,
  MoreBoundaryContactsThanInlineNodesKeepsTheConnectedOnes
)
{
  const scfa::HaStar::Cluster cluster = scfa::HaStar::ClusterBuild(AlternatingBorderWindow());
  ASSERT_NE(cluster.mData, nullptr);

  std::vector<std::pair<int, int>> nodes;
  for (unsigned int i = 0; i < cluster.mData->mNodeCount; ++i) {
    nodes.emplace_back(cluster.mData->mNodes[i].x, cluster.mData->mNodes[i].z);
  }

  // Sorted by z, then x. The corners are collected too, but their only open neighbour is diagonal past two closed
  // cells, so no path leaves them and they are dropped as unconnected.
  const std::vector<std::pair<int, int>> expected = {
    {2, 0},
    {4, 0},
    {6, 0},
    {0, 2},
    {8, 2},
    {0, 4},
    {8, 4},
    {0, 6},
    {8, 6},
    {2, 8},
    {4, 8},
    {6, 8},
  };
  EXPECT_EQ(nodes, expected);
}
