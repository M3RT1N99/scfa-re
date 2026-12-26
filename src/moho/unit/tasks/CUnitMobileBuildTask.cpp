// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
#include "moho/unit/tasks/CUnitMobileBuildTask.h"

#include <algorithm>
#include <memory>
#include <new>
#include <typeinfo>
#include <vector>

#include "moho/math/Quaternion.h"
#include "moho/math/Vector3.h"
#include "scfa/core/containers/ArchiveSerialization.h"
#include "scfa/core/containers/Rect2.h"
#include "scfa/core/containers/ReadArchive.h"
#include "scfa/core/containers/WriteArchive.h"
#include "scfa/core/reflection/Reflection.h"
#include <cmath>
#include <limits>

#include "scfa/core/containers/FastVector.h"
#include "scfa/core/utils/Logging.h"
#include "moho/ai/CAiTarget.h"
#include "moho/ai/IAiBuilder.h"
#include "moho/ai/IAiCommandDispatchImpl.h"
#include "moho/command/SSTICommandIssueData.h"
#include "moho/command/SSTITarget.h"
#include "moho/containers/SCoordsVec2.h"
#include "moho/entity/Entity.h"
#include "moho/entity/EntityCategoryReflection.h"
#include "moho/collision/CColPrimitiveBase.h"
#include "moho/math/MathReflection.h"
#include "moho/math/Vector3f.h"
#include "moho/misc/WeakPtr.h"
#include "moho/resource/blueprints/RUnitBlueprint.h"
#include "moho/sim/CArmyImpl.h"
#include "moho/sim/COGrid.h"
#include "moho/sim/CSimConVarBase.h"
#include "moho/sim/CSimConVarInstanceBase.h"
#include "moho/sim/FafGameVersion.h"
#include "moho/sim/RRuleGameRules.h"
#include "moho/sim/SFootprint.h"
#include "moho/sim/SOCellPos.h"
#include "moho/sim/STIMap.h"
#include "moho/sim/Sim.h"
#include "moho/unit/CUnitMotion.h"
#include "moho/unit/core/SUnitConstructionParams.h"
#include "moho/unit/tasks/BuildReach.h"
#include "moho/unit/tasks/CUnitMoveTask.h"
#include "moho/unit/tasks/CUnitReclaimTask.h"
#include "moho/task/CCommandTask.h"
#include "moho/task/CTaskThread.h"
#include "moho/unit/CUnitCommand.h"
#include "moho/unit/CUnitCommandQueue.h"
#include "moho/unit/core/IUnit.h"
#include "moho/unit/core/Unit.h"
#include "moho/sim/SimDebugCommandRegistrations.h"
#include "moho/sim/SimConVarAccess.h"
#include "moho/sim/SimSharedField.h"

namespace
{
  constexpr std::uint64_t kUnitStateBuildingMask = (1ull << moho::UNITSTATE_Building);
  constexpr std::uint64_t kUnitStateNoReclaimMask = (1ull << moho::UNITSTATE_NoReclaim);

  // Reflection-type caches used by the archive load/save lanes. Where the type
  // owns a class-static `sType` (CCommandTask, WeakPtr<T>, scfa::Rect2<T>) we
  // mirror that lane, exactly as the sibling CUnitPatrolTask does for
  // `moho::math::Box3f`.

  [[nodiscard]] scfa::RType* CachedRect2iType()
  {
    scfa::RType* type = scfa::Rect2i::sType;
    if (!type) {
      type = scfa::LookupRType(typeid(scfa::Rect2<int>));
      scfa::Rect2i::sType = type;
    }
    return type;
  }

  [[nodiscard]] moho::CUnitCommand* ResolveQueueHeadCommand(
    moho::Unit* const unit
  )
  {
    if (unit == nullptr || unit->CommandQueue == nullptr || unit->CommandQueue->mCommandVec.empty()) {
      return nullptr;
    }

    return unit->CommandQueue->mCommandVec.front().GetObjectPtr();
  }

  [[nodiscard]] moho::SOCellPos BuildPlacementCellFromTargetPosition(
    const moho::math::Vector3f& targetPosition,
    const moho::RUnitBlueprint* const blueprint
  )
  {
    moho::SOCellPos buildCell{};
    if (blueprint == nullptr) {
      return buildCell;
    }

    const float halfSizeX = static_cast<float>(blueprint->mFootprint.mSizeX) * 0.5f;
    const float halfSizeZ = static_cast<float>(blueprint->mFootprint.mSizeZ) * 0.5f;
    // `fld; fistp` (round to nearest), narrowed to a short.
    buildCell.x = static_cast<std::int16_t>(std::lrintf(targetPosition.x - halfSizeX));
    buildCell.z = static_cast<std::int16_t>(std::lrintf(targetPosition.z - halfSizeZ));
    return buildCell;
  }

  [[nodiscard]] moho::math::Vector3f ResolveBuildPlacementPosition(
    const moho::Sim* const sim,
    const moho::RUnitBlueprint* const blueprint,
    const moho::math::Vector3f& targetPosition
  )
  {
    if (sim == nullptr || sim->mMapData == nullptr || blueprint == nullptr) {
      return targetPosition;
    }

    const moho::SOCellPos buildCell = BuildPlacementCellFromTargetPosition(targetPosition, blueprint);
    return moho::COORDS_ToWorldPos(sim->mMapData, buildCell, blueprint->mFootprint);
  }

  [[nodiscard]] scfa::Rect2i BuildRectFromPlacementPosition(
    const moho::math::Vector3f& placementPosition,
    const moho::RUnitBlueprint* const blueprint
  )
  {
    scfa::Rect2i buildRect{};
    if (blueprint == nullptr) {
      return buildRect;
    }

    buildRect.x0 =
      static_cast<int>(std::lrintf(placementPosition.x - static_cast<float>(blueprint->mFootprint.mSizeX) * 0.5f));
    buildRect.z0 =
      static_cast<int>(std::lrintf(placementPosition.z - static_cast<float>(blueprint->mFootprint.mSizeZ) * 0.5f));
    buildRect.x1 = buildRect.x0 + static_cast<int>(blueprint->mFootprint.mSizeX);
    buildRect.z1 = buildRect.z0 + static_cast<int>(blueprint->mFootprint.mSizeZ);
    return buildRect;
  }

  [[nodiscard]] scfa::Rect2f BuildSkirtFromPlacementPosition(
    const moho::math::Vector3f& placementPosition,
    const moho::RUnitBlueprint* const blueprint
  )
  {
    if (blueprint == nullptr) {
      return {};
    }

    return blueprint->GetSkirtRect(moho::SCoordsVec2{placementPosition.x, placementPosition.z});
  }

  /** The props over the footprint of a building at `position`. */
  void CollectPropsOnPlace(
    scfa::core::FastVectorN<moho::CollisionResult, 10>& collisions,
    const moho::Sim& sim,
    const moho::RUnitBlueprint& blueprint,
    const moho::math::Vector3f& position
  )
  {
    const std::uint8_t sizeX = blueprint.mFootprint.mSizeX;
    const std::uint8_t sizeZ = blueprint.mFootprint.mSizeZ;
    // `fistp` (round to nearest) narrowed to a short.
    const int minX = static_cast<std::int16_t>(std::lrintf(position.x - static_cast<float>(sizeX) * 0.5f));
    const int minZ = static_cast<std::int16_t>(std::lrintf(position.z - static_cast<float>(sizeZ) * 0.5f));
    const int maxX = minX + static_cast<int>(sizeX);
    const int maxZ = minZ + static_cast<int>(sizeZ);

    moho::math::Vector3f boxCenter{
      static_cast<float>(maxX + minX) * 0.5f, position.y, static_cast<float>(maxZ + minZ) * 0.5f
    };
    moho::math::Vector3f boxExtents{
      static_cast<float>(maxX - minX) * 0.5f, 1000.0f, static_cast<float>(maxZ - minZ) * 0.5f
    };
    const moho::VAxes3 boxAxes{moho::math::Quaternionf(1.0f, 0.0f, 0.0f, 0.0f)};
    const moho::math::Box3f queryBox{boxCenter, &boxAxes.vX, &boxExtents.x};
    sim.mOGrid->CollectEntitiesInBox(collisions, moho::ENTITYTYPE_Prop, queryBox);
  }

  /**
   * Added in our engine implementation (EScfaSimFix::BuildFromReach): the props on the place that an engineer reclaims
   * before it builds there (FindObstructingPropToReclaim), in the order of their ids.
   */
  [[nodiscard]] std::vector<const moho::Entity*> ObstructingProps(
    const moho::Sim& sim,
    const moho::RUnitBlueprint& blueprint,
    const moho::math::Vector3f& position
  )
  {
    const moho::EntityCategorySet* const obstructsBuild = sim.mRules->GetEntityCategory("OBSTRUCTSBUILDING");
    scfa::core::FastVectorN<moho::CollisionResult, 10> collisions{};
    CollectPropsOnPlace(collisions, sim, blueprint, position);
    std::vector<const moho::Entity*> props;
    for (const moho::CollisionResult& hit : collisions) {
      const moho::Entity* const entity = hit.sourceEntity;
      if (
        entity != nullptr && entity->BluePrint != nullptr &&
        moho::EntityCategory::HasBlueprint(entity->BluePrint, obstructsBuild)
      ) {
        props.push_back(entity);
      }
    }
    std::ranges::sort(props, {}, &moho::Entity::id_);
    return props;
  }
} // namespace

namespace moho
{
  scfa::RType* CUnitMobileBuildTask::sType = nullptr;

  /**
   * Initializes detached mobile-build-task storage for reflection lanes: command/listener subobjects, build-helper
   * defaults, and build target placement/runtime weak-link state.
   */
  CUnitMobileBuildTask::CUnitMobileBuildTask()
    : CCommandTask()
    , Listener<ECommandEvent>()
    , mBuildHelper()
    , mCommand(nullptr)
    , mBlueprint(nullptr)
    , mBuildPosition(moho::math::Vector3f{0.0f, 0.0f, 1.0f})
    , mBuildOrientation(moho::math::Quaternionf{0.0f, 0.0f, 0.0f, 0.0f})
    , mBuildDirection(moho::math::Vector3f::Zero())
    , mPlacementRetryCount(0)
    , mBuildUnit{}
    , mPendingBuildEntity{}
    , mBuildRect{}
    , mBuildSkirt{}
  {}

  /**
   * Initializes one dispatch-bound mobile-build task, binds command-listener lanes, resolves build placement from
   * footprint/cell coordinates, and primes runtime build-area/skirt caches.
   */
  CUnitMobileBuildTask::CUnitMobileBuildTask(
    CCommandTask* const dispatchTask,
    const RUnitBlueprint* const blueprint,
    const moho::math::Vector3f& buildPosition,
    const moho::math::Quaternionf& buildOrientation,
    const moho::math::Vector3f& buildDirection
  )
    : CCommandTask(dispatchTask)
    , Listener<ECommandEvent>()
    , mBuildHelper("MobileBuild", dispatchTask != nullptr ? dispatchTask->mUnit : nullptr)
    , mCommand(nullptr)
    , mBlueprint(blueprint)
    , mBuildPosition(buildPosition)
    , mBuildOrientation(buildOrientation)
    , mBuildDirection(buildDirection)
    , mPlacementRetryCount(0)
    , mBuildUnit{}
    , mPendingBuildEntity{}
    , mBuildRect{}
    , mBuildSkirt{}
  {
    mCommand = ResolveQueueHeadCommand(mUnit);
    if (mCommand != nullptr) {
      mCommand->AddListener(this);
    }

    mBuildPosition = ResolveBuildPlacementPosition(mSim, mBlueprint, mBuildPosition);
    mBuildRect = BuildRectFromPlacementPosition(mBuildPosition, mBlueprint);
    mBuildSkirt = BuildSkirtFromPlacementPosition(mBuildPosition, mBlueprint);
  }

  /**
   * Sphere-queries units near the build site (radius = larger footprint extent of the target blueprint) and returns the
   * first live, being-built unit that is XZ-coincident with the build position and whose blueprint id matches.
   */
  Unit* CUnitMobileBuildTask::FindExistingSeedUnitOnSite() const
  {
    const std::uint8_t sizeX = mBlueprint->mFootprint.mSizeX;
    const std::uint8_t sizeZ = mBlueprint->mFootprint.mSizeZ;
    const float queryRadius = static_cast<float>(sizeX > sizeZ ? sizeX : sizeZ);

    const moho::math::Sphere3f querySphere{mBuildPosition, queryRadius};
    scfa::core::FastVectorN<CollisionResult, 10> collisions{};
    mSim->mOGrid->ForAllEntitiesIterator(collisions, ENTITYTYPE_Unit, querySphere);

    for (const CollisionResult& hit : collisions) {
      Entity* const entity = hit.sourceEntity;
      if (entity == nullptr) {
        continue;
      }
      Unit* const unit = entity->IsUnit();
      if (unit == nullptr || unit->IsDead() || !unit->IsBeingBuilt()) {
        continue;
      }

      const moho::math::Vector3f& unitPos = unit->GetPosition();
      const float deltaX = unitPos.x - mBuildPosition.x;
      const float deltaZ = unitPos.z - mBuildPosition.z;
      if (std::sqrt(deltaX * deltaX + deltaZ * deltaZ) > 0.0f) {
        continue;
      }

      if (_stricmp(unit->GetBlueprint()->mBlueprintId.c_str(), mBlueprint->mBlueprintId.c_str()) != 0) {
        continue;
      }
      return unit;
    }
    return nullptr;
  }

  /**
   * Finds the nearest OBSTRUCTSBUILDING prop over the target footprint; on a RebuildBonus id match (coincident) records
   * the rebuild fraction + binds the pending-build entity (returns null), else returns the nearest prop.
   */
  Entity* CUnitMobileBuildTask::FindObstructingPropToReclaim()
  {
    // `OBSTRUCTSBUILDING`, which holds "OBSTRUCTSBUILDING\0". Its neighbours in
    // that block ("CANLANDONWATER", "LOWSELECTPRIO") confirm these registry
    // names are uppercase. This had read "ObstructsBuild" - wrong in both
    // spelling and case - so the lookup matched no registered category, every
    // prop failed the filter below, and an engineer never reclaimed the
    // footprint before starting a structure. The game data agrees: every
    // obstructing prop blueprint carries 'OBSTRUCTSBUILDING',
    // blueprints-props.lua inserts it and warns when it is missing, and
    // StructureUnit.lua reads CategoriesHash['OBSTRUCTSBUILDING'].
    const EntityCategorySet* const obstructsBuild = mSim->mRules->GetEntityCategory("OBSTRUCTSBUILDING");

    scfa::core::FastVectorN<CollisionResult, 10> collisions{};
    CollectPropsOnPlace(collisions, *mSim, *mBlueprint, mBuildPosition);

    Entity* nearest = nullptr;
    float nearestDistSq = scfa::pInf;
    const moho::math::Vector3f& builderPos = mUnit->GetPosition();
    for (const CollisionResult& hit : collisions) {
      Entity* const entity = hit.sourceEntity;
      if (entity == nullptr || entity->IsProp() == nullptr) {
        continue;
      }
      const REntityBlueprint* const propBp = entity->BluePrint;
      if (propBp == nullptr || !EntityCategory::HasBlueprint(propBp, obstructsBuild)) {
        continue;
      }
      const moho::math::Vector3f& propPos = entity->GetCurrentPosition();
      const float dx = builderPos.x - propPos.x;
      const float dy = builderPos.y - propPos.y;
      const float dz = builderPos.z - propPos.z;
      const float distSq = dx * dx + dy * dy + dz * dz;
      if (distSq < nearestDistSq) {
        nearestDistSq = distSq;
        nearest = entity;
      }
    }

    if (nearest == nullptr || nearest->IsProp() == nullptr) {
      return nearest;
    }

    LuaPlus::LuaObject associatedBp{};
    nearest->FindScript(&associatedBp, "AssociatedBP");
    if (!associatedBp.IsString()) {
      return nearest;
    }

    for (const fa::string& rebuildId : mBlueprint->Economy.RebuildBonusIds) {
      if (_stricmp(associatedBp.GetString(), rebuildId.c_str()) != 0) {
        continue;
      }
      const moho::math::Vector3f& propPos = nearest->GetCurrentPosition();
      const float cdx = mBuildPosition.x - propPos.x;
      const float cdz = mBuildPosition.z - propPos.z;
      // `comiss 1e-6, distSq` / `jbe` also breaks out on an unordered distance.
      if (!(0.000001f > (cdx * cdx + cdz * cdz))) {
        break;
      }

      scfa::core::FastVector<LuaPlus::LuaObject> results{};
      const LuaPlus::LuaObject bpLua = mBlueprint->GetLuaBlueprint(mSim->mLuaState);
      const LuaPlus::LuaObject e1{};
      const LuaPlus::LuaObject e2{};
      const LuaPlus::LuaObject e3{};
      const LuaPlus::LuaObject e4{};
      // The script runs on the builder (`mUnit`), which is the class that defines
      // GetRebuildBonus -- the wreck has no such method.
      if (
        !mUnit->RunScriptMultiRet("GetRebuildBonus", results, bpLua, e1, e2, e3, e4) ||
        (results.end() - results.begin()) != 1
      ) {
        // After the warning the failure path falls into the common exit, which
        // returns the nearest prop, so a builder without GetRebuildBonus (a
        // build drone's DummyUnit class) reclaims the wreck.
        scfa::Warnf("Could not get valid rebuild bonus from the script");
        return nearest;
      }
      const float fractionComplete = nearest->mVarDat.mFractionComplete;
      const float rebuildBonus = static_cast<float>(results.begin()->ToNumber());
      // `mBuildHelper.mDelta` is the rebuild head-start SetFocus feeds to Materialize.
      mBuildHelper.mDelta = rebuildBonus * fractionComplete;
      mPendingBuildEntity.Set(nearest);
      return nullptr;
    }
    return nearest;
  }

  bool CUnitMobileBuildTask::BuildsFromReach() const
  {
    return SCFA_IsSimFixActive(EScfaSimFix::BuildFromReach) && (mPlacementRetryCount & kWalksUp) == 0 &&
      !mUnit->GetBlueprint()->Air.CanFly;
  }

  bool CUnitMobileBuildTask::FindSpotInReach(
    moho::math::Vector3f& outSpot,
    const bool useWholeMap
  ) const
  {
    const RUnitBlueprint& builder = *mUnit->GetBlueprint();
    const SFootprint& footprint = mUnit->GetFootprint();
    const auto larger = [](const auto a, const auto b) {
      return static_cast<float>(a > b ? a : b);
    };
    const float ownReach = builder.Economy.MaxBuildDistance + larger(footprint.mSizeX, footprint.mSizeZ);
    // As far as the range check of TASKSTATE_Waiting lets it be.
    const auto siteOf = [&](const RUnitBlueprint& blueprint, const moho::math::Vector3f& position) {
      const float reach = ownReach + larger(blueprint.Physics.SkirtSizeX, blueprint.Physics.SkirtSizeZ);
      return buildreach::Site{position.x, position.z, reach, BuildSkirtFromPlacementPosition(position, &blueprint)};
    };
    // And that of CUnitReclaimTask: it goes right up to a prop that is further away, onto the building's place.
    const auto reclaimSiteOf = [&](const Entity& prop) {
      const moho::math::Vector3f& position = prop.GetCurrentPosition();
      const SFootprint& size = prop.GetFootprint();
      return buildreach::Site{
        position.x,
        position.z,
        ownReach + larger(size.mSizeX, size.mSizeZ),
        scfa::Rect2f{position.x, position.z, position.x, position.z}
      };
    };

    std::vector<buildreach::Site> sites{siteOf(*mBlueprint, mBuildPosition)};
    if (const CUnitCommandQueue* const queue = mUnit->CommandQueue; queue != nullptr && mCommand != nullptr) {
      const auto& commands = queue->mCommandVec;
      auto next = std::ranges::find_if(commands, [this](const WeakPtr<CUnitCommand>& command) {
        return command.GetObjectPtr() == mCommand;
      });
      while (next != commands.end() && ++next != commands.end() && sites.size() < buildreach::kMaxSites) {
        CUnitCommand* const command = next->GetObjectPtr();
        if (command == nullptr || command->mVarDat.mCmdType != EUnitCommandType::UNITCOMMAND_BuildMobile) {
          break; // it goes somewhere else in between
        }
        // An order can name a prop or a projectile too (DispatchQueuedCommand), which has no skirt.
        const auto* const blueprint = dynamic_cast<const RUnitBlueprint*>(command->mConstDat.blueprint);
        if (blueprint == nullptr) {
          break;
        }
        const moho::math::Vector3f position =
          ResolveBuildPlacementPosition(mSim, blueprint, command->mTarget.GetTargetPosGun(false));
        for (const Entity* const prop : ObstructingProps(*mSim, *blueprint, position)) {
          sites.push_back(reclaimSiteOf(*prop));
        }
        sites.push_back(siteOf(*blueprint, position));
      }
    }

    const moho::math::Vector3f& position = mUnit->GetPosition();
    for (const buildreach::Spot& spot :
         buildreach::SpotsFor(sites, position.x, position.z, footprint.mSizeX, footprint.mSizeZ)) {
      if (mUnit->CanBuildFromCell(spot.cell, mBuildPosition.x, mBuildPosition.z, useWholeMap)) {
        outSpot.x = static_cast<float>(spot.cell.x) + (static_cast<float>(footprint.mSizeX) * 0.5f);
        outSpot.z = static_cast<float>(spot.cell.z) + (static_cast<float>(footprint.mSizeZ) * 0.5f);
        return true;
      }
    }
    return false;
  }

  /**
   * Mobile engineer build-task state machine; see header.
   */
  int CUnitMobileBuildTask::Execute()
  {
    switch (mTaskState) {
    case TASKSTATE_Preparing: {
      if (!CheckBuildRestriction(mBlueprint, &mBuildRect, &mBuildHelper)) {
        return -1;
      }
      if (Entity* const obstruction = FindObstructingPropToReclaim(); obstruction != nullptr) {
        CAiTarget reclaimTarget{};
        reclaimTarget.UpdateTarget(obstruction);
        IssueReclaimTask(this, reclaimTarget);
        return 1;
      }
      if (mUnit->IsMobile()) {
        const moho::math::Vector3f& startPos = mUnit->GetPosition();
        const SCoordsVec2 startCoords{startPos.x, startPos.z};
        const bool fits = mUnit->GetFootprint().FitsAt(startCoords, *mSim->mOGrid) != static_cast<EOccupancyCaps>(0u);

        const moho::math::Vector3f& builderPos = mUnit->GetPosition();
        const float ddx = builderPos.x - mBuildPosition.x;
        const float ddz = builderPos.z - mBuildPosition.z;
        const SFootprint& fp = mUnit->GetFootprint();
        const std::uint8_t maxFp = fp.mSizeX > fp.mSizeZ ? fp.mSizeX : fp.mSizeZ;
        const float skX = mBlueprint->Physics.SkirtSizeX;
        const float skZ = mBlueprint->Physics.SkirtSizeZ;
        const float maxSkirt = skZ > skX ? skZ : skX;
        const float range = (std::sqrt(ddx * ddx + ddz * ddz) - static_cast<float>(maxFp)) - maxSkirt;

        const scfa::Rect2f builderSkirt = mUnit->GetSkirtRect();
        const bool outOfRange = range > mUnit->GetBlueprint()->Economy.MaxBuildDistance;
        const bool overlaps = mBuildSkirt.OverlapsInclusive(builderSkirt);
        if (!fits || outOfRange || overlaps) {
          scfa::Rect2f moveSkirt = mBuildSkirt;
          moveSkirt.x0 = moveSkirt.x0 - 1.0f;
          moveSkirt.z0 = moveSkirt.z0 - 1.0f;
          moveSkirt.x1 = moveSkirt.x1 + 1.0f;
          moveSkirt.z1 = moveSkirt.z1 + 1.0f;
          moho::math::Vector3f moveTarget{mBuildPosition.x, mBuildPosition.y, mBuildPosition.z};
          const bool useWholeMap = mUnit->ArmyRef->UseWholeMap();
          // Added in our engine implementation: from as far as it can (EScfaSimFix::BuildFromReach).
          if (BuildsFromReach() && !FindSpotInReach(moveTarget, useWholeMap)) {
            mPlacementRetryCount |= kWalksUp;
          }
          if (!BuildsFromReach()) {
            (void)mUnit->PrepareMove(1, &moveTarget, &moveSkirt, useWholeMap);
          }
          const SCoordsVec2 moveCoords{moveTarget.x, moveTarget.z};
          const SFootprint& moveFp = mUnit->GetFootprint();
          scfa::Rect2i reserveRect{};
          COORDS_ToGridRect(&reserveRect, moveCoords, moveFp.mSizeX, moveFp.mSizeZ);
          mUnit->ReserveOgridRect(reserveRect);
          const SOCellPos goalCell = mUnit->GetFootprint().ToCellPos(moveTarget);
          NewMoveTask(SNavGoal(goalCell), this, 0, nullptr, 0);
        }
      }
      mTaskState = static_cast<ETaskState>(static_cast<int>(mTaskState) + 1);
      return 1;
    }

    case TASKSTATE_Waiting: {
      const moho::math::Vector3f& builderPos = mUnit->GetPosition();
      const float ddx = builderPos.x - mBuildPosition.x;
      const float ddz = builderPos.z - mBuildPosition.z;
      const SFootprint& fp = mUnit->GetFootprint();
      const std::uint8_t maxFp = fp.mSizeX > fp.mSizeZ ? fp.mSizeX : fp.mSizeZ;
      const float skX = mBlueprint->Physics.SkirtSizeX;
      const float skZ = mBlueprint->Physics.SkirtSizeZ;
      const float maxSkirt = skZ > skX ? skZ : skX;
      const float range = (std::sqrt(ddx * ddx + ddz * ddz) - static_cast<float>(maxFp)) - maxSkirt;
      if (range > mUnit->GetBlueprint()->Economy.MaxBuildDistance && BuildsFromReach()) {
        // Added in our engine implementation: something kept it from the spot in reach, so it walks up to the building.
        mPlacementRetryCount |= kWalksUp;
        mTaskState = TASKSTATE_Preparing;
        return 1;
      }
      if (
        range > mUnit->GetBlueprint()->Economy.MaxBuildDistance ||
        !CheckBuildRestriction(mBlueprint, &mBuildRect, &mBuildHelper)
      ) {
        return -1;
      }
      if (IAiBuilder* const builder = mUnit->AiBuilder; builder != nullptr) {
        // The beam height is `mSizeY * 0.5 + mCollisionOffsetY + mBuildPosition.y`
        // from the `REntityBlueprint`.
        //
        // The form read `Physics.SkirtSizeX`/`SkirtSizeZ`
        // instead, i.e. it fed two ground-plane extents into a height, so the
        // build beam pointed at the wrong altitude for every structure whose
        // skirt and mesh height disagree.
        const float aimY = (mBlueprint->mSizeY * 0.5f) + mBlueprint->mCollisionOffsetY + mBuildPosition.y;
        builder->BuilderSetAimTarget(moho::math::Vector3f{mBuildPosition.x, aimY, mBuildPosition.z});
      }
      mTaskState = static_cast<ETaskState>(static_cast<int>(mTaskState) + 1);
      SIM_SharedWrite(mUnit->mUnitVarDat.mUnitStates, mUnit->mUnitVarDat.mUnitStates | kUnitStateBuildingMask);
      return 0;
    }

    case TASKSTATE_Starting: {
      if (!mUnit->GetBlueprint()->Economy.NeedToFaceTargetToBuild) {
        mTaskState = static_cast<ETaskState>(static_cast<int>(mTaskState) + 1);
        return 0;
      }
      const VTransform& transform = mUnit->GetTransform();
      const VAxes3 axes{transform.orient_};
      // `vZ` is the unit's forward lane (`vX` is its right lane), so
      // reading `vX` here compared the builder's sideways axis against the
      // direction to the site: the dot product was near zero whenever the unit
      // was actually facing the spot, and the task kept re-issuing a facing
      // turn instead of starting work. The flattened forward goes through
      // `NormalizeVectorInto` (zero only at length 0); the direction to the
      // site through `moho::math::Vector3f::Normalize`.
      const moho::math::Vector3f flatForward{axes.vZ.x, 0.0f, axes.vZ.z};
      moho::math::Vector3f forward{};
      (void)NormalizeVectorInto(&forward, flatForward);
      const moho::math::Vector3f& builderPos = mUnit->GetPosition();
      moho::math::Vector3f toTarget{mBuildPosition.x - builderPos.x, 0.0f, mBuildPosition.z - builderPos.z};
      (void)toTarget.Normalize();
      const float dot = ((forward.z * toTarget.z) + (forward.y * toTarget.y)) + (forward.x * toTarget.x);
      const moho::math::Vector3f zeroFacing{0.0f, 0.0f, 0.0f};
      if (dot > 0.94999999f) {
        mUnit->UnitMotion->SetFacing(zeroFacing);
        mTaskState = static_cast<ETaskState>(static_cast<int>(mTaskState) + 1);
        return 0;
      }
      mUnit->UnitMotion->SetFacing(toTarget);
      return 1;
    }

    case TASKSTATE_Processing: {
      if ((mPlacementRetryCount & ~kWalksUp) > 10 || !CheckBuildRestriction(mBlueprint, &mBuildRect, &mBuildHelper)) {
        return -1;
      }
      if (Unit* const seed = FindExistingSeedUnitOnSite(); seed != nullptr) {
        if (!seed->IsBeingBuilt()) {
          return -1;
        }
        mBuildUnit.Set(seed);
        mBuildHelper.SetFocus(mBuildUnit.GetObjectPtr());
        mTaskState = static_cast<ETaskState>(static_cast<int>(mTaskState) + 1);
        return 0;
      }

      SOccupationResult occupation{};
      const SCoordsVec2 buildCoords{mBuildPosition.x, mBuildPosition.z};
      if (!func_LocationIsFree(*mBlueprint, *mSim->mOGrid, buildCoords, occupation)) {
        return -1;
      }
      if (!Sim::LocationIsFree(mSim, mUnit, &mBuildRect, 0)) {
        // Two of the four sides, and this is faithful - do not "fix" it into
        // the symmetric grow the `PrepareMove` site above uses. A register
        // round-trip like that is what MSVC emits when the source names one
        // member twice, so the original almost certainly meant to write `z1` on
        // its third line and wrote `x0` again. The evacuation rect is
        // consequently lopsided in the shipped game, and a unit sitting just
        // off the -X or +Z edge is not asked to move.
        scfa::Rect2i footprintRect = mBlueprint->GetFootprintRect(buildCoords);
        footprintRect.z0 -= 1;
        footprintRect.x1 += 1;
        SIM_TryToBuild(mSim, mUnit->ArmyRef, &footprintRect, 0);
        ++mPlacementRetryCount;
        return 50;
      }
      if (IAiBuilder* const builder = mUnit->AiBuilder; builder != nullptr && !builder->BuilderGetOnTarget()) {
        return 1;
      }
      if (mUnit->mUnitVarDat.mIsPaused) {
        return 10;
      }

      const RUnitBlueprint* spawnBlueprint = mBlueprint;
      if (!mBlueprint->General.SeedUnit.name.empty()) {
        // Copying the raw blueprint string skipped that, so a seed id that is
        // not already filename-normalised missed in the rules table.
        RResId seedBlueprintId{};
        (void)scfa::STR_SetFilename(&seedBlueprintId.name, scfa::StrArg(mBlueprint->General.SeedUnit.name.c_str()));
        spawnBlueprint = mSim->mRules->GetUnitBlueprint(seedBlueprintId);
      }

      const bool instaBuild = ReadSimConVar(mSim, moho::gSimConVar_ai_InstaBuild);

      const std::int32_t layer = mUnit->mVarDat.mLayerMask;
      const VTransform spawnTransform{mBuildPosition, mBuildOrientation};
      SUnitConstructionParams params(layer, spawnTransform, mUnit->ArmyRef, spawnBlueprint, mUnit, instaBuild);
      Unit* const newUnit = mSim->CreateUnitForScript(params, true);
      mBuildUnit.Set(newUnit);
      Unit* const spawned = mBuildUnit.GetObjectPtr();
      if (spawned == nullptr) {
        return 10;
      }
      SIM_SharedWrite(spawned->mUnitVarDat.mUnitStates, spawned->mUnitVarDat.mUnitStates | kUnitStateNoReclaimMask);

      if (Entity* const pending = mPendingBuildEntity.GetObjectPtr(); pending != nullptr) {
        pending->Destroy();
        mPendingBuildEntity.Set(nullptr);
      }
      if (!mBlueprint->General.SeedUnit.name.empty()) {
        // The callback argument is the *target* blueprint id,
        // not the seed unit id.
        const char* blueprintId = mBlueprint->mBlueprintId.c_str();
        spawned->CallbackStr("OnSeedUnitBuilt", &blueprintId);
      }
      mBuildHelper.SetFocus(spawned);
      mTaskState = static_cast<ETaskState>(static_cast<int>(mTaskState) + 1);
      return 1;
    }

    case TASKSTATE_Complete: {
      if (!mBuildHelper.IsGood()) {
        return -1;
      }
      if (mUnit->mUnitVarDat.mIsPaused) {
        return 10;
      }
      if (!mBuildHelper.UpdateWorkProgress(mDestroyFlag)) {
        return 1;
      }
      Unit* const builtUnit = mBuildUnit.GetObjectPtr();
      const moho::math::Vector3f zeroDir{0.0f, 0.0f, 0.0f};
      if (builtUnit != nullptr && !mBlueprint->General.SeedUnit.name.empty()) {
        EntitySetTemplate<Unit> dispatchSet{};
        (void)dispatchSet.Add(builtUnit);
        SSTICommandIssueData issueData(EUnitCommandType::UNITCOMMAND_Upgrade);
        issueData.mBlueprint = const_cast<RUnitBlueprint*>(mBlueprint);
        (void)IssueCommandToSelectedUnits(mSim, dispatchSet, issueData, true);
      } else if (
        builtUnit != nullptr && builtUnit->AiBuilder != nullptr && builtUnit->AiBuilder->BuilderIsFactory() &&
        mBuildDirection != zeroDir
      ) {
        EntitySetTemplate<Unit> dispatchSet{};
        (void)dispatchSet.Add(builtUnit);
        const moho::math::Vector3f& unitPos = builtUnit->GetPosition();
        const moho::math::Vector3f rallyPos{
          unitPos.x + mBuildDirection.x, unitPos.y + mBuildDirection.y, unitPos.z + mBuildDirection.z
        };
        SSTICommandIssueData moveData(EUnitCommandType::UNITCOMMAND_Move);
        moveData.mTarget.mType = EAiTargetType::AITARGET_Ground;
        moveData.mTarget.mEnt = -268435456;
        moveData.mTarget.mPos = rallyPos;
        (void)IssueFactoryCommandToSelectedUnits(mSim, dispatchSet, moveData, true);
      }
      if (builtUnit != nullptr) {
        SIM_SharedWrite(
          builtUnit->mUnitVarDat.mUnitStates, builtUnit->mUnitVarDat.mUnitStates & ~kUnitStateNoReclaimMask
        );
      }
      mBuildUnit.UnlinkFromOwnerChain();
      mTaskState = static_cast<ETaskState>(static_cast<int>(mTaskState) + 1);
      return -1;
    }

    default:
      scfa::HandleAssertFailure("invariant broken: Reached the supposably unreachable.", 856, __FILE__);
      return -1;
    }
  }

  /**
   * Clears owner/build-unit state bits, commits dispatch result lane for
   * failed/interrupted completion, and tears down helper + weak-link lanes.
   */
  CUnitMobileBuildTask::~CUnitMobileBuildTask()
  {
    if (mUnit != nullptr) {
      SIM_SharedWrite(mUnit->mUnitVarDat.mUnitStates, mUnit->mUnitVarDat.mUnitStates & ~kUnitStateBuildingMask);
      if (mUnit->AiBuilder != nullptr) {
        mUnit->AiBuilder->BuilderSetAimTarget(moho::math::Vector3f::Zero());
      }
    }

    if (Unit* const buildUnit = mBuildUnit.GetObjectPtr(); buildUnit != nullptr) {
      SIM_SharedWrite(
        buildUnit->mUnitVarDat.mUnitStates, buildUnit->mUnitVarDat.mUnitStates & ~kUnitStateNoReclaimMask
      );
    }

    mBuildHelper.OnStopBuild(true);

    if (mDispatchResult != nullptr) {
      if (mTaskState == TASKSTATE_5) {
        *mDispatchResult = static_cast<EAiResult>(1);
      } else {
        if (mUnit != nullptr) {
          mUnit->RunScript("OnFailedToBuild");
        }
        *mDispatchResult = static_cast<EAiResult>(2);
      }
    }

    if (mUnit != nullptr) {
      mUnit->FreeOgridRect();
    }

    mPendingBuildEntity.UnlinkFromOwnerChain();
    mBuildUnit.UnlinkFromOwnerChain();

    if (!ListIsUnlinked()) {
      ListUnlink();
    }
  }

  /**
   * `this` is the listener sub-object. The `Sim*` is `Entity::SimulationRef`, reached through the unit's `Entity`
   * sub-object.
   */
  void CUnitMobileBuildTask::OnEvent(
    const ECommandEvent event
  )
  {
    (void)event;

    // Tear down a build already in flight. Guarded on the weak link being live
    // (`!= 0` and `!= 4`, the `WeakPtr<Unit>` sentinel), so a re-seat before
    // the seed unit exists skips it entirely.
    if (mBuildUnit.HasValue()) {
      SIM_SharedWrite(
        mBuildUnit.GetObjectPtr()->mUnitVarDat.mUnitStates,
        mBuildUnit.GetObjectPtr()->mUnitVarDat.mUnitStates & ~kUnitStateNoReclaimMask
      );

      // No null check on `mUnit` here, unlike the destructor - a listener event
      // can only arrive on a task that still has its builder.
      mUnit->mUnitVarDat.mWorkProgress = 0.0f;
      mBuildHelper.OnStopBuild(true);

      mBuildUnit.UnlinkFromOwnerChain();
      mPendingBuildEntity.UnlinkFromOwnerChain();
    }

    // Re-derive the build placement from the command's current gun target. The
    // target world position is snapped back to the footprint's origin cell,
    // then re-expanded to a world position on the sim map so the build lands on
    // the grid.
    const RUnitBlueprint& blueprint = *mBlueprint;
    const SFootprint& footprint = blueprint.mFootprint;
    const moho::math::Vector3f targetPos = mCommand->mTarget.GetTargetPosGun(false);

    const SOCellPos originCell{
      static_cast<std::int16_t>(
        static_cast<std::int32_t>(std::lrintf(targetPos.x - (static_cast<float>(footprint.mSizeX) * 0.5f)))
      ),
      static_cast<std::int16_t>(
        static_cast<std::int32_t>(std::lrintf(targetPos.z - (static_cast<float>(footprint.mSizeZ) * 0.5f)))
      )
    };

    mBuildPosition = COORDS_ToWorldPos(
      mUnit->SimulationRef->mMapData,
      originCell,
      static_cast<ELayer>(footprint.mOccupancyCaps),
      footprint.mSizeX,
      footprint.mSizeZ
    );

    // The occupancy rectangle, re-snapped from the *new* build position rather
    // than reusing `originCell`.
    const auto rectX0 = static_cast<std::int32_t>(static_cast<std::int16_t>(
      static_cast<std::int32_t>(std::lrintf(mBuildPosition.x - (static_cast<float>(footprint.mSizeX) * 0.5f)))
    ));
    const auto rectZ0 = static_cast<std::int32_t>(static_cast<std::int16_t>(
      static_cast<std::int32_t>(std::lrintf(mBuildPosition.z - (static_cast<float>(footprint.mSizeZ) * 0.5f)))
    ));

    mBuildRect.x0 = rectX0;
    mBuildRect.z0 = rectZ0;
    mBuildRect.x1 = rectX0 + footprint.mSizeX;
    mBuildRect.z1 = rectZ0 + footprint.mSizeZ;

    // The skirt rectangle for the same position.
    const SCoordsVec2 skirtOrigin{mBuildPosition.x, mBuildPosition.z};
    mBuildSkirt = blueprint.GetSkirtRect(skirtOrigin);

    // Rewind the state machine and put the owning thread back on its stage's
    // ready list so it re-runs next frame.
    mPlacementRetryCount &= ~kWalksUp; // Added in our engine implementation: the new place can have a spot in reach
    mTaskState = TASKSTATE_Preparing;
    if (CTaskThread* const ownerThread = mOwnerThread; ownerThread != nullptr) {
      ownerThread->SetPendingFrames(0);
      ownerThread->Unstage();
    }
  }

  /**
   * Allocates one mobile-build task object and forwards arguments into
   * dispatch-bound in-place construction.
   */
  CUnitMobileBuildTask* CUnitMobileBuildTask::Create(
    CCommandTask* const dispatchTask,
    const RUnitBlueprint* const blueprint,
    const moho::math::Vector3f& buildPosition,
    const moho::math::Quaternionf& buildOrientation,
    const moho::math::Vector3f& buildDirection
  )
  {
    auto* const raw = static_cast<CUnitMobileBuildTask*>(::operator new(sizeof(CUnitMobileBuildTask), std::nothrow));
    if (raw == nullptr) {
      return nullptr;
    }

    auto guard =
      std::unique_ptr<CUnitMobileBuildTask, void (*)(CUnitMobileBuildTask*)>(raw, [](CUnitMobileBuildTask* p) {
      ::operator delete(p);
    });

    return std::construct_at(guard.release(), dispatchTask, blueprint, buildPosition, buildOrientation, buildDirection);
  }

  /**
   * Restores mobile-build-task state from an archive, lane by lane in binary order (12 reads). The transform / rect /
   * weak-link / helper lanes flow through the reflected `Read`.
   */
  void CUnitMobileBuildTask::MemberDeserialize(
    scfa::ReadArchive* const archive
  )
  {
    if (archive == nullptr) {
      return;
    }

    const scfa::RRef ownerRef{};

    // 1. base CCommandTask sub-object.
    archive->Read(scfa::RTypeOf<moho::CCommandTask>(), static_cast<CCommandTask*>(this), ownerRef);

    // 2. embedded build helper.
    archive->Read(scfa::RTypeOf<moho::CBuildTaskHelper>(), &mBuildHelper, ownerRef);

    // 3. command pointer lane.
    archive->ReadPointer(&mCommand, &ownerRef);

    // 4. blueprint pointer lane. ReadPointer_RUnitBlueprint wants
    //    a non-const `RUnitBlueprint**`; round-trip through a mutable local.
    RUnitBlueprint* blueprint = const_cast<RUnitBlueprint*>(mBlueprint);
    archive->ReadPointer(&blueprint, &ownerRef);
    mBlueprint = blueprint;

    // 5-7. build transform payloads.
    archive->Read(scfa::RTypeOf<moho::math::Vector3<float>>(), &mBuildPosition, ownerRef);
    archive->Read(scfa::RTypeOf<moho::math::Quaternion<float>>(), &mBuildOrientation, ownerRef);
    archive->Read(scfa::RTypeOf<moho::math::Vector3<float>>(), &mBuildDirection, ownerRef);

    // 8. placement-retry counter via the virtual ReadInt slot.
    archive->ReadInt(&mPlacementRetryCount);

    // 9-10. runtime weak links.
    archive->Read(scfa::RTypeOf<moho::WeakPtr<moho::Unit>>(), &mBuildUnit, ownerRef);
    archive->Read(scfa::RTypeOf<moho::WeakPtr<moho::Entity>>(), &mPendingBuildEntity, ownerRef);

    // 11-12. build area / skirt rects.
    archive->Read(CachedRect2iType(), &mBuildRect, ownerRef);
    archive->Read(scfa::CachedLookup<scfa::Rect2<float>>(scfa::Rect2f::sType), &mBuildSkirt, ownerRef);
  }

  /**
   * Line-for-line write mirror of `MemberDeserialize` over the identical field set and order (12 writes). The reflected
   * `Write` lanes carry an empty owner ref.
   */
  void CUnitMobileBuildTask::MemberSerialize(
    scfa::WriteArchive* const archive
  ) const
  {
    if (archive == nullptr) {
      return;
    }

    const scfa::RRef ownerRef{};

    // 1. base CCommandTask sub-object.
    archive->Write(scfa::RTypeOf<moho::CCommandTask>(), static_cast<const CCommandTask*>(this), ownerRef);

    // 2. embedded build helper.
    archive->Write(scfa::RTypeOf<moho::CBuildTaskHelper>(), &mBuildHelper, ownerRef);

    // 3. command pointer lane: typed RRef then unowned raw pointer.
    scfa::RRef pointerRef{};
    pointerRef = scfa::MakeRRef<moho::CUnitCommand>(mCommand);
    scfa::WriteRawPointer(archive, pointerRef, scfa::TrackedPointerState::Unowned, ownerRef);

    // 4. blueprint pointer lane.
    pointerRef = scfa::MakeRRef<moho::RUnitBlueprint>(const_cast<RUnitBlueprint*>(mBlueprint));
    scfa::WriteRawPointer(archive, pointerRef, scfa::TrackedPointerState::Unowned, ownerRef);

    // 5-7. build transform payloads.
    archive->Write(scfa::RTypeOf<moho::math::Vector3<float>>(), &mBuildPosition, ownerRef);
    archive->Write(scfa::RTypeOf<moho::math::Quaternion<float>>(), &mBuildOrientation, ownerRef);
    archive->Write(scfa::RTypeOf<moho::math::Vector3<float>>(), &mBuildDirection, ownerRef);

    // 8. placement-retry counter via the virtual WriteInt slot.
    archive->WriteInt(mPlacementRetryCount);

    // 9-10. runtime weak links.
    archive->Write(scfa::RTypeOf<moho::WeakPtr<moho::Unit>>(), &mBuildUnit, ownerRef);
    archive->Write(scfa::RTypeOf<moho::WeakPtr<moho::Entity>>(), &mPendingBuildEntity, ownerRef);

    // 11-12. build area / skirt rects.
    archive->Write(CachedRect2iType(), &mBuildRect, ownerRef);
    archive->Write(scfa::CachedLookup<scfa::Rect2<float>>(scfa::Rect2f::sType), &mBuildSkirt, ownerRef);
  }
} // namespace moho

namespace moho
{
  struct CUnitMobileBuildTaskSerializer : scfa::SerSaveLoadHelper<CUnitMobileBuildTask>
  {};
} // namespace moho

namespace
{
  moho::CUnitMobileBuildTaskSerializer gCUnitMobileBuildTaskSerializer;
} // namespace
