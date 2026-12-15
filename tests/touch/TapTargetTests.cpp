// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
// Engine addition (issue #480): the choice of the small control a finger's tap meant (src/platform/touch/TapTarget.h).

#include "platform/touch/TapTarget.h"

#include <gtest/gtest.h>

namespace
{
  constexpr float kReach = 26;
  constexpr float kSmall = 52;

  using Nearest = platform::touch::tap_target::Nearest<const char>;
  const char kFirst[] = "first";
  const char kSecond[] = "second";
  const char kRow[] = "row";

  /// A control's handler as UI_TapTarget reads it from Lua.
  struct Handler
  {
    int id;

    [[nodiscard]] bool IsNil() const
    {
      return id == 0;
    }

    [[nodiscard]] bool operator==(
      const Handler& other
    ) const
    {
      return id == other.id;
    }
  };

  constexpr Handler kNoHandler{0};
  constexpr Handler kPlain{1};
  constexpr Handler kOwn{2};
  constexpr Handler kWrapper{3};

  /// As UI_TapTarget offers them: its rows are read only where it may be the one.
  void Offer(
    Nearest& nearest,
    const char* const control,
    const platform::touch::tap_target::Box& box
  )
  {
    if (nearest.MayWant(box.left, box.right) && nearest.Wants(box)) {
      nearest.Take(control, box);
    }
  }
} // namespace

TEST(
  TapTarget,
  TheNearestOfTwoSmallControlsWins
)
{
  Nearest nearest(100, 100, kReach, kSmall);
  Offer(nearest, kFirst, {120, 90, 140, 110});
  Offer(nearest, kSecond, {80, 90, 95, 110});
  EXPECT_TRUE(nearest.Best() == kSecond);
  EXPECT_EQ(nearest.Target().x, 94.0f);
  EXPECT_EQ(nearest.Target().y, 100.0f);
}

TEST(
  TapTarget,
  TheDistanceIsToTheRectangleNotItsCentre
)
{
  // A long and narrow control near its end is nearer than a small one with a nearer centre.
  Nearest nearest(100, 100, kReach, kSmall);
  Offer(nearest, kFirst, {115, 95, 125, 105});
  Offer(nearest, kSecond, {105, 0, 120, 300});
  EXPECT_TRUE(nearest.Best() == kSecond);
}

TEST(
  TapTarget,
  NothingBeyondReach
)
{
  Nearest nearest(100, 100, kReach, kSmall);
  Offer(nearest, kFirst, {127, 90, 140, 110});
  Offer(nearest, kFirst, {90, 127, 110, 140});
  Offer(nearest, kFirst, {120, 120, 130, 130}); // 20 and 20 apart: the corner is beyond it
  EXPECT_TRUE(nearest.Best() == nullptr);
}

TEST(
  TapTarget,
  JustWithinReachCounts
)
{
  Nearest nearest(100, 100, kReach, kSmall);
  Offer(nearest, kFirst, {126, 90, 140, 110});
  EXPECT_TRUE(nearest.Best() == kFirst);
}

TEST(
  TapTarget,
  OnlySmallControls
)
{
  Nearest nearest(100, 100, kReach, kSmall);
  Offer(nearest, kFirst, {110, 100, 162, 300}); // its short side is the limit
  Offer(nearest, kFirst, {110, 100, 111, 110}); // a line of the UI
  EXPECT_TRUE(nearest.Best() == nullptr);
  Offer(nearest, kSecond, {110, 100, 161, 300});
  EXPECT_TRUE(nearest.Best() == kSecond);
}

TEST(
  TapTarget,
  ReadsNoRowsOfWhatCannotBeTheOne
)
{
  // FAF's border group, 0 wide at the picture's left with no Top: not even for a tap at the very edge.
  Nearest edge(1, 100, kReach, kSmall);
  EXPECT_FALSE(edge.MayWant(0, 0));
  // A line of the UI, and what lies further across than the reach on either side.
  Nearest nearest(100, 100, kReach, kSmall);
  EXPECT_FALSE(nearest.MayWant(110, 111));
  EXPECT_FALSE(nearest.MayWant(127, 140));
  EXPECT_FALSE(nearest.MayWant(40, 73.5f));
  // Across the tap, and just within the reach beside it, also where its rows will put it out of reach.
  EXPECT_TRUE(nearest.MayWant(90, 110));
  EXPECT_TRUE(nearest.MayWant(126, 140));
  EXPECT_TRUE(nearest.MayWant(40, 74));
}

TEST(
  TapTarget,
  AllItWantsItMayWant
)
{
  // MayWant only spares reading rows: whatever Wants takes passes it first, so the walk's choice stays as it was.
  const float sides[] = {0, 1, 1.5f, 2, 3, 20, 51, 52, 60, 400};
  for (float left = 40; left <= 160; left += 6.5f) {
    for (const float width : sides) {
      for (float top = 40; top <= 160; top += 6.5f) {
        for (const float height : sides) {
          const Nearest nearest(100, 100, kReach, kSmall);
          const platform::touch::tap_target::Box box{left, top, left + width, top + height};
          if (nearest.Wants(box)) {
            EXPECT_TRUE(nearest.MayWant(box.left, box.right));
          }
        }
      }
    }
  }
}

TEST(
  TapTarget,
  ATapOnASmallControlStaysWhereItLanded
)
{
  Nearest nearest(100, 100, kReach, kSmall);
  Offer(nearest, kFirst, {110, 90, 130, 110});
  Offer(nearest, kSecond, {90, 90, 110, 110});
  EXPECT_TRUE(nearest.Best() == kSecond);
  EXPECT_EQ(nearest.Target().x, 100.0f);
  EXPECT_EQ(nearest.Target().y, 100.0f);
  // Nothing goes ahead of it now, not even another it lands on.
  Offer(nearest, kFirst, {95, 95, 105, 105});
  EXPECT_TRUE(nearest.Best() == kSecond);
}

TEST(
  TapTarget,
  ATapOnAControlStaysAheadOfWhatIsInItAndOnlyNear
)
{
  // The lobby's AI choice, a walk from the root comes to it first; its Fill Slots button, a child of it, lies below it.
  // A tap on the lower part of the choice opens the choice: it filled every slot when the button went ahead of it.
  Nearest nearest(500, 104, kReach, kSmall);
  Offer(nearest, kRow, {400, 90, 800, 108});
  EXPECT_TRUE(nearest.Best() == kRow);
  Offer(nearest, kFirst, {420, 112, 640, 142});
  EXPECT_TRUE(nearest.Best() == kRow);
  EXPECT_EQ(nearest.Target().x, 500.0f);
  EXPECT_EQ(nearest.Target().y, 104.0f);
}

TEST(
  TapTarget,
  ATapBesideTwoControlsTakesTheNearerWhereverItLies
)
{
  // Nothing under the tap: of the two within reach, the one 10 away goes ahead of the one 15 away, also when it comes
  // later.
  Nearest nearest(500, 100, kReach, kSmall);
  Offer(nearest, kFirst, {400, 115, 700, 131});
  EXPECT_TRUE(nearest.Best() == kFirst);
  Offer(nearest, kSecond, {400, 80, 700, 90});
  EXPECT_TRUE(nearest.Best() == kSecond);
}

TEST(
  TapTarget,
  ANearMissClicksTheNearestPixelNotTheCentre
)
{
  // A slider's bar under a label: the press sets the value where it lands, so it stays under the finger.
  const platform::touch::tap_target::Box bar{200, 100, 500, 120};
  platform::touch::tap_target::Place place = bar.NearestPixel(260, 90);
  EXPECT_EQ(place.x, 260.0f);
  EXPECT_EQ(place.y, 100.0f);
  place = bar.NearestPixel(260, 130);
  EXPECT_EQ(place.x, 260.0f);
  EXPECT_EQ(place.y, 119.0f);
  place = bar.NearestPixel(190, 110);
  EXPECT_EQ(place.x, 200.0f);
  EXPECT_EQ(place.y, 110.0f);
  place = bar.NearestPixel(510, 90);
  EXPECT_EQ(place.x, 499.0f);
  EXPECT_EQ(place.y, 100.0f);
}

TEST(
  TapTarget,
  TheNearestPixelIsOneAPressHits
)
{
  // A hit test takes left and top, and leaves out right and bottom: every pixel it gives lies in the box, also at
  // fractions.
  for (const platform::touch::tap_target::Box box :
       {platform::touch::tap_target::Box{10, 10, 20, 20},
        platform::touch::tap_target::Box{10.4f, 10.6f, 20.6f, 20.4f},
        platform::touch::tap_target::Box{10.5f, 10.5f, 12.5f, 12.5f}}) {
    for (float y = 0; y <= 30; y += 5) {
      for (float x = 0; x <= 30; x += 5) {
        const platform::touch::tap_target::Place place = box.NearestPixel(x, y);
        EXPECT_TRUE(place.x == static_cast<float>(static_cast<int>(place.x)));
        EXPECT_TRUE(place.y == static_cast<float>(static_cast<int>(place.y)));
        EXPECT_EQ(box.SquaredDistanceTo(place.x, place.y), 0.0f);
      }
    }
  }
}

TEST(
  TapTarget,
  APlaceOnTheBoxIsItsOwnNearestPixel
)
{
  const platform::touch::tap_target::Box box{10.4f, 10.4f, 20.6f, 20.6f};
  for (float y = 11; y <= 20; ++y) {
    for (float x = 11; x <= 20; ++x) {
      const platform::touch::tap_target::Place place = box.NearestPixel(x, y);
      EXPECT_EQ(place.x, x);
      EXPECT_EQ(place.y, y);
    }
  }
}

TEST(
  TapTarget,
  APlainControlDoesNotActOnAPress
)
{
  EXPECT_FALSE(platform::touch::tap_target::ActsOnAPress(kPlain, kNoHandler, kPlain));
  EXPECT_FALSE(platform::touch::tap_target::ActsOnAPress(kNoHandler, kNoHandler, kPlain));
}

TEST(
  TapTarget,
  AHandlerOfItsOwnActsOnAPress
)
{
  EXPECT_TRUE(platform::touch::tap_target::ActsOnAPress(kOwn, kNoHandler, kPlain));
}

TEST(
  TapTarget,
  ATooltipOnALabelDoesNotMakeItActOnAPress
)
{
  // tooltip.lua's wrapper around the plain handler: the game's time, the economy's numbers.
  EXPECT_FALSE(platform::touch::tap_target::ActsOnAPress(kWrapper, kPlain, kPlain));
}

TEST(
  TapTarget,
  ATooltipOnAButtonLeavesItAButton
)
{
  EXPECT_TRUE(platform::touch::tap_target::ActsOnAPress(kWrapper, kOwn, kPlain));
}

TEST(
  TapTarget,
  TheDistanceToABoxIsZeroFromEdgeToEdge
)
{
  const platform::touch::tap_target::Box box{10, 10, 20, 20};
  EXPECT_EQ(box.SquaredDistanceTo(10, 10), 0.0f);
  EXPECT_EQ(box.SquaredDistanceTo(19, 10), 0.0f);
  EXPECT_EQ(box.SquaredDistanceTo(20, 10), 0.0f);
  EXPECT_EQ(box.SquaredDistanceTo(23, 14), 9.0f);
  EXPECT_EQ(box.SquaredDistanceTo(7, 6), 25.0f);
}
