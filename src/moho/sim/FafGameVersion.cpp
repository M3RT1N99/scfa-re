// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
#include "moho/ai/NavRangeStop.h"
#include "moho/sim/FafGameVersion.h"

#include <array>
#include <memory>
#include <charconv>
#include <cstddef>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include "scfa/core/utils/Logging.h"
#include "lua/LuaObject.h"
#include "lua/LuaTableIterator.h"
#include "moho/lua/SCR_String.h"
#include "moho/misc/LaunchInfoBase.h"
#include "moho/sim/WldSessionInfo.h"
#include "moho/console/CConCommand.h"
#include "moho/misc/FileWaitHandleSet.h"
#include "moho/sim/CVFSImpl.h"

namespace moho
{
  // Flow-field pathing and the lobby's options are never on before a session says so (no game had them by default).
  std::uint32_t gScfaSessionSimFixes =
    ~((1u << static_cast<std::uint32_t>(EScfaSimFix::FlowFieldPathing)) |
      (1u << static_cast<std::uint32_t>(EScfaSimFix::InstantAssist)) |
      (1u << static_cast<std::uint32_t>(EScfaSimFix::ResourceBonus)) |
      (1u << static_cast<std::uint32_t>(EScfaSimFix::BuildFromReach)));

  namespace
  {
    /**
     * Added in our engine implementation: the game version a session runs as. 0 follows the
     * session (the recorded version for a replay, the game data's version for everything else);
     * any other value is used instead. Read when a session begins. In a multiplayer game every
     * client must use the same value.
     */
    int sim_FafGameVersion = 0;

    TConVar<int> gTConVar_sim_FafGameVersion(
      "sim_FafGameVersion",
      "FAF game version the next session runs as (0: the replay's recorded version, else the game data's "
      "/lua/version.lua). Every client of a multiplayer game must use the same value.",
      &sim_FafGameVersion
    );

    // One switch per fix: -1 follows the game version, 0 forces the 3835 behaviour, 1 forces the
    // fix. Read when a session begins, so a change takes effect with the next game.
    int sim_FixAimLeadOncePerTick = -1;
    int sim_FixTargetPointCollisionCentre = -1;
    int sim_FixProjectileImpactBelowZero = -1;
    int sim_FixRefuelUndockAboveMaxHealth = -1;
    int sim_FixShieldRepair = -1;
    int sim_FixProjectileMapEdgeCollision = -1;
    int sim_FixWaterBodies = -1;
    int sim_FixFlowFieldPathing = -1;
    int sim_FixRivers = -1;
    int sim_FixInstantAssist = -1;
    int sim_FixPerWeaponBusy = -1;
    int sim_FixSiloLoadsWhilePaused = -1;
    int sim_FixResourceBonus = -1;
    int sim_FixBuildFromReach = -1;

    /**
     * Added in our engine implementation (experimental flow-field pathing): the player's choice for the next game
     * they set up. Read when a lobby or a single-player game starts; the lobby announces it
     * (docs/modding/PEER_FEATURES.md) and refuses to start a game with players who chose otherwise. Local, never read
     * by the sim: the launch carries the choice.
     */
    int path_FlowField = 0;

    TConVar<int> gTConVar_sim_FixAimLeadOncePerTick(
      "sim_FixAimLeadOncePerTick",
      "FA-Binary-Patches #143: no velocity lead on a target that already moved this tick (-1 game version, 0 off, 1 "
      "on).",
      &sim_FixAimLeadOncePerTick
    );
    TConVar<int> gTConVar_sim_FixTargetPointCollisionCentre(
      "sim_FixTargetPointCollisionCentre",
      "FA-Binary-Patches #145/#157: aim at the collision centre of a unit without target bones (-1 game version, 0 "
      "off, 1 on).",
      &sim_FixTargetPointCollisionCentre
    );
    TConVar<int> gTConVar_sim_FixProjectileImpactBelowZero(
      "sim_FixProjectileImpactBelowZero",
      "FA-Binary-Patches #154: a projectile below height 0 impacts (-1 game version, 0 off, 1 on).",
      &sim_FixProjectileImpactBelowZero
    );
    TConVar<int> gTConVar_sim_FixRefuelUndockAboveMaxHealth(
      "sim_FixRefuelUndockAboveMaxHealth",
      "FA-Binary-Patches #169: refuelled aircraft undock once health >= max health (-1 game version, 0 off, 1 on).",
      &sim_FixRefuelUndockAboveMaxHealth
    );
    TConVar<int> gTConVar_sim_FixShieldRepair(
      "sim_FixShieldRepair",
      "FA-Binary-Patches #175: shield repair scales with the builder's resources and needs the shield on (-1 game "
      "version, 0 off, 1 on).",
      &sim_FixShieldRepair
    );
    TConVar<int> gTConVar_sim_FixProjectileMapEdgeCollision(
      "sim_FixProjectileMapEdgeCollision",
      "FA-Binary-Patches #180: a surface-colliding projectile outside the map hits the terrain extended from the "
      "nearest map edge, instead of #154's impact below height 0 (-1 game version, from 3841; 0 off, 1 on).",
      &sim_FixProjectileMapEdgeCollision
    );
    TConVar<int> gTConVar_path_FlowField(
      "path_FlowField",
      "Experimental flow-field pathing for the next game you host, join or start (0 off, 1 on). Every player of a "
      "game must have the same value: the lobby will not start a game otherwise.",
      &path_FlowField
    );
    TConVar<int> gTConVar_sim_FixFlowFieldPathing(
      "sim_FixFlowFieldPathing",
      "Flow-field pathing for the next session, for tests (-1 as the game's launch says, 0 off, 1 on). A replay "
      "played with another value than it was recorded with desyncs.",
      &sim_FixFlowFieldPathing
    );
    TConVar<int> gTConVar_sim_FixWaterBodies(
      "sim_FixWaterBodies",
      "Water bodies: a map's ScenarioInfo.WaterBodies add water levels besides its sea (-1 game version: no release "
      "has it yet, 0 off, 1 on). Every player of a game must use the same value.",
      &sim_FixWaterBodies
    );
    TConVar<int> gTConVar_sim_FixRivers(
      "sim_FixRivers",
      "Rivers: a water body with a River key has a sloped surface along its centreline and falls that block "
      "movement (-1 game version: no release has it yet, 0 off: a flat lake, 1 on). Needs sim_FixWaterBodies. "
      "Every player of a game must use the same value.",
      &sim_FixRivers
    );
    TConVar<int> gTConVar_sim_FixInstantAssist(
      "sim_FixInstantAssist",
      "Instant assist for the next session, for tests (-1 as the game's launch says, 0 off, 1 on): an engineer told to "
      "assist a unit that doesn't move, already in build range of it, works from where it stands. A replay played "
      "with another value than it was recorded with desyncs.",
      &sim_FixInstantAssist
    );
    TConVar<int> gTConVar_sim_FixBuildFromReach(
      "sim_FixBuildFromReach",
      "Building from the edge of the build range for the next session, for tests (-1 as the game's launch says, 0 off, "
      "1 on): an engineer builds from as far away as it can reach, where it reaches as many of its queued buildings "
      "as it can. A replay played with another value than it was recorded with desyncs.",
      &sim_FixBuildFromReach
    );
    TConVar<int> gTConVar_sim_FixPerWeaponBusy(
      "sim_FixPerWeaponBusy",
      "FA-Binary-Patches #179: a weapon fires unless its own fire lock (UnitWeapon:SetWeaponBusy) is set, instead of "
      "while its unit is not busy (-1 game version: no release has it yet, 0 off, 1 on).",
      &sim_FixPerWeaponBusy
    );

    TConVar<int> gTConVar_sim_FixSiloLoadsWhilePaused(
      "sim_FixSiloLoadsWhilePaused",
      "A paused missile launcher loads the missile that units assisting it have finished (-1 on in every game that "
      "records its sim fixes, 0 off, 1 on). Every player of a game must use the same value.",
      &sim_FixSiloLoadsWhilePaused
    );
    TConVar<int> gTConVar_sim_FixResourceBonus(
      "sim_FixResourceBonus",
      "Player handicap for the next session, for tests (-1 as the game's launch says, 0 off, 1 on): the income bonuses "
      "the launch names apply. A replay played with another value than it was recorded with desyncs.",
      &sim_FixResourceBonus
    );

    struct SScfaSimFixInfo
    {
      const char* mName;       ///< console variable
      const char* mRecordName; ///< its name in a launch's `kScfaSimFixesOption`; never changes
      int mFirstGameVersion;   ///< first FAF game version whose exe carries the fix
      const int* mSwitch;      ///< -1 / 0 / 1
    };

    // Game versions from the FAForever/fa changelogs: 3836 (2026-05-16) shipped #143, #145 and
    // #157; 3840 (2026-10-20) shipped every engine patch merged since, #154, #169 and #175 among
    // them. 3837..3839 changed only Lua. 3841 (2026-11-13) shipped #180, the one engine patch
    // merged after 3840's exe. Without it, 3841 replays 28115815 and 28115876 give the checksum of
    // the one client that desynced live (beat 2400, beat 6050); with it, the other eleven
    // players' checksum. A patch no release carries yet
    // gets kFafGameVersionUnreleased; when a release ships it, put that game version here and
    // raise SCFA_FAF_GAME_VERSION_LATEST (FafGameVersionNumber.h). A fix of our own that new games
    // should play with before any release gets kFafGameVersionRecordedGames: every game that records
    // its fixes has it, and replays play it back from that record.
    const std::array<SScfaSimFixInfo, static_cast<std::size_t>(EScfaSimFix::Count)> kScfaSimFixes{{
      {"sim_FixAimLeadOncePerTick", "AimLeadOncePerTick", 3836, &sim_FixAimLeadOncePerTick},
      {"sim_FixTargetPointCollisionCentre", "TargetPointCollisionCentre", 3836, &sim_FixTargetPointCollisionCentre},
      {"sim_FixProjectileImpactBelowZero", "ProjectileImpactBelowZero", 3840, &sim_FixProjectileImpactBelowZero},
      {"sim_FixRefuelUndockAboveMaxHealth", "RefuelUndockAboveMaxHealth", 3840, &sim_FixRefuelUndockAboveMaxHealth},
      {"sim_FixShieldRepair", "ShieldRepair", 3840, &sim_FixShieldRepair},
      {"sim_FixProjectileMapEdgeCollision", "ProjectileMapEdgeCollision", 3841, &sim_FixProjectileMapEdgeCollision},
      {"sim_FixWaterBodies", "WaterBodies", kFafGameVersionUnreleased, &sim_FixWaterBodies},
      // On by the launch's stamp, below, never by a game version.
      {"sim_FixFlowFieldPathing", "FlowFieldPathing", kFafGameVersionUnreleased, &sim_FixFlowFieldPathing},
      {"sim_FixRivers", "WaterRivers", kFafGameVersionUnreleased, &sim_FixRivers},
      // On by the launch's lobby option, below, never by a game version.
      {"sim_FixInstantAssist", "InstantAssist", kFafGameVersionUnreleased, &sim_FixInstantAssist},
      {"sim_FixPerWeaponBusy", "PerWeaponBusy", kFafGameVersionUnreleased, &sim_FixPerWeaponBusy},
      {"sim_FixSiloLoadsWhilePaused",
       "SiloLoadsWhilePaused",
       kFafGameVersionRecordedGames,
       &sim_FixSiloLoadsWhilePaused},
      // On by the launch's lobby option, below, never by a game version.
      {"sim_FixResourceBonus", "ResourceBonus", kFafGameVersionUnreleased, &sim_FixResourceBonus},
      {"sim_FixBuildFromReach", "BuildFromReach", kFafGameVersionUnreleased, &sim_FixBuildFromReach},
    }};

    /// What a game's fixes follow when its launch doesn't name them.
    struct SSimFixInputs
    {
      int gameVersion = 0;
      bool flowField = false;
      bool instantAssist = false;
      bool resourceBonus = false;
      bool buildFromReach = false;
      bool recorded = false; ///< the launch records its fixes (`kFafGameVersionRecordedGames` fixes are on)
    };

    /// `fixes` with the `sim_Fix*` switches applied; `forced` lists the switches that are set.
    std::uint32_t ApplySimFixSwitches(
      std::uint32_t fixes,
      std::string& forced
    )
    {
      for (std::size_t index = 0; index < kScfaSimFixes.size(); ++index) {
        const SScfaSimFixInfo& fix = kScfaSimFixes[index];
        if (*fix.mSwitch < 0) {
          continue;
        }
        forced += ' ';
        forced += fix.mName;
        forced += *fix.mSwitch != 0 ? "=1" : "=0";
        fixes = *fix.mSwitch != 0 ? fixes | (1u << index) : fixes & ~(1u << index);
      }
      if (!SCFA_FlowFieldBuilt()) {
        fixes &= ~(1u << static_cast<std::uint32_t>(EScfaSimFix::FlowFieldPathing));
      }
      return fixes;
    }

    /// The fixes `inputs` turn on, before the switches.
    std::uint32_t SimFixesFor(
      const SSimFixInputs& inputs
    )
    {
      std::uint32_t fixes = 0u;
      for (std::size_t index = 0; index < kScfaSimFixes.size(); ++index) {
        const int firstGameVersion = kScfaSimFixes[index].mFirstGameVersion;
        bool active =
          firstGameVersion == kFafGameVersionRecordedGames ? inputs.recorded : inputs.gameVersion >= firstGameVersion;
        if (index == static_cast<std::size_t>(EScfaSimFix::FlowFieldPathing)) {
          active = inputs.flowField;
        }
        if (index == static_cast<std::size_t>(EScfaSimFix::InstantAssist)) {
          active = inputs.instantAssist;
        }
        if (index == static_cast<std::size_t>(EScfaSimFix::ResourceBonus)) {
          active = inputs.resourceBonus;
        }
        if (index == static_cast<std::size_t>(EScfaSimFix::BuildFromReach)) {
          active = inputs.buildFromReach;
        }
        if (active) {
          fixes |= 1u << index;
        }
      }
      return fixes;
    }

    /// A lobby option's value that means on: true, or the text "On" / "true" (any case).
    bool OptionValueOn(
      const LuaPlus::LuaObject& value
    )
    {
      if (value.IsBoolean()) {
        return value.GetBoolean();
      }
      if (!value.IsString()) {
        return false;
      }
      std::string text = value.GetString();
      for (char& letter : text) {
        if (letter >= 'A' && letter <= 'Z') {
          letter = static_cast<char>(letter - 'A' + 'a');
        }
      }
      return text == "on" || text == "true";
    }

    std::vector<SScfaResourceBonus> sSessionResourceBonuses; ///< of the current session, from its launch

    int sSessionGameVersion = kFafGameVersionLatest;
    int sReplayGameVersion = 0;
  } // namespace

  bool SCFA_FlowFieldTestSwitches() noexcept
  {
    return sim_FixFlowFieldPathing >= 0;
  }

  int SCFA_GetSessionGameVersion() noexcept
  {
    return sSessionGameVersion;
  }

  void SCFA_SetReplayGameVersion(
    const int gameVersion
  ) noexcept
  {
    sReplayGameVersion = gameVersion;
  }

  SScfaSessionState SCFA_SaveSessionState()
  {
    return {sSessionGameVersion, sReplayGameVersion, gScfaSessionSimFixes, sSessionResourceBonuses};
  }

  void SCFA_RestoreSessionState(
    const SScfaSessionState& state
  )
  {
    sSessionGameVersion = state.sessionGameVersion;
    sReplayGameVersion = state.replayGameVersion;
    gScfaSessionSimFixes = state.simFixes;
    sSessionResourceBonuses = state.resourceBonuses;
  }

  int SCFA_ParseLuaVersionFile(
    const std::string_view text
  ) noexcept
  {
    constexpr std::string_view kKey = "local Version";
    for (std::size_t at = text.find(kKey); at != std::string_view::npos; at = text.find(kKey, at + 1)) {
      std::string_view rest = text.substr(at + kKey.size());
      const auto skipSpaces = [&rest] {
        while (!rest.empty() && (rest.front() == ' ' || rest.front() == '\t')) {
          rest.remove_prefix(1);
        }
      };
      skipSpaces();
      if (rest.empty() || rest.front() != '=') {
        continue;
      }
      rest.remove_prefix(1);
      skipSpaces();
      if (rest.empty() || (rest.front() != '"' && rest.front() != '\'')) {
        continue;
      }
      const char quote = rest.front();
      rest.remove_prefix(1);
      int gameVersion = 0;
      const auto [last, error] = std::from_chars(rest.data(), rest.data() + rest.size(), gameVersion);
      if (error == std::errc{} && last != rest.data() + rest.size() && *last == quote && gameVersion > 0) {
        return gameVersion;
      }
    }
    return 0;
  }

  int SCFA_GetGameDataVersion()
  {
    fa::string diskPath{};
    if (CVirtualFileSystem* const vfs = DISK_GetVFS(); vfs != nullptr) {
      (void)vfs->FindFile(&diskPath, "/lua/version.lua", nullptr);
    }
    if (!diskPath.empty()) {
      const scfa::MemBuffer<const char> text = DISK_MemoryMapFile(diskPath.c_str());
      if (text.mBegin != nullptr) {
        const int gameVersion =
          SCFA_ParseLuaVersionFile(std::string_view(text.mBegin, static_cast<std::size_t>(text.mEnd - text.mBegin)));
        if (gameVersion != 0) {
          return gameVersion;
        }
      }
    }
    return kFafGameVersionOldestSupported;
  }

  bool SCFA_FlowFieldWanted() noexcept
  {
    return SCFA_FlowFieldBuilt() && path_FlowField != 0;
  }

  namespace
  {
    /// `Options[key]` of a serialized `ScenarioInfo` in a Lua state of its own; nil when there is none.
    template <typename Check>
    bool LaunchOptionMatches(
      const std::string_view scenarioInfoText,
      const char* const key,
      const Check& check
    ) noexcept
    {
      // The text is a Lua byte stream (`SCR_ToString`); its strings are stored as they are. Without the key's bytes
      // there is nothing to decode, so a game without the option never makes a Lua state here.
      if (scenarioInfoText.find(key) == std::string_view::npos) {
        return false;
      }
      try {
        const std::unique_ptr<LuaPlus::LuaState> state(new LuaPlus::LuaState(LuaPlus::LuaState::LIB_BASE));
        LuaPlus::LuaObject scenario;
        (void)SCR_FromString(&scenario, fa::string(scenarioInfoText.data(), scenarioInfoText.size()), state.get());
        if (!scenario.IsTable()) {
          return false;
        }
        const LuaPlus::LuaObject options = scenario["Options"];
        if (!options.IsTable()) {
          return false;
        }
        return check(options[key]);
      } catch (...) {
        return false;
      }
    }
  } // namespace

  namespace
  {
    /// The income bonuses a launch names; an entry that isn't a player name with at least 1 percent is left out.
    std::vector<SScfaResourceBonus> LaunchResourceBonuses(
      const std::string_view scenarioInfoText
    )
    {
      std::vector<SScfaResourceBonus> bonuses;
      (void)LaunchOptionMatches(
        scenarioInfoText, kScfaResourceBonusOption, [&bonuses](const LuaPlus::LuaObject& value) {
        if (!value.IsTable()) {
          return false;
        }
        LuaPlus::LuaObject table = value;
        for (LuaPlus::LuaTableIterator it(&table, 1); !it.m_isDone; it.Next()) {
          const LuaPlus::LuaObject player = it.GetKey();
          const LuaPlus::LuaObject percent = it.GetValue();
          // Written so that a value that isn't a number at all (NaN) is left out too.
          if (!player.IsString() || !percent.IsNumber() || !(percent.GetNumber() >= 1.0)) {
            continue;
          }
          const double wanted = percent.GetNumber();
          bonuses.push_back(
            {player.GetString(), wanted >= kScfaResourceBonusMax ? kScfaResourceBonusMax : static_cast<int>(wanted)}
          );
        }
        return true;
      }
      );
      return bonuses;
    }
  } // namespace

  int SCFA_SessionResourceBonus(
    const std::string_view playerName
  ) noexcept
  {
    for (const SScfaResourceBonus& bonus : sSessionResourceBonuses) {
      if (bonus.player == playerName) {
        return bonus.percent;
      }
    }
    return 0;
  }

  bool SCFA_LaunchHasFlowField(
    const std::string_view scenarioInfoText
  ) noexcept
  {
    return LaunchOptionMatches(scenarioInfoText, kScfaFlowFieldOption, [](const LuaPlus::LuaObject& value) {
      return value.IsBoolean() && value.GetBoolean();
    });
  }

  bool SCFA_LaunchOptionOn(
    const std::string_view scenarioInfoText,
    const char* const key
  ) noexcept
  {
    return LaunchOptionMatches(scenarioInfoText, key, [](const LuaPlus::LuaObject& value) {
      return OptionValueOn(value);
    });
  }

  std::string SCFA_SimFixNames(
    const std::uint32_t fixes
  )
  {
    std::string names;
    for (std::size_t index = 0; index < kScfaSimFixes.size(); ++index) {
      if ((fixes & (1u << index)) != 0u) {
        names += names.empty() ? "" : ",";
        names += kScfaSimFixes[index].mRecordName;
      }
    }
    return names;
  }

  std::uint32_t SCFA_ParseSimFixNames(
    std::string_view text,
    std::string& unknown
  )
  {
    std::uint32_t fixes = 0u;
    while (!text.empty()) {
      const std::size_t comma = text.find(',');
      std::string_view name = text.substr(0, comma);
      text = comma == std::string_view::npos ? std::string_view{} : text.substr(comma + 1);
      while (!name.empty() && name.front() == ' ') {
        name.remove_prefix(1);
      }
      while (!name.empty() && name.back() == ' ') {
        name.remove_suffix(1);
      }
      if (name.empty()) {
        continue;
      }
      bool known = false;
      for (std::size_t index = 0; index < kScfaSimFixes.size(); ++index) {
        if (name == kScfaSimFixes[index].mRecordName) {
          fixes |= 1u << index;
          known = true;
          break;
        }
      }
      if (!known) {
        unknown += unknown.empty() ? "" : ",";
        unknown += name;
      }
    }
    return fixes;
  }

  namespace
  {
    /// The game version a new game this client starts runs as (`SCFA_BeginSession` for a session that isn't a replay).
    int NewGameVersion()
    {
      return sim_FafGameVersion != 0 ? sim_FafGameVersion : SCFA_GetGameDataVersion();
    }

    /// `Options[kScfaSimFixesOption]` of a serialized `ScenarioInfo`, when it is a text.
    bool LaunchSimFixesText(
      const std::string_view scenarioInfoText,
      std::string& text
    ) noexcept
    {
      return LaunchOptionMatches(scenarioInfoText, kScfaSimFixesOption, [&text](const LuaPlus::LuaObject& value) {
        if (!value.IsString()) {
          return false;
        }
        text = value.GetString();
        return true;
      });
    }
  } // namespace

  std::uint32_t SCFA_NewGameSimFixes(
    const LuaPlus::LuaObject& options
  )
  {
    SSimFixInputs inputs{};
    inputs.gameVersion = NewGameVersion();
    inputs.recorded = true;
    if (options.IsTable()) {
      const LuaPlus::LuaObject flowField = options[kScfaFlowFieldOption];
      inputs.flowField = flowField.IsBoolean() && flowField.GetBoolean();
      inputs.instantAssist = OptionValueOn(options[kScfaInstantAssistOption]);
      inputs.resourceBonus = OptionValueOn(options[kScfaHandicapOption]);
      inputs.buildFromReach = OptionValueOn(options[kScfaBuildFromReachOption]);
    }
    std::string forced;
    return ApplySimFixSwitches(SimFixesFor(inputs), forced);
  }

  void SCFA_RecordSimFixes(
    LuaPlus::LuaObject& options
  )
  {
    if (!options.IsTable()) {
      return;
    }
    const std::string names = SCFA_SimFixNames(SCFA_NewGameSimFixes(options));
    options.SetString(kScfaSimFixesOption, names.c_str());
  }

  std::string_view SCFA_SessionScenarioText(
    const SWldSessionInfo& sessionInfo
  ) noexcept
  {
    const LaunchInfoBase* const launchInfo = sessionInfo.mLaunchInfo.get();
    if (launchInfo == nullptr) {
      return {};
    }
    return std::string_view(launchInfo->mScenarioInfo.data(), launchInfo->mScenarioInfo.size());
  }

  void SCFA_BeginSession(
    const bool isReplay,
    const std::string_view scenarioInfoText
  )
  {
    int gameVersion = 0;
    const char* source = "replay";
    if (sim_FafGameVersion != 0) {
      gameVersion = sim_FafGameVersion;
      source = "sim_FafGameVersion";
    } else if (isReplay && sReplayGameVersion != 0) {
      gameVersion = sReplayGameVersion;
    } else {
      gameVersion = SCFA_GetGameDataVersion();
      source = "game data";
    }
    sSessionGameVersion = gameVersion;
    if (gameVersion > kFafGameVersionLatest) {
      scfa::Warnf(
        "FAF game version %d is newer than this engine's patches (up to %d); engine patches released after %d "
        "are missing, so a game with the FAF exe of %d may desync.",
        gameVersion,
        kFafGameVersionLatest,
        kFafGameVersionLatest,
        gameVersion
      );
    }

    // Added in our engine implementation (#712): a launch that names its fixes plays with exactly those, whatever its
    // game version; one that doesn't takes them from its version and its options, as every game did before.
    std::uint32_t fixes = 0u;
    std::string recordedText;
    const bool recorded = LaunchSimFixesText(scenarioInfoText, recordedText);
    if (recorded) {
      std::string unknown;
      fixes = SCFA_ParseSimFixNames(recordedText, unknown);
      if (!unknown.empty()) {
        scfa::Warnf("This game plays with sim fixes this build doesn't have (%s): it will desync.", unknown.c_str());
      }
    } else {
      SSimFixInputs inputs{};
      inputs.gameVersion = gameVersion;
      inputs.flowField = SCFA_LaunchHasFlowField(scenarioInfoText);
      inputs.instantAssist = SCFA_LaunchOptionOn(scenarioInfoText, kScfaInstantAssistOption);
      inputs.resourceBonus = SCFA_LaunchOptionOn(scenarioInfoText, kScfaHandicapOption);
      inputs.buildFromReach = SCFA_LaunchOptionOn(scenarioInfoText, kScfaBuildFromReachOption);
      fixes = SimFixesFor(inputs);
    }
    if ((fixes & (1u << static_cast<std::uint32_t>(EScfaSimFix::FlowFieldPathing))) != 0u && !SCFA_FlowFieldBuilt()) {
      scfa::Warnf("This game plays with flow-field pathing, which this build doesn't have: it will desync.");
    }
    std::string forced;
    fixes = ApplySimFixSwitches(fixes, forced);
    gScfaSessionSimFixes = fixes;
    sSessionResourceBonuses.clear();
    if (SCFA_IsSimFixActive(EScfaSimFix::ResourceBonus)) {
      sSessionResourceBonuses = LaunchResourceBonuses(scenarioInfoText);
      for (const SScfaResourceBonus& bonus : sSessionResourceBonuses) {
        scfa::Logf("Player handicap: %s has +%d%% income", bonus.player.c_str(), bonus.percent);
      }
    }
    // Added in our engine implementation (flow-field pathing): the crowd rules' records
    // belong to one game.
    NAV_ResetSession();

    scfa::Logf(
      "FAF game version %d (%s), sim fixes 0x%02X (%s)%s%s",
      gameVersion,
      source,
      fixes,
      recorded ? "the launch's record" : "game version",
      forced.empty() ? "" : ", forced:",
      forced.c_str()
    );
  }

  int SCFA_ParseReplayGameVersion(
    std::string_view header
  ) noexcept
  {
    constexpr std::string_view kPrefix = "Supreme Commander v1.50.";
    if (!header.starts_with(kPrefix)) {
      return 0;
    }
    header.remove_prefix(kPrefix.size());
    // The writer formats the build with `%4i`, which pads with spaces below 1000.
    while (!header.empty() && header.front() == ' ') {
      header.remove_prefix(1);
    }

    int gameVersion = 0;
    const char* const end = header.data() + header.size();
    const auto [last, error] = std::from_chars(header.data(), end, gameVersion);
    if (error != std::errc{} || last != end || gameVersion <= 0) {
      return 0;
    }
    return gameVersion;
  }

  bool SCFA_IsLiveReplayStream(
    const std::string_view name
  ) noexcept
  {
    constexpr std::string_view kScheme = "gpgnet://";
    if (name.size() < kScheme.size()) {
      return false;
    }
    for (std::size_t index = 0; index < kScheme.size(); ++index) {
      char letter = name[index];
      if (letter >= 'A' && letter <= 'Z') {
        letter = static_cast<char>(letter - 'A' + 'a');
      }
      if (letter != kScheme[index]) {
        return false;
      }
    }
    return true;
  }

  std::string SCFA_LiveStreamDataMismatch(
    const int streamVersion,
    const int dataVersion
  )
  {
    if (streamVersion == dataVersion) {
      return {};
    }
    return "This game is played on FAF game version " + std::to_string(streamVersion) +
      ", and this game's data is version " + std::to_string(dataVersion) +
      ": watching it here would go out of step at the first checksum. Watch it with game version " +
      std::to_string(streamVersion) + ", or start with /noversioncheck to watch it anyway.";
  }
} // namespace moho
