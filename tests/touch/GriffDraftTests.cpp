// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
// Engine addition (issue #480): the touch scheme Griff's draft (src/moho/ui/GriffDraft.h): where a plan lands, the
// ground plans take, the line from the newest plan, the move of the whole draft and its limit, and the pixel a
// building's click goes to. Buildings as FAF's UEF ones: the power generator (a cell, its skirt 2 by 2 about it), the
// mass extractor (the same, on a mass deposit), the land factory (5 cells, its skirt 8 by 8), the wall (a cell, its
// skirt the cell); FAF drags each (DRAGBUILD).

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

#include "moho/ui/GriffDraft.h"

#include <gtest/gtest.h>

namespace
{
  using moho::griff::draft::Building;
  using moho::griff::draft::Candidate;
  using moho::griff::draft::Deposit;
  using moho::griff::draft::Draft;
  using moho::griff::draft::Place;
  using moho::griff::draft::Placed;
  using moho::griff::draft::Plan;

  Building Generator()
  {
    return Building{"ueb1101", 1, 1, -0.5f, -0.5f, 2, 2, Deposit::kNone, true};
  }

  Building Extractor()
  {
    return Building{"ueb1103", 1, 1, -0.5f, -0.5f, 2, 2, Deposit::kMass, true};
  }

  Building Factory()
  {
    return Building{"ueb0101", 5, 5, -1.5f, -1.5f, 8, 8, Deposit::kNone, true};
  }

  Building Wall()
  {
    return Building{"ueb5101", 1, 1, 0, 0, 1, 1, Deposit::kNone, true};
  }

  /// A camera that shows the world evenly: `unitsPerPixel` world units a pixel across and down, a place at `shownX`,
  /// `shownY` on the picture, and down the picture `skew` world units of x a pixel of y as well (a camera turned and
  /// pitched).
  struct Camera
  {
    float unitsPerPixel = 1;
    Place place;
    float shownX = 0;
    float shownY = 0;
    float skew = 0;

    [[nodiscard]] Place Under(
      const int pixelX,
      const int pixelY
    ) const
    {
      const float across = static_cast<float>(pixelX) - shownX;
      const float down = static_cast<float>(pixelY) - shownY;
      return Place{place.x + unitsPerPixel * across, place.z + unitsPerPixel * down + skew * across};
    }
  };

  /// The pixel ClickPixel picks for a building at `camera.place`, by where FAF's click at each pixel builds it under
  /// this camera; false where none builds it there.
  bool ClickFor(
    const Building& building,
    const std::vector<Candidate>& deposits,
    const Camera& camera,
    int& clickX,
    int& clickY
  )
  {
    const auto lands = [&](const int pixelX, const int pixelY) {
      const Place under = camera.Under(pixelX, pixelY);
      return moho::griff::draft::LandsAt(building, deposits, camera.place, under.x, under.z);
    };
    return moho::griff::draft::ClickPixel(camera.shownX, camera.shownY, lands, clickX, clickY);
  }

  /// FAF's own check, as the game asks it: everything free, or nothing.
  bool Anywhere(
    const Building&,
    float,
    float
  )
  {
    return true;
  }

  bool Nowhere(
    const Building&,
    float,
    float
  )
  {
    return false;
  }

  void CheckPlaces(
    const std::vector<Place>& places,
    const std::vector<Place>& expected
  )
  {
    EXPECT_EQ(places.size(), expected.size());
    for (std::size_t at = 0; at < places.size() && at < expected.size(); ++at) {
      EXPECT_EQ(places[at].x, expected[at].x);
      EXPECT_EQ(places[at].z, expected[at].z);
    }
  }

  /// A draft of generators with plans at these places.
  Draft Generators(
    const std::vector<Place>& places
  )
  {
    Draft draft;
    draft.Pick(Generator());
    for (const Place& at : places) {
      EXPECT_TRUE(draft.PlaceAt(at.x, at.z, Anywhere) == Placed::kPlaced);
    }
    return draft;
  }

  /// The places FAF's build drag goes through for a click (src/moho/ui/CUIWorldViewEvents.cpp), each ordered where
  /// FAF's own check lets it: UIBuildDragger starts where FAF's ghost put the building at the press (`ghost`: for a
  /// deposit's building the middle of the deposit's cell it snapped to) and, for a building FAF drags, as every mass
  /// extractor, ends at the surface point under the release (`under`, ReleaseDrag); IssueBuildDragOrders rounds both to
  /// the footprint's first cell and steps from one to the other by the larger skirt (InitBuildDragStepState).
  std::vector<Place> FafDrag(
    const Building& building,
    const Place& ghost,
    const Place& under
  )
  {
    const float halfX = static_cast<float>(building.footprintX) * 0.5f;
    const float halfZ = static_cast<float>(building.footprintZ) * 0.5f;
    const float startX = static_cast<float>(std::lrintf(ghost.x - halfX));
    const float startZ = static_cast<float>(std::lrintf(ghost.z - halfZ));
    const float deltaX = static_cast<float>(std::lrintf(under.x - halfX)) - startX;
    const float deltaZ = static_cast<float>(std::lrintf(under.z - halfZ)) - startZ;
    const float stride = (std::max)(building.skirtSizeX, building.skirtSizeZ);
    const float most = (std::max)(std::fabs(deltaX), std::fabs(deltaZ));
    float stepX = 0;
    float stepZ = 0;
    int count = 1;
    if (most != 0) {
      stepX = deltaX / most * stride;
      stepZ = deltaZ / most * stride;
      const float raw = most / stride;
      const float rounded = std::nearbyintf(raw);
      count = static_cast<int>(rounded) + (raw < rounded ? -1 : 0) + 1;
    }
    std::vector<Place> places;
    float x = startX;
    float z = startZ;
    for (int step = 0; step < count; ++step) {
      places.push_back(Place{static_cast<float>(std::lrintf(x)) + halfX, static_cast<float>(std::lrintf(z)) + halfZ});
      x += stepX;
      z += stepZ;
    }
    return places;
  }
} // namespace

TEST(
  GriffDraft,
  SnapsAsFafPlacesAFootprint
)
{
  // A footprint of an odd size stands in the middle of a cell, an even one on a cell's corner.
  EXPECT_EQ(moho::griff::draft::Snap(10.3f, 1), 10.5f);
  EXPECT_EQ(moho::griff::draft::Snap(10.9f, 1), 10.5f);
  EXPECT_EQ(moho::griff::draft::Snap(10.3f, 2), 10.0f);
  EXPECT_EQ(moho::griff::draft::Snap(10.7f, 2), 11.0f);
  EXPECT_EQ(moho::griff::draft::Snap(13.2f, 5), 13.5f);
  // FAF rounds the footprint's first cell to the nearest, ties to the even one (GetFootprintRect).
  EXPECT_EQ(moho::griff::draft::Snap(11.5f, 2), 11.0f);
  EXPECT_EQ(moho::griff::draft::Snap(12.5f, 2), 13.0f);
}

TEST(
  GriffDraft,
  APlanTakesItsSkirt
)
{
  const moho::griff::draft::Rect generator = moho::griff::draft::SkirtRect(Generator(), 10.5f, 20.5f);
  EXPECT_EQ(generator.x0, 9.5f);
  EXPECT_EQ(generator.x1, 11.5f);
  EXPECT_EQ(generator.z0, 19.5f);
  EXPECT_EQ(generator.z1, 21.5f);
  const moho::griff::draft::Rect factory = moho::griff::draft::SkirtRect(Factory(), 102.5f, 52.5f);
  EXPECT_EQ(factory.x0, 98.5f);
  EXPECT_EQ(factory.x1, 106.5f);
  // Without a skirt of its own a building takes its footprint.
  const moho::griff::draft::Rect bare =
    moho::griff::draft::SkirtRect(Building{"bare", 3, 1, 0, 0, 0, 0, Deposit::kNone}, 10.5f, 10.5f);
  EXPECT_EQ(bare.x0, 9.0f);
  EXPECT_EQ(bare.x1, 12.0f);
  EXPECT_EQ(bare.z0, 10.0f);
  EXPECT_EQ(bare.z1, 11.0f);
}

TEST(
  GriffDraft,
  PlansWhoseSkirtsTouchTakeNoGroundOfEachOther
)
{
  const Draft draft = Generators({{10.5f, 10.5f}});
  EXPECT_FALSE(draft.OnPlan(Generator(), 12.5f, 10.5f));
  EXPECT_FALSE(draft.OnPlan(Generator(), 12.5f, 12.5f));
  EXPECT_TRUE(draft.OnPlan(Generator(), 11.5f, 10.5f));
  EXPECT_TRUE(draft.OnPlan(Generator(), 10.5f, 11.5f));
  // A plan's own ground is not taken from it.
  EXPECT_FALSE(draft.OnPlan(Generator(), 10.5f, 10.5f, draft.Plans()[0].id));
}

TEST(
  GriffDraft,
  ATapPlacesAPlanOnFafsGrid
)
{
  Draft draft;
  EXPECT_FALSE(draft.Open());
  draft.Pick(Generator());
  EXPECT_TRUE(draft.Open());
  EXPECT_TRUE(draft.PlaceAt(10.2f, 20.9f, Anywhere) == Placed::kPlaced);
  EXPECT_EQ(draft.Plans().size(), std::size_t{1});
  EXPECT_EQ(draft.Plans()[0].x, 10.5f);
  EXPECT_EQ(draft.Plans()[0].z, 20.5f);
}

TEST(
  GriffDraft,
  RefusesGroundThatIsTaken
)
{
  Draft draft = Generators({{10.5f, 10.5f}});
  // Another plan's ground.
  EXPECT_TRUE(draft.PlaceAt(11.2f, 10.6f, Anywhere) == Placed::kTaken);
  // FAF's own check, asked at the snapped place.
  float askedX = 0;
  float askedZ = 0;
  const auto refused = [&](const Building&, const float x, const float z) {
    askedX = x;
    askedZ = z;
    return false;
  };
  EXPECT_TRUE(draft.PlaceAt(30.2f, 30.9f, refused) == Placed::kTaken);
  EXPECT_EQ(askedX, 30.5f);
  EXPECT_EQ(askedZ, 30.5f);
  EXPECT_EQ(draft.Plans().size(), std::size_t{1});
}

TEST(
  GriffDraft,
  HoldsThirtyPlans
)
{
  Draft draft;
  draft.Pick(Generator());
  for (int at = 0; at < 30; ++at) {
    EXPECT_TRUE(draft.PlaceAt(10.5f + 2 * at, 10.5f, Anywhere) == Placed::kPlaced);
  }
  EXPECT_TRUE(draft.Full());
  EXPECT_TRUE(draft.PlaceAt(10.5f, 30.5f, Anywhere) == Placed::kFull);
  // Taken ground says so before the draft's limit.
  EXPECT_TRUE(draft.PlaceAt(10.5f, 10.5f, Anywhere) == Placed::kTaken);
  EXPECT_EQ(draft.Plans().size(), std::size_t{30});
}

TEST(
  GriffDraft,
  AnExtractorGoesOnTheNearestFreeDepositWithinReach
)
{
  Draft draft;
  draft.Pick(Extractor());
  // Deposits on the screen at 100, 160 and 400 pixels across; the finger at 120, reach 50.
  const std::vector<Candidate> deposits{
    {100, 300, {50.5f, 50.5f}}, {160, 300, {80.5f, 50.5f}}, {400, 300, {200.5f, 50.5f}}
  };
  EXPECT_EQ(draft.NearestFree(deposits, 120, 300, 50, Anywhere), 0);
  EXPECT_TRUE(draft.PlaceOnDeposit(deposits, 120, 300, 50, Anywhere) == Placed::kPlaced);
  EXPECT_EQ(draft.Plans().back().x, 50.5f);
  // That deposit has a plan now: the next nearest within reach.
  EXPECT_EQ(draft.NearestFree(deposits, 120, 300, 50, Anywhere), 1);
  // One FAF refuses (an extractor on it) is not free either.
  const auto onlyFar = [](const Building&, const float x, float) {
    return x > 100;
  };
  EXPECT_EQ(draft.NearestFree(deposits, 120, 300, 50, onlyFar), -1);
  EXPECT_TRUE(draft.PlaceOnDeposit(deposits, 120, 300, 50, onlyFar) == Placed::kNoFreeDeposit);
  // Beyond reach.
  EXPECT_TRUE(draft.PlaceOnDeposit(deposits, 300, 300, 50, Anywhere) == Placed::kNoFreeDeposit);
}

TEST(
  GriffDraft,
  ABoxGivesEveryFreeDepositInItAPlan
)
{
  Draft draft;
  draft.Pick(Extractor());
  EXPECT_TRUE(draft.PlaceOnDeposit({{100, 300, {50.5f, 50.5f}}}, 100, 300, 50, Anywhere) == Placed::kPlaced);
  const std::vector<Candidate> inBox{
    {100, 300, {50.5f, 50.5f}}, {160, 300, {80.5f, 50.5f}}, {220, 300, {110.5f, 50.5f}}
  };
  bool full = true;
  const auto notTheLast = [](const Building&, const float x, float) {
    return x < 100;
  };
  EXPECT_EQ(draft.PlaceOnDeposits(inBox, notTheLast, full), std::size_t{1});
  EXPECT_FALSE(full);
  EXPECT_EQ(draft.Plans().size(), std::size_t{2});
  EXPECT_EQ(draft.Plans().back().x, 80.5f);
}

TEST(
  GriffDraft,
  ABoxStopsWhenTheDraftIsFull
)
{
  Draft draft;
  draft.Pick(Generator());
  for (int at = 0; at < 29; ++at) {
    EXPECT_TRUE(draft.PlaceAt(10.5f + 2 * at, 10.5f, Anywhere) == Placed::kPlaced);
  }
  draft.Pick(Extractor());
  bool full = false;
  EXPECT_EQ(
    draft.PlaceOnDeposits({{0, 0, {300.5f, 300.5f}}, {0, 0, {310.5f, 300.5f}}}, Anywhere, full), std::size_t{1}
  );
  EXPECT_TRUE(full);
}

TEST(
  GriffDraft,
  ATapOnAPlanRemovesItAndNumbersAreNotReused
)
{
  Draft draft = Generators({{10.5f, 10.5f}, {12.5f, 10.5f}});
  const int first = draft.Plans()[0].id;
  const int second = draft.Plans()[1].id;
  EXPECT_TRUE(first != second);
  EXPECT_TRUE(draft.Remove(first));
  EXPECT_FALSE(draft.Remove(first));
  EXPECT_EQ(draft.Plans().size(), std::size_t{1});
  EXPECT_EQ(draft.Plans()[0].id, second);
  EXPECT_TRUE(draft.PlaceAt(10.5f, 10.5f, Anywhere) == Placed::kPlaced);
  EXPECT_TRUE(draft.Plans()[1].id != first);
  EXPECT_TRUE(draft.Plans()[1].id != second);
}

TEST(
  GriffDraft,
  ALineStepsByTheSkirtInEightDirections
)
{
  const Place from{10.5f, 10.5f};
  // Across, the other axis well under tan 22.5 degrees of it: 3.45 steps of 2 make 3 generators side by side.
  CheckPlaces(
    moho::griff::draft::Line(Generator(), from, {17.4f, 10.9f}), {{12.5f, 10.5f}, {14.5f, 10.5f}, {16.5f, 10.5f}}
  );
  CheckPlaces(
    moho::griff::draft::Line(Generator(), from, {4.5f, 10.5f}), {{8.5f, 10.5f}, {6.5f, 10.5f}, {4.5f, 10.5f}}
  );
  // Diagonal: both axes count.
  CheckPlaces(
    moho::griff::draft::Line(Generator(), from, {16.5f, 16.3f}), {{12.5f, 12.5f}, {14.5f, 14.5f}, {16.5f, 16.5f}}
  );
  CheckPlaces(moho::griff::draft::Line(Generator(), from, {6.5f, 14.5f}), {{8.5f, 12.5f}, {6.5f, 14.5f}});
  // Steep, the other axis under tan 22.5 degrees: straight down; just over it: diagonal.
  CheckPlaces(
    moho::griff::draft::Line(Generator(), from, {11.3f, 18.5f}),
    {{10.5f, 12.5f}, {10.5f, 14.5f}, {10.5f, 16.5f}, {10.5f, 18.5f}}
  );
  CheckPlaces(
    moho::griff::draft::Line(Generator(), from, {13.9f, 18.5f}),
    {{12.5f, 12.5f}, {14.5f, 14.5f}, {16.5f, 16.5f}, {18.5f, 18.5f}}
  );
  // Nothing before half a step.
  CheckPlaces(moho::griff::draft::Line(Generator(), from, {11.4f, 10.5f}), {});
  CheckPlaces(moho::griff::draft::Line(Generator(), from, {11.6f, 10.5f}), {{12.5f, 10.5f}});
  // A factory steps by its skirt of 8.
  CheckPlaces(moho::griff::draft::Line(Factory(), {102.5f, 52.5f}, {121, 53}), {{110.5f, 52.5f}, {118.5f, 52.5f}});
}

TEST(
  GriffDraft,
  ALineOfAnOblongBuildingCountsInItsOwnSteps
)
{
  // A skirt 8 across and 4 deep: one step each way is its diagonal.
  const Building oblong{"oblong", 6, 2, -1, -1, 8, 4, Deposit::kNone};
  CheckPlaces(moho::griff::draft::Line(oblong, {100, 100}, {108, 104}), {{108, 104}});
  CheckPlaces(moho::griff::draft::Line(oblong, {100, 100}, {100, 112}), {{100, 104}, {100, 108}, {100, 112}});
}

TEST(
  GriffDraft,
  ALineGoesFromTheNewestPlanUnlessItIsOnADeposit
)
{
  Draft draft = Generators({{10.5f, 10.5f}, {10.5f, 30.5f}});
  EXPECT_TRUE(draft.LineStart() != nullptr && draft.LineStart()->z == 30.5f);
  // Its places, each with whether it is free: one on an older plan is not.
  const auto line = draft.LineTo(10.5f, 10.5f, Anywhere);
  EXPECT_EQ(line.size(), std::size_t{10});
  EXPECT_TRUE(line.front().second);
  EXPECT_FALSE(line.back().second);
  draft.Pick(Extractor());
  EXPECT_TRUE(draft.PlaceOnDeposit({{0, 0, {50.5f, 50.5f}}}, 0, 0, 10, Anywhere) == Placed::kPlaced);
  EXPECT_TRUE(draft.LineStart() == nullptr);
  EXPECT_TRUE(draft.LineTo(70.5f, 50.5f, Anywhere).empty());
}

// LineTo asks FAF's own check (USERUNIT_CanBeBuiltAt: OCCUPY_Check, a spatial query, a walk over every queued command)
// once per place, on each coalesced move of the finger, while the touch layer is shown at most kMaxPlans of them and
// the lift adds at most kMaxPlans less the plans. A wall dragged 400 world units from the newest plan, as zoomed out:
// no more than a draft holds.
TEST(
  GriffDraft,
  ALineAsksNoMorePlacesThanTheDraftCouldHold
)
{
  Draft draft;
  draft.Pick(Wall());
  EXPECT_TRUE(draft.PlaceAt(10.5f, 10.5f, Anywhere) == Placed::kPlaced);
  std::size_t asked = 0;
  const auto counting = [&asked](const Building&, float, float) {
    ++asked;
    return true;
  };
  const auto line = draft.LineTo(410.5f, 10.5f, counting);
  EXPECT_TRUE(line.size() <= Draft::kMaxPlans);
  EXPECT_TRUE(asked <= Draft::kMaxPlans);
}

// The touch layer is shown the line's first kMaxPlans places; the lift must add none beyond them, also where some of
// the shown ones are taken. Generators from 10.5 towards 90.5: 40 places 2 apart, FAF refuses the 11 from 14.5 to 34.5;
// the preview ends at 70.5.
TEST(
  GriffDraft,
  ALineAddsNoPlaceItsPreviewDidNotShow
)
{
  Draft draft;
  draft.Pick(Generator());
  EXPECT_TRUE(draft.PlaceAt(10.5f, 10.5f, Anywhere) == Placed::kPlaced);
  const auto refused = [](const Building&, const float x, float) {
    return !(x >= 14 && x <= 35);
  };
  const auto preview = draft.LineTo(90.5f, 10.5f, refused);
  const std::size_t shown = preview.size() < Draft::kMaxPlans ? preview.size() : Draft::kMaxPlans;
  EXPECT_TRUE(shown > 0);
  const float lastShown = shown > 0 ? preview[shown - 1].first.x : 0;
  (void)draft.AddLine(90.5f, 10.5f, refused);
  for (const Plan& plan : draft.Plans()) {
    EXPECT_TRUE(plan.x <= lastShown);
  }
}

// FAF places a building by the world point under the click's whole pixel (IssueBuildDragOrders: its first cell by
// Snap). Zoomed far out on a 20 km map (1024 world units on a 768-line picture) a pixel spans about 1.3 world units:
// the pixel nearest a generator's middle at 100.5 (its cell 100), which the camera shows at 640.45, has its world point
// at 99.915, in cell 99, and the one across at 101.215, in cell 101. No pixel builds it there: none is clicked, and the
// camera comes closer for it first. Where the middle is shown nearer a pixel, that pixel builds it there.
TEST(
  GriffDraft,
  ATicksClickLandsInItsPlansCellWhenAPixelSpansMoreThanAUnit
)
{
  int clickX = -1;
  int clickY = -1;
  EXPECT_FALSE(ClickFor(Generator(), {}, Camera{1.3f, {100.5f, 50.5f}, 640.45f, 300.45f}, clickX, clickY));
  EXPECT_TRUE(ClickFor(Generator(), {}, Camera{1.3f, {100.5f, 50.5f}, 640.2f, 300.3f}, clickX, clickY));
  EXPECT_EQ(clickX, 640);
  EXPECT_EQ(clickY, 300);
  // The camera at half the zoom: the nearest pixel.
  EXPECT_TRUE(ClickFor(Generator(), {}, Camera{0.65f, {100.5f, 50.5f}, 640.45f, 300.45f}, clickX, clickY));
  EXPECT_EQ(clickX, 640);
  EXPECT_EQ(clickY, 300);
  // A factory's middle is no more forgiving: its cells are as wide.
  EXPECT_FALSE(ClickFor(Factory(), {}, Camera{1.3f, {102.5f, 52.5f}, 640.45f, 300.45f}, clickX, clickY));
}

// A pitched or turned camera: down the picture the world's z moves by a pixel's x too. The pixel nearest the middle
// lands a cell off on z; the one across the middle on y lands in the plan's cell, and is clicked.
TEST(
  GriffDraft,
  AClickGoesAcrossTheMiddleWhereTheNearestPixelLandsOff
)
{
  int clickX = -1;
  int clickY = -1;
  const Camera turned{0.9f, {100.5f, 50.5f}, 640.4f, 300.45f, 0.3f};
  const Place nearest = turned.Under(640, 300);
  EXPECT_EQ(moho::griff::draft::Snap(nearest.z, 1), 49.5f);
  EXPECT_TRUE(ClickFor(Generator(), {}, turned, clickX, clickY));
  EXPECT_EQ(clickX, 640);
  EXPECT_EQ(clickY, 301);
}

// An extractor's click lands on the deposit FAF's ghost snaps to: from its first cell under the cursor, floored, the
// deposit whose middle cell is nearest, the first of the nearest (FindClosestDeposit). Two mass deposits 2 apart, as
// adjacent ones, the neighbour first in FAF's list; zoomed out to 1.6 world units a pixel. The pixel nearest the plan's
// deposit is as near the neighbour, which wins; the one across the middle snaps to the plan's.
TEST(
  GriffDraft,
  AnExtractorsClickLandsOnItsPlansDepositNotItsNeighbours
)
{
  const std::vector<Candidate> deposits{{0, 0, {99.5f, 51.5f}}, {0, 0, {101.5f, 51.5f}}};
  EXPECT_EQ(moho::griff::draft::SnappedDeposit(deposits, Extractor(), 101.02f, 51.5f), 0);
  EXPECT_EQ(moho::griff::draft::SnappedDeposit(deposits, Extractor(), 102.62f, 51.5f), 1);
  EXPECT_EQ(moho::griff::draft::SnappedDeposit({}, Extractor(), 102.62f, 51.5f), -1);
  int clickX = -1;
  int clickY = -1;
  EXPECT_TRUE(ClickFor(Extractor(), deposits, Camera{1.6f, {101.5f, 51.5f}, 640.3f, 300.0f}, clickX, clickY));
  EXPECT_EQ(clickX, 641);
  EXPECT_EQ(clickY, 300);
  // The neighbour's plan, from the same place on the picture: its own deposit.
  EXPECT_TRUE(ClickFor(Extractor(), deposits, Camera{1.6f, {99.5f, 51.5f}, 640.3f, 300.0f}, clickX, clickY));
  EXPECT_EQ(clickX, 640);
}

// An extractor's click must make FAF's drag build its plan's deposit alone. Mass deposits A, B and C in a row 2 apart,
// A first in FAF's list, the plan on B, zoomed out to 1.6 world units a pixel with B's middle shown at 640.05: the
// nearest pixel ties A and B and snaps to A, so ClickPixel takes the one across the middle, which snaps to B. But its
// world point is in cell 103: FAF's drag from B's cell (101) to there has two steps, and the second is C, a free
// deposit, where FAF orders an extractor that no plan asked for. No pixel about B's middle builds B alone here: the
// camera comes closer, and there one does.
TEST(
  GriffDraft,
  AnExtractorsClickBuildsOnlyItsPlansDepositAlsoInARowOfThem
)
{
  const std::vector<Candidate> deposits{{0, 0, {99.5f, 51.5f}}, {0, 0, {101.5f, 51.5f}}, {0, 0, {103.5f, 51.5f}}};
  const Place b{101.5f, 51.5f};
  const Camera far{1.6f, b, 640.05f, 300.0f};
  const Place across = far.Under(641, 300);
  EXPECT_EQ(moho::griff::draft::SnappedDeposit(deposits, Extractor(), across.x, across.z), 1);
  CheckPlaces(FafDrag(Extractor(), b, across), {b, {103.5f, 51.5f}});
  EXPECT_FALSE(moho::griff::draft::DragsOnePlace(Extractor(), b, across.x, across.z));
  int clickX = -1;
  int clickY = -1;
  EXPECT_FALSE(ClickFor(Extractor(), deposits, far, clickX, clickY));
  const Camera closer{0.25f, b, 640.05f, 300.0f};
  EXPECT_TRUE(ClickFor(Extractor(), deposits, closer, clickX, clickY));
  const Place under = closer.Under(clickX, clickY);
  EXPECT_EQ(moho::griff::draft::SnappedDeposit(deposits, Extractor(), under.x, under.z), 1);
  CheckPlaces(FafDrag(Extractor(), b, under), {b});
}

// The rule FAF's drag sets is one step, not the deposit's own cell: with A and B only (...NotItsNeighbours above), the
// pixel across B's middle at 640.3 lands in cell 102, one from B's: FAF's drag from B has one step, B alone, and that
// pixel is still the click. A rule that wanted the raw point in B's cell would refuse it and move the camera for
// nothing.
TEST(
  GriffDraft,
  AnExtractorsClickMayLandACellBesideItsDepositWhereFafsDragHasOneStep
)
{
  const std::vector<Candidate> deposits{{0, 0, {99.5f, 51.5f}}, {0, 0, {101.5f, 51.5f}}};
  const Place b{101.5f, 51.5f};
  const Camera far{1.6f, b, 640.3f, 300.0f};
  int clickX = -1;
  int clickY = -1;
  EXPECT_TRUE(ClickFor(Extractor(), deposits, far, clickX, clickY));
  EXPECT_EQ(clickX, 641);
  EXPECT_EQ(clickY, 300);
  CheckPlaces(FafDrag(Extractor(), b, far.Under(clickX, clickY)), {b});
}

// FAF drags only a building of its DRAGBUILD category: one it does not drag, as a mod's extractor without it, builds
// where its ghost snapped at the press, wherever the release's world point is. Its click in the row above lands across
// the middle.
TEST(
  GriffDraft,
  OnlyABuildingFafDragsIsKeptToOneStep
)
{
  const std::vector<Candidate> deposits{{0, 0, {99.5f, 51.5f}}, {0, 0, {101.5f, 51.5f}}, {0, 0, {103.5f, 51.5f}}};
  const Place b{101.5f, 51.5f};
  Building undragged = Extractor();
  undragged.drags = false;
  int clickX = -1;
  int clickY = -1;
  EXPECT_TRUE(ClickFor(undragged, deposits, Camera{1.6f, b, 640.05f, 300.0f}, clickX, clickY));
  EXPECT_EQ(clickX, 641);
}

// FAF's drag steps by the larger skirt along the axis the drag goes furthest on, either one: two cells down a column of
// deposits are a second step as two across a row are. With no skirt to step by, a drag that goes anywhere orders
// nothing.
TEST(
  GriffDraft,
  ADragStepsByTheLargerSkirtOnEitherAxis
)
{
  const Place b{101.5f, 51.5f};
  EXPECT_TRUE(moho::griff::draft::DragsOnePlace(Extractor(), b, 102.4f, 52.4f));
  EXPECT_FALSE(moho::griff::draft::DragsOnePlace(Extractor(), b, 101.5f, 53.6f));
  EXPECT_FALSE(moho::griff::draft::DragsOnePlace(Extractor(), b, 99.4f, 51.5f));
  Building oblong = Extractor();
  oblong.skirtSizeZ = 4;
  EXPECT_TRUE(moho::griff::draft::DragsOnePlace(oblong, b, 104.6f, 51.5f));
  EXPECT_FALSE(moho::griff::draft::DragsOnePlace(oblong, b, 105.6f, 51.5f));
  Building bare = Extractor();
  bare.skirtSizeX = 0;
  bare.skirtSizeZ = 0;
  EXPECT_TRUE(moho::griff::draft::DragsOnePlace(bare, b, 101.7f, 51.2f));
  EXPECT_FALSE(moho::griff::draft::DragsOnePlace(bare, b, 102.6f, 51.5f));
}

TEST(
  GriffDraft,
  ALineAddsItsFreePlacesInOrderUntilTheDraftIsFull
)
{
  Draft draft = Generators({{10.5f, 10.5f}});
  const auto notAtFourteen = [](const Building&, const float x, float) {
    return x != 14.5f;
  };
  EXPECT_TRUE(draft.AddLine(18.5f, 10.5f, notAtFourteen));
  EXPECT_EQ(draft.Plans().size(), std::size_t{4});
  EXPECT_EQ(draft.Plans()[1].x, 12.5f);
  EXPECT_EQ(draft.Plans()[2].x, 16.5f);
  EXPECT_EQ(draft.Plans()[3].x, 18.5f);
  // From the newest, 26 room left: a line 40 steps long, of 30 places, fills the draft and says so.
  EXPECT_FALSE(draft.AddLine(18.5f + 80, 10.5f, Anywhere));
  EXPECT_EQ(draft.Plans().size(), Draft::kMaxPlans);
}

TEST(
  GriffDraft,
  AMoveTakesEveryPlanButThoseOnDepositsInWholeUnits
)
{
  Draft draft = Generators({{10.5f, 10.5f}, {12.5f, 10.5f}});
  draft.Pick(Extractor());
  EXPECT_TRUE(draft.PlaceOnDeposit({{0, 0, {50.5f, 50.5f}}}, 0, 0, 10, Anywhere) == Placed::kPlaced);
  draft.MoveBegin();
  draft.MoveBy(3.4f, -1.6f);
  EXPECT_EQ(draft.Plans()[0].x, 13.5f);
  EXPECT_EQ(draft.Plans()[0].z, 8.5f);
  EXPECT_EQ(draft.Plans()[1].x, 15.5f);
  EXPECT_EQ(draft.Plans()[2].x, 50.5f);
  EXPECT_EQ(draft.Plans()[2].z, 50.5f);
  // Each move counts from where the move began.
  draft.MoveBy(1, 0);
  EXPECT_EQ(draft.Plans()[0].x, 11.5f);
  EXPECT_EQ(draft.Plans()[0].z, 10.5f);
  draft.MoveEnd();
  EXPECT_FALSE(draft.Moving());
  draft.MoveBy(5, 5);
  EXPECT_EQ(draft.Plans()[0].x, 11.5f);
}

TEST(
  GriffDraft,
  AMoveGivenUpPutsThePlansBack
)
{
  Draft draft = Generators({{10.5f, 10.5f}, {12.5f, 10.5f}});
  draft.MoveBegin();
  draft.MoveBy(7, 7);
  draft.MoveAbort();
  EXPECT_EQ(draft.Plans()[0].x, 10.5f);
  EXPECT_EQ(draft.Plans()[1].z, 10.5f);
  EXPECT_FALSE(draft.Moving());
}

TEST(
  GriffDraft,
  APlanOnAnotherOrOnRefusedGroundIsTaken
)
{
  Draft draft = Generators({{10.5f, 10.5f}, {12.5f, 10.5f}});
  EXPECT_FALSE(draft.Taken(draft.Plans()[0], Anywhere));
  EXPECT_TRUE(draft.Taken(draft.Plans()[0], Nowhere));
  // A move of the generators onto an extractor's plan, which stays: both are taken.
  draft.Pick(Extractor());
  EXPECT_TRUE(draft.PlaceOnDeposit({{0, 0, {16.5f, 10.5f}}}, 0, 0, 10, Anywhere) == Placed::kPlaced);
  draft.MoveBegin();
  draft.MoveBy(4, 0);
  EXPECT_TRUE(draft.Taken(draft.Plans()[1], Anywhere));
  EXPECT_TRUE(draft.Taken(draft.Plans()[2], Anywhere));
  EXPECT_FALSE(draft.Taken(draft.Plans()[0], Anywhere));
}

TEST(
  GriffDraft,
  OnlyWhatCanBeBuiltIsOrderedInItsOrder
)
{
  Draft draft = Generators({{10.5f, 10.5f}, {12.5f, 10.5f}, {14.5f, 10.5f}});
  draft.Pick(Extractor());
  EXPECT_TRUE(draft.PlaceOnDeposit({{0, 0, {20.5f, 10.5f}}}, 0, 0, 10, Anywhere) == Placed::kPlaced);
  draft.MoveBegin();
  draft.MoveBy(6, 0);
  draft.MoveEnd();
  // FAF refuses the middle one; the last generator now takes the extractor's ground, which comes after it.
  const auto notTheMiddle = [](const Building&, const float x, float) {
    return x != 18.5f;
  };
  const std::vector<Plan> buildable = draft.Buildable(notTheMiddle);
  EXPECT_EQ(buildable.size(), std::size_t{2});
  EXPECT_EQ(buildable[0].x, 16.5f);
  EXPECT_EQ(buildable[1].x, 20.5f);
  EXPECT_EQ(buildable[1].id, draft.Plans()[2].id);
}

TEST(
  GriffDraft,
  AnotherBuildingKeepsThePlansAndCloseEndsAll
)
{
  Draft draft = Generators({{10.5f, 10.5f}});
  draft.Pick(Factory());
  EXPECT_TRUE(draft.PlaceAt(102.2f, 52.7f, Anywhere) == Placed::kPlaced);
  EXPECT_TRUE(draft.BuildingOf(draft.Plans()[0]).id == "ueb1101");
  EXPECT_TRUE(draft.BuildingOf(draft.Plans()[1]).id == "ueb0101");
  EXPECT_EQ(draft.Plans()[1].x, 102.5f);
  // Picked again, a known building is the next plans' again.
  draft.Pick(Generator());
  EXPECT_TRUE(draft.Picked().id == "ueb1101");
  EXPECT_TRUE(draft.PlaceAt(14.5f, 10.5f, Anywhere) == Placed::kPlaced);
  EXPECT_EQ(draft.Plans()[2].building, draft.Plans()[0].building);
  draft.Close();
  EXPECT_FALSE(draft.Open());
  EXPECT_TRUE(draft.Plans().empty());
}
