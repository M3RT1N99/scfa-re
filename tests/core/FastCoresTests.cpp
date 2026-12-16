// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
// Added in our engine implementation: which of a phone's cores the game runs on (moho/core/FastCores.h).

#include <gtest/gtest.h>

#include <cstdint>
#include <vector>

#include "moho/core/FastCores.h"

namespace
{
  [[nodiscard]] std::uint64_t FastCoresOf(
    const std::vector<unsigned>& speeds
  )
  {
    return moho::FastCores(speeds);
  }
} // namespace

TEST(
  FastCores,
  TheSlowestKindIsLeftOut
)
{
  // Samsung Galaxy S22 Ultra (Exynos 2200), as its kernel rates them: four slow cores, three middle ones, a fast one.
  EXPECT_EQ(FastCoresOf({355, 355, 355, 355, 715, 715, 715, 1024}), 0b1111'0000u);
  // The middle ones belong to the fast ones however far the fastest is ahead, and the order is the phone's own.
  EXPECT_EQ(FastCoresOf({1024, 160, 160, 430, 430, 1024, 160, 160}), 0b0011'1001u);
}

TEST(
  FastCores,
  NothingIsChosenWhereMostAreSlowOrAllAreMuchAlike
)
{
  EXPECT_EQ(FastCoresOf({250, 250, 250, 250, 250, 250, 1024, 1024}), 0u); // two are too few for the game
  EXPECT_EQ(FastCoresOf({1024, 1024, 1024, 1024}), 0u);
  EXPECT_EQ(FastCoresOf({700, 700, 1024, 1024}), 0u);
  EXPECT_EQ(FastCoresOf({1024}), 0u);
  EXPECT_EQ(FastCoresOf({}), 0u); // a kernel that rates none
}
