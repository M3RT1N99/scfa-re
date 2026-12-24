// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
#include "CScApp.h"
#include "moho/sim/ReplayTimeline.h"
#include "scfa/core/profiling/Profiler.h"

#include <Windows.h>

#include <algorithm>
#include <cctype>
#include <ranges>
#include <string_view>
#include <array>
#include <cmath>
#include <cstdlib>
#include <cstdint>
#include <cstring>
#include <exception>
#include <filesystem>
#include <limits>
#include <mutex>
#include <sstream>
#include <stdexcept>
#include <system_error>
#include <utility>
#include <vector>

#include "scfa/core/containers/String.h"
#include "scfa/core/diagnostics/FrameSampler.h"
#include "scfa/core/utils/Global.h"
#include "scfa/gal/Device.hpp"
#include "scfa/gal/DeviceContext.hpp"
#include "scfa/gal/Error.hpp"
#if SCFA_PLATFORM_WINDOWS // the Direct3D 12 backend: Windows only (issue #255)
#include "scfa/gal/backends/d3d12/DeviceD3D12.h"
#endif
#include "moho/audio/AudioEngine.h"
#include "moho/lua/ScriptChunkCache.h"
#include "moho/render/d3d/CD3DFont.h"
#include "moho/console/CConCommand.h"
#include "moho/audio/IUserSoundManager.h"
#include "moho/audio/SofdecRuntime.h"
#include "moho/lua/CScrLuaObjectFactory.h"
#include "moho/misc/ScrDebugHooks.h"
#include "platform/FpControl.h"
#include "moho/misc/SessionStartup.h"
#include "moho/misc/StartupHelpers.h"
#include "moho/misc/StatItem.h"
#include "moho/misc/Stats.h"
#include "moho/sim/DesyncTelemetry.h"
#include "moho/sim/SimWorkerPool.h"
#include "moho/misc/TimeBar.h"
#include "moho/misc/CDiskWatch.h"
#include "moho/net/CRejoinFeed.h"
#include "moho/net/LauncherLink.h"
#include "moho/net/Common.h"
#include "moho/app/BackgroundRule.h"
#include "moho/app/CWaitHandleSet.h"
#include "moho/app/OnlineLauncher.h"
#include "moho/app/SteamStatus.h"
#include "moho/app/WinApp.h"
#include "moho/app/WindowSize.h"
#include "moho/core/PaceLog.h"
#include "moho/core/ThreadPlacement.h"
#include "moho/math/MathReflection.h"
#include "moho/render/RCamManager.h"
#include "moho/render/d3d/CD3DDevice.h"
#include "moho/render/WRenViewport.h"
#include "moho/sim/CWldSession.h"
#include "moho/sim/CWldSessionLoaderImpl.h"
#include "moho/sim/SimDriver.h"
#include "moho/render/Backdrop.h"
#include "moho/render/DynamicResolution.h"
#include "moho/render/FrameLimiter.h"
#include "moho/render/RenderFeatures.h"
#include "moho/render/lighting/ModernLighting.h"
#include "moho/render/lights/WreckGlowPatch.h"
#include "moho/task/CTaskThread.h"
#include "moho/terrain/water/WaterSimulation.h"
#include "moho/ui/IUIManager.h"
#include "moho/render/textures/UiTexturePrefetch.h"
#include "moho/ui/UiWorldShapes.h"
#include "platform/Power.h"
#include "platform/Window.h"
#if SCFA_SERVER_MODE
#include "remote/client/OracleGolden.h"
#include "remote/client/ServerConnect.h"
#include "moho/app/ServerRoomUi.h"
#endif
#include "moho/app/SimulateStart.h"

namespace scfa
{
  void Logf(const char* fmt, ...);
  void Warnf(const char* fmt, ...);
} // namespace scfa

namespace
{
  void PrepareDeviceEarly(); // Added in our engine implementation (ren_PrepareDeviceEarly), below

  constexpr std::uintptr_t kAddressSpaceQueryLimit = 0x80000000u;
  constexpr double kAddressSpaceQueryIntervalSeconds = 3.0;

  moho::StatItem* sEngineStatHeapReserved = nullptr;
  moho::StatItem* sEngineStatHeapCommitted = nullptr;
  moho::StatItem* sEngineStatHeapTotal = nullptr;
  moho::StatItem* sEngineStatHeapInSmallBlocks = nullptr;
  moho::StatItem* sEngineStatHeapInUse = nullptr;
  moho::StatItem* sEngineStatHeapTotalCheck = nullptr;

  moho::StatItem* sEngineStatHeapAddressSpaceCommit = nullptr;
  moho::StatItem* sEngineStatHeapAddressSpaceReserve = nullptr;
  moho::StatItem* sEngineStatHeapAddressSpaceFree = nullptr;
  moho::StatItem* sEngineStatHeapAddressSpaceRegions = nullptr;
  moho::StatItem* sEngineStatHeapAddressSpaceAllocations = nullptr;

  bool sAddressSpaceMonitorInitialized = false;
  bool sAddressSpaceMonitorEnabled = false;

  // Added in our engine implementation: why no graphics device could be made, a line for each renderer tried.
  std::string sDeviceFailures;
  scfa::time::Timer sAddressSpaceMonitorTimer{};

  void AccumulateClamped(
    std::uint32_t& counter,
    const SIZE_T increment
  )
  {
    const std::uint32_t maxValue = (std::numeric_limits<std::uint32_t>::max)();
    const std::uint32_t remaining = maxValue - counter;
    const std::uint32_t clamped = static_cast<std::uint32_t>((std::min<SIZE_T>)(increment, remaining));
    counter += clamped;
  }

  void EnsureEngineStringStatItem(
    moho::StatItem*& slot,
    const char* const statPath
  )
  {
    if (slot != nullptr) {
      return;
    }

    moho::EngineStats* const engineStats = moho::GetEngineStats();
    if (engineStats == nullptr) {
      return;
    }

    slot = engineStats->GetItem_0(statPath);
    if (slot != nullptr) {
      (void)slot->Release(0);
    }
  }

  void EnsureEngineIntStatItem(
    moho::StatItem*& slot,
    const char* const statPath
  )
  {
    if (slot != nullptr) {
      return;
    }

    moho::EngineStats* const engineStats = moho::GetEngineStats();
    if (engineStats == nullptr) {
      return;
    }

    slot = engineStats->GetItem2(statPath);
    if (slot != nullptr) {
      (void)slot->Release(0);
    }
  }

  /**
   * Formats byte counts as `B/K/M/G` with precision rules based on magnitude.
   */
  [[nodiscard]] fa::string FormatByteSize(
    const std::size_t valueBytes
  )
  {
    const std::intptr_t scaled = static_cast<std::intptr_t>(valueBytes);
    if (valueBytes + 0x400u <= 0x800u) {
      return scfa::STR_Printf("%dB", static_cast<int>(scaled));
    }

    const char* suffix = "KMG";
    std::intptr_t shifted = scaled;
    while (shifted >= 0x100000 || shifted <= -0x100000) {
      ++suffix;
      shifted >>= 10;
    }

    const double normalizedValue = static_cast<double>(shifted) * (1.0 / 1024.0);
    const double absValue = std::fabs(normalizedValue);
    if (absValue < 10.0) {
      return scfa::STR_Printf("%.3f%c", normalizedValue, *suffix);
    }
    if (absValue < 100.0) {
      return scfa::STR_Printf("%.2f%c", normalizedValue, *suffix);
    }
    return scfa::STR_Printf("%.1f%c", normalizedValue, *suffix);
  }

  void PublishEngineStringStat(
    moho::StatItem*& slot,
    const char* const statPath,
    const std::size_t valueBytes
  )
  {
    EnsureEngineStringStatItem(slot, statPath);
    if (slot == nullptr) {
      return;
    }

    slot->SetValue(FormatByteSize(valueBytes));
  }

  void PublishEngineIntStat(
    moho::StatItem*& slot,
    const char* const statPath,
    const std::int32_t value
  )
  {
    EnsureEngineIntStatItem(slot, statPath);
    if (slot == nullptr) {
      return;
    }

    slot->StorePrimaryBits(value);
  }

  /**
   * Scans user-space virtual-memory regions and publishes address-space stats.
   */
  void QueryHeapAddressSpace()
  {
    std::uintptr_t cursor = 0;
    std::uintptr_t previousAllocationBase = (std::numeric_limits<std::uintptr_t>::max)();
    std::uint32_t committedBytes = 0;
    std::uint32_t reservedBytes = 0;
    std::uint32_t freeBytes = 0;
    std::int32_t regionCount = 0;
    std::int32_t allocationCount = 0;

    while (cursor < kAddressSpaceQueryLimit) {
      MEMORY_BASIC_INFORMATION memoryInfo{};
      const SIZE_T queried = ::VirtualQuery(reinterpret_cast<LPCVOID>(cursor), &memoryInfo, sizeof(memoryInfo));
      if (queried != sizeof(memoryInfo) || memoryInfo.RegionSize == 0) {
        break;
      }

      ++regionCount;

      const std::uintptr_t allocationBase = reinterpret_cast<std::uintptr_t>(memoryInfo.AllocationBase);
      if (allocationBase != 0 && allocationBase != previousAllocationBase) {
        ++allocationCount;
        previousAllocationBase = allocationBase;
      }

      switch (memoryInfo.State) {
      case MEM_COMMIT:
        AccumulateClamped(committedBytes, memoryInfo.RegionSize);
        break;
      case MEM_RESERVE:
        AccumulateClamped(reservedBytes, memoryInfo.RegionSize);
        break;
      case MEM_FREE:
        AccumulateClamped(freeBytes, memoryInfo.RegionSize);
        break;
      default:
        break;
      }

      cursor += static_cast<std::uintptr_t>(memoryInfo.RegionSize);
    }

    PublishEngineStringStat(sEngineStatHeapAddressSpaceCommit, "Heap_Address Space_Commit", committedBytes);
    PublishEngineStringStat(sEngineStatHeapAddressSpaceReserve, "Heap_Address Space_Reserve", reservedBytes);
    PublishEngineStringStat(sEngineStatHeapAddressSpaceFree, "Heap_Address Space_Free", freeBytes);
    PublishEngineIntStat(sEngineStatHeapAddressSpaceRegions, "Heap_Address Space_Regions", regionCount);
    PublishEngineIntStat(sEngineStatHeapAddressSpaceAllocations, "Heap_Address Space_Allocations", allocationCount);
  }

  /**
   * Pulls allocator counters and publishes the six heap stat strings used by UI stats.
   */
  void PublishAllocatorHeapStats()
  {
    scfa::HeapStats heapStats{};
    scfa::GetHeapInfo(&heapStats);

    PublishEngineStringStat(sEngineStatHeapReserved, "Heap_Reserved", heapStats.reserved);
    PublishEngineStringStat(sEngineStatHeapCommitted, "Heap_Committed", heapStats.committed);
    PublishEngineStringStat(sEngineStatHeapTotal, "Heap_Total", heapStats.total);
    PublishEngineStringStat(sEngineStatHeapInSmallBlocks, "Heap_InSmallBlocks", heapStats.inSmallBlocks);
    PublishEngineStringStat(sEngineStatHeapInUse, "Heap_InUse", heapStats.inUse);
    PublishEngineStringStat(sEngineStatHeapTotalCheck, "Heap_TotalCheck", heapStats.inSmallBlocks + heapStats.inUse);
  }

  void UpdateAddressSpaceMonitor()
  {
    if (!sAddressSpaceMonitorInitialized) {
      sAddressSpaceMonitorInitialized = true;
      sAddressSpaceMonitorEnabled = moho::CFG_GetArgOption("/monitoraddressspace", 0, nullptr);
      sAddressSpaceMonitorTimer.Reset();
    }

    if (!sAddressSpaceMonitorEnabled) {
      return;
    }

    if (sAddressSpaceMonitorTimer.ElapsedSeconds() > kAddressSpaceQueryIntervalSeconds) {
      sAddressSpaceMonitorTimer.Reset();
      QueryHeapAddressSpace();
    }
  }

  [[nodiscard]] float TryReadFixedFrameDeltaSeconds()
  {
    fa::vector<fa::string> framerateArgs;
    if (!moho::CFG_GetArgOption("/framerate", 1, &framerateArgs) || framerateArgs.empty()) {
      return -1.0f;
    }

    const char* const rateText = framerateArgs[0].c_str();
    if (rateText == nullptr || *rateText == '\0') {
      return -1.0f;
    }

    const float rate = std::strtof(rateText, nullptr);
    if (!(rate > 0.0f)) {
      return -1.0f;
    }

    return 1.0f / rate;
  }

  [[nodiscard]] fa::string ResolveLoadPath(
    scfa::StrArg requestedPath
  )
  {
    fa::string loadPath;
    loadPath.assign_owned(requestedPath != nullptr ? requestedPath : "");
    if (loadPath.empty()) {
      return loadPath;
    }

    if (moho::FILE_IsAbsolute(loadPath.c_str())) {
      return loadPath;
    }

    return moho::USER_GetSaveGameDir() + loadPath + "." + moho::USER_GetSaveGameExt();
  }

  // Added in our engine implementation: the device builds its shaders before the options are applied. The profile's
  // choices that patch them are read first, so each is built once (mesh.fx takes half a minute on Direct3D 11).
  void ApplyProfileShaderOptions(
    const scfa::gal::DeviceApi api
  )
  {
    moho::IUserPrefs* const prefs = moho::USER_GetPreferences();
    if (prefs == nullptr) {
      return;
    }
    const std::lock_guard<std::recursive_mutex> lock(moho::USER_PreferencesLock()); // #247
    const auto apply = [prefs](const char* const option, int& setting) {
      const LuaPlus::LuaObject value = prefs->LookupCurrentOption(option);
      if (value.IsNumber()) {
        setting = value.GetNumber() != 0.0 ? 1 : 0;
      } else if (value.IsString()) {
        setting = std::strcmp(value.GetString(), "0") != 0 ? 1 : 0;
      }
    };
    apply("water_sim", moho::water::ren_WaterSim);
    if (scfa::gal::UsesD3D10EffectDialect(api)) {
      apply("modern_lighting", moho::lighting::ren_ModernLighting);
      apply("wreck_glow", moho::lights::ren_WreckGlow);
    }
  }

  /**
   * Added in our engine implementation: what the command-line bootstrap does before it picks a session - the telemetry
   * flags and switch defaults (issue #218).
   */
  void RunCommandLinePrologue()
  {
    static bool sDone = false;
    if (sDone) {
      return;
    }
    sDone = true;

    moho::TELEMETRY_Startup();

    fa::vector<fa::string> args;
    if (moho::CFG_GetArgOption("/con", 1, &args) && !args.empty()) {
      std::string commands = args[0].c_str();
      std::replace(commands.begin(), commands.end(), '=', ' ');
      std::size_t begin = 0;
      while (begin <= commands.size()) {
        const std::size_t end = std::min(commands.find(';', begin), commands.size());
        if (end > begin) {
          moho::CON_Execute(commands.substr(begin, end - begin).c_str());
        }
        begin = end + 1;
      }
    }

    moho::PlaceCurrentThread(moho::EThreadRole::Main);
  }

  /**
   * Added in our engine implementation: runs the `/con` commands for the convars that are read before the
   * console's usual pass, at device creation or when the terrain effect loads.
   */
  void ApplyEarlyStartupConvars()
  {
    // ren_VulkanScaledPresent is read when the device makes its head targets, ren_RayTracing -1 when the
    // device is made, ren_TerrainTessellation when the terrain effect loads, wnd_ScaledFullscreen when the
    // window goes full screen: all before the usual pass.
    // lua_IncrementalGC is read when the front end's Lua state is made, which userInit.lua below needs.
    static constexpr std::array<std::string_view, 5> kEarlyNames{
      "ren_VulkanScaledPresent",
      "ren_TerrainTessellation",
      "ren_RayTracing",
      "lua_IncrementalGC",
      "wnd_ScaledFullscreen"
    };
    const auto sameName = [](const std::string_view a, const std::string_view b) {
      return std::ranges::equal(a, b, [](const unsigned char x, const unsigned char y) {
        return std::tolower(x) == std::tolower(y);
      });
    };

    fa::vector<fa::string> args;
    if (!moho::CFG_GetArgOption("/con", 1, &args) || args.empty()) {
      return;
    }
    std::string line = args[0].c_str();
    std::ranges::replace(line, '=', ' ');
    for (const auto part : std::views::split(line, ';')) {
      const std::string command(part.begin(), part.end());
      const std::size_t first = command.find_first_not_of(" \t");
      if (first == std::string::npos) {
        continue;
      }
      const std::size_t last = command.find_first_of(" \t", first);
      const std::string_view name = std::string_view(command).substr(first, last - first);
      if (std::ranges::any_of(kEarlyNames, [&](const std::string_view early) {
        return sameName(name, early);
      })) {
        moho::CON_Execute(command.c_str());
      }
    }
  }

  bool wld_EarlyCommandLineSession = true;

  // A game on one of our servers was started in this process; never in a build without server mode.
  [[nodiscard]] bool ServerSessionStarted()
  {
#if SCFA_SERVER_MODE
    return scfa::remote::ServerSessionStarted();
#else
    return false;
#endif
  }
  moho::TConVar<bool> gTConVar_wld_EarlyCommandLineSession(
    "wld_EarlyCommandLineSession",
    "Begin a /map (or /scenario) or /replay session, and its load, right after userInit.lua while the window, the "
    "graphics "
    "device and the user interface are set up (1, the default), or after the app's first frame as the binary does "
    "(0). Read at startup: /noearlysession sets 0, as does wld_EarlyCommandLineSession=0 in /con.",
    &wld_EarlyCommandLineSession
  );

  bool gEarlyCommandLineSession = false; // the /map session began in CScApp::Init

  /// Added in our engine implementation: `/replay` with FAF's .fafreplay plays the replay stream inside it (decoded as
  /// the launcher's Replays page decodes it; its map and mods must already be installed).
  [[nodiscard]] fa::auto_ptr<moho::SWldSessionInfo> SetupCommandLineReplay(
    const fa::string& given,
    fa::string* const failureReason
  )
  {
    const auto play = moho::LIBRARY_PlayableReplay(given.c_str());
    moho::USER_SetFrontEndData("replay_filename", play ? play->c_str() : given.c_str());
    if (!play) {
      *failureReason = play.error().c_str();
      return fa::auto_ptr<moho::SWldSessionInfo>();
    }
    return moho::REPLAY_SetupViewerSession(play->c_str(), failureReason);
  }

  /**
   * Added in our engine implementation (`wld_EarlyCommandLineSession`): the `/map` (or else `/replay`) branch of the
   * command-line bootstrap, run from `CScApp::Init` once userInit.lua and the profile are in place.
   */
  void StartCommandLineSessionEarly()
  {
#if !SCFA_SERVER_MODE
    if (moho::CFG_GetArgOption("/noearlysession", 0, nullptr)) {
      wld_EarlyCommandLineSession = false;
    }
    fa::vector<fa::string> mapArgs;
    fa::vector<fa::string> replayArgs;
    const bool map = moho::CFG_GetArgOption("/scenario", 1, &mapArgs) || moho::CFG_GetArgOption("/map", 1, &mapArgs);
    const bool replay = !map && moho::CFG_GetArgOption("/replay", 1, &replayArgs);
    if (
      !wld_EarlyCommandLineSession || moho::CFG_GetArgOption("/debug", 0, nullptr) ||
      moho::CFG_GetArgOption("/interlocked", 0, nullptr) || (map ? mapArgs.empty() : !replay || replayArgs.empty())
    ) {
      return;
    }
    RunCommandLinePrologue();
    if (!wld_EarlyCommandLineSession) {
      return;
    }
    if (map) {
      const fa::string mapScenario = moho::FindMapScenario(mapArgs[0].c_str());
      if (!moho::StartCommandLineSession(mapScenario.c_str(), false)) {
        return;
      }
    } else {
      // The /replay branch of InitializeSessionFromCommandLine; a replay it refuses is left to it.
      fa::string failureReason;
      fa::auto_ptr<moho::SWldSessionInfo> sessionInfo = SetupCommandLineReplay(replayArgs[0], &failureReason);
      if (sessionInfo.get() == nullptr) {
        return;
      }
      moho::WLD_BeginSession(sessionInfo);
    }
    gEarlyCommandLineSession = true;
    moho::WLD_StartPendingSessionLoad();
#endif
  }

  /**
   * Part of InitializeSessionFromCommandLine, `/rejoin <host> <port> <seat>`: take a seat back in a running game (added
   * in our engine implementation, issue #275). Every path ends startup handling; the caller returns after it.
   */
  void StartRejoinFromCommandLine(
    fa::vector<fa::string>& args
  )
  {
    const auto begun = moho::REJOIN_BeginSetup(
      args[0].c_str(), std::atoi(args[1].c_str()), static_cast<unsigned short>(std::atoi(args[2].c_str()))
    );
    if (begun) {
      (void)moho::UI_StartRejoinScreen();
      return;
    }
    const fa::string& failureReason = begun.error();
    scfa::Warnf("REJOIN: refused: %s", failureReason.c_str());
    moho::WIN_OkBox("Ack!", scfa::STR_Printf("Unable to rejoin the game.\n\n%s", failureReason.c_str()).c_str());
    (void)moho::UI_StartSplashScreens();
  }

  /**
   * Part of InitializeSessionFromCommandLine, `/replay <file>`: open the replay viewer, or say why the replay was
   * refused. Every path ends startup handling; the caller returns after it.
   */
  void StartReplayFromCommandLine(
    fa::vector<fa::string>& args
  )
  {
    if (gEarlyCommandLineSession) {
      return; // Added in our engine implementation (wld_EarlyCommandLineSession): begun in CScApp::Init
    }
    if (!args.empty()) {
      fa::string failureReason;
      fa::auto_ptr<moho::SWldSessionInfo> sessionInfo = SetupCommandLineReplay(args[0], &failureReason);
      if (sessionInfo.get() != nullptr) {
        moho::WLD_BeginSession(sessionInfo);
        return;
      }

      // Added in our engine implementation: the second line says why the replay
      // was refused.
      const fa::string message = failureReason.empty()
        ? scfa::STR_Printf("Could not load the replay from %s", args[0].c_str())
        : scfa::STR_Printf("Unable to load game replay from %s\n\n%s", args[0].c_str(), failureReason.c_str());
      moho::WIN_OkBox("Ack!", message.c_str());
    } else {
      scfa::Warnf("InitializeSession: /replay specified without a replay path.");
    }
    (void)moho::UI_StartSplashScreens();
  }

  /**
   * Part of InitializeSessionFromCommandLine, `/load <save>`: start a single-player session from a saved game. Every
   * path ends startup handling; the caller returns after it.
   */
  void LoadSavedGameFromCommandLine(
    fa::vector<fa::string>& args
  )
  {
    if (!args.empty()) {
      const fa::string loadPath = ResolveLoadPath(args[0].c_str());
      try {
        moho::CSavedGame savedGame(loadPath.c_str());
        fa::auto_ptr<moho::SWldSessionInfo> sessionInfo = savedGame.CreateSinglePlayerSessionInfo();
        if (sessionInfo.get() != nullptr) {
          moho::WLD_BeginSession(sessionInfo);
          return;
        }

        const fa::string message = scfa::STR_Printf("Could not load the saved game from %s", loadPath.c_str());
        moho::WIN_OkBox("Ack!", message.c_str());
      } catch (const std::exception& exception) {
        const fa::string message =
          scfa::STR_Printf("Could not load the saved game from \"%s\":\n%s", loadPath.c_str(), exception.what());
        moho::WIN_OkBox("Ack!", message.c_str());
      } catch (...) {
        const fa::string message = scfa::STR_Printf("Failed to load saved game from \"%s\".", loadPath.c_str());
        moho::WIN_OkBox("Ack!", message.c_str());
      }
    } else {
      scfa::Warnf("InitializeSession: /load specified without a save path.");
    }
    (void)moho::UI_StartSplashScreens();
  }

  /**
   * Part of InitializeSessionFromCommandLine, `/gpgnet <host:port>`: the legacy launch (docs/network/LEGACY_GPGNET.md).
   * Attaches the launcher link to the FAF client's ICE adapter and starts FAF's lobby screen for it. Every path ends
   * startup handling; the caller returns after it.
   */
  void StartLegacyGpgNetFromCommandLine(
    fa::vector<fa::string>& args
  )
  {
    const auto fail = [](const fa::string& message) {
      moho::WIN_OkBox("Ack!", message.c_str());
      if (gShellApp != nullptr) {
        gShellApp->ExitMainLoop();
      }
    };

    const fa::string endpoint = args[0];
    u_long address = 0;
    u_short port = 0;
    if (!moho::NET_GetAddrInfo(endpoint.c_str(), 0, true, address, port) || port == 0) {
      fail(scfa::STR_Printf("The FAF client gave the game an address it can't use: \"%s\".", endpoint.c_str()));
      return;
    }

    try {
      moho::LAUNCHLINK_AttachSocket(address, port);
    } catch (const std::exception& exception) {
      fail(
        scfa::STR_Printf("Can't reach the FAF client's ICE adapter at \"%s\":\n%s", endpoint.c_str(), exception.what())
      );
      return;
    }
    scfa::Logf(
      "GPGNET: legacy launch, the FAF client's ICE adapter at %s runs the lobby; the game's own network is off",
      endpoint.c_str()
    );

    LuaPlus::LuaState* const state = moho::USER_GetLuaState();
    moho::IUIManager* const uiManager = moho::UI_GetManager();
    if (state == nullptr || uiManager == nullptr || !uiManager->SetNewLuaState(state)) {
      fail("UI_GetManager()->SetNewLuaState(state) failed!");
      return;
    }

    // The lobby hooks (data/scfa/lua/ui/lobby) show the legacy launch's notice when they find this.
    state->GetGlobals().SetBoolean("ScfaLegacyAdapterLink", true);

    try {
      const LuaPlus::LuaObject gpgNetModule = moho::SCR_ImportLuaModule(state, "/lua/multiplayer/gpgnet.lua");
      const LuaPlus::LuaObject createUi = moho::SCR_GetLuaTableField(state, gpgNetModule, "CreateUI");
      if (createUi.IsNil()) {
        throw std::runtime_error("Missing CreateUI entrypoint in /lua/multiplayer/gpgnet.lua");
      }

      LuaPlus::LuaFunction<void> createUiFn(createUi);
      createUiFn();
    } catch (const std::exception& exception) {
      fail(scfa::STR_Printf("Unable to start the FAF lobby screen:\n%s", exception.what()));
    } catch (...) {
      fail("Unable to start the FAF lobby screen.");
    }
  }

  /**
   * Runs first-frame command-line session bootstrap and chooses one UI/session
   * startup path (`scenario/map`, lobby host/join, perf, the legacy launch, a launcher's handoff, or splash).
   */
  void InitializeSessionFromCommandLine()
  {
    fa::vector<fa::string> args;

    if (moho::CFG_GetArgOption("/debug", 0, nullptr)) {
      moho::SCR_CreateDebugWindow();
      LuaPlus::LuaState* const luaState = moho::USER_GetLuaState();
      if (moho::SCR_IsDebugWindowActive() && luaState != nullptr && luaState->m_state != nullptr) {
        lua_sethook(luaState->m_state, moho::DebugLuaHook, LUA_MASKLINE, 0);
      }
    }

    if (moho::CFG_GetArgOption("/showlog", 0, nullptr)) {
      moho::CON_Execute("WIN_ShowLogDialog true");
    }

    RunCommandLinePrologue();

#if SCFA_SERVER_MODE
    // Added in our engine implementation, server mode: `/oraclegolden <file>`, the visibility
    // oracle's golden test (remote/client/OracleGolden.h), for whatever session starts below.
    (void)scfa::remote::client::InstallOracleGoldenFromCommandLine();

    // Added in our engine implementation (issue #720): `/simulate` makes this PC a simulating one of a game with
    // carried players: its program starts here, and the game joins it from the frames that follow.
    switch (moho::SIMULATE_StartFromCommandLine()) {
    case moho::ESimulateStart::NotRequested:
      break;
    case moho::ESimulateStart::Started:
      return;
    case moho::ESimulateStart::Failed:
      if (gShellApp != nullptr) {
        gShellApp->ExitMainLoop();
      }
      return;
    }

    // Added in our engine implementation, server mode: `/connectserver` takes over startup. Without it,
    // every path below runs as before. The server's lobby signals make the lobby, as launcher link's
    // commands would (lobby Lua unchanged).
    switch (scfa::remote::StartServerSessionFromCommandLine(&moho::SERVERROOM_Start)) {
    case scfa::remote::EServerSessionStart::NotRequested:
      break;
    case scfa::remote::EServerSessionStart::Started:
      return;
    case scfa::remote::EServerSessionStart::Failed:
      if (gShellApp != nullptr) {
        gShellApp->ExitMainLoop();
      }
      return;
    }
#endif

    if (moho::CFG_GetArgOption("/scenario", 1, &args) || moho::CFG_GetArgOption("/map", 1, &args)) {
      if (gEarlyCommandLineSession) {
        return; // Added in our engine implementation (wld_EarlyCommandLineSession): begun in CScApp::Init
      }
      if (!args.empty()) {
        const fa::string mapScenario = moho::FindMapScenario(args[0].c_str());
        if (moho::StartCommandLineSession(mapScenario.c_str(), false)) {
          return;
        }
      }

      (void)moho::UI_StartSplashScreens();
      return;
    }

    // Added in our engine implementation (issue #275): take a seat back in a
    // running game. Without the option, every path below runs as before.
    if (moho::CFG_GetArgOption("/rejoin", 3, &args) && args.size() >= 3) {
      StartRejoinFromCommandLine(args);
      return;
    }

    if (moho::CFG_GetArgOption("/replay", 1, &args)) {
      StartReplayFromCommandLine(args);
      return;
    }

    if (moho::CFG_GetArgOption("/load", 1, &args)) {
      LoadSavedGameFromCommandLine(args);
      return;
    }

    if (moho::CFG_GetArgOption("/hostgame", 5, &args) && args.size() == 5) {
      const fa::string mapScenario = moho::FindMapScenario(args[4].c_str());
      const int hostPort = std::atoi(args[1].c_str());
      (void)moho::UI_StartHostLobbyUI(args[0].c_str(), hostPort, args[2].c_str(), args[3].c_str(), mapScenario.c_str());
      return;
    }

    if (moho::CFG_GetArgOption("/joingame", 3, &args) && args.size() == 3) {
      (void)moho::UI_StartJoinLobbyUI(args[0].c_str(), args[1].c_str(), args[2].c_str());
      return;
    }

    if (moho::CFG_GetArgOption("/perf", 0, nullptr)) {
      const fa::string mapScenario = moho::FindMapScenario("PerfTest");
      if (moho::StartCommandLineSession(mapScenario.c_str(), true)) {
        return;
      }

      (void)moho::UI_StartSplashScreens();
      return;
    }

    // The legacy launch: FAF's Java client and its ICE adapter run the lobby over GPGNet, allowed by the startup check
    // (moho/app/OutsideLaunch.h). The in-game launcher's match switches carry `/gpgnet in-process` as FAF's lobby
    // script's marker; that one never starts this.
    if (moho::CFG_LegacyGpgNetAllowed() && moho::CFG_GetArgOption("/gpgnet", 1, &args) && !args.empty()) {
      StartLegacyGpgNetFromCommandLine(args);
      return;
    }

    // A launcher hands the game its sign-in and the game to play instead (`/scfahandoff`,
    // online/LauncherHandoff.h); the in-game launcher runs that from the front end (ONLINE_Frame), so no intro
    // movies first.
    if (moho::CFG_GetArgOption("/scfahandoff", 2, &args) && args.size() >= 2) {
      (void)moho::UI_StartFrontEnd();
      return;
    }

    (void)moho::UI_StartSplashScreens();
  }

  constexpr std::int32_t kFullscreenFrameStyle = 0x200800;
  constexpr std::int32_t kWindowedFrameStyle = 0x20400E40;

  [[nodiscard]] bool IsPositiveIntegerArg(
    const fa::string& text
  )
  {
    return std::atoi(text.c_str()) > 0;
  }

  [[nodiscard]] std::int32_t ParseIntegerArg(
    const fa::string& text
  )
  {
    return static_cast<std::int32_t>(std::atoi(text.c_str()));
  }

  [[nodiscard]] fa::string BuildSplashImagePath()
  {
    std::filesystem::path launchDirectory = moho::DISK_GetLaunchDirectory();
    if (launchDirectory.empty()) {
      std::error_code currentPathError;
      launchDirectory = std::filesystem::current_path(currentPathError);
      if (currentPathError) {
        launchDirectory.clear();
      }
    }

    std::filesystem::path splashPath = launchDirectory;
    splashPath /= "splash.png";

    std::error_code canonicalizeError;
    const std::filesystem::path canonicalSplashPath = std::filesystem::weakly_canonical(splashPath, canonicalizeError);
    if (!canonicalizeError) {
      splashPath = canonicalSplashPath;
    }

    fa::string splashPathUtf8;
    splashPathUtf8.assign_owned(splashPath.generic_string());
    return splashPathUtf8;
  }

  [[nodiscard]] std::uint32_t ClampAtLeast(
    const std::uint32_t floorValue,
    const std::int32_t parsed
  )
  {
    return static_cast<std::uint32_t>((std::max)(floorValue, static_cast<std::uint32_t>((std::max)(0, parsed))));
  }

  /**
   * Validates composed dual-head command-line options by accepting either two positive integers (`width,height`) or
   * four positive integers (`w0,h0,w1,h1`).
   */
  [[nodiscard]] bool TryGetWindowOptionArgs(
    fa::vector<fa::string>* const outArgs
  )
  {
    if (
      moho::CFG_GetArgOptionComposedAliases(
        moho::CFG_GetDualOptionAliases(), moho::CFG_GetHeadOptionAliases(), 2, outArgs
      )
    ) {
      return outArgs->size() == 2 && IsPositiveIntegerArg((*outArgs)[0]) && IsPositiveIntegerArg((*outArgs)[1]);
    }

    if (
      moho::CFG_GetArgOptionComposedAliases(
        moho::CFG_GetDualOptionAliases(), moho::CFG_GetHeadOptionAliases(), 4, outArgs
      )
    ) {
      return outArgs->size() == 4 && IsPositiveIntegerArg((*outArgs)[0]) && IsPositiveIntegerArg((*outArgs)[1]) &&
        IsPositiveIntegerArg((*outArgs)[2]) && IsPositiveIntegerArg((*outArgs)[3]);
    }

    return false;
  }

  /**
   * Validates fullscreen command-line option arguments as two positive
   * integer dimensions.
   */
  [[nodiscard]] bool TryGetFullscreenOptionArgs(
    fa::vector<fa::string>* const outArgs
  )
  {
    if (!moho::CFG_GetArgOptionAliases(moho::CFG_GetFullscreenOptionAliases(), 2, outArgs)) {
      return false;
    }

    return outArgs->size() == 2 && IsPositiveIntegerArg((*outArgs)[0]) && IsPositiveIntegerArg((*outArgs)[1]);
  }

  /**
   * Validates windowed command-line option arguments as two positive
   * integer dimensions.
   */
  [[nodiscard]] bool TryGetWindowedOptionArgs(
    fa::vector<fa::string>* const outArgs
  )
  {
    // `/windowed` has to be present with two positive integer dimensions, and
    // there is no fallback of any kind - every other path returns false and
    // lets the caller fall through to the adapter preferences. A development
    // default used to sit here, substituting a hard-coded 1024x768 whenever no
    // explicit mode was on the command line. That short-circuited the
    // `primary_adapter` branch below, so a normal launch built a 1024x768 head
    // no matter what `Windows.Main.width`/ `.height` said, while the frame
    // itself came up at the saved window size - the whole presented image was
    // then stretched from 1024x768 to the real client area, which is what made
    // the UI look magnified and blurry next to an unscaled mouse cursor.
    return moho::CFG_GetArgOptionAliases(moho::CFG_GetWindowedOptionAliases(), 2, outArgs) && outArgs->size() == 2 &&
      IsPositiveIntegerArg((*outArgs)[0]) && IsPositiveIntegerArg((*outArgs)[1]);
  }

  /**
   * Added in our engine implementation: the size of the game's window before the player has one saved
   * (Windows.Main.width/height). A size the player saved, or one on the command line (/windowed), stays as it is.
   */
  void FirstWindowSize(
    int* const width,
    int* const height
  )
  {
    constexpr int kWidth = 1600;
    constexpr int kHeight = 900;
    constexpr int kFrame = 80; // the window's border and title, and some room around it
    int usableWidth = 0;
    int usableHeight = 0;
    if (
      platform::window::GetPrimaryUsableSize(&usableWidth, &usableHeight) && usableWidth >= kWidth + kFrame &&
      usableHeight >= kHeight + kFrame
    ) {
      *width = kWidth;
      *height = kHeight;
      return;
    }
    *width = moho::wnd_DefaultCreateWidth;
    *height = moho::wnd_DefaultCreateHeight;
  }

  [[nodiscard]] bool IsDisabledAdapterToken(
    const fa::string& value
  )
  {
    return value.equals_no_case("disabled");
  }

  [[nodiscard]] bool IsWindowedAdapterToken(
    const fa::string& value
  )
  {
    return value.equals_no_case("windowed");
  }

  /**
   * Added in our engine implementation (issue #566): the `primary_adapter` value for
   * borderless full screen.
   */
  [[nodiscard]] bool IsBorderlessAdapterToken(
    const fa::string& value
  )
  {
    return value.equals_no_case("borderless");
  }

  // Issue #566: the frame starts borderless full screen at its display's own mode (SetUpBorderlessHead).
  bool sStartBorderless = false;

  // Issue #566: the display `/monitor N` or `/display N` names, from 1; 0 without one.
  [[nodiscard]] int CommandLineDisplay()
  {
    fa::vector<fa::string> args;
    if (
      (moho::CFG_GetArgOption("/monitor", 1, &args) || moho::CFG_GetArgOption("/display", 1, &args)) && !args.empty() &&
      IsPositiveIntegerArg(args[0])
    ) {
      return ParseIntegerArg(args[0]);
    }
    return 0;
  }

  // Issue #566: the chosen display's entry, or the primary display's when none is chosen. False before the window
  // system knows a display.
  [[nodiscard]] bool ChosenDisplayInfo(
    platform::window::DisplayInfo* const outInfo
  )
  {
    const std::vector<platform::window::DisplayInfo> displays = platform::window::ListDisplays();
    const int number = platform::window::ResolveDisplay(moho::APP_ChosenDisplay());
    if (number < 1 || number > static_cast<int>(displays.size())) {
      return false;
    }
    *outInfo = displays[static_cast<std::size_t>(number - 1)];
    return true;
  }

  /**
   * Added in our engine implementation (issue #566): borderless full screen (`primary_adapter` `borderless`,
   * `/borderless`): a full-screen head at the chosen display's own size and refresh rate.
   */
  void SetUpBorderlessHead(
    scfa::gal::Head& head
  )
  {
    head.mWindowed = true;
    platform::window::DisplayInfo display;
    if (ChosenDisplayInfo(&display) && display.pixelWidth > 0 && display.pixelHeight > 0) {
      head.mWidth = static_cast<std::uint32_t>(display.pixelWidth);
      head.mHeight = static_cast<std::uint32_t>(display.pixelHeight);
      head.framesPerSecond = static_cast<std::uint32_t>(std::max(0, display.refreshHz));
    }
    sStartBorderless = true;
  }

  void ApplyPackedAntiAliasing(
    scfa::gal::Head& head,
    const std::int32_t packedAntiAliasing
  )
  {
    head.antialiasingHigh = static_cast<std::uint32_t>(packedAntiAliasing >> 5);
    head.antialiasingLow = static_cast<std::uint32_t>(packedAntiAliasing & 0x1F);
  }

  void DestroyFrameWindow(
    WSupComFrame*& frameWindow
  )
  {
    if (frameWindow == nullptr) {
      return;
    }

    (void)frameWindow->Destroy();
    frameWindow = nullptr;
  }

  /**
   * Publishes the current primary-window bounds into `Local\\FullScreenPresentationModeInfo` shared memory for
   * fullscreen-presentation compatibility paths.
   */
  void PublishWindowedPresentationBounds(
    HWND const windowHandle
  )
  {
#if !SCFA_PLATFORM_WINDOWS
    // Windows' fullscreen-presentation shared memory; nothing reads it elsewhere (issue #255).
    (void)windowHandle;
#else
    HANDLE const mapping = ::CreateFileMappingW(
      INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(RECT), L"Local\\FullScreenPresentationModeInfo"
    );
    if (mapping == nullptr) {
      return;
    }

    auto* const windowRect = static_cast<RECT*>(::MapViewOfFile(mapping, FILE_MAP_WRITE, 0, 0, 0));
    if (windowRect == nullptr) {
      return;
    }

    ::GetWindowRect(windowHandle, windowRect);
    (void)::UnmapViewOfFile(windowRect);
#endif
  }

  /**
   * Appends one Lua debugger lane to the main window system menu:
   * separator, one placeholder entry, and one `Open Lua Debugger` command.
   */
  [[nodiscard]] BOOL AppendLuaDebuggerSystemMenu(
    HWND const windowHandle
  )
  {
#if !SCFA_PLATFORM_WINDOWS
    // No window system menu, and the Lua debugger is a window-library window (issue #260).
    (void)windowHandle;
    return FALSE;
#else
    HMENU const systemMenu = ::GetSystemMenu(windowHandle, FALSE);
    if (systemMenu == nullptr) {
      return FALSE;
    }

    (void)::AppendMenuW(systemMenu, MF_SEPARATOR, 0u, nullptr);
    (void)::AppendMenuW(systemMenu, MF_STRING, 1u, L"New Item");
    return ::AppendMenuW(systemMenu, MF_STRING, 2u, L"Open Lua Debugger");
#endif
  }

  /**
   * Executes one startup graphics-options setup chain: primary/secondary adapter settings, fidelity settings, shadow
   * quality, and anti-aliasing.
   */
  void ConfigureStartupGraphicsOptionGroups(
    const bool secondarySetupMode
  )
  {
    moho::SetupPrimaryAdapterSettings();
    moho::SetupSecondaryAdapterSettings(secondarySetupMode);
    moho::SetupDisplayAndCardSettings();
    // FAF hot-patch (FA-Binary-Patches UnlockUltraPreset.cpp): the stock chain
    // called `CreateFidelityPresets` here; the PE has five NOPs in its place.
    // That call rewrote the `fidelity_presets` option states and dropped Ultra
    // unless the pixel-shader profile was above 8, so options.lua's own preset
    // list (Ultra always present) now stays.
    moho::SetupFidelitySettings();
    moho::SetupShadowQualitySettings();
    moho::SetupAntiAliasingSettings();
  }
} // namespace

namespace moho
{
  namespace
  {
    // Issue #566: the Display option as SC_Display set it in this session; -1 until then.
    int sChosenDisplay = -1;
  } // namespace

  int APP_ChosenDisplay()
  {
    if (sChosenDisplay >= 0) {
      return sChosenDisplay;
    }
    if (const int display = CommandLineDisplay(); display != 0) {
      return display;
    }
    return std::max(0, OPTIONS_GetInt("display_monitor"));
  }

  void APP_SetChosenDisplay(
    const int number
  )
  {
    sChosenDisplay = std::max(0, number);
  }

  /**
   * Pulls a saved window origin back onto the monitor nearest to it. The bound is the far edge minus the window extent,
   * not the far edge itself.
   */
  void ClampPositionToMonitor(
    ShellPoint* const inOutPosition,
    const std::uint32_t width,
    const std::uint32_t height
  )
  {
    if (inOutPosition == nullptr) {
      return;
    }

    const POINT monitorPoint{inOutPosition->x, inOutPosition->y};
    const HMONITOR monitor = ::MonitorFromPoint(monitorPoint, MONITOR_DEFAULTTONEAREST);
    MONITORINFO monitorInfo{};
    monitorInfo.cbSize = sizeof(monitorInfo);
    if (monitor == nullptr || ::GetMonitorInfoW(monitor, &monitorInfo) == FALSE) {
      return;
    }

    // A window wider or taller than the monitor cannot fit; the max() then
    // wins and the origin sits on the near edge, which is the best available.
    const LONG rightBound = monitorInfo.rcMonitor.right - static_cast<LONG>(width);
    const LONG bottomBound = monitorInfo.rcMonitor.bottom - static_cast<LONG>(height);

    const LONG clampedX =
      (std::max)(monitorInfo.rcMonitor.left, (std::min)(static_cast<LONG>(inOutPosition->x), rightBound));
    const LONG clampedY =
      (std::max)(monitorInfo.rcMonitor.top, (std::min)(static_cast<LONG>(inOutPosition->y), bottomBound));

    inOutPosition->x = static_cast<std::int32_t>(clampedX);
    inOutPosition->y = static_cast<std::int32_t>(clampedY);
  }
} // namespace moho

/**
 * Flushes the ring and resets start/end indexes to zero.
 */
void CScApp::RollingFrameRates::Reset()
{
  if (start != end) {
    do {
      start = (start + 1) % 10;
    } while (start != end);
  }

  start = 0;
  end = 0;
}

/**
 * Writes one frame-time sample to the ring, advances start when full,
 * advances end, and returns the div carry from old_end+1.
 */
std::int32_t CScApp::RollingFrameRates::Push(
  const float deltaSeconds
)
{
  const std::int32_t oldEnd = end;
  const std::int32_t next = (oldEnd + 1) % 10;

  vals[oldEnd] = deltaSeconds;
  if (next == start) {
    start = (start + 1) % 10;
  }

  end = next;
  return (oldEnd + 1) / 10;
}

/**
 * Copies the active ring window to a scratch buffer, sorts it,
 * and returns the middle sample.
 */
float CScApp::RollingFrameRates::Median() const
{
  std::array<float, 10> samples{};
  int cursor = start;
  int count = 0;

  while (cursor != end && count < 10) {
    samples[static_cast<std::size_t>(count)] = vals[cursor];
    cursor = (cursor + 1) % 10;
    ++count;
  }

  if (count == 0) {
    return 0.0f;
  }

  std::sort(samples.begin(), samples.begin() + count);
  return samples[static_cast<std::size_t>(count / 2)];
}

float CScApp::RollingFrameRates::Mean() const
{
  float sum = 0.0f;
  int count = 0;
  for (int cursor = start; cursor != end && count < 10; cursor = (cursor + 1) % 10) {
    sum += vals[cursor];
    ++count;
  }
  return count == 0 ? 0.0f : sum / static_cast<float>(count);
}

namespace
{
  /**
   * Added in our engine implementation: which frame time advances the session clock in replays
   * and single-player sessions, and in network sessions when `wld_FrameClockNetwork` is set.
   * - 0: the median of the last frames. When one frame per beat is long (the one that applies
   *   the beat) and the rest are short, the median is a short frame, so the game runs slower
   *   than real time even though both threads keep up.
   * - 1: the mean of the same frames, which adds up to real time.
   * - 2: the frame's own wall time.
   */
  int wld_FrameClock = 1;

  moho::TConVar<int> gTConVar_wld_FrameClock(
    "wld_FrameClock",
    "Replays and single player: 0 advances the game clock by the median frame time (original), 1 by "
    "the mean, 2 by each frame's own time.",
    &wld_FrameClock
  );

  /**
   * Added in our engine implementation: lets `wld_FrameClock` apply in network sessions too, where
   * the clock also sets when this client issues beats to the other clients. Off by default: with a
   * retail client in the session the mean gave no reliable gain and more frames with no beat ready
   * (docs/reference/SWITCHES.md).
   */
  int wld_FrameClockNetwork = 0;

  moho::TConVar<int> gTConVar_wld_FrameClockNetwork(
    "wld_FrameClockNetwork",
    "Network sessions: 1 applies wld_FrameClock, 0 keeps the original median frame time.",
    &wld_FrameClockNetwork
  );

  /**
   * Added in our engine implementation: when the clock follows real time, it starts its window
   * afresh once the session's first tick is on screen. Otherwise the long first frame of play stays
   * in the mean and the clock repays it by rushing the next ticks out a few milliseconds apart.
   */
  int wld_FrameClockOpening = 1;

  moho::TConVar<int> gTConVar_wld_FrameClockOpening(
    "wld_FrameClockOpening",
    "1 drops the long first frame of play from the mean frame clock once the first tick is shown; 0 keeps it, and the "
    "clock rushes the next ticks to repay it.",
    &wld_FrameClockOpening
  );

  // Added in our engine implementation, debugging aid: tags the frame sampler's stack
  // dump (FrameSampler.h).
  moho::TConVar<int> gTConVar_dbg_FrameSamplerPhase(
    "dbg_FrameSamplerPhase",
    "With SCFA_FRAME_SAMPLER and SCFA_FRAME_SAMPLER_DUMP set: samples taken while this is not 0 are counted by whole "
    "call "
    "stack and written to <dump>.<phase>.folded when it changes.",
    &scfa::diag::dbg_FrameSamplerPhase
  );
} // namespace

/**
 * Initializes core CScApp runtime fields after IWinApp base construction.
 */
CScApp::CScApp()
  : IWinApp("SupCom", "SupremeCommander")
  , usingScreensaver(0)
  , initialized(0)
  , isMinimized(0)
  , reserved4A{0, 0}
  , supcomFrame(nullptr)
  , frame(nullptr)
  , firstFramePending(1)
  , reserved55{0, 0, 0}
  , curTime()
  , framerates{}
{
  // FA ctor calls scfa::time::Timer::Timer/Reset and zeroes ring indexes.
  curTime.Reset();
  framerates.start = 0;
  framerates.end = 0;
  moho::APP_InitializeIdentity();
}

/**
 * Clears rolling framerate state, then tears down IWinApp base state.
 */
CScApp::~CScApp()
{
  framerates.Reset();
}

/**
 * Performs app startup bootstrap. This first-pass lift keeps the ordering around common-service init, timing/ring
 * reset, and screensaver suppression used by the render loop path.
 */
bool CScApp::Init()
{
  moho::APP_InitializeIdentity();
  framerates.Reset();
  curTime.Reset();
  firstFramePending = 1;
  initialized = 0;
  isMinimized = 0;

  // Added in our engine implementation: the same C runtime math results on every processor
  // (platform/FpControl.h).
  platform::UseBaselineCrtMath();

  if (moho::CFG_GetArgOption("/splash", 0, nullptr)) {
    const fa::string splashImagePath = BuildSplashImagePath();
    moho::WINX_InitSplash(splashImagePath.c_str());
  }

  if (!AppInitCommonServices()) {
    return false;
  }
  moho::LIBRARY_MountFetchedMaps(); // Added in our engine implementation

  ApplyEarlyStartupConvars(); // Added in our engine implementation

  fa::vector<fa::string> preferenceArgs;
  if (moho::CFG_GetArgOption("/prefs", 1, &preferenceArgs) && !preferenceArgs.empty()) {
    moho::USER_LoadPreferences(preferenceArgs[0]);
  } else {
    moho::USER_LoadPreferences(fa::string("Game.prefs"));
  }

  // Added in our engine implementation (res_UiScriptChunkCache): the user interface's scripts
  // from compiled chunks.
  moho::SCR_BeginUiScriptChunkCache();
  // Added in our engine implementation (snd_CreateEarly): the audio engine comes up
  // alongside the device below.
  moho::USER_StartSoundEarly();

  // The user-side Lua bootstrap. It must precede UI_Init, because that pulls in
  // key mappings and options, and those reach back into Lua through SCR_Import.
  //
  // userInit.lua sets __language and then doscripts globalInit.lua, which is
  // what replaces the `import` C stub (LS_import, which just pushes false)
  // with the real Lua one. Run it any later and those early imports get the
  // stub: SCR_Import hands back a boolean and the callers fail with
  // "index expected but got boolean".
  (void)moho::SCR_LuaDoScript(moho::USER_GetLuaState(), "/lua/userInit.lua", nullptr);

  moho::USER_EnsureDocumentDirectories();

  fa::vector<fa::string> profileArgs;
  if (moho::CFG_GetArgOption("/profile", 1, &profileArgs) && !profileArgs.empty()) {
    moho::USER_SetCurrentProfile(profileArgs[0]);
  }

  // Added in our engine implementation (issue #560): the game known to Steam, its overlay in the process
  // before any device.
  moho::STEAM_Start();
  PrepareDeviceEarly(); // Added in our engine implementation (ren_PrepareDeviceEarly): the graphics_api option needs
                        // userInit.lua
  StartCommandLineSessionEarly(); // Added in our engine implementation (wld_EarlyCommandLineSession)

  // FAF patches that out - the `jnz` past the check is an unconditional `jmp`
  // (E9). Kept as a plain call to match, with no mutex: reinstating one would
  // change shipped behaviour.
  [[maybe_unused]] const bool debugFacilitiesEnabled = moho::USER_DebugFacilitiesEnabled();

  // "SCMain AppInit 5". Enumerates /fonts/*.ttf and registers each with
  // AddFontMemResourceEx.
  moho::REN_Init();

  moho::UI_Init();
  const bool deviceCreated = CreateDevice();
  // Added in our engine implementation (wld_EarlyCommandLineSession): an early load's unit icons may
  // use the device now, or find there is none, as a load that starts after this does.
  moho::WLD_HoldDeviceUse(false);
  if (!deviceCreated) {
    // Added in our engine implementation: the original game ended here without a word.
    moho::WIN_OkBox("Forged Alliance", ("The game can't start its graphics.\n" + sDeviceFailures).c_str());
    return false;
  }

  moho::WIN_SetMainWindow(supcomFrame);

  if (!::SystemParametersInfoW(SPI_GETSCREENSAVEACTIVE, 0, &usingScreensaver, 0)) {
    usingScreensaver = 0;
  }

  if (!::SystemParametersInfoW(SPI_SETSCREENSAVEACTIVE, 0, nullptr, 0)) {
    scfa::Warnf("could not disable the screensaver");
  }

  scfa::gal::Device* const device = scfa::gal::Device::GetInstance();
  scfa::gal::DeviceContext* const context = device->GetDeviceContext();
  if (context->GetHeadCount() > 0) {
    const scfa::gal::Head& primaryHead = context->GetHead(0);
    if (primaryHead.mWindowed && primaryHead.mHandle != nullptr) {
      PublishWindowedPresentationBounds(static_cast<HWND>(primaryHead.mHandle));
    } else if (!primaryHead.mWindowed && primaryHead.mHandle != nullptr && moho::USER_DebugFacilitiesEnabled()) {
      (void)AppendLuaDebuggerSystemMenu(static_cast<HWND>(primaryHead.mHandle));
    }
  }

  // CreateDevice ends at func_SetupBasicMovieManager and never calls this.
  moho::OPTIONS_Apply();
  moho::USER_FinishSoundEarly();

  // Single windowed head only: optionally pin the cursor to the client area.
  if (context->GetHeadCount() == 1 && context->GetHead(0).mWindowed) {
    if (moho::OPTIONS_GetInt("lock_fullscreen_cursor_to_window") == 1) {
      moho::APP_LockCursor(*supcomFrame);
    }
  }

  return true;
}

/**
 * Drives per-frame app timing state, including heap stat publishing,
 * scoped timebar instrumentation, command-line fixed framerate override
 * handling, audio/task/sofdec frame dispatch, camera manager/render
 * frame updates, one-time session bootstrap, and minimized wait-handle/timer
 * routing.
 */
namespace
{
  bool sc_FrameTimeCarry = true;
  float sFrameCapCarryMs = 0.0f;

  moho::TConVar<bool> gTConVar_sc_FrameTimeCarry(
    "sc_FrameTimeCarry",
    "A frame that sc_FrameTimeClamp released late gives that time back to the next frame (1, the default), so the "
    "cap is held on average, or doesn't (0). Read each frame.",
    &sc_FrameTimeCarry
  );

#if SCFA_PLATFORM_ANDROID // a phone stops an app the player leaves (platform/Background.h)
  /** Added in our engine implementation: says what would have to go on if the player left the app now. */
  void TellWhatGoesOn()
  {
    using moho::EWldFrameAction;
    const EWldFrameAction action = moho::WLD_GetFrameAction();
    const bool playing = action == EWldFrameAction::Playing && !moho::REN_BackdropActive();
    const moho::CWldSession* const game = playing ? moho::WLD_GetActiveSession() : nullptr;

    moho::UnderWay underWay;
    underWay.here = platform::background::PlayerIsHere();
    underWay.playing = playing;
    underWay.loading =
      action != EWldFrameAction::Playing && action != EWldFrameAction::Inactive && action != EWldFrameAction::Exit;
    bool withOthers = moho::NET_UDPConnectorOpen() || moho::NET_TCPConnectorOpen();
#if SCFA_SERVER_MODE
    withOthers = withOthers || scfa::remote::ServerSessionUp(); // a lobby or game on our servers
#endif
    underWay.network = withOthers && (game == nullptr || game->IsGameOver == 0);
    underWay.asking = moho::ONLINE_Asking();
    underWay.downloading = moho::LIBRARY_Downloading() || moho::UPDATES_Downloading();

    static moho::BackgroundRule rule;
    platform::background::Set(rule.NeedOf(underWay, moho::BackgroundRule::Clock::now()));
  }
#endif
} // namespace

void CScApp::Main()
{
  SCFA_PROFILE_ZONE_NAMED("AppFrame");
  moho::CTimeBarSection appFrameSection("AppFrame");
  PublishAllocatorHeapStats();
  UpdateAddressSpaceMonitor();
  moho::WIN_SetMainWindow(supcomFrame);

  moho::ISTIDriver* const simDriver = moho::WLD_GetDriver();
  if (simDriver != nullptr) {
    if (moho::CWaitHandleSet* const waitHandleSet = moho::WIN_GetWaitHandleSet()) {
      waitHandleSet->RemoveHandle(simDriver->GetSyncDataAvailableEvent());
    }
  }

  float frameSeconds = 0.0f;
  float fixedFrameSeconds = -1.0f;
  if (firstFramePending != 0) {
    firstFramePending = 0;
    curTime.Reset();
  } else {
    fixedFrameSeconds = TryReadFixedFrameDeltaSeconds();
    if (fixedFrameSeconds > 0.0f) {
      frameSeconds = fixedFrameSeconds;
    } else {
      float elapsed = curTime.ElapsedMilliseconds();
      // Changed in our engine implementation (sc_FrameTimeCarry): a wait ends late, as it sleeps in whole
      // milliseconds, and each frame's clock starts over. The next frame gets that time back, or a 4 ms cap holds
      // 215 FPS with frames to spare. At most half the cap, so a long frame isn't followed by a burst. Added in
      // our engine implementation (ren_FpsLimit, ren_MaxFps, /maxfps): the clamp is the limit's frame time while
      // one is set.
      const float frameClamp = moho::FrameLimiterShortestFrameMs();
      const float shortestFrame = frameClamp - sFrameCapCarryMs;
      if (shortestFrame > elapsed) {
        moho::WIN_SetWakeupTimer(shortestFrame - elapsed);
        return;
      }
      sFrameCapCarryMs = sc_FrameTimeCarry ? std::min(elapsed - shortestFrame, frameClamp * 0.5f) : 0.0f;
      frameSeconds = static_cast<float>(elapsed * 0.001);
    }

    curTime.Reset();
  }

  // Added in our engine implementation: a minute's frame and sim times in the log, for stutter reports.
  if (std::string pace = moho::PACE_Frame(moho::WLD_GetActiveSession() != nullptr, frameSeconds); !pace.empty()) {
    pace += moho::REN_DynamicRenderScaleReport();
#if SCFA_PLATFORM_ANDROID // Android reports thermal throttling
    const int status = platform::power::ThermalStatus();
    if (status >= 0) {
      scfa::Logf("Pace: %s; thermal status %d/6", pace.c_str(), status);
    } else {
      scfa::Logf("Pace: %s; thermal status unavailable", pace.c_str());
    }
#else
    scfa::Logf("Pace: %s", pace.c_str());
#endif
  }

  scfa::diag::FrameSamplerMark();       // debugging aid, off unless SCFA_FRAME_SAMPLER is set
  moho::ui_texture_prefetch::OnFrame(); // Added in our engine implementation (ui_TexturePrefetch)

#if SCFA_PLATFORM_ANDROID // a phone's cores differ in speed
  moho::KeepToFastCores();
#endif

  // Added in our engine implementation (wld_FrameClock): the clock may follow real time, in network
  // sessions only with wld_FrameClockNetwork. With wld_FrameClockOpening it then drops the session's
  // opening frames (its long first frame of play) from the window once its first tick is on screen;
  // the median ignores one long frame, so the original clock keeps its window.
  // Issue #797: a game on our servers issues no beats, so its clock only says when to show the server's views. On the
  // median, a late game whose beat frames are long ran its display slower than the server sends, and fell behind.
  const bool realTimeClock = fixedFrameSeconds <= 0.0f && wld_FrameClock != 0 &&
    (moho::SIM_GetSessionPacing() != moho::ESimSessionPacing::Network || wld_FrameClockNetwork != 0 ||
     ServerSessionStarted());
  if (moho::WLD_TakeFrameClockReset() && realTimeClock && wld_FrameClockOpening != 0) {
    framerates.Reset();
  }
  (void)framerates.Push(frameSeconds);
  // FAF FA-Binary-Patches (hooks/GetFPS.cpp): StoreFPS keeps the frame time it
  // finds being pushed here as OnRenderWorld's `delta`.
  moho::UI_SetRenderWorldFrameSeconds(frameSeconds);
  // Added in our engine implementation (replay timeline): a fast-forward spends its frames on the sim, with the
  // world neither drawn nor heard.
  const bool fastForwarding = moho::gReplayFastForward.load(std::memory_order_relaxed);
  if (!fastForwarding) {
    // Added in our engine implementation: back on the new output when Windows' default
    // sound output changed.
    moho::SND_RecoverOutput();
    moho::SND_Frame();
  }
  moho::DISK_UpdateWatcher();
  moho::ONLINE_Frame(); // Added in our engine implementation (in-game launcher): nothing until its Lua is used
  // Added in our engine implementation (issue #720): a game with carried players joins its simulating PC.
  if (moho::SIMULATE_Frame() == moho::ESimulateStart::Failed && gShellApp != nullptr) {
    gShellApp->ExitMainLoop();
  }
  moho::STEAM_Frame(); // Added in our engine implementation (issue #560)

  float smoothedFrameSeconds = fixedFrameSeconds > 0.0f ? fixedFrameSeconds : framerates.Median();
  if (realTimeClock) {
    smoothedFrameSeconds = wld_FrameClock == 2 ? frameSeconds : framerates.Mean();
  }
  // Added in our engine implementation (issue #275): false outside a client
  // started with /rejoin.
  if (moho::REJOIN_SetupPending()) {
    fa::string failureReason;
    bool failed = false;
    fa::auto_ptr<moho::SWldSessionInfo> sessionInfo = moho::REJOIN_PollSetup(&failureReason, &failed);
    if (sessionInfo.get() != nullptr) {
      moho::UI_UpdateRejoinScreen("", -1.0f);
      moho::WLD_BeginSession(sessionInfo);
    } else if (failed) {
      scfa::Warnf("REJOIN: refused: %s", failureReason.c_str());
      moho::UI_UpdateRejoinScreen("", -1.0f);
      moho::WIN_OkBox("Ack!", scfa::STR_Printf("Unable to rejoin the game.\n\n%s", failureReason.c_str()).c_str());
      (void)moho::UI_StartSplashScreens();
    } else {
      const float progress = moho::REJOIN_SetupProgress();
      moho::UI_UpdateRejoinScreen(progress >= 0.0f ? "transfer" : "connecting", progress);
    }
  }

#if SCFA_PLATFORM_ANDROID // a phone stops an app the player leaves (platform/Background.h)
  TellWhatGoesOn(); // before the session's step, which loads for seconds with the window system's events read in it
  if (platform::background::TakeGraphicsReset()) {
    moho::CON_Execute("UI_Lua import('/lua/options/optionslogic.lua').ScfaResetGraphics()");
  }
#endif
  if (!moho::WLD_Frame(smoothedFrameSeconds) && gShellApp != nullptr) {
    gShellApp->ExitMainLoop();
  }

  moho::CWldSession* const activeSession = moho::WLD_GetActiveSession();
  std::int32_t gameTick = activeSession != nullptr ? activeSession->mGameTick : 0;
  float simDeltaSeconds = activeSession != nullptr ? activeSession->mTimeSinceLastTick : 0.0f;
  // Added in our engine implementation (moho::gAppIdleClock): the editor's clock between sessions, in ticks and
  // the fraction of one.
  static double idleTicks = 0.0;
  if (activeSession == nullptr && moho::gAppIdleClock) {
    idleTicks += static_cast<double>(frameSeconds) * 10.0;
    gameTick = static_cast<std::int32_t>(idleTicks);
    simDeltaSeconds = static_cast<float>(idleTicks - static_cast<double>(gameTick));
  }
  if (!fastForwarding) {
    moho::CAM_GetManager()->Frame(simDeltaSeconds, frameSeconds);
  }
  if (moho::sUserStage != nullptr) {
    SCFA_PROFILE_ZONE_NAMED("UserStage");
    moho::sUserStage->UserFrame();
  }
  ::ADXM_ExecMain();
  if (!fastForwarding) {
    moho::REN_Frame(gameTick, simDeltaSeconds, frameSeconds);
    if (moho::IUserSoundManager* const userSound = moho::USER_GetSound(); userSound != nullptr) {
      userSound->Frame(simDeltaSeconds, frameSeconds);
    }
  }

  if (moho::IUIManager* const uiManager = moho::UI_GetManager()) {
    uiManager->UpdateFrameRate(frameSeconds);
  }

  bool minimizedNow = false;
  if (moho::sMainWindow != nullptr) {
    const HWND windowHandle = reinterpret_cast<HWND>(static_cast<std::uintptr_t>(moho::sMainWindow->GetHandle()));
    minimizedNow = windowHandle != nullptr && ::IsIconic(windowHandle) != FALSE;
  }

  if (minimizedNow) {
    if (ServerSessionStarted()) {
      // Added in our engine implementation: a game that draws from a server's views takes them in this loop, so a
      // minimised one that waited for a window message took none: its server counted the player as gone after half
      // a minute, and a simulating program left the game. It keeps running, with nothing drawn.
      moho::WIN_SetWakeupTimer(10.0f);
    } else if (activeSession != nullptr) {
      const float delayToNextBeatSeconds = activeSession->GetDelayToNextBeat();
      if (delayToNextBeatSeconds > 0.0f) {
        moho::WIN_SetWakeupTimer(delayToNextBeatSeconds * 1000.0f);
      } else if (simDriver != nullptr) {
        if (moho::CWaitHandleSet* const waitHandleSet = moho::WIN_GetWaitHandleSet()) {
          waitHandleSet->AddHandle(simDriver->GetSyncDataAvailableEvent());
        }
      }
    } else if (
      const moho::EWldFrameAction action = moho::WLD_GetFrameAction(); action != moho::EWldFrameAction::Inactive &&
      action != moho::EWldFrameAction::Playing && action != moho::EWldFrameAction::Exit
    ) {
      // Fixed in our engine implementation: a game being loaded while minimized has no active session yet, so
      // nothing above woke the loop and each loading step waited for the next window message (an 8,000-unit
      // replay took 362.7 s to its first tick minimized, 3.7 s shown). Keep stepping the load every 10 ms.
      moho::WIN_SetWakeupTimer(10.0f);
    } else if (moho::ONLINE_Running()) {
      // Added in our engine implementation (issue #556): the in-game launcher, minimized, keeps running ten times a
      // second (nothing is drawn) instead of waiting for a window message: a match found is answered and its alert
      // plays.
      moho::WIN_SetWakeupTimer(100.0f);
    }
  } else if (moho::CD3DDevice* const device = moho::D3D_GetDevice(); device != nullptr) {
    device->Refresh();
  }

  moho::UI_ProcessIdleGC();
  moho::REN_SaveGlyphCache(false);          // Added in our engine implementation (ren_GlyphCache)
  moho::SCR_FlushUiScriptChunkCache(false); // Added in our engine implementation (res_UiScriptChunkCache)

  if (initialized == 0) {
    moho::gSimDefaultWorkers = 4; // Added in our engine implementation, see its declaration
    // Added in our engine implementation: the 70-tick Lua collection on up to 8 threads (lua_GcWorkers).
    moho::gLuaGcDefaultWorkers = 8;
    InitializeSessionFromCommandLine();
    initialized = 1;
  }

  if (minimizedNow != (isMinimized != 0)) {
    moho::SND_Mute(minimizedNow);
    if (moho::IUIManager* const uiManager = moho::UI_GetManager()) {
      uiManager->SetMinimized(minimizedNow);
    }
    scfa::Logf("Minimized %s", minimizedNow ? "true" : "false");
  }

  isMinimized = minimizedNow ? 1 : 0;
}

/**
 * App shutdown teardown, tears down the world session, launcher link and the UI, finalizes the session loader (vtable
 * slot 6), destroys the movie manager, shuts D3D down and drops the main-window and viewport pointers.
 */
void CScApp::Destroy()
{
  if (!::SystemParametersInfoW(SPI_SETSCREENSAVEACTIVE, usingScreensaver, nullptr, 0)) {
    scfa::Warnf("could not restore the screensaver");
  }

  // Added in our engine implementation (issue #779): the sim-speed probe's sim uses the loader, the sim's worker pool
  // and the preferences, which go below or with the statics after this.
  if (moho::gStopBackgroundSim != nullptr) {
    moho::gStopBackgroundSim();
  }
  moho::REN_SaveGlyphCache(true);          // Added in our engine implementation (ren_GlyphCache)
  moho::SCR_FlushUiScriptChunkCache(true); // Added in our engine implementation (res_UiScriptChunkCache)
  moho::WLD_Teardown();
  moho::ONLINE_Shutdown(); // Added in our engine implementation (in-game launcher), before launcher link goes
  moho::SIMULATE_Stop();   // Added in our engine implementation (issue #720): this PC's simulating program ends too
  moho::LAUNCHLINK_Shutdown();
  moho::STEAM_Stop();                  // Added in our engine implementation (issue #560)
  moho::ui_texture_prefetch::OnExit(); // Added in our engine implementation (ui_TexturePrefetch)
  moho::UI_Exit();
  moho::GetWldSessionLoader()->Finalize();
  moho::DestroyMovieManagerSingleton();
  moho::D3D_Exit();
  moho::WIN_SetMainWindow(nullptr);
  moho::ren_Viewport = nullptr;
  moho::SND_Shutdown();
  moho::SCR_DestroyDebugWindow();
  moho::USER_SavePreferences();

  if (supcomFrame != nullptr) {
    (void)supcomFrame->Destroy();
  }
  if (frame != nullptr) {
    (void)frame->Destroy();
  }

  ::ClipCursor(nullptr);
}

namespace
{
  /**
   * Added in our engine implementation: short name of a gal device API for the window
   * title, or null for the original Direct3D 9 path.
   */
  [[nodiscard]] const char* DeviceApiTitleName(
    const scfa::gal::DeviceApi api
  ) noexcept
  {
    switch (api) {
    case scfa::gal::DeviceApi::Direct3D10:
      return "D3D10";
    case scfa::gal::DeviceApi::Direct3D11:
      return "D3D11";
    case scfa::gal::DeviceApi::Direct3D12:
      return "D3D12";
    case scfa::gal::DeviceApi::Vulkan:
      return "Vulkan";
    default:
      return nullptr;
    }
  }

  /** Added in our engine implementation: a gal device API's name for the log. */
  [[nodiscard]] const char* DeviceApiLogName(
    const scfa::gal::DeviceApi api
  ) noexcept
  {
    switch (api) {
    case scfa::gal::DeviceApi::Direct3D10:
      return "Direct3D 10";
    case scfa::gal::DeviceApi::Direct3D11:
      return "Direct3D 11";
    case scfa::gal::DeviceApi::Direct3D12:
      return "Direct3D 12";
    case scfa::gal::DeviceApi::Vulkan:
      return "Vulkan";
    default:
      return "Direct3D 9";
    }
  }

  /**
   * Added in our engine implementation: the renderers CScApp::CreateDevice tries, in order. A command-line switch wins
   * (/D3D10 as shipped; /d3d9, /d3d11, /d3d12, /vulkan).
   */
  [[nodiscard]] std::vector<scfa::gal::DeviceApi> RendererAttemptOrder(
    const bool logChoice = true
  )
  {
    using scfa::gal::DeviceApi;
    // Added in our engine implementation (the map editor, moho::gAppRenderers): its own
    // renderers, and only those.
    if (!moho::gAppRenderers.empty()) {
      return moho::gAppRenderers;
    }
    const auto explicitApi = [](const DeviceApi api) {
#if SCFA_PLATFORM_POSIX
      // Vulkan is the POSIX clients' only renderer (cmake/ScfaPosixClient.cmake): no Direct3D 9 to fall back to.
      return std::vector<DeviceApi>{api};
#else
      return (api == DeviceApi::Direct3D9) ? std::vector<DeviceApi>{api}
                                           : std::vector<DeviceApi>{api, DeviceApi::Direct3D9};
#endif
    };
    if (moho::CFG_GetArgOption("/D3D10", 0, nullptr)) {
      return {DeviceApi::Direct3D10};
    }
    static constexpr std::pair<const char*, DeviceApi> kSwitches[] = {
      {"/d3d9", DeviceApi::Direct3D9},
      {"/d3d11", DeviceApi::Direct3D11},
      {"/d3d12", DeviceApi::Direct3D12},
      {"/vulkan", DeviceApi::Vulkan},
    };
    for (const auto& [name, api] : kSwitches) {
      if (moho::CFG_GetArgOption(name, 0, nullptr)) {
        if (logChoice) {
          scfa::Logf("renderer: %s from the command line", DeviceApiLogName(api));
        }
        return explicitApi(api);
      }
    }

    const fa::string option = moho::OPTIONS_GetString("graphics_api");
    if (logChoice) {
      scfa::Logf("graphics_api option: %s", option.empty() ? "(unset)" : option.c_str());
    }
    static constexpr std::pair<const char*, DeviceApi> kOptions[] = {
      {"d3d9", DeviceApi::Direct3D9},
      {"d3d11", DeviceApi::Direct3D11},
      {"d3d12", DeviceApi::Direct3D12},
      {"vulkan", DeviceApi::Vulkan},
    };
    for (const auto& [name, api] : kOptions) {
      if (option == name) {
        return explicitApi(api);
      }
    }
#if SCFA_PLATFORM_POSIX
    // The Linux and macOS clients build the Vulkan renderer alone (cmake/ScfaPosixClient.cmake).
    return {DeviceApi::Vulkan};
#elif SCFA_ARCH_X86
    // The 32-bit build starts Direct3D 11 first: Direct3D 12 there faults the
    // GPU (an SM MMU fault, "device hung") on NVIDIA's 32-bit driver after
    // minutes of play, which the x64 build of the same code does not. It
    // stays available with /d3d12 or graphics_api = d3d12.
    return {DeviceApi::Direct3D11, DeviceApi::Vulkan, DeviceApi::Direct3D12, DeviceApi::Direct3D9};
#else
    return {DeviceApi::Direct3D12, DeviceApi::Vulkan, DeviceApi::Direct3D11, DeviceApi::Direct3D9};
#endif
  }

  bool ren_PrepareDeviceEarly = true;
  moho::TConVar<bool> gTConVar_ren_PrepareDeviceEarly(
    "ren_PrepareDeviceEarly",
    "Create the Direct3D 12 device on a helper thread once userInit.lua has run, while the fonts, the user "
    "interface and the window are set up (1, the default), or when the window is created (0). Read at startup: "
    "/nodeviceearly sets 0.",
    &ren_PrepareDeviceEarly
  );

  /**
   * Added in our engine implementation (`ren_PrepareDeviceEarly`): when Direct3D 12 is the first renderer CreateDevice
   * will try, its device starts being created now (`scfa::gal::D3D12_PrepareDeviceEarly`).
   */
  void PrepareDeviceEarly()
  {
    if (moho::CFG_GetArgOption("/nodeviceearly", 0, nullptr)) {
      ren_PrepareDeviceEarly = false;
    }
#if SCFA_PLATFORM_WINDOWS
    if (ren_PrepareDeviceEarly && RendererAttemptOrder(false).front() == scfa::gal::DeviceApi::Direct3D12) {
      scfa::gal::D3D12_PrepareDeviceEarly();
    }
#endif
  }

  /**
   * Added in our engine implementation: appends the renderer actually created (when it isn't Direct3D 9) and the
   * `/title <label>` command-line label to the top-level window's title.
   */
  void ApplyWindowTitleDetails(
    const fa::string& baseTitle,
    const scfa::gal::DeviceContext& context
  )
  {
    fa::vector<fa::string> labelArgs;
    const bool hasLabel = moho::CFG_GetArgOption("/title", 1, &labelArgs) && !labelArgs.empty();
    const char* const apiName = DeviceApiTitleName(context.mDeviceType);
    if ((!hasLabel && apiName == nullptr) || moho::sMainWindow == nullptr) {
      return;
    }

    std::string title = baseTitle.c_str();
    if (apiName != nullptr) {
      title += " [";
      title += apiName;
      title += "]";
    }
    if (hasLabel) {
      title += " ";
      title += labelArgs[0].c_str();
    }

    const HWND windowHandle = reinterpret_cast<HWND>(static_cast<std::uintptr_t>(moho::sMainWindow->GetHandle()));
    if (const HWND topLevel = windowHandle != nullptr ? ::GetAncestor(windowHandle, GA_ROOT) : nullptr) {
      ::SetWindowTextA(topLevel, title.c_str());
    }
  }
  /**
   * Part of CScApp::CreateDevice: the heads and their sizes, from `/window`,
   * `/fullscreen` or `/windowed` on the command line, else from the adapter options.
   */
  void SetUpHeads(
    scfa::gal::DeviceContext& context,
    fa::vector<fa::string>& options,
    moho::IUserPrefs* const preferences,
    bool& windowedByCommandLine,
    bool& secondarySetupMode
  )
  {
    // Head 0 through a pointer: adding the second monitor's head can move the head list, so it is fetched
    // again after AddHead.
    scfa::gal::Head* primaryHead = &context.GetHead(0);
#if SCFA_PLATFORM_ANDROID // an app's one window is the whole screen of one display
    // Added in our engine implementation (the Android client): borderless full screen, whatever `primary_adapter`
    // holds (a desktop's resolution, `windowed`): an app changes no display mode.
    SetUpBorderlessHead(*primaryHead);
    return;
#endif
    if (TryGetWindowOptionArgs(&options)) {
      context.AddHead(scfa::gal::Head{});
      primaryHead = &context.GetHead(0); // AddHead may move the heads
      scfa::gal::Head& secondaryHead = context.GetHead(1);

      primaryHead->mWindowed = true;
      secondaryHead.mWindowed = true;
      primaryHead->mWidth = ClampAtLeast(moho::wnd_DefaultCreateWidth, ParseIntegerArg(options[0]));
      primaryHead->mHeight = ClampAtLeast(moho::wnd_DefaultCreateHeight, ParseIntegerArg(options[1]));

      if (options.size() == 4) {
        secondaryHead.mWidth = ClampAtLeast(moho::wnd_DefaultCreateWidth, ParseIntegerArg(options[2]));
        secondaryHead.mHeight = ClampAtLeast(moho::wnd_DefaultCreateHeight, ParseIntegerArg(options[3]));
      } else {
        secondaryHead.mWidth = primaryHead->mWidth;
        secondaryHead.mHeight = primaryHead->mHeight;
      }

      moho::sAdapterNotCLOverridden = 0;
    } else if (TryGetFullscreenOptionArgs(&options)) {
      primaryHead->mWindowed = true;
      primaryHead->mWidth = ClampAtLeast(moho::wnd_DefaultCreateWidth, ParseIntegerArg(options[0]));
      primaryHead->mHeight = ClampAtLeast(moho::wnd_DefaultCreateHeight, ParseIntegerArg(options[1]));
      moho::sAdapterNotCLOverridden = 0;
    } else if (TryGetWindowedOptionArgs(&options)) {
      primaryHead->mWindowed = false;
      primaryHead->mWidth = ClampAtLeast(moho::wnd_MinCmdLineWidth, ParseIntegerArg(options[0]));
      primaryHead->mHeight = ClampAtLeast(moho::wnd_MinCmdLineHeight, ParseIntegerArg(options[1]));
      moho::sAdapterNotCLOverridden = 0;
      windowedByCommandLine = true;
      secondarySetupMode = true;
    } else if (moho::CFG_GetArgOption("/borderless", 0, nullptr)) {
      // Added in our engine implementation (issue #566): borderless full screen from the command line,
      // as /fullscreen is.
      SetUpBorderlessHead(*primaryHead);
      moho::sAdapterNotCLOverridden = 0;
    } else {
      secondarySetupMode = true;

      const fa::string secondaryAdapter = moho::OPTIONS_GetString("secondary_adapter");
      const fa::string configuredPrimaryAdapter = moho::OPTIONS_GetString("primary_adapter");
      // Added in our engine implementation: Windowed Menu & Lobby starts in a window. Not with a second monitor's
      // head, which SC_PrimaryAdapter can't add back when the match starts.
      const bool secondHead =
        !IsBorderlessAdapterToken(configuredPrimaryAdapter) && !IsDisabledAdapterToken(secondaryAdapter);
      const bool startWindowedForMenu = configuredPrimaryAdapter != "overridden" &&
        !IsWindowedAdapterToken(configuredPrimaryAdapter) && !secondHead &&
        !moho::CFG_GetArgOption("/load", 0, nullptr) && !moho::CFG_GetArgOption("/replay", 0, nullptr) &&
        moho::OPTIONS_GetInt("windowed_menu") == 1;
      const fa::string primaryAdapter = startWindowedForMenu ? fa::string("windowed") : configuredPrimaryAdapter;
      if (preferences != nullptr) {
        // Tells windowedmenu.lua whether the window is in the menu's window already, so it doesn't switch again.
        preferences->SetBoolean(fa::string("scfa_windowed_menu_active"), startWindowedForMenu);
      }

      if (IsBorderlessAdapterToken(primaryAdapter)) {
        // Added in our engine implementation (issue #566): one head; the second adapter needs a
        // full-screen mode of its own.
        SetUpBorderlessHead(*primaryHead);
      } else if (!IsDisabledAdapterToken(secondaryAdapter) && !IsWindowedAdapterToken(primaryAdapter)) {
        context.AddHead(scfa::gal::Head{});
        primaryHead = &context.GetHead(0); // AddHead may move the heads
        scfa::gal::Head& secondaryHead = context.GetHead(1);
        primaryHead->mWindowed = true;
        secondaryHead.mWindowed = true;

        moho::ResolutionTriple primaryResolution{};
        if (moho::CFG_ParseResolutionTriple(primaryAdapter.c_str(), &primaryResolution)) {
          primaryHead->mWidth = static_cast<std::uint32_t>(primaryResolution.width);
          primaryHead->mHeight = static_cast<std::uint32_t>(primaryResolution.height);
          primaryHead->framesPerSecond = static_cast<std::uint32_t>(primaryResolution.framesPerSecond);
        }

        moho::ResolutionTriple secondaryResolution{};
        if (moho::CFG_ParseResolutionTriple(secondaryAdapter.c_str(), &secondaryResolution)) {
          secondaryHead.mWidth = static_cast<std::uint32_t>(secondaryResolution.width);
          secondaryHead.mHeight = static_cast<std::uint32_t>(secondaryResolution.height);
          secondaryHead.framesPerSecond = static_cast<std::uint32_t>(secondaryResolution.framesPerSecond);
        }
      } else if (!IsWindowedAdapterToken(primaryAdapter)) {
        moho::ResolutionTriple primaryResolution{};
        if (moho::CFG_ParseResolutionTriple(primaryAdapter.c_str(), &primaryResolution)) {
          primaryHead->mWindowed = true;
          primaryHead->mWidth = static_cast<std::uint32_t>(primaryResolution.width);
          primaryHead->mHeight = static_cast<std::uint32_t>(primaryResolution.height);
          primaryHead->framesPerSecond = static_cast<std::uint32_t>(primaryResolution.framesPerSecond);
        }
      } else {
        primaryHead->mWindowed = false;
        const fa::string widthKey("Windows.Main.width");
        const fa::string heightKey("Windows.Main.height");
        int firstWidth = 0;
        int firstHeight = 0;
        FirstWindowSize(&firstWidth, &firstHeight);
        int width = preferences != nullptr ? preferences->GetInteger(widthKey, firstWidth) : firstWidth;
        int height = preferences != nullptr ? preferences->GetInteger(heightKey, firstHeight) : firstHeight;
        moho::APP_CheckProfileWindowSize(&width, &height);
        primaryHead->mWidth = static_cast<std::uint32_t>(width);
        primaryHead->mHeight = static_cast<std::uint32_t>(height);
      }
    }
  }
} // namespace

void moho::APP_CheckProfileWindowSize(
  int* const width,
  int* const height
)
{
  int desktopWidth = 0;
  int desktopHeight = 0;
  if (
    !platform::window::GetDesktopSize(&desktopWidth, &desktopHeight) ||
    moho::IsWindowSizeOnDesktop(*width, *height, desktopWidth, desktopHeight)
  ) {
    return;
  }
  const int profileWidth = *width;
  const int profileHeight = *height;
  FirstWindowSize(width, height);
  scfa::Warnf(
    "display: the profile's window of %dx%d is no size for a desktop of %dx%d; the window starts at %dx%d",
    profileWidth,
    profileHeight,
    desktopWidth,
    desktopHeight,
    *width,
    *height
  );
}

/**
 * Builds gal::DeviceContext heads from command-line/preferences and
 * drives startup adapter/fidelity initialization.
 */
bool CScApp::CreateDevice()
{
  struct DeviceLockGuard
  {
    ~DeviceLockGuard()
    {
      moho::sDeviceLock = false;
    }
  };

  moho::sDeviceLock = true;
  DeviceLockGuard lockGuard{};

  fa::string title("Forged Alliance");
  fa::vector<fa::string> options;
  moho::IUserPrefs* const preferences = moho::USER_GetPreferences();

  // Added in our engine implementation: the renderers to try, in order
  // (RendererAttemptOrder). The context is built for the first; the loop below
  // swaps the API on failure. Only Direct3D 9 has a hardware cursor; the others
  // take the Windows cursor as /D3D10 does.
  const std::vector<scfa::gal::DeviceApi> rendererAttempts = RendererAttemptOrder();
  const bool useD3D10 = rendererAttempts.front() == scfa::gal::DeviceApi::Direct3D10;
  moho::d3d_WindowsCursor = rendererAttempts.front() != scfa::gal::DeviceApi::Direct3D9;
  scfa::gal::DeviceContext context(rendererAttempts.front());
  context.mVSync = moho::OPTIONS_GetInt("vsync") == 1;
  context.AddHead(scfa::gal::Head{});

  {
    scfa::gal::Head& defaults = context.GetHead(0);
    defaults.mWindowed = true;
    defaults.mWidth = static_cast<std::uint32_t>(moho::wnd_DefaultCreateWidth);
    defaults.mHeight = static_cast<std::uint32_t>(moho::wnd_DefaultCreateHeight);
    defaults.framesPerSecond = 60;
  }

  ShellPoint position = kShellDefaultPosition;
  bool windowedByCommandLine = false;
  bool secondarySetupMode = false;

  // Added in our engine implementation (moho::gAppWindowed): the map editor is always one window.
  // `mWindowed` is the full-screen flag (CreateAppFrame picks the frame style from it), so false
  // makes a window.
  if (moho::gAppWindowed) {
    scfa::gal::Head& editorHead = context.GetHead(0);
    editorHead.mWindowed = false;
    editorHead.mWidth = static_cast<std::uint32_t>(std::max(moho::wnd_DefaultCreateWidth, 1600));
    editorHead.mHeight = static_cast<std::uint32_t>(std::max(moho::wnd_DefaultCreateHeight, 1000));
  } else {
    SetUpHeads(context, options, preferences, windowedByCommandLine, secondarySetupMode);
  }
  // Fetched after SetUpHeads: the second monitor's head moves the head list.
  scfa::gal::Head& primaryHead = context.GetHead(0);

  // Changed in our engine implementation (issue #566): DeviceContext::mAdapter is 0 when `/adapter` is not given,
  // so the backends are told whether it chose (AdapterChoice::byIndex); else the Graphics card option names the
  // card, by name, so that one choice holds for every renderer.
  scfa::gal::AdapterChoice adapterChoice;
  if (
    context.GetHeadCount() == 1 && moho::CFG_GetArgOptionAliases(moho::CFG_GetAdapterOptionAliases(), 1, &options) &&
    !options.empty()
  ) {
    context.mAdapter = ParseIntegerArg(options[0]);
    adapterChoice.byIndex = true;
  } else if (!moho::gAppWindowed) {
    const fa::string chosenCard = moho::OPTIONS_GetString("graphics_adapter");
    if (!chosenCard.empty() && !chosenCard.equals_no_case("auto")) {
      adapterChoice.name = chosenCard.c_str();
    }
  }
  scfa::gal::SetAdapterChoice(adapterChoice);

  const bool hasMaximizeOption = moho::CFG_HasMaximizeOption();
  if (hasMaximizeOption) {
    moho::sAdapterNotCLOverridden = 0;
  }

  const bool maximizeFromPrefs =
    preferences != nullptr && preferences->GetBoolean(fa::string("Windows.Main.maximized"), false);
  const bool maximized = moho::gAppWindowed ||
    (!windowedByCommandLine && !primaryHead.mWindowed && (hasMaximizeOption || maximizeFromPrefs));

  platform::window::DisplayInfo chosenDisplay;
  if (!primaryHead.mWindowed) {
    if (moho::CFG_GetArgOption("/position", 2, &options) && options.size() >= 2) {
      position.x = ParseIntegerArg(options[0]);
      position.y = ParseIntegerArg(options[1]);
    } else if (CommandLineDisplay() != 0 && ChosenDisplayInfo(&chosenDisplay)) {
      // Added in our engine implementation (issue #566): `/monitor N` without `/position` centres the
      // window on display N.
      position.x = chosenDisplay.x + (chosenDisplay.width - static_cast<int>(primaryHead.mWidth)) / 2;
      position.y = chosenDisplay.y + (chosenDisplay.height - static_cast<int>(primaryHead.mHeight)) / 2;
    } else if (preferences != nullptr) {
      position.x = preferences->GetInteger(fa::string("Windows.Main.x"), position.x);
      position.y = preferences->GetInteger(fa::string("Windows.Main.y"), position.y);
    }

    moho::ClampPositionToMonitor(&position, primaryHead.mWidth, primaryHead.mHeight);
  } else if (context.GetHeadCount() == 1) {
    // Added in our engine implementation (issue #566): full screen goes on the chosen display (`/monitor`, the
    // Display option), else on the display `/position` points into.
    int display = moho::APP_ChosenDisplay();
    if (display == 0 && moho::CFG_GetArgOption("/position", 2, &options) && options.size() >= 2) {
      display = platform::window::DisplayAtPoint(ParseIntegerArg(options[0]), ParseIntegerArg(options[1]));
    }
    const std::vector<platform::window::DisplayInfo> displays = platform::window::ListDisplays();
    display = display != 0 ? platform::window::ResolveDisplay(display) : 0;
    if (display >= 1 && display <= static_cast<int>(displays.size())) {
      position.x = displays[static_cast<std::size_t>(display - 1)].x;
      position.y = displays[static_cast<std::size_t>(display - 1)].y;
    }
  }

  const std::int32_t packedAntiAliasing = moho::OPTIONS_GetInt("antialiasing");
  ApplyPackedAntiAliasing(primaryHead, packedAntiAliasing);
  if (context.GetHeadCount() > 1) {
    ApplyPackedAntiAliasing(context.GetHead(1), packedAntiAliasing);
  }

  // Added in our engine implementation: the renderers are tried in order with
  // the same window settings. One whose device cannot be created and set up
  // (CreateAppFrame logs the GAL error) hands over to the next, which runs only
  // when all of them failed.
  const scfa::gal::DeviceContext requestedContext = context;
  bool created = false;
  for (std::size_t attempt = 0U; attempt < rendererAttempts.size() && !created; ++attempt) {
    const scfa::gal::DeviceApi api = rendererAttempts[attempt];
    if (attempt != 0U) {
      context = requestedContext;
      context.mDeviceType = api;
      moho::d3d_WindowsCursor = api != scfa::gal::DeviceApi::Direct3D9;
    }
    if (rendererAttempts.size() > 1U) {
      scfa::Logf("renderer: trying %s", DeviceApiLogName(api));
    }
    created = CreateAppFrame(title, maximized, position, context);
    if (!created && attempt + 1U < rendererAttempts.size()) {
      scfa::Warnf(
        "%s is unavailable; falling back to %s", DeviceApiLogName(api), DeviceApiLogName(rendererAttempts[attempt + 1U])
      );
    }
  }
  if (!created) {
    moho::d3d_WindowsCursor = useD3D10;
  }

  // Added in our engine implementation (moho::gAppRenderers): the map editor has no
  // Direct3D 9 or 10 fallback, and neither has another system than Windows.
  if (!created && (!moho::gAppRenderers.empty() || !SCFA_PLATFORM_WINDOWS)) {
    return false;
  }

  if (!created) {
    scfa::gal::DeviceContext fallbackContext(
      useD3D10 ? scfa::gal::DeviceApi::Direct3D10 : scfa::gal::DeviceApi::Direct3D9
    );
    context = fallbackContext;

    scfa::gal::Head fallbackHead{};
    fallbackHead.mWindowed = true;
    fallbackHead.mWidth = static_cast<std::uint32_t>(moho::wnd_DefaultCreateWidth);
    fallbackHead.mHeight = static_cast<std::uint32_t>(moho::wnd_DefaultCreateHeight);
    context.AddHead(fallbackHead);

    if (!CreateAppFrame(title, false, position, context)) {
      return false;
    }
  }

  (void)scfa::gal::Device::GetInstance();
  // The startup option groups below import the options module, whose Video tab is built from the render features of the
  // running API.
  if (const scfa::gal::DeviceContext* const earlyContext = scfa::gal::Device::GetInstance()->GetDeviceContext()) {
    moho::render::SetActiveApi(earlyContext->mDeviceType);
  }
  ConfigureStartupGraphicsOptionGroups(secondarySetupMode);
  moho::SetupBasicMovieManager();

  scfa::gal::Device* const device = scfa::gal::Device::GetInstance();
  if (const scfa::gal::DeviceContext* const createdContext = device->GetDeviceContext()) {
    ApplyWindowTitleDetails(title, *createdContext);
    // The renderer features (docs/graphics/RENDERER_BACKENDS.md, "Render features"): the registry learns which API runs
    // and hands every supported feature the level the player chose.
    moho::render::SetActiveApi(createdContext->mDeviceType);
    moho::render::ApplyStartupSettings();
  }
  return true;
}

/**
 * Creates primary/secondary frame windows, viewport bindings, and D3D
 * bootstrap handoff for the startup render path.
 */
bool CScApp::CreateAppFrame(
  const fa::string& title,
  const bool maximized,
  const ShellPoint& position,
  scfa::gal::DeviceContext& context
)
{
  auto handleFailure = [this, &context](const char* const reason, const char* const forPlayer) -> bool {
    moho::WINX_ExitSplash();
    DestroyFrameWindow(frame);
    DestroyFrameWindow(supcomFrame);
    moho::WIN_SetMainWindow(nullptr);

    while (gShellApp->ProcessIdle()) {}

    if (reason != nullptr && reason[0] != '\0') {
      scfa::Warnf("GAL failure: %s", reason);
    }
    sDeviceFailures.append("\n").append(DeviceApiLogName(context.mDeviceType)).append(": ").append(forPlayer);
    return false;
  };

  try {
    scfa::gal::Head& primaryHead = context.GetHead(0);
    const std::int32_t frameStyle = primaryHead.mWindowed ? kFullscreenFrameStyle : kWindowedFrameStyle;

    const ShellSize primarySize{
      static_cast<std::int32_t>(primaryHead.mWidth),
      static_cast<std::int32_t>(primaryHead.mHeight),
    };

    frame = nullptr;
    supcomFrame = new WSupComFrame(title.c_str(), position, primarySize, frameStyle);

    if (primaryHead.mWindowed) {
      supcomFrame->Show(false);
    } else {
      if (maximized) {
        supcomFrame->Maximize(true);
      } else {
        supcomFrame->SetClientSize(primarySize.x, primarySize.y);

        int appliedWidth = 0;
        int appliedHeight = 0;
        supcomFrame->GetClientSize(&appliedWidth, &appliedHeight);
        if (appliedWidth != primarySize.x || appliedHeight != primarySize.y) {
          scfa::Warnf(
            "Could not apply the requested size %i,%i. The outcome is undefined.", primarySize.x, primarySize.y
          );
        }
      }

      if (!moho::CFG_GetArgOption("/splash", 0, nullptr)) {
        moho::WINX_ExitSplash();
      }
      supcomFrame->Show(true);
    }

    if (!primaryHead.mWindowed && maximized) {
      int maximizedWidth = 0;
      int maximizedHeight = 0;
      supcomFrame->GetClientSize(&maximizedWidth, &maximizedHeight);
      primaryHead.mWidth = static_cast<std::uint32_t>(maximizedWidth);
      primaryHead.mHeight = static_cast<std::uint32_t>(maximizedHeight);
    }

    moho::WIN_SetMainWindow(supcomFrame);

    int clientWidth = 0;
    int clientHeight = 0;
    moho::sMainWindow->GetClientSize(&clientWidth, &clientHeight);

    const moho::math::Vector2i viewportSize{clientWidth, clientHeight};
    const bool hasSecondHead = context.GetHeadCount() > 1;
    moho::WD3DViewport* const viewport =
      moho::REN_CreateGameViewport(moho::sMainWindow, title.c_str(), viewportSize, hasSecondHead);

    primaryHead.mHandle = reinterpret_cast<void*>(static_cast<std::uintptr_t>(viewport->GetParent()->GetHandle()));
    primaryHead.mWindow = reinterpret_cast<void*>(static_cast<std::uintptr_t>(viewport->GetHandle()));

    if (hasSecondHead) {
      scfa::gal::Head& secondaryHead = context.GetHead(1);
      const ShellSize secondarySize{
        static_cast<std::int32_t>(secondaryHead.mWidth),
        static_cast<std::int32_t>(secondaryHead.mHeight),
      };

      // Changed in our engine implementation: the second head's frame opens on the second display.
      ShellPoint secondaryPosition = position;
      int displayX = 0;
      int displayY = 0;
      int displayWidth = 0;
      int displayHeight = 0;
      if (platform::window::GetSecondaryDisplayBounds(&displayX, &displayY, &displayWidth, &displayHeight)) {
        secondaryPosition = ShellPoint{displayX, displayY};
      }
      frame = new WSupComFrame(title.c_str(), secondaryPosition, secondarySize, frameStyle);
      frame->Show(!secondaryHead.mWindowed);
      secondaryHead.mHandle = primaryHead.mHandle;
      secondaryHead.mWindow = reinterpret_cast<void*>(static_cast<std::uintptr_t>(frame->GetHandle()));
    }

    // A stack wxPaintEvent handed straight to the handler.
    ShellPaintEvent paintEvent;
    viewport->OnPaint(paintEvent);

    moho::CD3DDevice* const device = moho::D3D_GetDevice();
    device->Clear2(true);

    context.mValidate = !moho::CFG_GetArgOption("/novalidate", 0, nullptr);
    // Added in our engine implementation (moho::gAppBeforeDeviceCreate): the map editor adds its panels'
    // head here. The game's viewport already has its head count, so it draws head 0 alone.
    if (moho::gAppBeforeDeviceCreate != nullptr) {
      moho::gAppBeforeDeviceCreate(context, primaryHead.mHandle);
    }
    // Added in our engine implementation (issue #879): decided before the device makes the head's swap chain, which
    // then doesn't ask for the display.
    primaryHead.mScaled = !sStartBorderless && moho::APP_ScalesFullscreen(context, supcomFrame->GetPlatformWindow());
    moho::render::DecideRayTracing();
    ApplyProfileShaderOptions(context.mDeviceType);
    scfa::gal::Device::Create(&context);

    device->SetRenViewport(static_cast<moho::WRenViewport*>(viewport));
    device->Clear2(false);

    moho::WINX_ExitSplash();
    supcomFrame->Show(true);
    if (frame != nullptr) {
      frame->Show(true);
    }
    // Changed in our engine implementation (issue #505): full screen at a resolution that isn't the display's own
    // switches the display to it, so that the frame covers the display (SC_PrimaryAdapter does the same on a
    // switch), but where the picture is scaled (issue #879). Two heads keep their borderless frames. Changed in our
    // engine implementation (issue #566): without a mode of its own (borderless, the display's own size, or a scaled
    // picture) the frame goes borderless full screen through the window system, which covers the display on Wayland
    // too, where a program can't place its windows. Direct3D 9 keeps its exclusive full screen.
    bool borderless = false;
    if (primaryHead.mWindowed && !hasSecondHead) {
      const bool ownMode = !primaryHead.mScaled && !sStartBorderless &&
        platform::window::SetFullscreenMode(
          supcomFrame->GetPlatformWindow(),
          static_cast<int>(primaryHead.mWidth),
          static_cast<int>(primaryHead.mHeight),
          static_cast<int>(primaryHead.framesPerSecond)
        );
      borderless = !ownMode && context.mDeviceType != scfa::gal::DeviceApi::Direct3D9 &&
        platform::window::SetDesktopFullscreen(supcomFrame->GetPlatformWindow());
    }

    moho::ren_Viewport = static_cast<moho::WRenViewport*>(viewport);
    if (borderless) {
      moho::APP_FitFullscreenHeadToFrame(
        sStartBorderless ? 0U : primaryHead.mWidth, sStartBorderless ? 0U : primaryHead.mHeight
      );
    }
    viewport->SetFocus();
    moho::WINX_PrecreateLogWindow();

    if (moho::IUIManager* const uiManager = moho::UI_GetManager()) {
      uiManager->AddFrame(viewport, supcomFrame);
      if (frame != nullptr) {
        uiManager->AddFrame(frame, frame);
      }
    }

    return true;
  } catch (const scfa::gal::Error& error) {
    std::ostringstream formatted;
    formatted << "file : " << error.GetFile() << "(" << error.GetLine() << ")\n";
    formatted << "error: " << error.what();
    const std::string text = formatted.str();
    return handleFailure(text.c_str(), error.what());
  } catch (const std::exception& exception) {
    return handleFailure(exception.what(), exception.what());
  } catch (...) {
    return handleFailure("unknown exception", "unknown exception");
  }
}

/**
 * Returns whether low-level keyboard suppression should be active.
 */
bool CScApp::AppDoSuppressWindowsKeys() const
{
  // The device context (slot 2) and `GetHead(0)` are both taken unguarded -- an
  // out-of-range head throws out of `GetHead` rather than reading past the
  // vector.
  if (!scfa::gal::Device::IsReady()) {
    return false;
  }

  if (!scfa::gal::Device::GetInstance()->GetDeviceContext()->GetHead(0u).mWindowed) {
    return false;
  }

  if (supcomFrame == nullptr) {
    return false;
  }

  return supcomFrame->IsApplicationActive();
}

// Added in our engine implementation (the map editor, src/editor): empty in the game. CScApp.h
// says what it does.
std::vector<scfa::gal::DeviceApi> moho::gAppRenderers;

// Added in our engine implementation (the map editor, src/editor): false in the game. CScApp.h
// says what it does.
bool moho::gAppWindowed = false;
bool moho::gAppIdleClock = false;

// Added in our engine implementation (the map editor, src/editor): null in the game. CScApp.h
// says what it does.
void (*moho::gAppBeforeDeviceCreate)(scfa::gal::DeviceContext& context, void* frameWindow) = nullptr;
