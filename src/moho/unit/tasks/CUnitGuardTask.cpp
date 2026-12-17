// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
#include "moho/unit/tasks/CUnitGuardTask.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <new>
#include <typeinfo>

#include "scfa/core/containers/ArchiveSerialization.h"
#include "scfa/core/containers/Rect2.h"
#include "scfa/core/containers/ReadArchive.h"
#include "scfa/core/containers/WriteArchive.h"
#include "scfa/core/reflection/Reflection.h"
#include "moho/ai/CAiAttackerImpl.h"
#include "moho/ai/IAiBuilder.h"
#include "moho/ai/IAiNavigator.h"
#include "moho/ai/IAiCommandDispatchImpl.h"
#include "moho/ai/IAiTransport.h"
#include "moho/ai/NavRangeStop.h"
#include "moho/command/SSTICommandIssueData.h"
#include "moho/containers/SCoordsVec2.h"
#include "moho/entity/Entity.h"
#include "moho/resource/blueprints/RUnitBlueprint.h"
#include "moho/sim/CArmyImpl.h"
#include "moho/sim/COGrid.h"
#include "moho/sim/EAllianceTypeInfo.h"
#include "moho/sim/FafGameVersion.h"
#include "moho/sim/Sim.h"
#include "moho/sim/SOCellPos.h"
#include "moho/sim/SFootprint.h"
#include "moho/sim/STIMap.h"
#include "moho/unit/CUnitCommandQueue.h"
#include "moho/unit/CUnitCommand.h"
#include "moho/unit/core/Unit.h"
#include "moho/unit/tasks/CUnitAttackTargetTask.h"
#include "moho/unit/tasks/CUnitCaptureTask.h"
#include "moho/unit/tasks/CFactoryBuildTask.h"
#include "moho/unit/tasks/CUnitFerryTask.h"
#include "moho/unit/tasks/CUnitMobileBuildTask.h"
#include "moho/unit/tasks/CUnitMoveTask.h"
#include "moho/unit/tasks/CUnitRepairTask.h"
#include "moho/unit/tasks/CUnitUpgradeTask.h"
#include "moho/unit/tasks/CUnitReclaimTask.h"
#include "moho/sim/SimSharedField.h"

namespace moho
{
  [[nodiscard]]
  bool
  PrepareMove(int moveFlags, Unit* unit, moho::math::Vector3f* inOutPos, scfa::Rect2f* outSkirtRect, bool useWholeMap);
} // namespace moho

namespace
{
  // Added in our engine implementation (instant assist): the builder is in build range of a target that stays where
  // it is, one that can't move and rides nothing (an external factory follows its carrier).
  [[nodiscard]] bool InstantAssistInRange(
    const moho::Unit& builder,
    const moho::Unit& target,
    const float range
  )
  {
    return moho::SCFA_IsSimFixActive(moho::EScfaSimFix::InstantAssist) && !target.IsMobile() &&
      target.mAttachInfo.GetAttachTargetEntity() == nullptr && moho::NAV_BuildRangeGap(builder, target) <= range;
  }

  /**
   * A `scfa::SerHelperBase` serializer: the inherited `TDatListItem` link
   * pair, then the load/save callbacks.
   */
  class CUnitGuardTaskSerializerHelper : public scfa::SerHelperBase
  {
  public:
    /**
     * Default-constructs the `scfa::SerHelperBase` base (self-links `this` and splices it into the process-global
     * `sNewHelpers` pending list), then binds the load/save callback fields.
     */
    CUnitGuardTaskSerializerHelper();

    /**
     * Unlinks this helper node from the serializer-helper list (the `TDatListItem` base destructor). The compiler
     * registers it with `atexit` from the global's dynamic initializer.
     */
    ~CUnitGuardTaskSerializerHelper() = default;

    /**
     * Resolves `CUnitGuardTask` RTTI and installs this helper's load/save
     * callbacks into the reflected type descriptor.
     */
    void Init() override;

  public:
    scfa::RType::load_func_t mLoadCallback;
    scfa::RType::save_func_t mSaveCallback;
  };

  CUnitGuardTaskSerializerHelper gCUnitGuardTaskSerializer;

  void DeserializeCUnitGuardTaskSerializerCallback(
    scfa::ReadArchive* const archive,
    void* const objectPtr,
    const int,
    scfa::RRef*
  )
  {
    static_cast<moho::CUnitGuardTask*>(objectPtr)->MemberDeserialize(archive);
  }

  void SerializeCUnitGuardTaskSerializerCallback(
    scfa::WriteArchive* const archive,
    void* const objectPtr,
    const int,
    scfa::RRef*
  )
  {
    static_cast<const moho::CUnitGuardTask*>(objectPtr)->MemberSerialize(archive);
  }

  CUnitGuardTaskSerializerHelper::CUnitGuardTaskSerializerHelper()
    : mLoadCallback(&DeserializeCUnitGuardTaskSerializerCallback)
    , mSaveCallback(&SerializeCUnitGuardTaskSerializerCallback)
  {}

  void CUnitGuardTaskSerializerHelper::Init()
  {
    scfa::RType* type = moho::CUnitGuardTask::sType;
    if (type == nullptr) {
      type = scfa::LookupRType(typeid(moho::CUnitGuardTask));
      moho::CUnitGuardTask::sType = type;
    }

    SCFA_ASSERT(type->serLoadFunc_ == nullptr);
    type->serLoadFunc_ = mLoadCallback;
    SCFA_ASSERT(type->serSaveFunc_ == nullptr);
    type->serSaveFunc_ = mSaveCallback;
  }
} // namespace

namespace
{
  constexpr std::uint64_t kUnitStateMoveAbortMask = 0x80000000ull;

  [[nodiscard]] const moho::RUnitBlueprint* ResolveUnitBlueprintFromCommand(
    const moho::CUnitCommand* const command
  )
  {
    if (command == nullptr || command->mConstDat.blueprint == nullptr) {
      return nullptr;
    }

    return static_cast<const moho::RUnitBlueprint*>(command->mConstDat.blueprint);
  }

  /**
   * SHIELD-category unit whose focus entity is below max health (inlined).
   */
  [[nodiscard]] bool IsShieldWithDamagedFocus(
    moho::Unit* const unit
  )
  {
    if (!unit->IsInCategory("SHIELD")) {
      return false;
    }

    moho::Entity* const shieldEntity = unit->GetFocusEntity();
    return shieldEntity != nullptr && shieldEntity->mVarDat.mHealth < shieldEntity->mVarDat.mMaxHealth;
  }

  [[nodiscard]] float DistanceSquared(
    const moho::math::Vector3f& lhs,
    const moho::math::Vector3f& rhs
  )
  {
    const float deltaX = lhs.x - rhs.x;
    const float deltaY = lhs.y - rhs.y;
    const float deltaZ = lhs.z - rhs.z;
    return ((deltaZ * deltaZ) + (deltaY * deltaY)) + (deltaX * deltaX);
  }

  void UpdateQueuedCommandTarget(
    moho::CUnitCommandQueue* const commandQueue,
    const int commandIndex,
    moho::Entity* const targetEntity
  )
  {
    if (commandQueue == nullptr || commandIndex < 0) {
      return;
    }

    commandQueue->SetCommandTarget(static_cast<unsigned int>(commandIndex), targetEntity);
  }
} // namespace

namespace moho
{
  scfa::RType* CUnitGuardTask::sType = nullptr;

  /**
   * Deserializes guard-task runtime state in binary read order: base command task payload, dispatch pointer, weak
   * links, target payload, guard-state flags, secondary weak-link/direction lanes, and guard navigation goal.
   */
  void CUnitGuardTask::MemberDeserialize(
    scfa::ReadArchive* const archive
  )
  {
    if (archive == nullptr) {
      return;
    }

    const scfa::RRef ownerRef{};
    archive->Read(scfa::RTypeOf<moho::CCommandTask>(), static_cast<CCommandTask*>(this), ownerRef);

    scfa::RRef commandTaskRef{};
    archive->ReadPointer(&mCommandTask, &commandTaskRef);

    const scfa::RRef primaryCommandOwnerRef{};
    archive->Read(scfa::RTypeOf<moho::WeakPtr<moho::CUnitCommand>>(), &mPrimaryCommandRef, primaryCommandOwnerRef);

    const scfa::RRef commandOwnerRef{};
    archive->Read(scfa::RTypeOf<moho::WeakPtr<moho::CUnitCommand>>(), &mCommandRef, commandOwnerRef);

    const scfa::RRef targetOwnerRef{};
    archive->Read(scfa::RTypeOf<moho::CAiTarget>(), &mTarget, targetOwnerRef);

    archive->ReadBool(&mTrackGuardedUnit);
    archive->ReadBool(&mRefreshGuardedUnitFromNearby);
    archive->ReadBool(&mDisableBestEnemySearch);
    archive->ReadBool(&mDisableReactionState);
    archive->ReadBool(&mPreferTransportRefuel);
    archive->ReadBool(&mAllowFerryBeaconRedirect);
    archive->ReadBool(&mGuardingConstruction);

    const scfa::RRef secondaryUnitOwnerRef{};
    archive->Read(scfa::RTypeOf<moho::WeakPtr<moho::Unit>>(), &mSecondaryUnit, secondaryUnitOwnerRef);

    const scfa::RRef guardDirectionOwnerRef{};
    archive->Read(scfa::RTypeOf<moho::math::Vector3f>(), &mGuardDirection, guardDirectionOwnerRef);

    const scfa::RRef secondaryDirectionOwnerRef{};
    archive->Read(scfa::RTypeOf<moho::math::Vector3f>(), &mGuardMoveAnchorPosition, secondaryDirectionOwnerRef);

    const scfa::RRef guardGoalOwnerRef{};
    archive->Read(scfa::RTypeOf<moho::SNavGoal>(), &mGuardGoal, guardGoalOwnerRef);
  }

  /**
   * Serializes guard-task runtime state in binary write order: base command task payload, dispatch pointer, weak links,
   * target payload, guard-state flags, secondary weak-link/direction lanes, and guard navigation goal.
   */
  void CUnitGuardTask::MemberSerialize(
    scfa::WriteArchive* const archive
  ) const
  {
    if (archive == nullptr) {
      return;
    }

    const scfa::RRef ownerRef{};
    archive->Write(scfa::RTypeOf<moho::CCommandTask>(), static_cast<const CCommandTask*>(this), ownerRef);

    scfa::RRef commandTaskRef{};
    (void)scfa::RRef_CCommandTask(&commandTaskRef, mCommandTask);
    scfa::WriteRawPointer(archive, commandTaskRef, scfa::TrackedPointerState::Unowned, ownerRef);

    archive->Write(scfa::RTypeOf<moho::WeakPtr<moho::CUnitCommand>>(), &mPrimaryCommandRef, ownerRef);
    archive->Write(scfa::RTypeOf<moho::WeakPtr<moho::CUnitCommand>>(), &mCommandRef, ownerRef);
    archive->Write(scfa::RTypeOf<moho::CAiTarget>(), &mTarget, ownerRef);

    archive->WriteBool(mTrackGuardedUnit);
    archive->WriteBool(mRefreshGuardedUnitFromNearby);
    archive->WriteBool(mDisableBestEnemySearch);
    archive->WriteBool(mDisableReactionState);
    archive->WriteBool(mPreferTransportRefuel);
    archive->WriteBool(mAllowFerryBeaconRedirect);
    archive->WriteBool(mGuardingConstruction);

    archive->Write(scfa::RTypeOf<moho::WeakPtr<moho::Unit>>(), &mSecondaryUnit, ownerRef);
    archive->Write(scfa::RTypeOf<moho::math::Vector3f>(), &mGuardDirection, ownerRef);

    archive->Write(scfa::RTypeOf<moho::math::Vector3f>(), &mGuardMoveAnchorPosition, ownerRef);

    archive->Write(scfa::RTypeOf<moho::SNavGoal>(), &mGuardGoal, ownerRef);
  }

  // `SerializeCUnitGuardTaskSerializerCallback` above (wired into
  // `CUnitGuardTaskSerializerHelper`'s ctor) already forwards into
  // `CUnitGuardTask::MemberSerialize` and is the real body.

  /**
   * Initializes guard-task command/listener lanes, clears weak references,
   * resets target payload, and zeros guard-goal rectangle state.
   */
  CUnitGuardTask::CUnitGuardTask()
    : CCommandTask()
    , Listener<ECommandEvent>()
    , mCommandTask(nullptr)
    , mPrimaryCommandRef{}
    , mCommandRef{}
    , mTarget{}
    , mTrackGuardedUnit(false)
    , mRefreshGuardedUnitFromNearby(false)
    , mDisableBestEnemySearch(false)
    , mDisableReactionState(false)
    , mPreferTransportRefuel(false)
    , mAllowFerryBeaconRedirect(false)
    , mGuardingConstruction(false)
    , mSecondaryUnit{}
    , mGuardDirection(moho::math::Vector3f::Zero())
    , mGuardMoveAnchorPosition(moho::math::Vector3f::Zero())
    , mGuardGoal{}
  {
    mTarget.targetType = EAiTargetType::AITARGET_None;
    mTarget.targetEntity.ClearLinkState();
    mTarget.position = moho::math::Vector3f::Zero();
    mTarget.targetPoint = -1;
    mTarget.targetIsMobile = false;

    mGuardGoal.minX = 0;
    mGuardGoal.minZ = 0;
    mGuardGoal.maxX = 0;
    mGuardGoal.maxZ = 0;
    mGuardGoal.aux0 = 0;
    mGuardGoal.aux1 = 0;
    mGuardGoal.aux2 = 0;
    mGuardGoal.aux3 = 0;
    mGuardGoal.mLayer = static_cast<ELayer>(0);
  }

  /**
   * Constructs one dispatch-bound guard task. Binds the linked-command weak reference to the owner's current queue-head
   * command and registers the embedded command-event listener on that command's broadcaster chain.
   */
  CUnitGuardTask::CUnitGuardTask(
    IAiCommandDispatchImpl* const dispatch,
    CAiTarget* const target
  )
    : CCommandTask(dispatch)
    , Listener<ECommandEvent>()
    , mCommandTask(dispatch)
    , mPrimaryCommandRef{}
    , mCommandRef{}
    , mTarget{}
    , mTrackGuardedUnit(false)
    , mRefreshGuardedUnitFromNearby(false)
    , mDisableBestEnemySearch(false)
    , mDisableReactionState(false)
    , mPreferTransportRefuel(false)
    , mAllowFerryBeaconRedirect(false)
    , mGuardingConstruction(false)
    , mSecondaryUnit{}
    , mGuardDirection(moho::math::Vector3f::Zero())
    , mGuardMoveAnchorPosition(moho::math::Vector3f::Zero())
    , mGuardGoal{}
  {

    // Copy the guard target payload, link-inserting the target entity into its
    // owner chain.
    mTarget.targetType = target->targetType;
    mTarget.targetEntity.ResetFromObject(target->targetEntity.GetObjectPtr());
    mTarget.position = target->position;
    mTarget.targetPoint = target->targetPoint;
    mTarget.targetIsMobile = target->targetIsMobile;

    mGuardGoal.minX = 0;
    mGuardGoal.minZ = 0;
    mGuardGoal.maxX = 0;
    mGuardGoal.maxZ = 0;
    mGuardGoal.aux0 = 0;
    mGuardGoal.aux1 = 0;
    mGuardGoal.aux2 = 0;
    mGuardGoal.aux3 = 0;
    mGuardGoal.mLayer = static_cast<ELayer>(0);

    Unit* const unit = mUnit;
    SIM_SharedWrite(unit->mUnitVarDat.mUnitStates, unit->mUnitVarDat.mUnitStates | (1ull << UNITSTATE_Guarding));

    // Bind the linked-command weak reference to the owner's current queue-head
    // command, then register this task's embedded command-event listener on that
    // command's broadcaster chain.
    CUnitCommand* headCommand = nullptr;
    if (
      CUnitCommandQueue* const commandQueue = unit->CommandQueue;
      commandQueue != nullptr && commandQueue->mCommandVec.size() > 0u
    ) {
      headCommand = commandQueue->mCommandVec[0].GetObjectPtr();
    }
    mCommandRef.ResetFromObject(headCommand);
    if (CUnitCommand* const linkedCommand = mCommandRef.GetObjectPtr(); linkedCommand != nullptr) {
      linkedCommand->AddListener(this);
    }

    RefreshGuardedUnitFromTarget();

    // A being-built or upgrading guarded unit that is not itself a
    // factory/shield/silo/mobile structure flags the "guarded unit is under
    // construction" behavior lane.
    if (Unit* const guardedUnit = mSecondaryUnit.GetObjectPtr(); guardedUnit != nullptr) {
      if (guardedUnit->IsBeingBuilt() || guardedUnit->IsUnitState(UNITSTATE_Upgrading)) {
        const bool guardedIsStructureType = guardedUnit->IsInCategory("FACTORY") ||
          guardedUnit->IsInCategory("SHIELD") || guardedUnit->IsInCategory("SILO") || guardedUnit->IsMobile();
        if (!guardedIsStructureType) {
          mGuardingConstruction = true;
        }
      }
    }

    // Immobile owners that must unpack before acting drop any desired attack
    // target so the guard task takes exclusive control.
    if (unit->IsUnitState(UNITSTATE_Immobile)) {
      if (unit->GetBlueprint()->AI.NeedUnpack) {
        if (CAiAttackerImpl* const attacker = unit->AiAttacker; attacker != nullptr) {
          CAiTarget clearedTarget{};
          clearedTarget.targetPoint = -1;
          clearedTarget.targetIsMobile = false;
          attacker->SetDesiredTarget(&clearedTarget);
        }
      }
    }

    mTaskState = TASKSTATE_Processing;

    // No-formation owners and transport-refuel guards skip the structure-role
    // classification below.
    if (mPreferTransportRefuel || unit->IsInCategory("NOFORMATION")) {
      return;
    }

    // Immobile factory owners refresh their guarded unit from nearby scans.
    if (unit->IsInCategory("FACTORY") && !unit->IsMobile()) {
      mRefreshGuardedUnitFromNearby = true;
      return;
    }

    // Engineer owners only continue when a guarded unit is present.
    if (!unit->IsInCategory("ENGINEER") || mSecondaryUnit.GetObjectPtr() == nullptr) {
      return;
    }

    // An engineer guarding an engineer suppresses the reaction state.
    if (
      Unit* const guardedUnit = mSecondaryUnit.GetObjectPtr();
      guardedUnit != nullptr && guardedUnit->IsInCategory("ENGINEER")
    ) {
      mDisableReactionState = true;
      return;
    }

    // An engineer guarding a factory prepares before acting and suppresses the
    // best-enemy search.
    if (
      Unit* const guardedUnit = mSecondaryUnit.GetObjectPtr();
      guardedUnit != nullptr && guardedUnit->IsInCategory("FACTORY")
    ) {
      // Added in our engine implementation (instant assist): one already in build range of a factory that doesn't
      // move (nor rides a unit that does) skips the walk to a spot by it and assists from where it stands.
      if (!InstantAssistInRange(*unit, *guardedUnit, unit->GetBlueprint()->Economy.MaxBuildDistance)) {
        mTaskState = TASKSTATE_Preparing;
      }
      mDisableBestEnemySearch = true;
    }
  }

  /**
   * Allocates one guard-task object and, on success, forwards the
   * dispatch/target arguments into in-place construction.
   */
  CUnitGuardTask* CUnitGuardTask::Create(
    IAiCommandDispatchImpl* const dispatch,
    CAiTarget* const target
  )
  {
    void* const storage = ::operator new(sizeof(CUnitGuardTask));
    if (storage == nullptr) {
      return nullptr;
    }

    return ::new (storage) CUnitGuardTask(dispatch, target);
  }

  /**
   * Clears owner unit guard/guard-busy state bits, drops the guarded-unit association, zeros the unit's
   * guarded-position lane.
   */
  CUnitGuardTask::~CUnitGuardTask()
  {
    if (Unit* const unit = mUnit; unit != nullptr) {
      // Drop the two guard-state bits this task owns on the owner unit.
      SIM_SharedWrite(unit->mUnitVarDat.mUnitStates, unit->mUnitVarDat.mUnitStates & ~(1ull << UNITSTATE_GuardBusy));
      SIM_SharedWrite(unit->mUnitVarDat.mUnitStates, unit->mUnitVarDat.mUnitStates & ~(1ull << UNITSTATE_Guarding));

      // Release the guarded-unit association and zero the cached guard pos.
      unit->SetGuardedUnit(nullptr);
      unit->GuardedPos = moho::math::Vector3f::Zero();
    }

    // If we still hold a linked command, detach the embedded command-event
    // listener from that command's broadcaster chain. The compiler inlines
    // both the unlink-from-ring and the self-link-reset.
    if (mCommandRef.GetObjectPtr() != nullptr) {
      Listener<ECommandEvent>::ListUnlink();
    }

    if (Unit* const unit = mUnit; unit != nullptr) {
      if (IAiBuilder* const builder = unit->AiBuilder; builder != nullptr) {
        // Slot 21 on IAiBuilder — finalise any rebuild-structure bookkeeping.
        builder->BuilderClearRebuildStructure();
      }

      // Release the ogrid footprint reservation when a guard move-anchor was
      // staked (non-zero indicates an active reservation). Both tests below are
      // `Vector3<float>::CompareArrays` calls: exact.
      const moho::math::Vector3f zero = moho::math::Vector3f::Zero();
      if (mGuardMoveAnchorPosition != zero) {
        unit->FreeOgridRect();
      }

      if (IAiNavigator* const navigator = unit->AiNavigator; navigator != nullptr) {
        // Issue one navigator-side abort iff the unit moved this tick.
        if (unit->mVarDat.mCurTransform.pos_ != unit->mVarDat.mLastTransform.pos_) {
          navigator->AbortMove();
        }
        unit->UpdateSpeedThroughStatus();
      }
    }

    // The non-targetEntity WeakPtr<T> generic destructor is trivial in our
    // template, so each owner-chain detach is explicit here.
    mSecondaryUnit.UnlinkFromOwnerChain();
    mTarget.targetEntity.UnlinkFromOwnerChain();
    mCommandRef.UnlinkFromOwnerChain();
    mPrimaryCommandRef.UnlinkFromOwnerChain();

    // Embedded Listener<ECommandEvent> sub-object teardown: detach the
    // listener-link from whatever ring it sits in (typically already
    // self-linked after the conditional unlink above) and reset to singleton.
  }

  /**
   * Refreshes guarded-unit weak lanes and guard direction from current target
   * payload, including transport/refuel/ferry preference flags.
   */
  void CUnitGuardTask::RefreshGuardedUnitFromTarget()
  {
    if (Entity* const targetEntity = mTarget.GetEntity(); targetEntity != nullptr) {
      if (Unit* const targetUnit = targetEntity->IsUnit(); targetUnit != nullptr) {
        bool shouldBindGuardedUnit = true;
        // IUnit slot 12 (`IsMobile`); immobile targets are not bound for
        // REBUILDER owners.
        if (!targetUnit->IsMobile() && mUnit != nullptr && mUnit->IsInCategory("REBUILDER")) {
          shouldBindGuardedUnit = false;
        }

        if (shouldBindGuardedUnit) {
          mTrackGuardedUnit = true;
          mSecondaryUnit.Set(targetUnit);

          if (mUnit != nullptr && mUnit->IsInCategory("TRANSPORTATION")) {
            const bool isStationaryFactoryBuilder =
              targetUnit->IsInCategory("FACTORY") && targetUnit->AiBuilder != nullptr && !targetUnit->IsMobile();

            if (isStationaryFactoryBuilder) {
              mPreferTransportRefuel = true;
            } else if (targetUnit->IsInCategory("TRANSPORTATION") || targetUnit->IsInCategory("FERRYBEACON")) {
              mAllowFerryBeaconRedirect = true;
            }
          }

          if (mUnit != nullptr) {
            mUnit->SetGuardedUnit(mSecondaryUnit.GetObjectPtr());
          }
        }
      }
    }

    const moho::math::Vector3f targetPosition = mTarget.GetTargetPosGun(false);
    mGuardDirection = targetPosition;
    if (mUnit != nullptr) {
      mUnit->GuardedPos = targetPosition;
    }
  }

  /**
   * See the header declaration for the full behavior summary.
   */
  void CUnitGuardTask::OnEvent(
    const ECommandEvent /*event*/
  )
  {
    CUnitCommand* const linkedCommand = mCommandRef.GetObjectPtr();
    if (linkedCommand == nullptr) {
      return;
    }

    mTarget = linkedCommand->mTarget;
    RefreshGuardedUnitFromTarget();
  }

  /**
   * Walks the guarded-unit chain and chooses the unit that should source
   * guard-follow-up commands while avoiding previously visited units.
   */
  Unit* CUnitGuardTask::ResolveGuardCommandSourceUnit(
    Unit* guardedUnit,
    EntitySetTemplate<Unit>& visitedUnits
  ) const
  {
    Unit* candidate = guardedUnit;
    if (candidate == nullptr) {
      return mUnit;
    }

    while (true) {
      if (visitedUnits.Contains(candidate)) {
        return mUnit;
      }

      CUnitCommandQueue* const commandQueue = candidate->CommandQueue;
      if (commandQueue == nullptr) {
        break;
      }

      // The queue is judged by its factory-build orders
      // (`CountFactoryBuildCommands`) -- their number and their summed
      // remaining build counts -- not by its total length.
      int queuedBuildCount = 0;
      const int factoryBuildCommands = commandQueue->CountFactoryBuildCommands(queuedBuildCount);
      const bool useCandidate = (candidate == mUnit && factoryBuildCommands > 0) || (factoryBuildCommands > 1) ||
        (factoryBuildCommands > 0 && candidate->mUnitVarDat.mRepeatQueue) || (queuedBuildCount > 1);
      if (useCandidate) {
        return candidate;
      }

      (void)visitedUnits.Add(candidate);
      candidate = candidate->GetGuardedUnit();
      if (candidate == nullptr) {
        return mUnit;
      }
    }

    return mUnit;
  }

  /**
   * Computes and reserves one guard move-anchor world position when the
   * cached move-anchor lane is still zero, then returns that lane.
   */
  moho::math::Vector3f CUnitGuardTask::EnsureReservedGuardMoveAnchorPosition()
  {
    const moho::math::Vector3f zero = moho::math::Vector3f::Zero();
    if (mGuardMoveAnchorPosition == zero) {
      if (Unit* const guardedUnit = mSecondaryUnit.GetObjectPtr(); guardedUnit != nullptr) {
        mGuardMoveAnchorPosition = guardedUnit->GetPosition();

        const SCoordsVec2 guardedPos2d{mGuardMoveAnchorPosition.x, mGuardMoveAnchorPosition.z};
        scfa::Rect2f guardedSkirt = guardedUnit->GetBlueprint()->GetSkirtRect(guardedPos2d);
        const bool useWholeMap =
          (mUnit != nullptr && mUnit->ArmyRef != nullptr) ? mUnit->ArmyRef->UseWholeMap() : false;
        if (mUnit != nullptr) {
          (void)PrepareMove(0, mUnit, &mGuardMoveAnchorPosition, &guardedSkirt, useWholeMap);
        }
      }

      if (mUnit != nullptr) {
        const SFootprint& footprint = mUnit->GetFootprint();
        const float reserveX0f = mGuardMoveAnchorPosition.x - static_cast<float>(footprint.mSizeX) * 0.5f;
        const float reserveZ0f = mGuardMoveAnchorPosition.z - static_cast<float>(footprint.mSizeZ) * 0.5f;

        scfa::Rect2i reserveRect{};
        // X87 `fistp` (round-to-nearest), not truncation.
        reserveRect.x0 = static_cast<std::int16_t>(static_cast<int>(std::lrintf(reserveX0f)));
        reserveRect.z0 = static_cast<std::int16_t>(static_cast<int>(std::lrintf(reserveZ0f)));
        reserveRect.x1 = reserveRect.x0 + static_cast<int>(footprint.mSizeX);
        reserveRect.z1 = reserveRect.z0 + static_cast<int>(footprint.mSizeZ);
        mUnit->ReserveOgridRect(reserveRect);
      }
    }

    return mGuardMoveAnchorPosition;
  }

  /**
   * Resolves one rebuilder guard anchor from queued guard commands, caches it
   * into the secondary guard-anchor lane, and reserves owner ogrid space.
   */
  moho::math::Vector3f CUnitGuardTask::ResolveRebuilderGuardQueueAnchorPosition()
  {
    const moho::math::Vector3f zero = moho::math::Vector3f::Zero();
    if (mGuardMoveAnchorPosition == zero) {
      if (mUnit == nullptr) {
        return mGuardMoveAnchorPosition;
      }

      const moho::math::Vector3f ownerPosition = mUnit->GetPosition();
      moho::math::Vector3f nearestGuardTarget = zero;
      float nearestDistance = scfa::pInf;

      if (CUnitCommandQueue* const commandQueue = mUnit->CommandQueue; commandQueue != nullptr) {
        const std::size_t commandCount = commandQueue->mCommandVec.size();
        for (std::size_t index = 0; index < commandCount; ++index) {
          CUnitCommand* const command = commandQueue->mCommandVec[index].GetObjectPtr();
          if (command == nullptr || command->mVarDat.mCmdType != EUnitCommandType::UNITCOMMAND_Guard) {
            continue;
          }

          const moho::math::Vector3f targetPosition = command->mTarget.GetTargetPosGun(false);
          const float deltaX = targetPosition.x - ownerPosition.x;
          const float deltaZ = targetPosition.z - ownerPosition.z;
          const float distance = std::sqrt((deltaX * deltaX) + (deltaZ * deltaZ));
          if (distance < nearestDistance) {
            nearestDistance = distance;
            nearestGuardTarget = targetPosition;
          }
        }
      }

      if (nearestGuardTarget != zero) {
        mGuardMoveAnchorPosition = nearestGuardTarget;

        scfa::Rect2f guardSkirt{};
        const bool useWholeMap = (mUnit->ArmyRef != nullptr) ? mUnit->ArmyRef->UseWholeMap() : false;
        (void)PrepareMove(0, mUnit, &mGuardMoveAnchorPosition, &guardSkirt, useWholeMap);

        const SFootprint& footprint = mUnit->GetFootprint();
        const float reserveX0 = mGuardMoveAnchorPosition.x - static_cast<float>(footprint.mSizeX) * 0.5f;
        const float reserveZ0 = mGuardMoveAnchorPosition.z - static_cast<float>(footprint.mSizeZ) * 0.5f;
        scfa::Rect2i reserveRect{};
        // X87 `fistp` (round-to-nearest), not truncation.
        reserveRect.x0 = static_cast<std::int16_t>(static_cast<int>(std::lrintf(reserveX0)));
        reserveRect.z0 = static_cast<std::int16_t>(static_cast<int>(std::lrintf(reserveZ0)));
        reserveRect.x1 = reserveRect.x0 + static_cast<int>(footprint.mSizeX);
        reserveRect.z1 = reserveRect.z0 + static_cast<int>(footprint.mSizeZ);
        mUnit->ReserveOgridRect(reserveRect);
      }
    }

    return mGuardMoveAnchorPosition;
  }

  /**
   * Resolves the current guard reference world position from guarded-unit,
   * rebuilder queue, or queue-head command lanes.
   */
  moho::math::Vector3f CUnitGuardTask::ResolveGuardReferencePosition()
  {
    if (mUnit == nullptr) {
      return mGuardDirection;
    }

    if (mTrackGuardedUnit) {
      if (Unit* const guardedUnit = mSecondaryUnit.GetObjectPtr(); guardedUnit != nullptr) {
        if (mUnit->IsInCategory("ENGINEER")) {
          return EnsureReservedGuardMoveAnchorPosition();
        }

        if (guardedUnit->GuardFormation != nullptr) {
          if (mUnit->mIsAir) {
            return guardedUnit->GetPosition();
          }
          return mUnit->mInfoCache.mFormationHeadingHint;
        }

        if (guardedUnit->IsMobile()) {
          return mUnit->GetPosition();
        }
      }
    } else if (mUnit->AiBuilder != nullptr && mUnit->IsInCategory("REBUILDER")) {
      return ResolveRebuilderGuardQueueAnchorPosition();
    }

    if (
      CUnitCommandQueue* const commandQueue = mUnit->CommandQueue;
      commandQueue != nullptr && commandQueue->mCommandVec.size() > 0u
    ) {
      if (
        CUnitCommand* const headCommand = commandQueue->mCommandVec[0].GetObjectPtr();
        headCommand != nullptr && mUnit->SimulationRef != nullptr && mUnit->SimulationRef->mMapData != nullptr
      ) {
        SOCellPos commandCell{};
        if (
          const SOCellPos* const headCell = CUnitCommand::GetPosition(headCommand, mUnit, &commandCell);
          headCell != nullptr
        ) {
          const SFootprint& footprint = mUnit->GetFootprint();
          return COORDS_ToWorldPos(
            mUnit->SimulationRef->mMapData,
            *headCell,
            static_cast<ELayer>(footprint.mOccupancyCaps),
            footprint.mSizeX,
            footprint.mSizeZ
          );
        }
      }
    }

    return mGuardDirection;
  }

  /**
   * Returns whether owner distance to the current guard reference position
   * exceeds guarded-footprint threshold plus `extraRange`.
   */
  bool CUnitGuardTask::IsOutsideGuardReferenceRange(
    const float extraRange
  )
  {
    if (mUnit == nullptr) {
      return false;
    }

    float guardedExtentThreshold = 1.0f;
    if (mTrackGuardedUnit) {
      if (Unit* const guardedUnit = mSecondaryUnit.GetObjectPtr(); guardedUnit != nullptr) {
        const SFootprint& guardedFootprint = guardedUnit->GetFootprint();
        guardedExtentThreshold = static_cast<float>(
          std::max(static_cast<int>(guardedFootprint.mSizeX), static_cast<int>(guardedFootprint.mSizeZ))
        );
      }
    }

    const moho::math::Vector3f guardReferencePosition = ResolveGuardReferencePosition();
    const moho::math::Vector3f ownerPosition = mUnit->GetPosition();
    const float deltaX = ownerPosition.x - guardReferencePosition.x;
    const float deltaY = ownerPosition.y - guardReferencePosition.y;
    const float deltaZ = ownerPosition.z - guardReferencePosition.z;
    const float distance = std::sqrt(((deltaX * deltaX) + (deltaZ * deltaZ)) + (deltaY * deltaY));
    return distance > guardedExtentThreshold + extraRange;
  }

  /**
   * Returns whether owner footprint-min cell lies inside one goal rectangle
   * bounds.
   */
  bool CUnitGuardTask::IsOwnerCellInsideGoalBounds(
    const SNavGoal& goal
  ) const
  {
    if (mUnit == nullptr) {
      return false;
    }

    const SFootprint& footprint = mUnit->GetFootprint();
    const moho::math::Vector3f ownerPosition = mUnit->GetPosition();
    const int ownerMinZ = static_cast<int>(std::lrintf(ownerPosition.z - static_cast<float>(footprint.mSizeZ) * 0.5f));
    const int ownerMinX = static_cast<int>(std::lrintf(ownerPosition.x - static_cast<float>(footprint.mSizeX) * 0.5f));

    const std::int16_t ownerCellMinX = static_cast<std::int16_t>(ownerMinX);
    const std::int16_t ownerCellMinZ = static_cast<std::int16_t>(ownerMinZ);
    return goal.minX <= ownerCellMinX && goal.maxX >= ownerCellMinX && goal.minZ <= ownerCellMinZ &&
      goal.maxZ >= ownerCellMinZ;
  }

  /**
   * Compares the primary goal rectangle bounds lanes (`min/max X/Z`) for
   * exact equality.
   */
  bool CUnitGuardTask::IsSameGoalBounds(
    const SNavGoal& lhs,
    const SNavGoal& rhs
  )
  {
    return rhs.minX == lhs.minX && rhs.maxX == lhs.maxX && rhs.minZ == lhs.minZ && rhs.maxZ == lhs.maxZ;
  }

  /**
   * Updates guard-follow movement goal state, including move-target
   * preparation/clamping and navigator-goal submission gates.
   */
  void CUnitGuardTask::UpdateGuardFollowMoveGoal()
  {
    if (mUnit == nullptr || !mUnit->IsMobile()) {
      return;
    }

    Unit* const guardedUnit = mSecondaryUnit.GetObjectPtr();
    const bool engineerWithGuardedUnit = mUnit->IsInCategory("ENGINEER") && guardedUnit != nullptr;
    if (engineerWithGuardedUnit) {
      const moho::math::Vector3f zero = moho::math::Vector3f::Zero();
      const bool guardedUnitMoving =
        guardedUnit->mVarDat.mCurTransform.pos_ != guardedUnit->mVarDat.mLastTransform.pos_;
      const bool hasReservedAnchor = mGuardMoveAnchorPosition != zero;
      const moho::math::Vector3f guardedPosition = guardedUnit->GetPosition();

      float deltaX = 0.0f;
      float deltaZ = 0.0f;
      if (guardedUnitMoving && hasReservedAnchor) {
        deltaX = mGuardMoveAnchorPosition.x - guardedPosition.x;
        deltaZ = mGuardMoveAnchorPosition.z - guardedPosition.z;
      } else {
        const moho::math::Vector3f ownerPosition = mUnit->GetPosition();
        deltaX = ownerPosition.x - guardedPosition.x;
        deltaZ = ownerPosition.z - guardedPosition.z;
      }

      const float guardedDistance = std::sqrt((deltaX * deltaX) + (deltaZ * deltaZ));
      const RUnitBlueprint* const ownerBlueprint = mUnit->GetBlueprint();
      if (ownerBlueprint != nullptr && ownerBlueprint->Economy.MaxBuildDistance * 2.0f > guardedDistance) {
        return;
      }
      // Added in our engine implementation (instant assist): one in build range of a unit that doesn't move stays
      // where it can work, also while there is nothing to assist.
      if (
        ownerBlueprint != nullptr &&
        InstantAssistInRange(*mUnit, *guardedUnit, ownerBlueprint->Economy.MaxBuildDistance)
      ) {
        return;
      }

      if (hasReservedAnchor) {
        mGuardMoveAnchorPosition = zero;
        mUnit->FreeOgridRect();
      }
    }

    moho::math::Vector3f desiredPosition = ResolveGuardReferencePosition();

    scfa::Rect2f guardedSkirt{};
    if (guardedUnit != nullptr) {
      const moho::math::Vector3f guardedPosition = guardedUnit->GetPosition();
      const SCoordsVec2 guardedPos2d{guardedPosition.x, guardedPosition.z};
      guardedSkirt = guardedUnit->GetBlueprint()->GetSkirtRect(guardedPos2d);
    }

    bool clampedToPlayableRect = false;
    const bool skipPrepareMove = mUnit->mIsAir && mUnit->IsInCategory("EXPERIMENTAL");
    const bool useWholeMap = (mUnit->ArmyRef != nullptr) ? mUnit->ArmyRef->UseWholeMap() : false;
    if (!skipPrepareMove && !PrepareMove(0, mUnit, &desiredPosition, &guardedSkirt, useWholeMap)) {
      if (mUnit->SimulationRef != nullptr && mUnit->SimulationRef->mMapData != nullptr) {
        const scfa::Rect2i& playableRect = mUnit->SimulationRef->mMapData->mPlayableRect;
        // The low bound unless greater, then the high bound unless greater, so
        // NaN gives the low bound (std::clamp would keep the NaN).
        const auto clampToBounds = [](const float value, const float low, const float high) {
          const float floored = value > low ? value : low;
          return high > floored ? floored : high;
        };
        desiredPosition.x =
          clampToBounds(desiredPosition.x, static_cast<float>(playableRect.x0), static_cast<float>(playableRect.x1));
        desiredPosition.z =
          clampToBounds(desiredPosition.z, static_cast<float>(playableRect.z0), static_cast<float>(playableRect.z1));
        clampedToPlayableRect = true;
      }
    }

    const SFootprint& footprint = mUnit->GetFootprint();
    SNavGoal proposedGoal{};
    proposedGoal.minX = static_cast<std::int16_t>(
      static_cast<int>(std::lrintf(desiredPosition.x - static_cast<float>(footprint.mSizeX) * 0.5f))
    );
    proposedGoal.minZ = static_cast<std::int16_t>(
      static_cast<int>(std::lrintf(desiredPosition.z - static_cast<float>(footprint.mSizeZ) * 0.5f))
    );
    proposedGoal.maxX = proposedGoal.minX + 1;
    proposedGoal.maxZ = proposedGoal.minZ + 1;

    if (IsOwnerCellInsideGoalBounds(proposedGoal)) {
      return;
    }

    IAiNavigator* const navigator = mUnit->AiNavigator;
    if (navigator == nullptr) {
      return;
    }

    const EAiNavigatorStatus navigatorStatus = navigator->GetStatus();
    if (navigatorStatus == AINAVSTATUS_Thinking) {
      return;
    }

    // A mobile guarded unit is re-followed whatever the navigator is doing
    // (IUnit slot 12, `IsMobile`); otherwise only an idle navigator takes a new
    // goal.
    const Unit* const currentGuardedUnit = mSecondaryUnit.GetObjectPtr();
    const bool guardedUnitMobile = currentGuardedUnit != nullptr && currentGuardedUnit->IsMobile();
    if (!guardedUnitMobile && navigatorStatus != AINAVSTATUS_Idle) {
      return;
    }

    if (
      !IsSameGoalBounds(mGuardGoal, proposedGoal) || clampedToPlayableRect || navigatorStatus != AINAVSTATUS_Steering
    ) {
      navigator->SetGoal(proposedGoal);
      mGuardGoal = proposedGoal;
      mUnit->UpdateSpeedThroughStatus();
    }
  }

  /**
   * Evaluates engineer/pod guard-completion gates from queue-next-command and
   * guarded-unit idle state lanes.
   */
  bool CUnitGuardTask::ShouldAbortGuardForBuilderContext() const
  {
    if (mUnit == nullptr) {
      return false;
    }

    const bool isBuilderLike = mUnit->IsInCategory("ENGINEER") || mUnit->IsInCategory("POD");
    if (!isBuilderLike || mUnit->IsInCategory("REBUILDER")) {
      return false;
    }

    if (mUnit->CommandQueue != nullptr && mUnit->CommandQueue->GetCommandInQueue(1u) != nullptr) {
      return true;
    }

    if (mGuardingConstruction) {
      if (Unit* const guardedUnit = mSecondaryUnit.GetObjectPtr(); guardedUnit != nullptr) {
        if (guardedUnit->IsIdleState()) {
          return true;
        }
      }
    }

    return false;
  }

  /**
   * Tries to dispatch factory-build/upgrade follow-up tasks from owner or
   * guarded-unit build queues for builder-guard lanes.
   */
  void CUnitGuardTask::TryDispatchFactoryOrUpgradeFromGuardQueues()
  {
    if (mUnit == nullptr || mSecondaryUnit.GetObjectPtr() == nullptr) {
      return;
    }

    if (mUnit->IsUnitState(UNITSTATE_Building) || mUnit->IsUnitState(UNITSTATE_Repairing)) {
      return;
    }

    auto tryDispatchOwnerQueueCommand = [this](CUnitCommand* const command) -> bool {
      if (command == nullptr) {
        return false;
      }

      const EUnitCommandType commandType = command->mVarDat.mCmdType;
      if (
        commandType != EUnitCommandType::UNITCOMMAND_BuildFactory &&
        commandType != EUnitCommandType::UNITCOMMAND_Upgrade
      ) {
        return false;
      }

      const RUnitBlueprint* const blueprint = ResolveUnitBlueprintFromCommand(command);
      if (blueprint == nullptr) {
        return false;
      }

      mPrimaryCommandRef.Set(command);
      if (commandType == EUnitCommandType::UNITCOMMAND_BuildFactory) {
        (void)CFactoryBuildTask::Create(this, blueprint, command, nullptr);
      } else {
        (void)CUnitUpgradeTask::Create(this, blueprint);
      }
      return true;
    };

    if (CUnitCommandQueue* const ownerQueue = mUnit->CommandQueue; ownerQueue != nullptr) {
      for (WeakPtr<CUnitCommand>& commandRef : ownerQueue->mCommandVec) {
        if (tryDispatchOwnerQueueCommand(commandRef.GetObjectPtr())) {
          return;
        }
      }
    }

    Unit* const guardedUnit = mSecondaryUnit.GetObjectPtr();
    if (guardedUnit == nullptr || guardedUnit->CommandQueue == nullptr) {
      return;
    }

    CUnitCommandQueue* const guardedQueue = guardedUnit->CommandQueue;
    const std::size_t guardedCommandCount = guardedQueue->mCommandVec.size();
    for (std::size_t index = 0; index < guardedCommandCount; ++index) {
      CUnitCommand* const command = guardedQueue->mCommandVec[index].GetObjectPtr();
      if (command == nullptr || command->mVarDat.mCmdType != EUnitCommandType::UNITCOMMAND_BuildFactory) {
        continue;
      }

      const bool canDispatchSlot = index > 0u || command->mVarDat.mCount > 1 ||
        (guardedCommandCount <= 1u && guardedUnit->mUnitVarDat.mRepeatQueue);
      if (!canDispatchSlot) {
        continue;
      }

      const RUnitBlueprint* const blueprint = ResolveUnitBlueprintFromCommand(command);
      if (blueprint == nullptr || !mUnit->CanBuild(blueprint)) {
        continue;
      }

      if (command->mVarDat.mCount > 1) {
        command->DecreaseCount(1);
      } else if (guardedUnit->mUnitVarDat.mRepeatQueue) {
        command->mVarDat.mCount = command->mVarDat.mMaxCount;
        command->mNeedsUpdate = true;
        (void)guardedQueue->MoveCommandToBackOfQueue(command);
      } else {
        (void)guardedQueue->RemoveCommandFromQueue(command);
      }

      (void)CFactoryBuildTask::Create(this, blueprint, nullptr, guardedUnit);
      return;
    }
  }

  /**
   * Resolves one guard-context structure blueprint and build-cell target from
   * rebuilder queues or guarded-unit build-mobile command lanes.
   */
  const RUnitBlueprint* CUnitGuardTask::TryResolveGuardBuildBlueprint(
    SOCellPos& outBuildCellPos
  )
  {
    if (mUnit == nullptr || mUnit->AiBuilder == nullptr) {
      return nullptr;
    }

    if (mUnit->IsInCategory("REBUILDER")) {
      const RUnitBlueprint* const blueprint = mUnit->AiBuilder->BuilderGetNextRebuildStructure(outBuildCellPos);
      if (blueprint != nullptr) {
        mUnit->AiBuilder->BuilderRemoveRebuildStructure(outBuildCellPos);
      }
      return blueprint;
    }

    EntitySetTemplate<Unit> visitedUnits{};
    Unit* guardedUnit = mSecondaryUnit.GetObjectPtr();
    while (guardedUnit != nullptr) {
      if (visitedUnits.Contains(guardedUnit)) {
        break;
      }

      Unit* const nextGuardedUnit = guardedUnit->GetGuardedUnit();
      if (nextGuardedUnit != nullptr) {
        (void)visitedUnits.Add(guardedUnit);
        guardedUnit = nextGuardedUnit;
        continue;
      }

      CUnitCommandQueue* const commandQueue = guardedUnit->CommandQueue;
      CUnitCommand* const currentCommand = (commandQueue != nullptr) ? commandQueue->GetCurrentCommand() : nullptr;
      if (currentCommand == nullptr || currentCommand->mVarDat.mCmdType != EUnitCommandType::UNITCOMMAND_BuildMobile) {
        break;
      }

      const RUnitBlueprint* const blueprint = ResolveUnitBlueprintFromCommand(currentCommand);
      if (blueprint == nullptr || !mUnit->CanBuild(blueprint) || blueprint->IsMobile()) {
        break;
      }

      const moho::math::Vector3f buildTargetPosition = currentCommand->mTarget.GetTargetPosGun(false);
      outBuildCellPos = blueprint->mFootprint.ToCellPos(buildTargetPosition);
      return blueprint;
    }

    return nullptr;
  }

  /**
   * Converts one resolved build-cell target into world-space placement and
   * dispatches one mobile-build task for `buildBlueprint`.
   */
  void CUnitGuardTask::DispatchMobileBuildTask(
    const RUnitBlueprint* const buildBlueprint,
    const SOCellPos& buildCellPos
  )
  {
    if (
      buildBlueprint == nullptr || mUnit == nullptr || mUnit->SimulationRef == nullptr ||
      mUnit->SimulationRef->mMapData == nullptr
    ) {
      return;
    }

    const moho::math::Vector3f buildWorldPos = COORDS_ToWorldPos(
      mUnit->SimulationRef->mMapData,
      buildCellPos,
      static_cast<ELayer>(buildBlueprint->mFootprint.mOccupancyCaps),
      buildBlueprint->mFootprint.mSizeX,
      buildBlueprint->mFootprint.mSizeZ
    );

    const moho::math::Quaternionf buildOrientation{1.0f, 0.0f, 0.0f, 0.0f};
    const moho::math::Vector3f completionMoveOffset = moho::math::Vector3f::Zero();
    (void)CUnitMobileBuildTask::Create(this, buildBlueprint, buildWorldPos, buildOrientation, completionMoveOffset);
  }

  /**
   * Returns whether owner builder queue already contains a guard command that
   * targets the candidate unit's current world position.
   */
  bool CUnitGuardTask::HasGuardCommandAtUnitPosition(
    const Unit* const candidateUnit
  ) const
  {
    if (candidateUnit == nullptr || mUnit == nullptr || mUnit->AiBuilder == nullptr) {
      return false;
    }

    const moho::math::Vector3f candidatePosition = candidateUnit->GetPosition();
    fa::vector<WeakPtr<CUnitCommand>>& builderQueue = mUnit->AiBuilder->BuilderGetFactoryCommandQueue();
    for (WeakPtr<CUnitCommand>& commandRef : builderQueue) {
      const CUnitCommand* const command = commandRef.GetObjectPtr();
      if (command == nullptr || command->mVarDat.mCmdType != EUnitCommandType::UNITCOMMAND_Guard) {
        continue;
      }

      const moho::math::Vector3f commandTargetPosition =
        const_cast<moho::CAiTarget&>(command->mTarget).GetTargetPosGun(false);
      const float deltaX = commandTargetPosition.x - candidatePosition.x;
      const float deltaZ = commandTargetPosition.z - candidatePosition.z;
      if ((deltaX * deltaX) + (deltaZ * deltaZ) < 0.000001f) {
        return true;
      }
    }

    return false;
  }

  /**
   * Selects one assist/capture candidate unit from guarded focus lanes or
   * nearby guard-area scan lanes for follow-up dispatch.
   */
  Unit* CUnitGuardTask::SelectAssistOrCaptureCandidateUnit()
  {
    if (mUnit == nullptr) {
      return nullptr;
    }

    const bool isRebuilder = mUnit->IsInCategory("REBUILDER");
    const bool isRepairUnit = mUnit->IsInCategory("REPAIR");
    if (!isRebuilder && !isRepairUnit) {
      return nullptr;
    }

    // A tracked lane whose guarded unit is gone drops into the area-scan lane
    // below.
    if (Unit* const guardedUnit = mTrackGuardedUnit ? mSecondaryUnit.GetObjectPtr() : nullptr; guardedUnit != nullptr) {
      if (guardedUnit->mVarDat.mCurTransform.pos_ != guardedUnit->mVarDat.mLastTransform.pos_) {
        return nullptr;
      }

      // The Lua query runs unconditionally, before the health test.
      const bool shieldIsOn = guardedUnit->RunScriptBool("ShieldIsOn");

      if (guardedUnit->mVarDat.mHealth < guardedUnit->mVarDat.mMaxHealth) {
        return guardedUnit;
      }

      const RUnitBlueprint* const guardedBlueprint = guardedUnit->GetBlueprint();
      if (
        guardedBlueprint != nullptr && guardedBlueprint->Physics.FuelUseTime > 1.0f &&
        guardedUnit->mUnitVarDat.mFuelRatio < 1.0f
      ) {
        return guardedUnit;
      }

      if (shieldIsOn && IsShieldWithDamagedFocus(guardedUnit)) {
        return guardedUnit;
      }

      if (!guardedUnit->mUnitVarDat.mIsPaused && guardedUnit->IsUnitState(UNITSTATE_Enhancing)) {
        return guardedUnit;
      }

      // Assist whatever the guarded unit is working on (unless it is
      // reclaiming); a non-unit focus ends the search.
      Unit* siloAssistUnit = guardedUnit;
      if (
        Entity* const focusEntity = guardedUnit->GetFocusEntity();
        focusEntity != nullptr && !guardedUnit->IsUnitState(UNITSTATE_Reclaiming)
      ) {
        Unit* const focusUnit = focusEntity->IsUnit();
        if (focusUnit == nullptr) {
          return nullptr;
        }

        if (focusUnit->ArmyRef != mUnit->ArmyRef || focusUnit->mVarDat.mHealth < focusUnit->mVarDat.mMaxHealth) {
          return focusUnit;
        }

        if (focusUnit->mUnitVarDat.mIsPaused) {
          return nullptr;
        }

        if (focusUnit->IsUnitState(UNITSTATE_Enhancing)) {
          return focusUnit;
        }

        siloAssistUnit = focusUnit;
      }

      if (
        !siloAssistUnit->mUnitVarDat.mIsPaused && siloAssistUnit->AiSiloBuild != nullptr &&
        siloAssistUnit->IsUnitState(UNITSTATE_SiloBuildingAmmo)
      ) {
        return siloAssistUnit;
      }

      return nullptr;
    }

    if (mDisableBestEnemySearch || mDisableReactionState) {
      return nullptr;
    }

    if (mUnit->ArmyRef == nullptr || mUnit->SimulationRef == nullptr || mUnit->SimulationRef->mOGrid == nullptr) {
      return nullptr;
    }

    const RUnitBlueprint* const ownerBlueprint = mUnit->GetBlueprint();
    if (ownerBlueprint == nullptr) {
      return nullptr;
    }

    // Sphere {mGuardDirection, GuardScanRadius}, unit mask 0x100, through
    // COGrid::ForAllEntitiesIterator.
    const moho::math::Sphere3f scanSphere{mGuardDirection, ownerBlueprint->AI.GuardScanRadius};
    scfa::core::FastVectorN<CollisionResult, 10> scanHits{};
    mUnit->SimulationRef->mOGrid->ForAllEntitiesIterator(scanHits, ENTITYTYPE_Unit, scanSphere);

    Unit* bestCandidate = nullptr;
    float bestDistanceSquared = scfa::pInf;
    for (const CollisionResult& hit : scanHits) {
      Unit* const candidate = (hit.sourceEntity != nullptr) ? hit.sourceEntity->IsUnit() : nullptr;
      if (candidate == nullptr || candidate->IsDead() || candidate == mUnit) {
        continue;
      }

      if (candidate->SimulationRef == nullptr || candidate->SimulationRef->mMapData == nullptr) {
        continue;
      }

      if (!candidate->SimulationRef->mMapData->IsWithin(
            candidate->mVarDat.mCurTransform.pos_, 1.0f, mUnit->ArmyRef->UseWholeMap()
          )) {
        continue;
      }

      if (candidate->mVarDat.mCurTransform.pos_ != candidate->mVarDat.mLastTransform.pos_) {
        continue;
      }

      if (candidate->mVarDat.mLayerMask == LAYER_Air) {
        continue;
      }

      if (isRebuilder) {
        if (!HasGuardCommandAtUnitPosition(candidate)) {
          continue;
        }
      } else {
        if (candidate->ArmyRef == nullptr) {
          continue;
        }
        const bool isAllied =
          candidate->ArmyRef == mUnit->ArmyRef || mUnit->ArmyRef->GetAllianceWith(candidate->ArmyRef) == ALLIANCE_Ally;
        if (!isAllied) {
          continue;
        }
      }

      // An unfinished or damaged candidate (or, for rebuilders, a SHIELD whose
      // focus is damaged) is itself the target -- no pause/silo gates, no Lua
      // query.
      Unit* distanceTarget = candidate;
      const bool candidateNeedsWork = candidate->IsBeingBuilt() ||
        candidate->mVarDat.mHealth < candidate->mVarDat.mMaxHealth ||
        (isRebuilder && IsShieldWithDamagedFocus(candidate));
      if (!candidateNeedsWork) {
        // Otherwise the unit it is working on, then its own enhancement or
        // silo-ammo build.
        Entity* const focusEntity = candidate->GetFocusEntity();
        if (Unit* const focusUnit = (focusEntity != nullptr) ? focusEntity->IsUnit() : nullptr; focusUnit != nullptr) {
          distanceTarget = focusUnit;
        } else if (
          !candidate->IsUnitState(UNITSTATE_Enhancing) && !candidate->IsUnitState(UNITSTATE_SiloBuildingAmmo)
        ) {
          continue;
        }
      }

      const float candidateDistanceSquared = DistanceSquared(mUnit->GetPosition(), distanceTarget->GetPosition());
      if (candidateDistanceSquared < bestDistanceSquared) {
        bestDistanceSquared = candidateDistanceSquared;
        bestCandidate = distanceTarget;
      }
    }

    return bestCandidate;
  }

  /**
   * Dispatches allied repair/silo-assist or enemy capture follow-up work for
   * one guard candidate unit.
   */
  void CUnitGuardTask::DispatchAssistOrCaptureTask(
    Unit* const targetUnit
  )
  {
    if (targetUnit == nullptr || mUnit == nullptr) {
      return;
    }

    // The Lua query runs first, for capture targets too.
    const bool shieldIsOn = targetUnit->RunScriptBool("ShieldIsOn");

    const bool isAlliedTarget = mUnit->ArmyRef != nullptr && targetUnit->ArmyRef != nullptr &&
      mUnit->ArmyRef->GetAllianceWith(targetUnit->ArmyRef) == ALLIANCE_Ally;

    if (isAlliedTarget) {
      bool shouldIssueRepairTask = true;
      if (
        targetUnit->mVarDat.mMaxHealth <= targetUnit->mVarDat.mHealth && !targetUnit->IsUnitState(UNITSTATE_Enhancing)
      ) {
        shouldIssueRepairTask = shieldIsOn && IsShieldWithDamagedFocus(targetUnit);
      }

      // Children are parented to the guard task itself.
      if (shouldIssueRepairTask) {
        (void)moho::CUnitRepairTask::Allocate(this, targetUnit, false);
      } else if (targetUnit->AiSiloBuild != nullptr && targetUnit->IsUnitState(UNITSTATE_SiloBuildingAmmo)) {
        (void)moho::CUnitRepairTask::Allocate(this, targetUnit, true);
      }
      return;
    }

    CAiTarget targetPayload{};
    (void)targetPayload.UpdateTarget(static_cast<Entity*>(targetUnit));
    // Capture is parented to the guard task itself.
    (void)CUnitCaptureTask::Create(this, &targetPayload);
  }

  /**
   * Builds one target payload for `enemy` and dispatches an attack-target task
   * bound to this guard task's command-dispatch lane.
   */
  void CUnitGuardTask::SetEnemy(
    Entity* const enemy
  )
  {
    if (enemy == nullptr) {
      return;
    }

    CAiTarget targetPayload{};
    (void)targetPayload.UpdateTarget(enemy);
    // The parent is the guard task itself, not the dispatch.
    (void)CAttackTargetTask::CreateRespectFormation(this, &targetPayload, nullptr, false);
  }

  /**
   * Builds one target payload for `targetEntity` and dispatches a reclaim task
   * through this guard task's command-dispatch lane.
   */
  void CUnitGuardTask::IssueReclaimTaskForEntity(
    Entity* const targetEntity
  )
  {
    if (targetEntity == nullptr) {
      return;
    }

    CAiTarget targetPayload{};
    (void)targetPayload.UpdateTarget(targetEntity);
    // The parent is the guard task itself, not the dispatch.
    IssueReclaimTask(this, targetPayload);
  }

  /**
   * Returns the guarded unit's reclaim focus entity when this guard owner is
   * reclaim-capable and the guarded unit is actively reclaiming.
   */
  Entity* CUnitGuardTask::ResolveGuardedReclaimFocusEntity() const
  {
    if (!mTrackGuardedUnit || mUnit == nullptr || mUnit->AiBuilder == nullptr || !mUnit->IsInCategory("RECLAIM")) {
      return nullptr;
    }

    Unit* const guardedUnit = mSecondaryUnit.GetObjectPtr();
    if (guardedUnit == nullptr || !guardedUnit->IsUnitState(UNITSTATE_Reclaiming)) {
      return nullptr;
    }

    return guardedUnit->GetFocusEntity();
  }

  /**
   * Uses the owner's attacker interface to pick the best enemy in guard-scan range and clears any cached guard-move
   * reservation direction when a new enemy target is acquired.
   */
  Entity* CUnitGuardTask::GetBestEnemy()
  {
    Unit* const unit = mUnit;
    if (unit == nullptr || unit->AiAttacker == nullptr || mDisableBestEnemySearch || mDisableReactionState) {
      return nullptr;
    }

    const RUnitBlueprint* const blueprint = unit->GetBlueprint();
    const float guardScanRadius = (blueprint != nullptr) ? blueprint->AI.GuardScanRadius : 0.0f;

    CAiAttackerImpl* const attacker = unit->AiAttacker;
    UnitWeapon* const primaryWeapon = attacker->GetPrimaryWeapon();
    Entity* const bestEnemy = attacker->FindBestEnemy(primaryWeapon, &unit->mBlipsInRange, guardScanRadius, false);
    if (bestEnemy == nullptr) {
      return nullptr;
    }

    // A new enemy drops the reserved guard-move anchor and its ogrid
    // reservation, so the next follow move re-anchors.
    const moho::math::Vector3f zero = moho::math::Vector3f::Zero();
    if (mGuardMoveAnchorPosition != zero) {
      mGuardMoveAnchorPosition = zero;
      unit->FreeOgridRect();
    }
    return bestEnemy;
  }

  /**
   * Marks owner unit move-abort state flag and forwards one navigator abort
   * call when a navigator lane is present.
   */
  void CUnitGuardTask::AbortMove()
  {
    if (mUnit == nullptr) {
      return;
    }

    SIM_SharedWrite(mUnit->mUnitVarDat.mUnitStates, mUnit->mUnitVarDat.mUnitStates | kUnitStateMoveAbortMask);

    if (IAiNavigator* const navigator = mUnit->AiNavigator; navigator != nullptr) {
      navigator->AbortMove();
    }
  }

  /**
   * Advances one guard-task tick: reconciles linked command ownership lanes, refreshes guarded-unit state, dispatches
   * follow-up guard subtasks (refuel/ferry/build/combat/reclaim/assist), and updates move-goal steering state.
   */
  int CUnitGuardTask::Execute()
  {
    if (mUnit == nullptr) {
      return -1;
    }

    if (CUnitCommand* const primaryCommand = mPrimaryCommandRef.GetObjectPtr(); primaryCommand != nullptr) {
      if (mLinkResult == static_cast<EAiResult>(1)) {
        if (primaryCommand->mVarDat.mCount <= 1) {
          if (
            mUnit->mUnitVarDat.mRepeatQueue &&
            primaryCommand->mVarDat.mCmdType == EUnitCommandType::UNITCOMMAND_BuildFactory
          ) {
            primaryCommand->mVarDat.mCount = primaryCommand->mVarDat.mMaxCount;
            primaryCommand->mNeedsUpdate = true;
            if (mUnit->CommandQueue != nullptr) {
              (void)mUnit->CommandQueue->MoveCommandToBackOfQueue(primaryCommand);
            }
          } else if (mUnit->CommandQueue != nullptr) {
            (void)mUnit->CommandQueue->RemoveCommandFromQueue(primaryCommand);
          }
        } else {
          primaryCommand->DecreaseCount(1);
        }
      }

      mPrimaryCommandRef.UnlinkFromOwnerChain();
    }

    const Unit* const previousGuardedUnit = mSecondaryUnit.GetObjectPtr();
    const Unit* const currentGuardedUnit = mUnit->GetGuardedUnit();
    if (previousGuardedUnit != currentGuardedUnit) {
      mSecondaryUnit.Set(mUnit->GetGuardedUnit());

      CUnitCommand* const linkedCommand = mCommandRef.GetObjectPtr();
      Unit* const newGuardedUnit = mSecondaryUnit.GetObjectPtr();
      if (linkedCommand != nullptr && newGuardedUnit != nullptr && mUnit->CommandQueue != nullptr) {
        const int commandIndex = mUnit->CommandQueue->FindCommandIndex(linkedCommand->mConstDat.cmd);
        UpdateQueuedCommandTarget(mUnit->CommandQueue, commandIndex, newGuardedUnit);
      }
    }

    SIM_SharedWrite(mUnit->mUnitVarDat.mUnitStates, mUnit->mUnitVarDat.mUnitStates & ~kUnitStateMoveAbortMask);

    Unit* const guardedUnit = mSecondaryUnit.GetObjectPtr();
    if (mTrackGuardedUnit) {
      if (guardedUnit == nullptr || guardedUnit->IsDead() || guardedUnit->DestroyQueued()) {
        return -1;
      }

      if (guardedUnit->IsUnitState(UNITSTATE_Attached) && !guardedUnit->IsBeingBuilt()) {
        return -1;
      }
    }

    if (mRefreshGuardedUnitFromNearby) {
      EntitySetTemplate<Unit> visitedUnits{};
      // The chain walk starts from the owner unit, so an
      // assisting factory with its own build orders resolves to itself and the
      // guard target flips back each tick.
      mSecondaryUnit.Set(ResolveGuardCommandSourceUnit(mUnit, visitedUnits));
    }

    if (mTrackGuardedUnit) {
      if (Unit* const refreshedGuardedUnit = mSecondaryUnit.GetObjectPtr(); refreshedGuardedUnit != nullptr) {
        mGuardDirection = refreshedGuardedUnit->GetPosition();
        mUnit->GuardedPos = mGuardDirection;
      }
    }

    const RUnitBlueprint* const ownerBlueprint = mUnit->GetBlueprint();
    const float guardScanRadius = (ownerBlueprint != nullptr) ? ownerBlueprint->AI.GuardScanRadius : 0.0f;

    switch (mTaskState) {
    case TASKSTATE_Preparing: {
      const SFootprint& footprint = mUnit->GetFootprint();
      const moho::math::Vector3f moveAnchorPosition = EnsureReservedGuardMoveAnchorPosition();
      const SOCellPos moveTargetCell = footprint.ToCellPos(moveAnchorPosition);
      NewMoveTask(SNavGoal(moveTargetCell), mCommandTask, 0, nullptr, 0);
      mTaskState = TASKSTATE_Waiting;
      break;
    }

    case TASKSTATE_Waiting:
      mUnit->FreeOgridRect();
      mTaskState = TASKSTATE_Processing;
      break;

    case TASKSTATE_Starting:
      if (IsOutsideGuardReferenceRange(guardScanRadius * 0.5f)) {
        UpdateGuardFollowMoveGoal();
      } else {
        mTaskState = TASKSTATE_Processing;
      }
      break;

    case TASKSTATE_Processing: {
      // The same refuel/repair platform search the patrol task runs
      // (`Unit::FindPlatform`), not just an already-assigned platform.
      if (Unit* const platform = mUnit->FindPlatform(); platform != nullptr) {
        if (IAiTransport* const transport = platform->AiTransport; transport != nullptr) {
          transport->TransportResetReservation();
        }
        AbortMove();
        if (mCommandTask != nullptr) {
          static_cast<IAiCommandDispatchImpl*>(mCommandTask)->IssueRefuelTask(platform);
        }
        break;
      }

      const Unit* const activeGuardedUnit = mSecondaryUnit.GetObjectPtr();
      bool shouldDispatchFerryTask = mPreferTransportRefuel;
      if (!shouldDispatchFerryTask && mAllowFerryBeaconRedirect && activeGuardedUnit != nullptr) {
        shouldDispatchFerryTask = activeGuardedUnit->IsInCategory("FERRYBEACON");
      }

      if (shouldDispatchFerryTask) {
        AbortMove();
        (void)CUnitFerryTask::Create(mCommandTask, mSecondaryUnit.GetObjectPtr());
        break;
      }

      if (mRefreshGuardedUnitFromNearby) {
        AbortMove();
        TryDispatchFactoryOrUpgradeFromGuardQueues();
        break;
      }

      if (Entity* const bestEnemy = GetBestEnemy(); bestEnemy != nullptr) {
        AbortMove();
        SetEnemy(bestEnemy);
        mTaskState = TASKSTATE_Starting;
        break;
      }

      SOCellPos buildCellPos{};
      if (
        const RUnitBlueprint* const buildBlueprint = TryResolveGuardBuildBlueprint(buildCellPos);
        buildBlueprint != nullptr
      ) {
        mGuardMoveAnchorPosition = moho::math::Vector3f::Zero();
        AbortMove();
        DispatchMobileBuildTask(buildBlueprint, buildCellPos);
        break;
      }

      if (Entity* const reclaimEntity = ResolveGuardedReclaimFocusEntity(); reclaimEntity != nullptr) {
        AbortMove();
        IssueReclaimTaskForEntity(reclaimEntity);
        break;
      }

      if (Unit* const assistCandidate = SelectAssistOrCaptureCandidateUnit(); assistCandidate != nullptr) {
        AbortMove();
        DispatchAssistOrCaptureTask(assistCandidate);
        break;
      }

      if (ShouldAbortGuardForBuilderContext()) {
        return -1;
      }

      UpdateGuardFollowMoveGoal();
      break;
    }

    default:
      break;
    }

    if ((!mDisableReactionState && !mDisableBestEnemySearch) || mSecondaryUnit.GetObjectPtr() == nullptr) {
      return TASKSTATE_7;
    }

    return 1;
  }
} // namespace moho
