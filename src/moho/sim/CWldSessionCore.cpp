// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
#include "moho/net/CClientManagerImpl.h"
#include "moho/sim/SimDriver.h"
#include "moho/sim/SimKeyframe.h"
#include "moho/sim/CWldSessionPrivate.h"

#include "moho/core/PaceLog.h"
#include "moho/ui/CUIWorldMesh.h"
#include "moho/sim/CBackgroundTaskControl.h"
#include "moho/sim/CWldMap.h"
#include "moho/sim/STIMap.h"
#include "moho/render/DynamicLights.h"
#include "moho/render/lights/LightFeeds.h"
#include "moho/render/WRenViewport.h"
#include "moho/sim/PlannedFactoryProxy.h"
#include "moho/terrain/water/Waterfall.h"

namespace moho
{

  // Beat-scoped console toggles, defined in `moho/misc/RuntimeTuningGlobals.cpp`.
  extern bool ren_FogOfWar;
  extern bool dbg_Metronome;
  extern bool wld_RunWithTheWind;

  /// Lazily-bound engine-stat handles. `DoBeat` publishes how many units it
  /// ticked; `SessionFrame` publishes how many beats the drain consumed.
  StatItem* sEngineStat_UserSync_SessionTick_NumTickers = nullptr;
  StatItem* sEngineStat_Sync_Count = nullptr;

  /// Added in our engine implementation (wld_FrameClock): whether the current session has
  /// shown a tick yet, and whether the app should start its frame-time window afresh
  /// (`WLD_TakeFrameClockReset`). Main thread only.
  bool gSessionShowedTick = false;
  bool gFrameClockResetPending = false;

  /// Added in our engine implementation: this client's ready message waits for the frame after
  /// the one that built the game interface (WLD_DoPostInitializing). Main thread only.
  bool gReadyAfterFirstFrame = false;

  bool WLD_TakeFrameClockReset() noexcept
  {
    const bool pending = gFrameClockResetPending;
    gFrameClockResetPending = false;
    return pending;
  }
  bool UI_SelectAnything = false;
  // Added in our engine implementation (`ui_IconRecords`): counts applied sync beats on the
  // user side, so the strategic-icon pass can tell that no entity changed since it last looked.
  // Main thread only.
  std::uint64_t gUserSyncBeats = 0u;
  namespace
  {

    // `DestroyBuildTemplateInfo` (per-element blueprint-id string release) and
    // `DestroyBuildTemplateRange` (the loop over it) are the compiler's per-element/range
    // release for `SBuildTemplateInfo`'s `fa::string mBlueprintId` member -- the same release
    // `SBuildTemplateInfo`'s implicit destructor already performs. Now that
    // `scfa::fastvector_n<SBuildTemplateInfo, 16>` is `scfa::fastvector_n<SBuildTemplateInfo, 16>`
    // (CWldSession.h), that release happens through the container's own element lifetime
    // (array-new/delete[] on the heap arm, implicit dtor on scope exit / overwrite-by-assignment
    // on the inline arm -- see `FastVectorN::ResetInline_`/`GrowInsertDeepCopy` in FastVector.h)
    // rather than a hand-rolled per-type free function; there is no separate body to recover
    // them into.

    void SortBuildTemplateRangeByOrder(
      SBuildTemplateInfo* const begin,
      SBuildTemplateInfo* const end
    )
    {
      if (begin == nullptr || end == nullptr || begin == end || begin + 1 == end) {
        return;
      }

      // `fa::sort` rather than `std::sort` because only the former models VC8's
      // introsort exactly: the same 32-element insertion-sort cutoff, the same
      // 40-element ninther threshold in the median pick, and the same
      // three-quarters recursion budget before it falls back to heapsort.
      fa::sort(begin, end, [](const SBuildTemplateInfo& lhs, const SBuildTemplateInfo& rhs) noexcept {
        return lhs.mBuildOrder < rhs.mBuildOrder;
      });
    }

    void BuildSelectionSyncMask(
      const WeakSet<UserEntity>& selection,
      SSyncFilterMaskBlock& outMask
    )
    {
      BVIntSet selectionIds{};
      for (UserEntity* const entity : selection) {
        if (entity->IsUserUnit() != nullptr) {
          (void)selectionIds.Add(static_cast<unsigned int>(entity->mParams.mEntityId));
        }
      }

      outMask = selectionIds;
    }

    [[nodiscard]] bool ApplyTerrainPlayableRect(
      IWldTerrainRes* const terrainRes,
      const scfa::Rect2i& playableRect
    )
    {
      if (terrainRes == nullptr) {
        return false;
      }
      return terrainRes->SetPlayableMapRect(playableRect);
    }
  } // namespace

  MouseInfo& CWldSession::CursorInfo() noexcept
  {
    return mCursorInfo;
  }

  const MouseInfo& CWldSession::CursorInfo() const noexcept
  {
    return mCursorInfo;
  }

  CWldSession::CWldSession(
    fa::auto_ptr<LuaPlus::LuaState>& state,
    fa::auto_ptr<RRuleGameRules>& rulesOwner,
    fa::auto_ptr<CWldMap>& wldMap,
    SWldSessionInfo& sessionInfo
  )
  {
    mState = state.release();
    mCurThread = nullptr;
    mRules = static_cast<RRuleGameRulesImpl*>(rulesOwner.release());
    mWldMap = wldMap.release();
    // The session's own launch-info owner starts empty; the constructor
    // reads the launch info from `sessionInfo`. Only a single-player, non-replay
    // load gives the session one afterwards (`WLD_DoLoading`), and
    // `RestartSession`, `SessionCanRestart` and saving test it. Copying it here
    // let a replay or a multiplayer game restart; a replay has no local command
    // source, so the restart read past the command sources.
    const std::shared_ptr<LaunchInfoBase>& sessionLaunchInfo = sessionInfo.mLaunchInfo;

    mMapName = sessionInfo.mMapName;

    // It allocates the map-tree head sentinel and the root shard-data lane;
    // without it every `Register` from a UserEntity ctor finds a null tree head
    // and silently drops the entry, so unit picking, band-box selection and every
    // area query see an empty database. That is `mEntitySpatialDb`'s own
    // constructor, run as a member in that order. , immediately after that ctor,
    // is `mExtraSelection`'s own constructor (self-linked, count zero).
    // mBuildTemplates (scfa::fastvector_n<SBuildTemplateInfo, 16>) already rebound
    // itself to inline storage via its own default constructor, which runs
    // implicitly before this body. No manual lane wiring needed.
    mBuildTemplateArg1 = 0.0f;
    mBuildTemplateArg2 = 0.0f;

    // now (moho/command/CommandManager.h) but its constructor is not lifted
    // yet, so the field is still left null here. The session owns one command
    // manager, stamped with the command source it issues under.
    mCommandManager = new CommandManager(sessionInfo.mSourceId);

    // Current build/move formation. The session frame calls into it
    // unconditionally through `CFormation::UpdateOrientation`, so leaving it
    // null faults on the first frame after the session starts playing.
    mCurFormation = new CFormation();
    // The renderer draws this session's map from here on (`sWldMap = mWldMap`).
    sWldMap = mWldMap;
    mDebugCanvas = {};
    mBeatDebugCanvas = {};
    mSimResources = {};
    // `mOrphans` and `mVizUpdates` are constructed as members.

    mGameTick = 0;
    mLastBeatWasTick = 0;
    mTimeSinceLastTick = 0.0f;
    gSessionShowedTick = false;
    mSessionPauseStateA = 0;
    mRequestingPauseState = 0;
    mRequestingPause = 0;
    mPauseRequester = 0;
    mReplayIsPaused = 0;

    ourCmdSource = static_cast<std::int32_t>(sessionInfo.mSourceId);
    IsReplay = sessionInfo.mIsReplay;
    IsBeingRecorded = sessionInfo.mIsBeingRecorded;
    IsMultiplayer = sessionInfo.mIsMultiplayer;
    IsGameOver = 0;

    // Added in our engine implementation (issues #216, #218): the desync dump's header names the
    // map, the game mods and the session kind; telemetry is sent for live multiplayer games
    // only.
    CDesyncRecorder::SetSessionInfo(
      mMapName.c_str(),
      sessionLaunchInfo != nullptr ? sessionLaunchInfo->mGameMods.c_str() : "",
      IsReplay,
      IsMultiplayer
    );

    if (const LaunchInfoBase* const launchInfo = sessionLaunchInfo.get(); launchInfo != nullptr) {
      // One null army slot per launch-info army: the run has to exist before
      // the first beat, because `DoBeat` addresses it by army index
      // (`userArmies[army->mArmyIndex] = army`) rather than appending, and
      // every consumer indexes it the same way - `cfunc_IsObserverL`
      // dereferences `userArmies[FocusArmy]` the moment the in-game UI asks
      // whether the local player is an observer.
      userArmies.assign(launchInfo->mArmyLaunchInfo.size(), nullptr);

      // Command sources and the focus army come off the same launch info.
      (void)CopyConstructCommandSourceVector(launchInfo->mCommandSources.mSrcs, &cmdSources);
      FocusArmy = launchInfo->mCommandSources.mOriginalSource;
      IsCheatsEnabled = launchInfo->mCheatsEnabled;
    } else {
      FocusArmy = -1;
      IsCheatsEnabled = false;
    }

    // `mSelection` is constructed as a member; the word after it is zeroed.
    mSelectionSize = 0;

    // The two weak-link stores were missing, so the cursor's hovered-unit
    // `WeakPtr` began life pointing at whatever heap bytes this allocation
    // happened to contain. The first thing to touch it is
    // `CWldSession::GetLeftMouseButtonAction`'s `mode.mMouseDragStart =
    // *mouseInfo`, which relinks through `other.ownerLinkSlot` - so on any
    // run where those bytes were not already zero, the very first frame
    // walked a garbage owner chain and faulted in
    // `WeakPtr<UserEntity>::ResetFromOwnerLinkSlot`. Whether a given build
    // survived startup came down to heap layout. The two stores are now
    // `mCursorInfo.mUnitHover`'s own default constructor, run as a member.
    mCursorInfo.mHitValid = 0u;

    if (const STIMap* const stiMap = GetSTIMap(); stiMap != nullptr) {
      const moho::math::AxisAlignedBox3f mapBounds = stiMap->GetBounds3D();
      mCursorInfo.mMouseWorldPos.x = (mapBounds.Min.x + mapBounds.Max.x) * 0.5f;
      mCursorInfo.mMouseWorldPos.y = (mapBounds.Min.y + mapBounds.Max.y) * 0.5f;
      mCursorInfo.mMouseWorldPos.z = (mapBounds.Min.z + mapBounds.Max.z) * 0.5f;
    } else {
      mCursorInfo.mMouseWorldPos.x = 0.0f;
      mCursorInfo.mMouseWorldPos.y = 0.0f;
      mCursorInfo.mMouseWorldPos.z = 0.0f;
    }
    mCursorInfo.mMouseScreenPos.x = 0.0f;
    mCursorInfo.mMouseScreenPos.y = 0.0f;
    mCursorInfo.mIsDragger = -1;

    // Shipping this false made `SelectBuildPreviewColor` return the valid
    // colour unconditionally, so a placement ghost stayed green everywhere -- a
    // mass extractor looked buildable on bare ground, and the per-node gate in
    // the build-drag preview (`canBuild || !mShowInvalidBuildPlacementPreview`)
    // kept every rejected node visible too.
    mShowInvalidBuildPlacementPreview = true;
    DisplayEconomyOverlay = false;
    mTeamColorMode = false;

    // Session task stage. Without this, every session script calling `ForkThread` dies with "Lua state has not been set
    // up for multiple threads".
    {
      auto* const sessionStage = new CTaskStage();
      CTaskStage* const previousStage = mCurThread;
      mCurThread = sessionStage;
      delete previousStage;
    }
    mState->m_taskStage = mCurThread;

    // Disk-watcher task, staged on the session task stage so reloaded script
    // files reach the session state's `__diskwatch` callbacks.
    (void)CTask::CreateTaskThread(new ScrDiskWatcherTask(mState), mCurThread, true);

    ClearBuildTemplates();

    // Scenario table. The lobby hands the session its scenario as a serialized
    // Lua value on the launch info (`LaunchInfoBase::mScenarioInfo`) and
    // the session parses it into its own Lua universe. Leaving `mScenarioInfo`
    // default-constructed gives it a null owning state, so every
    // `SessionGetScenarioInfo` call from the in-game UI throws inside
    // `LuaObject::PushStack` before it can even compare global states.
    if (const LaunchInfoBase* const launchInfo = sessionLaunchInfo.get(); launchInfo != nullptr) {
      LuaPlus::LuaObject parsedScenario;
      (void)SCR_FromString(&parsedScenario, launchInfo->mScenarioInfo, mState);
      mScenarioInfo = parsedScenario;
    }

    // Added in our engine implementation (water bodies, .plans/water-levels/PLAN.md): the
    // session's own map gets the bodies the sim fills from the same scenario under the same game
    // version (SCFA_BeginSession ran before this), so the water is drawn and queried where the sim
    // has it. The water map was built at load with the sea only; it is built again with the
    // bodies.
    if (mWldMap != nullptr && mWldMap->mTerrainRes != nullptr && mWldMap->mTerrainRes->mMap != nullptr) {
      IWldTerrainRes* const terrainRes = mWldMap->mTerrainRes;
      const bool hadBodies = terrainRes->mMap->HasWaterBodies();
      terrainRes->mMap->InstallWaterBodies(mScenarioInfo);
      if (hadBodies || terrainRes->mMap->HasWaterBodies()) {
        // As the map load does: edit mode holds the water map's pixel buffer, and entering it
        // rebuilds the whole water map (now with the bodies); leaving it uploads that.
        CBackgroundTaskControl loadControl{};
        terrainRes->EnterEditMode(loadControl);
        terrainRes->ExitEditMode();
      }
    }

    // Observers are unconditionally allowed while watching a replay; otherwise
    // the scenario's own Options table decides, and a scenario without one
    // means no observers.
    if (IsReplay) {
      IsObservingAllowed = true;
    } else if (mScenarioInfo.IsTable()) {
      const LuaPlus::LuaObject options = mScenarioInfo["Options"];
      IsObservingAllowed = options.IsTable() && options["AllowObservers"].GetBoolean();
    } else {
      IsObservingAllowed = false;
    }

    // The vision database is initialised over the map's height field, one cell
    // less than its width and height.
    //
    // `VisionDB::Init` is what allocates `rootNode_`, and neither
    // `VisionDB::Entry::TryAdd` nor its caller `func_ren_FogOfWar` null-checks
    // that root. Without it every fog-of-war frame dereferenced a null root:
    // `TryAdd` read `entry->mCurCircle` off nullptr, faulting at
    // address 0x1C in `Cartographic::Render -> RenderFogOfWar`.
    if (mWldMap != nullptr && mWldMap->mTerrainRes != nullptr) {
      if (const STIMap* const stiMap = GetSTIMap(); stiMap != nullptr) {
        if (const CHeightField* const heightField = stiMap->mHeightField.get(); heightField != nullptr) {
          mVisionDb.Init(static_cast<float>(heightField->Width() - 1), static_cast<float>(heightField->Height() - 1));
        }
      }
    }

    // The ctor is moho::SpatialDB_MeshInstance::SpatialDB_MeshInstance(height,
    // this, width). Without this, every spatial query
    // (CollectInBox/CollectInSphere/CollectInView/CollectAllInVolume, used by
    // area-effect weapons, unit-selection-by-area, AI target-finding) reads an
    // object that was only memset to zero, never actually built.
    if (mWldMap != nullptr && mWldMap->mTerrainRes != nullptr) {
      if (const STIMap* const stiMap = GetSTIMap(); stiMap != nullptr) {
        if (const CHeightField* const heightField = stiMap->mHeightField.get(); heightField != nullptr) {
          GetEntitySpatialDbStorage()->ResizeForMap(heightField->Width() - 1, heightField->Height() - 1);
        }
      }
    }

    if (mWldMap != nullptr && mWldMap->mTerrainRes != nullptr) {
      if (const STIMap* const stiMap = GetSTIMap(); stiMap != nullptr) {
        if (const CHeightField* const heightField = stiMap->mHeightField.get(); heightField != nullptr) {
          MeshRenderer::GetInstance()->UpdateMapSize(heightField->Width() - 1, heightField->Height() - 1);
        }
      }
    }

    gActiveWldSession = this;
  }

  CWldSession::~CWldSession()
  {
    // Added in our engine implementation (`ui_FactoryPreOrders`): the planned factories' units sit in this
    // session's entity map like the sim's units and go with the session as they do; the manager only drops
    // its pointers to them, which nothing may touch once the session is gone.
    moho::PlannedFactoryManager::Get().ForgetAll();

    // Added in our engine implementation (`ui_TransportPreOrders`): pre-order state is keyed by
    // entity ids, which the next game hands out again, and the pre-order graph and its ghost meshes
    // point at this session.
    UserUnit::ClearAllTransportPreOrderState();
    ReleasePreOrderGraph();

    // Viewport-owned border meshes borrow the session's blueprints and must be
    // retired before any session owners.
    if (ren_Viewport != nullptr) {
      ren_Viewport->mMapImager.ClearBorder();
    }

    // The very first thing the session unwinds is its army-mirror table. Every
    // populated slot is deleted - `~UserArmy` followed by `operator delete` -
    // and every slot is then blanked, occupied or not.
    for (std::size_t armyIndex = 0; armyIndex < userArmies.size(); ++armyIndex) {
      if (UserArmy* const army = userArmies[armyIndex]; army != nullptr) {
        delete army;
      }
      userArmies[armyIndex] = nullptr;
    }

    // Orphan entities still own render instances. Advance before deletion
    // because the entity destructor removes its weak registration. These
    // instances must die while their blueprints are live.
    for (auto orphan = mOrphans.begin(); orphan != mOrphans.end();) {
      UserEntity* const entity = *orphan;
      ++orphan;
      delete entity;
    }

    mSimResources.reset();
    mBeatDebugCanvas.reset();
    mDebugCanvas.reset();
    sWldMap = nullptr;
    ClearBuildTemplates();

    // Drop every formation-preview ghost still parked in the session-global
    // preview vector.
    gFormationPreviews.clear();

    if (mWldMap) {
      delete mWldMap;
      mWldMap = nullptr;
    }

    // Map ownership ends before the rules that supply its mesh blueprints.
    if (mRules) {
      // Added in our engine implementation (RULE_SetKeepBetweenSessions): the editor keeps them
      // for its next play.
      if (!RULE_KeepAfterSession(mRules, mState)) {
        delete mRules;
      }
      mRules = nullptr;
    }

    // Tear the session task stage down before the Lua state it is published
    // on: the stage owns the disk-watcher task and every ForkThread coroutine
    // still parked on it, and those hold `mState`.
    delete mCurThread;
    mCurThread = nullptr;

    if (mState) {
      // Added in our engine implementation: world meshes the game UI's Lua never destroyed would
      // outlive the state.
      if (const int meshes = CUIWorldMesh::DestroyAllOf(mState); meshes > 0) {
        scfa::Logf("Session: %d world meshes the UI left were deleted with its Lua state", meshes);
      }
      delete mState;
      mState = nullptr;
    }

    if (mCurFormation) {
      delete mCurFormation;
      mCurFormation = nullptr;
    }
    mLaunchInfo.reset();

    if (gActiveWldSession == this) {
      gActiveWldSession = nullptr;
    }
  }

  bool CWldSession::TryGetPlayableMapRect(
    scfa::Rect2i& outRect
  ) const
  {
    if (!mWldMap) {
      return false;
    }
    IWldTerrainRes* const terrainRes = mWldMap->mTerrainRes;
    if (!terrainRes) {
      return false;
    }
    (void)terrainRes->GetPlayableMapRect(outRect);
    return true;
  }

  /**
   * Returns the focused army slot when focus is active, otherwise `nullptr`.
   */
  UserArmy* CWldSession::GetFocusArmy() const
  {
    const int focusArmy = FocusArmy;
    if (focusArmy < 0) {
      return nullptr;
    }

    return userArmies[static_cast<std::size_t>(focusArmy)];
  }

  /**
   * Returns true when focus army is disabled (`FocusArmy < 0`) or when the
   * focused army lane has no live `UserArmy*` owner.
   */
  bool CWldSession::IsObserver() const
  {
    const int focusArmy = FocusArmy;
    return focusArmy < 0 || userArmies[static_cast<std::size_t>(focusArmy)] == nullptr;
  }

  /**
   * Returns the current world-session selection weak-set.
   */
  const WeakSet<UserEntity>& CWldSession::GetSelection() const
  {
    return mSelection;
  }

  /**
   * A copy of the extra-select list: `WeakSet`'s copy constructor inlined, `begin()` pruning the source and the set's
   * range constructor adding the live entries.
   */
  WeakSet<UserEntity> CWldSession::GetExtraSelectList() const
  {
    return mExtraSelection;
  }

  /**
   * Returns the current cursor-info payload stored by this world session.
   */
  const MouseInfo& CWldSession::GetCursorInfo() const
  {
    return CursorInfo();
  }
  namespace
  {

    /**
     * Not a distinct binary function - every caller inlines the same
     * `mCursorInfo.mUnitHover` weak-link decode. Promoted to a public accessor
     * so callers outside this TU don't need their own copy.
     */
    // Engine test hook (`ui_TestHover`): an entity that stands in for the one under the cursor,
    // so the hovered-unit paths can be exercised without moving the mouse.
    WeakPtr<UserEntity> sTestHoveredEntity;
    bool sTestHoverActive = false;

    void UiTestHover(
      const fa::vector<fa::string>& args
    )
    {
      const std::string mode = args.size() >= 2U ? std::string(args[1].c_str()) : std::string();
      if (mode == "off") {
        sTestHoverActive = false;
        sTestHoveredEntity.ResetFromObject(nullptr);
        CON_Printf("ui_TestHover: off");
        return;
      }
      CWldSession* const session = WLD_GetActiveSession();
      if ((mode != "selected" && mode != "id") || session == nullptr) {
        CON_Printf("syntax: ui_TestHover selected|id <entity id>|off (hover that unit until 'off')");
        return;
      }
      UserEntity* first = nullptr;
      if (mode == "id") {
        first = args.size() >= 3U ? session->LookupEntityId(std::atoi(args[2].c_str())) : nullptr;
      } else {
        for (UserEntity* const entity : session->mSelection) {
          first = entity;
          break;
        }
      }
      sTestHoveredEntity.ResetFromObject(first);
      sTestHoverActive = first != nullptr;
      CON_Printf("ui_TestHover: %s", first != nullptr ? "hovering a unit" : "no such unit");
      scfa::Logf("ui_TestHover: %s", first != nullptr ? "hovering a unit" : "no such unit");
    }

    CConFunc gCConFunc_ui_TestHover(
      "ui_TestHover",
      "Test hook: 'ui_TestHover selected' makes the first selected unit the hovered one (whatever the "
      "mouse is over) until 'ui_TestHover off'.",
      &UiTestHover
    );
  } // namespace

  UserEntity* CWldSession::GetHoveredUserEntity() const noexcept
  {
    if (sTestHoverActive) {
      return sTestHoveredEntity.GetObjectPtr();
    }
    return GetCursorInfo().HoveredEntity();
  }

  UserArmy* CWldSession::GetFocusUserArmy()
  {
    return GetFocusArmy();
  }

  const UserArmy* CWldSession::GetFocusUserArmy() const
  {
    return GetFocusArmy();
  }

  /**
   * Validates one zero-based focus-army index (`-1` allowed) and forwards
   * accepted changes to the active sim driver.
   */
  void CWldSession::RequestFocusArmy(
    const int index
  )
  {
    const int maxArmyIndex = static_cast<int>(userArmies.size()) - 1;
    if (index < -1 || index > maxArmyIndex) {
      scfa::Logf(
        "CWldSession::RequestFocusArmy(): army index %d is invalid; it must lie between -1 and %d inclusive",
        index,
        maxArmyIndex
      );
      return;
    }

    if (!ValidateFocusArmyRequest(index)) {
      return;
    }

    if (ISTIDriver* const activeDriver = sSimDriver.get()) {
      activeDriver->SetArmyIndex(index);
    }
  }

  /**
   * Returns whether one focus-army switch is allowed for the current command
   * source/session observation state.
   */
  bool CWldSession::ValidateFocusArmyRequest(
    const int index
  )
  {
    const unsigned int localCommandSource = static_cast<unsigned int>(ourCmdSource);

    bool hasDirectCommandSourceAccess = false;
    if (index != -1 && index >= 0) {
      const std::size_t focusIndex = static_cast<std::size_t>(index);
      if (focusIndex < userArmies.size()) {
        const UserArmy* const targetArmy = userArmies[focusIndex];
        if (targetArmy != nullptr) {
          hasDirectCommandSourceAccess = targetArmy->mVarDat.mValidCommandSources.Contains(localCommandSource);
        }
      }
    }

    if (localCommandSource == 0xFFu || IsCheatsEnabled || hasDirectCommandSourceAccess || IsGameOver != 0u) {
      return true;
    }

    if (!IsObservingAllowed) {
      return false;
    }

    for (UserArmy* const army : userArmies) {
      if (army == nullptr) {
        continue;
      }

      if (army->mVarDat.mValidCommandSources.Contains(localCommandSource)) {
        return false;
      }
    }

    return true;
  }

  SpatialDB<UserEntity>* CWldSession::GetEntitySpatialDbStorage()
  {
    return &mEntitySpatialDb;
  }

  const SpatialDB<UserEntity>* CWldSession::GetEntitySpatialDbStorage() const
  {
    return &mEntitySpatialDb;
  }

  /**
   * Starts transport order command mode and inserts one entity into the
   * world-session extra-selection weak-set.
   */
  void CWldSession::AddToExtraSelectList(
    UserEntity* const entity
  )
  {
    UICommandModeData commandModeData{};
    commandModeData.mMode = fa::string("order", 5u);
    commandModeData.mPayload.AssignNewTable(mState, 0, 0);
    commandModeData.mPayload.SetString("name", "RULEUCC_Transport");
    UI_StartCommandMode(commandModeData);

    (void)mExtraSelection.Add(entity);
  }

  /**
   * Removes one entity from the world-session extra-selection weak-set and
   * exits command mode when the set becomes empty.
   */
  void CWldSession::RemoveFromExtraSelectList(
    UserEntity* const entity
  )
  {
    // The emptiness re-check that follows is unconditional:
    //
    // Returning early when the erase reports "not found" strands the
    // RULEUCC_Transport command mode `AddToExtraSelectList` started: every
    // later right-click then issues a transport order instead of the default
    // attack/move, which is why clicking an enemy unit appeared to do nothing.
    (void)mExtraSelection.Remove(entity);

    if (mExtraSelection.Empty()) {
      UI_EndCommandMode();
    }
  }

  /**
   * Clears world-session extra selection weak-set and exits command mode when
   * any entries were present.
   */
  void CWldSession::ClearExtraSelectList()
  {
    // `Empty()`, which prunes, so a set holding only dead entries counts as
    // empty. Then the whole-tree erase and the end of command mode. The word
    // after the set is not touched; this used to store the count there.
    if (mExtraSelection.Empty()) {
      return;
    }

    mExtraSelection.Clear();
    UI_EndCommandMode();
  }

  /**
   * Returns true when selection is empty or every live selected entity
   * resolves to the supplied user-unit pointer.
   */
  bool CWldSession::UnitFirstInSelection(
    const UserUnit* const unit
  ) const
  {
    for (UserEntity* const selectedEntity : mSelection) {
      if (selectedEntity->IsUserUnit() != unit) {
        return false;
      }
    }

    return true;
  }

  /**
   * Returns the terrain STI map lane from the world-map terrain resource.
   */
  STIMap* CWldSession::GetSTIMap() const
  {
    return mWldMap->mTerrainRes->mMap;
  }

  /**
   * Inserts one `(entityId, entity*)` mapping into the world-session entity map.
   */
  void CWldSession::AddEntity(
    UserEntity* const entity
  )
  {
    if (entity == nullptr) {
      return;
    }

    (void)mEntities.insert({static_cast<std::uint32_t>(entity->mParams.mEntityId), entity});
  }

  /**
   * Removes one entity-id mapping from the world-session entity map.
   */
  void CWldSession::RemoveEntity(
    UserEntity* const entity
  )
  {
    if (entity == nullptr) {
      return;
    }

    (void)mEntities.erase(static_cast<std::uint32_t>(entity->mParams.mEntityId));
  }

  /**
   * Removes one entity-id mapping from the session entity map, marks the
   * entity as pending deletion, and inserts it into the orphan weak-set lane.
   */
  void CWldSession::OrphanEntity(
    UserEntity* const entity
  )
  {
    if (entity == nullptr) {
      return;
    }

    (void)mEntities.erase(static_cast<std::uint32_t>(entity->mParams.mEntityId));

    // The flag is what keeps the render side from treating the entity as live
    // while it finishes its death animation.
    entity->mMarkedForDeletion = 1;

    (void)mOrphans.Add(entity);
  }

  /**
   * `WeakSet<UserEntity>::Add` of `entity` into the visibility set -- the
   * same insert `OrphanEntity` runs on the orphan set.
   */
  void CWldSession::AddToVizUpdate(
    UserEntity* const entity
  )
  {
    if (!entity) {
      return;
    }

    (void)mVizUpdates.Add(entity);
  }

  /**
   * Finds `entity` in the visibility set under the owner-link guard and, when present, erases that node and prunes
   * forward from the successor -- `set.erase(set.find(entity))`.
   */
  void CWldSession::RemoveFromVizUpdate(
    UserEntity* const entity
  )
  {
    if (!entity) {
      return;
    }

    const WeakSet<UserEntity>::iterator found = mVizUpdates.Find(entity);
    if (found != mVizUpdates.end()) {
      (void)mVizUpdates.Erase(found);
    }
  }

  void CWldSession::RequestPause()
  {
    std::int32_t commandCookie = 0;
    ISTIDriver* const simDriver = sSimDriver.get();
    if (IsReplay) {
      if (mReplayIsPaused == 0u) {
        mReplayIsPaused = 1;
        simDriver->IncrementOutstandingRequests();
      }
    } else {
      simDriver->RequestPause(&commandCookie);
      mRequestingPauseState = 1;
      mRequestingPause = 1;
      mPauseRequester = commandCookie;
    }

    mPauseBroadcaster.BroadcastEvent(SPauseEvent{true});
  }

  void CWldSession::Resume()
  {
    std::int32_t commandCookie = 0;
    ISTIDriver* const simDriver = sSimDriver.get();
    if (IsReplay) {
      if (mReplayIsPaused != 0u) {
        mReplayIsPaused = 0;
        simDriver->DecrementOutstandingRequestsAndSignal();
      }
    } else {
      simDriver->Resume(&commandCookie);
      mRequestingPauseState = 1;
      mRequestingPause = 0;
      mPauseRequester = commandCookie;
    }

    mPauseBroadcaster.BroadcastEvent(SPauseEvent{false});
  }

  /**
   * Rebuilds the current selection when stale/dead weak entries are detected
   * or selected entities requested a UI refresh during beat processing.
   */
  void CWldSession::CheckForNecessaryUIRefresh()
  {
    const std::size_t selectionSize = mSelection.Size();
    bool needsRefresh = false;

    // Every live, not-dead entry is kept; an entry that asks for a UI refresh
    // or decodes to nothing flags one.
    WeakSet<UserEntity> keptSelection;
    for (UserEntity* const entity : mSelection) {
      if (entity == nullptr) {
        needsRefresh = true;
        continue;
      }
      if (entity->RequiresUIRefresh()) {
        needsRefresh = true;
      }
      if (entity->mVariableData.mIsDead == 0u) {
        (void)keptSelection.Add(entity);
      }
    }

    // Then `SetSelection`, which works out what changed and broadcasts it;
    // this only decides whether to call it.
    if (needsRefresh || selectionSize < mSelectionSize || keptSelection.Size() < selectionSize) {
      SetSelection(keptSelection);
    }
  }

  /**
   * Copies the active build-template buffer into one caller-owned inline fastvector lane and returns the current
   * template X/Z extents.
   */
  scfa::fastvector_n<SBuildTemplateInfo, 16>* CWldSession::GetActiveBuildTemplate(
    float* const outTemplateSpanZ,
    float* const outTemplateSpanX,
    scfa::fastvector_n<SBuildTemplateInfo, 16>* const result
  ) const
  {
    *outTemplateSpanX = mBuildTemplateArg1;
    *outTemplateSpanZ = mBuildTemplateArg2;
    *result = mBuildTemplates;
    return result;
  }

  void CWldSession::GenerateBuildTemplates()
  {
    std::int32_t selectableTemplateUnitCount = 0;

    for (UserEntity* const selectedEntity : mSelection) {
      UserUnit* const selectedUnit = selectedEntity != nullptr ? selectedEntity->IsUserUnit() : nullptr;
      const IUnit* const selectedBridge = GetIUnitBridge(selectedUnit);
      if (selectedBridge != nullptr && !selectedBridge->IsMobile() && !selectedBridge->IsDead()) {
        ++selectableTemplateUnitCount;
      }
    }

    if (selectableTemplateUnitCount <= 0) {
      return;
    }

    ClearBuildTemplates();

    float minX = 10000.0f;
    float minY = 10000.0f;
    float maxX = -10000.0f;
    float maxY = -10000.0f;

    for (UserEntity* const selectedEntity : mSelection) {
      UserUnit* const selectedUnit = selectedEntity->IsUserUnit();
      IUnit* const selectedBridge = GetIUnitBridge(selectedUnit);
      if (selectedBridge != nullptr && !selectedBridge->IsMobile() && !selectedBridge->IsDead()) {
        SBuildTemplateInfo templateInfo{};

        const auto& position = selectedBridge->GetPosition();
        templateInfo.mPos.x = position.x;
        templateInfo.mPos.y = 0.0f;
        templateInfo.mPos.z = position.z;
        templateInfo.mBuildOrder = selectedUnit->mUnitVarDat.mCreationTick;

        const RUnitBlueprint* const blueprint = selectedBridge->GetBlueprint();
        templateInfo.mBlueprintId.assign(blueprint->mBlueprintId, 0u, 0xFFFFFFFFu);

        const SCoordsVec2 unitCoords{
          selectedEntity->mVariableData.mCurTransform.pos_.x, selectedEntity->mVariableData.mCurTransform.pos_.z
        };
        const scfa::Rect2f skirtRect = blueprint->GetSkirtRect(unitCoords);
        minX = std::min(minX, skirtRect.x0);
        minY = std::min(minY, skirtRect.z0);
        maxX = std::max(maxX, skirtRect.x1);
        maxY = std::max(maxY, skirtRect.z1);

        mBuildTemplates.push_back(templateInfo);
      }
    }

    SortBuildTemplateRangeByOrder(mBuildTemplates.begin(), mBuildTemplates.end());
    mBuildTemplateArg1 = maxX - minX;
    mBuildTemplateArg2 = maxY - minY;

    const moho::math::Vector3f origin = mBuildTemplates.front().mPos;
    for (SBuildTemplateInfo& entry : mBuildTemplates) {
      entry.mPos.x -= origin.x;
      entry.mPos.y -= origin.y;
      entry.mPos.z -= origin.z;
    }
  }

  /**
   * Destroys every build-template entry and rebinds storage back to the inline buffer, discarding any spilled heap
   * allocation -- `FastVectorN::ResetStorageToInline` (FastVector.h).
   */
  void CWldSession::ClearBuildTemplates()
  {
    mBuildTemplates.ResetStorageToInline();
    mBuildTemplateArg1 = 0.0f;
    mBuildTemplateArg2 = 0.0f;
  }

  /**
   * Replaces the active build-template fastvector buffer with `templates` and records the placement preview anchor as
   * (`templateSpanX`, `templateSpanZ`). The buffer copy is `scfa::fastvector_n<SBuildTemplateInfo, 16>::operator=`.
   */
  void CWldSession::SetActiveBuildTemplate(
    const scfa::fastvector_n<SBuildTemplateInfo, 16>& templates,
    const float templateSpanX,
    const float templateSpanZ
  )
  {
    mBuildTemplates = templates;
    mBuildTemplateArg1 = templateSpanX;
    mBuildTemplateArg2 = templateSpanZ;
  }

  /**
   * `lock()` into the return slot; when that is empty and `allowCreate` is set, `new UICommandGraph(this)`, `reset`
   * onto it and the weak reference re-pointed at it.
   */
  std::shared_ptr<UICommandGraph> CWldSession::GetCommandGraph(
    const bool allowCreate
  )
  {
    std::shared_ptr<UICommandGraph> graph = mCommandGraph.lock();
    if (!graph && allowCreate) {
      graph.reset(new UICommandGraph(this));
      mCommandGraph = graph;
    }
    return graph;
  }

  /**
   * `lock()` on the weak reference, a byte store into the graph's dirty flag
   * when one is alive, and the temporary's release.
   */
  void CWldSession::DirtyCommandGraph()
  {
    if (const std::shared_ptr<UICommandGraph> graph = mCommandGraph.lock()) {
      graph->MarkDirty();
    }
  }

  /**
   * Replays save-data selection-set labels onto live user units, groups those units by selection-set name in Lua, calls
   * `/lua/ui/game/selection.lua:ResetSelectionSets`, then releases the pending save-data shared pointer.
   */
  void CWldSession::ApplyPendingSaveData()
  {
    LuaPlus::LuaObject selectionSetsByName;
    selectionSetsByName.AssignNewTable(mState, 0, 0);

    SSessionSaveData& saveData = *mPendingSaveData;
    for (const auto& label : saveData.mNodeMap) {
      UserEntity* const entity = LookupEntityId(label.first);
      if (entity == nullptr) {
        continue;
      }

      UserUnit* const unit = entity->IsUserUnit();
      if (unit == nullptr) {
        continue;
      }

      const char* const selectionSetName = label.second.c_str();
      unit->AddSelectionSet(selectionSetName);

      LuaPlus::LuaObject setUnits = selectionSetsByName[selectionSetName];
      if (setUnits.IsNil()) {
        setUnits.AssignNewTable(mState, 0, 0);
        selectionSetsByName.SetObject(selectionSetName, setUnits);
      }

      IUnit* const iunitBridge = GetIUnitBridge(unit);
      LuaPlus::LuaObject unitObject = iunitBridge->GetLuaObject();
      setUnits.Insert(setUnits.GetN() + 1, unitObject);
    }

    try {
      LuaPlus::LuaObject selectionModule = SCR_Import(mState, "/lua/ui/game/selection.lua");
      LuaPlus::LuaFunction<> resetSelectionSets(selectionModule["ResetSelectionSets"]);
      resetSelectionSets.Call_Object(selectionSetsByName);
    } catch (const std::exception& exception) {
      scfa::Warnf("Could not reset selection sets: %s", exception.what() != nullptr ? exception.what() : "");
    }

    mPendingSaveData.reset();
  }
  namespace
  {
    /**
     * Resolves one army slot for the sound listener, treating a negative focus
     * army (observer, or not yet assigned) as "no listener".
     */
    [[nodiscard]] UserArmy* ArmyAtIndexOrNull(
      const fa::vector<UserArmy*>& armies,
      const std::int32_t index
    )
    {
      if (index < 0 || static_cast<std::size_t>(index) >= armies.size()) {
        return nullptr;
      }
      return armies[static_cast<std::size_t>(index)];
    }

    /**
     * Re-seats one raw shared-pointer lane onto the beat payload's owner. The
     * raw pointer is copied unconditionally; the control block is only swapped
     * when it actually changes, taking the new reference before dropping the
     * old one so a self-assignment cannot free what it is about to keep.
     *
     * (Stranded note: the helper this documented is no longer in this file. The
     * pruning cursor that sat under it, is now `WeakSet<UserEntity>::begin()`
     * over `mOrphans`/`mVizUpdates`.)
     */

    /// Added in our engine implementation: `wld_ParallelSync`, user-side. Apply each beat's
    /// unit/entity updates with their per-entity copies on CUserWorkerPool.
    bool wld_ParallelSync = true;

    TConVar<bool> gTConVar_wld_ParallelSync(
      "wld_ParallelSync",
      "Apply each beat's unit and entity updates with the per-entity copies on user worker threads "
      "(see user_Workers). Lua, selection and spatial-database work stays on the main thread in "
      "packet order, so the result is the serial one.",
      &wld_ParallelSync
    );

    /// Added in our engine implementation: the sync apply's main-thread walks load the next records'
    /// entities ahead. Live.
    bool wld_SyncPrefetch = true;

    TConVar<bool> gTConVar_wld_SyncPrefetch(
      "wld_SyncPrefetch",
      "With wld_ParallelSync: the main-thread walks of a beat's unit and entity updates ask for the entity eight "
      "records "
      "ahead before handling this one (1); 0 walks without, as before. The same updates either way.",
      &wld_SyncPrefetch
    );

    /// Added in our engine implementation: units' beat ticks load the next units'
    /// fields ahead. Live.
    bool wld_TickPrefetch = true;

    TConVar<bool> gTConVar_wld_TickPrefetch(
      "wld_TickPrefetch",
      "The beat's unit ticks ask for the fields of the unit eight places ahead before ticking this one (1); 0 ticks "
      "them without, as the original. The same ticks either way.",
      &wld_TickPrefetch
    );

    /// Added in our engine implementation: what prepares the parallel part of `wld_ParallelSync` runs on
    /// the workers too. Live.
    bool wld_ParallelSyncPrep = true;

    TConVar<bool> gTConVar_wld_ParallelSyncPrep(
      "wld_ParallelSyncPrep",
      "With wld_ParallelSync: which updates may run on the workers is decided there as well, the mesh bounds the main "
      "thread needs next are worked out there, and a repeated entity id is found in a table instead of by sorting. The "
      "same result either way.",
      &wld_ParallelSyncPrep
    );

    // Below this many updates a beat applies serially; chunk size for the parallel part.
    constexpr std::size_t kParallelSyncMinUpdates = 256u;
    constexpr std::size_t kParallelSyncGrain = 64u;

    [[nodiscard]] bool UseParallelSync(
      const std::size_t count
    )
    {
      return wld_ParallelSync && count >= kParallelSyncMinUpdates && CUserWorkerPool::ConfiguredWorkerCount() != 0u;
    }

    /// Added in our engine implementation (`wld_ParallelSyncPrep`): whether `targets` holds a null or
    /// the same entity twice.
    [[nodiscard]] bool HasNullOrRepeat(
      const std::vector<UserEntity*>& targets
    )
    {
      // Open addressing, at most half full; main thread only.
      static std::vector<const UserEntity*> sTable;
      const std::size_t size = std::bit_ceil(std::max<std::size_t>(targets.size() * 2u, 16u));
      sTable.assign(size, nullptr);
      const int shift = 64 - std::countr_zero(size);
      for (const UserEntity* const target : targets) {
        if (target == nullptr) {
          return true;
        }
        const std::uint64_t key = std::hash<const void*>{}(target);
        std::size_t slot = static_cast<std::size_t>((key * 0x9E3779B97F4A7C15ULL) >> shift);
        while (sTable[slot] != nullptr) {
          if (sTable[slot] == target) {
            return true;
          }
          slot = (slot + 1u) & (size - 1u);
        }
        sTable[slot] = target;
      }
      return false;
    }

    /**
     * Added in our engine implementation (`wld_ParallelSync`): resolves the update records' entity ids into `targets`.
     * False when an id is unknown or names the same entity twice; the caller then takes the serial loop.
     */
    template <class Entry>
    [[nodiscard]] bool ResolveSyncTargets(
      CWldSession& session,
      const fa::vector<Entry>& entries,
      std::vector<UserEntity*>& targets
    )
    {
      targets.resize(entries.size());
      CUserWorkerPool::Get().ParallelFor(entries.size(), 1024u, [&](const std::size_t begin, const std::size_t end) {
        for (std::size_t i = begin; i < end; ++i) {
          targets[i] = session.LookupEntityId(entries[i].mEntityId);
        }
      });

      if (wld_ParallelSyncPrep) {
        return !HasNullOrRepeat(targets);
      }
      std::vector<UserEntity*> sorted(targets);
      std::sort(sorted.begin(), sorted.end());
      return (sorted.empty() || sorted.front() != nullptr) &&
        std::adjacent_find(sorted.begin(), sorted.end()) == sorted.end();
    }

    /** Added in our engine implementation (`wld_ParallelSync`): one packet loop applied in segments. */
    template <class IsBarrier, class IsLocal, class ApplyLocal, class Finish, class ApplyWhole, class Ahead>
    void ApplyPacketInSegments(
      const std::size_t count,
      const IsBarrier& isBarrier,
      const IsLocal& isLocal,
      const ApplyLocal& applyLocal,
      const Finish& finish,
      const ApplyWhole& applyWhole,
      const Ahead& ahead
    )
    {
      // Added in our engine implementation (wld_SyncPrefetch): the two main-thread walks below ask for record i
      // + 8's entity first.
      constexpr std::size_t kAhead = 8u;
      const bool prefetch = wld_SyncPrefetch;
      std::vector<std::uint8_t> local;
      std::size_t begin = 0;
      while (begin < count) {
        std::size_t end = begin;
        while (end < count && !isBarrier(end)) {
          if (prefetch && end + kAhead < count) {
            ahead(end + kAhead);
          }
          ++end;
        }

        const std::size_t segmentSize = end - begin;
        if (segmentSize >= kParallelSyncMinUpdates) {
          local.assign(segmentSize, 0u);
          // `isLocal` reads the record, its own entity and the session, which the local parts never write: on the
          // workers each is asked right before its own local part (wld_ParallelSyncPrep).
          const bool askOnWorkers = wld_ParallelSyncPrep;
          for (std::size_t i = 0; !askOnWorkers && i < segmentSize; ++i) {
            local[i] = isLocal(begin + i) ? 1u : 0u;
          }
          CUserWorkerPool::Get().ParallelFor(
            segmentSize, kParallelSyncGrain, [&](const std::size_t from, const std::size_t to) {
            for (std::size_t i = from; i < to; ++i) {
              if (askOnWorkers) {
                local[i] = isLocal(begin + i) ? 1u : 0u;
              }
              if (local[i] != 0u) {
                applyLocal(begin + i);
              }
            }
          }
          );
          for (std::size_t i = 0; i < segmentSize; ++i) {
            if (prefetch && begin + i + kAhead < count) {
              ahead(begin + i + kAhead);
            }
            if (local[i] != 0u) {
              finish(begin + i);
            } else {
              applyWhole(begin + i);
            }
          }
        } else {
          for (std::size_t i = begin; i < end; ++i) {
            applyWhole(i);
          }
        }

        if (end < count) {
          applyWhole(end);
          begin = end + 1u;
        } else {
          begin = end;
        }
      }
    }

    /// Added in our engine implementation (`wld_ParallelSync`): `DoBeat`'s unit-update loop. False:
    /// run the serial loop.
    [[nodiscard]] bool ApplyUnitUpdatesParallel(
      CWldSession& session,
      const fa::vector<SUnitVariableUpdateEntry>& updates
    )
    {
      if (!UseParallelSync(updates.size())) {
        return false;
      }
      static std::vector<UserEntity*> sTargets;
      if (!ResolveSyncTargets(session, updates, sTargets)) {
        return false;
      }

      const auto unitAt = [](const std::size_t i) {
        return static_cast<UserUnit*>(sTargets[i]);
      };
      ApplyPacketInSegments(updates.size(), [&](const std::size_t i) {
        return unitAt(i)->UnitDataUpdateRunsLua(updates[i].mVariableData);
      }, [](std::size_t) {
        return true;
      }, [&](const std::size_t i) {
        // Not a barrier, so the unit does not go busy here and no deselect sits between these.
        (void)unitAt(i)->ApplyUnitPayload(updates[i].mVariableData, updates[i].mReconFlags);
        unitAt(i)->ApplyUnitPoses();
      }, [&](const std::size_t i) {
        unitAt(i)->FinishUnitDataLinks();
      }, [&](const std::size_t i) {
        unitAt(i)->UpdateUnitData(updates[i].mVariableData, updates[i].mReconFlags);
      }, [&](const std::size_t i) {
        sTargets[i]->PrefetchSync();
        __builtin_prefetch(&updates[i], 0, 1);
      });
      return true;
    }

    /// Added in our engine implementation (`wld_ParallelSync`): `DoBeat`'s entity-update loop. False:
    /// run the serial loop.
    [[nodiscard]] bool ApplyEntityUpdatesParallel(
      CWldSession& session,
      const fa::vector<SEntityVariableUpdateEntry>& updates
    )
    {
      if (!UseParallelSync(updates.size())) {
        return false;
      }
      static std::vector<UserEntity*> sTargets;
      static std::vector<UserEntity::SEntityDataUpdate> sSteps;
      if (!ResolveSyncTargets(session, updates, sTargets)) {
        return false;
      }
      sSteps.resize(updates.size());

      ApplyPacketInSegments(updates.size(), [&](const std::size_t i) {
        return sTargets[i]->EntityDataUpdateRunsLua(updates[i].mVariableData);
      }, [&](const std::size_t i) {
        return sTargets[i]->EntityDataUpdateIsLocal(updates[i].mVariableData);
      }, [&](const std::size_t i) {
        sSteps[i] = sTargets[i]->BeginEntityDataUpdate(updates[i].mVariableData);
        sTargets[i]->ApplyEntityDataUpdate(updates[i].mVariableData, sSteps[i]);
        if (wld_ParallelSyncPrep) {
          sTargets[i]->PrepareEntityDataFinish(sSteps[i]);
        }
      }, [&](const std::size_t i) {
        sTargets[i]->FinishEntityDataUpdate(updates[i].mVariableData, sSteps[i]);
      }, [&](const std::size_t i) {
        sTargets[i]->UpdateEntityData(updates[i].mVariableData);
      }, [&](const std::size_t i) {
        sTargets[i]->PrefetchSync();
        __builtin_prefetch(&updates[i], 0, 1);
      });
      return true;
    }
  } // namespace

  /**
   * Returns a retained copy of `mDebugCanvas` - the tick
   * debug canvas `DoBeat` re-seats every beat from `beat.mTickDebugCanvas`.
   */
  std::shared_ptr<CDebugCanvas> CWldSession::GetTickDebugCanvas() const
  {
    return mDebugCanvas;
  }

  /**
   * Returns a retained copy of `mBeatDebugCanvas`.
   */
  std::shared_ptr<CDebugCanvas> CWldSession::GetBeatDebugCanvas() const
  {
    return mBeatDebugCanvas;
  }

#if SCFA_SERVER_MODE
  namespace
  {
    CWldSession::BeatObserver sBeatObserver = nullptr;
    void* sBeatObserverContext = nullptr;
  } // namespace

  void CWldSession::SetBeatObserver(
    const BeatObserver observer,
    void* const context
  ) noexcept
  {
    sBeatObserverContext = context;
    sBeatObserver = observer;
  }
#endif

  /**
   * Added in our engine implementation (replay timeline): drops everything the last sim
   * published, just before the opening sync of the sim that replaces it.
   */
  void CWldSession::ResetForNewReplaySim()
  {
    // The timeline that made the bar: FAF's Lua's own copy when it carries one (issue #327), else the engine's.
    (void)SCR_LuaDoString(
      "local path = '/lua/ui/game/replay_timeline.lua' "
      "if not DiskGetFileInfo(path) then path = '/scfa/modules/lua/ui/game/replay_timeline.lua' end "
      "import(path).OnSimReplaced()",
      mState
    );
    SetSelection(WeakSet<UserEntity>());
    // Added in our engine implementation (`ui_FactoryPreOrders`): every entity goes below, planned
    // factories' units with them.
    PlannedFactoryManager::Get().ForgetAll();
    USER_GetSound()->StopAllSounds();
    USER_GetSound()->SetListenerArmy(nullptr);
    sWorldParticles.ClearRenderBuckets();
    gFormationPreviews.clear();

    while (!mEntities.empty()) {
      UserEntity* const entity = mEntities.begin()->second;
      RemoveEntity(entity);
      delete entity;
    }
    for (auto orphan = mOrphans.begin(); orphan != mOrphans.end();) {
      UserEntity* const entity = *orphan;
      ++orphan;
      delete entity;
    }
    while (!mCommandManager->mCommands.empty()) {
      delete mCommandManager->mCommands.begin()->second;
    }
    for (std::size_t armyIndex = 0; armyIndex < userArmies.size(); ++armyIndex) {
      delete userArmies[armyIndex];
      userArmies[armyIndex] = nullptr;
    }
    mDebugCanvas.reset();
    mBeatDebugCanvas.reset();
    IsGameOver = 0u;
    mLastBeatWasTick = 0;
    mTimeSinceLastTick = 0.0f;

    // The terrain flattened since the keyframe has to go back, and the sim's heights are the truth.
    IWldTerrainRes* const terrainRes = mWldMap->mTerrainRes;
    static_cast<CDecalManager*>(terrainRes->GetDecalManager())->RemoveAllDecals();
    const CHeightField* const field = mWldMap->mTerrainRes->mMap->mHeightField.get();
    terrainRes->NotifyMapChange(scfa::Rect2i{0, 0, field->width - 1, field->height - 1});
  }

  /**
   * Applies one sim beat to the client world, in the packet's own lane order. This is the sole consumer of the driver's
   * sync queue - without it the queue fills, the issue thread stops issuing, and the game clock never advances.
   */
  void CWldSession::DoBeat(
    fa::auto_ptr<SSyncData> syncData
  )
  {
    const CTimeBarSection beatSection("Sync");
    const CPaceBeat pace; // Added in our engine implementation

    RCamManager* const cameraManager = CAM_GetManager();
    CameraImpl* const worldCamera = cameraManager->GetCamera("WorldCamera");
    IWldTerrainRes* const terrainRes = mWldMap->mTerrainRes;

    const SSyncData& beat = *syncData;
    ++gUserSyncBeats; // Added in our engine implementation, see its declaration

    mGameTick = beat.mCurTick;
    mLastBeatWasTick = beat.mAdvanced;

    // A focus-army change moves the listener, and the outgoing selection belongs
    // to an army we may no longer be allowed to see - so it is dropped wholesale.
    if (beat.mFocusArmy != FocusArmy) {
      FocusArmy = beat.mFocusArmy;
      USER_GetSound()->SetListenerArmy(ArmyAtIndexOrNull(userArmies, FocusArmy));

      SetSelection(WeakSet<UserEntity>());
    }

    ApplyBeatEffects(beat, worldCamera, terrainRes);

    ApplyBeatArmies(beat);

    CreateBeatEntities(beat);

    PublishBeatCommandDescriptors(beat);

    UpdateBeatEntities(beat);

    ApplyBeatCommandPackets(beat);

    // The command graph only gets marked here (`DirtyCommandGraph`, inlined:
    // the `lock()` and the byte store); the mesh rebuild it implies runs back
    // in `SessionFrame`.
    DirtyCommandGraph();

    if (worldCamera != nullptr) {
      for (const SCamFollowParams& follow : beat.mFollowCameras) {
        worldCamera->CameraFollow(follow);
      }
    }

    HandSyncToUi(beat);
    (void)SCR_LuaDoString("OnSync()", mState);

    mSessionPauseStateA = static_cast<std::uint8_t>(beat.mPausedBy != -1);
    mDebugCanvas = beat.mTickDebugCanvas;
    mBeatDebugCanvas = beat.mBeatDebugCanvas;
    ren_FogOfWar = beat.mFogOfWar;
    terrainRes->SyncTerrain(beat.mTerrainUpdate.get());
    mSimResources = beat.mSimResources;

    // `fa::vector<SExtraUnitData>::operator=` (`legacy/containers/Vector.h`).
    // Previously mis-wired through `AssignSyncInlineVectors` (a per-element
    // `SyncInlineVector` scratch-run copy) at this exact call site, never a
    // flat `int32_t[4]` element; removed the wrong helper and call directly.
    mSyncExtraUnitData = beat.mSyncExtraUnitData;

    for (const fa::string& printLine : beat.mPrintField) {
      CON_Printf("%s", printLine.c_str());
    }

    ReportBeatDesyncs(beat);

#if SCFA_SERVER_MODE
    // Added in our engine implementation, server mode: `/sessionsummary` (WP11.6 check).
    // Without it, nothing.
    scfa::remote::client::NoteSessionBeat(*this, beat);
#endif

    if (beat.mGameOver && IsGameOver == 0u) {
      IsGameOver = 1u;
      UI_NoteGameOver();
      if (CFG_GetArgOption("/exitongameover", 0u, nullptr)) {
        gShellApp->ExitMainLoop();
      }
    }

    ExitAtTickIfAsked();

    if (mPendingSaveData) {
      ApplyPendingSaveData();
    }

    TickBeatUnits(beat);

    // Added in our engine implementation (`ui_FactoryPreOrders`): after the units' ticks
    // noted the new ones.
    PlannedFactoryManager::Get().Update(*this);

    UpdateOrphansAndVisibility();
#if SCFA_SERVER_MODE
    if (sBeatObserver != nullptr) {
      sBeatObserver(*this, beat.mCurBeat, sBeatObserverContext);
    }
#endif

    AdvanceCommandIssueHelpersToBeat(*mCommandManager, beat.mCurBeat);

    if (mRequestingPauseState != 0u && beat.mCurBeat - mPauseRequester >= 0) {
      mRequestingPauseState = 0u;
    }

    CheckForNecessaryUIRefresh();

    if (IUIManager* const uiManager = UI_GetManager(); uiManager != nullptr) {
      (void)uiManager->DoBeat();
    }

    if (!beat.mSubmitArmyStats.empty()) {
      LAUNCHLINK_SubmitArmyStats(beat.mSubmitArmyStats);
    }

    if (dbg_Metronome && USER_GetSound() != nullptr) {
      USER_GetSound()->Play(fa::string("Tick", 4u), fa::string("TestBank", 8u));
    }
  }

  // Part of DoBeat. Sounds, particles, decals, camera shakes, waves and
  // playable-area changes.
  void CWldSession::ApplyBeatEffects(
    const SSyncData& beat,
    CameraImpl* const worldCamera,
    IWldTerrainRes* const terrainRes
  )
  {
    USER_GetSound()->UpdateSoundRequests(beat.mAudioRequests);

    if (beat.mAdvanced) {
      sWorldParticles.AdvancementBeat();
    }
    if (beat.mParticleBuffer) {
      // Added in our engine implementation (ren_DynamicLights): the beat's light sources, stamped with the beat's game
      // tick (the clock the particle shader and DynamicLights::Render age by; the beat count runs on through pauses).
      DynamicLights::Get().AddParticles(
        *static_cast<const SParticleBuffer*>(beat.mParticleBuffer.get()), beat.mCurTick
      );
      sWorldParticles.AddParticlesOverFrames(std::static_pointer_cast<const SParticleBuffer>(beat.mParticleBuffer));
      // Dynamic Lights (docs/DYNAMIC_LIGHTS.md), render only: the irradiance field's own feed of the same beat. While
      // it is on, the screen-space effect lights above neither collect nor draw (DynamicLights::IsActive), so the two
      // never run together.
      lights::FeedParticleBuffer(*static_cast<const SParticleBuffer*>(beat.mParticleBuffer.get()), beat.mCurTick);
    }

    auto* const decalManager = static_cast<CDecalManager*>(terrainRes->GetDecalManager());
    decalManager->AddDecals(beat.mAddDecals);
    decalManager->RemoveDecals(beat.mRemoveDecals);
    decalManager->ProcessRemovals(beat.mCurTick);

    // Camera shakes reach every live camera, not just the world one.
    {
      const fa::vector<CameraImpl*> allCameras = CAM_GetAllRCamCameras();
      for (const SCamShakeParams& shake : beat.mCamShakeParams) {
        for (CameraImpl* const camera : allCameras) {
          if (camera != nullptr) {
            camera->CameraShake(shake);
          }
        }
      }
    }

    if (worldCamera != nullptr) {
      terrainRes->UpdateWaveSystem(worldCamera->CameraGetView(), worldCamera->CameraGetTargetZoom(), mGameTick);
      // Added in our engine implementation (docs/projects/RIVERS.md): the curtains of the waterfalls in view, added
      // after the renderer cleared its beams for this beat; a beat in which the game did not advance (a pause)
      // keeps the last ones.
      water::falls::OnBeat(worldCamera->CameraGetView(), beat.mAdvanced, static_cast<std::int32_t>(beat.mCurTick));
    }

    // Added in our engine implementation: all of the beat's map changes in one call, the same as
    // `NotifyMapChange` for each in order (IWldTerrainRes::NotifyMapChanges); SCMP_021's first beat
    // carries 3584.
    terrainRes->NotifyMapChanges(beat.mPlayableRectUpdates.begin(), beat.mPlayableRectUpdates.size());
  }

  // Part of DoBeat. A new army grid means new armies; each lands in its own index slot, and the listener is re-seated
  // afterwards because the focus army may now exist.
  void CWldSession::ApplyBeatArmies(
    const SSyncData& beat
  )
  {
    if (!beat.mNewGrids.empty()) {
      for (const SSTIArmyConstantData& armyConstantData : beat.mNewGrids) {
        UserArmy* const army = new UserArmy(this, armyConstantData);
        userArmies[static_cast<std::size_t>(army->mArmyIndex)] = army;
      }
      USER_GetSound()->SetListenerArmy(ArmyAtIndexOrNull(userArmies, FocusArmy));
    }

    // Army updates are positional: the Nth record belongs to the Nth army.
    {
      std::size_t armyIndex = 0;
      for (const SSTIArmyVariableData& armyUpdate : beat.mArmyUpdates) {
        (void)AssignArmyVariableData(armyUpdate, &userArmies[armyIndex]->mVarDat);
        ++armyIndex;
      }
    }
  }

  // Part of DoBeat. New entities, then new units.
  void CWldSession::CreateBeatEntities(
    const SSyncData& beat
  )
  {
    for (const SCreateEntityParams& createParams : beat.mNewEntities) {
      AddEntity(new UserEntity(*this, createParams));
    }

    for (const SCreateUnitParams& createParams : beat.mNewUnits) {
      AddEntity(new UserUnit(this, createParams));
    }
  }

  // Part of DoBeat. A helper for every command the sim published this beat.
  void CWldSession::PublishBeatCommandDescriptors(
    const SSyncData& beat
  )
  {
    for (const SSTICommandConstantData& commandConstantData : beat.mPublishedCommandDescriptors) {
      (void)FindOrCreateCommandIssueHelper(*mCommandManager, commandConstantData, 0u, 0);
    }

    // Added in our engine implementation (issue #275): orders this client gave
    // before it restarted keep their ids, and `Sim::ValidateNewCommandId`
    // refuses an id in use.
    if (
      CClientManagerImpl* const clients = sSimDriver != nullptr ? sSimDriver->GetClientManager() : nullptr;
      clients != nullptr && clients->mRejoinFeed != nullptr
    ) {
      for (const SSTICommandConstantData& commandConstantData : beat.mPublishedCommandDescriptors) {
        const auto commandId = static_cast<std::uint32_t>(commandConstantData.cmd);
        const std::int32_t lowId = static_cast<std::int32_t>(commandId & 0x00FFFFFFu);
        if ((commandId >> 24u) == mCommandManager->mSourceId && lowId >= mCommandManager->mIdPool.mNextLowId) {
          mCommandManager->mIdPool.mNextLowId = lowId + 1;
        }
      }
    }
  }

  // Part of DoBeat. Unit and entity updates, erases, poses and deletes, in that
  // order.
  void CWldSession::UpdateBeatEntities(
    const SSyncData& beat
  )
  {
    if (!ApplyUnitUpdatesParallel(*this, beat.mUnitUpdates)) {
      for (const SUnitVariableUpdateEntry& unitUpdate : beat.mUnitUpdates) {
        auto* const unit = static_cast<UserUnit*>(LookupEntityId(unitUpdate.mEntityId));
        unit->UpdateUnitData(unitUpdate.mVariableData, unitUpdate.mReconFlags);
      }
    }
#if SCFA_ARCH_64BIT
    // sim_SyncUnitDelta: short records, over the unit's last whole one.
    for (const SUnitHotUpdateEntry& hotUpdate : beat.mUnitHotUpdates) {
      auto* const unit = static_cast<UserUnit*>(LookupEntityId(hotUpdate.mEntityId));
      unit->UpdateUnitHotData(hotUpdate.mData, static_cast<std::uint32_t>(hotUpdate.mReconFlags));
    }
#endif

    if (!ApplyEntityUpdatesParallel(*this, beat.mEntityUpdates)) {
      for (const SEntityVariableUpdateEntry& entityUpdate : beat.mEntityUpdates) {
        LookupEntityId(entityUpdate.mEntityId)->UpdateEntityData(entityUpdate.mVariableData);
      }
    }
#if SCFA_ARCH_64BIT
    // sim_SyncEntityDelta: short records, over the entity's last whole one.
    for (const SEntityHotUpdateEntry& hotUpdate : beat.mEntityHotUpdates) {
      LookupEntityId(hotUpdate.mEntityId)->UpdateEntityHotData(hotUpdate.mData);
    }
#endif

    // Erase means "the sim is done with this entity but the client may still be
    // animating it": drop it from the id map and park it in the orphan set.
    for (const EntId erasedId : beat.mEraseIds) {
      OrphanEntity(LookupEntityId(erasedId));
    }

    for (const SEntityPoseUpdateEntry& poseUpdate : beat.mPoseUpdates) {
      UserEntity* const entity = LookupEntityId(poseUpdate.mEntityId);
      if (entity == nullptr) {
        scfa::Logf("CWldSession::DoBeat() pose update refers to an unknown entity id (0x%08x).", poseUpdate.mEntityId);
        continue;
      }
      entity->SetPose(poseUpdate.mPose);
    }

    // Delete means gone for good.
    for (const EntId deletedId : beat.mDeleteIds) {
      UserEntity* const entity = LookupEntityId(deletedId);
      RemoveEntity(entity);
      delete entity;
    }
  }

  // Part of DoBeat. Command variable data, then removed and released commands.
  void CWldSession::ApplyBeatCommandPackets(
    const SSyncData& beat
  )
  {
    for (const SSyncPublishedCommandPacket& commandPacket : beat.mPublishedCommandPackets) {
      UserCommandIssueHelper* const helper = FindCommandIssueHelper(*mCommandManager, commandPacket.commandId);
      helper->mVariableData = commandPacket.variableData;
      helper->mVariableDataDirty = 1u;
    }

    for (const CmdId removedCommandId : beat.mPendingCommandEventRemovals) {
      delete FindCommandIssueHelper(*mCommandManager, removedCommandId);
    }

    DeleteCommandIssueHelpers(*mCommandManager, beat.mPendingReleasedCommandIds);
  }

  // Part of DoBeat. Hand the sim's Lua payload to the UI: last beat's table becomes `PreviousSync`, this beat's stream
  // becomes `Sync`, then `OnSync()` runs.
  void CWldSession::HandSyncToUi(
    const SSyncData& beat
  )
  {
    const LuaPlus::LuaObject previousSync = SCR_Copy(mState->GetGlobal("Sync"), mState);
    mState->GetGlobals().SetObject("PreviousSync", previousSync);

    // That tail was an unrecovered gap here, which left `mStream` null and
    // forced a guard that skipped the deserialize on every single beat - the
    // sim wrote the `Sync` table and the UI never saw any of it.
    scfa::BinaryReader syncReader(beat.mStream);
    LuaPlus::LuaObject currentSync;
    // Added in our engine implementation: decoded without the network decode's
    // nesting cap (see SCR_FromLocalByteStream).
    currentSync.SCR_FromLocalByteStream(currentSync, mState, &syncReader);
    mState->GetGlobals().SetObject("Sync", currentSync);
    SIM_AddRestoredUiData(currentSync, mState, IsReplay != 0); // Added in our engine implementation (replay keyframes)
  }

  // Part of DoBeat.
  // Desyncs the sim found this beat: reported to FAF and shown, unless the orders were altered.
  void CWldSession::ReportBeatDesyncs(
    const SSyncData& beat
  )
  {
    if (!beat.mDesyncs.empty()) {
      fa::vector<fa::string> desyncArmyNames;
      desyncArmyNames.reserve(beat.mDesyncs.size());

      // Added in our engine implementation: a checksum from a player whose
      // orders reached this client differently from what it acknowledged
      // sending says nothing about this game (CommandStreamCheck). It is
      // logged, not reported.
      ISTIDriver* const driver = sSimDriver.get();
      CClientManagerImpl* const clientManager = driver != nullptr ? driver->GetClientManager() : nullptr;

      for (const SDesyncInfo& desync : beat.mDesyncs) {
        const fa::string& armyName = cmdSources[static_cast<std::size_t>(desync.army)].mName;
        if (clientManager != nullptr && clientManager->OrdersAlteredFrom(static_cast<CommandSourceId>(desync.army))) {
          scfa::Warnf(
            "Desync with %s at beat %d not reported to FAF: %s's orders reached this client differently from "
            "what it acknowledged sending (see the NET warning).",
            armyName.c_str(),
            desync.beat,
            armyName.c_str()
          );
          CDesyncRecorder::AddNote(
            scfa::STR_Printf(
              "beat %d, %s: orders reached this client differently from what %s acknowledged sending",
              desync.beat,
              armyName.c_str(),
              armyName.c_str()
            )
              .c_str()
          );
          CDesyncRecorder::NoteOrdersAltered(desync.army); // issue #218: faf.orders_altered
          continue;
        }
        desyncArmyNames.push_back(armyName);
        LAUNCHLINK_ReportDesync(desync.beat, desync.army, desync.hash2.ToString(), desync.hash1.ToString());
      }

      if (!desyncArmyNames.empty()) {
        // Added in our engine implementation (issue #216): the dialog's diagnostic lines name
        // the recorder's dump.
        if (const std::string dumpPath = CDesyncRecorder::DumpPath(); !dumpPath.empty()) {
          desyncArmyNames.push_back(fa::string(("Desync dump: " + dumpPath).c_str()));
        }
        UI_ShowDesyncDialog(mGameTick, desyncArmyNames);
      }
    }
  }

  // Part of DoBeat. Added in our engine implementation (issue #218), test only: `/exitattick N` quits the app at game
  // tick N the way /exitongameover does.
  void CWldSession::ExitAtTickIfAsked()
  {
    static int sExitAtTick = -2;
    if (sExitAtTick == -2) {
      fa::vector<fa::string> args;
      sExitAtTick = CFG_GetArgOption("/exitattick", 1u, &args) && !args.empty() ? std::atoi(args[0].c_str()) : -1;
    }
    if (sExitAtTick >= 0 && static_cast<int>(mGameTick) >= sExitAtTick) {
      sExitAtTick = -1;
      scfa::Logf("exitattick: quitting at game tick %d", static_cast<int>(mGameTick));
      gShellApp->ExitMainLoop();
    }
  }

  // Part of DoBeat. Every registered unit gets its beat. The stat is what the profiler reads as "how much work is one
  // beat", so it is published even for an empty list.
  void CWldSession::TickBeatUnits(
    const SSyncData& beat
  )
  {
    // Heap-backed on purpose. `Collect` takes the vector by its
    // `scfa::fastvector<T>` base, and the base's grow path frees `start_`
    // unconditionally - it has no `originalVec_` word to test against. Hand it
    // an inline `FastVectorN` and the first push past the inline capacity calls
    // `delete[]` on the inline buffer, which here would be a stack address.
    // Until that template is restored, the base-typed API must be handed a
    // vector that really does own its storage.
    scfa::fastvector<UserEntity*> tickers;
    auto* const spatialDb = GetEntitySpatialDbStorage();
    (void)spatialDb->Collect(tickers, ENTITYTYPE_Unit);

    const auto tickerCount = static_cast<std::int32_t>(tickers.size());
    if (sEngineStat_UserSync_SessionTick_NumTickers == nullptr) {
      sEngineStat_UserSync_SessionTick_NumTickers = GetEngineStats()->GetItem("UserSync_SessionTick_NumTickers", true);
      (void)sEngineStat_UserSync_SessionTick_NumTickers->Release(0);
    }
    (void)sEngineStat_UserSync_SessionTick_NumTickers->SetInt(&tickerCount);

    // Added in our engine implementation (wld_TickPrefetch): the units are scattered in memory and Tick reads a few
    // fields of each, so the cache lines of the unit eight places ahead are asked for first. The spatial database's
    // unit lane holds only UserUnits.
    constexpr std::int32_t kTickPrefetchAhead = 8;
    const bool prefetch = wld_TickPrefetch;
    for (std::int32_t i = 0; i < tickerCount; ++i) {
      if (prefetch && i + kTickPrefetchAhead < tickerCount) {
        static_cast<const UserUnit*>(tickers[static_cast<std::size_t>(i + kTickPrefetchAhead)])->PrefetchTick();
      }
      UserEntity* const ticker = tickers[static_cast<std::size_t>(i)];
      ticker->Tick(beat.mCurBeat);
    }
  }

  // Part of DoBeat. Both weak-set drains prune as they go. The orphan walk steps the cursor before it calls out,
  // because `OrphanUpdate` can unlink the entity it was just handed; the visibility walk steps after.
  void CWldSession::UpdateOrphansAndVisibility()
  {
    for (auto orphan = mOrphans.begin(); orphan != mOrphans.end();) {
      UserEntity* const entity = *orphan;
      ++orphan;
      if (entity != nullptr) {
        entity->OrphanUpdate();
      }
    }

    for (UserEntity* const entity : mVizUpdates) {
      if (entity != nullptr) {
        entity->UpdateVisibility();
      }
    }
  }

  void CWldSession::SessionFrame(
    const float deltaSeconds
  )
  {
    static_cast<RRuleGameRules*>(mRules)->UpdateLuaState(mState);
    sWorldParticles.AddWaitingParticles(false); // Added in our engine implementation (ren_ParticlesPerFrame)

    ISTIDriver* const simDriver = sSimDriver.get();

    // Interpolation between ticks. Running with the wind means "do not
    // interpolate, just consume beats", so the fraction is pinned at a whole
    // tick and the drain below never waits for the clock.
    const std::int32_t fastForwardTarget =
      REPLAY_FastForwardTarget(); // Added in our engine implementation (replay timeline)
    if (mLastBeatWasTick == 0 || wld_RunWithTheWind || fastForwardTarget >= 0) {
      mTimeSinceLastTick = 1.0f;
    } else {
      mTimeSinceLastTick += WLD_GetSimRate() * deltaSeconds * 10.0f;
    }

    CFormation::UpdateOrientation(CursorInfo().mMouseWorldPos, mCurFormation);

    const std::int32_t tickAtFrameStart = mGameTick;
    const std::int32_t targetTick = mGameTick + fa::FloorToIntX87(mTimeSinceLastTick);

    // Added in our engine implementation (issue #275): a client catching up
    // shows nothing worth waiting for, and its driver needs the queue to have
    // room at the handover.
    CClientManagerImpl* const frameClients = simDriver->GetClientManager();
    const bool rejoinCatchingUp = frameClients != nullptr && frameClients->RejoinCatchingUp();

    // Drain the driver's sync queue. Bounded at 100 beats so a burst after a
    // stall cannot make one frame arbitrarily long.
    std::int32_t beatsApplied = 0;
    // Added in our engine implementation (replay timeline): a fast-forward takes what the sim has ready for most
    // of a frame, so the UI stays responsive, and a paused replay moves too.
    if (fastForwardTarget >= 0) {
      constexpr std::chrono::milliseconds kFastForwardFrameBudget{15};
      const auto frameStart = std::chrono::steady_clock::now();
      while (mGameTick < fastForwardTarget && IsGameOver == 0 && simDriver->HasSyncData()) {
        SSyncData* packet = nullptr;
        simDriver->GetSyncData(packet);
        DoBeat(fa::auto_ptr<SSyncData>(packet));
        ++beatsApplied;
        if (std::chrono::steady_clock::now() - frameStart >= kFastForwardFrameBudget) {
          break;
        }
      }
      REPLAY_AfterFastForwardFrame(*this, beatsApplied);
    } else
      for (; beatsApplied < 100 && !WLD_IsReplaySimSwapping(); ++beatsApplied) {
        if (mReplayIsPaused) {
          // A paused replay still applies beats until it lands on a tick.
          if (mLastBeatWasTick != 0) {
            break;
          }
        } else if (mGameTick >= targetTick && !wld_RunWithTheWind && !rejoinCatchingUp) {
          break;
        }

        if (!simDriver->HasSyncData()) {
          break;
        }

        SSyncData* packet = nullptr;
        simDriver->GetSyncData(packet);
        DoBeat(fa::auto_ptr<SSyncData>(packet));
      }

    if (sEngineStat_Sync_Count == nullptr) {
      sEngineStat_Sync_Count = GetEngineStats()->GetItem("Sync_Count", true);
      (void)sEngineStat_Sync_Count->Release(0);
    }
    (void)sEngineStat_Sync_Count->SetInt(&beatsApplied);

    // Added in our engine implementation (wld_FrameClock): the session's first tick reached the
    // screen. The frames before it include the long first frame of play, which would hold up
    // the frame clock's average for the next frames and rush the opening ticks out a few
    // milliseconds apart.
    if (!gSessionShowedTick && mGameTick != tickAtFrameStart) {
      gSessionShowedTick = true;
      gFrameClockResetPending = true;
    }

    // Whatever the drain consumed comes back off the interpolation fraction, so
    // the render clock does not run ahead of the sim clock.
    if (fastForwardTarget >= 0) {
      mTimeSinceLastTick = 0.0f;
    } else if (!wld_RunWithTheWind) {
      const float remainder = mTimeSinceLastTick - static_cast<float>(mGameTick - tickAtFrameStart);
      mTimeSinceLastTick = std::max(0.0f, std::min(remainder, 1.0f));
    }

    if (const std::shared_ptr<UICommandGraph> commandGraph = GetCommandGraph(false)) {
      commandGraph->CreateMeshes();
    }

    mCurThread->UserFrame();
  }

  void CWldSession::GetSelectionUnits(
    fa::vector<UserUnit*>& outUnits
  ) const
  {
    outUnits.clear();

    // The selection is a set, so every unit appears once: no duplicate check (with one, a
    // selection of n units cost n^2/2 compares, per caller, per frame).
    for (UserEntity* const entity : mSelection) {
      if (UserUnit* const userUnit = entity->IsUserUnit(); userUnit != nullptr) {
        outUnits.push_back(userUnit);
      }
    }
  }

  /**
   * Adds every selected unit to `outUnits`. The walk prunes the selection's
   * dead entries as it goes, so this `QBE` (const) member does change the tree.
   */
  void CWldSession::GetSelectionUnits(
    WeakSet<UserUnit>& outUnits
  ) const
  {
    for (UserEntity* const entity : mSelection) {
      if (UserUnit* const unit = entity->IsUserUnit(); unit != nullptr) {
        (void)outUnits.Add(unit);
      }
    }
  }

  /**
   * Walks selected units and keeps only those that can attack the currently
   * hovered entity.
   */
  void CWldSession::GetValidAttackingUnits(
    fa::vector<UserUnit*>& outUnits
  ) const
  {
    outUnits.clear();

    const UserEntity* const hoveredTarget = this->GetHoveredUserEntity();
    for (UserEntity* const entity : mSelection) {
      UserUnit* const userUnit = entity->IsUserUnit();
      if (!userUnit) {
        continue;
      }

      if (userUnit->CanAttackTarget(hoveredTarget, true)) {
        AppendUnitUnique(outUnits, userUnit);
      }
    }
  }

  /**
   * Performs one ordered entity-id lookup in the world-session entity map and
   * returns the live `UserEntity*` when the key is present.
   */
  UserEntity* CWldSession::LookupEntityId(
    const EntId entityId
  )
  {
    // `find`, compare against `end()`, return the mapped value.
    const auto it = mEntities.find(static_cast<std::uint32_t>(entityId));
    return it != mEntities.end() ? it->second : nullptr;
  }

  /**
   * Replaces the active selection set from `selection`, broadcasts one `{previous,current,added,removed}`
   * selection-event payload, updates max-selection bookkeeping, and refreshes sync-filter mask B when changed.
   */
  void CWldSession::SetSelection(
    const WeakSet<UserEntity>& selection
  )
  {
    bool selectionChanged = false;

    // What the new selection adds and what it drops.
    WeakSet<UserEntity> addedEntities;
    for (UserEntity* const entity : selection) {
      if (mSelection.Find(entity) == mSelection.end()) {
        selectionChanged = true;
        (void)addedEntities.Add(entity);
      }
    }

    WeakSet<UserEntity> removedEntities;
    for (UserEntity* const entity : mSelection) {
      if (selection.Find(entity) == selection.end()) {
        selectionChanged = true;
        (void)removedEntities.Add(entity);
      }
    }

    mSelectionBroadcaster.BroadcastEvent(SSelectionEvent{&mSelection, &selection, &addedEntities, &removedEntities});

    // The set's assignment (self test), then the live count.
    mSelection = selection;
    mSelectionSize = static_cast<std::uint32_t>(mSelection.Size());

    if (selectionChanged) {
      if (ISTIDriver* const activeDriver = sSimDriver.get(); activeDriver != nullptr) {
        SSyncFilterMaskBlock selectionMask{};
        BuildSelectionSyncMask(mSelection, selectionMask);
        activeDriver->SetSyncFilterMaskB(selectionMask);
      }

      UI_EndCommandMode();
    }
  }

  void CWldSession::SetSelectionUnits(
    const fa::vector<UserUnit*>& units
  )
  {
    WeakSet<UserEntity> nextSelection;
    for (UserUnit* const unit : units) {
      if (unit != nullptr) {
        (void)nextSelection.Add(unit);
      }
    }

    SetSelection(nextSelection);
  }

  bool CWldSession::CanSelectUnit(
    UserUnit* const unit
  ) const
  {
    const UserEntity* const entity = static_cast<const UserEntity*>(unit);
    const bool selectableByArmy = entity != nullptr && entity->IsSelectable() && entity->mArmy == GetFocusUserArmy();
    return selectableByArmy || (UI_SelectAnything && static_cast<const void*>(this) != nullptr && IsCheatsEnabled);
  }

  float CWldSession::GetDelayToNextBeat() const
  {
    if (mReplayIsPaused != 0u && mLastBeatWasTick != 0) {
      return (std::numeric_limits<float>::infinity)();
    }

    if (mTimeSinceLastTick < 1.0f) {
      return (1.0f - mTimeSinceLastTick) / (WLD_GetSimRate() * 10.0f);
    }

    return 0.0f;
  }

  /**
   * Applies one playable rectangle to terrain and updates user-entity mesh
   * hidden flags to match whether each entity lies inside that rectangle.
   */
  void CWldSession::SyncPlayableRect(
    const scfa::Rect2i& playableRect
  )
  {
    if (mWldMap != nullptr && mWldMap->mTerrainRes != nullptr) {
      (void)ApplyTerrainPlayableRect(mWldMap->mTerrainRes, playableRect);
    }

    for (const auto& [entityId, entity] : mEntities) {
      if (entity == nullptr) {
        continue;
      }

      MeshInstance* const meshInstance = entity->mMeshInstance;
      if (meshInstance == nullptr) {
        continue;
      }

      const int mapX = static_cast<int>(entity->mVariableData.mCurTransform.pos_.x);
      const int mapZ = static_cast<int>(entity->mVariableData.mCurTransform.pos_.z);
      const bool insidePlayableRect =
        mapX >= playableRect.x0 && mapX < playableRect.x1 && mapZ >= playableRect.z0 && mapZ < playableRect.z1;
      const bool editorHidden = ed_HideUserUnits && entity->IsUserUnit() != nullptr;
      meshInstance->isHidden = insidePlayableRect && !editorHidden ? 0u : 1u;
    }
  }

  std::shared_ptr<SSessionSaveData> CWldSession::GetSaveData() const
  {
    std::shared_ptr<SSessionSaveData> saveData{new SSessionSaveData()};
    // Every unit's named selection sets (`UserUnit::mSelectionSets`), keyed by
    // the unit's entity id.
    for (const auto& [entityId, entity] : mEntities) {
      UserUnit* const unit = entity != nullptr ? entity->IsUserUnit() : nullptr;
      if (unit == nullptr) {
        continue;
      }

      for (const fa::string& selectionSet : unit->mSelectionSets) {
        saveData->mNodeMap.insert(std::make_pair(entityId, selectionSet));
      }
    }

    return saveData;
  }

  /**
   * Returns one value-copy of the session scenario-info Lua object.
   */
  LuaPlus::LuaObject CWldSession::GetScenarioInfo() const
  {
    return LuaPlus::LuaObject(mScenarioInfo);
  }
} // namespace moho
