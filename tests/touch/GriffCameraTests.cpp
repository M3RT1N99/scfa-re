// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
// Engine addition (issue #480): which camera the touch scheme Griff's gestures move (src/moho/ui/GriffCamera.h): the
// view whose camera a finger moves, by the camera's name, and the view of a pan and of a pinch, which their glides
// keep, in FAF's split screen as in its one view.

#include "moho/ui/GriffCamera.h"

#include <gtest/gtest.h>

namespace
{
  using moho::griff::camera::Fingers;
  using moho::griff::camera::View;
  using moho::griff::camera::ViewOfCamera;
} // namespace

TEST(
  GriffCamera,
  TheSplitScreensRightViewHasACameraOfItsOwn
)
{
  EXPECT_EQ(ViewOfCamera("WorldCamera2"), View::kRight);
  EXPECT_EQ(ViewOfCamera("WorldCamera"), View::kMain);
  // The minimap's, and none where the fingers are on no map: the main camera, as in FAF's one view.
  EXPECT_EQ(ViewOfCamera("MiniMap"), View::kMain);
  EXPECT_EQ(ViewOfCamera(""), View::kMain);
  // griff.lua's numbers.
  EXPECT_EQ(static_cast<int>(View::kMain), 1);
  EXPECT_EQ(static_cast<int>(View::kRight), 2);
}

TEST(
  GriffCamera,
  APansGlideMovesTheViewItsPressCameTo
)
{
  Fingers fingers;
  EXPECT_EQ(fingers.Panned(), View::kMain);
  fingers.Pan(View::kRight);
  EXPECT_EQ(fingers.Panned(), View::kRight);
  // A pinch takes the view under it, and the pan keeps its own.
  EXPECT_EQ(
    fingers.Pinch([] {
    return View::kMain;
  }),
    View::kMain
  );
  EXPECT_EQ(fingers.Panned(), View::kRight);
  fingers.Pan(View::kMain);
  EXPECT_EQ(fingers.Panned(), View::kMain);
}

TEST(
  GriffCamera,
  APinchKeepsItsViewWhileTheFingerLeftOfItGoesOnAndTheNextTakesItsOwn
)
{
  Fingers fingers;
  int asked = 0;
  const auto under = [&asked](const View view) {
    return [&asked, view] {
      ++asked;
      return view;
    };
  };
  EXPECT_EQ(fingers.Pinch(under(View::kRight)), View::kRight);
  // The fingers move; then one lifts, and the other goes on from the main view: the right view's camera still, and the
  // view under the fingers is asked only as the pinch began.
  EXPECT_EQ(fingers.Pinch(under(View::kRight)), View::kRight);
  EXPECT_EQ(fingers.Pinch(under(View::kMain)), View::kRight);
  EXPECT_EQ(asked, 1);
  // The lift: the right view's camera glides on. A finger again beside the one left pinches anew, on the view under it.
  EXPECT_TRUE(fingers.Lift() == View::kRight);
  EXPECT_EQ(fingers.Pinch(under(View::kMain)), View::kMain);
  EXPECT_EQ(asked, 2);
  EXPECT_TRUE(fingers.Lift() == View::kMain);
}

TEST(
  GriffCamera,
  ALiftWithNoPinchGoingOnGlidesNoCamera
)
{
  Fingers fingers;
  EXPECT_FALSE(fingers.Lift().has_value());
  (void)fingers.Pinch([] {
    return View::kRight;
  });
  EXPECT_TRUE(fingers.Lift() == View::kRight);
  EXPECT_FALSE(fingers.Lift().has_value());
}
