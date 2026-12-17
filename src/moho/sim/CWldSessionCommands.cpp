// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
#include "moho/sim/CWldSessionPrivate.h"
#include "moho/sim/PlannedFactoryProxy.h"
#include "moho/sim/ScriptOrderRoute.h"

#include <utility>

namespace moho
{
  namespace
  {

    /// `SCommandModeData::mModifiers` bit lanes.
    enum ECommandModeModifier : std::int32_t
    {
      /// Append to the existing command queue instead of replacing it.
      COMMODMOD_Queue = 0x1,
      /// Force the formation ("form") variant of the issued command.
      COMMODMOD_Formation = 0x2,
      /// Turn a plain move order into an aggressive-move order.
      COMMODMOD_AttackMove = 0x4,
    };
  } // namespace
} // namespace moho

namespace moho
{
  // Address lanes:
  // as process-global convar-backed toggles used by selection paths.
  bool ui_DebugAltClick = false;
  namespace
  {

    /** Resolves the entity a command-mode drag snapshot is hovering. */
    [[nodiscard]] UserEntity* DecodeHoveredDragEntity(
      const MouseInfo& cursor
    ) noexcept
    {
      UserEntity* const entity = cursor.HoveredEntity();
      if (entity == nullptr || entity->mMarkedForDeletion != 0u) {
        return nullptr;
      }
      return entity;
    }

    void RemoveUnitIfPresent(
      fa::vector<UserUnit*>& units,
      const UserUnit* const unit
    )
    {
      fa::vector<UserUnit*> filteredUnits{};
      filteredUnits.reserve(units.size());
      for (UserUnit* const candidate : units) {
        if (candidate != unit) {
          filteredUnits.push_back(candidate);
        }
      }
      units = filteredUnits;
    }

    /**
     * Returns true when at least one live entity in the current selection is in
     * the `TELEPORTATION` category.
     */
    [[nodiscard]] bool SelectionContainsTeleportationUnit(
      WeakSet<UserEntity>& selection
    )
    {
      fa::string teleportationCategory("TELEPORTATION");
      for (UserEntity* const entity : selection) {
        if (entity != nullptr && entity->IsInCategory(teleportationCategory)) {
          return true;
        }
      }

      return false;
    }

    /**
     * Returns true when the dragged command is an attack/form-attack command
     * and no live selected user-unit already has that command helper queued.
     */
    [[nodiscard]] bool CanStartCoordinatedAttack(
      CWldSession& session,
      const CmdId commandId
    )
    {
      UserCommandIssueHelper* const helper = FindCommandIssueHelperInSession(&session, commandId);
      if (helper == nullptr) {
        return false;
      }

      const EUnitCommandType commandType = ResolveCommandIssueHelperCommandType(*helper);
      if (
        commandType != EUnitCommandType::UNITCOMMAND_Attack && commandType != EUnitCommandType::UNITCOMMAND_FormAttack
      ) {
        return false;
      }

      WeakSet<UserEntity>& selection = session.mSelection;
      for (UserEntity* const entity : selection) {
        UserUnit* const userUnit = entity != nullptr ? entity->IsUserUnit() : nullptr;
        IUnit* const iunit = GetIUnitBridge(userUnit);
        if (userUnit != nullptr && iunit != nullptr && !iunit->IsDead() && !iunit->DestroyQueued()) {
          UserCommandQueue* const manager = userUnit->GetCommandQueue();
          if (UserUnitManagerContainsCommandIssueHelper(manager, helper)) {
            return false;
          }
        }
      }

      return true;
    }

    /**
     * Tests whether a just-issued Move/FormMove drag command (`helper`) may be silently restarted in place as
     * Patrol/FormPatrol instead of being queued as a brand-new order.
     */
    [[nodiscard]] bool CanRestartMoveCommandAsPatrol(
      WeakSet<UserEntity>& selection,
      UserCommandIssueHelper* const helper
    )
    {
      if (helper == nullptr) {
        return false;
      }

      const EUnitCommandType commandType = ResolveCommandIssueHelperCommandType(*helper);
      if (
        selection.Empty() ||
        (commandType != EUnitCommandType::UNITCOMMAND_Move && commandType != EUnitCommandType::UNITCOMMAND_FormMove)
      ) {
        return false;
      }

      const fa::string podCategory("POD");

      for (UserEntity* const entity : selection) {
        UserUnit* const userUnit = entity != nullptr ? entity->IsUserUnit() : nullptr;
        IUnit* const iunit = GetIUnitBridge(userUnit);

        if (userUnit != nullptr && iunit != nullptr && !iunit->IsDead() && !iunit->DestroyQueued()) {
          UserCommandQueue* const manager = userUnit->GetCommandQueue();
          if (manager != nullptr) {
            if (userUnit->IsInCategory(podCategory)) {
              return false;
            }

            if (
              GetUserUnitManagerQueueSize(manager) <= 1 || GetUserUnitManagerQueueTailHelperRaw(manager) == helper ||
              !UserUnitManagerContainsCommandIssueHelper(manager, helper)
            ) {
              return false;
            }

            if (!UserUnitManagerQueueHasUniformCommandType(manager, commandType)) {
              return false;
            }
          }
        }
      }

      return true;
    }

    /** Companion to `CanRestartMoveCommandAsPatrol`, invoked only once that gate has confirmed the restart is safe. */
    void RestartMoveCommandAsPatrol(
      WeakSet<UserEntity>& selection,
      UserCommandIssueHelper* const helper
    )
    {
      const EUnitCommandType originalCommandType = ResolveCommandIssueHelperCommandType(*helper);
      const EUnitCommandType restartCommandType = (originalCommandType == EUnitCommandType::UNITCOMMAND_Move)
        ? EUnitCommandType::UNITCOMMAND_Patrol
        : EUnitCommandType::UNITCOMMAND_FormPatrol;

      for (UserEntity* const entity : selection) {
        UserUnit* const userUnit = entity != nullptr ? entity->IsUserUnit() : nullptr;
        IUnit* const iunit = GetIUnitBridge(userUnit);

        if (userUnit != nullptr && iunit != nullptr && !iunit->IsDead() && !iunit->DestroyQueued()) {
          if (UserCommandQueue* const manager = userUnit->GetCommandQueue(); manager != nullptr) {
            RestartQueuedCommandsFromHelper(manager, helper, originalCommandType, restartCommandType);
          }
        }
      }
    }

    /**
     * Scans the live selection for eligible `UserUnit`s (`IsUserUnit`, has a command queue, not dead, not
     * destroy-queued), accumulating their live `IUnit::GetPosition()` into `outAnchor` for a running average.
     */
    [[nodiscard]] bool ResolveGroupMoveAnchorOrDetectPatrol(
      WeakSet<UserEntity>& selection,
      moho::math::Vector3f& outAnchor,
      const bool skipPatrolCheck
    )
    {
      outAnchor = moho::math::Vector3f::Zero();

      std::int32_t eligibleCount = 0;
      moho::math::Vector3f anchorOverride = moho::math::Vector3f::Zero();

      for (UserEntity* const entity : selection) {
        UserUnit* const userUnit = entity != nullptr ? entity->IsUserUnit() : nullptr;

        if (userUnit != nullptr) {
          if (UserCommandQueue* const manager = userUnit->GetCommandQueue(); manager != nullptr) {
            IUnit* const iunit = GetIUnitBridge(userUnit);
            if (iunit != nullptr && !iunit->IsDead() && !iunit->DestroyQueued()) {
              ++eligibleCount;
              const moho::math::Vector3f& position = iunit->GetPosition();
              outAnchor.x += position.x;
              outAnchor.y += position.y;
              outAnchor.z += position.z;

              if (!skipPatrolCheck) {
                UserCommandIssueHelper* lastHelper = GetUserUnitManagerLastQueuedHelper(manager);
                if (!iunit->IsMobile()) {
                  if (
                    UserCommandQueue* const factoryManager = userUnit->GetFactoryCommandQueue();
                    factoryManager != nullptr
                  ) {
                    lastHelper = GetUserUnitManagerLastQueuedHelper(factoryManager);
                  }
                }

                if (lastHelper != nullptr) {
                  const EUnitCommandType lastCommandType = ResolveCommandIssueHelperCommandType(*lastHelper);
                  if (
                    lastCommandType == EUnitCommandType::UNITCOMMAND_Patrol ||
                    lastCommandType == EUnitCommandType::UNITCOMMAND_FormPatrol
                  ) {
                    return true;
                  }

                  if (
                    const moho::math::Vector3f resolvedAnchor = ResolveCommandGraphAnchorWorldPosition(*lastHelper);
                    IsValidVector3f(resolvedAnchor)
                  ) {
                    anchorOverride = resolvedAnchor;
                  }
                }
              }
            }
          }
        }
      }

      if (const moho::math::Vector3f zero = moho::math::Vector3f::Zero(); anchorOverride != zero) {
        outAnchor = anchorOverride;
        return false;
      }

      if (eligibleCount > 0) {
        const float invCount = 1.0f / static_cast<float>(eligibleCount);
        outAnchor.x *= invCount;
        outAnchor.y *= invCount;
        outAnchor.z *= invCount;
      }

      return false;
    }

    /**
     * Ferry-command sibling of `ResolveGroupMoveAnchorOrDetectPatrol`. Scans the live selection for eligible
     * `UserUnit`s (`IsUserUnit`, has a command queue, not dead, not destroy-queued).
     */
    [[nodiscard]] bool ResolveGroupFerryAnchorOrDetectFerry(
      WeakSet<UserEntity>& selection,
      moho::math::Vector3f& outAnchor
    )
    {

      std::int32_t eligibleCount = 0;
      bool allFerrying = true;

      for (UserEntity* const entity : selection) {
        UserUnit* const userUnit = entity != nullptr ? entity->IsUserUnit() : nullptr;

        if (userUnit != nullptr) {
          if (UserCommandQueue* const manager = userUnit->GetCommandQueue(); manager != nullptr) {
            IUnit* const iunit = GetIUnitBridge(userUnit);
            if (iunit != nullptr && !iunit->IsDead() && !iunit->DestroyQueued()) {
              ++eligibleCount;

              UserCommandIssueHelper* const lastHelper = GetUserUnitManagerLastQueuedHelper(manager);
              if (lastHelper != nullptr) {
                const moho::math::Vector3f anchor = ResolveCommandGraphAnchorWorldPosition(*lastHelper);
                outAnchor.x += anchor.x;
                outAnchor.y += anchor.y;
                outAnchor.z += anchor.z;

                if (ResolveCommandIssueHelperCommandType(*lastHelper) != EUnitCommandType::UNITCOMMAND_Ferry) {
                  allFerrying = false;
                }
              } else {
                const moho::math::Vector3f& position = iunit->GetPosition();
                outAnchor.x += position.x;
                outAnchor.y += position.y;
                outAnchor.z += position.z;
                allFerrying = false;
              }
            }
          }
        }
      }

      if (eligibleCount > 0) {
        const float invCount = 1.0f / static_cast<float>(eligibleCount);
        outAnchor.x *= invCount;
        outAnchor.y *= invCount;
        outAnchor.z *= invCount;
      }

      return allFerrying;
    }

    /**
     * Returns the already-queued command-issue helper (if any) whose blueprint pointer exactly matches
     * `candidateBlueprint` AND whose own command-graph anchor world position snaps to the same footprint cell as.
     */
    [[nodiscard]] UserCommandIssueHelper* FindColocatedQueuedBuildOrder(
      WeakSet<UserEntity>& selection,
      const moho::math::Vector3f& dragPosition,
      const REntityBlueprint* const candidateBlueprint
    )
    {
      if (selection.Size() != 1) {
        return nullptr;
      }

      UserEntity* const entity = *selection.begin();
      UserUnit* const userUnit = entity->IsUserUnit();
      if (userUnit == nullptr) {
        return nullptr;
      }

      UserCommandQueue* const manager = userUnit->GetCommandQueue();
      if (manager == nullptr) {
        return nullptr;
      }

      IUnit* const iunit = GetIUnitBridge(userUnit);
      if (iunit == nullptr || iunit->IsDead() || iunit->DestroyQueued()) {
        return nullptr;
      }

      return FindColocatedQueuedBuildOrderInManager(manager, dragPosition, candidateBlueprint);
    }

    /**
     * Splits the live entities of `source` into `rallyPointSet` (entities in the "RALLYPOINT" category) and `otherSet`
     * (everything else).
     */
    void SplitSelectionByRallyPointCategory(
      WeakSet<UserEntity>& source,
      WeakSet<UserEntity>& rallyPointSet,
      WeakSet<UserEntity>& otherSet
    )
    {
      const fa::string rallyPointCategory("RALLYPOINT");

      for (UserEntity* const entity : source) {
        if (entity->IsInCategory(rallyPointCategory)) {
          (void)rallyPointSet.Add(entity);
        } else {
          (void)otherSet.Add(entity);
        }
      }
    }

    /** Splits the live, mobile (`IUnit::IsMobile()`). */
    void SplitSelectionForFerryCommand(
      WeakSet<UserEntity>& source,
      WeakSet<UserEntity>& airTransportSet,
      WeakSet<UserEntity>& landUnitSet
    )
    {
      const fa::string transportationCategory("TRANSPORTATION");
      const fa::string airCategory("AIR");
      const fa::string airStagingCategory("AIRSTAGINGPLATFORM");
      const fa::string landCategory("LAND");

      for (UserEntity* const entity : source) {
        UserUnit* const userUnit = entity != nullptr ? entity->IsUserUnit() : nullptr;
        IUnit* const iunit = GetIUnitBridge(userUnit);

        if (userUnit != nullptr && iunit != nullptr && iunit->IsMobile()) {
          const bool isAirTransport = entity->IsInCategory(transportationCategory) &&
            (entity->IsInCategory(airCategory) || entity->IsInCategory(airStagingCategory));

          if (isAirTransport) {
            (void)airTransportSet.Add(entity);
          } else if (entity->IsInCategory(landCategory)) {
            (void)landUnitSet.Add(entity);
          }
        }
      }
    }

    /**
     * Splits the live `UserUnit` entities of `source` by the "REBUILDER" category: units in that category go into
     * `rebuilderSet`, every other `UserUnit` goes into `nonRebuilderSet`.
     */
    void SplitSelectionByRebuilderCategory(
      WeakSet<UserEntity>& source,
      WeakSet<UserEntity>& nonRebuilderSet,
      WeakSet<UserEntity>& rebuilderSet
    )
    {
      const fa::string rebuilderCategory("REBUILDER");

      for (UserEntity* const entity : source) {
        UserUnit* const userUnit = entity != nullptr ? entity->IsUserUnit() : nullptr;

        if (userUnit != nullptr) {
          if (userUnit->IsInCategory(rebuilderCategory)) {
            (void)rebuilderSet.Add(entity);
          } else {
            (void)nonRebuilderSet.Add(entity);
          }
        }
      }
    }

    /**
     * Splits the live `UserUnit` entities of `source` for an attack-move- to-ground drag: units that are both mobile
     * (`IUnit::IsMobile()`) and set to `FIRESTATE_ReturnFire` go into `aggressiveMoveSet` (eligible for.
     */
    void SplitSelectionForAggressiveMove(
      WeakSet<UserEntity>& source,
      WeakSet<UserEntity>& aggressiveMoveSet,
      WeakSet<UserEntity>& otherSet
    )
    {
      for (UserEntity* const entity : source) {
        UserUnit* const userUnit = entity != nullptr ? entity->IsUserUnit() : nullptr;

        if (userUnit != nullptr) {
          IUnit* const iunit = GetIUnitBridge(userUnit);
          const bool eligible =
            iunit != nullptr && iunit->IsMobile() && userUnit->mUnitVarDat.mFireState == FIRESTATE_ReturnFire;

          if (eligible) {
            (void)aggressiveMoveSet.Add(entity);
          } else {
            (void)otherSet.Add(entity);
          }
        }
      }
    }

    /**
     * Whether `candidateUnit` belongs to the helper's command, reading the unconfirmed local edits first: walking
     * `mLocalQueue` from the back.
     */
    [[nodiscard]] bool IsCandidateExcludedByCachedRelation(
      const UserCommandIssueHelper& helper,
      UserUnit* const candidateUnit
    ) noexcept
    {
      for (std::size_t index = helper.mLocalQueue.size(); index != 0u; --index) {
        const UserCommandIssueLocalEvent& event = helper.mLocalQueue[index - 1u];
        if (event.mType != ECommandIssueEvent::SelectUnit && event.mType != ECommandIssueEvent::DeselectUnit) {
          continue;
        }

        const bool listed = event.mUnits.Find(candidateUnit) != event.mUnits.end();
        if (!listed) {
          continue;
        }
        return event.mType == ECommandIssueEvent::SelectUnit;
      }

      for (const EntId entityId : helper.mVariableData.mEntIds) {
        if (static_cast<std::uint32_t>(entityId) == candidateUnit->mParams.mEntityId) {
          return true;
        }
      }
      return false;
    }
  } // namespace

  /**
   * The click-and-drag command redirect keystone both `UICommandDragger:: DragMove` and `DragRelease`
   * (UiRuntimeTypes.h/.cpp) funnel into.
   */
  void ProcessCommandDrag(
    const moho::math::Vector3f& mouse,
    UICommandGraph& graph,
    const CmdId cmdId,
    const bool released
  )
  {
    CommandManager* const commandManager = graph.mSession->mCommandManager;

    UserCommandIssueHelper* helper = nullptr;
    if (const auto found = commandManager->mCommands.find(cmdId); found != commandManager->mCommands.end()) {
      helper = found->second;
    }
    if (helper == nullptr) {
      if (!IsValidVector3f(mouse) || graph.mSession == nullptr) {
        return;
      }
      const STIMap* const map = (graph.mSession->mWldMap && graph.mSession->mWldMap->mTerrainRes)
        ? graph.mSession->mWldMap->mTerrainRes->mMap
        : nullptr;
      moho::math::Vector3f clampedPos = mouse;
      if (map != nullptr) {
        clampedPos.x = std::clamp(
          clampedPos.x, static_cast<float>(map->mPlayableRect.x0 + 1), static_cast<float>(map->mPlayableRect.x1 - 1)
        );
        clampedPos.z = std::clamp(
          clampedPos.z, static_cast<float>(map->mPlayableRect.z0 + 1), static_cast<float>(map->mPlayableRect.z1 - 1)
        );
        if (const auto* const terrainRes = graph.mSession->mWldMap->mTerrainRes; terrainRes != nullptr) {
          if (const CHeightField* const hf = terrainRes->GetHeightField()) {
            clampedPos.y = hf->GetElevation(clampedPos.x, clampedPos.z);
          }
        }
      }
      if (UserUnit::UpdateTransportPreOrderPositionById(cmdId, clampedPos)) {
        graph.UpdatePreOrderBuildMeshes();
      }
      return;
    }

    if (!IsValidVector3f(mouse)) {
      return;
    }

    // mMapAB0's draw-node hash is keyed by the helper's own pointer identity,
    // not its command id (this function's own call passes &result where result
    // held the helper pointer's raw value).

    bool suppressDispatch = false;
    if (graph.mMapAB0.count(helper) != 0) {
      UICommandGraph::UICommandGraphDrawNode* const drawNode = &graph.mMapAB0[helper];

      drawNode->mPositionSum = mouse;
      drawNode->mWeight = 1.0f;

      if (
        drawNode->mHasResolvedPosition != 0 &&
        ResolveCommandIssueHelperCommandType(*helper) == static_cast<EUnitCommandType>(8)
      ) {
        if (
          const REntityBlueprint* const genericBlueprint = helper->mConstantData.blueprint; genericBlueprint != nullptr
        ) {
          if (
            const RUnitBlueprint* const unitBlueprint = genericBlueprint->IsUnitBlueprint(); unitBlueprint != nullptr
          ) {
            const float inverseWeight = 1.0f / drawNode->mWeight;
            const SCoordsVec2 buildCenter{
              drawNode->mPositionSum.x * inverseWeight, drawNode->mPositionSum.z * inverseWeight
            };
            SOccupationResult buildInfo{};
            const bool canBuild =
              USERUNIT_CanBeBuiltAt(*graph.mSession, unitBlueprint, buildCenter, false, &buildInfo, helper);
            drawNode->mIsVisible = (canBuild || !graph.mSession->mShowInvalidBuildPlacementPreview) ? 1u : 0u;
          }
        }
      }

      const bool wasInvalidPlacement = (drawNode->mIsVisible == 0);
      drawNode->mHasResolvedPosition = released ? 0u : 1u;
      if (wasInvalidPlacement && released) {
        suppressDispatch = true;
      }
    }

    if (!released || suppressDispatch) {
      return;
    }

    // The playable-rect clamp runs once, here, ahead of all three dispatch
    // arms, and every later read (the distance loop's `result`, the
    // factory arm's `ToCellPos` input, and the default arm's position target)
    // is of the clamped vector, never of the raw mouse. Clamping only inside
    // the default arm let the other two arms act on an off-map cursor.
    const STIMap* const map = graph.mSession->mWldMap->mTerrainRes->mMap;
    moho::math::Vector3f clampedPos = mouse;
    clampedPos.x = std::clamp(
      clampedPos.x, static_cast<float>(map->mPlayableRect.x0 + 1), static_cast<float>(map->mPlayableRect.x1 - 1)
    );
    clampedPos.z = std::clamp(
      clampedPos.z, static_cast<float>(map->mPlayableRect.z0 + 1), static_cast<float>(map->mPlayableRect.z1 - 1)
    );

    if (UserEntity* const cachedTargetEntity = ResolveCommandTargetEntity(*helper); cachedTargetEntity != nullptr) {
      // Cached-target reacquire: search nearby collected entities for the
      // closest live unit sharing the cached target's army.
      scfa::fastvector<UserEntity*> candidates{};
      auto* const spatialDb = graph.mSession->GetEntitySpatialDbStorage();
      (void)spatialDb->Collect(candidates, ENTITYTYPE_Unit);

      UserEntity* closest = nullptr;
      float closestDistanceSq = scfa::pInf;
      for (UserEntity* const candidate : candidates) {
        if (candidate == nullptr || candidate->IsBeingBuilt()) {
          continue;
        }

        if (UserUnit* const candidateUnit = candidate->IsUserUnit(); candidateUnit != nullptr) {
          if (IsCandidateExcludedByCachedRelation(*helper, candidateUnit)) {
            continue;
          }
        }

        if (candidate->mArmy != cachedTargetEntity->mArmy) {
          continue;
        }

        const moho::math::Vector3f& candidatePos = candidate->mVariableData.mCurTransform.pos_;
        const float deltaX = clampedPos.x - candidatePos.x;
        const float deltaZ = clampedPos.z - candidatePos.z;
        const float distanceSq = (deltaX * deltaX) + (deltaZ * deltaZ);
        if (distanceSq < closestDistanceSq) {
          closestDistanceSq = distanceSq;
          closest = candidate;
        }
      }

      if (closest != nullptr) {
        const UserTarget entityTarget(closest);
        ISSUE_SetCommandTarget(helper, entityTarget);
      }
      return;
    }

    const REntityBlueprint* const genericBlueprint = helper->mConstantData.blueprint;
    if (
      ResolveCommandIssueHelperCommandType(*helper) == static_cast<EUnitCommandType>(8) && genericBlueprint != nullptr
    ) {
      // Factory-build command: re-snap the dropped cursor onto the
      // blueprint's own footprint grid.
      //
      // The blueprint's inline `mFootprint` is copied into
      // a stack `SFootprint`; there is no reflection upcast and no
      // `Physics.ResolvedFootprint` indirection anywhere in this arm. The
      // upcast-and-deref version this replaces dropped the whole drag
      // silently whenever either step yielded null, so a queued building
      // could not be moved at all.
      const SFootprint& footprint = genericBlueprint->mFootprint;
      const SOCellPos cell = footprint.ToCellPos(clampedPos);

      // Passing `1, 1` instead re-centred every structure as if it were one
      // cell across, displacing the re-issued build position by
      // `((1 - sizeX) / 2, (1 - sizeZ) / 2)` - i.e. toward -X/-Z, up and to the
      // left on screen, by a whole cell for a 3-cell footprint - so the dropped
      // order and its green placement ghost landed off the structure they
      // belonged to.
      const moho::math::Vector3f worldPos = COORDS_ToWorldPos(map, cell, footprint);

      UserTarget positionTarget{};
      positionTarget.targetType = UserTargetType::Position;
      positionTarget.position = worldPos;
      ISSUE_SetCommandTarget(helper, positionTarget);
      return;
    }

    // Default: issue the clamped cursor position as a `Position` target.
    UserTarget positionTarget{};
    positionTarget.targetType = UserTargetType::Position;
    positionTarget.position = clampedPos;
    ISSUE_SetCommandTarget(helper, positionTarget);
  }
  namespace
  {

    [[nodiscard]] ECommandMode DefaultModeFromDrag(
      const std::int32_t dragWord
    ) noexcept
    {
      const std::uint32_t dragMask = static_cast<std::uint32_t>(dragWord) & 0xFF000000u;
      return (dragMask != 0xFF000000u) ? COMMOD_Reclaim : COMMOD_Move;
    }

    // ===================================================================
    // Right-mouse-button command resolution helpers
    // ===================================================================
    //
    // These file-static helpers back the global right-click dispatcher
    // `func_GetRightMouseButtonAction`. They are only ever called from that
    // dispatcher inside this translation unit, so they stay in this anonymous
    // namespace next to the selection-iteration helpers they reuse
    // (DecodeSelectedUserEntity / ResolveIUnitBridge / IsSentinelNode).

    // The pending command the cursor drags is looked up through the session
    // command manager's own `CommandManager::mCommands` map with
    // `FindCommandIssueHelper` below, and its type is read
    // through `ResolveCommandIssueHelperCommandType` -- see the no-hover arm
    // of `func_GetRightMouseButtonAction`.

    /// Added in our engine implementation: one entity category named once for a whole selection
    /// walk. `Contains` answers exactly what `UserEntity::IsInCategory(name)` answers, but
    /// resolves the name only when the entity's resolver differs from the last one, instead of
    /// building a string and looking the name up for every selected unit.
    class CNamedCategory
    {
    public:
      explicit CNamedCategory(
        const char* const name
      ) noexcept
        : mName(name)
      {}

      [[nodiscard]] bool Contains(
        const UserEntity& entity
      ) const
      {
        if (entity.mSession == nullptr || entity.mParams.mBlueprint == nullptr) {
          return false;
        }
        const RRuleGameRules* const rules = entity.mSession->mRules;
        if (rules == nullptr) {
          return false;
        }
        if (rules != mRules) {
          mRules = rules;
          mCategory = rules->GetEntityCategory(mName);
        }
        if (mCategory == nullptr) {
          return false;
        }
        const std::uint32_t categoryBitIndex = entity.mParams.mBlueprint->mBlueprintOrdinal;
        const auto wordIt = mCategory->FindWord(categoryBitIndex >> 5u);
        return wordIt != mCategory->WordEnd() && ((*wordIt >> (categoryBitIndex & 0x1Fu)) & 1u) != 0u;
      }

    private:
      const char* mName;
      mutable const RRuleGameRules* mRules = nullptr;
      mutable const EntityCategorySet* mCategory = nullptr;
    };

    /**
     * Returns true when the hovered target `hoverEntity` is a live, non-destroy- queued entity that at least one
     * currently selected unit can attack (range- checked).
     */
    [[nodiscard]] bool AnySelectedUnitCanAttackHover(
      UserEntity* const hoverEntity,
      CWldSession* const session
    )
    {
      if (hoverEntity == nullptr) {
        return false;
      }
      if (hoverEntity->mVariableData.mIsDead != 0u) {
        return false;
      }

      if (UserUnit* const hoverUnit = hoverEntity->IsUserUnit(); hoverUnit != nullptr) {
        IUnit* const hoverBridge = GetIUnitBridge(hoverUnit);
        if (hoverBridge != nullptr && hoverBridge->DestroyQueued()) {
          return false;
        }
      }

      WeakSet<UserEntity>& selection = session->mSelection;
      for (UserEntity* const selectedEntity : selection) {
        if (UserUnit* const selectedUnit = selectedEntity->IsUserUnit(); selectedUnit != nullptr) {
          if (selectedUnit->CanAttackTarget(hoverEntity, true)) {
            return true;
          }
        }
      }

      return false;
    }

    /**
     * Scans the current selection for any live transporter that may pick up or interact with the hovered entity
     * `hoverEntity`.
     */
    [[nodiscard]] bool SelectionHasTransportForTarget(
      WeakSet<UserEntity>* const selection,
      UserEntity* const hoverEntity
    )
    {
      if (hoverEntity == nullptr) {
        return false;
      }
      if (hoverEntity->mVariableData.mIsDead != 0u) {
        return false;
      }
      if (hoverEntity->mVariableData.mLayerMask == static_cast<std::uint32_t>(LAYER_Seabed)) {
        return false;
      }
      if (hoverEntity->IsBeingBuilt()) {
        return false;
      }

      const bool hoverTakesCommander = hoverEntity->IsInCategory(fa::string("CANTRANSPORTCOMMANDER")) ||
        hoverEntity->IsInCategory(fa::string("FERRYBEACON"));
      // Group 2: does the hovered entity want air transport?
      const bool wantsAir = hoverEntity->IsInCategory(fa::string("TRANSPORTATION")) ||
        hoverEntity->IsInCategory(fa::string("TELEPORTATION")) || hoverEntity->IsInCategory(fa::string("FERRYBEACON"));
      if (!wantsAir && !hoverEntity->IsInCategory(fa::string("AIRSTAGINGPLATFORM"))) {
        return false; // no selected unit can be accepted
      }
      const CNamedCategory command{"COMMAND"};
      const CNamedCategory cannotUseAirStaging{"CANNOTUSEAIRSTAGING"};

      for (UserEntity* const selectedEntity : *selection) {
        UserUnit* const transporter = selectedEntity ? selectedEntity->IsUserUnit() : nullptr;
        if (transporter != nullptr) {
          IUnit* const transporterBridge = GetIUnitBridge(transporter);
          if (
            transporterBridge != nullptr && !transporterBridge->IsDead() && !transporter->IsBeingBuilt() &&
            !transporterBridge->DestroyQueued()
          ) {
            if (!hoverTakesCommander && command.Contains(*transporter)) {
              continue;
            }

            if (wantsAir) {
              // Non-flying transporter for an air-transport request -> accept.
              // GetBlueprint() on the transporter IUnit subobject,
              // then Air.CanFly.
              if (transporterBridge->GetBlueprint()->Air.CanFly == 0u) {
                return true;
              }
            } else {
              // The hovered entity is an AIRSTAGINGPLATFORM: it docks aircraft, so accept
              // only a selected unit that can fly and is not CANNOTUSEAIRSTAGING.
              if (transporterBridge->GetBlueprint()->Air.CanFly != 0u && !cannotUseAirStaging.Contains(*transporter)) {
                return true;
              }
            }
          }
        }
      }

      return false;
    }

    /**
     * Scans the current selection for any selected unit that the hovered transporter `hoverEntity` is allowed to carry.
     */
    [[nodiscard]] bool HoverTransportAcceptsSelection(
      WeakSet<UserEntity>* const selection,
      UserEntity* const hoverEntity
    )
    {
      if (hoverEntity == nullptr) {
        return false;
      }
      if (hoverEntity->mVariableData.mIsDead != 0u || hoverEntity->IsBeingBuilt()) {
        return false;
      }

      UserUnit* const hoverUnit = hoverEntity->IsUserUnit();
      if (hoverUnit == nullptr) {
        return false;
      }
      IUnit* const hoverBridge = GetIUnitBridge(hoverUnit);
      if (hoverBridge == nullptr) {
        return false;
      }

      // As in SelectionHasTransportForTarget, the hovered unit's categories are tested once
      // rather than once per selected unit (changed in our engine implementation, same
      // answers).
      //
      // Group 1: TELEPORTATION(candidate) or EXPERIMENTAL(hover) skips the candidate, so an
      // experimental hover skips them all.
      if (static_cast<const UserEntity*>(hoverUnit)->IsInCategory(fa::string("EXPERIMENTAL"))) {
        return false;
      }
      const bool hoverIsCommander = static_cast<const UserEntity*>(hoverUnit)->IsInCategory(fa::string("COMMAND"));
      const CNamedCategory teleportation{"TELEPORTATION"};
      const CNamedCategory transportFocus{"TRANSPORTFOCUS"};
      const CNamedCategory canTransportCommander{"CANTRANSPORTCOMMANDER"};
      const CNamedCategory transportation{"TRANSPORTATION"};
      const CNamedCategory ferryBeacon{"FERRYBEACON"};
      const CNamedCategory airStagingPlatform{"AIRSTAGINGPLATFORM"};

      for (UserEntity* const candidate : *selection) {
        if (
          candidate == nullptr || teleportation.Contains(*candidate) ||
          candidate->mVariableData.mLayerMask == static_cast<std::uint32_t>(LAYER_Seabed)
        ) {
          continue;
        }
        // Group 2: TRANSPORTFOCUS(candidate).
        if (!transportFocus.Contains(*candidate)) {
          continue;
        }
        // Group 3: CANTRANSPORTCOMMANDER(candidate) -> never a skip; otherwise skip iff the
        // hovered unit IS the commander, which a transport without that flag cannot pick up.
        if (hoverIsCommander && !canTransportCommander.Contains(*candidate)) {
          continue;
        }
        // Group 4: TRANSPORTATION(candidate) or FERRYBEACON(candidate).
        if (transportation.Contains(*candidate) || ferryBeacon.Contains(*candidate)) {
          // Non-flying hover unit for an air-transport request -> accept.
          if (hoverBridge->GetBlueprint()->Air.CanFly == 0u) {
            return true;
          }
        } else if (airStagingPlatform.Contains(*candidate) && hoverBridge->GetBlueprint()->Air.CanFly != 0u) {
          // Air-staging platform docking a flying hover unit -> accept.
          return true;
        }
      }

      return false;
    }

    /**
     * Returns true only when every currently selected entity is in the FACTORY category. Used by the ferry-beacon
     * right-click path to allow a CallTransport order when the whole selection is factories.
     */
    [[nodiscard]] bool AllSelectedAreFactories(
      WeakSet<UserEntity>* const selection,
      CWldSession* const session
    )
    {
      const EntityCategorySet* const factoryCategory =
        static_cast<RRuleGameRules*>(session->mRules)->GetEntityCategory("FACTORY");

      for (UserEntity* const selectedEntity : *selection) {
        if (
          selectedEntity == nullptr ||
          !EntityCategory::HasBlueprint(selectedEntity->mParams.mBlueprint, factoryCategory)
        ) {
          return false;
        }
      }

      return true;
    }
  } // namespace

  /**
   * Re-issues one factory-build command `count` extra times. Early-outs unless the helper's resolved command type is
   * `UNITCOMMAND_BuildFactory`.
   */
  void ISSUE_IncreaseCommandCount(
    UserCommandIssueHelper* const helper,
    const int count
  )
  {
    // Gate: only factory-build commands are re-issued this way.
    if (ResolveCommandIssueHelperCommandType(*helper) != EUnitCommandType::UNITCOMMAND_BuildFactory) {
      return;
    }

    // Rebuild the issue payload from the helper's constant command descriptor: seed
    // an empty payload, then stamp BuildFactory + the command index and the
    // target blueprint pointer straight from the constant data.
    SSTICommandIssueData commandIssueData(EUnitCommandType::UNITCOMMAND_None);
    commandIssueData.mCommandType = EUnitCommandType::UNITCOMMAND_BuildFactory;
    commandIssueData.mIndex = helper->mConstantData.cmd;
    commandIssueData.mBlueprint = static_cast<RUnitBlueprint*>(helper->mConstantData.blueprint);

    // The command's units: a copy of the helper's cursor set (rebuilt first if
    // dirty), then every unit of the copy into a vector sized by its `Size()`.
    // The copy is destroyed on the way out.
    const WeakSet<UserUnit> cursorUnits(*ResolveCommandIssueCursorEntities(*helper));
    scfa::fastvector<UserUnit*> selectedUnits{};
    selectedUnits.reserve(cursorUnits.Size());
    for (UserUnit* const unit : cursorUnits) {
      selectedUnits.push_back(unit);
    }

    // Issue the reconstructed factory-build command once per requested count;
    // clearQueue is always false here.
    for (int remaining = count; remaining > 0; --remaining) {
      ISSUE_Command(selectedUnits, commandIssueData, false);
    }
  }

  // ---------------------------------------------------------------------
  // The ISSUE_FactoryCommand / ISSUE_RemoveLastCommand /
  // ISSUE_RemoveCommandFromUnitQueue family.
  // - moho::SCommandModeData::HandleEvent is defined further down this file
  //   and calls the `WeakSet<UserEntity>` overload of ISSUE_RemoveLastCommand
  //   from its RULEUCC_Attack arm;
  // - moho::CUIWorldView::HandleEvent (moho/ui/UiRuntimeTypes.cpp) calls
  //   ISSUE_RemoveCommandFromUnitQueue from its shift+ctrl
  //   right-button-release arm, through the declaration in CWldSession.h.
  // ---------------------------------------------------------------------

  /**
   * in Sim.cpp as a file-scope helper (no header declaration, so it cannot be
   * called from this translation unit as written - same cross-TU gap as
   * `func_OnCommandDragEnd`/moho/ui/CommandDragger.cpp). Declared here to
   * document the real call `ISSUE_FactoryCommand` makes. Allocates one next
   * command low-id from the manager's id-pool (released set first, then
   * sequential cursor), packs the active source byte into the high byte, and
   * writes the result to `outCommandId` (also returned).
   */
  // The top-level `const` on both parameters is load-bearing, not style: MSVC decorates a `T* const` parameter as
  // `QA...` and a plain `T*` as `PA...`, so a declaration that drops it does not name the definition in Sim.cpp.
  [[nodiscard]] std::uint32_t*
  AllocatePackedCommandIdFromManager(CommandManager* const commandManager, std::uint32_t* const outCommandId) noexcept;

  /**
   * in Sim.cpp as a file-scope helper - same cross-TU gap as `AllocatePackedCommandIdFromManager` above. Declared here
   * to document the real call `ISSUE_FactoryCommand` makes: builds an entity-id set from a list of selected user units.
   */
  void func_DecodeEntIdSet(BVSet<EntId, EntIdUniverse>& out, const scfa::fastvector<UserUnit*>& units);

  /**
   * The structure below is cross-checked against the already-sibling `ISSUE_Command(const scfa::fastvector<UserUnit*>&,
   * SSTICommandIssueData, bool)` (Sim.cpp), which shares the same no-rush gate, id-allocation.
   */
  void ISSUE_FactoryCommand(
    const scfa::fastvector<UserUnit*>& units,
    SSTICommandIssueData commandIssueData,
    const bool clearQueue
  )
  {
    CWldSession* const session = WLD_GetActiveSession();

    // Added in our engine implementation (`ui_FactoryPreOrders`): a planned factory keeps its rally
    // order for the real factory; the rest of the selection gets the order without it.
    if (session != nullptr && PlannedFactoryManager::AnyPlannedProxyUnit(units)) {
      scfa::fastvector<UserUnit*> proxyUnits{};
      scfa::fastvector<UserUnit*> realUnits{};
      for (UserUnit* const unit : units) {
        (PlannedFactoryManager::IsPlannedProxyUnit(unit) ? proxyUnits : realUnits).push_back(unit);
      }
      PlannedFactoryManager::Get().OnProxyFactoryCommand(*session, proxyUnits, commandIssueData, clearQueue);
      if (!realUnits.empty()) {
        ISSUE_FactoryCommand(realUnits, commandIssueData, clearQueue);
      } else {
        UI_OnCommandIssued(units, commandIssueData, clearQueue);
        session->DirtyCommandGraph();
      }
      return;
    }

    // Added in our engine implementation (`ui_FactoryPreOrders`): a factory's rally aimed at a planned
    // factory goes to its spot (an assist goes to an engineer that builds it); anything else has nothing to
    // aim at.
    if (
      session != nullptr && commandIssueData.mTarget.mType == EAiTargetType::AITARGET_Entity &&
      IsClientOnlyUnitId(static_cast<std::uint32_t>(commandIssueData.mTarget.mEnt)) &&
      !PlannedFactoryManager::Get().RetargetFromPlannedFactory(*session, commandIssueData)
    ) {
      return;
    }

    CommandManager* const commandManager = session->mCommandManager;
    STIMap* const playableMap = session->mWldMap->mTerrainRes->mMap;

    std::uint32_t packedCommandId = 0u;
    commandIssueData.nextCommandId =
      static_cast<std::int32_t>(*AllocatePackedCommandIdFromManager(commandManager, &packedCommandId));
    if ((static_cast<std::uint32_t>(commandIssueData.nextCommandId) & 0xFF000000u) == 0xFF000000u) {
      return; // id-pool exhausted for this command source; nothing to issue.
    }

    // No-rush / playability gate - identical shape to ISSUE_Command's own gate
    // (Sim.cpp) and moho::ISSUE_SetCommandTarget's (Sim.cpp).
    if (commandIssueData.mTarget.mType != EAiTargetType::AITARGET_None) {
      constexpr float kInvalidLane = std::numeric_limits<float>::quiet_NaN();
      moho::math::Vector3f targetPoint{kInvalidLane, kInvalidLane, kInvalidLane};

      if (commandIssueData.mTarget.mType == EAiTargetType::AITARGET_Entity) {
        if (
          UserEntity* const targetEntity = session->LookupEntityId(static_cast<EntId>(commandIssueData.mTarget.mEnt))
        ) {
          targetPoint = targetEntity->mVariableData.mCurTransform.pos_;
        }
      } else {
        targetPoint = commandIssueData.mTarget.mPos;
      }

      const std::int32_t focusArmyIndex = session->FocusArmy;
      if (
        IsValidVector3f(targetPoint) && focusArmyIndex >= 0 &&
        session->userArmies[static_cast<std::size_t>(focusArmyIndex)] != nullptr
      ) {
        const UserArmy* const focusArmy = session->GetFocusArmy();
        const bool insidePlayableArea =
          focusArmy->mVarDat.mUseWholeMap != 0u || playableMap == nullptr || playableMap->IsPlayable(targetPoint);

        if (!insidePlayableArea) {
          return;
        }
        if (focusArmy->mVarDat.mNoRushTimer > 0) {
          const float deltaX = (focusArmy->mVarDat.mArmyStart.x + focusArmy->mVarDat.mNoRushOffset.x) - targetPoint.x;
          const float deltaZ = (focusArmy->mVarDat.mArmyStart.y + focusArmy->mVarDat.mNoRushOffset.y) - targetPoint.z;
          const float noRushDistance = std::sqrt((deltaX * deltaX) + (deltaZ * deltaZ));
          if (noRushDistance > focusArmy->mVarDat.mNoRushRadius) {
            return;
          }
        }
      }
    }

    BVSet<EntId, EntIdUniverse> issuedEntitySet{};
    func_DecodeEntIdSet(issuedEntitySet, units);
    // The returned execution beat expires local edits and retires the helper;
    // the packed command id remains in the published descriptor.
    const CmdId issueBeat = sSimDriver->IssueFactoryCommand(issuedEntitySet, commandIssueData, clearQueue);

    SSTICommandConstantData commandConstantData{};
    InitializePublishedCommandDescriptorFromIssueData(&commandConstantData, &commandIssueData);

    UserCommandIssueHelper* const commandHelper =
      FindOrCreateCommandIssueHelper(*commandManager, commandConstantData, 1u, issueBeat);
    commandHelper->mVariableData = SSTICommandVariableData(commandIssueData);
    commandHelper->mVariableDataDirty = 1u;

    for (UserUnit* const unit : units) {
      UserCommandQueue* const factoryQueue = unit->GetFactoryCommandQueue();
      if (factoryQueue == nullptr) {
        continue;
      }

      if (GetUserUnitManagerQueueSize(factoryQueue) <= 500) {
        if (clearQueue) {
          ResetUserUnitManagerState(factoryQueue, issueBeat);
        }
        UserUnitManagerAdd(factoryQueue, commandHelper, issueBeat, commandIssueData.mIndex);
      } else if (clearQueue) {
        ResetUserUnitManagerState(factoryQueue, issueBeat);
        UserUnitManagerAdd(factoryQueue, commandHelper, issueBeat, commandIssueData.mIndex);
      }
    }

    UI_OnCommandIssued(units, commandIssueData, clearQueue);
    session->DirtyCommandGraph();
  }

  /**
   * Converts one selected weak-set of user entities into live `UserUnit*` lanes (inline-buffered fastvector, capacity
   * pre-reserved from the set size) and forwards to the explicit-unit `ISSUE_FactoryCommand` overload.
   */
  void ISSUE_FactoryCommand(
    const WeakSet<UserEntity>& entities,
    const SSTICommandIssueData& commandIssueData,
    const bool clearQueue
  )
  {
    scfa::fastvector_n<UserUnit*, 2> selectedUnits{};
    const std::int32_t entityCount = static_cast<std::int32_t>(entities.Size());
    if (entityCount > 0) {
      selectedUnits.reserve(static_cast<std::size_t>(entityCount));
    }

    for (UserEntity* const selectedEntity : entities) {
      UserUnit* const selectedUnit = selectedEntity != nullptr ? selectedEntity->IsUserUnit() : nullptr;
      if (selectedUnit != nullptr) {
        selectedUnits.push_back(selectedUnit);
      }
    }

    ISSUE_FactoryCommand(selectedUnits, commandIssueData, clearQueue);
  }

  /**
   * For each unit in `units`: resolves its command queue's most-recently queued command helper (backward null-skip scan
   * via `GetUserUnitManagerLastQueuedHelper`), skipping units with no queue or no queued helper at all.
   */
  void ISSUE_RemoveLastCommand(
    const scfa::fastvector<UserUnit*>& units
  )
  {
    const std::int32_t unitCount = static_cast<std::int32_t>(units.Size());

    for (UserUnit* const unit : units) {
      if (unit == nullptr) {
        continue;
      }

      UserCommandQueue* const manager = unit->GetCommandQueue();
      UserCommandIssueHelper* const lastHelper = GetUserUnitManagerLastQueuedHelper(manager);
      if (lastHelper == nullptr) {
        continue;
      }

      const EntId entityId = unit->mParams.mEntityId;
      if (ISTIDriver* const simDriver = sSimDriver.get(); simDriver != nullptr) {
        (void)simDriver->RemoveCommandFromUnitQueue(lastHelper->mConstantData.cmd, entityId);
      }

      RecordUnitManagerCommandHelperRemoval(lastHelper, manager, unitCount);
    }

    if (CWldSession* const session = WLD_GetActiveSession(); session != nullptr) {
      session->DirtyCommandGraph();
    }
  }

  /**
   * Collects every live `UserUnit` in `entities` into a `scfa::fastvector<UserUnit*>` (reserving up front for the
   * weak-set's live size) and forwards to the `scfa::fastvector<UserUnit*>` overload of `ISSUE_RemoveLastCommand`.
   */
  void ISSUE_RemoveLastCommand(
    WeakSet<UserEntity>& entities
  )
  {
    scfa::fastvector<UserUnit*> units{};
    units.reserve(entities.Size());

    for (UserEntity* const entity : entities) {
      if (UserUnit* const unit = entity->IsUserUnit(); unit != nullptr) {
        units.push_back(unit);
      }
    }

    ISSUE_RemoveLastCommand(units);
  }

  /**
   * Removes exactly one queued command from exactly one unit. Null-tolerant on both arguments. Tells the active sim
   * driver to drop `command`'s constant command id from `unit`'s server-side queue (through `ISTIDriver`).
   */
  void ISSUE_RemoveCommandFromUnitQueue(
    UserCommandIssueHelper* const command,
    UserUnit* const unit
  )
  {
    if (command == nullptr || unit == nullptr) {
      return;
    }

    // Added in our engine implementation (`ui_FactoryPreOrders`): a planned factory's rally line is its
    // own; nothing is sent.
    if (PlannedFactoryManager::IsPlannedProxyUnit(unit)) {
      if (CWldSession* const session = WLD_GetActiveSession(); session != nullptr) {
        PlannedFactoryManager::Get().OnRallyHelperRemoved(
          *session, static_cast<std::int32_t>(command->mConstantData.cmd)
        );
      }
      return;
    }

    const CmdId removedCommandId =
      sSimDriver.get()->RemoveCommandFromUnitQueue(command->mConstantData.cmd, unit->mParams.mEntityId);

    UserCommandQueue* const manager = unit->GetCommandQueue();
    RecordUnitManagerCommandHelperRemoval(command, manager, removedCommandId);
  }

  /**
   * Header-visible bridge over `IsCandidateExcludedByCachedRelation` (the anonymous-namespace body earlier in this
   * file), so callers outside this translation unit can run the command-graph participant gate.
   */
  bool IsCommandCandidateExcludedByCachedRelation(
    UserCommandIssueHelper& command,
    UserUnit* const candidateUnit
  ) noexcept
  {
    return IsCandidateExcludedByCachedRelation(command, candidateUnit);
  }

  /**
   * Header-visible bridge over `CanRestartMoveCommandAsPatrol` (the anonymous-namespace body earlier in this file).
   * Both parameter types are already public, so this only lifts the linkage.
   */
  bool CanRestartSelectionMoveCommandAsPatrol(
    WeakSet<UserEntity>& selection,
    UserCommandIssueHelper* const helper
  )
  {
    return CanRestartMoveCommandAsPatrol(selection, helper);
  }
  namespace
  {
    /// The `EntId` sentinel every ground-targeted command payload carries.
    constexpr std::uint32_t kGroundTargetEntityId = 0xF0000000u;

    /// Cursor-banner lifetime shared by both banners this dispatcher raises.
    constexpr float kCursorBannerSeconds = 3.0f;
    /// ARGB red.
    constexpr std::uint32_t kCoordinatedAttackBannerColor = 0xFFFF0000u;
    /// ARGB green.
    constexpr std::uint32_t kPatrolInitiatedBannerColor = 0xFF00FF00u;

    /**
     * A `CmdId` packs the issuing command source into its high byte, and the `(MouseInfo, modifiers)` command-mode
     * constructor seeds `mIsDragged` with an all-ones id.
     */
    [[nodiscard]] bool HasDraggedCommand(
      const CommandModeData& commandMode
    ) noexcept
    {
      constexpr std::uint32_t kCommandSourceMask = 0xFF000000u;
      return (static_cast<std::uint32_t>(commandMode.mIsDragged) & kCommandSourceMask) != kCommandSourceMask;
    }

    /**
     * The drag snapshot stores the cursor in screen space as a plain `moho::math::Vector2f`; the cursor-banner API
     * names the same two floats `SMauiMousePos`.
     */
    [[nodiscard]] SMauiMousePos ToMauiMousePos(
      const moho::math::Vector2f& screenPos
    ) noexcept
    {
      return SMauiMousePos{screenPos.x, screenPos.y};
    }

    void SetEntityTarget(
      SSTICommandIssueData& data,
      const UserEntity& target
    ) noexcept
    {
      data.mTarget.mType = EAiTargetType::AITARGET_Entity;
      data.mTarget.mEntityId = static_cast<std::uint32_t>(target.mParams.mEntityId);
      data.mTarget.mPos = moho::math::Vector3f(0.0f, 0.0f, 0.0f);
    }

    void SetGroundTarget(
      SSTICommandIssueData& data,
      const moho::math::Vector3f& worldPos
    ) noexcept
    {
      data.mTarget.mType = EAiTargetType::AITARGET_Ground;
      data.mTarget.mEntityId = kGroundTargetEntityId;
      data.mTarget.mPos = worldPos;
    }

    /**
     * Copies the drag formation's chosen script index, heading quaternion and spacing scale into the payload's
     * formation lanes.
     */
    void ApplyFormationLanes(
      SSTICommandIssueData& data,
      const CFormation& formation
    ) noexcept
    {
      data.unk38 = formation.mBestFormation;
      data.mOri = formation.mDirection;
      data.unk4C = formation.mDirectionScale;
    }

    /// The drag formation has settled on a usable script and stopped ticking.
    [[nodiscard]] bool IsFormationSettled(
      const CFormation& formation
    ) noexcept
    {
      return formation.mReady && formation.mTimeLeft == 0.0f;
    }

    /// Issues `commandType` at the hovered entity for the whole selection.
    void IssueOrderAtEntity(
      WeakSet<UserEntity>& selection,
      const EUnitCommandType commandType,
      const UserEntity& target,
      const bool clearQueue
    )
    {
      SSTICommandIssueData commandData(commandType);
      SetEntityTarget(commandData, target);
      ISSUE_Command(selection, commandData, clearQueue);
    }

    /// Issues `commandType` at a world position for the whole selection.
    void IssueOrderAtGround(
      WeakSet<UserEntity>& selection,
      const EUnitCommandType commandType,
      const moho::math::Vector3f& worldPos,
      const bool clearQueue
    )
    {
      SSTICommandIssueData commandData(commandType);
      SetGroundTarget(commandData, worldPos);
      ISSUE_Command(selection, commandData, clearQueue);
    }

    /**
     * The "snap the group anchor to the terrain, then re-issue at the drag position" tail both the `RULEUCC_Patrol` and
     * `RULEUCC_Ferry` arms run when their anchor resolver reports the group is not already doing this exact thing.
     */
    template <typename TIssueFn>
    void IssueAnchoredThenDragPosition(
      SSTICommandIssueData& commandData,
      const CWldSession& session,
      const moho::math::Vector3f& groupAnchor,
      const moho::math::Vector3f& dragWorldPos,
      const bool clearQueue,
      TIssueFn&& issue
    )
    {
      const float anchorSurface = session.GetSTIMap()->GetSurface(groupAnchor);
      SetGroundTarget(commandData, moho::math::Vector3f(groupAnchor.x, anchorSurface, groupAnchor.z));
      issue(commandData, clearQueue);

      SetGroundTarget(commandData, dragWorldPos);
      issue(commandData, false);
    }

    /**
     * Splits the selection into units eligible for an attack-move (mobile + `FIRESTATE_ReturnFire`) and everything
     * else.
     */
    void IssueAttackMoveToGround(
      CWldSession& session,
      WeakSet<UserEntity>& selection,
      const moho::math::Vector3f& dragWorldPos,
      const bool formationModifier,
      const bool clearQueue
    )
    {
      WeakSet<UserEntity> otherUnits;
      WeakSet<UserEntity> aggressiveMoveUnits;
      SplitSelectionForAggressiveMove(selection, aggressiveMoveUnits, otherUnits);

      if (!aggressiveMoveUnits.Empty()) {
        const CFormation& formation = *session.mCurFormation;
        SSTICommandIssueData commandData(EUnitCommandType::UNITCOMMAND_AggressiveMove);
        ApplyFormationLanes(commandData, formation);

        moho::math::Vector3f destination = dragWorldPos;
        if (aggressiveMoveUnits.Size() > 1 && formationModifier) {
          commandData.mCommandType = EUnitCommandType::UNITCOMMAND_FormAggressiveMove;
          destination = formation.mFinish;
        }

        SetGroundTarget(commandData, destination);
        ISSUE_Command(aggressiveMoveUnits, commandData, clearQueue);
      }

      if (!otherUnits.Empty()) {
        IssueOrderAtGround(otherUnits, EUnitCommandType::UNITCOMMAND_Attack, dragWorldPos, clearQueue);
      }
    }

    /**
     * A move or an attack-move of factories is their rally point: the ground at the cursor, whatever stands there. The
     * right button's order and the orders panel's attack-move both end here.
     */
    template <typename TFactories>
    void IssueRallyPoint(
      const TFactories& factories,
      const EUnitCommandType moveCommand,
      const moho::math::Vector3f& dragWorldPos,
      const bool clearQueue
    )
    {
      SSTICommandIssueData commandData(moveCommand);
      SetGroundTarget(commandData, dragWorldPos);
      ISSUE_FactoryCommand(factories, commandData, clearQueue);
    }

    /** Splits the selection into rally-point holders and everything else. */
    void IssueMoveOrderForDrag(
      CommandModeData& commandMode,
      CWldSession& session,
      WeakSet<UserEntity>& selection,
      const bool attackMoveModifier,
      [[maybe_unused]] const bool queueModifier,
      const bool clearQueue
    )
    {
      const moho::math::Vector3f& dragWorldPos = commandMode.mMouseDragStart.mMouseWorldPos;

      WeakSet<UserEntity> rallyPointUnits;
      WeakSet<UserEntity> otherUnits;
      SplitSelectionByRallyPointCategory(selection, rallyPointUnits, otherUnits);

      const EUnitCommandType moveCommand =
        attackMoveModifier ? EUnitCommandType::UNITCOMMAND_AggressiveMove : EUnitCommandType::UNITCOMMAND_Move;
      const EUnitCommandType formMoveCommand =
        attackMoveModifier ? EUnitCommandType::UNITCOMMAND_FormAggressiveMove : EUnitCommandType::UNITCOMMAND_FormMove;

      if (!otherUnits.Empty()) {
        const CFormation& formation = *session.mCurFormation;
        SSTICommandIssueData commandData(moveCommand);
        ApplyFormationLanes(commandData, formation);

        moho::math::Vector3f destination = dragWorldPos;
        if (otherUnits.Size() > 1 && IsFormationSettled(formation)) {
          commandData.mCommandType = formMoveCommand;
          destination = formation.mFinish;
        }
        SetGroundTarget(commandData, destination);

        if (HasDraggedCommand(commandMode)) {
          UserCommandIssueHelper* const draggedCommand =
            FindCommandIssueHelperInSession(&session, commandMode.mIsDragged);
          if (CanRestartMoveCommandAsPatrol(selection, draggedCommand)) {
            RestartMoveCommandAsPatrol(selection, draggedCommand);
            UI_StartCursorText(
              ToMauiMousePos(commandMode.mMouseDragStart.mMouseScreenPos),
              "<LOC Engine0012>Patrol Initiated to location!",
              kPatrolInitiatedBannerColor,
              kCursorBannerSeconds,
              true
            );
            return;
          }
        }

        ISSUE_Command(otherUnits, commandData, clearQueue);
      }

      if (!rallyPointUnits.Empty()) {
        IssueRallyPoint(rallyPointUnits, moveCommand, dragWorldPos, clearQueue);
      }
    }

    /** Guarding a hovered unit targets it directly. */
    void IssueGuardOrderForDrag(
      CommandModeData& commandMode,
      CWldSession& session,
      WeakSet<UserEntity>& selection,
      UserEntity* const hovered,
      const bool queueModifier,
      const bool clearQueue
    )
    {
      const moho::math::Vector3f& dragWorldPos = commandMode.mMouseDragStart.mMouseWorldPos;
      const EUnitCommandType guardCommand = UnitCommandCapToCommandType(commandMode.mCommandCaps);

      if (UserUnit* const hoveredUnit = hovered != nullptr ? hovered->IsUserUnit() : nullptr; hoveredUnit != nullptr) {
        const RUnitBlueprint* const hoveredBlueprint = GetIUnitBridge(hoveredUnit)->GetBlueprint();

        bool hoveredIsStructure = false;
        if (hoveredBlueprint != nullptr) {
          const fa::string structureCategory("STRUCTURE");
          hoveredIsStructure = hovered->IsInCategory(structureCategory);
        }

        if (!hoveredIsStructure) {
          IssueOrderAtEntity(selection, guardCommand, *hovered, clearQueue);
          return;
        }

        WeakSet<UserEntity> nonRebuilders;
        WeakSet<UserEntity> rebuilders;
        SplitSelectionByRebuilderCategory(selection, nonRebuilders, rebuilders);
        if (hovered != nullptr) {
          nonRebuilders.Remove(hovered);
          rebuilders.Remove(hovered);
        }

        {
          SSTICommandIssueData commandData(guardCommand);
          SetEntityTarget(commandData, *hovered);
          commandData.mBlueprint = const_cast<RUnitBlueprint*>(hoveredBlueprint);
          ISSUE_Command(nonRebuilders, commandData, clearQueue);
        }
        {
          SSTICommandIssueData commandData(UnitCommandCapToCommandType(commandMode.mCommandCaps));
          SetGroundTarget(commandData, hovered->mVariableData.mCurTransform.pos_);
          commandData.mBlueprint = const_cast<RUnitBlueprint*>(hoveredBlueprint);
          ISSUE_Command(rebuilders, commandData, clearQueue);
        }
        return;
      }

      WeakSet<UserUnit> formationUnits;
      WeakSet<UserEntity> guardTargets;

      for (UserEntity* const entity : selection) {
        const REntityBlueprint* const blueprint = entity != nullptr ? entity->mParams.mBlueprint : nullptr;
        if (blueprint != nullptr && blueprint->IsMobile()) {
          (void)guardTargets.Add(entity);

          if (UserUnit* const unit = entity->IsUserUnit(); unit != nullptr) {
            (void)formationUnits.Add(unit);
          }
        }
      }

      CFormation& formation = *session.mCurFormation;
      if (guardTargets.Size() > 1) {
        formation.ChooseFormation(dragWorldPos, formationUnits, queueModifier);
        if (formation.mBestFormation >= 0) {
          SSTICommandIssueData commandData(UnitCommandCapToCommandType(commandMode.mCommandCaps));
          SetGroundTarget(commandData, dragWorldPos);
          ApplyFormationLanes(commandData, formation);
          ISSUE_Command(guardTargets, commandData, clearQueue);
          formation.Reset();
        }
        return;
      }

      if (!guardTargets.Empty()) {
        IssueOrderAtGround(
          guardTargets, UnitCommandCapToCommandType(commandMode.mCommandCaps), dragWorldPos, clearQueue
        );
      }
    }

    /** Splits the selection into rally-point holders and everybody else. */
    void IssuePatrolOrderForDrag(
      CommandModeData& commandMode,
      CWldSession& session,
      WeakSet<UserEntity>& selection,
      UserEntity* const hovered,
      const bool queueModifier,
      const bool clearQueue
    )
    {
      const moho::math::Vector3f& dragWorldPos = commandMode.mMouseDragStart.mMouseWorldPos;

      WeakSet<UserEntity> rallyPointUnits;
      WeakSet<UserEntity> otherUnits;
      SplitSelectionByRallyPointCategory(selection, rallyPointUnits, otherUnits);

      CFormation& formation = *session.mCurFormation;
      SSTICommandIssueData commandData(EUnitCommandType::UNITCOMMAND_Patrol);
      SetGroundTarget(commandData, dragWorldPos);

      if (selection.Size() > 1) {
        if (IsFormationSettled(formation)) {
          commandData.mCommandType = EUnitCommandType::UNITCOMMAND_FormPatrol;
          ApplyFormationLanes(commandData, formation);
        } else {
          WeakSet<UserUnit> formationUnits;

          for (UserEntity* const entity : selection) {
            if (UserUnit* const unit = entity != nullptr ? entity->IsUserUnit() : nullptr; unit != nullptr) {
              (void)formationUnits.Add(unit);
            }
          }

          const moho::math::Vector3f& formationAnchor =
            hovered != nullptr ? hovered->mVariableData.mCurTransform.pos_ : dragWorldPos;
          formation.ChooseFormation(formationAnchor, formationUnits, queueModifier);
          if (formation.mBestFormation < 0) {
            return;
          }

          ApplyFormationLanes(commandData, formation);
          formation.Reset();
        }
      }

      if (!otherUnits.Empty()) {
        moho::math::Vector3f groupAnchor(0.0f, 0.0f, 0.0f);
        if (ResolveGroupMoveAnchorOrDetectPatrol(selection, groupAnchor, !queueModifier)) {
          ISSUE_Command(otherUnits, commandData, clearQueue);
        } else {
          IssueAnchoredThenDragPosition(
            commandData,
            session,
            groupAnchor,
            dragWorldPos,
            clearQueue,
            [&otherUnits](const SSTICommandIssueData& data, const bool clear) {
            ISSUE_Command(otherUnits, data, clear);
          }
          );
        }
      }

      if (!rallyPointUnits.Empty()) {
        moho::math::Vector3f groupAnchor(0.0f, 0.0f, 0.0f);
        if (ResolveGroupMoveAnchorOrDetectPatrol(selection, groupAnchor, !queueModifier)) {
          ISSUE_FactoryCommand(rallyPointUnits, commandData, clearQueue);
        } else {
          IssueAnchoredThenDragPosition(
            commandData,
            session,
            groupAnchor,
            dragWorldPos,
            clearQueue,
            [&rallyPointUnits](const SSTICommandIssueData& data, const bool clear) {
            ISSUE_FactoryCommand(rallyPointUnits, data, clear);
          }
          );
        }
      }
    }

    /**
     * Keeps only the air transports out of the selection and gives them a ferry route. When every one of them is
     * already ferrying, the drag position is appended as-is.
     */
    void IssueFerryOrderForDrag(
      CWldSession& session,
      WeakSet<UserEntity>& selection,
      const moho::math::Vector3f& dragWorldPos,
      const bool clearQueue
    )
    {
      WeakSet<UserEntity> airTransports;
      WeakSet<UserEntity> landUnits;
      SplitSelectionForFerryCommand(selection, airTransports, landUnits);

      if (airTransports.Empty()) {
        return;
      }

      SSTICommandIssueData commandData(EUnitCommandType::UNITCOMMAND_Ferry);
      SetGroundTarget(commandData, dragWorldPos);

      moho::math::Vector3f groupAnchor(0.0f, 0.0f, 0.0f);
      if (ResolveGroupFerryAnchorOrDetectFerry(airTransports, groupAnchor)) {
        ISSUE_Command(airTransports, commandData, clearQueue);
        return;
      }

      IssueAnchoredThenDragPosition(
        commandData,
        session,
        groupAnchor,
        dragWorldPos,
        clearQueue,
        [&airTransports](const SSTICommandIssueData& data, const bool clear) {
        ISSUE_Command(airTransports, data, clear);
      }
      );
    }

    /**
     * Four separate transport gestures 1. drop on a TELEPORTBEACON while a teleport-capable unit is selected 2. drop on
     * a unit that itself has the CallTransport capability 3. otherwise.
     */
    void IssueTransportOrderForDrag(
      CWldSession& session,
      WeakSet<UserEntity>& selection,
      UserEntity* const hovered,
      const moho::math::Vector3f& dragWorldPos,
      const bool clearQueue
    )
    {
      if (hovered != nullptr) {
        const fa::string teleportBeaconCategory("TELEPORTBEACON");
        if (hovered->IsInCategory(teleportBeaconCategory) && SelectionContainsTeleportationUnit(selection)) {
          IssueOrderAtEntity(selection, EUnitCommandType::UNITCOMMAND_TransportUnloadUnits, *hovered, clearQueue);
          return;
        }
      }

      if (UserUnit* const hoveredUnit = hovered != nullptr ? hovered->IsUserUnit() : nullptr; hoveredUnit != nullptr) {
        const std::uint32_t hoveredCaps = GetIUnitBridge(hoveredUnit)->GetAttributes().commandCapsMask;
        if ((hoveredCaps & static_cast<std::uint32_t>(RULEUCC_CallTransport)) != 0u) {
          IssueOrderAtEntity(selection, EUnitCommandType::UNITCOMMAND_TransportReverseLoadUnits, *hovered, clearQueue);
          return;
        }
      }

      WeakSet<UserEntity> extraSelection = session.GetExtraSelectList();

      if (!extraSelection.Empty()) {
        WeakSet<UserEntity> unloadTargets(selection);

        bool onlyPods = true;
        for (UserEntity* const entity : extraSelection) {
          if (entity->mVariableData.mIsDead == 0u && entity->IsUserUnit() != nullptr) {
            (void)unloadTargets.Add(entity);

            const fa::string podCategory("POD");
            if (!entity->IsInCategory(podCategory)) {
              onlyPods = false;
            }
          }
        }

        const EUnitCommandType unloadCommand =
          onlyPods ? EUnitCommandType::UNITCOMMAND_Move : EUnitCommandType::UNITCOMMAND_TransportUnloadSpecificUnits;
        IssueOrderAtGround(unloadTargets, unloadCommand, dragWorldPos, clearQueue);
      } else {
        WeakSet<UserEntity> airTransports;
        WeakSet<UserEntity> landUnits;
        SplitSelectionForFerryCommand(selection, airTransports, landUnits);

        if (airTransports.Empty() || landUnits.Empty()) {
          IssueOrderAtGround(selection, EUnitCommandType::UNITCOMMAND_TransportUnloadUnits, dragWorldPos, clearQueue);
        } else {
          for (UserEntity* const entity : airTransports) {
            if (entity->mVariableData.mIsDead == 0u && entity->IsUserUnit() != nullptr) {
              (void)landUnits.Add(entity);
            }
          }

          IssueOrderAtGround(landUnits, EUnitCommandType::UNITCOMMAND_AssistMove, dragWorldPos, clearQueue);
        }
      }

      session.SetSelection(selection);
    }

    /**
     * Tells the selection to load into the hovered transport, splitting the rally-point holders off into a factory
     * command as every other move-like arm does.
     */
    void IssueCallTransportOrderForDrag(
      WeakSet<UserEntity>& selection,
      UserEntity& hovered,
      const bool clearQueue
    )
    {
      const bool hoveredIsAirStaging = hovered.IsInCategory(fa::string("AIRSTAGINGPLATFORM"));
      const bool hoveredIsCarrier = hovered.IsInCategory(fa::string("CARRIER"));
      const bool hoveredIsFerryBeacon = hovered.IsInCategory(fa::string("FERRYBEACON"));

      SSTICommandIssueData commandData(EUnitCommandType::UNITCOMMAND_TransportLoadUnits);
      SetEntityTarget(commandData, hovered);

      WeakSet<UserEntity> rallyPointUnits;
      WeakSet<UserEntity> otherUnits;
      SplitSelectionByRallyPointCategory(selection, rallyPointUnits, otherUnits);

      const bool loadHoveredTransportToo = (!hoveredIsFerryBeacon && !hoveredIsAirStaging) || hoveredIsCarrier;

      if (!otherUnits.Empty()) {
        if (loadHoveredTransportToo) {
          (void)otherUnits.Add(&hovered);
        }
        ISSUE_Command(otherUnits, commandData, clearQueue);
      }

      if (!rallyPointUnits.Empty()) {
        if (loadHoveredTransportToo) {
          (void)rallyPointUnits.Add(&hovered);
        }
        ISSUE_FactoryCommand(rallyPointUnits, commandData, clearQueue);
      }
    }

    /**
     * Hands the pending script command to `/lua/user/UserScriptCommand.lua:VerifyScriptCommand` and, when the script
     * sets `UserValidated`, re-issues it to exactly the units the script listed in `AuthorizedUnits`. Factories alone
     * get their rally point from an attack-move (`RouteScriptOrder`).
     */
    void IssueScriptCommandForDrag(
      WeakSet<UserEntity>& selection,
      UserEntity* const hovered,
      const moho::math::Vector3f& dragWorldPos,
      const bool clearQueue
    )
    {
      SSTICommandIssueData commandData(EUnitCommandType::UNITCOMMAND_Script);
      if (hovered != nullptr) {
        SetEntityTarget(commandData, *hovered);
      } else {
        SetGroundTarget(commandData, dragWorldPos);
      }

      LuaPlus::LuaObject verifyResult = UI_VerifyScriptCommand(selection, commandData, clearQueue);
      if (!verifyResult["UserValidated"].GetBoolean()) {
        return;
      }

      commandData.mObject = verifyResult;
      LuaPlus::LuaState* const state = verifyResult.m_state;

      scfa::fastvector_n<UserUnit*, 1> authorizedUnits{};
      {
        LuaPlus::LuaObject authorizedTable = verifyResult["AuthorizedUnits"];
        for (LuaPlus::LuaTableIterator entry(authorizedTable, 1); !entry.m_isDone; entry.Next()) {
          authorizedUnits.push_back(SCR_FromLua_UserUnit(entry.GetValue(), state));
        }
      }

      const fa::string structureCategory("STRUCTURE");
      const fa::string rallyPointCategory("RALLYPOINT");
      const auto isRallyFactory = [&](const UserUnit* const unit) {
        return unit != nullptr && unit->IsInCategory(structureCategory) && unit->IsInCategory(rallyPointCategory);
      };
      const auto issueRallyPoint = [&](const scfa::fastvector<UserUnit*>& factories) {
        IssueRallyPoint(factories, EUnitCommandType::UNITCOMMAND_AggressiveMove, dragWorldPos, clearQueue);
      };
      const auto issueScript = [&](const scfa::fastvector<UserUnit*>& units) {
        verifyResult.SetNil("AuthorizedUnits");
        ISSUE_Command(units, commandData, clearQueue);
      };

      const LuaPlus::LuaObject taskName = verifyResult["TaskName"];
      RouteScriptOrder(
        taskName.IsString() ? taskName.GetString() : "", authorizedUnits, isRallyFactory, issueRallyPoint, issueScript
      );
    }

    /**
     * While the session is previewing invalid build placements, validates the drag spot (an anchored build additionally
     * has to be inside the builder's build radius).
     */
    void DispatchBuildCommandMode(
      CommandModeData& commandMode,
      CWldSession& session,
      const bool clearQueue
    )
    {
      WeakSet<UserEntity>& selection = session.mSelection;
      const moho::math::Vector3f& dragWorldPos = commandMode.mMouseDragStart.mMouseWorldPos;
      const auto* const buildBlueprint = static_cast<const RUnitBlueprint*>(commandMode.mBlueprint);

      if (session.mShowInvalidBuildPlacementPreview) {
        const SCoordsVec2 buildPosition{dragWorldPos.x, dragWorldPos.z};

        const bool withinBuildDistance = commandMode.mMode != COMMOD_BuildAnchored ||
          USERUNIT_WithinBuildDistance(session, buildBlueprint, buildPosition);

        bool placeable = false;
        if (withinBuildDistance) {
          SOccupationResult occupation{};
          placeable = USERUNIT_CanBeBuiltAt(session, buildBlueprint, buildPosition, false, &occupation, nullptr);
        }

        if (!placeable) {
          if (
            UserCommandIssueHelper* const queuedOrder =
              FindColocatedQueuedBuildOrder(selection, dragWorldPos, buildBlueprint);
            queuedOrder != nullptr
          ) {
            ISSUE_DecreaseCommandCount(queuedOrder, 1);
          }
          return;
        }
      }

      SSTICommandIssueData commandData(EUnitCommandType::UNITCOMMAND_None);
      UI_OnCommandIssued(selection, commandData, clearQueue);
    }

    /**
     * The command-capability switch: one arm per `ERuleBPUnitCommandCaps` value the world view can put the cursor into.
     * Everything that is not called out below reduces to "issue this capability's command at the drag position".
     */
    void DispatchOrderCommandMode(
      CommandModeData& commandMode,
      CWldSession& session,
      UserEntity* const hovered,
      const bool isDragUpdate,
      const bool formationModifier,
      const bool attackMoveModifier,
      const bool queueModifier,
      const bool clearQueue
    )
    {
      WeakSet<UserEntity>& selection = session.mSelection;
      const moho::math::Vector3f& dragWorldPos = commandMode.mMouseDragStart.mMouseWorldPos;

      switch (commandMode.mCommandCaps) {
      case RULEUCC_Move:
        IssueMoveOrderForDrag(commandMode, session, selection, attackMoveModifier, queueModifier, clearQueue);
        return;

      case RULEUCC_Attack: {
        // A drag that re-targets the order it already issued withdraws that
        // order first, so the queue never grows while the cursor moves.
        if (isDragUpdate) {
          ISSUE_RemoveLastCommand(selection);
        }

        if (hovered == nullptr) {
          IssueAttackMoveToGround(session, selection, dragWorldPos, formationModifier, clearQueue);
          return;
        }

        const CFormation& formation = *session.mCurFormation;
        SSTICommandIssueData commandData(EUnitCommandType::UNITCOMMAND_Attack);
        ApplyFormationLanes(commandData, formation);
        if (selection.Size() > 1 && (formationModifier || IsFormationSettled(formation))) {
          commandData.mCommandType = EUnitCommandType::UNITCOMMAND_FormAttack;
        }
        SetEntityTarget(commandData, *hovered);

        // Several players attacking the same target with one drag get the
        // "coordinated attack" banner and share the dragged order's id.
        if (
          isDragUpdate && HasDraggedCommand(commandMode) && CanStartCoordinatedAttack(session, commandMode.mIsDragged)
        ) {
          UI_StartCursorText(
            ToMauiMousePos(commandMode.mMouseDragStart.mMouseScreenPos),
            "<LOC Engine0011>Coordinated Attack!",
            kCoordinatedAttackBannerColor,
            kCursorBannerSeconds,
            true
          );
          commandData.unk04 = commandMode.mIsDragged;
        }

        ISSUE_Command(selection, commandData, clearQueue);
        return;
      }

      case RULEUCC_Guard:
        // A settled drag formation turns a guard gesture into a formation move.
        if (IsFormationSettled(*session.mCurFormation)) {
          IssueMoveOrderForDrag(commandMode, session, selection, attackMoveModifier, queueModifier, clearQueue);
          return;
        }
        IssueGuardOrderForDrag(commandMode, session, selection, hovered, queueModifier, clearQueue);
        return;

      case RULEUCC_Patrol:
        IssuePatrolOrderForDrag(commandMode, session, selection, hovered, queueModifier, clearQueue);
        return;

      case RULEUCC_Ferry:
        IssueFerryOrderForDrag(session, selection, dragWorldPos, clearQueue);
        return;

      case RULEUCC_Transport:
        IssueTransportOrderForDrag(session, selection, hovered, dragWorldPos, clearQueue);
        return;

      case RULEUCC_CallTransport:
        if (hovered == nullptr) {
          return;
        }
        IssueCallTransportOrderForDrag(selection, *hovered, clearQueue);
        return;

      case RULEUCC_Script:
        IssueScriptCommandForDrag(selection, hovered, dragWorldPos, clearQueue);
        return;

      case RULEUCC_Reclaim: {
        if (hovered == nullptr) {
          return;
        }

        bool reclaimable = false;
        {
          const fa::string reclaimableCategory("RECLAIMABLE");
          reclaimable = hovered->IsInCategory(reclaimableCategory) || hovered->IsBeingBuilt();
        }
        if (!reclaimable) {
          return;
        }

        IssueOrderAtEntity(selection, UnitCommandCapToCommandType(commandMode.mCommandCaps), *hovered, clearQueue);
        return;
      }

      case RULEUCC_Sacrifice:
      case RULEUCC_Repair:
      case RULEUCC_Capture:
      case RULEUCC_Overcharge:
        if (hovered == nullptr) {
          return;
        }
        IssueOrderAtEntity(selection, UnitCommandCapToCommandType(commandMode.mCommandCaps), *hovered, clearQueue);
        return;

      case RULEUCC_Nuke:
      case RULEUCC_Tactical:
      case RULEUCC_SpecialAction:
        if (hovered != nullptr) {
          IssueOrderAtEntity(selection, UnitCommandCapToCommandType(commandMode.mCommandCaps), *hovered, clearQueue);
        } else {
          IssueOrderAtGround(
            selection, UnitCommandCapToCommandType(commandMode.mCommandCaps), dragWorldPos, clearQueue
          );
        }
        return;

      case RULEUCC_Invalid:
        return;

      default:
        IssueOrderAtGround(selection, UnitCommandCapToCommandType(commandMode.mCommandCaps), dragWorldPos, clearQueue);
        return;
      }
    }
  } // namespace

  /**
   * Turns one committed world-view mouse gesture into command traffic for the session's current selection. The drag
   * snapshot this object carries (`mMouseDragStart`) supplies both the world position and the hovered entity.
   */
  void CommandModeData::HandleEvent(
    CWldSession& session,
    const bool isDragUpdate
  )
  {
    const bool queueModifier = (mModifiers & COMMODMOD_Queue) != 0;
    const bool formationModifier = (mModifiers & COMMODMOD_Formation) != 0;
    const bool attackMoveModifier = (mModifiers & COMMODMOD_AttackMove) != 0;
    const bool clearQueue = !queueModifier;

    UserEntity* const hovered = DecodeHoveredDragEntity(mMouseDragStart);

    switch (mMode) {
    case COMMOD_Order:
      DispatchOrderCommandMode(
        *this, session, hovered, isDragUpdate, formationModifier, attackMoveModifier, queueModifier, clearQueue
      );
      return;

    case COMMOD_Build:
    case COMMOD_BuildAnchored:
      DispatchBuildCommandMode(*this, session, clearQueue);
      return;

    case COMMOD_Ping:
    // The jump table routes mode 7 to the same entry as `COMMOD_Ping`.
    case COMMOD_CancelCommandMode:
      UI_EndCommandMode();
      return;

    default:
      return;
    }
  }

  /**
   * Builds one Lua command-issue descriptor table (`Units`, `Blueprint`, `Target`, optional `LuaParams`, `CommandType`,
   * `Clear`) used by UI script command callbacks.
   */
  LuaPlus::LuaObject* BuildUserScriptCommandObject(
    LuaPlus::LuaObject* const outCommandObject,
    LuaPlus::LuaState* const state,
    const scfa::fastvector<UserUnit*>& units,
    const SSTICommandIssueData& commandIssueData,
    const bool doClear
  )
  {
    if (outCommandObject == nullptr || state == nullptr) {
      return outCommandObject;
    }

    outCommandObject->AssignNewTable(state, 0, 0);

    LuaPlus::LuaObject unitsTable;
    unitsTable.AssignNewTable(state, 0, 0);
    std::int32_t unitIndex = 1;
    for (UserUnit* const unit : units) {
      if (unit == nullptr) {
        ++unitIndex;
        continue;
      }

      IUnit* const iunitBridge = GetIUnitBridge(unit);
      if (iunitBridge == nullptr) {
        ++unitIndex;
        continue;
      }

      const LuaPlus::LuaObject unitLuaObject = iunitBridge->GetLuaObject();
      unitsTable.SetObject(unitIndex, unitLuaObject);
      ++unitIndex;
    }
    outCommandObject->SetObject("Units", unitsTable);

    const char* blueprintId = "";
    if (commandIssueData.mBlueprint != nullptr) {
      blueprintId = commandIssueData.mBlueprint->mBlueprintId.c_str();
    }
    outCommandObject->SetString("Blueprint", blueprintId);

    LuaPlus::LuaObject targetTable;
    targetTable.AssignNewTable(state, 0, 0);

    ESTITargetType targetType = static_cast<ESTITargetType>(std::to_underlying(commandIssueData.mTarget.mType));
    scfa::RRef targetTypeRef{};
    targetTypeRef = scfa::MakeRRef<moho::ESTITargetType>(&targetType);
    const fa::string targetTypeLexical = targetTypeRef.GetLexical();
    targetTable.SetString("Type", targetTypeLexical.c_str());

    if (commandIssueData.mTarget.mType == EAiTargetType::AITARGET_Entity) {
      const EntId targetEntityId = static_cast<EntId>(commandIssueData.mTarget.mEntityId);
      if (CWldSession* const session = WLD_GetActiveSession(); session != nullptr) {
        if (UserEntity* const targetEntity = session->LookupEntityId(targetEntityId); targetEntity != nullptr) {
          const fa::string entityIdLexical = scfa::STR_Printf("%d", static_cast<std::int32_t>(targetEntityId));
          targetTable.SetString("EntityId", entityIdLexical.c_str());

          const LuaPlus::LuaObject targetPositionObject =
            SCR_ToLua<moho::math::Vector3<float>>(state, targetEntity->mVariableData.mCurTransform.pos_);
          targetTable.SetObject("Position", targetPositionObject);
        }
      }
    } else {
      const LuaPlus::LuaObject targetPositionObject =
        SCR_ToLua<moho::math::Vector3<float>>(state, commandIssueData.mTarget.mPos);
      targetTable.SetObject("Position", targetPositionObject);
    }

    outCommandObject->SetObject("Target", targetTable);

    if (commandIssueData.mObject.m_state != nullptr) {
      const LuaPlus::LuaObject luaParams = SCR_Copy(commandIssueData.mObject, state);
      outCommandObject->SetObject("LuaParams", luaParams);
    }

    EUnitCommandType commandType = commandIssueData.mCommandType;
    scfa::RRef commandTypeRef{};
    commandTypeRef = scfa::MakeRRef<moho::EUnitCommandType>(&commandType);
    const fa::string commandTypeLexical = commandTypeRef.GetLexical();
    outCommandObject->SetString("CommandType", commandTypeLexical.c_str());
    outCommandObject->SetBoolean("Clear", doClear);
    return outCommandObject;
  }

  /**
   * Builds one script command descriptor from explicit `UserUnit*` lanes, calls
   * `/lua/user/UserScriptCommand.lua:VerifyScriptCommand`.
   */
  LuaPlus::LuaObject UI_VerifyScriptCommand(
    const scfa::fastvector<UserUnit*>& units,
    const SSTICommandIssueData& commandIssueData,
    const bool doClear
  )
  {
    CUIManager* const uiManager = static_cast<CUIManager*>(UI_GetManager());
    LuaPlus::LuaState* const state = (uiManager != nullptr) ? uiManager->mLuaState : nullptr;
    LuaPlus::LuaObject commandObject{};
    (void)BuildUserScriptCommandObject(&commandObject, state, units, commandIssueData, doClear);

    if (state == nullptr) {
      return commandObject;
    }

    LuaPlus::LuaObject commandModule = SCR_Import(state, "/lua/user/UserScriptCommand.lua");
    LuaPlus::LuaObject verifyScriptCommand = commandModule["VerifyScriptCommand"];
    LuaPlus::LuaFunction<LuaPlus::LuaObject> verifyScriptCommandFn(verifyScriptCommand);
    try {
      return verifyScriptCommandFn.Call_Object_Obj(commandObject);
    } catch (const std::exception& exception) {
      scfa::Warnf(
        "Error running '/lua/user/UserScriptCommand.lua:VerifyScriptCommand': %s",
        exception.what() != nullptr ? exception.what() : "<unknown>"
      );
    } catch (...) {
      scfa::Warnf("Error running '/lua/user/UserScriptCommand.lua:VerifyScriptCommand': %s", "<unknown>");
    }

    return commandObject;
  }

  /**
   * Converts one selected weak-set of user entities into live `UserUnit*`
   * lanes and forwards to the explicit-unit `UI_VerifyScriptCommand` overload.
   */
  LuaPlus::LuaObject UI_VerifyScriptCommand(
    const WeakSet<UserEntity>& entities,
    const SSTICommandIssueData& commandIssueData,
    const bool doClear
  )
  {
    scfa::fastvector_n<UserUnit*, 2> selectedUnits{};
    const std::int32_t entityCount = static_cast<std::int32_t>(entities.Size());
    if (entityCount > 0) {
      selectedUnits.reserve(static_cast<std::size_t>(entityCount));
    }

    for (UserEntity* const selectedEntity : entities) {
      UserUnit* const selectedUnit = selectedEntity != nullptr ? selectedEntity->IsUserUnit() : nullptr;
      if (selectedUnit != nullptr) {
        selectedUnits.push_back(selectedUnit);
      }
    }

    return UI_VerifyScriptCommand(selectedUnits, commandIssueData, doClear);
  }

  /**
   * Builds one Lua command descriptor table from explicit `UserUnit*` lanes and
   * invokes `/lua/ui/game/commandmode.lua:OnCommandIssued`.
   */
  void UI_OnCommandIssued(
    const scfa::fastvector<UserUnit*>& units,
    const SSTICommandIssueData& commandIssueData,
    const bool doClear
  )
  {
    CUIManager* const uiManager = static_cast<CUIManager*>(UI_GetManager());
    LuaPlus::LuaState* const state = (uiManager != nullptr) ? uiManager->mLuaState : nullptr;
    if (state == nullptr) {
      return;
    }

    LuaPlus::LuaObject commandObject{};
    (void)BuildUserScriptCommandObject(&commandObject, state, units, commandIssueData, doClear);

    LuaPlus::LuaObject commandModeModule = SCR_Import(state, "/lua/ui/game/commandmode.lua");
    LuaPlus::LuaObject onCommandIssued = commandModeModule["OnCommandIssued"];
    LuaPlus::LuaFunction callback(onCommandIssued);

    try {
      callback.Call_Object(commandObject);
    } catch (const std::exception& exception) {
      scfa::Warnf(
        "Failure while running '/lua/ui/game/commandmode.lua:OnCommandIssued': %s",
        exception.what() != nullptr ? exception.what() : "<unknown>"
      );
    } catch (...) {
      scfa::Warnf("Failure while running '/lua/ui/game/commandmode.lua:OnCommandIssued': %s", "<unknown>");
    }
  }

  /**
   * Converts one selected weak-set of user entities into live `UserUnit*`
   * lanes and forwards to the explicit-unit `UI_OnCommandIssued` overload.
   */
  void UI_OnCommandIssued(
    const WeakSet<UserEntity>& entities,
    const SSTICommandIssueData& commandIssueData,
    const bool doClear
  )
  {
    scfa::fastvector_n<UserUnit*, 2> selectedUnits{};
    const std::int32_t entityCount = static_cast<std::int32_t>(entities.Size());
    if (entityCount > 0) {
      selectedUnits.reserve(static_cast<std::size_t>(entityCount));
    }

    for (UserEntity* const selectedEntity : entities) {
      UserUnit* const selectedUnit = selectedEntity != nullptr ? selectedEntity->IsUserUnit() : nullptr;
      if (selectedUnit != nullptr) {
        selectedUnits.push_back(selectedUnit);
      }
    }

    UI_OnCommandIssued(selectedUnits, commandIssueData, doClear);
  }

  /**
   * Converts one selected weak-set of user entities into live `UserUnit*` lanes (inline-buffered fastvector, capacity
   * pre-reserved from the set size) and forwards to the explicit-unit `ISSUE_Command(fastvector)` overload.
   */
  void ISSUE_Command(
    const WeakSet<UserEntity>& entities,
    const SSTICommandIssueData& commandIssueData,
    const bool clearQueue
  )
  {
    scfa::fastvector_n<UserUnit*, 2> selectedUnits{};
    const std::int32_t entityCount = static_cast<std::int32_t>(entities.Size());
    if (entityCount > 0) {
      selectedUnits.reserve(static_cast<std::size_t>(entityCount));
    }

    for (UserEntity* const selectedEntity : entities) {
      UserUnit* const selectedUnit = selectedEntity != nullptr ? selectedEntity->IsUserUnit() : nullptr;
      if (selectedUnit != nullptr) {
        selectedUnits.push_back(selectedUnit);
      }
    }

    ISSUE_Command(selectedUnits, commandIssueData, clearQueue);
  }

  void CWldSession::ReleaseDrag(
    const EMauiEventModifier modifiers
  )
  {
    constexpr std::uint32_t kShiftMask = std::to_underlying(MEM_Shift);
    constexpr std::uint32_t kCtrlMask = std::to_underlying(MEM_Ctrl);
    constexpr std::uint32_t kAltMask = std::to_underlying(MEM_Alt);
    constexpr std::uint32_t kShiftCtrlMask = kShiftMask | kCtrlMask;

    const std::uint32_t modifierBits = std::to_underlying(modifiers);
    fa::vector<UserUnit*> nextSelection{};

    UserEntity* const hoveredEntity = this->GetHoveredUserEntity();
    UserUnit* const hoveredUnit = hoveredEntity != nullptr ? hoveredEntity->IsUserUnit() : nullptr;

    if (ui_DebugAltClick && (modifierBits & kAltMask) != 0u && hoveredEntity != nullptr) {
      UserArmy* const hoveredArmy = hoveredEntity->mArmy;
      if (hoveredArmy != nullptr && hoveredArmy != GetFocusUserArmy()) {
        SetSelectionUnits(nextSelection);
        RequestFocusArmy(static_cast<int>(hoveredArmy->mArmyIndex));
        return;
      }
    }

    if (!CanSelectUnit(hoveredUnit)) {
      if ((modifierBits & kShiftCtrlMask) == 0u) {
        SetSelectionUnits(nextSelection);
      }
      return;
    }

    if ((modifierBits & kCtrlMask) != 0u) {
      fa::vector<UserUnit*> currentSelection{};
      GetSelectionUnits(currentSelection);

      const IUnit* const hoveredBridge = GetIUnitBridge(hoveredUnit);
      const RUnitBlueprint* const targetBlueprint = hoveredBridge != nullptr ? hoveredBridge->GetBlueprint() : nullptr;

      if ((modifierBits & kShiftMask) != 0u) {
        if (ContainsUnitPtr(currentSelection, hoveredUnit)) {
          for (UserUnit* const selectedUnit : currentSelection) {
            const IUnit* const selectedBridge = GetIUnitBridge(selectedUnit);
            if (selectedBridge == nullptr || selectedBridge->GetBlueprint() != targetBlueprint) {
              AppendUnitUnique(nextSelection, selectedUnit);
            }
          }

          SetSelectionUnits(nextSelection);
          return;
        }

        nextSelection = currentSelection;
      }

      fa::vector<UserUnit*> allSessionUnits{};
      CollectSessionUserUnits(this, allSessionUnits);
      const UserArmy* const focusArmy = GetFocusUserArmy();
      for (UserUnit* const sessionUnit : allSessionUnits) {
        if (sessionUnit == nullptr || sessionUnit->IsBeingBuilt()) {
          continue;
        }

        const IUnit* const sessionBridge = GetIUnitBridge(sessionUnit);
        if (sessionBridge == nullptr || sessionBridge->IsDead()) {
          continue;
        }

        const UserEntity* const sessionEntity = static_cast<const UserEntity*>(sessionUnit);
        if (sessionEntity == nullptr || sessionEntity->mArmy != focusArmy) {
          continue;
        }

        if (sessionBridge->GetBlueprint() != targetBlueprint) {
          continue;
        }

        AppendUnitUnique(nextSelection, sessionUnit);
      }

      SetSelectionUnits(nextSelection);
      return;
    }

    if ((modifierBits & kShiftMask) != 0u) {
      GetSelectionUnits(nextSelection);
      if (ContainsUnitPtr(nextSelection, hoveredUnit)) {
        RemoveUnitIfPresent(nextSelection, hoveredUnit);
      } else {
        AppendUnitUnique(nextSelection, hoveredUnit);
      }
    } else {
      AppendUnitUnique(nextSelection, hoveredUnit);
    }

    SetSelectionUnits(nextSelection);
  }

  void CWldSession::HandleDoubleClickSelection(
    CameraImpl* const camera
  )
  {
    UserEntity* const hoveredEntity = this->GetHoveredUserEntity();
    if (hoveredEntity == nullptr) {
      return;
    }

    UserUnit* const hoveredUnit = hoveredEntity->IsUserUnit();
    if (hoveredUnit == nullptr) {
      return;
    }

    // Added in our engine implementation (`ui_FactoryPreOrders`): a planned factory is selected by its own
    // click only; a double click on it leaves that selection, and a double click on a factory skips the
    // planned ones (below).
    if (PlannedFactoryManager::IsPlannedProxyUnit(hoveredUnit)) {
      return;
    }

    // The category test itself has no effect.

    if (hoveredEntity->mArmy != GetFocusUserArmy()) {
      return;
    }

    const IUnit* const hoveredBridge = GetIUnitBridge(hoveredUnit);
    if (hoveredBridge == nullptr) {
      return;
    }

    const RUnitBlueprint* const targetBlueprint = hoveredBridge->GetBlueprint();
    fa::vector<UserUnit*> nextSelection{};
    GetSelectionUnits(nextSelection);

    auto* const frustumUnits = camera != nullptr ? camera->GetArmyUnitsInFrustum() : nullptr;
    if (frustumUnits != nullptr) {
      for (const WeakPtr<UserEntity>& weakRef : *frustumUnits) {
        UserEntity* const entity = weakRef.GetObjectPtr();
        if (entity == nullptr) {
          continue;
        }

        UserUnit* const unit = entity->IsUserUnit();
        if (unit == nullptr || unit == hoveredUnit || PlannedFactoryManager::IsPlannedProxyUnit(unit)) {
          continue;
        }

        IUnit* const unitBridge = GetIUnitBridge(unit);
        if (unitBridge == nullptr || unitBridge->IsDead() || unitBridge->DestroyQueued()) {
          continue;
        }

        if (!CanSelectUnit(unit)) {
          continue;
        }

        if (unitBridge->GetBlueprint() != targetBlueprint) {
          continue;
        }

        if (unitBridge->IsUnitState(UNITSTATE_BeingUpgraded)) {
          continue;
        }

        AppendUnitUnique(nextSelection, unit);
      }
    }

    SetSelectionUnits(nextSelection);
  }

  CommandModeData* CWldSession::GetLeftMouseButtonAction(
    CommandModeData* const outMode,
    const MouseInfo* const mouseInfo,
    const int modifiers
  )
  {
    if (!outMode) {
      return nullptr;
    }

    CommandModeData mode{};
    mode.mMode = COMMOD_None;
    mode.mCommandCaps = RULEUCC_None;
    mode.mBlueprint = nullptr;
    mode.mModifiers = modifiers;
    mode.mIsDragged = -1;
    mode.mMouseDragEnd = MouseInfo{};
    mode.mMouseDragEnd.mIsDragger = -1;

    if (mouseInfo) {
      mode.mMouseDragStart = *mouseInfo;
      mode.mIsDragged = mouseInfo->mIsDragger;

      if (mouseInfo->mHitValid != 0u) {
        bool resolvedByUi = false;
        if (mState && FocusArmy >= 0) {
          const std::size_t focusIndex = static_cast<std::size_t>(FocusArmy);
          if (focusIndex < userArmies.size() && userArmies[focusIndex] != nullptr) {
            UICommandModeData uiMode{};
            UI_GetCommandMode(uiMode);
            {
              if (uiMode.mMode.empty()) {
                resolvedByUi = false;
              } else if (uiMode.mMode == "order") {
                resolvedByUi = true;
                mode.mMode = COMMOD_Order;

                // against a fixed list. It is decoded through reflection
                // straight into `mode.mCommandCaps`:
                //
                // The enum registers its lexicals as "RULEUCC_Move",
                // "RULEUCC_Repair", ... (RUnitBlueprintEnumTypeInfo.cpp), which
                // is exactly what the UI sends. The previous two strcmps looked
                // for bare "Transport"/"CallTransport" and so matched nothing at
                // all: every command-panel order - repair, reclaim, guard,
                // patrol, move - resolved with mCommandCaps left at
                // RULEUCC_None and was silently dropped.
                LuaPlus::LuaObject commandName = moho::SCR_GetLuaTableField(mState, uiMode.mPayload, "name");
                if (
                  const char* const commandCapsName = commandName ? commandName.GetString() : nullptr;
                  commandCapsName != nullptr
                ) {
                  scfa::RRef capsRef{};
                  capsRef = scfa::MakeRRef<moho::ERuleBPUnitCommandCaps>(&mode.mCommandCaps);
                  if (capsRef.mType != nullptr) {
                    (void)capsRef.mType->SetLexical(capsRef, commandCapsName);
                  }
                }
              } else if (uiMode.mMode == "build" || uiMode.mMode == "buildanchored") {
                resolvedByUi = true;
                LuaPlus::LuaObject blueprintNameField = moho::SCR_GetLuaTableField(mState, uiMode.mPayload, "name");
                if (blueprintNameField && blueprintNameField.IsString()) {
                  const char* const blueprintName = blueprintNameField.GetString();
                  RResId blueprintId{};
                  blueprintId.name = blueprintName ? blueprintName : "";

                  void* const blueprint =
                    mRules ? static_cast<RRuleGameRules*>(mRules)->GetUnitBlueprint(blueprintId) : nullptr;
                  if (blueprint) {
                    mode.mMode = (uiMode.mMode == "build") ? COMMOD_Build : COMMOD_BuildAnchored;
                    mode.mBlueprint = blueprint;
                  }
                }
              } else if (uiMode.mMode == "ping") {
                resolvedByUi = true;
                mode.mMode = COMMOD_Ping;
              } else if (!uiMode.mMode.empty()) {
                resolvedByUi = true;
                scfa::Warnf("CWldSession::GetLeftMouseButtonAction invalid command mode: %s", uiMode.mMode.c_str());
              }
            }
          }
        }

        if (!resolvedByUi) {
          // COMMOD_Reclaim here is the drag of the command node under the cursor (`UICommandDragger`), also
          // over a planned factory: its engineer's build order is moved that way. A click on the planned
          // factory's own order selects it (`UICommandDragger::DragRelease`).
          mode.mMode = DefaultModeFromDrag(mouseInfo->mIsDragger);
        }
      }
    }

    *outMode = mode;
    return outMode;
  }
} // namespace moho

/**
 * Resolves the command a right-mouse click issues for the current selection given the cursor state (hover target, drag
 * id, modifiers).
 */
moho::CommandModeData* func_GetRightMouseButtonAction(
  moho::CommandModeData* out,
  moho::MouseInfo* mouseInfo,
  int modifiers,
  moho::CWldSession* wldSession
)
{
  using namespace moho;

  // Seed defaults from the cursor snapshot + modifiers.
  CommandModeData commandModeData(*mouseInfo, modifiers);

  // No valid focus army (observer) -> return the default (empty) command mode.
  if (wldSession->FocusArmy < 0 || wldSession->userArmies[wldSession->FocusArmy] == nullptr) {
    *out = commandModeData;
    return out;
  }

  // An active UI command mode (a build placement, a ping, a targeting order the
  // UI started) does not resolve a right-click into an order - it resolves it
  // into "cancel the mode you are in".
  //
  // `CommandModeData::HandleEvent` routes mode 7 to `UI_EndCommandMode`, so the
  // matching right-button release tears the placement down. Returning `out`
  // untouched left it `COMMOD_None`, and the release arm skips `COMMOD_None`
  // entirely - which is why right-clicking never discarded a building you were
  // about to place.
  UICommandModeData commandMode{};
  UI_GetCommandMode(commandMode);
  if (!commandMode.mMode.empty()) {
    commandModeData.mMode = COMMOD_CancelCommandMode;
    *out = commandModeData;
    return out;
  }

  // Accumulate the union of command caps over every live selected user-unit.
  // `categoryOrdinals` collects each selected blueprint's category-bit index,
  // so it is built and then destructed at scope end.
  BVIntSet categoryOrdinals;
  ERuleBPUnitCommandCaps selectionCommandCaps = RULEUCC_None;
  {
    for (UserEntity* const selectedEntity : wldSession->mSelection) {
      (void)categoryOrdinals.Add(static_cast<unsigned int>(selectedEntity->mParams.mBlueprint->mBlueprintOrdinal));
      if (UserUnit* const selectedUnit = selectedEntity->IsUserUnit()) {
        selectionCommandCaps = static_cast<ERuleBPUnitCommandCaps>(
          selectionCommandCaps | GetIUnitBridge(selectedUnit)->GetAttributes().commandCapsMask
        );
      }
    }
  }

  UserEntity* hoverEntity = mouseInfo->HoveredEntity();
  // Added in our engine implementation (`ui_FactoryPreOrders`): hovering a planned factory, units
  // that can assist get an engineer that will build it as their target, and the rest get the ground
  // under it.
  if (hoverEntity != nullptr && PlannedFactoryManager::IsPlannedProxyUnit(hoverEntity->IsUserUnit())) {
    const PlannedUnitProxy* const proxy = PlannedFactoryManager::Get().FindByUserUnit(hoverEntity->IsUserUnit());
    UserEntity* builder = nullptr;
    if (proxy != nullptr && (selectionCommandCaps & RULEUCC_Repair) != 0) {
      for (const PlannedUnitProxy::Builder& entry : proxy->mBuilders) {
        builder = wldSession->LookupEntityId(static_cast<EntId>(entry.builderId));
        if (builder != nullptr) {
          break;
        }
      }
    }
    hoverEntity = builder;
  }

  if (hoverEntity == nullptr) {
    // No hover: consult the command the cursor is dragging. An attack/form-
    // attack command with an attack-capable selection resolves to an
    // Order+Attack; otherwise fall through to the move tail.
    //
    // `mCommandManager->mCommands.find(mIsDragger)` -- called twice, once per
    // comparison -- so a pending local SetCommandType edit counts, not just the
    // replicated `mVariableData.mCmdType`.
    CommandManager* const commandManager = wldSession->mCommandManager;
    UserCommandIssueHelper* const helper =
      commandManager != nullptr ? FindCommandIssueHelper(*commandManager, mouseInfo->mIsDragger) : nullptr;
    if (
      helper != nullptr &&
      (ResolveCommandIssueHelperCommandType(*helper) == EUnitCommandType::UNITCOMMAND_Attack ||
       ResolveCommandIssueHelperCommandType(*helper) == EUnitCommandType::UNITCOMMAND_FormAttack) &&
      (selectionCommandCaps & RULEUCC_Attack) != 0
    ) {
      commandModeData.mMode = COMMOD_Order;
      commandModeData.mCommandCaps = RULEUCC_Attack;
    } else if ((selectionCommandCaps & RULEUCC_Move) != 0) {
      commandModeData.mMode = COMMOD_Order;
      commandModeData.mCommandCaps = RULEUCC_Move;
    }
    commandModeData.mIsDragged = mouseInfo->mIsDragger;
    *out = commandModeData;
    return out;
  }

  // --- Hover branch --------------------------------------------------------
  const bool isBeingBuilt = hoverEntity->IsBeingBuilt();
  const bool isFerryBeacon = hoverEntity->IsInCategory(fa::string("FERRYBEACON"));
  const bool isCampaignGate = hoverEntity->IsInCategory(fa::string("CAMPAIGNGATE"));

  // Reclaim eligibility: RECLAIMABLE (or under-construction) targets are
  // reclaim-valid; everything else is not.
  bool reclaimTargetValid = true;
  if (hoverEntity->mParams.mBlueprint != nullptr) {
    const bool reclaimable = hoverEntity->IsInCategory(fa::string("RECLAIMABLE")) || hoverEntity->IsBeingBuilt();
    if (!reclaimable) {
      reclaimTargetValid = false;
    }
  } else {
    reclaimTargetValid = false;
  }

  bool mCapturable = false;
  if (UserUnit* const hoverUnitForCaps = hoverEntity->IsUserUnit()) {
    mCapturable = GetIUnitBridge(hoverUnitForCaps)->GetAttributes().mCapturable;
    // When the unit is busy it is neither reclaimable nor capturable via
    // right-click.
    if (hoverEntity->IsUserUnit()->mUnitVarDat.mIsBusy) {
      reclaimTargetValid = false;
      mCapturable = false;
    }
  }

  bool isEnemy = false;
  bool isAlly = false;
  UserArmy* const focusArmy = (wldSession->FocusArmy < 0) ? nullptr : wldSession->userArmies[wldSession->FocusArmy];
  UserArmy* const hoverArmy = hoverEntity->mArmy;
  if (hoverArmy != nullptr && focusArmy != nullptr) {
    isEnemy = focusArmy->IsEnemy(hoverArmy->mArmyIndex);
    isAlly = focusArmy->IsAlly(hoverArmy->mArmyIndex);
  }

  UserUnit* const hoverUnit = hoverEntity->IsUserUnit();

  bool resolved = false;

  if (!(isEnemy && (selectionCommandCaps & RULEUCC_Attack) != 0 &&
        AnySelectedUnitCanAttackHover(hoverEntity, wldSession))) {
    // Capture: a non-allied, finished, capturable target with capture-capable
    // selection resolves to Order+Capture.
    if (!isAlly && !isBeingBuilt && mCapturable && (selectionCommandCaps & RULEUCC_Capture) != 0) {
      commandModeData.mMode = COMMOD_Order;
      commandModeData.mCommandCaps = RULEUCC_Capture;
      resolved = true;
    }

    // Reclaim: enemy / ownerless / reclaim-friendly targets that are reclaim
    // valid with reclaim-capable selection resolve to Order+Reclaim.
    if (!resolved) {
      const bool reclaimEligible =
        (isEnemy || hoverArmy == nullptr || hoverEntity->IsInCategory(fa::string("RECLAIMFRIENDLY"))) &&
        reclaimTargetValid && (selectionCommandCaps & RULEUCC_Reclaim) != 0;
      if (reclaimEligible) {
        commandModeData.mMode = COMMOD_Order;
        commandModeData.mCommandCaps = RULEUCC_Reclaim;
        resolved = true;
      }
    }

    // Transport chains only apply when the hover target belongs to the focus army.
    if (!resolved && hoverArmy == focusArmy) {
      if (
        (selectionCommandCaps & RULEUCC_CallTransport) != 0 &&
        SelectionHasTransportForTarget(&wldSession->mSelection, hoverEntity)
      ) {
        commandModeData.mMode = COMMOD_Order;
        commandModeData.mCommandCaps = RULEUCC_CallTransport;
        resolved = true;
      } else if (
        hoverUnit != nullptr &&
        (GetIUnitBridge(hoverUnit)->GetAttributes().commandCapsMask & RULEUCC_CallTransport) != 0 &&
        HoverTransportAcceptsSelection(&wldSession->mSelection, hoverEntity)
      ) {
        commandModeData.mMode = COMMOD_Order;
        commandModeData.mCommandCaps = RULEUCC_Transport;
        resolved = true;
      } else if (isFerryBeacon && AllSelectedAreFactories(&wldSession->mSelection, wldSession)) {
        commandModeData.mMode = COMMOD_Order;
        commandModeData.mCommandCaps = RULEUCC_CallTransport;
        resolved = true;
      }
    }

    const ERuleBPUnitCommandCaps selectionCommandCapsTail = selectionCommandCaps;

    if (!resolved) {
      if (isEnemy) {
        // Attack-capable but nothing in the selection can actually attack the
        // hover -> mark the order invalid (`RULEUCC_Invalid`).
        if ((selectionCommandCaps & RULEUCC_Attack) != 0 && !AnySelectedUnitCanAttackHover(hoverEntity, wldSession)) {
          commandModeData.mMode = COMMOD_Order;
          commandModeData.mCommandCaps = RULEUCC_Invalid;
          resolved = true;
        }
        // else: fall through to the move tail.
      } else {
        const std::int32_t guardCap = selectionCommandCaps & RULEUCC_Guard;

        if (!OPTIONS_GetBool("switch_right_click_behavior")) {
          // Normal right-click behavior.
          const std::int32_t repairCap = selectionCommandCapsTail & RULEUCC_Repair;

          // Repair-if-under-construction: repair-capable selection over an
          // under-construction target that is mobile, or neither factory nor silo.
          bool repairUnderConstruction = false;
          if (repairCap != 0 && hoverEntity->IsBeingBuilt()) {
            if (UserUnit* const builtUnit = hoverEntity->IsUserUnit()) {
              if (
                GetIUnitBridge(builtUnit)->IsMobile() ||
                (!hoverEntity->IsInCategory(fa::string("FACTORY")) && !hoverEntity->IsInCategory(fa::string("SILO")))
              ) {
                repairUnderConstruction = true;
              }
            }
          }
          if (repairUnderConstruction) {
            commandModeData.mMode = COMMOD_Order;
            commandModeData.mCommandCaps = RULEUCC_Repair;
            resolved = true;
          }

          // Guard: guard-capable selection over a non-campaign-gate hovered unit
          // that is not the first selection member, while a formation is active.
          if (
            !resolved && guardCap != 0 && !isCampaignGate && hoverUnit != nullptr &&
            !wldSession->UnitFirstInSelection(hoverUnit) && wldSession->mCurFormation->mTimeLeft > 0.0f
          ) {
            commandModeData.mMode = COMMOD_Order;
            commandModeData.mCommandCaps = RULEUCC_Guard;
            resolved = true;
          }

          // Repair (finished target): allied damaged target, or a hovered unit
          // that reports the upgrading unit-state.
          if (
            !resolved && repairCap != 0 &&
            ((isAlly && hoverEntity->mVariableData.mMaxHealth > hoverEntity->mVariableData.mHealth) ||
             (hoverUnit != nullptr && GetIUnitBridge(hoverUnit)->IsUnitState(UNITSTATE_Upgrading)))
          ) {
            commandModeData.mMode = COMMOD_Order;
            commandModeData.mCommandCaps = RULEUCC_Repair;
            resolved = true;
          }
          // else: fall through to the move tail.
        } else {
          // Switched right-click behavior: repair is prioritised over guard.
          if (
            (selectionCommandCapsTail & RULEUCC_Repair) != 0 &&
            ((isAlly && hoverEntity->mVariableData.mMaxHealth > hoverEntity->mVariableData.mHealth) ||
             (hoverUnit != nullptr && GetIUnitBridge(hoverUnit)->IsUnitState(UNITSTATE_Upgrading)))
          ) {
            commandModeData.mMode = COMMOD_Order;
            commandModeData.mCommandCaps = RULEUCC_Repair;
            resolved = true;
          } else if (guardCap != 0) {
            commandModeData.mMode = COMMOD_Order;
            commandModeData.mCommandCaps = RULEUCC_Guard;
            resolved = true;
          }
          // else: fall through to the move tail.
        }
      }
    }

    // Move tail: a move-capable selection defaults to Order+Move.
    if (!resolved) {
      if ((selectionCommandCapsTail & RULEUCC_Move) != 0) {
        commandModeData.mMode = COMMOD_Order;
        commandModeData.mCommandCaps = RULEUCC_Move;
      }
      resolved = true;
    }
  } else {
    // Enemy target, attack-capable selection that can attack it -> Order+Attack.
    commandModeData.mMode = COMMOD_Order;
    commandModeData.mCommandCaps = RULEUCC_Attack;
    resolved = true;
  }

  // Finalize: stamp the drag id and copy the resolved state out.
  commandModeData.mIsDragged = mouseInfo->mIsDragger;
  *out = commandModeData;
  return out;
}
