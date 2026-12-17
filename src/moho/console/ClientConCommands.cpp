// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
// Added in our engine implementation (dedicated-server plan WPL.4, WPR.11): the
// console commands and variables of the client - UI, camera, input, rendering,
// window, device options, selection and the user world's session - moved
// unchanged out of CConCommand.cpp, which keeps the console itself and the
// simulation's commands. Registration is by name into the console's map, so
// where a command is defined does not change the console; this file is listed
// right after CConCommand.cpp.

#include "moho/console/CConCommand.h"
#include "moho/entity/UserEntityMeshBox.h"
#include "moho/console/ConCommandJoin.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdarg>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <map>
#include <mutex>
#include <new>
#include <string>
#include <string_view>
#include "scfa/core/containers/String.h"
#include "scfa/core/reflection/Reflection.h"
#include "scfa/core/streams/FileStream.h"
#include "scfa/core/utils/Global.h"
#include "scfa/core/utils/Logging.h"
#include "legacy/exceptions/StdExcept.h"
#include "scfa/gal/MeshFormatter.h"
#include "legacy/containers/Vector.h"
#include "lua/LuaObject.h"
#include "lua/LuaRuntimeTypes.h"
#include "moho/animation/CAniPose.h"
#include "moho/animation/CAniSkel.h"
#include "legacy/containers/Map.h"
#include "legacy/containers/Set.h"
#include "moho/app/WEmitterEditor.h"
#include "moho/app/WinApp.h"
#include "moho/app/AppRuntimeTypes.h"
#include "moho/audio/CUserSoundManager.h"
#include "moho/audio/IUserSoundManager.h"
#include "moho/client/Localization.h"
#include "moho/command/SSTICommandIssueData.h"
#include "moho/console/CConFunc.h"
#include "moho/containers/SCoordsVec2.h"
#include "moho/core/Thread.h"
#include "moho/entity/Entity.h"
#include "moho/entity/UserEntity.h"
#include "moho/math/MathReflection.h"
#include "moho/lua/CScrLuaBinder.h"
#include "moho/lua/CScrLuaInitForm.h"
#include "moho/lua/CScrLuaObjectFactory.h"
#include "moho/lua/SCR_String.h"
#include "moho/mesh/Mesh.h"
#include "moho/misc/ID3DDeviceResources.h"
#include "moho/misc/ScrDebugHooks.h"
#include "moho/net/CClientManagerImpl.h"
#include "moho/misc/IConOutputHandler.h"
#include "moho/misc/Stats.h"
#include "moho/misc/StartupHelpers.h"
#include "moho/render/MapImager.h"
#include "moho/render/RCamManager.h"
#include "moho/render/camera/CameraImpl.h"
#include "moho/render/d3d/CD3DDevice.h"
#include "moho/render/d3d/CD3DEffectTechnique.h"
#include "moho/resource/RResId.h"
#include "moho/resource/blueprints/RUnitBlueprint.h"
#include "moho/resource/blueprints/RUnitBlueprintCapabilityEnums.h"
#include "moho/sim/CRandomStream.h"
#include "moho/render/CWldTerrainDecalTYPETypeInfo.h"
#include "moho/sim/CWldMap.h"
#include "moho/sim/COGrid.h"
#include "moho/sim/IdleUnitSelector.h"
#include "moho/math/AxisAlignedBounds.h"
#include "moho/sim/CWldSession.h"
#include "moho/terrain/splat/CWldSplat.h"
#include "moho/sim/RRuleGameRules.h"
#include "moho/sim/Sim.h"
#include "moho/sim/STIMap.h"
#include "moho/sim/SimDriver.h"
#include "moho/sim/UserArmy.h"
#include "moho/ui/CUIManager.h"
#include "moho/ui/IUIManager.h"
#include "moho/ui/UiRuntimeTypes.h"
#include "moho/unit/core/IUnit.h"
#include "moho/unit/core/UnitAttributes.h"
#include "moho/unit/core/UserUnit.h"
namespace moho
{
  // Defined in CConCommand.cpp.
  extern bool sPathDebuggerEnabled;
} // namespace moho

using namespace moho;

// Added in our engine implementation: helpers shared with the file these
// functions came from.
namespace
{
  // ---- UISelectionByCategory support ----

  constexpr const char* kConsoleStartupShowArmyStatsDescription = "Show engine statistics";
  constexpr const char* kConsoleStartupShowStatsDescription = "Show engine statistics";

  constexpr const char* kConsoleStartupConFindUnitDescription =
    "Find a unit by a (case insensitive) string contained in its description.";
  constexpr const char* kConsoleStartupSCLuaDebuggerDescription = "Open Lua debugger window";
  constexpr const char* kConsoleStartupWLDAdvanceBeatDescription = "Advance the sim one beat.";

  /// Help text of the `AddSplat` console command.
  constexpr const char* kConsoleStartupConAddSplatDescription = "Add a splat to the world underneath the cursor";
  constexpr const char* kConsoleStartupConDebugClearBuildTemplatesDescription =
    "debug clear and disable the build templates.";
  constexpr const char* kConsoleStartupConDestroySelectedUnitsDescription = "destroy selected units.";
  constexpr const char* kConsoleStartupConKillSelectedUnitsDescription = "kill selected units.";
  constexpr const char* kConsoleStartupConRenameUnitDescription =
    "Give selected unit a custom name, or with no parameters print name";
  constexpr const char* kConsoleStartupConUITrackUnitDescription = "track selected units.";
  constexpr const char* kConsoleStartupDoSimCommandDescription = "do a sim command.";
  constexpr const char* kConsoleStartupPathDebugDescription = "Debug the path finder";
  constexpr const char* kConsoleStartupSkipUIChecksDescription = "Don't perform any command validation in UI";
  constexpr const char* kConsoleStartupUIDumpControlsUnderCursorDescription =
    "Dumps all controls under the cursor to the debug log";
  constexpr const char* kConsoleStartupWLDGameSpeedDescription = "Set a new game speed";
  constexpr const char* kConsoleStartupWLDRestartBeatDescription = "Restart rendering the current beat.";
  constexpr const char* kConsoleStartupWLDSingleStepDescription = "Single-step the sim one tick.";
  constexpr const char* kPathDebuggerCreateUiMethodName = "CreateUI";
  constexpr const char* kPathDebuggerDestroyUiMethodName = "DestroyUI";
  constexpr const char* kPathDebuggerLoadErrorText = "could not load the \"/lua/debug/pathdebugger.lua\" module";
  constexpr const char* kPathDebuggerModulePath = "/lua/debug/pathdebugger.lua";

  [[nodiscard]] IUnit* ResolveIUnitBridge(
    UserUnit* const userUnit
  ) noexcept
  {
    return userUnit ? static_cast<IUnit*>(userUnit) : nullptr;
  }

  /**
   * Returns the bitwise `commandCapsMask` flag for one
   * user-unit selection entry, or 0 when the entity is not a user-unit.
   */
  [[nodiscard]] std::uint32_t GetUserUnitCommandCapsMask(
    moho::UserUnit* const userUnit
  ) noexcept
  {
    moho::IUnit* const iunit = ResolveIUnitBridge(userUnit);
    if (iunit == nullptr) {
      return 0u;
    }
    return iunit->GetAttributes().commandCapsMask;
  }
  /// The screen point `CON_CreateUnit` last projected through the world camera.
  /// Repeating the same point makes the command fall back to the live cursor
  /// world position instead of re-projecting.
  moho::math::Vector2f lastMouseScreenPos{};
  struct LowercasedCopyResult
  {
    char* begin;
    char* end;
  };
  void PrintLocalizedConsoleLine(
    const char* const locToken
  )
  {
    const fa::string localizedText = Loc(USER_GetLuaState(), locToken != nullptr ? locToken : "");
    CON_Printf("%s", localizedText.c_str());
  }
  /**
   * Imports `/lua/ui/game/rename.lua` and invokes
   * `ShowRenameDialog(currentName)` while in `UIS_game`.
   */
  void ShowRenameDialogLua(
    const char* const currentName
  )
  {
    if (sUIState != UIS_game) {
      return;
    }

    CUIManager* const uiManager = static_cast<CUIManager*>(UI_GetManager());
    LuaPlus::LuaState* const state = uiManager != nullptr ? uiManager->mLuaState : nullptr;
    if (state == nullptr) {
      return;
    }

    try {
      LuaPlus::LuaObject renameModule = SCR_Import(state, "/lua/ui/game/rename.lua");
      LuaPlus::LuaObject showRenameDialogObject = renameModule["ShowRenameDialog"];
      LuaPlus::LuaFunction<void> showRenameDialogFn(showRenameDialogObject);
      showRenameDialogFn(currentName != nullptr ? currentName : "");
    } catch (const std::exception& exception) {
      scfa::Warnf("Error running '/lua/ui/game/rename.lua: %s", exception.what() != nullptr ? exception.what() : "");
    }
  }
  [[nodiscard]]
  const char* TokenDataOrEmpty(
    const fa::string* token
  ) noexcept
  {
    return token != nullptr ? token->c_str() : "";
  }

  /**
   * Byte-compares one screen-space cursor point against the cached
   * create-unit cursor point and returns `-1`, `0`, or `1`.
   */
  [[nodiscard]]
  int cmp_LastMouseScreenPos(
    const moho::math::Vector2f& mouseScreenPos
  ) noexcept
  {
    const int rawCompare = std::memcmp(&mouseScreenPos, &lastMouseScreenPos, sizeof(moho::math::Vector2f));
    if (rawCompare > 0) {
      return 1;
    }
    if (rawCompare < 0) {
      return -1;
    }
    return 0;
  }
  /**
   * Copies one byte range into an output buffer while lowercasing each source byte. Returns the original output begin
   * and the advanced output cursor.
   */
  [[nodiscard]]
  LowercasedCopyResult CopyLowercasedRange(
    char* outputBegin,
    const char* inputBegin,
    const char* inputEnd
  ) noexcept
  {
    char* outputCursor = outputBegin;
    for (const char* inputCursor = inputBegin; inputCursor != inputEnd; ++inputCursor) {
      *outputCursor++ = static_cast<char>(std::tolower(static_cast<unsigned char>(*inputCursor)));
    }

    return {outputBegin, outputCursor};
  }
  /**
   * `UserUnit::GetCustomName`: the unit's custom-name `fa::string`.
   */
  [[nodiscard]] const fa::string& CustomNameStorage(
    UserUnit* const userUnit
  ) noexcept
  {
    return userUnit->GetCustomName();
  }
  /**
   * The first live selected entity, or `nullptr` when none is left: `begin()`
   * from the leftmost node. Both `UI_TrackUnit` and `RenameUnit` open with it.
   */
  [[nodiscard]] moho::UserEntity* FirstLiveSelectedEntity(
    const moho::WeakSet<moho::UserEntity>& selection
  )
  {
    const auto first = selection.begin();
    return first != selection.end() ? *first : nullptr;
  }
  /**
   * Resolves the first still-live `UserEntity` held by one session selection
   * set, or null when the selection has none left.
   */
  [[nodiscard]] moho::UserEntity* FirstLiveSelectedUserEntity(
    const moho::WeakSet<moho::UserEntity>& selection
  )
  {
    if (selection.Empty()) {
      return nullptr;
    }
    return *selection.begin();
  }
  [[nodiscard]]
  fa::string JoinConCommandTokens(
    const fa::vector<fa::string>& args,
    const std::size_t firstTokenIndex
  )
  {
    const std::size_t count = args.size();
    if (firstTokenIndex >= count) {
      return {};
    }

    return AppendJoinedStringRange(args.data() + firstTokenIndex, args.data() + count, " ");
  }
  constexpr const char* kConsoleStartupCamDefaultMiniLODDescription = "Default LOD for mini-map";
  constexpr const char* kConsoleStartupCamFreeDescription = "Allow the camera to remain rotated";
  constexpr const char* kConsoleStartupCamSetLODDescription = "Set the lod scale factor for a camera";
  constexpr const char* kConsoleStartupConCopySelectedUnitsToClipboardDescription =
    "Copy all the selected units to the clipboard.";
  constexpr const char* kConsoleStartupConCreatePropDescription = "Spawn a prop underneath the mouse cursor";
  constexpr const char* kConsoleStartupConCreateUnitDescription =
    "spawn a unit by id at the mouse cursor or specified location, case sensitive";
  constexpr const char* kConsoleStartupConD3DAntiAliasingSamplesDescription = "";
  constexpr const char* kConsoleStartupConDebugGenerateBuildTemplateDescription =
    "debug generate and enable build templates from the current selection.";
  constexpr const char* kConsoleStartupConDumpPreloadedTexturesDescription = "Dump debug texture info";
  /// Help text of the `EFX_CreateEmitterWindow` console command.
  constexpr const char* kConsoleStartupConEfxCreateEmitterWindowDescription = "Create emitter control window";
  constexpr const char* kConsoleStartupConExecutePasteBufferDescription = "Execute paste buffer in clipboard.";
  constexpr const char* kConsoleStartupConExitDescription = "Exit the application.";
  constexpr const char* kConsoleStartupConInBindKeyDescription =
    "Specify a key combo and a console command, binds console command to key";
  constexpr const char* kConsoleStartupConInDumpKeyBindingsDescription = "Shows all the key bindings";
  constexpr const char* kConsoleStartupConInDumpKeyNamesDescription = "Shows all the key names";
  constexpr const char* kConsoleStartupConInSetKeyNameDescription = "Set a key name to map to a key code";
  constexpr const char* kConsoleStartupConIssueCommandDescription =
    "Issue the buildSilo/dive/stop command to the selected units.";
  constexpr const char* kConsoleStartupConLotsOfPropsDescription =
    "spawn 100 props all over the map 2nd Arg = name of prop";
  constexpr const char* kConsoleStartupConLuaDescription = "Run a bit of lua code.";
  constexpr const char* kConsoleStartupConMeshRebatchDescription = "Override mesh batch settings";
  constexpr const char* kConsoleStartupConProcessInfoPairDescription =
    "set the assist mode flag for the selected units.";
  constexpr const char* kConsoleStartupConRenMipSkipLevelsDescription = "";
  constexpr const char* kConsoleStartupConStartCommandModeDescription = "Set the UI context for some commands.";
  constexpr const char* kConsoleStartupConUiResetViewDescription = "Reset a named camera to the default view";
  constexpr const char* kConsoleStartupConWinShowLogDialogDescription = "Explicit show/hide log dialog box";
  constexpr const char* kConsoleStartupConWinToggleLogDialogDescription = "Show/hide log dialog box";
  constexpr const char* kConsoleStartupConInputBoxDescription = "Test the input box dialog.";
  constexpr const char* kConsoleStartupD3DForceDirect3DDebugDescription =
    "Disable shader optimization and allow D3D debugging.";
  constexpr const char* kConsoleStartupD3DForceSoftwareVPDescription = "Force D3d to do vertex processing in software.";
  constexpr const char* kConsoleStartupD3DNoPureDeviceDescription = "Use a non-pure D3D hardware device.";
  constexpr const char* kConsoleStartupD3DUseRefRastDescription = "Force D3d to do rasterization in software.";
  constexpr const char* kConsoleStartupD3DWindowsCursorDescription = "";
  constexpr const char* kConsoleStartupDumpActiveLoopsDescription = "List all active entity loops";
  constexpr const char* kConsoleStartupDumpCameraDescription = "Dump out camera position data for the editor";
  constexpr const char* kConsoleStartupDumpOutputFrameNumberDescription = "Starting frame to dump on";
  constexpr const char* kConsoleStartupGraphicsFidelitySupportedDescription = "maximum graphics fidelity supported";
  constexpr const char* kConsoleStartupPopupCreateUnitMenuDescription = "Popup the create unit menu.";
  constexpr const char* kConsoleStartupQuitDescription = "Quit the session.";
  constexpr const char* kConsoleStartupRenBgLowerBoundDescription = "";
  constexpr const char* kConsoleStartupRenBloomBlurKernelScaleDescription = "Amount to scale blurred amount by.";
  constexpr const char* kConsoleStartupRenBloomGlowCopyScaleDescription =
    "Scale when copying glowing stuff to glow buffer before blur";
  constexpr const char* kConsoleStartupRenClutterRadiusDescription = "";
  constexpr const char* kConsoleStartupRenMapBorderAddDescription = "Add a mesh to the map border list";
  constexpr const char* kConsoleStartupRenMapBorderClearDescription = "Clear all map border meshes";
  constexpr const char* kConsoleStartupRenMeshDissolveCutoffDescription = "";
  constexpr const char* kConsoleStartupRenMeshDissolveDescription = "Fade mesh alpha from 1.0 to 0.0";
  constexpr const char* kConsoleStartupRenMeshSkinnedDescription =
    "toggle rendering of meshes which have and use skeletons";
  constexpr const char* kConsoleStartupRenMeshStaticDescription =
    "toggle rendering of meshes which do not have or ignore skeletons";
  constexpr const char* kConsoleStartupRenSelectBoxesDescription = "Toggle selection box rendering";
  constexpr const char* kConsoleStartupRenSelectBracketMinPixelSizeDescription =
    "Minimum selection bracket thickness in pixels.";
  constexpr const char* kConsoleStartupRenSelectBracketSizeDescription = "Default selection bracket thickness";
  constexpr const char* kConsoleStartupRenSelectColorDescription = "What color do we want the selection box?";
  constexpr const char* kConsoleStartupRenSelectionHeightFudgeDescription =
    "How far off the ground selection boxes are fudged";
  constexpr const char* kConsoleStartupRenSelectionSizeFudgeDescription =
    "How much selection box extents are fudged (multiplier)";
  constexpr const char* kConsoleStartupRenShadowBiasDescription = "Constant shadow bias";
  constexpr const char* kConsoleStartupRenShorelineCutoffDescription = "Shoreline LOD cutoff";
  constexpr const char* kConsoleStartupRenShorelineDescription = "Render shoreline";
  constexpr const char* kConsoleStartupRenShowSkeletonsDescription = "Show mesh skeletons";
  constexpr const char* kConsoleStartupRenUnitSelectionScaleDescription =
    "How much unit selection box extents are scaled (multiplier)";
  constexpr const char* kConsoleStartupSCCreateEntityDialogDescription =
    "Create object editing box for the primary selected unit";
  constexpr const char* kConsoleStartupSetFocusArmyDescription = "Pass in army index or -1";
  constexpr const char* kConsoleStartupShadowFidelityDescription = "current shadow fidelity setting";
  constexpr const char* kConsoleStartupShadowFidelitySupportedDescription = "maximum shadow fidelity supported";
  constexpr const char* kConsoleStartupTeleportSelectedUnitsDescription = "teleport selected units.";
  constexpr const char* kConsoleStartupTimestampDescription = "Dump out EXE timestamp";
  constexpr const char* kConsoleStartupUiAlwaysRenderStrategicIconsDescription =
    "When true, strategic icons always render, even when zoomed in";
  constexpr const char* kConsoleStartupUIApplySelectionSetDescription =
    "Takes a selection set name and applies the selection";
  constexpr const char* kConsoleStartupUiArrowKeysScrollViewDescription =
    "Toggle if the arrow keys scroll the main view";
  constexpr const char* kConsoleStartupUiCommandGraphMaxNodeUnitsDescription = "Limits the size of the waypoints";
  constexpr const char* kConsoleStartupUICreateHead1MapDescription =
    "Destroys anything on head 1 and shows a full screen map in its place";
  constexpr const char* kConsoleStartupUiCurveSegmentsDescription = "How many segments to subdivide curves into";
  constexpr const char* kConsoleStartupUiCurveSmoothnessDescription =
    "How big to make curves when drawing command previews";
  constexpr const char* kConsoleStartupUiCustomNameColorDescription = "Color of the custom name display";
  constexpr const char* kConsoleStartupUiCustomNameFontDescription = "Font family name of the custom name display";
  constexpr const char* kConsoleStartupUiCustomNameFontSizeDescription = "Point size of the custom name display";
  constexpr const char* kConsoleStartupUiDebugAltClickDescription = "Enable ALT+Click debug command to switch armies";
  constexpr const char* kConsoleStartupUiDisableCursorFixingDescription =
    "Allows you to toggle the cursor fixing functionality that is used for the mouse-controlled camera "
    "spinning/scrolling";
  constexpr const char* kConsoleStartupUiDragSelect2DDescription = "Use a 2D (screen-space) drag-selection box";
  constexpr const char* kConsoleStartupUiDrawPathPreviewDescription = "Turns on/off the arrow line";
  constexpr const char* kConsoleStartupUIDumpControlsDescription =
    "Dumps information about all controls to current log target.";
  constexpr const char* kConsoleStartupUiExtractSnapToleranceDescription =
    "Sets the extraction unit 'snap-to' tolerance (in meters) for building.  Increase this to make it easier to "
    "auto-snap to extraction sites.";
  constexpr const char* kConsoleStartupUiFootprintMinThicknessDescription =
    "Mimimum render size for the footprint outline.";
  constexpr const char* kConsoleStartupUiForceLifbarsOnEnemyDescription = "force lifebars on for enemy units";
  constexpr const char* kConsoleStartupUIForceWeaponsToYellowDescription = "Force all minimap weapon fire to yellow";
  constexpr const char* kConsoleStartupUiFuelBarColorDescription = "The color of the secondary Fuel bar";
  constexpr const char* kConsoleStartupUiFuelEmptyBlinkRateDescription = "Blink timer scale for empty fuel";
  constexpr const char* kConsoleStartupUiFuelWarningColorDescription = "The color of the feul warning flash";
  constexpr const char* kConsoleStartupUiKeyboardPanAccelerateMultiplierDescription =
    "How much faster the camera pans when accelerated";
  constexpr const char* kConsoleStartupUiKeyboardPanSpeedDescription = "How fast arrow keys pans camera";
  constexpr const char* kConsoleStartupUiKeyboardRotateAccelerateMultiplierDescription =
    "How much faster the camera rotates when accelerated";
  constexpr const char* kConsoleStartupUiKeyboardRotateSpeedDescription = "How fast ins/del rotate camera";
  constexpr const char* kConsoleStartupUiLifeBarBadColorDescription =
    "The color of the lifebar when there is poor health";
  constexpr const char* kConsoleStartupUiLifeBarBadCutoffDescription =
    "The percent of health where the life bar changes from bad to medium";
  constexpr const char* kConsoleStartupUiLifeBarGoodColorDescription =
    "The color of the lifebar when there is good health";
  constexpr const char* kConsoleStartupUiLifeBarGoodCutoffDescription =
    "The percent of health where the life bar changes from medium to good";
  constexpr const char* kConsoleStartupUiLifebarHeightDescription = "height of health/fuel bar in ogrids";
  constexpr const char* kConsoleStartupUiLifebarLODDescription = "LOD Cutoff for health bars";
  constexpr const char* kConsoleStartupUiLifeBarMedColorDescription =
    "The color of the lifebar when there is medium health";
  constexpr const char* kConsoleStartupUiLifebarOffsetDescription = "Y Offset in ogrids of all lifebars";
  constexpr const char* kConsoleStartupUiLifebarWidthDescription = "width of health/fuel bar in ogrids";
  constexpr const char* kConsoleStartupUILuaDescription = "Run lua code in the appropriate UI lua state.";
  constexpr const char* kConsoleStartupUIMakeSelectionSetDescription =
    "Takes a name, and makes a named selection set from the current selection";
  constexpr const char* kConsoleStartupUiMaxExtractSnapPixelsDescription =
    "Allows us to put a pixel cap on the snap tolerance (in case we are zoomed in close.";
  constexpr const char* kConsoleStartupUiMaxTextLODDescription = "LOD level that timer text dissapears";
  constexpr const char* kConsoleStartupUiMaxWaypointSizeDescription = "Set the maximum pixel size of a waypoint";
  constexpr const char* kConsoleStartupUiMinExtractSnapPixelsDescription =
    "Allows us to put a pixel cap on the snap tolerance (in case we are zoomed out relatively far.";
  constexpr const char* kConsoleStartupUiMinWaypointSizeDescription = "Set the minimum pixel size of a waypoint";
  constexpr const char* kConsoleStartupUiNisRenderIconsDescription =
    "nis toggle for strat icons, also removes pause and diabled icons";
  constexpr const char* kConsoleStartupUiPathPreviewDescription = "Turns on/off the pathfinding preview line";
  constexpr const char* kConsoleStartupUiPathSmoothnessDescription = "How big to make curves when drawing path preview";
  constexpr const char* kConsoleStartupUiProgressBarColorDescription =
    "The color of the secondary Construction Progress bar";
  constexpr const char* kConsoleStartupUIQuitDescription =
    "Drives quit behavior of the game depending on the state of the UI";
  constexpr const char* kConsoleStartupUiRenderCustomNamesDescription = "toggle custom name display";
  constexpr const char* kConsoleStartupUiRenderIconsDescription = "toggle strategic icons on/off";
  constexpr const char* kConsoleStartupUiRenderSelectionSetNamesDescription = "toggle selection set names on/off";
  constexpr const char* kConsoleStartupUiRenderUnitBarsDescription = "render unit life/fuel bars?";
  constexpr const char* kConsoleStartupUIRenProectileTrailWidthDescription =
    "The half width, in pixels, of the projectile trail";
  // This convar's description text is inferred from the toggle's documented
  // behavior ("Gates the whole arc pass", ProjectileArcRenderer.h) and this
  // file's "toggle X on/off" phrasing; the original game carries no usable
  // string for it.
  constexpr const char* kConsoleStartupUIRenProjectileArcsDescription = "toggle projectile trails on/off";
  constexpr const char* kConsoleStartupUIRenProjectileArcsSampleIntervalDescription =
    "How often the position is updated for the projectile trail";
  constexpr const char* kConsoleStartupUIRenProjectileGlowDescription = "Toggle projectile icon glow";
  constexpr const char* kConsoleStartupUIRenProjectileGlowMaxDescription = "Maximum glow alpha on projecile icon";
  constexpr const char* kConsoleStartupUIRenProjectileGlowMinDescription = "Minimum glow alpha on projectile icon";
  constexpr const char* kConsoleStartupUIRenProjectileGlowPeriodDescription =
    "The period in which the projectile icon glow will pulse from min to max to min";
  constexpr const char* kConsoleStartupUIRenProjectileIconsDescription = "toggle projectile icons on/off";
  constexpr const char* kConsoleStartupUIRenProjectileTrailColorDescription = "ARGB value of the projectile trail";
  constexpr const char* kConsoleStartupUIRenResourcesDescription = "toggle resource icons on/off";
  constexpr const char* kConsoleStartupUIResourceLODCutoffDescription =
    "When to draw icons instead of resource deposit textures";
  constexpr const char* kConsoleStartupUIRotateLayoutDescription = "Cycles through all available layouts";
  constexpr const char* kConsoleStartupUIRotateSkinDescription = "Cycles through all available skins";
  constexpr const char* kConsoleStartupUiScreenEdgeScrollViewDescription =
    "Toggle if the mouse on the sides of the main window will scroll the view (fullscreen only)";
  constexpr const char* kConsoleStartupUISelectAnythingDescription = "Debug to allow UI to select anything";
  constexpr const char* kConsoleStartupUiSelectionSetNamesColorDescription = "Color of the selection set names";
  constexpr const char* kConsoleStartupUiSelectToleranceDescription =
    "Sets the unit click tolerance (in pixels) for selection.  Increase this to make units have a larger selection "
    "box.";
  constexpr const char* kConsoleStartupUISetSkinDescription = "Sets a new skin";
  constexpr const char* kConsoleStartupUiShieldBarColorDescription = "The color of the secondary Shield bar";
  constexpr const char* kConsoleStartupUIShowRenameDialogDescription = "Display the rename unit dialog during a game";
  constexpr const char* kConsoleStartupUiStrategicIconBlinkDurationDescription =
    "How long to blink icon when unit is damage";
  constexpr const char* kConsoleStartupUiStrategicIconBlinkRateDescription =
    "Blink timer scale for strategic icons on damage";
  constexpr const char* kConsoleStartupUIStrategicProjectileLODDescription =
    "At what LODMetric do we draw projectile pixels on strategic view";
  constexpr const char* kConsoleStartupUIToggleGamePanelsDescription =
    "Hide/show the UI panels in game, and expands the world view to fill the screen when panels are hidden.";
  constexpr const char* kConsoleStartupUiWaypointLineScaleDescription =
    "Scale applied to the calculated waypoint line size";
  constexpr const char* kConsoleStartupUiWindowedAlwaysShowsCursorDescription =
    "Always show cursor in windowed mode, regardless of show/hide";
  constexpr const char* kConsoleStartupWldClientDebugDumpDescription =
    "Dump out debug info about the network connections";
  constexpr const char* kConsoleStartupWLDDecreaseSimRateDescription = "Decrease the game speed.";
  constexpr const char* kConsoleStartupWLDIncreaseSimRateDescription = "Increase the game speed.";
  constexpr const char* kConsoleStartupWLDResetSimRateDescription = "Increase the game speed.";
  constexpr const char* kConsoleStartupWndDefaultCreateHeightDescription = "Minimum initial window height";
  constexpr const char* kConsoleStartupWndDefaultCreateWidthDescription = "Minimum initial window width";
  constexpr const char* kConsoleStartupWndMinCmdLineHeightDescription = "Minimum command line height";
  constexpr const char* kConsoleStartupWndMinCmdLineWidthDescription = "Minimum command line width";
  constexpr const char* kConsoleStartupWndMinDragHeightDescription = "Minimum drag-resize height";
  constexpr const char* kConsoleStartupWndMinDragWidthDescription = "Minimum drag-resize width";
  constexpr const char* kCreateUnitErrorSoundBank = "Interface";
  constexpr const char* kCreateUnitErrorSoundCue = "UI_Menu_Error_01";
  constexpr const char* kCreateUnitInvalidArmyFormat = "Army index (%d) is invalid -- it has to be below %d";
  constexpr const char* kCreateUnitWorldCameraName = "WorldCamera";
  constexpr int kLotsOfPropsDefaultCount = 100;
  constexpr const char* kNoSessionLocToken = "<LOC _No_session>";
  constexpr const char* kPlaceholderPropBlueprintPath = "/props/rplaceholder/rplaceholder_prop";
  constexpr const char* kRenameUnitInfoKey = "CustomName";
  constexpr const char* kRenameUnitNoCustomNameLocToken = "<LOC Engine0023>Unit has no custom name";
  constexpr const char* kRenameUnitPrintFormat = "Name of unit: %s";
  constexpr const char* kRenameUnitSelectionRequiredLocToken =
    "<LOC Engine0021>You must have a unit selected to name it.";
  constexpr const char* kRenameUnitSingleSelectionLocToken =
    "<LOC Engine0022>Naming a unit requires you only have one unit selected.";
  constexpr const char* kUIApplySelectionSetUsageText =
    "USAGE: UI_ApplySelectionSet [name] - apply a named selections et";
  constexpr const char* kUIMakeSelectionSetUsageText =
    "USAGE: UI_MakeSelectionSet [name] - create a named selection set based on the current selection";
  constexpr const char* kUIRenameSelectionRequiredLocToken = "<LOC Engine0024>You must have a unit selected to rename.";
  constexpr const char* kUIRenameSingleSelectionLocToken =
    "<LOC Engine0025>You may only name one unit at a time, please limit your selection to one unit.";
  [[nodiscard]]
  float ParseFloatToken(
    const fa::string* token
  ) noexcept
  {
    return static_cast<float>(std::atof(TokenDataOrEmpty(token)));
  }
  [[nodiscard]]
  int ParseIntToken(
    const fa::string* token
  ) noexcept
  {
    return std::atoi(TokenDataOrEmpty(token));
  }
  /**
   * One uniformly distributed index in `[0, extent)` drawn from the process
   * global Mersenne stream under `math_GlobalRandomMutex`.
   */
  [[nodiscard]] std::uint32_t RandomIndexBelowExtent(
    const std::uint32_t extent
  )
  {
    std::lock_guard<std::mutex> randomLock(math_GlobalRandomMutex);
    const std::uint64_t sample = math_GlobalRandomStream.twister.NextUInt32();
    return static_cast<std::uint32_t>((sample * static_cast<std::uint64_t>(extent)) >> 32);
  }
  /**
   * The session's terrain map header.
   */
  [[nodiscard]] const STIMap* ResolveSessionTerrainMap(
    const CWldSession* const session
  ) noexcept
  {
    return session->mWldMap->mTerrainRes->mMap;
  }
  /**
   * Walks the live entries of `selection` skipping tombstone nodes and stops at the first live `UserEntity` whose typed
   * `UserUnit` bridge advertises a `commandCapsMask` that intersects `requiredCapsMask`.
   */
  [[nodiscard]] bool SelectionHasUnitWithCommandCap(
    const moho::WeakSet<moho::UserEntity>& selection,
    const std::uint32_t requiredCapsMask
  )
  {
    for (moho::UserEntity* const entity : selection) {
      if (moho::UserUnit* const userUnit = entity->IsUserUnit(); userUnit != nullptr) {
        if ((GetUserUnitCommandCapsMask(userUnit) & requiredCapsMask) != 0u) {
          return true;
        }
      }
    }
    return false;
  }
  [[nodiscard]]
  bool TokenEq(
    const fa::string* token,
    const std::string_view text
  ) noexcept
  {
    return token != nullptr && token->view() == text;
  }
} // namespace

/**
 * Joins command tokens from index 1 into one Lua chunk, echoes it to console,
 * and executes it in the user Lua state.
 */
void moho::CON_LUA(
  const fa::vector<fa::string>& args
)
{
  if (args.size() < 2u) {
    return;
  }

  const fa::string scriptText = JoinConCommandTokens(args, 1u);
  CON_Printf("%s", scriptText.c_str());
  (void)SCR_LuaDoString(scriptText.c_str(), USER_GetLuaState());
}

/**
 * Parses `cam_SetLOD <cameraName> <lodScale>` and applies the parsed LOD
 * scale to the named camera view lane.
 */
void moho::CAM_SetLOD(
  const fa::vector<fa::string>& args
)
{
  if (args.size() < 3u) {
    return;
  }

  const fa::string* const cameraName = ConCommandArg(args, 1u);
  const fa::string* const lodScaleToken = ConCommandArg(args, 2u);
  if (cameraName == nullptr || lodScaleToken == nullptr) {
    return;
  }

  RCamManager* const manager = CAM_GetManager();
  CameraImpl* const camera = (manager != nullptr) ? manager->GetCamera(cameraName->c_str()) : nullptr;
  if (camera == nullptr) {
    return;
  }

  GeomCamera3& cameraView = const_cast<GeomCamera3&>(camera->CameraGetView());
  cameraView.SetLODScale(ParseFloatToken(lodScaleToken));
}

/**
 * Logs active world-camera target position, heading/far-pitch orientation,
 * and target zoom.
 */
void moho::CON_DumpCamera(
  const fa::vector<fa::string>& args
)
{
  (void)args;

  RCamManager* const cameraManager = CAM_GetManager();
  CameraImpl* const camera = cameraManager != nullptr ? cameraManager->GetCamera("WorldCamera") : nullptr;
  if (camera == nullptr) {
    return;
  }

  scfa::Logf("Camera:");

  const fa::string targetPositionText = moho::ToString(camera->mTargetLocation);
  scfa::Logf("  TargetPos: %s", targetPositionText.c_str());
  scfa::Logf("  Orientation: %f, %f, 0.0", camera->mHeading, camera->mFarPitch);
  scfa::Logf("  Zoom: %f", camera->mTargetZoom);
}

/**
 * Imports `uiutil.lua` and invokes `SetCurrentSkin(name)` when a second
 * command token is present.
 */
void moho::CON_UI_SetSkin(
  const fa::vector<fa::string>& args
)
{
  CUIManager* const uiManager = static_cast<CUIManager*>(UI_GetManager());
  LuaPlus::LuaState* const state = uiManager != nullptr ? uiManager->mLuaState : nullptr;
  if (state == nullptr) {
    return;
  }

  if (args.size() < 2u) {
    return;
  }

  LuaPlus::LuaObject uiUtilModule = SCR_Import(state, "/lua/ui/uiutil.lua");
  LuaPlus::LuaObject setCurrentSkinObject = uiUtilModule["SetCurrentSkin"];
  LuaPlus::LuaFunction<void> setCurrentSkin(setCurrentSkinObject);

  const fa::string* const skinToken = ConCommandArg(args, 1);
  setCurrentSkin(skinToken != nullptr ? skinToken->c_str() : "");
}

/**
 * Imports `uiutil.lua` and invokes `RotateSkin(direction)` where `direction`
 * defaults to `"+"` when no argument token is provided.
 */
void moho::UI_RotateSkin(
  const fa::vector<fa::string>& args
)
{
  CUIManager* const uiManager = static_cast<CUIManager*>(UI_GetManager());
  LuaPlus::LuaState* const state = uiManager != nullptr ? uiManager->mLuaState : nullptr;
  if (state == nullptr) {
    return;
  }

  LuaPlus::LuaObject uiUtilModule = SCR_Import(state, "/lua/ui/uiutil.lua");
  LuaPlus::LuaObject rotateSkinObject = uiUtilModule["RotateSkin"];
  LuaPlus::LuaFunction<void> rotateSkin(rotateSkinObject);

  fa::string direction("+");
  if (const fa::string* const argDirection = ConCommandArg(args, 1); argDirection != nullptr) {
    direction.assign_owned(argDirection->c_str());
  }

  rotateSkin(direction.c_str());
}

/**
 * Imports `uiutil.lua` and invokes `RotateLayout(direction)` where
 * `direction` defaults to `"+"` when no argument token is provided.
 */
void moho::UI_RotateLayout(
  const fa::vector<fa::string>& args
)
{
  CUIManager* const uiManager = static_cast<CUIManager*>(UI_GetManager());
  LuaPlus::LuaState* const state = uiManager != nullptr ? uiManager->mLuaState : nullptr;
  if (state == nullptr) {
    return;
  }

  LuaPlus::LuaObject uiUtilModule = SCR_Import(state, "/lua/ui/uiutil.lua");
  LuaPlus::LuaObject rotateLayoutObject = uiUtilModule["RotateLayout"];
  LuaPlus::LuaFunction<void> rotateLayout(rotateLayoutObject);

  fa::string direction("+");
  if (const fa::string* const argDirection = ConCommandArg(args, 1); argDirection != nullptr) {
    direction.assign_owned(argDirection->c_str());
  }

  rotateLayout(direction.c_str());
}

/**
 * Imports `gamemain.lua` and invokes `HideGameUI()` with no arguments.
 */
void moho::CON_UI_ToggleGamePanels(
  const fa::vector<fa::string>& args
)
{
  (void)args;

  CUIManager* const uiManager = static_cast<CUIManager*>(UI_GetManager());
  LuaPlus::LuaState* const state = uiManager != nullptr ? uiManager->mLuaState : nullptr;
  if (state == nullptr) {
    return;
  }

  LuaPlus::LuaObject gameMainModule = SCR_Import(state, "/lua/ui/game/gamemain.lua");
  LuaPlus::LuaObject hideGameUiObject = gameMainModule["HideGameUI"];
  LuaPlus::LuaFunction<void> hideGameUi(hideGameUiObject);
  hideGameUi();
}

/**
 * Validates one selection-set name argument and calls
 * `/lua/ui/game/selection.lua:AddCurrentSelectionSet(name)`.
 */
void moho::UI_MakeSelectionSet(
  const fa::vector<fa::string>& args
)
{
  if (WLD_GetActiveSession() == nullptr) {
    const fa::string noSessionText = Loc(USER_GetLuaState(), kNoSessionLocToken);
    CON_Printf("%s", noSessionText.c_str());
    return;
  }

  if (args.size() < 2u) {
    CON_Printf("%s", kUIMakeSelectionSetUsageText);
    return;
  }

  CUIManager* const uiManager = static_cast<CUIManager*>(UI_GetManager());
  LuaPlus::LuaState* const state = uiManager != nullptr ? uiManager->mLuaState : nullptr;
  if (state == nullptr) {
    return;
  }

  LuaPlus::LuaObject selectionModule = SCR_Import(state, "/lua/ui/game/selection.lua");
  LuaPlus::LuaObject addCurrentSelectionSet = selectionModule["AddCurrentSelectionSet"];
  LuaPlus::LuaFunction<void> addCurrentSelectionSetFn(addCurrentSelectionSet);

  const fa::string* const setName = ConCommandArg(args, 1);
  addCurrentSelectionSetFn(setName != nullptr ? setName->c_str() : "");
}

/**
 * Validates one selection-set name argument and calls
 * `/lua/ui/game/selection.lua:ApplySelectionSet(name)`.
 */
void moho::UI_ApplySelectionSet(
  const fa::vector<fa::string>& args
)
{
  if (WLD_GetActiveSession() == nullptr) {
    const fa::string noSessionText = Loc(USER_GetLuaState(), kNoSessionLocToken);
    CON_Printf("%s", noSessionText.c_str());
    return;
  }

  if (args.size() < 2u) {
    CON_Printf("%s", kUIApplySelectionSetUsageText);
    return;
  }

  CUIManager* const uiManager = static_cast<CUIManager*>(UI_GetManager());
  LuaPlus::LuaState* const state = uiManager != nullptr ? uiManager->mLuaState : nullptr;
  if (state == nullptr) {
    return;
  }

  LuaPlus::LuaObject selectionModule = SCR_Import(state, "/lua/ui/game/selection.lua");
  LuaPlus::LuaObject applySelectionSet = selectionModule["ApplySelectionSet"];
  LuaPlus::LuaFunction<void> applySelectionSetFn(applySelectionSet);

  fa::string selectionSetName;
  if (const fa::string* const setName = ConCommandArg(args, 1); setName != nullptr) {
    selectionSetName.assign_owned(setName->c_str());
  }
  applySelectionSetFn(selectionSetName.c_str());
}

/**
 * Console debug command that issues one fixed unit command (Stop/Pause/Dive/SiloBuildTactical/SiloBuildNuke) against
 * the active session's current selection.
 */
void moho::CON_IssueCommand(
  const fa::vector<fa::string>& args
)
{
  CWldSession* const session = WLD_GetActiveSession();
  if (session == nullptr) {
    const fa::string noSessionText = Loc(USER_GetLuaState(), kNoSessionLocToken);
    CON_Printf("%s", noSessionText.c_str());
    return;
  }

  if (args.size() < 2u) {
    return;
  }

  const fa::string* const subCommand = ConCommandArg(args, 1);
  const char* const subCommandText = subCommand != nullptr ? subCommand->c_str() : "";

  if (_stricmp(subCommandText, "Stop") == 0) {
    SSTICommandIssueData commandIssueData(EUnitCommandType::UNITCOMMAND_Stop);
    ISSUE_Command(session->mSelection, commandIssueData, true);
    session->SetSelection(session->mSelection);
    return;
  }
  if (_stricmp(subCommandText, "Pause") == 0) {
    SSTICommandIssueData commandIssueData(EUnitCommandType::UNITCOMMAND_Pause);
    ISSUE_Command(session->mSelection, commandIssueData, true);
    session->SetSelection(session->mSelection);
    return;
  }
  if (_stricmp(subCommandText, "Dive") == 0) {
    SSTICommandIssueData commandIssueData(EUnitCommandType::UNITCOMMAND_Dive);
    ISSUE_Command(session->mSelection, commandIssueData, true);
    return;
  }
  if (_stricmp(subCommandText, "SiloBuildTactical") == 0) {
    SSTICommandIssueData commandIssueData(EUnitCommandType::UNITCOMMAND_BuildSiloTactical);
    ISSUE_Command(session->mSelection, commandIssueData, false);
    return;
  }
  if (_stricmp(subCommandText, "SiloBuildNuke") == 0) {
    SSTICommandIssueData commandIssueData(EUnitCommandType::UNITCOMMAND_BuildSiloNuke);
    ISSUE_Command(session->mSelection, commandIssueData, false);
    return;
  }
}

/**
 * Imports `multihead.lua` and invokes `CreateSecondView()`.
 */
void moho::CON_UI_CreateHead1Map(
  const fa::vector<fa::string>& args
)
{
  (void)args;

  CUIManager* const uiManager = static_cast<CUIManager*>(UI_GetManager());
  LuaPlus::LuaState* const state = uiManager != nullptr ? uiManager->mLuaState : nullptr;
  if (state == nullptr) {
    return;
  }

  LuaPlus::LuaObject multiHeadModule = SCR_Import(state, "/lua/ui/game/multihead.lua");
  LuaPlus::LuaObject createSecondViewObject = multiHeadModule["CreateSecondView"];
  LuaPlus::LuaFunction<void> createSecondView(createSecondViewObject);
  createSecondView();
}

/**
 * Shows the escape dialog through UI main callback lane.
 */
void moho::UI_Quit(
  const fa::vector<fa::string>& args
)
{
  (void)args;
  (void)ShowEscapeDialog(false);
}

/**
 * Resolves each camera-name token from argument index 1 onward and resets
 * each camera that exists in the current camera manager.
 */
void moho::UI_ResetView(
  const fa::vector<fa::string>& args
)
{
  if (args.size() <= 1u) {
    return;
  }

  RCamManager* const cameraManager = CAM_GetManager();
  if (cameraManager == nullptr) {
    return;
  }

  for (std::size_t index = 1u; index < args.size(); ++index) {
    const fa::string* const cameraName = ConCommandArg(args, index);
    if (cameraName == nullptr) {
      continue;
    }

    CameraImpl* const camera = cameraManager->GetCamera(cameraName->c_str());
    if (camera != nullptr) {
      camera->CameraReset();
    }
  }
}

/**
 * Parses one focus-army index argument and requests focus update on active
 * world session; otherwise prints syntax/no-session feedback.
 */
void moho::SetFocusArmy(
  const fa::vector<fa::string>& args
)
{
  if (args.size() == 2u) {
    CWldSession* const session = WLD_GetActiveSession();
    if (session != nullptr) {
      session->RequestFocusArmy(ParseIntToken(ConCommandArg(args, 1)));
      return;
    }

    const fa::string noSessionText = Loc(USER_GetLuaState(), kNoSessionLocToken);
    CON_Printf("%s", noSessionText.c_str());
    return;
  }

  const fa::string* const commandNameToken = ConCommandArg(args, 0);
  const char* const commandName = commandNameToken != nullptr ? commandNameToken->c_str() : "SetFocusArmy";
  CON_Printf("usage: %s <zero based army index or -1>", commandName);
}

/**
 * Joins command tokens from index 1 and executes the Lua text in the active
 * UI manager state.
 */
void moho::UI_Lua(
  const fa::vector<fa::string>& args
)
{
  if (args.size() < 2u) {
    return;
  }

  const fa::string scriptText = JoinConCommandTokens(args, 1u);
  CUIManager* const uiManager = static_cast<CUIManager*>(UI_GetManager());
  if (uiManager != nullptr && uiManager->mLuaState != nullptr) {
    (void)SCR_LuaDoString(scriptText.c_str(), uiManager->mLuaState);
  }
}

/**
 * Validates world-session selection constraints, prints localized console feedback for invalid selection states, and
 * opens rename dialog for one selected user-unit.
 */
void moho::UI_ShowRenameDialog()
{
  CWldSession* const session = WLD_GetActiveSession();
  if (session == nullptr) {
    PrintLocalizedConsoleLine(kNoSessionLocToken);
    return;
  }

  if (session->mSelection.Empty()) {
    PrintLocalizedConsoleLine(kUIRenameSelectionRequiredLocToken);
    return;
  }

  if (session->mSelection.Size() > 1u) {
    PrintLocalizedConsoleLine(kUIRenameSingleSelectionLocToken);
    return;
  }

  fa::vector<UserUnit*> selectedUnits;
  session->GetSelectionUnits(selectedUnits);

  UserUnit* const selectedUnit = selectedUnits.size() != 0u ? selectedUnits[0] : nullptr;
  if (selectedUnit == nullptr) {
    PrintLocalizedConsoleLine(kUIRenameSelectionRequiredLocToken);
    return;
  }

  // `GetCustomName` hands back the address of the unit's `fa::string` storage;
  // taking it as a `char*` directly would push the string object's own bytes
  // into Lua.
  ShowRenameDialogLua(CustomNameStorage(selectedUnit).c_str());
}

/**
 * Walks each root UI frame and logs every control via depth-first traversal.
 */
void moho::UI_DumpControls(
  const fa::vector<fa::string>& args
)
{
  (void)args;

  CUIManager* const uiManager = static_cast<CUIManager*>(UI_GetManager());
  if (uiManager == nullptr) {
    return;
  }

  const std::size_t frameCount = uiManager->mFrames.Size();
  for (std::size_t frameIndex = 0u; frameIndex < frameCount; ++frameIndex) {
    CMauiControl* const frameRoot = uiManager->mFrames[frameIndex].get();
    if (frameRoot == nullptr) {
      continue;
    }

    for (CMauiControl* control = frameRoot; control != nullptr; control = control->DepthFirstSuccessor(frameRoot)) {
      control->Dump();
    }
  }
}

/**
 * Lazily creates the log window when needed and toggles its visible state.
 */
void moho::WIN_ToggleLogDialog()
{
  WWinLogWindow* dialog = sLogWindowTarget.dialog;
  if (dialog == nullptr) {
    WINX_PrecreateLogWindow();
    dialog = sLogWindowTarget.dialog;
  }

  dialog->Show(!dialog->IsShown());
}

/**
 * Parses one boolean visibility token (`"true"` => show, otherwise hide),
 * ensures the log-window runtime exists, and forwards the visibility toggle.
 */
void moho::WIN_ShowLogDialog(
  const fa::vector<fa::string>& args
)
{
  if (args.size() < 2u) {
    return;
  }

  const fa::string* const showToken = ConCommandArg(args, 1u);
  if (showToken == nullptr) {
    return;
  }

  const bool showDialog = std::strcmp(showToken->c_str(), "true") == 0;

  WWinLogWindow* dialog = sLogWindowTarget.dialog;
  if (dialog == nullptr) {
    WINX_PrecreateLogWindow();
    dialog = sLogWindowTarget.dialog;
  }

  dialog->Show(showDialog);
}

/**
 * Reads UTF-8 clipboard text and executes it as Lua in active world-session
 * state (or user Lua state when no active session exists).
 */
void moho::CON_ExecutePasteBuffer()
{
  const fa::string clipboardText = WIN_GetClipboardText();

  LuaPlus::LuaState* state = USER_GetLuaState();
  if (CWldSession* const session = WLD_GetActiveSession(); session != nullptr) {
    state = session->mState;
  }

  (void)SCR_LuaDoString(clipboardText.c_str(), state);
}

/**
 * Opens Lua create-unit dialog at current cursor screen coordinates, or prints
 * localized no-session text when no world session is active.
 */
void moho::CON_PopupCreateUnitMenu(
  const fa::vector<fa::string>& args
)
{
  (void)args;

  CWldSession* const session = WLD_GetActiveSession();
  if (session == nullptr) {
    const fa::string noSessionText = Loc(USER_GetLuaState(), kNoSessionLocToken);
    CON_Printf("%s", noSessionText.c_str());
    return;
  }

  LuaPlus::LuaState* const state = session->mState;
  LuaPlus::LuaObject moduleObject = SCR_Import(state, "/lua/ui/dialogs/createunit.lua");
  if (!moduleObject.IsTable()) {
    LuaPlus::LuaState::Error(state, "could not load the \"/lua/ui/dialogs/createunit.lua\" module");
  }

  LuaPlus::LuaObject createDialogObject = moduleObject["CreateDialog"];
  LuaPlus::LuaFunction<> createDialogFunction(createDialogObject);
  createDialogFunction(session->mCursorInfo.mMouseScreenPos.x, session->mCursorInfo.mMouseScreenPos.y);
}

/**
 * Resolves one prop blueprint id from command arguments (fallbacks to placeholder path), lowercases it, and dispatches
 * prop creation at active world-session cursor position.
 */
void moho::CON_CreateProp(
  const fa::vector<fa::string>& args
)
{
  CWldSession* const session = WLD_GetActiveSession();
  if (session == nullptr) {
    const fa::string noSessionText = Loc(USER_GetLuaState(), kNoSessionLocToken);
    CON_Printf("%s", noSessionText.c_str());
    return;
  }

  const fa::string* const blueprintToken = ConCommandArg(args, 1u);

  const char* const blueprintPath =
    blueprintToken != nullptr ? blueprintToken->c_str() : "/props/rplaceholder/rplaceholder_prop";

  std::string normalizedBlueprintPath = blueprintPath != nullptr ? blueprintPath : "";
  for (char& character : normalizedBlueprintPath) {
    character = static_cast<char>(std::tolower(static_cast<unsigned char>(character)));
  }

  WLD_GetDriver()->CreateProp(normalizedBlueprintPath.c_str(), session->mCursorInfo.mMouseWorldPos);
}

/** `CreateUnit <blueprintId> [armyIndex] [screenX screenY]`. */
void moho::CON_CreateUnit(
  const fa::vector<fa::string>& args
)
{
  CWldSession* const session = WLD_GetActiveSession();
  if (session == nullptr) {
    PrintLocalizedConsoleLine(kNoSessionLocToken);
    return;
  }

  const std::size_t tokenCount = args.size();
  if (tokenCount < 2u) {
    return;
  }

  SCoordsVec2 spawnPos{session->mCursorInfo.mMouseWorldPos.x, session->mCursorInfo.mMouseWorldPos.z};

  // `ConCommandArg` is bounds-checked and yields an absent token there, which
  // `ParseIntToken` turns into 0 - the same value the out-of-bounds read
  // produced for every well-formed argument vector.
  if (tokenCount >= 4u) {
    const moho::math::Vector2f screenPoint{
      static_cast<float>(ParseIntToken(ConCommandArg(args, 3u))),
      static_cast<float>(ParseIntToken(ConCommandArg(args, 4u)))
    };

    if (cmp_LastMouseScreenPos(screenPoint) != 0) {
      CameraImpl* const worldCamera = CAM_GetCamera(kCreateUnitWorldCameraName);
      const moho::math::Vector3f surfacePoint = worldCamera->CameraScreenToSurface(screenPoint);
      spawnPos.x = surfacePoint.x;
      spawnPos.z = surfacePoint.z;
      lastMouseScreenPos = screenPoint;
    }
  }

  int armyIndex = 0;
  if (tokenCount >= 3u) {
    armyIndex = ParseIntToken(ConCommandArg(args, 2u));

    const std::size_t armyCount = session->userArmies.size();
    if (static_cast<std::size_t>(armyIndex) >= armyCount) {
      CON_Printf(kCreateUnitInvalidArmyFormat, armyIndex, static_cast<int>(armyCount));
      return;
    }
  } else {
    armyIndex = session->FocusArmy;
    if (armyIndex < 0) {
      return;
    }
  }

  UserArmy* const spawnArmy = session->userArmies[static_cast<std::size_t>(armyIndex)];
  if (spawnArmy == nullptr) {
    return;
  }

  fa::string requestedBlueprint;
  requestedBlueprint.assign_owned(TokenDataOrEmpty(ConCommandArg(args, 1u)));

  RResId requestedBlueprintId{};
  (void)scfa::STR_CopyFilename(&requestedBlueprintId.name, &requestedBlueprint);

  RUnitBlueprint* const blueprint = session->mRules->GetUnitBlueprint(requestedBlueprintId);
  requestedBlueprintId.name.clear();

  if (blueprint == nullptr) {
    USER_GetSound()->Play(fa::string(kCreateUnitErrorSoundCue), fa::string(kCreateUnitErrorSoundBank));
    return;
  }

  const moho::math::Vector3f snappedPos =
    COORDS_GridSnap(ResolveSessionTerrainMap(session), spawnPos, blueprint->mFootprint, LAYER_None);
  const SCoordsVec2 gridSnappedPos{snappedPos.x, snappedPos.z};

  RResId spawnBlueprintId{};
  (void)scfa::STR_CopyFilename(&spawnBlueprintId.name, &blueprint->mBlueprintId);

  WLD_GetDriver()->CreateUnit(
    static_cast<std::uint32_t>(spawnArmy->mArmyIndex), spawnBlueprintId, gridSnappedPos, 0.0f
  );

  spawnBlueprintId.name.clear();
}

/**
 * `LotsOfProps [propBlueprint] [count]`. Scatters `count` (default 100) copies of one lowercased prop blueprint path
 * across uniformly random height-field cells.
 */
void moho::CON_LotsOfProps(
  const fa::vector<fa::string>& args
)
{
  CWldSession* const session = WLD_GetActiveSession();
  if (session == nullptr) {
    PrintLocalizedConsoleLine(kNoSessionLocToken);
    return;
  }

  fa::string propBlueprintPath;
  if (args.size() >= 2u) {
    propBlueprintPath.assign_owned(TokenDataOrEmpty(ConCommandArg(args, 1u)));

    char* const pathBegin = propBlueprintPath.raw_data_mut_unsafe();
    (void)CopyLowercasedRange(pathBegin, pathBegin, pathBegin + propBlueprintPath.size());
  } else {
    propBlueprintPath.assign_owned(kPlaceholderPropBlueprintPath);
  }

  int propCount = kLotsOfPropsDefaultCount;
  if (args.size() >= 3u) {
    propCount = ParseIntToken(ConCommandArg(args, 2u));
  }

  const STIMap* const terrainMap = ResolveSessionTerrainMap(session);
  const CHeightField* const heightField = terrainMap->mHeightField.get();

  for (int spawnIndex = 0; spawnIndex < propCount; ++spawnIndex) {
    // Both cell indices are truncated to 16 bits before they become world
    // coordinates.
    const auto cellX =
      static_cast<std::int16_t>(RandomIndexBelowExtent(static_cast<std::uint32_t>(heightField->width - 1)));
    const auto cellZ =
      static_cast<std::int16_t>(RandomIndexBelowExtent(static_cast<std::uint32_t>(heightField->height - 1)));

    const float worldX = static_cast<float>(cellX) + 0.5f;
    const float worldZ = static_cast<float>(cellZ) + 0.5f;

    float worldY = heightField->GetElevation(worldX, worldZ);
    if (terrainMap->mWaterEnabled != 0u && terrainMap->mWaterElevation > worldY) {
      worldY = terrainMap->mWaterElevation;
    }

    WLD_GetDriver()->CreateProp(propBlueprintPath.c_str(), moho::math::Vector3f{worldX, worldY, worldZ});
  }
}

/**
 * Issues one `UNITCOMMAND_KillSelf` against the active session's selection with the queue-clear flag set, so the
 * selected units die through their normal death sequence.
 */
void moho::CON_KillSelectedUnits(
  const fa::vector<fa::string>& args
)
{
  (void)args;

  CWldSession* const session = WLD_GetActiveSession();
  if (session == nullptr) {
    PrintLocalizedConsoleLine(kNoSessionLocToken);
    return;
  }

  SSTICommandIssueData commandIssueData(EUnitCommandType::UNITCOMMAND_KillSelf);
  ISSUE_Command(session->mSelection, commandIssueData, true);
}

/**
 * Issues one `UNITCOMMAND_DestroySelf` against the active session's selection with the queue-clear flag set, removing
 * the selected units outright rather than killing them.
 */
void moho::CON_DestroySelectedUnits(
  const fa::vector<fa::string>& args
)
{
  (void)args;

  CWldSession* const session = WLD_GetActiveSession();
  if (session == nullptr) {
    PrintLocalizedConsoleLine(kNoSessionLocToken);
    return;
  }

  SSTICommandIssueData commandIssueData(EUnitCommandType::UNITCOMMAND_DestroySelf);
  ISSUE_Command(session->mSelection, commandIssueData, true);
}

/**
 * Builds one `CreateUnitAtMouse(...)` Lua line per selected user-unit, positioned/oriented relative to the selection
 * centroid, and copies the whole script to the Windows clipboard.
 */
void moho::CON_CopySelectedUnitsToClipboard(
  const fa::vector<fa::string>& args
)
{
  (void)args;

  CWldSession* const session = WLD_GetActiveSession();
  if (session == nullptr) {
    return;
  }

  WeakSet<UserEntity>& selection = session->mSelection;
  if (FirstLiveSelectedEntity(selection) == nullptr) {
    return;
  }

  // First pass: sum ground-plane position (X/Z) across every live selected
  // entity to find the selection's centroid.
  float sumX = 0.0f;
  float sumZ = 0.0f;
  for (UserEntity* const entity : selection) {
    sumX += entity->mVariableData.mCurTransform.pos_.x;
    sumZ += entity->mVariableData.mCurTransform.pos_.z;
  }

  const double inverseSelectionSize = 1.0 / static_cast<double>(static_cast<unsigned int>(selection.Size()));
  const float centroidX = static_cast<float>(sumX * inverseSelectionSize);
  const float centroidZ = static_cast<float>(sumZ * inverseSelectionSize);

  // Second pass: for every selected user-unit, append one
  // `CreateUnitAtMouse` line encoding its position/yaw relative to the
  // centroid, its blueprint id, and its owning army index.
  fa::string commandScript;
  {
    for (UserEntity* const entity : selection) {
      {
        if (UserUnit* const unit = entity->IsUserUnit(); unit != nullptr) {
          const VTransform& transform = unit->mVariableData.mCurTransform;
          const float relX = transform.pos_.x - centroidX;
          const float relZ = transform.pos_.z - centroidZ;

          // Standard yaw-from-quaternion extraction (Y-up ground plane):
          // atan2(2*(w*y + x*z), 1 - 2*(x^2 + y^2)).
          const float sinYaw =
            2.0f * (transform.orient_.w * transform.orient_.y + transform.orient_.z * transform.orient_.x);
          const float cosYaw =
            1.0f - 2.0f * (transform.orient_.y * transform.orient_.y + transform.orient_.x * transform.orient_.x);
          const float yaw = std::atan2(sinYaw, cosYaw);

          const UserArmy* const army = unit->mArmy;
          const RUnitBlueprint* const blueprint = unit->GetBlueprint();

          const fa::string commandLine = scfa::STR_Printf(
            "   CreateUnitAtMouse('%s', %d, %7.2f, %7.2f, %8.5f)\n",
            blueprint->mBlueprintId.c_str(),
            army->mArmyIndex,
            relX,
            relZ,
            yaw
          );
          commandScript += commandLine;
        }
      }
    }
  }

  const std::wstring wideCommandScript = scfa::STR_Utf8ToWide(commandScript.c_str());
  (void)WIN_CopyToClipboard(wideCommandScript.c_str());
}

/**
 * `ProcessInfoPair <key> <value>`. Publishes the pair through `ISTIDriver::ProcessInfoPair` once per selected unit, but
 * only for units owned by the session's focus army.
 */
void moho::CON_ProcessInfoPair(
  const fa::vector<fa::string>& args
)
{
  CWldSession* const session = WLD_GetActiveSession();
  if (session == nullptr) {
    PrintLocalizedConsoleLine(kNoSessionLocToken);
    return;
  }

  if (args.size() < 3u) {
    return;
  }

  const UserArmy* const focusArmy = session->GetFocusArmy();

  fa::vector<UserUnit*> selectedUnits;
  session->GetSelectionUnits(selectedUnits);

  const char* const infoKey = TokenDataOrEmpty(ConCommandArg(args, 1u));
  const char* const infoValue = TokenDataOrEmpty(ConCommandArg(args, 2u));

  for (UserUnit* const selectedUnit : selectedUnits) {
    UserEntity* const entityView = selectedUnit;
    if (entityView == nullptr || entityView->mArmy != focusArmy) {
      continue;
    }

    WLD_GetDriver()->ProcessInfoPair(entityView->mParams.mEntityId, infoKey, infoValue);
  }
}

/**
 * `UI_TrackUnit <camera> [camera ...]`. For each named runtime camera this toggles selection tracking: the camera drops
 * its target when the selection is empty or when its current target already is the first selected entity.
 */
void moho::UI_TrackUnit(
  const fa::vector<fa::string>& args
)
{
  CWldSession* const session = WLD_GetActiveSession();
  if (session == nullptr) {
    PrintLocalizedConsoleLine(kNoSessionLocToken);
    return;
  }

  const std::size_t tokenCount = args.size();
  if (tokenCount <= 1u) {
    return;
  }

  WeakSet<UserEntity>& selection = session->mSelection;

  for (std::size_t tokenIndex = 1u; tokenIndex < tokenCount; ++tokenIndex) {
    CameraImpl* const camera = CAM_GetManager()->GetCamera(TokenDataOrEmpty(ConCommandArg(args, tokenIndex)));
    if (camera == nullptr) {
      continue;
    }

    UserEntity* const firstSelected = FirstLiveSelectedEntity(selection);
    if (firstSelected == nullptr) {
      camera->TargetNothing();
      continue;
    }

    if (firstSelected == camera->GetTargetEntity()) {
      camera->TargetNothing();
      continue;
    }

    camera->TargetEntities(selection, true, camera->CameraGetTargetZoom(), 0.0f);
  }
}

/**
 * `RenameUnit [name words ...]`. With no name tokens it prints the single selected unit's custom name (or the localized
 * "no custom name" line); otherwise it joins every remaining token with single spaces.
 */
void moho::RenameUnit(
  const fa::vector<fa::string>& args
)
{
  CWldSession* const session = WLD_GetActiveSession();
  if (session == nullptr) {
    PrintLocalizedConsoleLine(kNoSessionLocToken);
    return;
  }

  WeakSet<UserEntity>& selection = session->mSelection;
  UserEntity* const selectedEntity = FirstLiveSelectedEntity(selection);
  if (selectedEntity == nullptr) {
    PrintLocalizedConsoleLine(kRenameUnitSelectionRequiredLocToken);
    return;
  }

  if (selection.Size() > 1) {
    PrintLocalizedConsoleLine(kRenameUnitSingleSelectionLocToken);
    return;
  }

  UserUnit* const selectedUnit = selectedEntity->IsUserUnit();
  if (selectedUnit == nullptr) {
    PrintLocalizedConsoleLine(kRenameUnitSelectionRequiredLocToken);
    return;
  }

  if (args.size() == 1u) {
    const fa::string& currentName = CustomNameStorage(selectedUnit);
    if (currentName.empty()) {
      PrintLocalizedConsoleLine(kRenameUnitNoCustomNameLocToken);
      return;
    }

    CON_Printf(kRenameUnitPrintFormat, currentName.c_str());
    return;
  }

  const fa::string joinedName = JoinConCommandTokens(args, 1u);
  const fa::string customName = scfa::STR_TrimWhitespace(joinedName.c_str());

  UserEntity* const entityView = selectedUnit;
  WLD_GetDriver()->ProcessInfoPair(entityView->mParams.mEntityId, kRenameUnitInfoKey, customName.c_str());
}

/**
 * Console handler for the `StartCommandMode` command. When no world session is active, prints the localized "<LOC
 * _No_session>" feedback.
 */
void moho::CON_StartCommandMode(
  const fa::vector<fa::string>& args
)
{
  CWldSession* const session = WLD_GetActiveSession();
  if (session == nullptr) {
    PrintLocalizedConsoleLine(kNoSessionLocToken);
    return;
  }

  if (args.size() < 3u) {
    return;
  }

  // `StartCommandMode order RULEUCC_Move` reaches here as three tokens: the
  // command name, the mode, and the mode's payload tag. They are not the same
  // token: the mode selects the UI command-mode family ("order", "build",
  // "ping"), while the name is what `SetLexical` resolves into an
  // `ERuleBPUnitCommandCaps` bit below. Feeding the mode token to `SetLexical`
  // leaves the caps mask at zero, the selection scan then matches nothing and
  // the command mode never starts -- which is every order hotkey silently doing
  // nothing.
  const fa::string* const modeToken = ConCommandArg(args, 1u);
  const fa::string* const nameToken = ConCommandArg(args, 2u);
  if (modeToken == nullptr || nameToken == nullptr) {
    return;
  }

  // Build the requested command-mode data: mode = arg1, payload = { name = arg2 }.
  UICommandModeData requested;
  requested.mMode = modeToken->c_str();
  requested.mPayload.AssignNewTable(session->mState, 0, 0u);
  requested.mPayload.SetString("name", nameToken->c_str());

  // Read the active command mode through the UI Lua state.
  UICommandModeData active;
  UI_GetCommandMode(active);

  // When the requested mode matches both the active mode string and its `name`
  // payload field (case-insensitive), the command toggles the mode off.
  bool modesMatch = false;
  if (_stricmp(requested.mMode.c_str(), active.mMode.c_str()) == 0) {
    const char* const requestedName = requested.mPayload["name"].GetString();
    const char* const activeName = active.mPayload["name"].GetString();
    if (requestedName != nullptr && activeName != nullptr && _stricmp(requestedName, activeName) == 0) {
      modesMatch = true;
    }
  }

  if (modesMatch) {
    UI_EndCommandMode();
    return;
  }

  // Translate the requested mode name into an `ERuleBPUnitCommandCaps` bit
  // through the reflection lexical setter, then scan the selection for a live
  // user-unit that advertises that capability.
  ERuleBPUnitCommandCaps requestedCaps = static_cast<ERuleBPUnitCommandCaps>(0);
  scfa::RRef capsRef{};
  capsRef = scfa::MakeRRef<moho::ERuleBPUnitCommandCaps>(&requestedCaps);
  (void)capsRef.mType->SetLexical(capsRef, requested.mPayload["name"].GetString());

  if (SelectionHasUnitWithCommandCap(session->mSelection, static_cast<std::uint32_t>(requestedCaps))) {
    UI_StartCommandMode(requested);
  }
}

/**
 * Invokes `CWldSession::GenerateBuildTemplates()` on the global active
 * session when it is present, then returns 0.
 */
int GenerateBuildTemplatesOnGlobalSessionIfPresent()
{
  if (moho::CWldSession* const activeSession = moho::WLD_GetActiveSession(); activeSession != nullptr) {
    activeSession->GenerateBuildTemplates();
  }
  return 0;
}

/**
 * Generates build templates from current selection when a world session is
 * active; otherwise prints localized "no session" feedback.
 */
void moho::CON_DebugGenerateBuildTemplateFromSelection(
  const fa::vector<fa::string>& args
)
{
  (void)args;

  if (CWldSession* const session = WLD_GetActiveSession(); session != nullptr) {
    (void)session;
    (void)GenerateBuildTemplatesOnGlobalSessionIfPresent();
    return;
  }

  PrintLocalizedConsoleLine(kNoSessionLocToken);
}

/**
 * Teleports currently selected units owned by the focused army to cursor world
 * position, preserving orientation and applying spawn-elevation correction.
 */
void moho::CON_TeleportSelectedUnits(
  const fa::vector<fa::string>& args
)
{
  (void)args;

  CWldSession* const session = WLD_GetActiveSession();
  if (session == nullptr) {
    const fa::string noSessionText = Loc(USER_GetLuaState(), kNoSessionLocToken);
    CON_Printf("%s", noSessionText.c_str());
    return;
  }

  UserArmy* focusArmy = nullptr;
  if (session->FocusArmy >= 0) {
    const std::size_t focusArmyIndex = static_cast<std::size_t>(session->FocusArmy);
    if (focusArmyIndex < session->userArmies.size()) {
      focusArmy = session->userArmies[focusArmyIndex];
    }
  }

  const STIMap* const terrainMap = ResolveSessionTerrainMap(session);
  ISTIDriver* const simDriver = WLD_GetDriver();

  fa::vector<UserUnit*> selectedUnits;
  session->GetSelectionUnits(selectedUnits);

  for (UserUnit* const userUnit : selectedUnits) {
    UserEntity* const entityView = userUnit;
    if (entityView->mArmy != focusArmy) {
      continue;
    }

    IUnit* const iunit = ResolveIUnitBridge(userUnit);
    VTransform destination = entityView->mVariableData.mCurTransform;
    destination.pos_ = session->mCursorInfo.mMouseWorldPos;
    destination.pos_.y = IUnit::CalcSpawnElevation(
      terrainMap, static_cast<ELayer>(entityView->mVariableData.mLayerMask), destination, iunit->GetAttributes()
    );

    simDriver->WarpEntity(static_cast<EntId>(entityView->mParams.mEntityId), destination);
  }
}

/**
 * Single-steps the active sim driver one tick. Prints localized "no
 * session" feedback when no sim driver is active.
 */
void moho::WLD_SingleStep(
  const fa::vector<fa::string>& args
)
{
  (void)args;

  ISTIDriver* const simDriver = WLD_GetDriver();
  if (simDriver == nullptr) {
    PrintLocalizedConsoleLine(kNoSessionLocToken);
    return;
  }

  (void)simDriver->SingleStep();
}

/**
 * Parses one numeric argument and sets the active sim driver's requested sim rate, clamped to [-10, 50]. Prints usage
 * text for any other argument count; silently no-ops when no sim driver is active.
 */
void moho::WLD_GameSpeed(
  const fa::vector<fa::string>& args
)
{
  if (args.size() != 2u) {
    CON_Printf("WLD_GameSpeed <int> - set current game speed");
    return;
  }

  ISTIDriver* const simDriver = WLD_GetDriver();
  if (simDriver == nullptr) {
    return;
  }

  const fa::string* const rateToken = ConCommandArg(args, 1u);
  int requestedSpeed = static_cast<int>(std::atof(TokenDataOrEmpty(rateToken)));
  if (requestedSpeed > 50) {
    requestedSpeed = 50;
  }
  if (requestedSpeed < -10) {
    requestedSpeed = -10;
  }

  simDriver->GetClientManager()->SetSimRate(requestedSpeed);
}

/**
 * See header. - fewer than 2 arguments: print the usage line, return; - no active sim driver: print localized "no
 * session" feedback, return; - otherwise: walk the selection, dispatch, return (no further output).
 */
void moho::DoSimCommand(
  const fa::vector<fa::string>& args
)
{
  if (args.size() <= 1u) {
    CON_Printf("usage: DoSimCommand command args...");
    return;
  }

  ISTIDriver* const simDriver = WLD_GetDriver();
  if (simDriver == nullptr) {
    PrintLocalizedConsoleLine(kNoSessionLocToken);
    return;
  }

  CWldSession* const session = WLD_GetActiveSession();

  BVSet<EntId, EntIdUniverse> entities{};
  fa::vector<fa::string> remainingArgs;
  moho::math::Vector3f worldPos{};
  std::uint32_t focusArmy = 0u;

  if (session != nullptr) {
    fa::vector<UserUnit*> selectedUnits;
    session->GetSelectionUnits(selectedUnits);
    for (UserUnit* const userUnit : selectedUnits) {
      UserEntity* const entityView = userUnit;
      (void)entities.Bits().Add(entityView->mParams.mEntityId);
    }

    worldPos = session->mCursorInfo.mMouseWorldPos;
    focusArmy = static_cast<std::uint32_t>(session->FocusArmy);
  }

  for (std::size_t index = 1u; index < args.size(); ++index) {
    if (const fa::string* const token = ConCommandArg(args, index); token != nullptr) {
      remainingArgs.push_back(*token);
    }
  }

  const fa::string unparsedCommand = CON_UnparseCommand(remainingArgs);
  (void)simDriver->ExecuteDebugCommand(unparsedCommand.c_str(), worldPos, focusArmy, entities);
}

/**
 * Parses one `ren_MipSkipLevels` value argument and applies clamped
 * non-negative mip-skip state to active D3D device resources.
 */
void moho::CON_ren_MipSkipLevels(
  const fa::vector<fa::string>& args
)
{
  if (args.size() != 2u) {
    return;
  }

  CD3DDevice* const device = D3D_GetDevice();
  if (device == nullptr) {
    return;
  }

  ID3DDeviceResources* const resources = device->GetResources();
  if (resources == nullptr) {
    return;
  }

  const int requestedMipSkip = ParseIntToken(ConCommandArg(args, 1));
  resources->SetSkipMipLevels(requestedMipSkip >= 0 ? requestedMipSkip : 0);
}

/**
 * Opens `PreloadedTextures.txt`, asks active D3D resources to dump preloaded
 * texture state into it, then closes the stream.
 */
void moho::CON_DumpPreloadedTextures(
  const fa::vector<fa::string>& args
)
{
  (void)args;

  CD3DDevice* const device = D3D_GetDevice();
  if (device == nullptr) {
    return;
  }

  ID3DDeviceResources* const resources = device->GetResources();
  if (resources == nullptr) {
    return;
  }

  scfa::FileStream stream("PreloadedTextures.txt", scfa::Stream::ModeSend, 0U, 4096);
  resources->DumpPreloadedTextures(&stream);
  stream.VirtClose(scfa::Stream::ModeBoth);
}

/**
 * `mesh_Rebatch <allowInstancing> <allowFloat16>` console command - see the
 * declaration.
 */
void moho::CON_mesh_Rebatch(
  const fa::vector<fa::string>& args
)
{
  if (args.size() != 3u) {
    CON_Printf("usage: mesh_Rebatch [allowInstancing] [allowFloat16]");
    return;
  }

  scfa::gal::sMeshAllowInstancing = TokenEq(ConCommandArg(args, 1), "true") ? 1U : 0U;
  scfa::gal::sMeshAllowFloat16 = TokenEq(ConCommandArg(args, 2), "true") ? 1U : 0U;

  scfa::gal::ResetHardwareVertexFormatter();
  MeshRenderer::GetInstance()->Reset();
}

/** `EFX_CreateEmitterWindow [boneName]` console command - see the declaration. */
void moho::EFX_CreateEmitterWindow(
  const fa::vector<fa::string>& args
)
{
  // It held the editor through a WeakPtr for the Show call; the editor owns
  // itself now (issue #414).
  CWldSession& session = *WLD_GetActiveSession();

  const moho::math::Vector3f spawnPosition = session.mCursorInfo.mMouseWorldPos;
  UserEntity* const attachEntity = FirstLiveSelectedUserEntity(session.mSelection);

  WEmitterEditor* const editor = args.size() > 1u && attachEntity != nullptr
    ? new WEmitterEditor(attachEntity, spawnPosition, ConCommandArg(args, 1u)->c_str())
    : new WEmitterEditor(nullptr, spawnPosition, nullptr);
  editor->Show(true);
}

/**
 * Dispatches `DumpControlsUnderMouse()` on the active UI manager when one is
 * available.
 */
void moho::UI_DumpControlsUnderCursor(
  const fa::vector<fa::string>& args
)
{
  (void)args;

  IUIManager* const uiManager = UI_GetManager();
  if (uiManager != nullptr) {
    uiManager->DumpControlsUnderMouse();
  }
}

/**
 * Imports path debugger UI module and toggles between `CreateUI` and
 * `DestroyUI` based on persisted enable state.
 */
void moho::CON_PathDebug(
  const fa::vector<fa::string>& args
)
{
  (void)args;

  CUIManager* const uiManager = static_cast<CUIManager*>(UI_GetManager());
  LuaPlus::LuaState* const state = uiManager->mLuaState;

  LuaPlus::LuaObject moduleObject = SCR_Import(state, kPathDebuggerModulePath);
  if (!moduleObject.IsTable()) {
    LuaPlus::LuaState::Error(state, kPathDebuggerLoadErrorText);
  }

  const char* const methodName =
    sPathDebuggerEnabled ? kPathDebuggerDestroyUiMethodName : kPathDebuggerCreateUiMethodName;
  LuaPlus::LuaObject methodObject = moduleObject[methodName];
  LuaPlus::LuaFunction<> methodFunction(methodObject);
  methodFunction();

  sPathDebuggerEnabled = !sPathDebuggerEnabled;
}

/**
 * `AddSplat [texture <path>]`. Drops one decal splat at the cursor's world position through the active session's
 * terrain decal manager, textured with `/env/common/splats/tank_treads_albedo.dds` by default.
 */
void moho::CON_AddSplat(
  const fa::vector<fa::string>& args
)
{
  CWldSession* const session = WLD_GetActiveSession();
  if (session == nullptr) {
    CON_Printf("No session.");
    return;
  }

  fa::string texturePath = "/env/common/splats/tank_treads_albedo.dds";

  const std::size_t tokenCount = args.size();
  for (std::size_t i = 1u; i < tokenCount; ++i) {
    if (const fa::string* const token = ConCommandArg(args, i); token != nullptr && *token == "texture") {
      if (const fa::string* const path = ConCommandArg(args, i + 1u); path != nullptr) {
        texturePath = *path;
      }
    }
  }

  IWldTerrainRes* const terrainRes = session->mWldMap != nullptr ? session->mWldMap->mTerrainRes : nullptr;
  if (terrainRes == nullptr) {
    return;
  }

  // Dispatched straight off the interface, reached.
  if (IDecalManager* const decalManager = terrainRes->GetDecalManager(); decalManager != nullptr) {
    (void)decalManager->NewSplatAt(session->mCursorInfo.mMouseWorldPos, WldTerrainDecalType_Albedo, texturePath);
  }
}

/**
 * Clears build-template state when a world session is active; otherwise prints
 * localized "no session" feedback.
 */
void moho::CON_DebugClearBuildTemplates(
  const fa::vector<fa::string>& args
)
{
  (void)args;

  if (CWldSession* const session = WLD_GetActiveSession(); session != nullptr) {
    (void)session;
    scfa::Warnf("CON_DebugClearBuildTemplates: clear path is not recovered yet.");
    return;
  }

  PrintLocalizedConsoleLine(kNoSessionLocToken);
}

/**
 * Toggles the world session's invalid-build-placement-preview flag, which this command uses as a "skip UI command
 * validation" switch. Prints localized "no session" feedback when no session is active.
 */
void moho::SkipUIChecks(
  const fa::vector<fa::string>& args
)
{
  (void)args;

  CWldSession* const session = WLD_GetActiveSession();
  if (session == nullptr) {
    PrintLocalizedConsoleLine(kNoSessionLocToken);
    return;
  }

  session->mShowInvalidBuildPlacementPreview = !session->mShowInvalidBuildPlacementPreview;
}

/**
 * Restarts rendering of the current beat by zeroing the session's time-since-last-tick accumulator. Prints localized
 * "no session" feedback when no session is active.
 */
void moho::WLD_RestartBeat(
  const fa::vector<fa::string>& args
)
{
  (void)args;

  CWldSession* const session = WLD_GetActiveSession();
  if (session == nullptr) {
    PrintLocalizedConsoleLine(kNoSessionLocToken);
    return;
  }

  session->mTimeSinceLastTick = 0.0f;
}

/**
 * Advances the sim one beat by forcing the session's time-since-last-tick accumulator to a full beat interval. Prints
 * localized "no session" feedback when no session is active.
 */
void moho::WLD_AdvanceBeat(
  const fa::vector<fa::string>& args
)
{
  (void)args;

  CWldSession* const session = WLD_GetActiveSession();
  if (session == nullptr) {
    PrintLocalizedConsoleLine(kNoSessionLocToken);
    return;
  }

  session->mTimeSinceLastTick = 1.0f;
}

/**
 * std::vector_string* `FindUnit term...`. Lowercases every argument after the command name into a scratch term list.
 */
void moho::CON_FindUnit(
  const fa::vector<fa::string>& args
)
{
  CWldSession* const session = WLD_GetActiveSession();
  if (session == nullptr) {
    return;
  }

  if (args.size() < 2u) {
    return;
  }

  fa::vector<fa::string> searchTermsLower;
  for (std::size_t index = 1u; index < args.size(); ++index) {
    searchTermsLower.push_back(scfa::STR_ToLower(TokenDataOrEmpty(ConCommandArg(args, index))));
  }

  RRuleGameRulesImpl* const rules = session->mRules;
  int matchCount = 0;
  for (const auto& [blueprintId, blueprintPtr] : rules->GetUnitBlueprints()) {
    auto* const unitBlueprint = static_cast<RUnitBlueprint*>(blueprintPtr);
    if (unitBlueprint == nullptr) {
      continue;
    }

    const fa::string nameLower = scfa::STR_ToLower(unitBlueprint->Display.DisplayName.c_str());
    const bool allTermsMatch =
      std::all_of(searchTermsLower.begin(), searchTermsLower.end(), [&nameLower](const fa::string& term) {
      return std::strstr(nameLower.c_str(), term.c_str()) != nullptr;
    });

    if (allTermsMatch) {
      CON_Printf("%s - %s", blueprintId.c_str(), unitBlueprint->Display.DisplayName.c_str());
      ++matchCount;
    }
  }

  CON_Printf("Found %d matching units", matchCount);

  // `fa::string` has no destructor by design (String.h); release each
  // term's owned heap buffer explicitly, matching the established
  // `.tidy(true, 0u)` cleanup idiom (REntityBlueprintTypeInfo.cpp,
  // LaunchInfoBase.cpp) rather than leaking non-SSO search terms.
  for (fa::string& term : searchTermsLower) {
    term.tidy(true, 0u);
  }
}

/**
 * Opens the script-debug window and binds the debug hook onto the user Lua state, then onto the active world session's
 * Lua state when a session is active.
 */
void moho::SC_LuaDebugger(
  const fa::vector<fa::string>& args
)
{
  (void)args;

  LuaPlus::LuaState* const userLuaState = USER_GetLuaState();
  if (userLuaState == nullptr) {
    return;
  }

  SCR_CreateDebugWindow();
  SCR_HookState(userLuaState);

  CWldSession* const session = WLD_GetActiveSession();
  if (session != nullptr) {
    SCR_HookState(session->mState);
  }
}

namespace moho
{
  extern float cam_DefaultMiniLOD;

  extern bool cam_Free;

  TConVar<float> gTConVar_cam_DefaultMiniLOD(
    "cam_DefaultMiniLOD",
    kConsoleStartupCamDefaultMiniLODDescription,
    &moho::cam_DefaultMiniLOD
  );

  TConVar<bool> gTConVar_cam_Free("cam_Free", kConsoleStartupCamFreeDescription, &moho::cam_Free);

  extern int dump_outputFrameNumber;

  extern int wnd_DefaultCreateHeight;

  extern int wnd_DefaultCreateWidth;

  extern int wnd_MinCmdLineHeight;

  extern int wnd_MinCmdLineWidth;

  extern int wnd_MinDragHeight;

  extern int wnd_MinDragWidth;

  TConVar<int> gTConVar_dump_outputFrameNumber(
    "dump_outputFrameNumber",
    kConsoleStartupDumpOutputFrameNumberDescription,
    &moho::dump_outputFrameNumber
  );

  TConVar<int> gTConVar_wnd_DefaultCreateHeight(
    "wnd_DefaultCreateHeight",
    kConsoleStartupWndDefaultCreateHeightDescription,
    &moho::wnd_DefaultCreateHeight
  );

  TConVar<int> gTConVar_wnd_DefaultCreateWidth(
    "wnd_DefaultCreateWidth",
    kConsoleStartupWndDefaultCreateWidthDescription,
    &moho::wnd_DefaultCreateWidth
  );

  TConVar<int> gTConVar_wnd_MinCmdLineHeight(
    "wnd_MinCmdLineHeight",
    kConsoleStartupWndMinCmdLineHeightDescription,
    &moho::wnd_MinCmdLineHeight
  );

  TConVar<int> gTConVar_wnd_MinCmdLineWidth(
    "wnd_MinCmdLineWidth",
    kConsoleStartupWndMinCmdLineWidthDescription,
    &moho::wnd_MinCmdLineWidth
  );

  TConVar<int> gTConVar_wnd_MinDragHeight(
    "wnd_MinDragHeight",
    kConsoleStartupWndMinDragHeightDescription,
    &moho::wnd_MinDragHeight
  );

  TConVar<int>
    gTConVar_wnd_MinDragWidth("wnd_MinDragWidth", kConsoleStartupWndMinDragWidthDescription, &moho::wnd_MinDragWidth);

  extern float UI_RenProectileTrailWidth;

  extern bool UI_RenProjectileArcs;

  extern int UI_RenProjectileArcsSampleInterval;

  extern bool UI_RenProjectileGlow;

  extern float UI_RenProjectileGlowMax;

  extern float UI_RenProjectileGlowMin;

  extern float UI_RenProjectileGlowPeriod;

  extern bool UI_RenProjectileIcons;

  extern int UI_RenProjectileTrailColor;

  extern bool UI_RenResources;

  extern float UI_ResourceLODCutoff;

  extern bool UI_SelectAnything;

  extern float UI_StrategicProjectileLOD;

  extern bool UI_forceWeaponsToYellow;

  extern bool ui_AlwaysRenderStrategicIcons;

  extern bool ui_ArrowKeysScrollView;

  extern bool ui_TransportPreOrders;

  extern bool ui_QueueReorder;
  extern bool ui_QueueTakeFirstKeepsRest;

  extern int ui_CommandGraphMaxNodeUnits;

  extern int ui_CurveSegments;

  extern float ui_CurveSmoothness;

  extern unsigned int ui_CustomNameColor;

  extern fa::string ui_CustomNameFont;

  extern int ui_CustomNameFontSize;

  extern bool ui_DebugAltClick;

  extern bool ui_DisableCursorFixing;

  extern bool ui_DragSelect2D;

  extern bool ui_DrawPathPreview;

  extern float ui_ExtractSnapTolerance;

  extern float ui_FootprintMinThickness;

  extern bool ui_ForceLifbarsOnEnemy;

  extern unsigned int ui_FuelBarColor;

  extern float ui_FuelEmptyBlinkRate;

  extern unsigned int ui_FuelWarningColor;

  extern float ui_KeyboardPanAccelerateMultiplier;

  extern float ui_KeyboardPanSpeed;

  extern float ui_KeyboardRotateAccelerateMultiplier;

  extern float ui_KeyboardRotateSpeed;

  extern unsigned int ui_LifeBarBadColor;

  extern float ui_LifeBarBadCutoff;

  extern unsigned int ui_LifeBarGoodColor;

  extern float ui_LifeBarGoodCutoff;

  extern unsigned int ui_LifeBarMedColor;

  extern float ui_LifebarLOD;

  extern float ui_LifebarOffset;

  extern float ui_LifebarWidth;

  extern float ui_MaxExtractSnapPixels;

  extern float ui_MaxTextLOD;

  extern float ui_MaxWaypointSize;

  extern float ui_MinExtractSnapPixels;

  extern float ui_MinWaypointSize;

  extern bool ui_NisRenderIcons;

  extern bool ui_PathPreview;

  extern float ui_PathSmoothness;

  extern unsigned int ui_ProgressBarColor;

  extern bool ui_RenderCustomNames;

  extern bool ui_RenderIcons;

  extern bool ui_RenderSelectionSetNames;

  extern bool ui_RenderUnitBars;

  extern bool ui_ScreenEdgeScrollView;

  extern float ui_SelectTolerance;

  extern unsigned int ui_SelectionSetNamesColor;

  extern unsigned int ui_ShieldBarColor;

  extern float ui_StrategicIconBlinkDuration;

  extern float ui_StrategicIconBlinkRate;

  extern float ui_WaypointLineScale;

  extern bool ui_WindowedAlwaysShowsCursor;

  extern float ui_lifebarHeight;

  TConVar<float> gTConVar_UI_RenProectileTrailWidth(
    "UI_RenProectileTrailWidth",
    kConsoleStartupUIRenProectileTrailWidthDescription,
    &moho::UI_RenProectileTrailWidth
  );

  TConVar<bool> gTConVar_UI_RenProjectileArcs(
    "UI_RenProjectileArcs",
    kConsoleStartupUIRenProjectileArcsDescription,
    &moho::UI_RenProjectileArcs
  );

  TConVar<int> gTConVar_UI_RenProjectileArcsSampleInterval(
    "UI_RenProjectileArcsSampleInterval",
    kConsoleStartupUIRenProjectileArcsSampleIntervalDescription,
    &moho::UI_RenProjectileArcsSampleInterval
  );

  TConVar<bool> gTConVar_UI_RenProjectileGlow(
    "UI_RenProjectileGlow",
    kConsoleStartupUIRenProjectileGlowDescription,
    &moho::UI_RenProjectileGlow
  );

  TConVar<float> gTConVar_UI_RenProjectileGlowMax(
    "UI_RenProjectileGlowMax",
    kConsoleStartupUIRenProjectileGlowMaxDescription,
    &moho::UI_RenProjectileGlowMax
  );

  TConVar<float> gTConVar_UI_RenProjectileGlowMin(
    "UI_RenProjectileGlowMin",
    kConsoleStartupUIRenProjectileGlowMinDescription,
    &moho::UI_RenProjectileGlowMin
  );

  TConVar<float> gTConVar_UI_RenProjectileGlowPeriod(
    "UI_RenProjectileGlowPeriod",
    kConsoleStartupUIRenProjectileGlowPeriodDescription,
    &moho::UI_RenProjectileGlowPeriod
  );

  TConVar<bool> gTConVar_UI_RenProjectileIcons(
    "UI_RenProjectileIcons",
    kConsoleStartupUIRenProjectileIconsDescription,
    &moho::UI_RenProjectileIcons
  );

  TConVar<int> gTConVar_UI_RenProjectileTrailColor(
    "UI_RenProjectileTrailColor",
    kConsoleStartupUIRenProjectileTrailColorDescription,
    &moho::UI_RenProjectileTrailColor
  );

  TConVar<bool>
    gTConVar_UI_RenResources("UI_RenResources", kConsoleStartupUIRenResourcesDescription, &moho::UI_RenResources);

  TConVar<float> gTConVar_UI_ResourceLODCutoff(
    "UI_ResourceLODCutoff",
    kConsoleStartupUIResourceLODCutoffDescription,
    &moho::UI_ResourceLODCutoff
  );

  TConVar<bool> gTConVar_UI_SelectAnything(
    "UI_SelectAnything",
    kConsoleStartupUISelectAnythingDescription,
    &moho::UI_SelectAnything
  );

  TConVar<float> gTConVar_UI_StrategicProjectileLOD(
    "UI_StrategicProjectileLOD",
    kConsoleStartupUIStrategicProjectileLODDescription,
    &moho::UI_StrategicProjectileLOD
  );

  TConVar<bool> gTConVar_UI_forceWeaponsToYellow(
    "UI_forceWeaponsToYellow",
    kConsoleStartupUIForceWeaponsToYellowDescription,
    &moho::UI_forceWeaponsToYellow
  );

  TConVar<bool> gTConVar_ui_AlwaysRenderStrategicIcons(
    "ui_AlwaysRenderStrategicIcons",
    kConsoleStartupUiAlwaysRenderStrategicIconsDescription,
    &moho::ui_AlwaysRenderStrategicIcons
  );

  TConVar<bool> gTConVar_ui_ArrowKeysScrollView(
    "ui_ArrowKeysScrollView",
    kConsoleStartupUiArrowKeysScrollViewDescription,
    &moho::ui_ArrowKeysScrollView
  );

  TConVar<bool> gTConVar_ui_TransportPreOrders(
    "ui_TransportPreOrders",
    "Enable cargo pre-orders and drop ghosts for units inside transports",
    &moho::ui_TransportPreOrders
  );

  TConVar<bool> gTConVar_ui_QueueReorder(
    "ui_QueueReorder",
    "Shift+Alt+right-click a queued order to do it first; Alt when dropping a dragged order on another reorders the "
    "queue",
    &moho::ui_QueueReorder
  );

  TConVar<bool> gTConVar_ui_QueueTakeFirstKeepsRest(
    "ui_QueueTakeFirstKeepsRest",
    "Doing a queued order first keeps the orders before it (1) or drops them for those units (0)",
    &moho::ui_QueueTakeFirstKeepsRest
  );

  TConVar<int> gTConVar_ui_CommandGraphMaxNodeUnits(
    "ui_CommandGraphMaxNodeUnits",
    kConsoleStartupUiCommandGraphMaxNodeUnitsDescription,
    &moho::ui_CommandGraphMaxNodeUnits
  );

  TConVar<int>
    gTConVar_ui_CurveSegments("ui_CurveSegments", kConsoleStartupUiCurveSegmentsDescription, &moho::ui_CurveSegments);

  TConVar<float> gTConVar_ui_CurveSmoothness(
    "ui_CurveSmoothness",
    kConsoleStartupUiCurveSmoothnessDescription,
    &moho::ui_CurveSmoothness
  );

  TConVar<unsigned int> gTConVar_ui_CustomNameColor(
    "ui_CustomNameColor",
    kConsoleStartupUiCustomNameColorDescription,
    &moho::ui_CustomNameColor
  );

  TConVar<fa::string> gTConVar_ui_CustomNameFont(
    "ui_CutsomNameFont",
    kConsoleStartupUiCustomNameFontDescription,
    &moho::ui_CustomNameFont
  );

  TConVar<int> gTConVar_ui_CustomNameFontSize(
    "ui_CustomNameFontSize",
    kConsoleStartupUiCustomNameFontSizeDescription,
    &moho::ui_CustomNameFontSize
  );

  TConVar<bool>
    gTConVar_ui_DebugAltClick("ui_DebugAltClick", kConsoleStartupUiDebugAltClickDescription, &moho::ui_DebugAltClick);

  TConVar<bool> gTConVar_ui_DisableCursorFixing(
    "ui_DisableCursorFixing",
    kConsoleStartupUiDisableCursorFixingDescription,
    &moho::ui_DisableCursorFixing
  );

  TConVar<bool>
    gTConVar_ui_DragSelect2D("ui_DragSelect2D", kConsoleStartupUiDragSelect2DDescription, &moho::ui_DragSelect2D);

  TConVar<bool> gTConVar_ui_DrawPathPreview(
    "ui_DrawPathPreview",
    kConsoleStartupUiDrawPathPreviewDescription,
    &moho::ui_DrawPathPreview
  );

  TConVar<float> gTConVar_ui_ExtractSnapTolerance(
    "ui_ExtractSnapTolerance",
    kConsoleStartupUiExtractSnapToleranceDescription,
    &moho::ui_ExtractSnapTolerance
  );

  TConVar<float> gTConVar_ui_FootprintMinThickness(
    "ui_FootprintMinThickness",
    kConsoleStartupUiFootprintMinThicknessDescription,
    &moho::ui_FootprintMinThickness
  );

  TConVar<bool> gTConVar_ui_ForceLifbarsOnEnemy(
    "ui_ForceLifbarsOnEnemy",
    kConsoleStartupUiForceLifbarsOnEnemyDescription,
    &moho::ui_ForceLifbarsOnEnemy
  );

  TConVar<unsigned int>
    gTConVar_ui_FuelBarColor("ui_FuelBarColor", kConsoleStartupUiFuelBarColorDescription, &moho::ui_FuelBarColor);

  TConVar<float> gTConVar_ui_FuelEmptyBlinkRate(
    "ui_FuelEmptyBlinkRate",
    kConsoleStartupUiFuelEmptyBlinkRateDescription,
    &moho::ui_FuelEmptyBlinkRate
  );

  TConVar<unsigned int> gTConVar_ui_FuelWarningColor(
    "ui_FuelWarningColor",
    kConsoleStartupUiFuelWarningColorDescription,
    &moho::ui_FuelWarningColor
  );

  TConVar<float> gTConVar_ui_KeyboardPanAccelerateMultiplier(
    "ui_KeyboardPanAccelerateMultiplier",
    kConsoleStartupUiKeyboardPanAccelerateMultiplierDescription,
    &moho::ui_KeyboardPanAccelerateMultiplier
  );

  TConVar<float> gTConVar_ui_KeyboardPanSpeed(
    "ui_KeyboardPanSpeed",
    kConsoleStartupUiKeyboardPanSpeedDescription,
    &moho::ui_KeyboardPanSpeed
  );

  TConVar<float> gTConVar_ui_KeyboardRotateAccelerateMultiplier(
    "ui_KeyboardRotateAccelerateMultiplier",
    kConsoleStartupUiKeyboardRotateAccelerateMultiplierDescription,
    &moho::ui_KeyboardRotateAccelerateMultiplier
  );

  TConVar<float> gTConVar_ui_KeyboardRotateSpeed(
    "ui_KeyboardRotateSpeed",
    kConsoleStartupUiKeyboardRotateSpeedDescription,
    &moho::ui_KeyboardRotateSpeed
  );

  TConVar<unsigned int> gTConVar_ui_LifeBarBadColor(
    "ui_LifeBarBadColor",
    kConsoleStartupUiLifeBarBadColorDescription,
    &moho::ui_LifeBarBadColor
  );

  TConVar<float> gTConVar_ui_LifeBarBadCutoff(
    "ui_LifeBarBadCutoff",
    kConsoleStartupUiLifeBarBadCutoffDescription,
    &moho::ui_LifeBarBadCutoff
  );

  TConVar<unsigned int> gTConVar_ui_LifeBarGoodColor(
    "ui_LifeBarGoodColor",
    kConsoleStartupUiLifeBarGoodColorDescription,
    &moho::ui_LifeBarGoodColor
  );

  TConVar<float> gTConVar_ui_LifeBarGoodCutoff(
    "ui_LifeBarGoodCutoff",
    kConsoleStartupUiLifeBarGoodCutoffDescription,
    &moho::ui_LifeBarGoodCutoff
  );

  TConVar<unsigned int> gTConVar_ui_LifeBarMedColor(
    "ui_LifeBarMedColor",
    kConsoleStartupUiLifeBarMedColorDescription,
    &moho::ui_LifeBarMedColor
  );

  TConVar<float> gTConVar_ui_LifebarLOD("ui_LifebarLOD", kConsoleStartupUiLifebarLODDescription, &moho::ui_LifebarLOD);

  TConVar<float>
    gTConVar_ui_LifebarOffset("ui_LifebarOffset", kConsoleStartupUiLifebarOffsetDescription, &moho::ui_LifebarOffset);

  TConVar<float>
    gTConVar_ui_LifebarWidth("ui_LifebarWidth", kConsoleStartupUiLifebarWidthDescription, &moho::ui_LifebarWidth);

  TConVar<float> gTConVar_ui_MaxExtractSnapPixels(
    "ui_MaxExtractSnapPixels",
    kConsoleStartupUiMaxExtractSnapPixelsDescription,
    &moho::ui_MaxExtractSnapPixels
  );

  TConVar<float> gTConVar_ui_MaxTextLOD("ui_MaxTextLOD", kConsoleStartupUiMaxTextLODDescription, &moho::ui_MaxTextLOD);

  TConVar<float> gTConVar_ui_MaxWaypointSize(
    "ui_MaxWaypointSize",
    kConsoleStartupUiMaxWaypointSizeDescription,
    &moho::ui_MaxWaypointSize
  );

  TConVar<float> gTConVar_ui_MinExtractSnapPixels(
    "ui_MinExtractSnapPixels",
    kConsoleStartupUiMinExtractSnapPixelsDescription,
    &moho::ui_MinExtractSnapPixels
  );

  TConVar<float> gTConVar_ui_MinWaypointSize(
    "ui_MinWaypointSize",
    kConsoleStartupUiMinWaypointSizeDescription,
    &moho::ui_MinWaypointSize
  );

  TConVar<bool> gTConVar_ui_NisRenderIcons(
    "ui_NisRenderIcons",
    kConsoleStartupUiNisRenderIconsDescription,
    &moho::ui_NisRenderIcons
  );

  TConVar<bool>
    gTConVar_ui_PathPreview("ui_PathPreview", kConsoleStartupUiPathPreviewDescription, &moho::ui_PathPreview);

  TConVar<float> gTConVar_ui_PathSmoothness(
    "ui_PathSmoothness",
    kConsoleStartupUiPathSmoothnessDescription,
    &moho::ui_PathSmoothness
  );

  TConVar<unsigned int> gTConVar_ui_ProgressBarColor(
    "ui_ProgressBarColor",
    kConsoleStartupUiProgressBarColorDescription,
    &moho::ui_ProgressBarColor
  );

  TConVar<bool> gTConVar_ui_RenderCustomNames(
    "ui_RenderCustomNames",
    kConsoleStartupUiRenderCustomNamesDescription,
    &moho::ui_RenderCustomNames
  );

  TConVar<bool>
    gTConVar_ui_RenderIcons("ui_RenderIcons", kConsoleStartupUiRenderIconsDescription, &moho::ui_RenderIcons);

  TConVar<bool> gTConVar_ui_RenderSelectionSetNames(
    "ui_RenderSelectionSetNames",
    kConsoleStartupUiRenderSelectionSetNamesDescription,
    &moho::ui_RenderSelectionSetNames
  );

  TConVar<bool> gTConVar_ui_RenderUnitBars(
    "ui_RenderUnitBars",
    kConsoleStartupUiRenderUnitBarsDescription,
    &moho::ui_RenderUnitBars
  );

  TConVar<bool> gTConVar_ui_ScreenEdgeScrollView(
    "ui_ScreenEdgeScrollView",
    kConsoleStartupUiScreenEdgeScrollViewDescription,
    &moho::ui_ScreenEdgeScrollView
  );

  TConVar<float> gTConVar_ui_SelectTolerance(
    "ui_SelectTolerance",
    kConsoleStartupUiSelectToleranceDescription,
    &moho::ui_SelectTolerance
  );

  TConVar<unsigned int> gTConVar_ui_SelectionSetNamesColor(
    "ui_SelectionSetNamesColor",
    kConsoleStartupUiSelectionSetNamesColorDescription,
    &moho::ui_SelectionSetNamesColor
  );

  TConVar<unsigned int> gTConVar_ui_ShieldBarColor(
    "ui_ShieldBarColor",
    kConsoleStartupUiShieldBarColorDescription,
    &moho::ui_ShieldBarColor
  );

  TConVar<float> gTConVar_ui_StrategicIconBlinkDuration(
    "ui_StrategicIconBlinkDuration",
    kConsoleStartupUiStrategicIconBlinkDurationDescription,
    &moho::ui_StrategicIconBlinkDuration
  );

  TConVar<float> gTConVar_ui_StrategicIconBlinkRate(
    "ui_StrategicIconBlinkRate",
    kConsoleStartupUiStrategicIconBlinkRateDescription,
    &moho::ui_StrategicIconBlinkRate
  );

  TConVar<float> gTConVar_ui_WaypointLineScale(
    "ui_WaypointLineScale",
    kConsoleStartupUiWaypointLineScaleDescription,
    &moho::ui_WaypointLineScale
  );

  TConVar<bool> gTConVar_ui_WindowedAlwaysShowsCursor(
    "ui_WindowedAlwaysShowsCursor",
    kConsoleStartupUiWindowedAlwaysShowsCursorDescription,
    &moho::ui_WindowedAlwaysShowsCursor
  );

  TConVar<float>
    gTConVar_ui_lifebarHeight("ui_lifebarHeight", kConsoleStartupUiLifebarHeightDescription, &moho::ui_lifebarHeight);

  extern float ren_BgLowerBound;

  extern float ren_BloomBlurKernelScale;

  extern float ren_BloomGlowCopyScale;

  extern float ren_ClutterRadius;

  extern float ren_MeshDissolve;

  extern float ren_MeshDissolveCutoff;

  extern bool ren_MeshSkinned;

  extern bool ren_MeshStatic;

  extern bool ren_SelectBoxes;

  extern float ren_SelectBracketMinPixelSize;

  extern float ren_SelectBracketSize;

  extern unsigned int ren_SelectColor;

  extern float ren_SelectionHeightFudge;

  extern float ren_SelectionSizeFudge;

  extern bool ren_Shoreline;

  extern float ren_ShorelineCutoff;

  extern float ren_UnitSelectionScale;

  TConVar<float>
    gTConVar_ren_BgLowerBound("ren_BgLowerBound", kConsoleStartupRenBgLowerBoundDescription, &moho::ren_BgLowerBound);

  TConVar<float> gTConVar_ren_BloomBlurKernelScale(
    "ren_BloomBlurKernelScale",
    kConsoleStartupRenBloomBlurKernelScaleDescription,
    &moho::ren_BloomBlurKernelScale
  );

  TConVar<float> gTConVar_ren_BloomGlowCopyScale(
    "ren_BloomGlowCopyScale",
    kConsoleStartupRenBloomGlowCopyScaleDescription,
    &moho::ren_BloomGlowCopyScale
  );

  TConVar<float> gTConVar_ren_ClutterRadius(
    "ren_ClutterRadius",
    kConsoleStartupRenClutterRadiusDescription,
    &moho::ren_ClutterRadius
  );

  TConVar<float>
    gTConVar_ren_MeshDissolve("ren_MeshDissolve", kConsoleStartupRenMeshDissolveDescription, &moho::ren_MeshDissolve);

  TConVar<float> gTConVar_ren_MeshDissolveCutoff(
    "ren_MeshDissolveCutoff",
    kConsoleStartupRenMeshDissolveCutoffDescription,
    &moho::ren_MeshDissolveCutoff
  );

  TConVar<bool>
    gTConVar_ren_MeshSkinned("ren_MeshSkinned", kConsoleStartupRenMeshSkinnedDescription, &moho::ren_MeshSkinned);

  TConVar<bool>
    gTConVar_ren_MeshStatic("ren_MeshStatic", kConsoleStartupRenMeshStaticDescription, &moho::ren_MeshStatic);

  TConVar<bool>
    gTConVar_ren_SelectBoxes("ren_SelectBoxes", kConsoleStartupRenSelectBoxesDescription, &moho::ren_SelectBoxes);

  TConVar<float> gTConVar_ren_SelectBracketMinPixelSize(
    "ren_SelectBracketMinPixelSize",
    kConsoleStartupRenSelectBracketMinPixelSizeDescription,
    &moho::ren_SelectBracketMinPixelSize
  );

  TConVar<float> gTConVar_ren_SelectBracketSize(
    "ren_SelectBracketSize",
    kConsoleStartupRenSelectBracketSizeDescription,
    &moho::ren_SelectBracketSize
  );

  TConVar<unsigned int>
    gTConVar_ren_SelectColor("ren_SelectColor", kConsoleStartupRenSelectColorDescription, &moho::ren_SelectColor);

  TConVar<float> gTConVar_ren_SelectionHeightFudge(
    "ren_SelectionHeightFudge",
    kConsoleStartupRenSelectionHeightFudgeDescription,
    &moho::ren_SelectionHeightFudge
  );

  TConVar<float> gTConVar_ren_SelectionSizeFudge(
    "ren_SelectionSizeFudge",
    kConsoleStartupRenSelectionSizeFudgeDescription,
    &moho::ren_SelectionSizeFudge
  );

  TConVar<bool> gTConVar_ren_Shoreline("ren_Shoreline", kConsoleStartupRenShorelineDescription, &moho::ren_Shoreline);

  TConVar<float> gTConVar_ren_ShorelineCutoff(
    "ren_ShorelineCutoff",
    kConsoleStartupRenShorelineCutoffDescription,
    &moho::ren_ShorelineCutoff
  );

  TConVar<float> gTConVar_ren_UnitSelectionScale(
    "ren_UnitSelectionScale",
    kConsoleStartupRenUnitSelectionScaleDescription,
    &moho::ren_UnitSelectionScale
  );

  CConFunc gCConFunc_cam_SetLOD("cam_SetLOD", kConsoleStartupCamSetLODDescription, &moho::CAM_SetLOD);

  CConFunc gCConFunc_DumpCamera("DumpCamera", kConsoleStartupDumpCameraDescription, &moho::CON_DumpCamera);

  CConFunc gCConFunc_PopupCreateUnitMenu(
    "PopupCreateUnitMenu",
    kConsoleStartupPopupCreateUnitMenuDescription,
    &moho::CON_PopupCreateUnitMenu
  );

  CConFunc gCConFunc_TeleportSelectedUnits(
    "TeleportSelectedUnits",
    kConsoleStartupTeleportSelectedUnitsDescription,
    &moho::CON_TeleportSelectedUnits
  );

  CConFunc gCConFunc_SetFocusArmy("SetFocusArmy", kConsoleStartupSetFocusArmyDescription, &moho::SetFocusArmy);

  CConFunc gCConFunc_UI_SetSkin("UI_SetSkin", kConsoleStartupUISetSkinDescription, &moho::CON_UI_SetSkin);

  CConFunc gCConFunc_UI_RotateSkin("UI_RotateSkin", kConsoleStartupUIRotateSkinDescription, &moho::UI_RotateSkin);

  CConFunc
    gCConFunc_UI_RotateLayout("UI_RotateLayout", kConsoleStartupUIRotateLayoutDescription, &moho::UI_RotateLayout);

  CConFunc gCConFunc_UI_ToggleGamePanels(
    "UI_ToggleGamePanels",
    kConsoleStartupUIToggleGamePanelsDescription,
    &moho::CON_UI_ToggleGamePanels
  );

  CConFunc gCConFunc_UI_Quit("UI_Quit", kConsoleStartupUIQuitDescription, &moho::UI_Quit);

  CConFunc gCConFunc_UI_MakeSelectionSet(
    "UI_MakeSelectionSet",
    kConsoleStartupUIMakeSelectionSetDescription,
    &moho::UI_MakeSelectionSet
  );

  CConFunc gCConFunc_UI_ApplySelectionSet(
    "UI_ApplySelectionSet",
    kConsoleStartupUIApplySelectionSetDescription,
    &moho::UI_ApplySelectionSet
  );

  CConFunc gCConFunc_UI_CreateHead1Map(
    "UI_CreateHead1Map",
    kConsoleStartupUICreateHead1MapDescription,
    &moho::CON_UI_CreateHead1Map
  );

  CConFunc gCConFunc_UI_Lua("UI_Lua", kConsoleStartupUILuaDescription, &moho::UI_Lua);

  CConFunc gCConFunc_UI_ShowRenameDialog(
    "UI_ShowRenameDialog",
    kConsoleStartupUIShowRenameDialogDescription,
    [](const fa::vector<fa::string>&) {
      moho::UI_ShowRenameDialog();
    }
  );

  CConFunc
    gCConFunc_UI_DumpControls("UI_DumpControls", kConsoleStartupUIDumpControlsDescription, &moho::UI_DumpControls);

  CConFunc gCConFunc_DumpActiveLoops(
    "DumpActiveLoops",
    kConsoleStartupDumpActiveLoopsDescription,
    [](const fa::vector<fa::string>&) {
      moho::Con_DumpActiveLoops();
    }
  );

  CConFunc
    gCConFunc_ren_MapBorderAdd("ren_MapBorderAdd", kConsoleStartupRenMapBorderAddDescription, &moho::REN_MapBorderAdd);

  CConFunc gCConFunc_ren_MapBorderClear(
    "ren_MapBorderClear",
    kConsoleStartupRenMapBorderClearDescription,
    &moho::REN_MapBorderClear
  );

  CConFunc gCConFunc_ren_ShowSkeletons(
    "ren_ShowSkeletons",
    kConsoleStartupRenShowSkeletonsDescription,
    [](const fa::vector<fa::string>&) {
      moho::REN_ShowSkeletons();
    }
  );

  CConFunc gCConFunc_timestamp("timestamp", kConsoleStartupTimestampDescription, [](const fa::vector<fa::string>&) {
    moho::PrintExecutableTimestampToConsole();
  });

  CConFunc gCConFunc_SC_CreateEntityDialog(
    "SC_CreateEntityDialog",
    kConsoleStartupSCCreateEntityDialogDescription,
    [](const fa::vector<fa::string>&) {
      moho::funcl_SC_CreateEntityDialog();
    }
  );

  CConFunc gCConFunc_quit("quit", kConsoleStartupQuitDescription, &moho::CON_WLD_RequestEndSession);

  CConFunc gCConFunc_WLD_IncreaseSimRate(
    "WLD_IncreaseSimRate",
    kConsoleStartupWLDIncreaseSimRateDescription,
    [](const fa::vector<fa::string>&) {
      moho::WLD_IncreaseSimRate();
    }
  );

  CConFunc gCConFunc_WLD_DecreaseSimRate(
    "WLD_DecreaseSimRate",
    kConsoleStartupWLDDecreaseSimRateDescription,
    [](const fa::vector<fa::string>&) {
      moho::WLD_DecreaseSimRate();
    }
  );

  CConFunc gCConFunc_WLD_ResetSimRate(
    "WLD_ResetSimRate",
    kConsoleStartupWLDResetSimRateDescription,
    [](const fa::vector<fa::string>&) {
      moho::WLD_ResetSimRate();
    }
  );

  CConFunc gCConFunc_wld_ClientDebugDump(
    "wld_ClientDebugDump",
    kConsoleStartupWldClientDebugDumpDescription,
    &moho::CON_WLD_ClientDebugDump
  );

  extern float ren_ShadowBias;

  TConVar<float>
    gTConVar_ren_ShadowBias("ren_ShadowBias", kConsoleStartupRenShadowBiasDescription, &moho::ren_ShadowBias);

  CConFunc gCConFunc_PathDebug("PathDebug", kConsoleStartupPathDebugDescription, &moho::CON_PathDebug);

  CConFunc gCConFunc_UI_DumpControlsUnderCursor(
    "UI_DumpControlsUnderCursor",
    kConsoleStartupUIDumpControlsUnderCursorDescription,
    &moho::UI_DumpControlsUnderCursor
  );

} // namespace moho

namespace
{
  CConFunc gCConFunc_LUA("LUA", kConsoleStartupConLuaDescription, &moho::CON_LUA);

  CConFunc gCConFunc_ExecutePasteBuffer(
    "ExecutePasteBuffer",
    kConsoleStartupConExecutePasteBufferDescription,
    [](const fa::vector<fa::string>&) {
      moho::CON_ExecutePasteBuffer();
    }
  );

  CConFunc gCConFunc_UI_ResetView("UI_ResetView", kConsoleStartupConUiResetViewDescription, &moho::UI_ResetView);

  CConFunc gCConFunc_IN_BindKey("IN_BindKey", kConsoleStartupConInBindKeyDescription, &moho::IN_BindKey);

  CConFunc gCConFunc_IN_DumpKeyBindings(
    "IN_DumpKeyBindings",
    kConsoleStartupConInDumpKeyBindingsDescription,
    &moho::IN_DumpKeyBindings
  );

  CConFunc gCConFunc_IN_SetKeyName("IN_SetKeyName", kConsoleStartupConInSetKeyNameDescription, &moho::IN_SetKeyName);

  CConFunc
    gCConFunc_IN_DumpKeyNames("IN_DumpKeyNames", kConsoleStartupConInDumpKeyNamesDescription, &moho::IN_DumpKeyNames);

  CConFunc gCConFunc_d3d_AntiAliasingSamples(
    "d3d_AntiAliasingSamples",
    kConsoleStartupConD3DAntiAliasingSamplesDescription,
    &CD3DEffect::CON_d3d_AntiAliasingSamples
  );

  CConFunc gCConFunc_ren_MipSkipLevels(
    "ren_MipSkipLevels",
    kConsoleStartupConRenMipSkipLevelsDescription,
    &CON_ren_MipSkipLevels
  );

  CConFunc gCConFunc_DumpPreloadedTextures(
    "DumpPreloadedTextures",
    kConsoleStartupConDumpPreloadedTexturesDescription,
    &CON_DumpPreloadedTextures
  );

  CConFunc gCConFunc_StartCommandMode(
    "StartCommandMode",
    kConsoleStartupConStartCommandModeDescription,
    &CON_StartCommandMode
  );

  CConFunc gCConFunc_DebugGenerateBuildTemplateFromSelection(
    "DebugGenerateBuildTemplateFromSelection",
    kConsoleStartupConDebugGenerateBuildTemplateDescription,
    &CON_DebugGenerateBuildTemplateFromSelection
  );

  CConFunc gCConFunc_CreateProp("CreateProp", kConsoleStartupConCreatePropDescription, &CON_CreateProp);

  CConFunc gCConFunc_CreateUnit("CreateUnit", kConsoleStartupConCreateUnitDescription, &CON_CreateUnit);

  CConFunc gCConFunc_LotsOfProps("LotsOfProps", kConsoleStartupConLotsOfPropsDescription, &CON_LotsOfProps);

  CConFunc gCConFunc_CopySelectedUnitsToClipboard(
    "CopySelectedUnitsToClipboard",
    kConsoleStartupConCopySelectedUnitsToClipboardDescription,
    &CON_CopySelectedUnitsToClipboard
  );

  CConFunc
    gCConFunc_ProcessInfoPair("ProcessInfoPair", kConsoleStartupConProcessInfoPairDescription, &CON_ProcessInfoPair);

  CConFunc gCConFunc_IssueCommand("IssueCommand", kConsoleStartupConIssueCommandDescription, &CON_IssueCommand);

  CConFunc gCConFunc_mesh_Rebatch("mesh_Rebatch", kConsoleStartupConMeshRebatchDescription, &moho::CON_mesh_Rebatch);

  CConFunc gCConFunc_EFX_CreateEmitterWindow(
    "EFX_CreateEmitterWindow",
    kConsoleStartupConEfxCreateEmitterWindowDescription,
    &moho::EFX_CreateEmitterWindow
  );

  CConFunc gCConFunc_exit("exit", kConsoleStartupConExitDescription, [](const fa::vector<fa::string>&) {
    WIN_AppRequestExit();
  });

  CConFunc gCConFunc_WIN_ToggleLogDialog(
    "WIN_ToggleLogDialog",
    kConsoleStartupConWinToggleLogDialogDescription,
    [](const fa::vector<fa::string>&) {
      WIN_ToggleLogDialog();
    }
  );

  CConFunc gCConFunc_WIN_ShowLogDialog(
    "WIN_ShowLogDialog",
    kConsoleStartupConWinShowLogDialogDescription,
    (&WIN_ShowLogDialog)
  );

  CConFunc gCConFunc_InputBox("InputBox", kConsoleStartupConInputBoxDescription, (&CON_InputBox));

  TConVar<int> gTConVar_graphics_FidelitySupported(
    "graphics_FidelitySupported",
    kConsoleStartupGraphicsFidelitySupportedDescription,
    &moho::graphics_FidelitySupported
  );

  TConVar<int>
    gTConVar_shadow_Fidelity("shadow_Fidelity", kConsoleStartupShadowFidelityDescription, &moho::shadow_Fidelity);

  TConVar<int> gTConVar_shadow_FidelitySupported(
    "shadow_FidelitySupported",
    kConsoleStartupShadowFidelitySupportedDescription,
    &moho::shadow_FidelitySupported
  );

  TConVar<bool>
    gTConVar_d3d_UseRefRast("d3d_UseRefRast", kConsoleStartupD3DUseRefRastDescription, &moho::d3d_UseRefRast);

  TConVar<bool> gTConVar_d3d_ForceSoftwareVP(
    "d3d_ForceSoftwareVP",
    kConsoleStartupD3DForceSoftwareVPDescription,
    &moho::d3d_ForceSoftwareVP
  );

  TConVar<bool>
    gTConVar_d3d_NoPureDevice("d3d_NoPureDevice", kConsoleStartupD3DNoPureDeviceDescription, &moho::d3d_NoPureDevice);

  TConVar<bool> gTConVar_d3d_ForceDirect3DDebugEnabled(
    "d3d_ForceDirect3DDebugEnabled",
    kConsoleStartupD3DForceDirect3DDebugDescription,
    &moho::d3d_ForceDirect3DDebugEnabled
  );

  TConVar<bool> gTConVar_d3d_WindowsCursor(
    "d3d_WindowsCursor",
    kConsoleStartupD3DWindowsCursorDescription,
    &moho::d3d_WindowsCursor
  );

} // namespace

namespace
{
  CConFunc gCConFunc_DebugClearBuildTemplates(
    "DebugClearBuildTemplates",
    kConsoleStartupConDebugClearBuildTemplatesDescription,
    &CON_DebugClearBuildTemplates
  );

  CConFunc gCConFunc_KillSelectedUnits(
    "KillSelectedUnits",
    kConsoleStartupConKillSelectedUnitsDescription,
    &CON_KillSelectedUnits
  );

  CConFunc gCConFunc_DestroySelectedUnits(
    "DestroySelectedUnits",
    kConsoleStartupConDestroySelectedUnitsDescription,
    &CON_DestroySelectedUnits
  );

  CConFunc gCConFunc_AddSplat("AddSplat", kConsoleStartupConAddSplatDescription, &CON_AddSplat);

  CConFunc gCConFunc_UI_TrackUnit("UI_TrackUnit", kConsoleStartupConUITrackUnitDescription, &UI_TrackUnit);

  CConFunc gCConFunc_RenameUnit("RenameUnit", kConsoleStartupConRenameUnitDescription, &RenameUnit);

  CConFunc gCConFunc_SkipUIChecks("SkipUIChecks", kConsoleStartupSkipUIChecksDescription, &moho::SkipUIChecks);

  CConFunc
    gCConFunc_WLD_RestartBeat("WLD_RestartBeat", kConsoleStartupWLDRestartBeatDescription, &moho::WLD_RestartBeat);

  CConFunc gCConFunc_WLD_SingleStep("WLD_SingleStep", kConsoleStartupWLDSingleStepDescription, &moho::WLD_SingleStep);

  CConFunc gCConFunc_WLD_GameSpeed("WLD_GameSpeed", kConsoleStartupWLDGameSpeedDescription, &moho::WLD_GameSpeed);

  CConFunc gCConFunc_DoSimCommand("DoSimCommand", kConsoleStartupDoSimCommandDescription, &moho::DoSimCommand);

} // namespace

namespace
{
  CConFunc
    gCConFunc_WLD_AdvanceBeat("WLD_AdvanceBeat", kConsoleStartupWLDAdvanceBeatDescription, &moho::WLD_AdvanceBeat);

  CConFunc gCConFunc_FindUnit("FindUnit", kConsoleStartupConFindUnitDescription, &moho::CON_FindUnit);

  CConFunc gCConFunc_SC_LuaDebugger("SC_LuaDebugger", kConsoleStartupSCLuaDebuggerDescription, &moho::SC_LuaDebugger);

} // namespace

// Moved from moho/animation/CAniSkel.cpp and CConCommand.cpp (plan WPL.4): the
// ANI_DumpSkeleton console command, which prints the user selection's skeleton.
namespace
{
  /**
   * Recursive, indented bone-hierarchy printer for `ANI_DumpSkeleton`. Walks `children` in order; for each stored bone
   * pointer.
   */
  void PrintAniSkeletonBoneHierarchy(
    const fa::set<const moho::SAniSkelBone*>& children,
    const std::uint32_t indent,
    fa::map<const moho::SAniSkelBone*, fa::set<const moho::SAniSkelBone*>>& dedupTree
  )
  {
    for (const moho::SAniSkelBone* const bone : children) {
      const moho::VTransform& transform = bone->mLocalTransform;

      const std::size_t nameLength = std::strlen(bone->mBoneName);
      const int rawPadWidth = 50 - static_cast<int>(nameLength) - static_cast<int>(indent);
      const std::size_t namePadWidth = static_cast<std::size_t>(rawPadWidth > 2 ? rawPadWidth : 2);

      fa::string indentPad;
      (void)indentPad.assign(static_cast<std::size_t>(indent), ' ');
      fa::string namePad;
      (void)namePad.assign(namePadWidth, ' ');

      const fa::string line = scfa::STR_Printf(
        "%s%s%sp=<%5.2f,%5.2f,%5.2f> q=<%5.2f,%5.2f,%5.2f,%5.2f>",
        indentPad.c_str(),
        bone->mBoneName,
        namePad.c_str(),
        transform.pos_.x,
        transform.pos_.y,
        transform.pos_.z,
        transform.orient_.x,
        transform.orient_.y,
        transform.orient_.z,
        transform.orient_.w
      );

      moho::CON_Printf("%s", line.c_str());
      scfa::Logf("%s", line.c_str());

      PrintAniSkeletonBoneHierarchy(dedupTree[bone], indent + 2u, dedupTree);
    }
  }
} // namespace

namespace moho
{
  /**
   * The active world session (`moho::sWldSession`). The global has no owning
   * header in this tree yet, so it is declared here where it is used, matching
   * the established pattern (Cartographic.cpp, WxRuntimeTypes.cpp).
   */
  extern CWldSession* sWldSession;

  /**
   * The `ANI_DumpSkeleton` console command. Resolves the current selection's first live unit, prints its animation
   * skeleton's bone hierarchy (indented, parent-then-children) through both the console and the log.
   */
  void ANI_DumpSkeleton()
  {
    WeakSet<UserUnit> selection;
    // Reads the global session and calls straight through with no null check -
    // reproduced as-is.
    WLD_GetActiveSession()->GetSelectionUnits(selection);

    UserEntity* selectedEntity = nullptr;
    if (!selection.Empty()) {
      selectedEntity = *selection.begin();
    }

    if (selectedEntity == nullptr) {
      CON_Printf("There is no selected unit.");
      return;
    }

    CAniPose* const pose = selectedEntity->mPoseSecondary.get();

    const CAniSkel* skel;
    {
      const std::shared_ptr<const CAniSkel> skelHandle = pose->GetSkeleton();
      skel = skelHandle.get();
    }

    fa::map<const SAniSkelBone*, fa::set<const SAniSkelBone*>> dedupTree;
    for (const SAniSkelBone& bone : skel->mBones) {
      const SAniSkelBone* const parentBone = skel->GetBone(static_cast<std::uint32_t>(bone.mParentBoneIndex));
      (void)dedupTree[parentBone].insert(&bone);
    }

    PrintAniSkeletonBoneHierarchy(dedupTree[nullptr], 0u, dedupTree);
  }
} // namespace moho

namespace
{
  /// Help text of the `ANI_DumpSkeleton` console command.
  constexpr const char* kConsoleStartupConAniDumpSkeletonDescription = "Dump the skeleton for the selected entity";

  CConFunc gCConFunc_ANI_DumpSkeleton(
    "ANI_DumpSkeleton",
    kConsoleStartupConAniDumpSkeletonDescription,
    [](const fa::vector<fa::string>&) {
      moho::ANI_DumpSkeleton();
    }
  );
} // namespace

namespace moho
{
  void ShowStats(
    const fa::vector<fa::string>& args
  )
  {
    CUIManager* const uiManager = g_UIManager;
    if (!uiManager || uiManager->mFrames.Empty() || !uiManager->mFrames[0]) {
      return;
    }

    LuaPlus::LuaState* const state = uiManager->mLuaState;
    LuaPlus::LuaObject moduleObject = SCR_Import(state, "/lua/debug/EngineStats.lua");
    if (!moduleObject.IsTable()) {
      LuaPlus::LuaState::Error(state, "could not load the \"/lua/debug/EngineStats.lua\" module");
    }

    fa::string mode = "all";
    if (args.size() > 1u) {
      if (const fa::string* const requestedMode = ConCommandArg(args, 1u); requestedMode != nullptr) {
        mode.assign(*requestedMode, 0, fa::string::npos);
      }
    }

    LuaPlus::LuaObject toggleFunction = moduleObject.GetByName("Toggle");
    LuaPlus::LuaFunction<void> toggleCallable(toggleFunction);
    toggleCallable(mode.c_str());
  }

  void ShowArmyStats(
    const fa::vector<fa::string>& args
  )
  {
    CUIManager* const uiManager = g_UIManager;
    if (!uiManager || uiManager->mFrames.Empty() || !uiManager->mFrames[0]) {
      return;
    }

    CWldSession* const session = WLD_GetActiveSession();
    if (!session) {
      return;
    }

    UserArmy* const focusArmy = session->GetFocusUserArmy();
    if (!focusArmy) {
      return;
    }

    LuaPlus::LuaState* const state = uiManager->mLuaState;
    LuaPlus::LuaObject moduleObject = SCR_Import(state, "/lua/debug/ArmyStats.lua");
    if (!moduleObject.IsTable()) {
      LuaPlus::LuaState::Error(state, "could not load the \"/lua/debug/ArmyStats.lua\" module");
    }

    int armyIndex = static_cast<int>(focusArmy->mArmyIndex);
    if (args.size() > 1u) {
      if (const fa::string* const requestedArmy = ConCommandArg(args, 1u); requestedArmy != nullptr) {
        armyIndex = std::atoi(requestedArmy->c_str());
      }
    }

    fa::string mode = "all";
    if (args.size() > 2u) {
      if (const fa::string* const requestedMode = ConCommandArg(args, 2u); requestedMode != nullptr) {
        mode.assign(*requestedMode, 0, fa::string::npos);
      }
    }

    LuaPlus::LuaObject showFunction = moduleObject.GetByName("Show");
    LuaPlus::LuaFunction<void> showCallable(showFunction);
    showCallable(armyIndex, mode.c_str());
  }

} // namespace moho

namespace moho
{
  CConFunc gCConFunc_ShowArmyStats("ShowArmyStats", kConsoleStartupShowArmyStatsDescription, &moho::ShowArmyStats);

  CConFunc gCConFunc_ShowStats("ShowStats", kConsoleStartupShowStatsDescription, &moho::ShowStats);

  /**
   * Added in our engine implementation: planned factory ghost selection and pre-orders
   * switch.
   * Default: false (0). Allows selecting planned factories under construction
   * to queue production orders, set rally points, and toggle repeat build ahead of time.
   */
  bool ui_FactoryPreOrders = false;

  bool IsFactoryPreOrdersEnabled()
  {
    return ui_FactoryPreOrders;
  }

  void SetFactoryPreOrdersEnabled(
    const bool enabled
  )
  {
    ui_FactoryPreOrders = enabled;
  }

} // namespace moho

namespace
{
  constexpr const char* kConsoleStartupUIFactoryPreOrdersDescription =
    "Allow selecting planned factories under construction to queue production orders and set rally points ahead of "
    "time";

  TConVar<bool> gTConVar_ui_FactoryPreOrders(
    "ui_FactoryPreOrders",
    kConsoleStartupUIFactoryPreOrdersDescription,
    &moho::ui_FactoryPreOrders
  );
} // namespace
