// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "moho/sim/FafGameVersionNumber.h"

namespace LuaPlus
{
  class LuaObject;
}

namespace moho
{
  struct SWldSessionInfo;

  /**
   * `lua/version.lua` `GetVersion()` returns the same number, `GetEngineVersion` reports it as
   * "1.5.<version>", and the replay header carries it as "Supreme Commander v1.50.<version>".
   *
   * FAF ships its engine fixes (FAForever/FA-Binary-Patches) as a new exe with a game release, so
   * one game version always means one set of patches. A replay plays with the patches of the
   * version that recorded it; a live or single-player game plays with those of the game data in
   * use (`/lua/version.lua`), which the FAF client gives every player of a game in the same
   * version, together with the exe of that version.
   */
  inline constexpr int kFafGameVersionOldestSupported = SCFA_FAF_GAME_VERSION_OLDEST;
  /// The newest game version whose engine patches this engine carries; set in FafGameVersionNumber.h.
  inline constexpr int kFafGameVersionLatest = SCFA_FAF_GAME_VERSION_LATEST;

  /**
   * Simulation behaviour that FA-Binary-Patches changed after game version 3835. Each entry is on
   * from the game version whose exe first carried it (see `FafGameVersion.cpp`).
   */
  enum class EScfaSimFix : std::uint8_t
  {
    AimLeadOncePerTick = 0,         ///< #143: no velocity lead on a target that already moved this tick (3836)
    TargetPointCollisionCentre = 1, ///< #145/#157: unit with no target bones is aimed at its collision centre (3836)
    ProjectileImpactBelowZero = 2,  ///< #154: a projectile below height 0 impacts (3840)
    RefuelUndockAboveMaxHealth = 3, ///< #169: aircraft undock when health >= max health (3840)
    ShieldRepair = 4,               ///< #175: shield repair scales with resources, and needs the shield on (3840)
    ProjectileMapEdgeCollision = 5, ///< #180: terrain extends past the map edge; replaces #154 (3841)
    /// Engine feature, not an FA-Binary-Patches one: a map's `ScenarioInfo.WaterBodies` add water levels
    /// besides its sea (.plans/water-levels/PLAN.md). In no release yet: on only by `sim_FixWaterBodies`.
    WaterBodies = 6,
    /// Engine feature, experimental: flow-field pathing (moho/path/FlowField.h). On for a session whose launch says
    /// so (`SCFA_LaunchHasFlowField`), which every player's must; `sim_FixFlowFieldPathing` forces it for tests.
    FlowFieldPathing = 7,
    /// Engine feature: a water body with a `River` (a sloped surface along a centreline, falls that block
    /// movement, docs/modding/RIVERS.md). Needs `WaterBodies`. In no release yet: on only by `sim_FixRivers`.
    /// Off, a river body with an `Elevation` is a flat lake and one without is skipped.
    WaterRivers = 8,
    /// Engine feature: an engineer told to assist a unit that doesn't move, already in build range of it, works from
    /// where it stands: no walk to a spot by a factory first, and none while there is nothing to assist. On for a
    /// session whose launch says so (`kScfaInstantAssistOption`); `sim_FixInstantAssist` forces it for tests.
    InstantAssist = 9,
    /// FA-Binary-Patches #179: `UnitWeapon::CanFire` checks the weapon's own fire lock (`UnitWeapon:SetWeaponBusy`)
    /// instead of the unit's busy state, so one weapon's firing cycle no longer holds its siblings. In no release yet:
    /// on only by `sim_FixPerWeaponBusy`.
    PerWeaponBusy = 10,
    /// A fix of our own: a paused missile launcher loads the missile that units assisting it have finished
    /// (`CAiSiloBuildImpl::SiloTick`). In the original it stays at 100 % until the launcher goes on. In every new game
    /// that records its fixes.
    SiloLoadsWhilePaused = 11,
    /// Engine feature: the units of a player the lobby host gave an income bonus produce that much more mass and energy
    /// (`SCFA_SessionResourceBonus`). On for a session whose launch says so (`kScfaHandicapOption`).
    ResourceBonus = 12,
    /// Engine feature: an engineer builds from as far away as it can reach, where it reaches as many of its queued
    /// buildings as it can, instead of walking up to the next one (moho/unit/tasks/BuildReach.h). On for a session
    /// whose launch says so (`kScfaBuildFromReachOption`); `sim_FixBuildFromReach` forces it for tests.
    BuildFromReach = 13,
    Count = 14,
  };

  /// `SScfaSimFixInfo::mFirstGameVersion` of a fix no FAF release carries yet: on only by its switch.
  inline constexpr int kFafGameVersionUnreleased = 0x7FFFFFFF;

  /**
   * Added in our engine implementation (#712): `SScfaSimFixInfo::mFirstGameVersion` of a fix that is on in every new
   * game that records its fixes (`kScfaSimFixesOption`), whatever its game version, and off in one that doesn't.
   */
  inline constexpr int kFafGameVersionRecordedGames = 0x7FFFFFFE;

  /**
   * Added in our engine implementation (#712): the key in a launch's `ScenarioInfo.Options` that names the sim fixes
   * the game plays with, comma-separated (`SCFA_SimFixNames`). A launch with it plays with exactly those; one without
   * it (older replays, games with a player on FAF's own exe) takes them from its game version.
   */
  inline constexpr const char* kScfaSimFixesOption = "ScfaSimFixes";

  /// Fixes active in the current session, one bit per `EScfaSimFix`; set by `SCFA_BeginSession`.
  extern std::uint32_t gScfaSessionSimFixes;

  /**
   * Whether one FA-Binary-Patches simulation fix applies to the current session. Constant for the
   * whole session, so every client and every replay run of one game takes the same branch.
   */
  [[nodiscard]] inline bool SCFA_IsSimFixActive(
    const EScfaSimFix fix
  ) noexcept
  {
    return (gScfaSessionSimFixes & (1u << static_cast<std::uint32_t>(fix))) != 0u;
  }

  /// The game version the current session runs as.
  [[nodiscard]] int SCFA_GetSessionGameVersion() noexcept;

  /**
   * Remembers the game version a replay was recorded with; the next replay session that begins
   * plays with it. Called by `VCR_SetupReplaySession` after reading the header.
   */
  void SCFA_SetReplayGameVersion(int gameVersion) noexcept;

  /// Added in our engine implementation (player handicap): one player's income bonus in the current session, in
  /// percent.
  struct SScfaResourceBonus
  {
    std::string player;
    int percent = 0;
  };

  /// Added in our engine implementation (issue #779): what a session's begin and a replay's setup set, for a sim run
  /// beside the game's (the sim-speed probe) to put back after it.
  struct SScfaSessionState
  {
    int sessionGameVersion;
    int replayGameVersion;
    std::uint32_t simFixes;
    std::vector<SScfaResourceBonus> resourceBonuses;
  };

  [[nodiscard]] SScfaSessionState SCFA_SaveSessionState();
  void SCFA_RestoreSessionState(const SScfaSessionState& state);

  /**
   * Fixes the game version and the active simulation fixes for a session that is about to create its sim: the recorded
   * version for a replay, the game data's version otherwise (`SCFA_GetGameDataVersion`).
   */
  void SCFA_BeginSession(bool isReplay, std::string_view scenarioInfoText = {});

  /**
   * Added in our engine implementation (flow-field pathing): the key in a launch's `ScenarioInfo.Options` that says
   * the game plays with flow-field pathing. Stamped by the launch (`SCFA_StampLaunchOptions`), so the replay header
   * carries it too.
   */
  inline constexpr const char* kScfaFlowFieldOption = "FafFlowFieldPathing";

  /// Whether this build has flow-field pathing at all (the `SCFA_FLOWFIELD_PATHING` build option).
  [[nodiscard]] constexpr bool SCFA_FlowFieldBuilt() noexcept
  {
#if defined(SCFA_FLOWFIELD_PATHING) && SCFA_FLOWFIELD_PATHING
    return true;
#else
    return false;
#endif
  }

  /// The player's switch `path_FlowField`: whether the next game this client sets up plays with flow fields.
  [[nodiscard]] bool SCFA_FlowFieldWanted() noexcept;

  /**
   * Whether this session's flow-field pathing was forced by `sim_FixFlowFieldPathing` (tests, headless replays) rather
   * than taken from the game's launch.
   */
  [[nodiscard]] bool SCFA_FlowFieldTestSwitches() noexcept;

  /**
   * Whether the serialized `ScenarioInfo` of a launch (`LaunchInfoBase::mScenarioInfo`) says flow-field pathing:
   * `Options.FafFlowFieldPathing` is true. Reads the text without a Lua state.
   */
  [[nodiscard]] bool SCFA_LaunchHasFlowField(std::string_view scenarioInfoText) noexcept;

  /**
   * Added in our engine implementation (instant assist): the lobby option in a launch's `ScenarioInfo.Options` that
   * turns `EScfaSimFix::InstantAssist` on ('On'). The lobby starts such a game only when every player announces the
   * feature (`EPeerFeature::InstantAssist`).
   */
  inline constexpr const char* kScfaInstantAssistOption = "FafInstantAssist";

  /**
   * Added in our engine implementation (player handicap): the lobby option in a launch's `ScenarioInfo.Options` that
   * turns `EScfaSimFix::ResourceBonus` on ('On'). The lobby starts such a game only when every player announces the
   * feature (`EPeerFeature::ResourceBonus`).
   */
  inline constexpr const char* kScfaHandicapOption = "ScfaPlayerHandicap";

  /// The income bonuses of such a game, in the same options: a table of player name to percent.
  inline constexpr const char* kScfaResourceBonusOption = "ScfaResourceBonus";

  /// The largest income bonus a launch can give, in percent; a larger one counts as this.
  inline constexpr int kScfaResourceBonusMax = 100;

  /**
   * The income bonus in percent the current session's launch gives the player of that name; 0 for everyone else, and
   * for everyone in a session without `EScfaSimFix::ResourceBonus`. Set by `SCFA_BeginSession`.
   */
  [[nodiscard]] int SCFA_SessionResourceBonus(std::string_view playerName) noexcept;

  /**
   * Added in our engine implementation: the lobby option that turns `EScfaSimFix::BuildFromReach` on ('On'), under the
   * same rule (`EPeerFeature::BuildFromReach`).
   */
  inline constexpr const char* kScfaBuildFromReachOption = "ScfaBuildFromReach";

  /**
   * Whether the serialized `ScenarioInfo` of a launch has `Options[key]` on: true, or the text "On" / "true" (any
   * case), as a lobby option's value key is. Reads the text without a Lua state when the key isn't in it.
   */
  [[nodiscard]] bool SCFA_LaunchOptionOn(std::string_view scenarioInfoText, const char* key) noexcept;

  /// Added in our engine implementation (#712): the fixes' names, comma-separated, in `EScfaSimFix` order.
  [[nodiscard]] std::string SCFA_SimFixNames(std::uint32_t fixes);

  /**
   * Added in our engine implementation (#712): the fixes a `SCFA_SimFixNames` text names. Names this build doesn't
   * know go to `unknown`, comma-separated; an empty text is no fixes.
   */
  [[nodiscard]] std::uint32_t SCFA_ParseSimFixNames(std::string_view text, std::string& unknown);

  /**
   * Added in our engine implementation (#712): the fixes a new game this client starts with `options` (the launch's
   * `ScenarioInfo.Options`) plays with: the game data's version, the launch's own options and the `sim_Fix*` switches.
   */
  [[nodiscard]] std::uint32_t SCFA_NewGameSimFixes(const LuaPlus::LuaObject& options);

  /// Added in our engine implementation (#712): writes `SCFA_NewGameSimFixes` into `options[kScfaSimFixesOption]`.
  void SCFA_RecordSimFixes(LuaPlus::LuaObject& options);

  /// The serialized `ScenarioInfo` of a session's launch, for `SCFA_BeginSession`; empty when it has none.
  [[nodiscard]] std::string_view SCFA_SessionScenarioText(const SWldSessionInfo& sessionInfo) noexcept;

  /** The game version of the mounted game data: `Version` in `/lua/version.lua`, as FAF's `GetVersion()` returns it. */
  [[nodiscard]] int SCFA_GetGameDataVersion();

  /**
   * Reads `local Version = "3839"` (either quote) out of the text of FAF's `lua/version.lua`;
   * 0 when there is no such line.
   */
  [[nodiscard]] int SCFA_ParseLuaVersionFile(std::string_view text) noexcept;

  /**
   * Reads the game version out of a replay header string ("Supreme Commander v1.50.3840"); 0 when
   * the string has another form.
   */
  [[nodiscard]] int SCFA_ParseReplayGameVersion(std::string_view header) noexcept;

  /**
   * Added in our engine implementation (issue #535): whether a replay name is a live stream, a game watched
   * while it is played (`gpgnet://<host>/<path>`, the scheme's case ignored), rather than a file.
   */
  [[nodiscard]] bool SCFA_IsLiveReplayStream(std::string_view name) noexcept;

  /**
   * Added in our engine implementation (issue #535): why a live stream recorded on FAF game version `streamVersion`
   * can't be watched on game data of version `dataVersion` (`SCFA_GetGameDataVersion`).
   */
  [[nodiscard]] std::string SCFA_LiveStreamDataMismatch(int streamVersion, int dataVersion);
} // namespace moho
