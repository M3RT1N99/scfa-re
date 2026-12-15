// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
// Engine addition (issue #480): a stroke's waypoints, what lifting it gives and what the screen says of it (the touch
// scheme Griff, src/platform/touch/Stroke.h).

#include <cmath>
#include <vector>

#include "platform/touch/Stroke.h"

#include <gtest/gtest.h>

namespace
{
  namespace stroke = platform::touch::stroke;

  struct StrokeFixture : ::testing::Test
  {
    float outX[8] = {};
    float outY[8] = {};

    int Waypoints(
      const std::vector<float>& points,
      const float step
    )
    {
      std::vector<float> xs;
      std::vector<float> ys;
      for (std::size_t at = 0; at + 1 < points.size(); at += 2) {
        xs.push_back(points[at]);
        ys.push_back(points[at + 1]);
      }
      return stroke::Waypoints(xs.data(), ys.data(), static_cast<int>(xs.size()), step, 5, outX, outY, 8);
    }
  };

  /// A stroke of these points, a mm 10 pixels, classified.
  int Classify(
    const std::vector<float>& points
  )
  {
    std::vector<float> xs;
    std::vector<float> ys;
    for (std::size_t at = 0; at + 1 < points.size(); at += 2) {
      xs.push_back(points[at]);
      ys.push_back(points[at + 1]);
    }
    return stroke::Classify(xs.data(), ys.data(), static_cast<int>(xs.size()), 10);
  }
} // namespace

TEST_F(
  StrokeFixture,
  StrokeAboutOneEveryStepEndingOnTheEndWithoutTheStart
)
{
  EXPECT_EQ(Waypoints({0, 0, 50, 0, 100, 0}, 30), 3);
  EXPECT_NEAR(outX[0], 33.333f, 0.01f);
  EXPECT_NEAR(outX[1], 66.667f, 0.01f);
  EXPECT_NEAR(outX[2], 100, 0.01f);
}

TEST_F(
  StrokeFixture,
  StrokeAShortStrokeIsOnlyItsEnd
)
{
  EXPECT_EQ(Waypoints({0, 0, 10, 0}, 30), 1);
  EXPECT_NEAR(outX[0], 10, 0);
}

TEST_F(
  StrokeFixture,
  StrokeACornerStaysAWaypointHoweverLongTheStep
)
{
  EXPECT_EQ(Waypoints({0, 0, 40, 0, 40, 40}, 300), 2);
  EXPECT_NEAR(outX[0], 40, 0);
  EXPECT_NEAR(outY[0], 0, 0);
  EXPECT_NEAR(outY[1], 40, 0);
}

TEST_F(
  StrokeFixture,
  StrokeAWobbleWithinTheToleranceIsNoCorner
)
{
  EXPECT_EQ(Waypoints({0, 0, 50, 3, 100, 0}, 300), 1);
  EXPECT_NEAR(outX[0], 100, 0);
}

TEST_F(
  StrokeFixture,
  StrokeTooLittleRoomStillEndsOnTheEnd
)
{
  EXPECT_EQ(Waypoints({0, 0, 1000, 0}, 10), 8);
  EXPECT_NEAR(outX[7], 1000, 0);
}

TEST_F(
  StrokeFixture,
  StrokeNoStrokeNoWaypoints
)
{
  EXPECT_EQ(Waypoints({5, 5}, 30), 0);
}

TEST(
  TouchStroke,
  StrokeAStrokeThatEndsEightMillimetresAwayOrMoreIsARoute
)
{
  EXPECT_EQ(Classify({0, 0, 80, 0}), stroke::kRoute);
  EXPECT_EQ(Classify({0, 0, 300, 0, 300, 300, 0, 80}), stroke::kRoute);
}

TEST(
  TouchStroke,
  StrokeALoopLongerThanFortyMillimetresIsAPatrol
)
{
  // 40.2 mm out and back, ending 7.9 mm from its start; 39.2 mm is a stroke taken back.
  EXPECT_EQ(Classify({0, 0, 240, 0, 240, 1, 79, 0}), stroke::kPatrol);
  EXPECT_EQ(Classify({0, 0, 235, 0, 235, 1, 79, 0}), stroke::kCancel);
}

TEST(
  TouchStroke,
  StrokeAStrokeOfOnePointGivesNothing
)
{
  EXPECT_EQ(Classify({5, 5}), stroke::kCancel);
}

TEST(
  TouchStroke,
  StrokeTheLabelSaysWhatTheEndIsOnInTheMockupsOrder
)
{
  const int engineers = stroke::kEndEngineers;
  const int attackMove = stroke::kEndAttackMove;
  // A panel or the minimap first, whatever the stroke is.
  EXPECT_EQ(stroke::Meaning(stroke::kEndPanel, stroke::kPatrol), stroke::kSaysCancel);
  EXPECT_EQ(stroke::Meaning(stroke::kEndMinimap | attackMove, stroke::kCancel), stroke::kSaysMinimap);
  // Then a loop: taken back, or a patrol where FAF offers one; not yet known, a patrol too.
  EXPECT_EQ(stroke::Meaning(stroke::kEndAttack, stroke::kCancel), stroke::kSaysCancel);
  EXPECT_EQ(stroke::Meaning(stroke::kEndMove | stroke::kEndPatrolOffered, stroke::kPatrol), stroke::kSaysPatrol);
  EXPECT_EQ(stroke::Meaning(0, stroke::kPatrol), stroke::kSaysPatrol);
  // For factories alone a loop is their rally route.
  EXPECT_EQ(stroke::Meaning(stroke::kEndMove, stroke::kPatrol), stroke::kSaysRoute);
  // Then FAF's order there: an attack before the attack-move FAF's button armed, and that before an assist.
  EXPECT_EQ(stroke::Meaning(stroke::kEndAttack | attackMove, stroke::kRoute), stroke::kSaysAttack);
  EXPECT_EQ(stroke::Meaning(stroke::kEndGuard | engineers | attackMove, stroke::kRoute), stroke::kSaysAttackMove);
  EXPECT_EQ(stroke::Meaning(stroke::kEndMove | attackMove, stroke::kRoute), stroke::kSaysAttackMove);
  EXPECT_EQ(stroke::Meaning(stroke::kEndGuard | engineers, stroke::kRoute), stroke::kSaysAssist);
  EXPECT_EQ(stroke::Meaning(stroke::kEndRepair | engineers, stroke::kRoute), stroke::kSaysAssist);
  EXPECT_EQ(stroke::Meaning(stroke::kEndGuard, stroke::kRoute), stroke::kSaysGuard);
  EXPECT_EQ(stroke::Meaning(stroke::kEndReclaim | engineers, stroke::kRoute), stroke::kSaysReclaim);
  EXPECT_EQ(stroke::Meaning(stroke::kEndCapture | engineers, stroke::kRoute), stroke::kSaysCapture);
  EXPECT_EQ(stroke::Meaning(stroke::kEndOther, stroke::kRoute), stroke::kSaysOrder);
  EXPECT_EQ(stroke::Meaning(stroke::kEndMove | engineers, stroke::kRoute), stroke::kSaysRoute);
  EXPECT_EQ(stroke::Meaning(0, stroke::kRoute), stroke::kSaysRoute);
}

TEST(
  TouchStroke,
  StrokeTheHandlesRestSaysFafsDistributeOrdersWhateverItsEndIsOn
)
{
  // The finger is on the handle, over the map beside the group: what FAF's right click there would order counts for
  // nothing.
  EXPECT_EQ(stroke::Meaning(0, stroke::kDistribute), stroke::kSaysDistribute);
  EXPECT_EQ(stroke::Meaning(stroke::kEndMove | stroke::kEndAttackMove, stroke::kDistribute), stroke::kSaysDistribute);
  EXPECT_EQ(stroke::Meaning(stroke::kEndPanel, stroke::kDistribute), stroke::kSaysDistribute);
  // No stroke's shape gives it.
  EXPECT_EQ(Classify({0, 0, 5, 0}), stroke::kCancel);
}

TEST(
  TouchStroke,
  StrokeTheLengthIsAlongThePoints
)
{
  const float xs[] = {0, 30, 30};
  const float ys[] = {0, 0, 40};
  EXPECT_NEAR(stroke::Length(xs, ys, 3), 70, 1e-9);
  EXPECT_NEAR(stroke::Length(xs, ys, 2), 30, 1e-9);
}
