// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
#include <atomic>
#include "moho/unit/core/UnitPrivate2.h"
#include "platform/NanSign.h"
#include <utility>

namespace
{

  [[nodiscard]] bool ShouldTestPrepareMoveCellAgainstSkirt(
    const SOCellPos& candidateCell,
    const scfa::Rect2f& skirtRect
  ) noexcept
  {
    const float cellMinX = static_cast<float>(candidateCell.x);
    const float cellMinZ = static_cast<float>(candidateCell.z);
    const float cellMaxX = static_cast<float>(candidateCell.x + 1);
    const float cellMaxZ = static_cast<float>(candidateCell.z + 1);

    return skirtRect.x0 > cellMaxX || cellMinX > skirtRect.x1 || skirtRect.z0 > cellMaxZ || cellMinZ > skirtRect.z1 ||
      skirtRect.x1 <= skirtRect.x0 || skirtRect.z0 >= skirtRect.z1 || cellMaxX <= cellMinX || cellMinZ >= cellMaxZ;
  }

  [[nodiscard]] bool IsPrepareMoveCandidateValid(
    Unit& unit,
    const SFootprint& footprint,
    const ELayer moveLayer,
    const SOCellPos& cell,
    const moho::math::Vector3f& worldPos,
    const scfa::Rect2f& skirtRect,
    const bool useWholeMap
  )
  {
    Sim* const sim = unit.SimulationRef;
    if (sim == nullptr || sim->mMapData == nullptr || sim->mOGrid == nullptr) {
      return false;
    }

    if (!ShouldTestPrepareMoveCellAgainstSkirt(cell, skirtRect)) {
      return false;
    }

    const float border = static_cast<float>(FootprintMaxSide(footprint));
    if (!sim->mMapData->IsWithin(worldPos, border, useWholeMap)) {
      return false;
    }

    return IsMeleeCandidateCellNavigable(unit, nullptr, footprint, moveLayer, *sim->mOGrid, *sim->mMapData, cell);
  }
} // namespace

/**
 * Primary vtable slot 20 (Entity subobject).
 *
 * Per-tick motion driver. Logs the tick, advances the silo-build sidecar,
 * refreshes the guard formation and info cache, counts down the stun timer,
 * dispatches to the owned `CUnitMotion`'s own per-tick update, ticks every
 * pending economy event, refreshes animation manipulators from the pending
 * transform, recomputes whether this unit is currently attached to
 * something, then - while alive - either regenerates health (when not under
 * construction and the regen rate is positive) or applies build decay (when
 * still under construction, past the first tick after creation), then runs
 * the resource-management economy step. Finally, if this unit is not a POD
 * and its command queue is empty, issues an `AssistCommander` command to
 * itself; and if a builder sidecar is present, validates its factory queue.
 *
 * Entity::StandardInit registers the entity task in the simulation stage. The
 * task dispatcher reaches Entity::TaskTick, whose final virtual call dispatches
 * here through the Entity subobject's slot 20.
 */
#if SCFA_ARCH_64BIT
bool sim_BusyAttachHint = true;
moho::TConVar<bool> gTConVar_sim_BusyAttachHint(
  "sim_BusyAttachHint",
  "64-bit, with sim_TaskTickHint: a unit's motion tick reads its attachment only when the entity's hint says it may be "
  "attached, and writes its busy flag only when it changes (same results).",
  &sim_BusyAttachHint
);
#endif

bool sim_PoseLoadEarlyQueued = false;
moho::TConVar<bool> gTConVar_sim_PoseLoadEarlyQueued(
  "sim_PoseLoadEarlyQueued",
  "With sim_PoseLoadEarly: a unit also asks for its animation data early when its pose update goes to a sim worker as "
  "a job (0: it does not, as the load would warm the sim thread's cache, not the worker's). Same results.",
  &sim_PoseLoadEarlyQueued
);

bool sim_PoseLoadEarly = true;
moho::TConVar<bool> gTConVar_sim_PoseLoadEarly(
  "sim_PoseLoadEarly",
  "A unit asks for its animation data early in its tick, so it arrives while the unit moves (same results).",
  &sim_PoseLoadEarly
);

#if SCFA_ARCH_64BIT
bool sim_MotionLoadEarly = true;
moho::TConVar<bool> gTConVar_sim_MotionLoadEarly(
  "sim_MotionLoadEarly",
  "64-bit: a unit asks for its motion state early in its tick, so it arrives while the unit's earlier parts run "
  "(same results).",
  &sim_MotionLoadEarly
);

bool sim_EconomyEventHint = true;
moho::TConVar<bool> gTConVar_sim_EconomyEventHint(
  "sim_EconomyEventHint",
  "64-bit: a unit's motion tick reads its economy-event list only when a hint bit says an event was linked since the "
  "list was last seen empty (same results).",
  &sim_EconomyEventHint
);
#endif

int Unit::MotionTick()
{
  SimulationRef->Logf("0x%08x's motion tick.\n", id_);

  // Added in our engine implementation (sim_PoseLoadEarly): the manipulator update below reads the actor, its pose
  // and its manipulators; asked for now, a part at a time, they arrive while the unit moves. sim_PoseLoadEarlyQueued:
  // when the update goes to a worker as a job, a load asked for on this core would warm the wrong cache, so it is
  // skipped unless the switch asks for it.
  const bool loadPoseEarly =
    sim_PoseLoadEarly && AniActor != nullptr && (sim_PoseLoadEarlyQueued || !POSE_JobsLikely());
  if (loadPoseEarly) {
    AniActor->LoadForUpdate(0);
  }
#if SCFA_ARCH_64BIT
  if (sim_MotionLoadEarly && UnitMotion != nullptr) {
    UnitMotion->LoadForStep();
  }
#endif

  {
    SCFA_PROFILE_ZONE_NAMED("Unit::PreMotion");
    if (AiSiloBuild != nullptr) {
      AiSiloBuild->SiloTick();
    }

    UpdateGuardFormation();
    UpdateInfoCache();
  }

  if (mUnitVarDat.mStunTicks > 0) {
    --mUnitVarDat.mStunTicks;
  }

  if (loadPoseEarly) {
    AniActor->LoadForUpdate(1);
  }

  int motionResult = static_cast<int>(TASKSTATUS_Wait);
  {
    SCFA_PROFILE_ZONE_NAMED("Unit::Motion");
    if (UnitMotion != nullptr) {
      motionResult = static_cast<int>(UnitMotion->MotionTick());
    }
  }

  if (loadPoseEarly) {
    AniActor->LoadForUpdate(2);
  }

  {
    SCFA_PROFILE_ZONE_NAMED("Unit::EconomyEvents");
#if SCFA_ARCH_64BIT
    // Added in our engine implementation (sim_EconomyEventHint): the list head (a line of its own) is read only when
    // the hint byte, in a line this tick has read already, says an event may have been linked since the list was last
    // seen empty.
    const std::uint8_t eventHint = std::atomic_ref<std::uint8_t>(mQueueHint).load(std::memory_order_relaxed);
    if (!sim_EconomyEventHint || (eventHint & 8u) != 0u) {
      if (mEconomyEventListHead.empty()) {
        if (sim_EconomyEventHint) {
          std::atomic_ref<std::uint8_t>(mQueueHint)
            .fetch_and(static_cast<std::uint8_t>(~8u), std::memory_order_relaxed);
        }
      } else {
        for (CEconomyEvent* const economyEvent : mEconomyEventListHead) {
          economyEvent->ProcessTick();
        }
      }
    } else if (sim_SyncUnitDeltaCheck && !mEconomyEventListHead.empty()) {
      static std::uint32_t sMismatches = 0u;
      if (++sMismatches <= 50u) {
        scfa::Warnf("ECONHINT mismatch: unit 0x%08x has economy events, hint says none", static_cast<unsigned>(id_));
      }
      for (CEconomyEvent* const economyEvent : mEconomyEventListHead) {
        economyEvent->ProcessTick();
      }
    }
#else
    for (CEconomyEvent* const economyEvent : mEconomyEventListHead) {
      economyEvent->ProcessTick();
    }
#endif
  }

  {
    SCFA_PROFILE_ZONE_NAMED("Unit::Manipulators");
    POSE_UpdateManipulators(*this); // AniActor->UpdateManipulators(mPendingTransform), or queued (sim_ParallelPose)
  }

#if SCFA_ARCH_64BIT
  // Added in our engine implementation (sim_BusyAttachHint): the attachment is read only when the entity's hint says
  // it may have a target (sim_TaskTickHint keeps the bit: set after every attach, cleared only where the target was
  // seen empty), and the flag is written only when it changes, so an unattached unit leaves both lines alone.
  {
    const bool mayBeAttached = !sim_BusyAttachHint || !sim_TaskTickHint ||
      (std::atomic_ref<std::uint8_t>(mShootersHint).load(std::memory_order_relaxed) & kHintAttached) != 0u;
    const bool busy = mayBeAttached && mAttachInfo.HasAttachTarget();
    if (!sim_BusyAttachHint || mUnitVarDat.mIsBusy != busy) {
      mUnitVarDat.mIsBusy = busy;
    }
  }
#else
  mUnitVarDat.mIsBusy = mAttachInfo.HasAttachTarget();
#endif

  if (!mVarDat.mIsBeingBuilt) {
    if (mVarDat.mMaxHealth > mVarDat.mHealth && std::as_const(*this).GetAttributes().regenRate > 0.0f) {
      AdjustHealth(this, std::as_const(*this).GetAttributes().regenRate * 0.1f);
    }
  } else if (static_cast<std::int32_t>(SimulationRef->mCurTick - mCreationTick) > 1) {
    const RUnitBlueprintEconomy& economy = GetBlueprint()->Economy;
    float buildTime = std::max(economy.BuildCostEnergy, economy.BuildCostMass);
    buildTime = std::max(buildTime, economy.BuildTime);

    if (buildTime > 0.0f) {
      Materialize(-0.1f / buildTime);
      if (mVarDat.mHealth <= 0.0f) {
        RunScript("OnDecayed");
      }
    }
  }

  {
    SCFA_PROFILE_ZONE_NAMED("Unit::ResourceManagement");
    HandleResourceManagement();
  }

#if SCFA_ARCH_64BIT
  const bool queueEmpty = CommandQueue == nullptr || !QueueMayHaveCommands() || CommandQueue->mCommandVec.empty();
#else
  const bool queueEmpty = CommandQueue == nullptr || CommandQueue->mCommandVec.empty();
#endif
  if (mIsNotPod && queueEmpty) {
    EntitySetTemplate<Unit> selectedUnits{};
    (void)selectedUnits.Add(this);
    SSTICommandIssueData commandData(EUnitCommandType::UNITCOMMAND_AssistCommander);
    (void)IssueCommandToSelectedUnits(SimulationRef, selectedUnits, commandData, false);
  }

  if (AiBuilder != nullptr) {
    AiBuilder->BuilderValidateFactoryCommandQueue();
  }

  return motionResult;
}

moho::math::Vector3f const& Unit::GetPosition() const
{
  return GetCurrentPosition();
}

VTransform const& Unit::GetTransform() const
{
  return GetCurrentTransform();
}

/**
 * Compares this unit's footprint-aligned grid anchor against one candidate
 * world position using the same half-footprint cell projection.
 */
bool Unit::IsAtPosition(
  const moho::math::Vector3f& position
) const
{
  const SFootprint& unitFootprint = GetFootprint();
  const moho::math::Vector3f& currentPosition = GetPosition();

  const std::int16_t currentCellZ = static_cast<std::int16_t>(
    static_cast<int>(std::lrintf(currentPosition.z - static_cast<float>(unitFootprint.mSizeZ) * 0.5f))
  );
  const std::int16_t currentCellX = static_cast<std::int16_t>(
    static_cast<int>(std::lrintf(currentPosition.x - static_cast<float>(unitFootprint.mSizeX) * 0.5f))
  );

  const SFootprint& targetFootprint = GetFootprint();
  const std::int16_t targetCellZ = static_cast<std::int16_t>(
    static_cast<int>(std::lrintf(position.z - static_cast<float>(targetFootprint.mSizeZ) * 0.5f))
  );
  const std::int16_t targetCellX = static_cast<std::int16_t>(
    static_cast<int>(std::lrintf(position.x - static_cast<float>(targetFootprint.mSizeX) * 0.5f))
  );

  return currentCellX == targetCellX && currentCellZ == targetCellZ;
}

/**
 * Resolves one unit bone world transform from pose composite lanes when the bone index is valid, otherwise composes
 * unit world transform with the fallback local anchor (`+SizeY*0.5` for root `-1`).
 */
VTransform Unit::GetBoneWorldTransform(
  const int boneIndex
) const
{
  if (boneIndex >= 0) {
    POSE_WaitFor(AniActor); // Added in our engine implementation (sim_ParallelPose): this tick's pose first
  }
  // `boneIndex` first: the root anchor (-1) never waits for this tick's pose job above, so it must not read the pose
  // pointer the job may be swapping (sim_ParallelPose); the result is the same, the pointer was never used for -1.
  if (boneIndex >= 0 && AniActor != nullptr && AniActor->mPose.get() != nullptr) {
    const CAniPose* const pose = AniActor->mPose.get();
    const CAniPoseBone* const bonesBegin = pose->mBones.begin();
    const CAniPoseBone* const bonesEnd = pose->mBones.end();
    if (bonesBegin != nullptr && bonesEnd != nullptr && bonesEnd >= bonesBegin) {
      const std::size_t boneCount = static_cast<std::size_t>(bonesEnd - bonesBegin);
      if (static_cast<std::size_t>(boneIndex) < boneCount) {
        return bonesBegin[boneIndex].GetCompositeTransform();
      }
    }
  }

  VTransform localAnchor{};
  localAnchor.orient_.w = 1.0f;
  localAnchor.orient_.x = 0.0f;
  localAnchor.orient_.y = 0.0f;
  localAnchor.orient_.z = 0.0f;
  localAnchor.pos_.x = 0.0f;
  localAnchor.pos_.y = 0.0f;
  localAnchor.pos_.z = 0.0f;

  if (boneIndex == -1) {
    if (const RUnitBlueprint* const blueprint = GetBlueprint(); blueprint != nullptr) {
      localAnchor.pos_.y = blueprint->mSizeY * 0.5f;
    }
  }

  // The anchor composes onto the pending transform -- where
  // motion has already placed the unit this tick -- not the current one, which
  // still holds last beat's position.
  return VTransform::Compose(mPendingTransform, localAnchor);
}

/**
 * Resolves one unit bone local transform from animation pose composite lanes,
 * with `-1` fallback to blueprint center-height anchor.
 */
VTransform Unit::GetBoneLocalTransform(
  const int boneIndex
) const
{
  VTransform localTransform{};
  localTransform.orient_.w = 1.0f;
  localTransform.orient_.x = 0.0f;
  localTransform.orient_.y = 0.0f;
  localTransform.orient_.z = 0.0f;
  localTransform.pos_.x = 0.0f;
  localTransform.pos_.y = 0.0f;
  localTransform.pos_.z = 0.0f;

  POSE_WaitFor(AniActor); // Added in our engine implementation (sim_ParallelPose): this tick's pose first
  if (AniActor != nullptr && AniActor->mPose.get() != nullptr) {
    const CAniPose* const pose = AniActor->mPose.get();
    const CAniPoseBone* const bonesBegin = pose->mBones.begin();
    const CAniPoseBone* const bonesEnd = pose->mBones.end();
    if (bonesBegin != nullptr && bonesEnd != nullptr && bonesEnd >= bonesBegin) {
      const std::size_t boneCount = static_cast<std::size_t>(bonesEnd - bonesBegin);
      if (boneIndex >= 0 && static_cast<std::size_t>(boneIndex) < boneCount) {
        localTransform = bonesBegin[boneIndex].GetCompositeTransform();
        const VTransform poseInverse = pose->mLocalTransform.Inverse();
        localTransform = VTransform::Compose(localTransform, poseInverse);
        return localTransform;
      }
    }
  }

  if (boneIndex == -1) {
    localTransform.pos_.y = GetBlueprint()->mSizeY * 0.5f;
  }

  return localTransform;
}

/**
 * Returns true when both units are not attacking and share the same non-null
 * formation-layer pointer.
 */
bool Unit::IsSameFormationLayerWith(
  const Unit* const other
) const
{
  if (other == nullptr) {
    return false;
  }

  if (IsUnitState(UNITSTATE_Attacking) || other->IsUnitState(UNITSTATE_Attacking)) {
    return false;
  }

  return mInfoCache.mFormationLayer != nullptr && mInfoCache.mFormationLayer == other->mInfoCache.mFormationLayer;
}

/**
 * Coerces one world-space move destination into the nearest valid move cell
 * for this unit, honoring occupancy/pathability and skirt exclusion.
 */
bool Unit::PrepareMove(
  const int moveFlags,
  moho::math::Vector3f* const inOutPos,
  scfa::Rect2f* const skirtRect,
  const bool useWholeMap
)
{
  if (inOutPos == nullptr || skirtRect == nullptr) {
    return false;
  }

  Sim* const sim = SimulationRef;
  if (sim == nullptr || sim->mMapData == nullptr || sim->mOGrid == nullptr) {
    return false;
  }

  SFootprint footprint = GetFootprint();
  const std::uint8_t footprintSearchSide = FootprintMaxSide(footprint);
  const int searchStep = (moveFlags > 0) ? moveFlags : static_cast<int>(footprintSearchSide) * 2;

  const ELayer moveLayer = mVarDat.mLayerMask;
  const RUnitBlueprint* const blueprint = GetBlueprint();
  if (blueprint != nullptr && blueprint->Air.CanFly) {
    const std::uint8_t adjustedCaps = static_cast<std::uint8_t>(
      (std::to_underlying(footprint.mOccupancyCaps) - std::to_underlying(EOccupancyCaps::OC_AIR)) |
      std::to_underlying(EOccupancyCaps::OC_LAND)
    );
    footprint.mOccupancyCaps = static_cast<EOccupancyCaps>(adjustedCaps);

    const std::uint8_t maxSide = FootprintMaxSide(footprint);
    footprint.mSizeX = maxSide;
    footprint.mSizeZ = maxSide;

    if (IsInCategory("CANLANDONWATER")) {
      const STIMap* const mapData = sim->mMapData;
      const CHeightField* const heightField =
        (mapData != nullptr && mapData->mHeightField) ? mapData->mHeightField.get() : nullptr;
      const float terrainElevation =
        (heightField != nullptr) ? heightField->GetElevation(inOutPos->x, inOutPos->z) : inOutPos->y;
      const float waterElevation = mapData != nullptr ? mapData->GetWaterElevationAt(inOutPos->x, inOutPos->z)
                                                      : -10000.0f; // Added in our engine implementation
      if (waterElevation > terrainElevation) {
        const std::uint8_t withWaterCaps = static_cast<std::uint8_t>(
          std::to_underlying(footprint.mOccupancyCaps) | std::to_underlying(EOccupancyCaps::OC_WATER)
        );
        footprint.mOccupancyCaps = static_cast<EOccupancyCaps>(withWaterCaps);
      }
    }
  }

  const float halfSizeX = static_cast<float>(footprint.mSizeX) * 0.5f;
  const float halfSizeZ = static_cast<float>(footprint.mSizeZ) * 0.5f;

  // Both origin coordinates go through x87 `fistp` (round to nearest), not
  // truncation. A destination at a whole world unit with an odd footprint lands
  // on .5 here, and truncating it started the ring search one cell to the side
  // (replay 26935800 beat 532: goal cell 95 vs 96).
  const int rawStartX = fa::RoundToInt(inOutPos->x - halfSizeX);
  const int rawStartZ = fa::RoundToInt(inOutPos->z - halfSizeZ);
  SOCellPos startCell{
    static_cast<std::int16_t>(rawStartX),
    static_cast<std::int16_t>(rawStartZ),
  };

  if (IsPrepareMoveCandidateValid(*this, footprint, moveLayer, startCell, *inOutPos, *skirtRect, useWholeMap)) {
    return true;
  }

  std::vector<moho::math::Vector3f> candidatePositions{};
  candidatePositions.reserve(16);

  int minRing = -1;
  int maxRing = 1;
  int checkedCellCount = 0;
  constexpr int kPrepareMoveMaxCheckedCells = 900;
  while (true) {
    candidatePositions.clear();

    for (int ringX = minRing; ringX <= maxRing; ++ringX) {
      const int ringStepZ = (ringX == minRing || ringX == maxRing) ? 1 : (2 * maxRing);
      const int rawX = static_cast<int>(startCell.x) + (ringX * searchStep);
      const std::int16_t cellX = static_cast<std::int16_t>(rawX);

      for (int ringZ = minRing; ringZ <= maxRing; ringZ += ringStepZ) {
        ++checkedCellCount;

        const int rawZ = static_cast<int>(startCell.z) + (ringZ * searchStep);
        const std::int16_t cellZ = static_cast<std::int16_t>(rawZ);
        const SOCellPos candidateCell{cellX, cellZ};

        const moho::math::Vector3f candidateWorldPos{
          static_cast<float>(cellX) + halfSizeX,
          0.0f,
          static_cast<float>(cellZ) + halfSizeZ,
        };

        if (!IsPrepareMoveCandidateValid(
              *this, footprint, moveLayer, candidateCell, candidateWorldPos, *skirtRect, useWholeMap
            )) {
          continue;
        }

        candidatePositions.push_back(candidateWorldPos);
      }
    }

    if (!candidatePositions.empty()) {
      break;
    }

    if (checkedCellCount >= kPrepareMoveMaxCheckedCells) {
      return false;
    }

    ++maxRing;
    --minRing;
  }

  const moho::math::Vector3f unitPosition = GetPosition();
  float bestDistanceSq = scfa::pInf;
  moho::math::Vector3f bestCandidatePos = *inOutPos;
  for (const moho::math::Vector3f& candidateWorldPos : candidatePositions) {
    const float dx = candidateWorldPos.x - unitPosition.x;
    const float dy = candidateWorldPos.y - unitPosition.y;
    const float dz = candidateWorldPos.z - unitPosition.z;
    const float distanceSq = (dx * dx) + (dy * dy) + (dz * dz);
    if (distanceSq < bestDistanceSq) {
      bestDistanceSq = distanceSq;
      bestCandidatePos = candidateWorldPos;
    }
  }

  inOutPos->x = bestCandidatePos.x;
  inOutPos->y = bestCandidatePos.y;
  inOutPos->z = bestCandidatePos.z;
  return true;
}

/**
 * Added in our engine implementation (Unit.h).
 */
bool Unit::CanBuildFromCell(
  const SOCellPos& cell,
  const float toX,
  const float toZ,
  const bool useWholeMap
)
{
  Sim* const sim = SimulationRef;
  if (sim == nullptr || sim->mMapData == nullptr) {
    return false;
  }
  const SFootprint& footprint = GetFootprint();
  const float halfX = static_cast<float>(footprint.mSizeX) * 0.5f;
  const float halfZ = static_cast<float>(footprint.mSizeZ) * 0.5f;
  const moho::math::Vector3f from{static_cast<float>(cell.x) + halfX, 0.0f, static_cast<float>(cell.z) + halfZ};
  const scfa::Rect2f noSkirt{};
  if (!IsPrepareMoveCandidateValid(*this, footprint, mVarDat.mLayerMask, cell, from, noSkirt, useWholeMap)) {
    return false;
  }
  const float dx = toX - from.x;
  const float dz = toZ - from.z;
  const int steps = static_cast<int>(std::ceil(std::max(platform::Abs(dx), platform::Abs(dz))));
  for (int step = 1; step <= steps; ++step) {
    const float along = static_cast<float>(step) / static_cast<float>(steps);
    const SOCellPos on{
      static_cast<std::int16_t>(fa::RoundToInt(from.x + (dx * along) - halfX)),
      static_cast<std::int16_t>(fa::RoundToInt(from.z + (dz * along) - halfZ)),
    };
    if (std::to_underlying(OCCUPY_MobileCheck(footprint, *sim->mMapData, on)) == 0u) {
      return false;
    }
  }
  return true;
}

/**
 * Added in our engine implementation (Unit.h): rings around the target's centre from the outside in. Land builders
 * only, so the footprint is the unit's own (`PrepareMove` widens an air unit's).
 */
bool Unit::PrepareMoveWithinReach(
  moho::math::Vector3f* const inOutPos,
  const scfa::Rect2f& skirtRect,
  const float reach,
  const bool useWholeMap
)
{
  if (inOutPos == nullptr || !(reach > 0.0f)) {
    return false;
  }
  Sim* const sim = SimulationRef;
  if (sim == nullptr || sim->mMapData == nullptr || sim->mOGrid == nullptr) {
    return false;
  }

  const SFootprint& footprint = GetFootprint();
  const ELayer moveLayer = mVarDat.mLayerMask;
  const float halfSizeX = static_cast<float>(footprint.mSizeX) * 0.5f;
  const float halfSizeZ = static_cast<float>(footprint.mSizeZ) * 0.5f;
  const int centreX = fa::RoundToInt(inOutPos->x - halfSizeX);
  const int centreZ = fa::RoundToInt(inOutPos->z - halfSizeZ);
  const float centreWorldX = inOutPos->x;
  const float centreWorldZ = inOutPos->z;
  // Half a cell inside the reach: the spot's centre may sit anywhere in its cell once the unit stands there.
  const float limit = reach - 0.75f;
  if (!(limit > 0.0f)) {
    return false;
  }
  const float limitSq = limit * limit;

  const moho::math::Vector3f unitPosition = GetPosition();
  constexpr int kMaxRing = 64;
  const int outerRing = std::min(kMaxRing, static_cast<int>(limit) + 1);
  for (int ring = outerRing; ring >= 1; --ring) {
    bool found = false;
    float bestDistanceSq = scfa::pInf;
    moho::math::Vector3f bestPos{};
    for (int dx = -ring; dx <= ring; ++dx) {
      const int stepZ = (dx == -ring || dx == ring) ? 1 : (2 * ring);
      for (int dz = -ring; dz <= ring; dz += stepZ) {
        const SOCellPos cell{static_cast<std::int16_t>(centreX + dx), static_cast<std::int16_t>(centreZ + dz)};
        const moho::math::Vector3f worldPos{
          static_cast<float>(cell.x) + halfSizeX,
          0.0f,
          static_cast<float>(cell.z) + halfSizeZ,
        };
        const float offX = worldPos.x - centreWorldX;
        const float offZ = worldPos.z - centreWorldZ;
        if ((offX * offX) + (offZ * offZ) > limitSq) {
          continue;
        }
        if (!IsPrepareMoveCandidateValid(*this, footprint, moveLayer, cell, worldPos, skirtRect, useWholeMap)) {
          continue;
        }
        const float ux = worldPos.x - unitPosition.x;
        const float uz = worldPos.z - unitPosition.z;
        const float distanceSq = (ux * ux) + (uz * uz);
        if (distanceSq < bestDistanceSq) {
          bestDistanceSq = distanceSq;
          bestPos = worldPos;
          found = true;
        }
      }
    }
    if (found) {
      inOutPos->x = bestPos.x;
      inOutPos->z = bestPos.z;
      return true;
    }
  }
  return false;
}
