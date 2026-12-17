// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
#include "moho/ai/NavRangeStop.h"
#include "moho/sim/FafGameVersion.h"

#include <array>
#include <memory>
#include <charconv>
#include <cstddef>
#include <string>
#include <system_error>

#include "scfa/core/utils/Logging.h"
#include "lua/LuaObject.h"
#include "moho/lua/SCR_String.h"
#include "moho/misc/LaunchInfoBase.h"
#include "moho/sim/WldSessionInfo.h"
#include "moho/console/CConCommand.h"
#include "moho/misc/FileWaitHandleSet.h"
#include "moho/sim/CVFSImpl.h"

namespace moho
{
  // Flow-field pathing and instant assist are never on before a session says so (no game had them by default).
  std::uint32_t gScfaSessionSimFixes =
    ~((1u << static_cast<std::uint32_t>(EScfaSimFix::FlowFieldPathing)) |
      (1u << static_cast<std::uint32_t>(EScfaSimFix::InstantAssist)));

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

    /**
     * Added in our engine implementation (experimental flow-field pathing): the player's choice for the next game
     * they set up. Read when a lobby or a single-player game starts; the lobby announces it
     * (docs/PEER_FEATURES.md) and refuses to start a game with players who chose otherwise. Local, never read by
     * the sim: the launch carries the choice.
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

    struct SScfaSimFixInfo
    {
      const char* mName;     ///< console variable
      int mFirstGameVersion; ///< first FAF game version whose exe carries the fix
      const int* mSwitch;    ///< -1 / 0 / 1
    };

    // Game versions from the FAForever/fa changelogs: 3836 (2026-05-16) shipped #143, #145 and
    // #157; 3840 (2026-10-20) shipped every engine patch merged since, #154, #169 and #175 among
    // them. 3837..3839 changed only Lua. 3841 (2026-11-13) shipped #180, the one engine patch
    // merged after 3840's exe. Without it, 3841 replays 28115815 and 28115876 give the checksum of
    // the one client that desynced live (beat 2400, beat 6050); with it, the other eleven
    // players' checksum. A patch no release carries yet
    // gets kFafGameVersionUnreleased; when a release ships it, put that game version here and
    // raise SCFA_FAF_GAME_VERSION_LATEST (FafGameVersionNumber.h).
    const std::array<SScfaSimFixInfo, static_cast<std::size_t>(EScfaSimFix::Count)> kScfaSimFixes{{
      {"sim_FixAimLeadOncePerTick", 3836, &sim_FixAimLeadOncePerTick},
      {"sim_FixTargetPointCollisionCentre", 3836, &sim_FixTargetPointCollisionCentre},
      {"sim_FixProjectileImpactBelowZero", 3840, &sim_FixProjectileImpactBelowZero},
      {"sim_FixRefuelUndockAboveMaxHealth", 3840, &sim_FixRefuelUndockAboveMaxHealth},
      {"sim_FixShieldRepair", 3840, &sim_FixShieldRepair},
      {"sim_FixProjectileMapEdgeCollision", 3841, &sim_FixProjectileMapEdgeCollision},
      {"sim_FixWaterBodies", kFafGameVersionUnreleased, &sim_FixWaterBodies},
      // On by the launch's stamp, below, never by a game version.
      {"sim_FixFlowFieldPathing", kFafGameVersionUnreleased, &sim_FixFlowFieldPathing},
      {"sim_FixRivers", kFafGameVersionUnreleased, &sim_FixRivers},
      // On by the launch's lobby option, below, never by a game version.
      {"sim_FixInstantAssist", kFafGameVersionUnreleased, &sim_FixInstantAssist},
    }};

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
    });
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

    std::uint32_t fixes = 0u;
    std::string forced;
    const bool launchFlowField = SCFA_LaunchHasFlowField(scenarioInfoText);
    const bool launchInstantAssist = SCFA_LaunchOptionOn(scenarioInfoText, kScfaInstantAssistOption);
    if (launchFlowField && !SCFA_FlowFieldBuilt()) {
      scfa::Warnf("This game plays with flow-field pathing, which this build doesn't have: it will desync.");
    }
    for (std::size_t index = 0; index < kScfaSimFixes.size(); ++index) {
      const SScfaSimFixInfo& fix = kScfaSimFixes[index];
      bool active = gameVersion >= fix.mFirstGameVersion;
      if (index == static_cast<std::size_t>(EScfaSimFix::FlowFieldPathing)) {
        active = launchFlowField && SCFA_FlowFieldBuilt();
      }
      if (index == static_cast<std::size_t>(EScfaSimFix::InstantAssist)) {
        active = launchInstantAssist;
      }
      if (*fix.mSwitch >= 0) {
        active = *fix.mSwitch != 0;
        forced += ' ';
        forced += fix.mName;
        forced += active ? "=1" : "=0";
      }
      if (index == static_cast<std::size_t>(EScfaSimFix::FlowFieldPathing) && !SCFA_FlowFieldBuilt()) {
        active = false;
      }
      if (active) {
        fixes |= 1u << index;
      }
    }
    gScfaSessionSimFixes = fixes;
    // Added in our engine implementation (flow-field pathing): the crowd rules' records
    // belong to one game.
    NAV_ResetSession();

    scfa::Logf(
      "FAF game version %d (%s), sim fixes 0x%02X%s%s",
      gameVersion,
      source,
      fixes,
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
