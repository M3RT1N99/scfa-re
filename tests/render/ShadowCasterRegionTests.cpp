// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
// Checks which ground outside the view the shadow map keeps (`ren_ShadowGround`), and how far towards the sun the
// light's box reaches for it.

#include "moho/render/ShadowCasterRegion.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <random>

namespace
{
  using moho::math::AxisAlignedBox3f;

  struct Light
  {
    float x;
    float y;
    float z;
  };

  // The sun's height over the horizon as a sine, and where the light goes as an angle about the y axis.
  [[nodiscard]] Light LightOf(
    const float sunHeight,
    const float angle
  )
  {
    const float flat = std::sqrt(1.0f - sunHeight * sunHeight);
    return {flat * std::cos(angle), -sunHeight, flat * std::sin(angle)};
  }

  // A view of the ground from 0 to 100 in x and z.
  [[nodiscard]] moho::ShadowCasterRegion ViewIn(
    const Light& light
  )
  {
    constexpr float kPlanes[4][4] = {
      {-1.0f, 0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f, 100.0f}, {0.0f, 0.0f, -1.0f, 0.0f}, {0.0f, 0.0f, 1.0f, 100.0f}
    };
    moho::ShadowCasterRegion view{};
    for (const auto& plane : kPlanes) {
      std::copy(std::begin(plane), std::end(plane), view.planes[view.planeCount++]);
    }
    view.light[0] = light.x;
    view.light[1] = light.y;
    view.light[2] = light.z;
    view.active = true;
    return view;
  }

  [[nodiscard]] AxisAlignedBox3f Box(
    const float minX,
    const float minZ,
    const float size,
    const float low,
    const float high
  )
  {
    AxisAlignedBox3f box{};
    box.Min.x = minX;
    box.Min.y = low;
    box.Min.z = minZ;
    box.Max.x = minX + size;
    box.Max.y = high;
    box.Max.z = minZ + size;
    return box;
  }
} // namespace

TEST(
  ShadowCasterRegion,
  AHillOutsideTheViewStaysWhileItsShadowReachesIt
)
{
  // 30 degrees over the horizon, the light going to greater x: 40 high reaches 69 on the ground, 10 high 17.
  const moho::ShadowCasterRegion view = ViewIn(LightOf(0.5f, 0.0f));
  EXPECT_TRUE(view.MayShadow(Box(-60.0f, 40.0f, 20.0f, 0.0f, 40.0f)));
  EXPECT_FALSE(view.MayShadow(Box(-60.0f, 40.0f, 20.0f, 0.0f, 10.0f))) << "too low to reach the view";
  EXPECT_FALSE(view.MayShadow(Box(140.0f, 40.0f, 20.0f, 0.0f, 40.0f))) << "its shadow falls away from the view";
  EXPECT_FALSE(view.MayShadow(Box(40.0f, -60.0f, 20.0f, 0.0f, 40.0f))) << "its shadow falls past the view";
}

TEST(
  ShadowCasterRegion,
  FlatGroundIsKeptInTheViewAlone
)
{
  const moho::ShadowCasterRegion view = ViewIn(LightOf(0.5f, 0.0f));
  EXPECT_TRUE(view.MayShadow(Box(40.0f, 40.0f, 8.0f, 0.0f, 0.2f)));
  EXPECT_FALSE(view.MayShadow(Box(-9.0f, 40.0f, 8.0f, 0.0f, 0.2f)));
}

TEST(
  ShadowCasterRegion,
  NoGroundThatShadesTheViewIsLost
)
{
  std::mt19937 random(667);
  std::uniform_real_distribution<float> unit(0.0f, 1.0f);
  int shading = 0;
  for (int round = 0; round < 20000; ++round) {
    const Light light = LightOf(0.1f + 0.89f * unit(random), 6.2831853f * unit(random));
    const moho::ShadowCasterRegion view = ViewIn(light);
    const float low = 30.0f * unit(random);
    const AxisAlignedBox3f box =
      Box(300.0f * unit(random) - 100.0f, 300.0f * unit(random) - 100.0f, 16.0f, low, low + 40.0f * unit(random));
    const float x = box.Min.x + 16.0f * unit(random);
    const float y = box.Min.y + (box.Max.y - box.Min.y) * unit(random);
    const float z = box.Min.z + 16.0f * unit(random);
    const float along = unit(random) * y / -light.y; // where its shadow goes, down to the lowest ground at 0
    const float shadedX = x + along * light.x;
    const float shadedZ = z + along * light.z;
    if (shadedX < 0.0f || shadedX > 100.0f || shadedZ < 0.0f || shadedZ > 100.0f) {
      continue;
    }
    ++shading;
    ASSERT_TRUE(view.MayShadow(box)) << "round " << round;
  }
  EXPECT_GT(shading, 1000);
}

TEST(
  ShadowNearReach,
  TheLightsBoxHoldsWhatCanShadeIt
)
{
  std::mt19937 random(27);
  std::uniform_real_distribution<float> unit(0.0f, 1.0f);
  for (int round = 0; round < 20000; ++round) {
    const Light light = LightOf(0.1f + 0.89f * unit(random), 6.2831853f * unit(random));
    const float width = 20.0f + 200.0f * unit(random);
    const float low = 30.0f * unit(random);
    const float high = low + 8.0f + 30.0f * unit(random);
    const float top = high + 60.0f * unit(random);
    const float nearest = std::min(0.0f, width * light.x) + std::min(0.0f, width * light.z) + high * light.y;
    // a place in the box, and something up to `top` that shades it
    const float y = low + (high - low) * unit(random);
    const float shaded = width * unit(random) * light.x + width * unit(random) * light.z + y * light.y;
    const float caster = shaded - unit(random) * (top - y) / -light.y;
    ASSERT_GE(caster, nearest - moho::ShadowNearReach(top, low, high, light.y) - 0.01f) << "round " << round;
  }
}

TEST(
  ShadowNearReach,
  FlatGroundNeedsNoMoreThanTheOriginalMargin
)
{
  // The 8 above the ground that the box has for what stands on it; the sun at 45 and at 20 degrees.
  EXPECT_LT(moho::ShadowNearReach(8.0f, 0.0f, 8.0f, -0.7071f), 25.0f);
  EXPECT_LT(moho::ShadowNearReach(8.0f, 0.0f, 8.0f, -0.342f), 25.0f);
}
