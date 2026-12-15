// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
// Engine addition (issue #480): Griff's handle as the screen shows it (src/platform/touch/GriffHandle.h): the game's,
// kept while a stroke is drawn, gone without a game's frames.

#include "platform/touch/GriffHandle.h"

#include <gtest/gtest.h>

TEST(
  TouchGriffHandle,
  GriffHandleTheHandleIsWhereTheGamePlacedIt
)
{
  platform::touch::GriffHandle handle;
  EXPECT_TRUE(handle.Place(true, true, 100, 50));
  EXPECT_TRUE(handle.Shown());
  EXPECT_EQ(handle.X(), 100.0f);
  EXPECT_EQ(handle.Y(), 50.0f);
  EXPECT_TRUE(handle.Place(true, true, 120, 60));
  EXPECT_EQ(handle.X(), 120.0f);
  EXPECT_TRUE(handle.Place(true, false, 0, 0));
  EXPECT_FALSE(handle.Shown());
}

TEST(
  TouchGriffHandle,
  GriffHandleAStrokeKeepsTheHandleWhereItBegan
)
{
  platform::touch::GriffHandle handle;
  handle.Place(true, true, 100, 50);
  // A new stroke, then the same stroke.
  EXPECT_TRUE(handle.Stroke(true));
  EXPECT_FALSE(handle.Stroke(true));
  EXPECT_FALSE(handle.Place(true, true, 300, 80));
  EXPECT_FALSE(handle.Place(true, false, 0, 0));
  EXPECT_TRUE(handle.Shown());
  EXPECT_EQ(handle.X(), 100.0f);
  handle.Stroke(false);
  EXPECT_TRUE(handle.Place(true, true, 300, 80));
  EXPECT_EQ(handle.X(), 300.0f);
}

TEST(
  TouchGriffHandle,
  GriffHandleWithoutTheFramesThereIsNoHandleThoughAStrokeIsDrawn
)
{
  // The game ends, or a dialog takes the fingers, while a finger draws a stroke: nothing reads the frames from then on,
  // so nothing would put a kept handle away; over the score screen or the dialog there is none.
  platform::touch::GriffHandle handle;
  handle.Place(true, true, 100, 50);
  handle.Stroke(true);
  EXPECT_TRUE(handle.Place(false, false, 0, 0));
  EXPECT_FALSE(handle.Shown());
  // The dialog goes while the finger still draws: the stroke keeps what the screen shows, none, until it ends.
  EXPECT_FALSE(handle.Place(true, true, 300, 80));
  EXPECT_FALSE(handle.Shown());
  handle.Stroke(false);
  EXPECT_TRUE(handle.Place(true, true, 300, 80));
  EXPECT_TRUE(handle.Shown());
  // Placed without the frames, as a caller might say it: still none.
  EXPECT_TRUE(handle.Place(false, true, 300, 80));
  EXPECT_FALSE(handle.Shown());
}

TEST(
  TouchGriffHandle,
  GriffHandleStrokesAreNumberedInSixteenBits
)
{
  platform::touch::GriffHandle handle;
  const int first = handle.StrokeNumber();
  bool inRange = true;
  for (int stroke = 1; stroke <= 0x10000; ++stroke) {
    handle.Stroke(true);
    handle.Stroke(false);
    inRange = inRange && handle.StrokeNumber() >= 0 && handle.StrokeNumber() <= 0xFFFF;
  }
  EXPECT_TRUE(inRange);
  EXPECT_EQ(handle.StrokeNumber(), first);
}
