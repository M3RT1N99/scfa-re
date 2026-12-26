// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
#include "remote/client/FirstTargets.h"

#include <algorithm>
#include <optional>
#include <string_view>
#include <vector>

#include "moho/command/SSTICommandIssueData.h"
#include "moho/entity/EntityId.h"
#include "moho/entity/REntityBlueprint.h"
#include "moho/entity/SSTIEntityVariableData.h"
#include "moho/resource/blueprints/RPropBlueprint.h"
#include "moho/resource/blueprints/RUnitBlueprint.h"
#include "moho/sim/STIMap.h"
#include "remote/client/SyncRebuilder.h"
#include "remote/wire/ArmyLane.h"

namespace scfa::remote::client
{
  namespace
  {
    using moho::EUnitCommandType;

    [[nodiscard]] bool Has(
      const moho::REntityBlueprint& blueprint,
      const std::string_view category
    )
    {
      return std::ranges::any_of(blueprint.mCategories, [category](const auto& name) {
        return std::string_view{name.c_str(), name.size()} == category;
      });
    }

    /** Whether a unit looks for something to reclaim on an order of `type` (CUnitPatrolTask's own conditions). */
    [[nodiscard]] bool Searches(
      const moho::REntityBlueprint& unit,
      const EUnitCommandType type
    )
    {
      if (!Has(unit, "PATROLHELPER") || !Has(unit, "RECLAIM")) {
        return false;
      }
      // Commanders don't on a plain attack-move.
      return type != EUnitCommandType::UNITCOMMAND_AggressiveMove ||
        (!Has(unit, "COMMAND") && !Has(unit, "SACU_BEHAVIOR"));
    }

    /** Over three quarters of a full store, as the sim's patrol task asks. */
    [[nodiscard]] bool NearFull(
      const float stored,
      const std::uint64_t most
    ) noexcept
    {
      return stored > static_cast<float>(most) * 0.75f;
    }
  } // namespace

  std::vector<SReclaimable> ReclaimableHeld(
    const CSyncRebuilder& rebuilder,
    const moho::STIMap* const map,
    const std::span<const wire::SArmyRecord> armies,
    const std::int32_t army
  )
  {
    const wire::SArmyRecord none{};
    const wire::SArmyRecord& own =
      army >= 0 && static_cast<std::size_t>(army) < armies.size() ? armies[static_cast<std::size_t>(army)] : none;
    std::vector<SReclaimable> out;
    rebuilder.ForEachLive([&](const std::uint32_t id, const moho::SSTIEntityVariableData& data) {
      const bool prop = moho::ClassifyEntityIdFamily(id) == moho::EEntityIdFamily::Prop;
      const auto& pos = data.mCurTransform.pos_;
      // (An entity id holds its army above its serial.)
      if (
        data.mIsDead != 0u ||
        (!prop &&
         (std::ranges::find(own.enemies, (id >> 20u) & 0xFFu) == own.enemies.end() || data.mLastTransform.pos_ != pos ||
          data.mLayerMask == moho::LAYER_Air))
      ) {
        return;
      }
      if (map != nullptr && !map->IsWithin(pos, 1.0f, own.useWholeMap != 0u)) {
        return;
      }
      // While a no-rush time runs, only what lies in the army's own circle.
      const float fromCentreX = own.armyStart[0] + own.noRushOffset[0] - pos.x;
      const float fromCentreZ = own.armyStart[1] + own.noRushOffset[1] - pos.z;
      if (
        own.noRushTimer > 0 &&
        fromCentreX * fromCentreX + fromCentreZ * fromCentreZ > own.noRushRadius * own.noRushRadius
      ) {
        return;
      }
      CSyncRebuilder::SHeldView held;
      if (
        !rebuilder.FindHeld(id, false, held) || held.blueprint == nullptr || held.isUnit == prop ||
        !Has(*held.blueprint, "RECLAIMABLE")
      ) {
        return;
      }
      SReclaimable at{pos.x, pos.y, pos.z, TargetExtentOf(held.blueprint, !prop), prop};
      if (prop) {
        const auto& economy = static_cast<const moho::RPropBlueprint*>(held.blueprint)->Economy;
        at.mass = economy.ReclaimMassMax;
        at.energy = economy.ReclaimEnergyMax;
      }
      out.push_back(at);
    });
    return out;
  }

  void FillFirstTargets(
    const CSyncRebuilder& rebuilder,
    const moho::STIMap* const map,
    const std::span<const wire::SArmyRecord> armies,
    const std::int32_t army,
    const EUnitCommandType type,
    COwnUnitPredictor::SSentCommand& command
  )
  {
    command.first.clear();
    if (
      type != EUnitCommandType::UNITCOMMAND_AggressiveMove &&
      type != EUnitCommandType::UNITCOMMAND_FormAggressiveMove && type != EUnitCommandType::UNITCOMMAND_Patrol &&
      type != EUnitCommandType::UNITCOMMAND_FormPatrol
    ) {
      return;
    }
    bool energyFull = false;
    bool massFull = false;
    if (army >= 0 && static_cast<std::size_t>(army) < armies.size()) {
      const wire::SArmyRecord& own = armies[static_cast<std::size_t>(army)];
      energyFull = NearFull(own.economy[0], own.maxStorage[0]);
      massFull = NearFull(own.economy[1], own.maxStorage[1]);
    }
    std::optional<std::vector<SReclaimable>> held; // taken once, for the first unit that searches
    for (std::size_t member = 0; member < command.ids.size(); ++member) {
      CSyncRebuilder::SHeldView unit;
      if (
        !rebuilder.FindHeld(command.ids[member], false, unit) || !unit.isUnit || unit.blueprint == nullptr ||
        unit.data == nullptr || !Searches(*unit.blueprint, type)
      ) {
        continue;
      }
      if (!held) {
        held = ReclaimableHeld(rebuilder, map, armies, army);
      }
      const auto& from = unit.data->mCurTransform.pos_;
      const float radius = static_cast<const moho::RUnitBlueprint*>(unit.blueprint)->AI.GuardScanRadius;
      const SReclaimable* const first =
        FirstToReclaim(*held, from.x, from.y, from.z, command.x, command.z, radius, energyFull, massFull);
      if (first != nullptr) {
        command.first.resize(command.ids.size());
        command.first[member] = {
          first->x,
          first->y,
          first->z,
          PredictReachOf(unit.blueprint, true, EUnitCommandType::UNITCOMMAND_Reclaim, first->extent),
        };
      }
    }
  }
} // namespace scfa::remote::client
