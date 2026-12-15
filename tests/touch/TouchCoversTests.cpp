// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
// Engine addition (issue #480): Griff's covers and what the player opened of FAF's (src/platform/touch/Covers.h,
// Opened.h): the layer's pieces that show, which the game hears when they changed, and what lies under a piece.

#include <array>
#include <vector>

#include "platform/touch/Covers.h"
#include "platform/touch/Opened.h"

#include <gtest/gtest.h>

namespace
{
  using platform::touch::Covers;
  using platform::touch::Opened;

  struct CoversFixture : ::testing::Test
  {
    Covers covers;

    [[nodiscard]] std::vector<int> Given() const
    {
      return {covers.Boxes().begin(), covers.Boxes().begin() + 4 * covers.Count()};
    }
  };

  struct OpenedFixture : ::testing::Test
  {
    Opened opened;

    bool Give(
      const std::vector<float>& boxes
    )
    {
      std::array<float, Opened::kValues> values{};
      std::copy(boxes.begin(), boxes.end(), values.begin());
      return opened.Update(values.data(), static_cast<int>(boxes.size()));
    }
  };

  std::string Describe(
    const std::vector<int>& values
  )
  {
    std::string out;
    for (const int value : values) {
      out += (out.empty() ? "" : " ") + std::to_string(value);
    }
    return out;
  }
} // namespace

/// The covers given, as their numbers.
#define EXPECT_GIVEN(...) EXPECT_EQ(Describe(Given()), Describe(std::vector<int>{__VA_ARGS__}))

TEST_F(
  CoversFixture,
  CoversAPieceCoversWhileItShowsAndHasASize
)
{
  covers.Begin();
  covers.Piece(true, 0, 10, 20, 40);
  covers.Piece(false, 50, 50, 60, 60);
  covers.Piece(true, 70, 70, 70, 90);
  covers.Piece(true, 80, 80, 90, 80);
  EXPECT_TRUE(covers.End());
  EXPECT_GIVEN(0, 10, 20, 40);
}

TEST_F(
  CoversFixture,
  CoversTheGameHearsThemOnlyWhenTheyChanged
)
{
  covers.Begin();
  covers.Piece(true, 0, 10, 20, 40);
  covers.Piece(false, 30, 300, 330, 360);
  // The first.
  EXPECT_TRUE(covers.End());
  covers.Begin();
  covers.Piece(true, 0, 10, 20, 40);
  covers.Piece(false, 30, 300, 330, 360);
  // The same.
  EXPECT_FALSE(covers.End());
  // The pill shows, and goes again.
  covers.Begin();
  covers.Piece(true, 0, 10, 20, 40);
  covers.Piece(true, 30, 300, 330, 360);
  EXPECT_TRUE(covers.End());
  EXPECT_GIVEN(0, 10, 20, 40, 30, 300, 330, 360);
  covers.Begin();
  covers.Piece(true, 0, 10, 20, 40);
  covers.Piece(false, 30, 300, 330, 360);
  EXPECT_TRUE(covers.End());
  EXPECT_EQ(covers.Count(), 1);
  // None at all is a change too: the game's go.
  covers.Begin();
  EXPECT_TRUE(covers.End());
  EXPECT_EQ(covers.Count(), 0);
}

TEST_F(
  CoversFixture,
  CoversAPieceThatMovedIsAChange
)
{
  covers.Begin();
  covers.Piece(true, 0, 10, 20, 40);
  covers.End();
  covers.Begin();
  covers.Piece(true, 0, 11, 20, 41);
  EXPECT_TRUE(covers.End());
}

TEST_F(
  CoversFixture,
  CoversTheUndosPillCoversItsPlaceAShortWhileAfterItWent
)
{
  // The pill shows at two places, its time runs out at 3000, and a tap meant for it is on its way: the place where it
  // last showed stays covered until 500 ms after its last frame, then the game hears it go.
  Covers::Lingering pill(500);
  covers.Begin();
  covers.Piece(pill, true, 30, 300, 330, 360, 1000);
  EXPECT_TRUE(covers.End());
  covers.Begin();
  covers.Piece(pill, true, 30, 310, 330, 370, 2990);
  // Moved.
  EXPECT_TRUE(covers.End());
  covers.Begin();
  covers.Piece(pill, false, 0, 0, 0, 0, 3000);
  // Gone, and covering still.
  EXPECT_FALSE(covers.End());
  EXPECT_GIVEN(30, 310, 330, 370);
  covers.Begin();
  covers.Piece(pill, false, 0, 0, 0, 0, 3489);
  EXPECT_FALSE(covers.End());
  EXPECT_EQ(covers.Count(), 1);
  covers.Begin();
  covers.Piece(pill, false, 0, 0, 0, 0, 3490);
  EXPECT_TRUE(covers.End());
  EXPECT_EQ(covers.Count(), 0);
  // It shows again for a new order: it covers again, where it shows.
  covers.Begin();
  covers.Piece(pill, true, 30, 300, 330, 360, 5000);
  EXPECT_TRUE(covers.End());
  EXPECT_GIVEN(30, 300, 330, 360);
}

TEST_F(
  CoversFixture,
  CoversThePillsCoverGoesAtOnceWhereThePlayerOpenedSomethingOfFafs
)
{
  // The pill went at 3000 and would cover its place until 3500; FAF's Menu opens over it at 3100: a tap there is the
  // Menu's from then on. Shown again, it covers again.
  Covers::Lingering pill(500);
  covers.Begin();
  covers.Piece(pill, true, 30, 300, 330, 360, 3000);
  EXPECT_TRUE(covers.End());
  covers.Begin();
  covers.Piece(pill, false, 0, 0, 0, 0, 3050);
  // Still covering.
  EXPECT_FALSE(covers.End());
  pill.Forget();
  covers.Begin();
  covers.Piece(pill, false, 0, 0, 0, 0, 3100);
  // Gone at once.
  EXPECT_TRUE(covers.End());
  EXPECT_EQ(covers.Count(), 0);
  EXPECT_TRUE(pill.CoversNow(true, 30, 300, 330, 360, 5000));
  EXPECT_TRUE(pill.CoversNow(false, 0, 0, 0, 0, 5100));
}

TEST_F(
  CoversFixture,
  CoversAPieceThatNeverShowedNeverCoversNorDoesOneWithoutASize
)
{
  Covers::Lingering never(500);
  EXPECT_FALSE(never.CoversNow(false, 30, 300, 330, 360, 0));
  // Without a size.
  EXPECT_FALSE(never.CoversNow(true, 30, 300, 30, 360, 0));
  Covers::Lingering pill(500);
  Covers::Lingering sizeless(500);
  covers.Begin();
  covers.Piece(pill, false, 30, 300, 330, 360, 0);
  covers.Piece(sizeless, true, 30, 300, 30, 360, 0);
  covers.End();
  EXPECT_EQ(covers.Count(), 0);
}

TEST_F(
  CoversFixture,
  CoversThereAreAtMostSoMany
)
{
  covers.Begin();
  for (int piece = 0; piece <= Covers::kMost; ++piece) {
    covers.Piece(true, piece, 0, piece + 1, 1);
  }
  covers.End();
  EXPECT_EQ(covers.Count(), Covers::kMost);
}

TEST_F(
  OpenedFixture,
  OpenedWhatLiesUnderAPieceIsWhatSharesMoreThanAnEdgeWithIt
)
{
  // The overlay filters' list as FAF 3835 opens it right of its multifunction panel at 1.6, and the rail's Attack and
  // Box.
  Give({356.6f, 160.8f, 600, 690});
  // Attack, Box, and a pixel's corner.
  EXPECT_TRUE(opened.Under(393, 231, 512, 351));
  EXPECT_FALSE(opened.Under(117, 231, 237, 351));
  EXPECT_TRUE(opened.Under(355, 159, 357, 161));
}

TEST_F(
  OpenedFixture,
  OpenedAPieceJustBesideItCoversNothingOfIt
)
{
  Give({100, 100, 200, 200});
  // Left, right, above and below it; a pixel into it.
  EXPECT_FALSE(opened.Under(50, 120, 100, 180));
  EXPECT_FALSE(opened.Under(200, 120, 250, 180));
  EXPECT_FALSE(opened.Under(120, 50, 180, 100));
  EXPECT_FALSE(opened.Under(120, 200, 180, 250));
  EXPECT_TRUE(opened.Under(50, 120, 101, 180));
}

TEST_F(
  OpenedFixture,
  OpenedAPieceWithoutASizeCoversNothing
)
{
  // As the pill's place before it ever showed (Covers::Lingering), here inside what a question box's shadow covers.
  Give({0, 0, 1647, 768});
  EXPECT_FALSE(opened.Under(300, 300, 300, 360));
  EXPECT_FALSE(opened.Under(300, 300, 360, 300));
  EXPECT_TRUE(opened.Under(300, 300, 301, 301));
}

TEST_F(
  OpenedFixture,
  OpenedEachOfThemCounts
)
{
  Give({0, 0, 10, 10, 699, 115, 948, 700});
  // The Menu's list, the second.
  EXPECT_TRUE(opened.Under(530, 231, 740, 351));
  EXPECT_FALSE(opened.Under(300, 300, 400, 400));
}

TEST_F(
  OpenedFixture,
  OpenedOnlyWholeBoxesCount
)
{
  // A box given in part is none, also where a whole one stood before; and no more are read than there is room for.
  EXPECT_TRUE(Give({0, 0, 10, 10, 50, 50, 300, 300}));
  EXPECT_TRUE(Give({0, 0, 10, 10, 100, 100}));
  // The part of a box.
  EXPECT_FALSE(opened.Under(150, 150, 200, 200));
  EXPECT_TRUE(opened.Under(5, 5, 20, 20));
  std::vector<float> many(Opened::kValues + 4);
  for (std::size_t at = 0; at < many.size(); at += 4) {
    many[at] = static_cast<float>(at);
    many[at + 1] = 0;
    many[at + 2] = static_cast<float>(at + 1);
    many[at + 3] = 1;
  }
  EXPECT_TRUE(opened.Update(many.data(), static_cast<int>(many.size())));
  // The last that fits, and one past them.
  EXPECT_TRUE(opened.Under(Opened::kValues - 4, 0, Opened::kValues - 3, 1));
  EXPECT_FALSE(opened.Under(Opened::kValues, 0, Opened::kValues + 1, 1));
  // None.
  EXPECT_TRUE(opened.Update(many.data(), -4));
  EXPECT_FALSE(opened.Under(0, 0, 1, 1));
}

TEST_F(
  OpenedFixture,
  OpenedItChangesWhereABoxComesGoesOrMoves
)
{
  // None, as before; one opens; the same; it grows; another; it is gone; all gone.
  EXPECT_FALSE(Give({}));
  EXPECT_TRUE(Give({10, 10, 20, 20}));
  EXPECT_FALSE(Give({10, 10, 20, 20}));
  EXPECT_TRUE(Give({10, 10, 20, 21}));
  EXPECT_TRUE(Give({10, 10, 20, 21, 30, 30, 40, 40}));
  EXPECT_TRUE(Give({30, 30, 40, 40}));
  EXPECT_FALSE(opened.Under(10, 10, 20, 21));
  EXPECT_TRUE(Give({}));
  EXPECT_FALSE(opened.Under(30, 30, 40, 40));
}

TEST(
  TouchCovers,
  OpenedAPieceShowsWhereItIsWantedAndStepsAsideInItsPlace
)
{
  EXPECT_TRUE(Opened::Visibility(true, false) == Opened::Shows::kSeen);
  // Unseen, in its place.
  EXPECT_TRUE(Opened::Visibility(true, true) == Opened::Shows::kAside);
  EXPECT_TRUE(Opened::Visibility(false, false) == Opened::Shows::kNot);
  EXPECT_TRUE(Opened::Visibility(false, true) == Opened::Shows::kNot);
}
