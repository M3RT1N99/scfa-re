// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
// Added in our engine implementation: the record of a driver's pipeline builds (scfa/gal/PipelineBuildWatch.h).

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "scfa/gal/PipelineBuildWatch.h"

using scfa::gal::PipelineBuildWatch;
using scfa::gal::PipelineBuildWay;

namespace
{
  const std::string kTree = "1a2b-3c4d-0-0 mesh.fx VertexNormalVS() NormalMappedPS(true) - - 23 0";
  const std::string kWater = "5e6f-7a8b-0-0 water2.fx WaterVS() WaterPS() - - 3 0";

  class PipelineBuildWatchTest : public testing::Test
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

    /** A run that ends while the driver builds `line`. */
    void RunThatEndsIn(
      const std::string& line
    ) const
    {
      PipelineBuildWatch run;
      run.Open(mPath, "driver 1");
      run.Begin(line, 0U);
    }

    const std::string mPath = (std::filesystem::path(testing::TempDir()) / "scfa_pipeline_builds_test.txt").string();
  };
} // namespace

TEST_F(
  PipelineBuildWatchTest,
  ABuildThatComesBackLeavesNothing
)
{
  {
    PipelineBuildWatch run;
    EXPECT_TRUE(run.Open(mPath, "driver 1").empty());
    run.Begin(kTree, 0U);
    run.Begin(kWater, 0U);
    run.End(kTree);
    run.End(kWater);
  }
  PipelineBuildWatch next;
  EXPECT_TRUE(next.Open(mPath, "driver 1").empty());
  EXPECT_EQ(next.WayFor(kTree), PipelineBuildWay::Normal);
}

TEST_F(
  PipelineBuildWatchTest,
  ARunThatEndsInABuildTakesTheOptimizerThenThePipeline
)
{
  RunThatEndsIn(kTree);
  {
    PipelineBuildWatch second;
    EXPECT_EQ(second.Open(mPath, "driver 1"), std::vector<std::string>{kTree});
    EXPECT_EQ(second.WayFor(kTree), PipelineBuildWay::Unoptimized);
    EXPECT_EQ(second.WayFor(kWater), PipelineBuildWay::Normal);
  }
  {
    PipelineBuildWatch quiet; // nothing new since
    EXPECT_TRUE(quiet.Open(mPath, "driver 1").empty());
    EXPECT_EQ(quiet.WayFor(kTree), PipelineBuildWay::Unoptimized);
  }
  RunThatEndsIn(kTree);
  PipelineBuildWatch last;
  EXPECT_EQ(last.Open(mPath, "driver 1"), std::vector<std::string>{kTree});
  EXPECT_EQ(last.WayFor(kTree), PipelineBuildWay::Never);
}

TEST_F(
  PipelineBuildWatchTest,
  TheSameCodeCountsTogether
)
{
  RunThatEndsIn(kTree);
  PipelineBuildWatch next;
  next.Open(mPath, "driver 1");
  const std::string same = " mesh.fx VertexNormalVS() NormalMappedPS(true) - - 24 44 1";
  EXPECT_EQ(next.WayFor("1a2b-3c4d-0-0" + same), PipelineBuildWay::Unoptimized);
  EXPECT_EQ(next.WayFor("1a2b-3c4e-0-0" + same), PipelineBuildWay::Normal); // the engine or the game changed the shader
}

TEST_F(
  PipelineBuildWatchTest,
  AnotherDriverStartsAnew
)
{
  RunThatEndsIn(kTree);
  PipelineBuildWatch updated;
  EXPECT_TRUE(updated.Open(mPath, "driver 2").empty());
  EXPECT_EQ(updated.WayFor(kTree), PipelineBuildWay::Normal);
}

TEST_F(
  PipelineBuildWatchTest,
  ABuildThatTakesTheMemoryIsBlamedOnceEvenWhenTheRunEndsInIt
)
{
  {
    PipelineBuildWatch run;
    run.Open(mPath, "driver 1");
    run.Begin(kTree, 100U);
    EXPECT_EQ(run.Look(99U + PipelineBuildWatch::kTooMuchMemory), "");
    EXPECT_EQ(run.Look(100U + PipelineBuildWatch::kTooMuchMemory), kTree);
    EXPECT_EQ(run.Look(200U + PipelineBuildWatch::kTooMuchMemory), ""); // said once
    run.Blame(kTree);                                                   // the driver gave up as well
  }
  PipelineBuildWatch next;
  EXPECT_TRUE(next.Open(mPath, "driver 1").empty());
  EXPECT_EQ(next.WayFor(kTree), PipelineBuildWay::Unoptimized);
}

TEST_F(
  PipelineBuildWatchTest,
  ABuildThatTakesTheMemoryAndComesBackIsNotBlamed
)
{
  {
    PipelineBuildWatch run;
    run.Open(mPath, "driver 1");
    run.Begin(kTree, 0U);
    EXPECT_EQ(run.Look(PipelineBuildWatch::kTooMuchMemory), kTree);
    EXPECT_EQ(run.WayFor(kTree), PipelineBuildWay::Unoptimized); // while the run may still end in it
    run.End(kTree);
    EXPECT_EQ(run.WayFor(kTree), PipelineBuildWay::Normal);
  }
  PipelineBuildWatch next;
  EXPECT_TRUE(next.Open(mPath, "driver 1").empty());
  EXPECT_EQ(next.WayFor(kTree), PipelineBuildWay::Normal);
}

TEST_F(
  PipelineBuildWatchTest,
  ABuildBlamedForItsMemoryThatFailsStaysBlamedWhenTheRetryComesBack
)
{
  {
    PipelineBuildWatch run;
    run.Open(mPath, "driver 1");
    run.Begin(kTree, 0U);
    EXPECT_EQ(run.Look(PipelineBuildWatch::kTooMuchMemory), kTree);
    run.Blame(kTree); // the driver failed it; the build without the optimizer then came back
    run.End(kTree);
    EXPECT_EQ(run.WayFor(kTree), PipelineBuildWay::Unoptimized);
  }
  PipelineBuildWatch next;
  EXPECT_TRUE(next.Open(mPath, "driver 1").empty());
  EXPECT_EQ(next.WayFor(kTree), PipelineBuildWay::Unoptimized);
}

TEST_F(
  PipelineBuildWatchTest,
  ARecordThatToldShadersByNameIsNotRead
)
{
  {
    std::ofstream old(mPath, std::ios::binary);
    old << "driver driver 1\n"
        << "building mesh.fx VertexNormalVS() NormalMappedPS(true) - - 23 0\n"
        << "failed 2 mesh.fx VertexNormalVS() NormalMappedPS(true) -\n";
  }
  {
    PipelineBuildWatch run;
    EXPECT_TRUE(run.Open(mPath, "driver 1").empty());
    EXPECT_EQ(run.WayFor("mesh.fx VertexNormalVS() NormalMappedPS(true) - - 23 0"), PipelineBuildWay::Normal);
    run.Begin(kTree, 0U);
    run.End(kTree);
  }
  std::ifstream file(mPath, std::ios::binary);
  std::string first;
  std::string rest;
  std::getline(file, first);
  EXPECT_EQ(first, "shaders by code, driver driver 1");
  EXPECT_FALSE(std::getline(file, rest)); // the old lines are gone
}

TEST_F(
  PipelineBuildWatchTest,
  TheMemoryOfSeveralBuildsIsNobodys
)
{
  PipelineBuildWatch run;
  run.Open(mPath, "driver 1");
  run.Begin(kTree, 0U);
  run.Begin(kWater, 0U);
  EXPECT_EQ(run.Look(2U * PipelineBuildWatch::kTooMuchMemory), "");
  EXPECT_EQ(run.WayFor(kTree), PipelineBuildWay::Normal);
}

TEST_F(
  PipelineBuildWatchTest,
  KeepsNoFileWithoutAPath
)
{
  PipelineBuildWatch run;
  EXPECT_TRUE(run.Open({}, "driver 1").empty());
  run.Begin(kTree, 0U);
  run.Blame(kTree);
  EXPECT_EQ(run.WayFor(kTree), PipelineBuildWay::Unoptimized);
  EXPECT_FALSE(std::filesystem::exists(mPath));
}
