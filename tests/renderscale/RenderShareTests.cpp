// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
// The share of the window the 3D picture is drawn at (src/scfa/gal/backends/common/RenderScale.h): the arithmetic only,
// so it runs on every system; the passes themselves are RenderScaleTests.cpp's.

#include <cstdint>

#include <gtest/gtest.h>

#include "scfa/gal/backends/common/RenderScale.h"

namespace
{
  using scfa::gal::DefaultRenderShare;
  using scfa::gal::PictureSizeShare;
  using scfa::gal::RenderScaleExtent;
  using scfa::gal::RenderScaleWithin;
  using scfa::gal::RequestedRenderScale;

  // The picture each window gets on Default, as DefaultRenderShare's table says.
  TEST(
    RenderShare,
    DefaultIsThreeQuartersButAtLeastFullHd
  )
  {
    struct Case
    {
      int windowWidth;
      int windowHeight;
      std::uint32_t pictureWidth;
      std::uint32_t pictureHeight;
    };
    for (const Case& one : {
           Case{3840, 2160, 2880, 1620},
           Case{2560, 1440, 1920, 1080},
           Case{1920, 1080, 1920, 1080},
           Case{2127, 1200, 1920, 1084}, // rounded up: not one pixel under Full HD
           Case{1280, 800, 1280, 800},
           Case{3440, 1440, 2580, 1080},
           Case{2560, 1664, 1920, 1248},
           Case{2560, 1080, 2560, 1080}, // three quarters would leave 810 lines
           Case{1440, 2560, 1080, 1920}, // turned on its side
           Case{1080, 1920, 1080, 1920},
           Case{2240, 1260, 1920, 1080}, // three quarters would be less than Full HD
         }) {
      const float share = DefaultRenderShare(one.windowWidth, one.windowHeight);
      EXPECT_EQ(RenderScaleExtent(static_cast<std::uint32_t>(one.windowWidth), share), one.pictureWidth)
        << one.windowWidth << "x" << one.windowHeight;
      EXPECT_EQ(RenderScaleExtent(static_cast<std::uint32_t>(one.windowHeight), share), one.pictureHeight)
        << one.windowWidth << "x" << one.windowHeight;
    }
    EXPECT_FLOAT_EQ(DefaultRenderShare(0, 0), 1.0f); // no window yet
  }

  TEST(
    RenderShare,
    WhatThePlayerChoseWins
  )
  {
    const auto asked = [](const float setting, const float picture) {
      return RequestedRenderScale(setting, PictureSizeShare{picture}, 3840, 2160, 3840.0f, 2160.0f);
    };
    const float automatic = scfa::gal::AutomaticRenderScale(3840.0f, 2160.0f);
    EXPECT_FLOAT_EQ(asked(-1.0f, 1.0f), 0.75f);
    EXPECT_FLOAT_EQ(asked(1.0f, 1.0f), 1.0f);
    EXPECT_FLOAT_EQ(asked(0.5f, 1.0f), 0.5f);
    EXPECT_FLOAT_EQ(asked(0.0f, 1.0f), automatic);
    // With a size chosen for full screen each share is one of that picture.
    EXPECT_FLOAT_EQ(asked(-1.0f, 2.0f / 3.0f), 0.5f); // 2560x1440 chosen, 1920x1080 drawn
    EXPECT_FLOAT_EQ(asked(-1.0f, 0.5f), 0.5f);        // 1920x1080 chosen: Default takes nothing off
    EXPECT_FLOAT_EQ(asked(0.75f, 0.8f), 0.6f);
    EXPECT_FLOAT_EQ(asked(0.0f, 0.3f), 0.3f); // the smaller of the two
  }

  // The last limit is half of the chosen picture. As half of the window it drew a small picture larger than asked for.
  TEST(
    RenderShare,
    HalfOfThePictureIsTheLeast
  )
  {
    const auto width = [](const float setting, const int window, const int height, const int chosen, const int tall) {
      const PictureSizeShare picture = scfa::gal::PictureShare(chosen, tall, window, height);
      const float asked =
        RequestedRenderScale(setting, picture, window, height, static_cast<float>(window), static_cast<float>(height));
      return RenderScaleExtent(static_cast<std::uint32_t>(window), RenderScaleWithin(asked, picture));
    };
    EXPECT_EQ(width(-1.0f, 5120, 2880, 2560, 1440), 1920U);
    EXPECT_EQ(width(-1.0f, 3840, 2160, 1280, 720), 1280U);
    EXPECT_EQ(width(1.0f, 3840, 2160, 1280, 720), 1280U);
    EXPECT_EQ(width(0.5f, 3840, 2160, 1920, 1080), 960U);
    EXPECT_EQ(width(0.25f, 3840, 2160, 1920, 1080), 960U);
    // Without a chosen size the limits are those of the window.
    EXPECT_EQ(width(-1.0f, 3840, 2160, 0, 0), 2880U);
    EXPECT_EQ(width(0.25f, 3840, 2160, 0, 0), 1920U);
    EXPECT_EQ(width(0.9995f, 3840, 2160, 0, 0), 3840U);
  }

  TEST(
    WorldDepth,
    FitsOnlyAViewOfItsOwnSize
  )
  {
    using scfa::gal::WorldDepthFitsView;
    EXPECT_TRUE(WorldDepthFitsView(3840, 2160, 3840, 2160));
    EXPECT_FALSE(WorldDepthFitsView(2880, 1620, 3840, 2160)); // Default with Temporal AA
    EXPECT_FALSE(WorldDepthFitsView(3840, 1620, 3840, 2160));
    EXPECT_FALSE(WorldDepthFitsView(2880, 2160, 3840, 2160));
  }
} // namespace
