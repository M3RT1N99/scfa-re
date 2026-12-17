// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
// scfa/gal/PipelineList.h (ren_PipelineList): a pipeline's line reads back as it was written, a line that isn't whole
// describes none, and the player's file takes what a draw needed and no list had, once, and doesn't grow without end.

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "scfa/gal/PipelineList.h"

namespace
{
  using scfa::gal::ListedPipeline;
  using scfa::gal::PipelineList;
  using scfa::gal::ReadPipelineLine;
  using scfa::gal::WritePipelineLine;

  ListedPipeline Tree(
    const std::uint32_t number = 23U
  )
  {
    return {"mesh.fx", {"VertexNormalVS", "NormalMappedPS", "", ""}, {number, 0U, 4294967295U}};
  }

  /** The effects of the pipelines a device would build, in order. */
  std::vector<std::string> Effects(
    PipelineList& list
  )
  {
    std::vector<std::string> effects;
    for (; list.Next() != nullptr; list.Drop()) {
      effects.push_back(list.Next()->effect);
    }
    return effects;
  }

  class PipelineListTest : public testing::Test
  {
  protected:
    void SetUp() override
    {
      std::filesystem::remove(mPath);
    }
    void TearDown() override
    {
      std::filesystem::remove(mPath);
    }
    [[nodiscard]] std::string OwnFile() const
    {
      std::ifstream file(mPath, std::ios::binary);
      return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    }

    const std::string mPath = (std::filesystem::path(testing::TempDir()) / "scfa_pipeline_list_test.txt").string();
  };
} // namespace

TEST(
  PipelineLineTest,
  ReadsBackWhatItWrote
)
{
  const std::string line = WritePipelineLine(Tree());
  EXPECT_EQ(line, "mesh.fx VertexNormalVS NormalMappedPS - - 23 0 4294967295");
  EXPECT_EQ(ReadPipelineLine(line), Tree());
}

TEST(
  PipelineLineTest,
  IgnoresCommentsAndBrokenLines
)
{
  for (const char* const line : {
         "",
         "# mesh.fx VertexNormalVS NormalMappedPS - - 23",
         "mesh.fx",
         "mesh.fx VertexNormalVS NormalMappedPS -",
         "mesh.fx VertexNormalVS NormalMappedPS - - 23 x",
         "mesh.fx VertexNormalVS NormalMappedPS - - 23 4294967296",
         "mesh.fx VertexNormalVS NormalMappedPS - - 23 -1",
       }) {
    EXPECT_FALSE(ReadPipelineLine(line).has_value()) << line;
  }
}

TEST_F(
  PipelineListTest,
  TakesTheGamesListThenThePlayersWithoutItsDoubles
)
{
  std::ofstream(mPath, std::ios::binary) << "terrain.fx TerrainVS TerrainPS - - 1\n"
                                         << "sky.fx SkyVS SkyPS - - 2\n"
                                         << "ui.fx cut sho"; // the process ended here
  PipelineList list;
  list.Open("# the game's\r\nterrain.fx TerrainVS TerrainPS - - 1\r\nwater2.fx WaterVS WaterPS - - 7\r\n", mPath);
  EXPECT_EQ(Effects(list), (std::vector<std::string>{"terrain.fx", "water2.fx", "sky.fx"}));
}

TEST_F(
  PipelineListTest,
  PutsAPostponedPipelineBehindTheOthers
)
{
  PipelineList list;
  list.Open("a.fx V P - - 1\nb.fx V P - - 1\nc.fx V P - - 1\n", {});
  list.Postpone();
  EXPECT_EQ(Effects(list), (std::vector<std::string>{"b.fx", "c.fx", "a.fx"}));
}

TEST_F(
  PipelineListTest,
  KeepsWhatItSetAsideUntilItIsTakenBack
)
{
  PipelineList list;
  list.Open("a.fx V P - - 1\nb.fx V P - - 1\nc.fx V P - - 1\n", {});
  list.SetAside();
  list.Drop();
  ASSERT_NE(list.Next(), nullptr);
  EXPECT_EQ(list.Next()->effect, "c.fx");
  list.TakeBack();
  list.TakeBack(); // not twice
  EXPECT_EQ(Effects(list), (std::vector<std::string>{"c.fx", "a.fx"}));
}

TEST_F(
  PipelineListTest,
  WritesWhatADrawNeededOnce
)
{
  PipelineList list;
  list.Open(WritePipelineLine(Tree(1U)) + "\n", mPath);
  list.Add(Tree(1U)); // the game's list has it
  EXPECT_FALSE(std::filesystem::exists(mPath));
  list.Add(Tree(2U));
  list.Add(Tree(2U));
  EXPECT_EQ(OwnFile(), WritePipelineLine(Tree(2U)) + "\n");

  PipelineList next;
  next.Open({}, mPath);
  ASSERT_NE(next.Next(), nullptr);
  EXPECT_EQ(*next.Next(), Tree(2U));
}

TEST_F(
  PipelineListTest,
  DropsTheOlderHalfOfAFullFile
)
{
  {
    std::ofstream file(mPath, std::ios::binary);
    for (std::uint32_t number = 1000U; number <= 1000U + PipelineList::kMaxOwnPipelines; ++number) {
      file << WritePipelineLine(Tree(number)) << '\n';
    }
  }
  PipelineList list;
  list.Open({}, mPath);
  ASSERT_NE(list.Next(), nullptr);
  EXPECT_EQ(list.Next()->state.front(), 1000U + PipelineList::kMaxOwnPipelines / 2U + 1U);
  EXPECT_EQ(Effects(list).size(), PipelineList::kMaxOwnPipelines / 2U);

  PipelineList next;
  next.Open({}, mPath);
  EXPECT_EQ(Effects(next).size(), PipelineList::kMaxOwnPipelines / 2U);
}
