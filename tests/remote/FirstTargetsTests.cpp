// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
// What the client takes its engineers to reclaim first on an attack-move or a patrol (remote/client/FirstTargets.h),
// from the frames and the army records it holds.

#include <algorithm>
#include <cstdint>
#include <initializer_list>
#include <optional>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include "moho/command/SSTICommandIssueData.h"
#include "moho/resource/RResId.h"
#include "moho/resource/blueprints/RPropBlueprint.h"
#include "moho/resource/blueprints/RUnitBlueprint.h"
#include "moho/sim/STIMap.h"
#include "moho/sim/SimDriver.h"
#include "remote/client/FirstTargets.h"
#include "remote/client/SyncRebuilder.h"
#include "remote/wire/ArmyLane.h"

namespace
{
  using moho::EUnitCommandType;
  using scfa::remote::client::COwnUnitPredictor;
  using scfa::remote::client::CSyncRebuilder;

  constexpr std::int32_t kOwnArmy = 1;
  constexpr std::uint32_t kEngineer = 0x00100001u;
  constexpr std::uint32_t kCommander = 0x00100002u;
  constexpr std::uint32_t kTank = 0x00100003u;
  constexpr std::uint32_t kProps = 0x20000000u;
  constexpr std::uint32_t kEnemyUnit = 0x00200001u; // army 2
  constexpr std::uint32_t kAllyUnit = 0x00000001u;  // army 0

  enum EBlueprint : std::uint32_t
  {
    kEngineerBp,
    kCommanderBp,
    kTankBp,
    kTreeBp,
    kRockBp,
    kBushBp
  };

  void Categories(
    moho::REntityBlueprint& blueprint,
    const std::initializer_list<const char*> names
  )
  {
    for (const char* const name : names) {
      blueprint.mCategories.push_back(name);
    }
  }

  /** A client's data for one army's units beside trees (energy), rocks (mass) and other armies' units. */
  struct SField
  {
    moho::RUnitBlueprint engineer{nullptr, moho::RResId{}};
    moho::RUnitBlueprint commander{nullptr, moho::RResId{}};
    moho::RUnitBlueprint tank{nullptr, moho::RResId{}};
    moho::RPropBlueprint tree;
    moho::RPropBlueprint rock;
    moho::RPropBlueprint bush; // not reclaimable
    scfa::remote::wire::SFrameCodec codec;
    CSyncRebuilder rebuilder{codec, {}, {}};
    std::vector<scfa::remote::wire::SEntityRecord> entities;
    std::vector<scfa::remote::wire::SArmyRecord> armies{3};
    std::uint32_t beat = 10;
    const moho::STIMap* map = nullptr;

    SField()
    {
      Categories(engineer, {"MOBILE", "RECLAIM", "PATROLHELPER", "RECLAIMABLE"});
      Categories(commander, {"MOBILE", "COMMAND", "RECLAIM", "PATROLHELPER"});
      Categories(tank, {"MOBILE", "RECLAIMABLE"});
      Categories(tree, {"RECLAIMABLE"});
      Categories(rock, {"RECLAIMABLE"});
      tree.Economy.ReclaimEnergyMax = 10.0f;
      rock.Economy.ReclaimMassMax = 10.0f;
      bush.Economy.ReclaimEnergyMax = 10.0f;
      for (moho::RUnitBlueprint* const unit : {&engineer, &commander, &tank}) {
        unit->AI.GuardScanRadius = 26.0f;
        unit->Economy.MaxBuildDistance = 5.0f;
      }
      rebuilder.SetContent({&engineer, &commander, &tank, &tree, &rock, &bush}, {});
      armies[kOwnArmy].enemies = {2u};
      armies[kOwnArmy].allies = {0u};
      armies[kOwnArmy].maxStorage = {4000u, 600u};
    }

    void Put(
      const std::uint32_t id,
      const EBlueprint blueprint,
      const float x,
      const float z,
      const bool dead = false
    )
    {
      scfa::remote::wire::SEntityRecord record;
      record.id = id;
      record.isUnit = blueprint <= kTankBp;
      record.army = record.isUnit ? static_cast<std::uint8_t>((id >> 20u) & 0xFFu) : std::uint8_t{0xFF};
      record.blueprint = blueprint;
      record.farPosition = true;
      record.farValue = {x, 0.0f, z};
      record.yawOnly = true;
      record.flags = dead ? 2u : 0u;
      std::erase_if(entities, [id](const auto& other) {
        return other.id == id;
      });
      entities.push_back(record);
      std::ranges::sort(entities, {}, &scfa::remote::wire::SEntityRecord::id);
    }

    /** One more view of what was put, as the client takes it. */
    void View()
    {
      scfa::remote::wire::SViewFrame frame;
      frame.beat = beat++;
      frame.entities = entities;
      moho::SSyncData sync;
      ASSERT_TRUE(rebuilder.ApplyFrame(std::move(frame), 0u, sync));
    }

    /** What each of `ids` goes for first, sent from the origin's side to (100, 0). */
    [[nodiscard]] std::vector<std::optional<COwnUnitPredictor::SSentCommand::SFirstTarget>> First(
      const std::vector<std::uint32_t>& ids,
      const EUnitCommandType type = EUnitCommandType::UNITCOMMAND_AggressiveMove
    )
    {
      COwnUnitPredictor::SSentCommand command;
      command.move = true;
      command.ids = ids;
      command.x = 100.0f;
      scfa::remote::client::FillFirstTargets(rebuilder, map, armies, kOwnArmy, type, command);
      return command.first;
    }
  };
} // namespace

TEST(
  FirstTargets,
  AnEngineerGoesForTheNearestReclaimableProp
)
{
  SField field;
  field.Put(kEngineer, kEngineerBp, 0.0f, 0.0f);
  field.Put(kTank, kTankBp, 0.0f, 1.0f);
  field.Put(kProps | 1u, kTreeBp, 12.0f, 0.0f);
  field.Put(kProps | 2u, kTreeBp, -7.0f, 0.0f);
  field.Put(kProps | 3u, kBushBp, 1.0f, 0.0f);       // not reclaimable
  field.Put(kProps | 4u, kTreeBp, 2.0f, 0.0f, true); // dead
  field.Put(kProps | 5u, kTreeBp, 0.0f, 40.0f);      // out of the search area
  field.View();
  // Listed after a unit that doesn't search: the target stands at the engineer's own place in the list.
  const auto first = field.First({kTank, kEngineer});
  ASSERT_EQ(first.size(), 2u);
  EXPECT_FALSE(first[0].has_value());
  ASSERT_TRUE(first[1].has_value());
  EXPECT_FLOAT_EQ(first[1]->x, -7.0f);
  EXPECT_GE(first[1]->reach, 5.0f);
  // Only orders the sim runs its patrol task for.
  EXPECT_TRUE(field.First({kEngineer}, EUnitCommandType::UNITCOMMAND_Move).empty());
  EXPECT_FALSE(field.First({kEngineer}, EUnitCommandType::UNITCOMMAND_Patrol).empty());
  // Nobody searches: nothing is filled in.
  EXPECT_TRUE(field.First({kTank}).empty());
}

TEST(
  FirstTargets,
  ACommanderSearchesOnAPatrolOnly
)
{
  SField field;
  field.Put(kCommander, kCommanderBp, 0.0f, 0.0f);
  field.Put(kProps | 1u, kTreeBp, 3.0f, 0.0f);
  field.View();
  EXPECT_TRUE(field.First({kCommander}).empty());
  EXPECT_EQ(field.First({kCommander}, EUnitCommandType::UNITCOMMAND_Patrol).size(), 1u);
  EXPECT_EQ(field.First({kCommander}, EUnitCommandType::UNITCOMMAND_FormAggressiveMove).size(), 1u);
}

// A tree gives energy and a rock mass: neither counts while its store is over three quarters full.
TEST(
  FirstTargets,
  AFullStoreLeavesOutWhatOnlyFillsIt
)
{
  SField field;
  field.Put(kEngineer, kEngineerBp, 0.0f, 0.0f);
  field.Put(kProps | 1u, kTreeBp, 3.0f, 0.0f);
  field.Put(kProps | 2u, kRockBp, 6.0f, 0.0f);
  field.View();
  auto& own = field.armies[kOwnArmy];
  const auto firstX = [&](const float energy, const float mass) {
    own.economy[0] = energy;
    own.economy[1] = mass;
    const auto first = field.First({kEngineer});
    return first.empty() ? 0.0f : first[0]->x;
  };
  EXPECT_FLOAT_EQ(firstX(3000.0f, 450.0f), 3.0f); // three quarters, not over
  EXPECT_FLOAT_EQ(firstX(3001.0f, 0.0f), 6.0f);
  EXPECT_FLOAT_EQ(firstX(0.0f, 451.0f), 3.0f);
  EXPECT_FLOAT_EQ(firstX(4000.0f, 600.0f), 0.0f); // a game's start: nothing to reclaim, the engineer drives on
}

// An enemy's unit that stands still counts at half its squared distance; a moving one and an ally's don't count.
TEST(
  FirstTargets,
  AnEnemysStandingUnitCountsAtHalfItsDistance
)
{
  SField field;
  field.Put(kEngineer, kEngineerBp, 0.0f, 0.0f);
  field.Put(kProps | 1u, kTreeBp, 5.0f, 0.0f);
  field.Put(kAllyUnit, kTankBp, 0.0f, 2.0f);
  field.Put(kEnemyUnit, kTankBp, -6.0f, 0.0f);
  field.View();
  field.View();
  auto first = field.First({kEngineer});
  ASSERT_EQ(first.size(), 1u);
  EXPECT_FLOAT_EQ(first[0]->x, -6.0f);
  field.Put(kEnemyUnit, kTankBp, -5.5f, 0.0f); // it drives
  field.View();
  first = field.First({kEngineer});
  ASSERT_EQ(first.size(), 1u);
  EXPECT_FLOAT_EQ(first[0]->x, 5.0f);
}

// The sim leaves out what isn't a whole unit inside the playable area.
TEST(
  FirstTargets,
  NothingOutsideThePlayableAreaCounts
)
{
  SField field;
  field.Put(kEngineer, kEngineerBp, 14.0f, 10.0f);
  field.Put(kProps | 1u, kTreeBp, 10.5f, 10.0f);
  field.Put(kProps | 2u, kTreeBp, 20.0f, 10.0f);
  field.View();
  moho::STIMap map(64u, 64u);
  map.mPlayableRect = scfa::Rect2i{10, 0, 64, 64};
  auto first = field.First({kEngineer});
  ASSERT_EQ(first.size(), 1u);
  EXPECT_FLOAT_EQ(first[0]->x, 10.5f);
  field.map = &map;
  first = field.First({kEngineer});
  ASSERT_EQ(first.size(), 1u);
  EXPECT_FLOAT_EQ(first[0]->x, 20.0f);
}

TEST(
  FirstTargets,
  ANoRushTimeKeepsTheSearchInTheArmysCircle
)
{
  SField field;
  field.Put(kEngineer, kEngineerBp, 0.0f, 0.0f);
  field.Put(kProps | 1u, kTreeBp, 4.0f, 0.0f);
  field.View();
  auto& own = field.armies[kOwnArmy];
  own.armyStart = {-20.0f, 0.0f};
  own.noRushRadius = 22.0f;
  EXPECT_EQ(field.First({kEngineer}).size(), 1u);
  own.noRushTimer = 100;
  EXPECT_TRUE(field.First({kEngineer}).empty());
  own.noRushOffset = {5.0f, 0.0f};
  EXPECT_EQ(field.First({kEngineer}).size(), 1u);
}
