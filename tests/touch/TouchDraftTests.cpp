// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
// Engine addition (issue #480): Griff's draft as the screen shows it (src/platform/touch/Draft.h): what the game's
// numbers say, and which plan a finger is on.

#include <array>
#include <cmath>
#include <optional>
#include <vector>

#include "platform/touch/Draft.h"

#include <gtest/gtest.h>

namespace
{
  using platform::touch::Draft;

  constexpr int kFree = Draft::kFree;

  using Place = std::array<float, 8>;
  using Values = std::array<float, Draft::kValues>;

  /// The game's numbers: open, its building on a deposit or not, the counts, the resting finger on the map, then the
  /// places of plans, line and aim.
  Values Shown(
    const bool picksDeposit,
    const std::vector<Place>& plans,
    const std::vector<Place>& line,
    const std::optional<Place>& aim
  )
  {
    Values values{};
    values[0] = 1;
    values[1] = picksDeposit ? 1 : 0;
    values[2] = static_cast<float>(plans.size());
    values[3] = static_cast<float>(line.size());
    values[4] = aim.has_value() ? 1 : 0;
    values[5] = aim.has_value() ? 1 : 0;
    std::size_t at = 6;
    for (const Place& place : plans) {
      std::copy(place.begin(), place.end(), values.begin() + static_cast<long>(at));
      at += 8;
    }
    for (const Place& place : line) {
      std::copy(place.begin(), place.end(), values.begin() + static_cast<long>(at));
      at += 8;
    }
    if (aim.has_value()) {
      std::copy(aim->begin(), aim->end(), values.begin() + static_cast<long>(at));
    }
    // The layout's own check: as many numbers as its counts say.
    EXPECT_EQ(at + (aim.has_value() ? 8 : 0), 6 + 8 * (plans.size() + line.size() + (aim.has_value() ? 1 : 0)));
    return values;
  }

  /// A place: its number, its middle, the box its ground takes, its flags.
  Place At(
    const int id,
    const float x,
    const float y,
    const float half,
    const int flags
  )
  {
    return {static_cast<float>(id), x, y, x - half, y - half, x + half, y + half, static_cast<float>(flags)};
  }

  int Count(
    const Values& values
  )
  {
    return 6 + 8 * (static_cast<int>(values[2]) + static_cast<int>(values[3]) + static_cast<int>(values[4]));
  }

  Draft Made(
    const Values& values
  )
  {
    Draft draft;
    draft.Update(values.data(), Count(values));
    return draft;
  }
} // namespace

TEST(
  TouchDraft,
  DraftADraftIsClosedWithoutNumbersOrWithAZero
)
{
  Draft draft;
  const Values none{};
  draft.Update(none.data(), 0);
  EXPECT_FALSE(draft.Open());
  const float zero[] = {0};
  draft.Update(zero, 1);
  EXPECT_FALSE(draft.Open());
  EXPECT_EQ(draft.Plans(), 0);
  EXPECT_FALSE(draft.AimShown());
  EXPECT_FALSE(draft.RestsOnMap());
}

TEST(
  TouchDraft,
  DraftReadsTheGamesPlaces
)
{
  const Values values = Shown(
    true,
    {At(4, 100, 200, 10, kFree), At(9, 300, 200, 10, Draft::kNewest | kFree)},
    {At(0, 320, 200, 10, Draft::kTaken)},
    At(0, 600, 100, 6, 0)
  );
  Draft draft;
  EXPECT_TRUE(draft.Update(values.data(), Count(values)));
  EXPECT_TRUE(draft.Open());
  EXPECT_TRUE(draft.PicksDeposit());
  EXPECT_EQ(draft.Plans(), 2);
  EXPECT_EQ(draft.LineCount(), 1);
  EXPECT_TRUE(draft.AimShown());
  EXPECT_TRUE(draft.RestsOnMap());
  EXPECT_EQ(draft.Id(0), 4);
  EXPECT_NEAR(draft.X(0), 100, 0);
  EXPECT_NEAR(draft.Y(0), 200, 0);
  EXPECT_NEAR(draft.Left(0), 90, 0);
  EXPECT_NEAR(draft.Top(0), 190, 0);
  EXPECT_NEAR(draft.Right(0), 110, 0);
  EXPECT_NEAR(draft.Bottom(0), 210, 0);
  EXPECT_TRUE(draft.Has(1, Draft::kNewest));
  EXPECT_FALSE(draft.Has(0, Draft::kNewest));
  EXPECT_EQ(draft.LineItem(0), 2);
  EXPECT_TRUE(draft.Has(draft.LineItem(0), Draft::kTaken));
  EXPECT_EQ(draft.AimItem(), 3);
  EXPECT_NEAR(draft.X(draft.AimItem()), 600, 0);
}

TEST(
  TouchDraft,
  DraftAnEmptyDraftPicksNoDepositAndNoFingerRests
)
{
  Draft draft;
  const Values values = Shown(false, {}, {}, std::nullopt);
  draft.Update(values.data(), Count(values));
  EXPECT_TRUE(draft.Open());
  EXPECT_EQ(draft.Plans(), 0);
  EXPECT_FALSE(draft.PicksDeposit());
  // No finger rests.
  EXPECT_FALSE(draft.RestsOnMap());
}

TEST(
  TouchDraft,
  DraftOnlyWholePlacesAreRead
)
{
  // The game says three plans, but the numbers hold two.
  Values values = Shown(false, {At(1, 100, 100, 10, kFree), At(2, 200, 100, 10, kFree)}, {}, std::nullopt);
  values[2] = 3;
  Draft draft;
  draft.Update(values.data(), 6 + 2 * 8 + 5);
  EXPECT_EQ(draft.Plans(), 2);
  EXPECT_EQ(draft.LineCount(), 0);
}

TEST(
  TouchDraft,
  DraftAnUpdateSaysWhetherAnythingChanged
)
{
  Values values = Shown(false, {At(1, 100, 100, 10, kFree)}, {}, std::nullopt);
  Draft draft;
  EXPECT_TRUE(draft.Update(values.data(), Count(values)));
  const Values copy = values;
  EXPECT_FALSE(draft.Update(copy.data(), Count(values)));
  // The first plan's x: after the head's 6 numbers, its id.
  values[7] = 101;
  EXPECT_TRUE(draft.Update(values.data(), Count(values)));
  EXPECT_NEAR(draft.X(0), 101, 0);
}

TEST(
  TouchDraft,
  DraftAFingerIsOnAPlanWithinItsBoxAlone
)
{
  const Draft draft = Made(Shown(false, {At(5, 100, 100, 10, kFree)}, {}, std::nullopt));
  EXPECT_EQ(draft.PlanAt(100, 100, 0), 5);
  EXPECT_EQ(draft.PlanAt(110, 100, 0), 5);
  EXPECT_EQ(draft.PlanAt(90, 90, 0), 5);
  // Just past its ground, where a building goes against it, the finger is on no plan.
  EXPECT_EQ(draft.PlanAt(111, 100, 0), 0);
  EXPECT_EQ(draft.PlanAt(100, 89, 0), 0);
}

TEST(
  TouchDraft,
  DraftTheNewestPlanIsFoundFirst
)
{
  const Draft draft =
    Made(Shown(false, {At(1, 100, 100, 10, kFree), At(2, 110, 100, 10, Draft::kNewest | kFree)}, {}, std::nullopt));
  EXPECT_EQ(draft.PlanAt(104, 100, 0), 2);
  EXPECT_EQ(draft.PlanAt(95, 100, 0), 1);
}

TEST(
  TouchDraft,
  DraftASmallPlanIsAtLeastItsLeastAboutItsMiddle
)
{
  // Far away its ground is a pixel on the screen: a finger finds it within the least half side.
  const Draft draft = Made(Shown(false, {At(3, 100, 100, 0.5f, kFree)}, {}, std::nullopt));
  EXPECT_EQ(draft.PlanAt(112, 100, 12), 3);
  EXPECT_EQ(draft.PlanAt(113, 100, 12), 0);
  EXPECT_EQ(draft.PlanAt(101, 100, 0), 0);
}

TEST(
  TouchDraft,
  DraftAPlanUnderAPanelIsNotUnderTheFinger
)
{
  // A finger there is on the panel, which takes it.
  const Draft draft =
    Made(Shown(false, {At(1, 100, 100, 10, kFree), At(2, 100, 100, 10, Draft::kNewest)}, {}, std::nullopt));
  EXPECT_EQ(draft.PlanAt(100, 100, 0), 1);
}

TEST(
  TouchDraft,
  DraftAPlansNumberTellsWhetherItIsTheNewestOrOnADeposit
)
{
  const Draft draft = Made(Shown(
    true,
    {At(1, 100, 100, 10, Draft::kOnDeposit | kFree), At(2, 200, 100, 10, Draft::kNewest | kFree)},
    {},
    std::nullopt
  ));
  EXPECT_TRUE(draft.OnDeposit(1));
  EXPECT_FALSE(draft.OnDeposit(2));
  EXPECT_TRUE(draft.Newest(2));
  EXPECT_FALSE(draft.Newest(1));
  // A number no plan has.
  EXPECT_FALSE(draft.Newest(7));
}
