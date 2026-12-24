// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
// Full screen at a size below the display's (src/platform/PictureFit.h, issue #879): where the picture stands in the
// window, and which of its pixels the mouse is over. The renderer and the mouse use the same rule. Header-only.

#include "platform/PictureFit.h"

#include <gtest/gtest.h>

#include <initializer_list>
#include <utility>

namespace
{
  using platform::window::FitPicture;
  using platform::window::IsScaledPicture;
  using platform::window::NearestPicturePixel;
  using platform::window::PictureFit;
  using platform::window::PicturePoint;
  using platform::window::PictureToWindow;
  using platform::window::PixelSize;
  using platform::window::WindowToPicture;

  using Size = std::pair<int, int>;

  // On a display in the desktop's own mode.
  [[nodiscard]] bool IsBelowDisplay(
    const Size& picture,
    const Size& display
  )
  {
    const PixelSize own{display.first, display.second};
    return IsScaledPicture({picture.first, picture.second}, own, own);
  }

  constexpr std::initializer_list<Size> kDisplays =
    {{3840, 2160}, {2560, 1440}, {1920, 1080}, {1920, 1200}, {3440, 1440}, {1080, 1920}, {1366, 768}};
  constexpr std::initializer_list<Size> kPictures = {
    {2560, 1440},
    {1920, 1080},
    {1920, 1200},
    {1680, 1050},
    {1600, 900},
    {1366, 768},
    {1360, 768},
    {1280, 1024},
    {1280, 720},
    {1024, 768},
    {800, 600},
    {2560, 1080},
    {720, 1280},
    {1, 1}
  };
} // namespace

TEST(
  PictureFit,
  APictureOfTheWindowsShapeFillsIt
)
{
  EXPECT_EQ(FitPicture(3840, 2160, 2560, 1440), (PictureFit{0, 0, 3840, 2160, 2560, 1440}));
  EXPECT_EQ(FitPicture(2560, 1440, 2560, 1440), (PictureFit{0, 0, 2560, 1440, 2560, 1440}));
}

TEST(
  PictureFit,
  AnotherShapeGetsBarsOnTwoSides
)
{
  EXPECT_EQ(FitPicture(3840, 2160, 1024, 768), (PictureFit{480, 0, 2880, 2160, 1024, 768}));
  EXPECT_EQ(FitPicture(3840, 2160, 1920, 1200), (PictureFit{192, 0, 3456, 2160, 1920, 1200}));
  EXPECT_EQ(FitPicture(3840, 2160, 2560, 1080), (PictureFit{0, 270, 3840, 1620, 2560, 1080}));
}

TEST(
  PictureFit,
  TheAreaFoundHoldsThePictureWithoutBars
)
{
  // The viewport's window on Windows is that area, and Vulkan fits the picture into its images once more.
  for (const Size& display : kDisplays) {
    for (const Size& picture : kPictures) {
      const PictureFit fit = FitPicture(display.first, display.second, picture.first, picture.second);
      ASSERT_GE(fit.x, 0);
      ASSERT_GE(fit.y, 0);
      ASSERT_LE(fit.x + fit.width, display.first);
      ASSERT_LE(fit.y + fit.height, display.second);
      EXPECT_TRUE(fit.width == display.first || fit.height == display.second);
      const PictureFit again = FitPicture(fit.width, fit.height, picture.first, picture.second);
      EXPECT_EQ(again, (PictureFit{0, 0, fit.width, fit.height, picture.first, picture.second}))
        << picture.first << "x" << picture.second << " on " << display.first << "x" << display.second;
    }
  }
}

TEST(
  PictureFit,
  TheFirstAndLastPixelAreReachedAndTheBarsAreBeside
)
{
  for (const Size& display : kDisplays) {
    for (const Size& picture : kPictures) {
      if (!IsBelowDisplay(picture, display)) {
        continue;
      }
      const PictureFit fit = FitPicture(display.first, display.second, picture.first, picture.second);
      const int right = fit.x + fit.width - 1;
      const int bottom = fit.y + fit.height - 1;
      EXPECT_EQ(WindowToPicture(fit, fit.x, fit.y), (PicturePoint{0, 0}));
      EXPECT_EQ(WindowToPicture(fit, right, bottom), (PicturePoint{picture.first - 1, picture.second - 1}));
      // A drag that leaves the picture goes on counting, as it does past a window's edge.
      EXPECT_LT(WindowToPicture(fit, fit.x - 2, fit.y - 2).x, 0);
      EXPECT_LT(WindowToPicture(fit, fit.x - 2, fit.y - 2).y, 0);
      EXPECT_GE(WindowToPicture(fit, right + 2, bottom + 2).x, picture.first);
      EXPECT_GE(WindowToPicture(fit, right + 2, bottom + 2).y, picture.second);
      EXPECT_EQ(
        NearestPicturePixel(fit, WindowToPicture(fit, right + 2, fit.y - 2)), (PicturePoint{picture.first - 1, 0})
      );
    }
  }
}

TEST(
  PictureFit,
  APixelGoesToTheWindowAndComesBack
)
{
  for (const Size& display : kDisplays) {
    for (const Size& picture : kPictures) {
      if (!IsBelowDisplay(picture, display)) {
        continue;
      }
      const PictureFit fit = FitPicture(display.first, display.second, picture.first, picture.second);
      int lost = 0;
      for (int x = 0; x < picture.first; ++x) {
        lost += WindowToPicture(fit, PictureToWindow(fit, x, 0).x, fit.y).x != x ? 1 : 0;
      }
      for (int y = 0; y < picture.second; ++y) {
        lost += WindowToPicture(fit, fit.x, PictureToWindow(fit, 0, y).y).y != y ? 1 : 0;
      }
      EXPECT_EQ(lost, 0) << picture.first << "x" << picture.second << " on " << display.first << "x" << display.second;
    }
  }
}

TEST(
  PictureFit,
  AWindowWithoutAreaIsNoDivisionByZero
)
{
  EXPECT_EQ(FitPicture(0, 0, 1920, 1080), (PictureFit{0, 0, 0, 0, 1920, 1080}));
  EXPECT_EQ(WindowToPicture(FitPicture(0, 0, 1920, 1080), 5, 7), (PicturePoint{5, 7}));
}

TEST(
  PictureFit,
  OnlyASizeBelowTheDisplaysIsScaled
)
{
  EXPECT_TRUE(IsBelowDisplay({2560, 1440}, {3840, 2160}));
  EXPECT_TRUE(IsBelowDisplay({3840, 1080}, {3840, 2160}));
  EXPECT_FALSE(IsBelowDisplay({3840, 2160}, {3840, 2160})) << "the display's own size: the window covers it as it is";
  EXPECT_FALSE(IsBelowDisplay({3840, 2160}, {1920, 1080})) << "a larger one: only the display's own mode shows it";
  EXPECT_FALSE(IsBelowDisplay({1920, 1200}, {1920, 1080}));
  EXPECT_FALSE(IsBelowDisplay({0, 0}, {1920, 1080}));
}

TEST(
  PictureFit,
  ADisplayAnotherGameHasSwitchedIsNotSwitchedAgain
)
{
  constexpr PixelSize kDesktop{3840, 2160};
  constexpr PixelSize kForNow{1920, 1080};
  EXPECT_TRUE(IsScaledPicture({2560, 1440}, kForNow, kDesktop)) << "scaled down until the desktop's mode is back";
  EXPECT_TRUE(IsScaledPicture(kDesktop, kForNow, kDesktop));
  EXPECT_TRUE(IsScaledPicture({1280, 720}, kForNow, kDesktop));
  EXPECT_FALSE(IsScaledPicture(kForNow, kForNow, kDesktop)) << "the size the display has: as it is";
  EXPECT_FALSE(IsScaledPicture({4096, 2160}, kForNow, kDesktop)) << "not even the desktop's own mode shows it";
  // The other game's mode can be the larger one as well.
  EXPECT_TRUE(IsScaledPicture({2560, 1440}, kDesktop, kForNow));
}
