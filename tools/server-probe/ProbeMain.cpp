// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
// Engine addition, dedicated server: a stand-in for a player, to try a game server over a real socket
// without a game. It joins with a uid and token, says it has loaded, and at the given seconds sends
// commands and orders, vanishes or leaves. Every view it receives is decoded, as a client would, and checked
// against the entity count the server sent with it. Prints one line per event, then what it saw.
//
// With `--loss`, `--latency-ms`, `--jitter-ms` or `--partition-at` its datagrams go through a bad network, in
// both directions, on a thread of its own here. `--beat-ms` then says how late the views came.
//
// Build: cmake --build --preset linux-clang-x64-release-plain --target scfa_server_probe
// Exit code: 0 joined and saw beats, 1 refused, 2 never got in, saw no beats or a view that didn't decode,
// 3 bad arguments.

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <expected>
#include <format>
#include <memory>
#include <map>
#include <tuple>
#include <optional>
#include <print>
#include <random>
#include <fstream>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "ProbeRebuild.h"
#include "scfa/core/streams/MemBufferStream.h"
#include "lua/LuaObject.h"
#include "moho/command/SSTICommandIssueData.h"
#include "moho/lua/CScrLuaObjectFactory.h"
#include "moho/net/CMessage.h"
#include "moho/net/CMessageStream.h"
#include "moho/net/MatchLobbyMsg.h"
#include "moho/net/ECmdStreamOp.h"
#include "remote/FocusAndCameras.h"
#include "remote/SaveVoteMessages.h"
#include "remote/SpeedLimit.h"
#include "remote/net/Datagram.h"
#include "remote/FrameWindow.h"
#include "remote/SeatRoster.h"
#include "remote/ViewLanes.h"
#include "remote/net/GameLinks.h"
#include "moho/effects/rendering/EffectOps.h"
#include "remote/client/BeatSynthesis.h"
#include "remote/client/OwnUnitPredictor.h"
#include "remote/client/DisplayModel.h"
#include "remote/client/EffectLaneApplier.h"
#include "remote/client/ServerViewClient.h"
#include "remote/wire/CommandLane.h"
#include "remote/wire/BeatState.h"
#include "remote/wire/EffectLane.h"
#include "remote/wire/EntityFrame.h"
#include "remote/wire/LuaSyncLane.h"
#include "remote/wire/PathLane.h"
#include "remote/client/FirstTargets.h"
#include "remote/client/GuessRoute.h"
#include "remote/client/PredictMotion.h"
#include "remote/client/SyncRebuilder.h"
#include "moho/resource/blueprints/RUnitBlueprint.h"
#include "remote/net/RoomSignals.h"
#include "server/RoomScriptData.h"

using namespace scfa::remote::net;

namespace
{
  // moho/net/ECmdStreamOp.h.
  constexpr std::uint8_t kOpAdvance = 0;
  constexpr std::uint8_t kOpRequestPause = 4;
  constexpr std::uint8_t kOpResume = 5;
  constexpr std::uint8_t kOpEndGame = 23;
  constexpr auto kOpIssueCommand = static_cast<std::uint8_t>(moho::ECmdStreamOp::CMDST_IssueCommand);

  // A renumbered family's id no view is ever given: the serial runs out long before this.
  constexpr std::uint32_t kForgedBlipId = 0x3FFFFFFFu;
  constexpr std::uint32_t kGroundTarget = 0xFFFFFFFFu;
  constexpr std::uint32_t kNoTarget = 0xFFFFFFFEu; // an order without a target (a Stop)

  [[nodiscard]] std::uint64_t SteadyUs() noexcept
  {
    return static_cast<std::uint64_t>(
      std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch()).count()
    );
  }

  /** A bad network between this player and the server. Latency is each way. */
  class CImpairedPath
  {
  public:
    struct SConfig
    {
      double lossPercent = 0.0;
      double latencyMs = 0.0;
      double jitterMs = 0.0;
      double partitionAt = -1.0;
      double partitionFor = 0.0;
      double bandwidthKbps =
        0.0;                   // plan WP10.7: the server-to-player direction carries at most this (kbit/s); 0: no cap
      double bufferMs = 200.0; // and holds at most this much waiting; past it a datagram is dropped, as a router does

      [[nodiscard]] bool Any() const noexcept
      {
        return lossPercent > 0.0 || latencyMs > 0.0 || jitterMs > 0.0 || partitionAt >= 0.0 || bandwidthKbps > 0.0;
      }
    };

    ~CImpairedPath()
    {
      mStop.store(true, std::memory_order_relaxed);
      if (mThread.joinable()) {
        mThread.join();
      }
    }

    [[nodiscard]] std::expected<void, std::string> Start(
      const SEndpoint& server,
      const SConfig& config,
      const std::uint32_t seed
    )
    {
      mServer = server;
      mConfig = config;
      mRandom.seed(seed);
      // The player's side on loopback; the server's side on any address of the server's family, so the relay
      // reaches a server elsewhere, IPv6 included.
      if (
        auto opened = mPlayerSide.Open(SEndpoint(0x7F000001u, 0u)).and_then([this] {
        return mServerSide.Open(SEndpoint{});
      });
        !opened
      ) {
        return opened;
      }
      mStartUs = SteadyUs();
      mThread = std::thread([this] {
        Run();
      });
      return {};
    }

    [[nodiscard]] SEndpoint PlayerSide() const noexcept
    {
      return mPlayerSide.Local();
    }
    [[nodiscard]] std::uint64_t Seen() const noexcept
    {
      return mSeen.load(std::memory_order_relaxed);
    }
    [[nodiscard]] std::uint64_t Lost() const noexcept
    {
      return mLost.load(std::memory_order_relaxed);
    }

  private:
    struct SHeld
    {
      bool toServer;
      std::vector<std::uint8_t> bytes;
    };

    void Take(
      const std::uint8_t* const data,
      const std::size_t size,
      const bool toServer,
      const std::uint64_t nowUs
    )
    {
      mSeen.fetch_add(1u, std::memory_order_relaxed);
      const double elapsed = static_cast<double>(nowUs - mStartUs) / 1e6;
      const bool cut = mConfig.partitionAt >= 0.0 && elapsed >= mConfig.partitionAt &&
        elapsed < mConfig.partitionAt + mConfig.partitionFor;
      if (cut || std::uniform_real_distribution<double>(0.0, 100.0)(mRandom) < mConfig.lossPercent) {
        mLost.fetch_add(1u, std::memory_order_relaxed);
        return;
      }
      const double delayMs = mConfig.latencyMs +
        (mConfig.jitterMs > 0.0 ? std::uniform_real_distribution<double>(0.0, mConfig.jitterMs)(mRandom) : 0.0);
      std::uint64_t sendAtUs = nowUs;
      if (!toServer && mConfig.bandwidthKbps > 0.0) {
        // A narrow line: each datagram leaves once the ones before it have; with more than bufferMs waiting it is
        // dropped.
        if (mLineFreeUs > nowUs + static_cast<std::uint64_t>(mConfig.bufferMs * 1000.0)) {
          mLost.fetch_add(1u, std::memory_order_relaxed);
          return;
        }
        mLineFreeUs = std::max(mLineFreeUs, nowUs) +
          static_cast<std::uint64_t>(static_cast<double>(size) * 8000.0 / mConfig.bandwidthKbps);
        sendAtUs = mLineFreeUs;
      }
      mHeld.emplace(
        sendAtUs + static_cast<std::uint64_t>(delayMs * 1000.0),
        SHeld{toServer, std::vector<std::uint8_t>(data, data + size)}
      );
    }

    void Run()
    {
      std::vector<std::uint8_t> buffer(2048u);
      SEndpoint player;
      SEndpoint from;
      while (!mStop.load(std::memory_order_relaxed)) {
        const std::uint64_t nowUs = SteadyUs();
        for (int size = mPlayerSide.ReceiveFrom(buffer.data(), buffer.size(), from); size >= 0;
             size = mPlayerSide.ReceiveFrom(buffer.data(), buffer.size(), from)) {
          player = from;
          Take(buffer.data(), static_cast<std::size_t>(size), true, nowUs);
        }
        for (int size = mServerSide.ReceiveFrom(buffer.data(), buffer.size(), from); size >= 0;
             size = mServerSide.ReceiveFrom(buffer.data(), buffer.size(), from)) {
          Take(buffer.data(), static_cast<std::size_t>(size), false, nowUs);
        }
        while (!mHeld.empty() && mHeld.begin()->first <= nowUs) {
          const SHeld& held = mHeld.begin()->second;
          if (held.toServer) {
            (void)mServerSide.SendTo(held.bytes.data(), held.bytes.size(), mServer);
          } else if (player.port != 0u) {
            (void)mPlayerSide.SendTo(held.bytes.data(), held.bytes.size(), player);
          }
          mHeld.erase(mHeld.begin());
        }
        mPlayerSide.Wait(1);
      }
    }

    SEndpoint mServer;
    SConfig mConfig;
    CUdpSocket mPlayerSide;
    CUdpSocket mServerSide;
    std::mt19937 mRandom;
    std::multimap<std::uint64_t, SHeld> mHeld;
    std::uint64_t mLineFreeUs = 0; // when the capped direction's line is free again
    std::uint64_t mStartUs = 0;
    std::thread mThread;
    std::atomic<bool> mStop{false};
    std::atomic<std::uint64_t> mSeen{0};
    std::atomic<std::uint64_t> mLost{0};
  };

  struct SOptions
  {
    SEndpoint server;
    std::int32_t uid = 0;
    std::string token;
    double seconds = 30.0;
    double pauseAt = -1.0;
    double resumeAt = -1.0;
    double pauseEvery = 0.0; // with `pauseAt`: asks to pause again this often, and to resume halfway between
    double forgeAt = -1.0;
    double vanishAt = -1.0;
    double vanishFor = 0.0;  // 0: for good
    double reconnect = 60.0; // issue #529: a lost link connects again for this long, as the game client's; 0: off
    // Issue #721, a carried player: when its host has been silent this long it goes on with the other host (and back
    // again if that one is silent too). Both are simulating players of the same game.
    SEndpoint fallback;
    bool hasFallback = false;
    double fallbackAfter = 3.0;
    bool resumeViews = false; // issue #721: after a host change, go on from the views held (`ResumeViews`)
    bool watchOther = false;  // issue #721: a second link to the fallback host for its `ViewCheck`s
    bool linkThread = false; // issue #529: the link reads and acknowledges on a thread of its own, as the game client's
    bool congestionControl = true; // issue #529: a congestion window on the player's channel, as the game client's
    double leaveAt = -1.0;
    double endGameAt = -1.0; // sends `EndingGame`, as the menu's End Game does
    double saveAskAt = -1.0; // issue #577: asks the server for a save vote this many seconds in
    int saveAnswer = -1;     // issue #577: answers a vote it is asked in: 1 yes, 0 no, -1 not at all
    double rateEvery = 0.0;  // > 0: every this many seconds, the view bytes of that interval as KB/s (plan WPR.7)
    double orderAt = -1.0;
    // > 0: after the first order, another every this many seconds, each a short move beside the unit (so it stays
    // out of the fight), with the latency figures of all of them summed up at the end.
    double orderEvery = 0.0;
    // docs/servers/CLIENT_SERVER.md (`--stop-after`, with `--order-every`): a Stop for the ordered units this long
    // after each order, so the prediction's stops are measured against the server's.
    double stopAfter = -1.0;
    double attackBlipAt = -1.0;
    double forgeIdAt = -1.0;
    double attackHiddenAt = -1.0;
    std::uint32_t hiddenId = 0u; // a unit of another army, as a cheat would guess it
    double fuzzAt = -1.0;
    double floodAt = -1.0;
    double breakAllianceAt = -1.0;
    std::string spawn;     // issue #795: <blueprint>:<count>,... spawned beside the probe's commander (needs cheats on)
    double spawnAt = -1.0; // when (default 3 s with --spawn)
    bool spawnInTrees = false; // --spawn-in-trees 1: there, not beside the commander (needs --rebuild)
    double damageAt = -1.0;    // changes a kept record on purpose (WPR.31), which the server's next check should catch
    std::vector<double> scalesAt; // times (s, comma-separated) to list the scale of each non-unit entity in the view
    bool scalesUnits = false;     // `--scales-units`: units too
    double selfDestructAt = -1.0; // FAF's SelfDestruct of every own unit but the commander, to leave wrecks
    std::int32_t breakWith = -1;  // the army index to stop being allied with, as FAF's diplomacy screen asks

    double beatMs = 0.0;            // the game's beat, to tell how late views come; 0: no telling
    bool noDecode = false;          // the channel's limit alone, as decoding takes a while
    bool noViewCompression = false; // plan WP10.13: offer the server no compression, as a client from before it
    // Plan WP10.9, WPR.14: each view's arrival to this file, and at the end the game client's display played over them
    // (remote/client/DisplayModel.h) with the view buffer off, as before it, and on.
    std::string displayModel;
    // Issue #529: orders from a schedule shared with the lockstep players (tools/netcompare/schedule.py), each line
    // "<seconds after the first view> <orders>"; per order and per beat what each design is measured by.
    std::string ordersPath;
    // docs/servers/CLIENT_SERVER.md (`--predict`): the client's prediction of its own units on what this probe
    // receives; the CSV of the ordered unit's places, and how many beats the display stands behind the newest view.
    std::string predictPath;
    std::int32_t predictDepth = 2;
    bool predictPaths = true; // issue #795: the server's routes go into the prediction (0: they don't, to compare)
    bool predictGuess = true; // issue #795: the client's guessed route for an order (GuessRoute.h; 0: straight)
    bool air = false;         // --air 1: the group ordered is the player's aircraft (their flight, for S rows)
    bool predictFirst = true; // what an engineer reclaims first on an attack-move or a patrol (FirstTargets.h; 0: not)
    std::string
      orderKind; // --order-kind move|patrol|attack|attack-move: the order given (to a ground point); empty: move
    float orderStep = 8.0f;   // --order-step <units>: how far beside the unit a repeated order's point lies
    bool orderDetour = false; // issue #795: the single order goes to a nearby point whose way bends at once
    int orderForm = 0;        // --order-form: 1 the group's order carries a formation, 2 and is a formation order
    int orderGroup = 1;       // issue #795: the single order moves up to this many of the player's own land units
    // Issue #795: several predictions of the same game side by side, comma-separated, each a name of letters: p the
    // server's routes, g the guessed route, f routes only while followed (SPredictConfig::routeWhileFollowed), h steps
    // held to the facing (SPredictConfig::stepKeepsFacing), n none of them. Empty: one, by --predict-paths and
    // --predict-guess.
    std::string predictVariants;
    // Issue #795: <s>:<dx>:<dz>,... further moves of the first order's units, that many seconds after it, to the
    // commander's place then plus (dx, dz): quick re-orders as a player gives them.
    std::string reorders;
    std::string orderLogPath; // one line per scheduled order
    std::string beatLogPath;  // one line per beat: when its view came and when the game client's display showed it
    bool luaKeys =
      false; // plan WP14.1: each `Sync` key of the Lua lane the first time it comes (again after a partition)
    // Plan WP11 step 1: rebuild each beat's game data from the views alone, with this match file's rules.
    std::string rebuild;
    bool hostEffects = false; // plan WP9.3: `--rebuild` hosts the effects under a camera that sees the whole map
    std::string
      saveViews; // every message from the server's views, each as a 32-bit size and its bytes, to measure compression
    int fuzzCount = 2000;
    CImpairedPath::SConfig path;
    bool noLoad = false;
    // Plan WP2.2, WP2.13: print the lobby signals the server sends (Host, Join, ConnectToPeer, DisconnectFromPeer), and
    // send one direct script message through the relay to another participant at a time.
    std::string lobbyName;
    std::int32_t lobbySayTo = 0;
    double lobbySayAt = -1.0;
    // Plan WP2.14: send the lobby's launch to the server at a time, with `MatchConfig` from a match file as the
    // configuration (the host's `CMatchLobby::LaunchGame` sends what FAF's lobby built).
    std::string lobbyLaunch;
    double lobbyLaunchAt = -1.0;
    // As the host's game says which map its lobby changes to (`kLobbyMapPick`): when, and the scenario file.
    std::vector<std::pair<double, std::string>> lobbyMaps;
    // Plan WPR.49: as a logical host would: change game options (`key=value,...`, FAF lobby.lua's
    // `{Type = 'GameOptions', Options = {...}}` broadcast) and eject a participant (`LOBMSG_Rejected`, as
    // `CMatchLobby::KickPeer` sends), each to `--lobby-say-to` at a time.
    std::string lobbyOptions;
    double lobbyOptionsAt = -1.0;
    std::string lobbyPlayerOptions; // plan WP17.6: `{Type = 'PlayerOptions', Slot = 1, Options = {...}}` broadcast
    double lobbyPlayerOptionsAt = -1.0;
    std::string lobbyPlayerOptionsThen; // a second change of the same seat later, e.g. Ready=false after Ready=true
    double lobbyPlayerOptionsThenAt = -1.0;
    std::string lobbyRequest; // and a request to the host: `{Type = <it>, RequestedSlot = 1}`
    double lobbyRequestAt = -1.0;
    int lobbyAssignSlot = 0; // plan WP17.2: as host, `{Type = 'SlotAssigned', Slot = <it>, Options = {OwnerID = ...}}`
    double lobbyAssignAt = -1.0;
    double lobbyEjectAt = -1.0;
    double lobbyEstablishedAt =
      -1.0; // `LOBMSG_EstablishedPeers` naming the host, to the host (`CMatchLobby::PushTask`)
    // Plan WP2.6: the content report sent before `Loaded`: "rules" (the `--rebuild` match's rules, as the game
    // client reports them), "wrong" (made-up hashes), or none.
    std::string contentReport;
    std::string uiMods; // plan WP17.8: `--ui-mods uid,uid` (or `none`) sends a mod report with those UI mods
    // Plan WP11.4: once the server's roster lists other players and this many seconds have gone (`--chat`: 0,
    // `--chat-at`), send each of them one chat line through the server, as FAF's chat sends one (a Lua table in byte
    // form).
    double chatAt = -1.0;
    int focusArmy = 0; // plan WP11.1: the army asked for with SetFocusArmy
    double focusArmyAt = -1.0;
    double camerasEvery = 0.0; // plan WP11.1: a camera update this often (s); 0: none
    float cameraX = 0.0f;      // plan WP8.2, --camera-at x,z,half-width: a real top-down camera (else a placeholder)
    float cameraZ = 0.0f;
    float cameraHalfWidth = 0.0f;
    int speedLimit = 0; // plan WP10.7: reported as this player's game's sim-speed limit
    double speedLimitAt = -1.0;
  };

  /** FAF chat.lua's message, `{Chat = true, to = 'all', text = ...}`, as `SessionSendChatMessage` writes it. */
  [[nodiscard]] std::vector<std::uint8_t> ChatLine(
    const std::string& text
  )
  {
    LuaPlus::LuaState state(LuaPlus::LuaState::LIB_BASE);
    LuaPlus::LuaObject message;
    message.AssignNewTable(&state, 0, 0u);
    message.SetBoolean("Chat", true);
    message.SetString("to", "all");
    message.SetString("text", text.c_str());
    scfa::MemBufferStream stream(256u);
    (void)message.ToByteStream(stream);
    const auto* const bytes = reinterpret_cast<const std::uint8_t*>(stream.mWriteStart);
    return std::vector<std::uint8_t>(bytes, bytes + stream.BytesWritten());
  }

  /** Plan WP11.4: the server's rosters and the chat it relayed. */
  struct SRosterSeen
  {
    std::uint64_t messages = 0;
    std::uint64_t bad = 0;
    std::size_t entries = 0;
    std::size_t connected = 0;
    int localIndex = -1;
    bool localListed = false; // its own entry carries its uid
    bool chatted = false;
    std::uint64_t chatSent = 0;
    std::uint64_t chatReceived = 0;
    std::uint64_t chatBad = 0;
  };

  [[nodiscard]] double Argument(
    const char* const text
  )
  {
    return std::atof(text);
  }

  [[nodiscard]] bool ReadOptions(
    const int argc,
    char** const argv,
    SOptions& out
  )
  {
    for (int i = 1; i < argc; ++i) {
      const std::string name = argv[i];
      if (name == "--scales-units") {
        out.scalesUnits = true;
        continue;
      }
      if (name == "--no-load") {
        out.noLoad = true;
        continue;
      }
      if (name == "--resume-views") {
        out.resumeViews = true;
        continue;
      }
      if (name == "--watch-other-host") {
        out.watchOther = true;
        continue;
      }
      if (name == "--no-decode") {
        out.noDecode = true;
        continue;
      }
      if (name == "--link-thread") {
        out.linkThread = true;
        continue;
      }
      if (name == "--no-congestion-control") {
        out.congestionControl = false;
        continue;
      }
      if (name == "--no-view-compression") {
        out.noViewCompression = true; // plan WP10.13: as a client from before it
        continue;
      }
      if (name == "--host-effects") {
        out.hostEffects = true; // plan WP9.3, with --rebuild
        continue;
      }
      if (name == "--lua-keys") {
        out.luaKeys = true;
        continue;
      }
      if (name == "--chat") {
        out.chatAt = 0.0;
        continue;
      }
      if (!name.empty() && name[0] == '/') {
        // The engine's own switches (`/init <file>`, `/nosound`), which `--rebuild`'s engine reads itself.
        if (i + 1 < argc && argv[i + 1][0] != '-' && argv[i + 1][0] != '/') {
          ++i;
        }
        continue;
      }
      if (i + 1 >= argc) {
        return false;
      }
      const char* const value = argv[++i];
      if (name == "--server") {
        if (!ParseEndpoint(value, out.server)) {
          return false;
        }
      } else if (name == "--uid") {
        out.uid = std::atoi(value);
      } else if (name == "--token") {
        out.token = value;
      } else if (name == "--seconds") {
        out.seconds = Argument(value);
      } else if (name == "--pause-at") {
        out.pauseAt = Argument(value);
      } else if (name == "--resume-at") {
        out.resumeAt = Argument(value);
      } else if (name == "--pause-every") {
        out.pauseEvery = Argument(value);
      } else if (name == "--damage-at") {
        out.damageAt = Argument(value);
      } else if (name == "--scales-at") {
        const std::string list = value;
        for (std::size_t start = 0; start < list.size();) {
          const std::size_t end = std::min(list.find(',', start), list.size());
          out.scalesAt.push_back(Argument(list.substr(start, end - start).c_str()));
          start = end + 1u;
        }
      } else if (name == "--self-destruct-at") {
        out.selfDestructAt = Argument(value);
      } else if (name == "--lobby-name") {
        out.lobbyName = value;
      } else if (name == "--lobby-say-to") {
        out.lobbySayTo = std::atoi(value);
      } else if (name == "--lobby-say-at") {
        out.lobbySayAt = Argument(value);
      } else if (name == "--lobby-launch") {
        out.lobbyLaunch = value;
      } else if (name == "--lobby-launch-at") {
        out.lobbyLaunchAt = Argument(value);
      } else if (name == "--lobby-map") {
        const std::string pick = value;
        const std::size_t colon = pick.find(':');
        if (colon == std::string::npos) {
          std::println(stderr, "--lobby-map takes <s>:<scenario>, not {}", pick);
          return false;
        }
        out.lobbyMaps.emplace_back(Argument(pick.substr(0, colon).c_str()), pick.substr(colon + 1));
      } else if (name == "--lobby-options") {
        out.lobbyOptions = value;
      } else if (name == "--lobby-player-options") {
        out.lobbyPlayerOptions = value;
      } else if (name == "--lobby-player-options-at") {
        out.lobbyPlayerOptionsAt = Argument(value);
      } else if (name == "--lobby-player-options-then") {
        out.lobbyPlayerOptionsThen = value;
      } else if (name == "--lobby-player-options-then-at") {
        out.lobbyPlayerOptionsThenAt = Argument(value);
      } else if (name == "--lobby-request") {
        out.lobbyRequest = value;
      } else if (name == "--lobby-assign-slot") {
        out.lobbyAssignSlot = std::atoi(value);
      } else if (name == "--lobby-assign-at") {
        out.lobbyAssignAt = Argument(value);
      } else if (name == "--lobby-request-at") {
        out.lobbyRequestAt = Argument(value);
      } else if (name == "--lobby-options-at") {
        out.lobbyOptionsAt = Argument(value);
      } else if (name == "--lobby-eject-at") {
        out.lobbyEjectAt = Argument(value);
      } else if (name == "--lobby-established-at") {
        out.lobbyEstablishedAt = Argument(value);
      } else if (name == "--content-report") {
        out.contentReport = value;
      } else if (name == "--ui-mods") {
        out.uiMods = value;
      } else if (name == "--save-views") {
        out.saveViews = value;
      } else if (name == "--spawn") {
        out.spawn = value;
        if (out.spawnAt < 0.0) {
          out.spawnAt = 3.0;
        }
      } else if (name == "--spawn-in-trees") {
        out.spawnInTrees = std::atoi(value) != 0;
      } else if (name == "--spawn-at") {
        out.spawnAt = Argument(value);
      } else if (name == "--break-alliance-at") {
        out.breakAllianceAt = Argument(value);
      } else if (name == "--break-with") {
        out.breakWith = std::atoi(value);
      } else if (name == "--forge-at") {
        out.forgeAt = Argument(value);
      } else if (name == "--vanish-at") {
        out.vanishAt = Argument(value);
      } else if (name == "--vanish-for") {
        out.vanishFor = Argument(value);
      } else if (name == "--reconnect") {
        out.reconnect = Argument(value);
      } else if (name == "--fallback-server") {
        if (!ParseEndpoint(value, out.fallback)) {
          return false;
        }
        out.hasFallback = true;
      } else if (name == "--fallback-after") {
        out.fallbackAfter = Argument(value);

      } else if (name == "--leave-at") {
        out.leaveAt = Argument(value);
      } else if (name == "--end-game-at") {
        out.endGameAt = Argument(value);
      } else if (name == "--save-ask-at") {
        out.saveAskAt = Argument(value);
      } else if (name == "--save-answer") {
        out.saveAnswer = std::string(value) == "yes" ? 1 : (std::string(value) == "no" ? 0 : -1);
      } else if (name == "--rate-every") {
        out.rateEvery = Argument(value);
      } else if (name == "--order-at") {
        out.orderAt = Argument(value);
      } else if (name == "--order-every") {
        out.orderEvery = Argument(value);
      } else if (name == "--stop-after") {
        out.stopAfter = Argument(value);
      } else if (name == "--attack-blip-at") {
        out.attackBlipAt = Argument(value);
      } else if (name == "--forge-id-at") {
        out.forgeIdAt = Argument(value);
      } else if (name == "--attack-hidden-at") {
        out.attackHiddenAt = Argument(value);
      } else if (name == "--hidden-id") {
        out.hiddenId = static_cast<std::uint32_t>(std::strtoul(value, nullptr, 0));
      } else if (name == "--fuzz-at") {
        out.fuzzAt = Argument(value);
      } else if (name == "--fuzz-count") {
        out.fuzzCount = std::atoi(value);
      } else if (name == "--flood-at") {
        out.floodAt = Argument(value);
      } else if (name == "--beat-ms") {
        out.beatMs = Argument(value);
      } else if (name == "--display-model") {
        out.displayModel = value;
      } else if (name == "--orders") {
        out.ordersPath = value;
      } else if (name == "--predict") {
        out.predictPath = value;
      } else if (name == "--predict-depth") {
        out.predictDepth = std::max(0, std::atoi(value));
      } else if (name == "--predict-paths") {
        out.predictPaths = std::atoi(value) != 0;
      } else if (name == "--predict-guess") {
        out.predictGuess = std::atoi(value) != 0;
      } else if (name == "--predict-first") {
        out.predictFirst = std::atoi(value) != 0;
      } else if (name == "--air") {
        out.air = std::atoi(value) != 0;
      } else if (name == "--order-kind") {
        out.orderKind = value;
      } else if (name == "--order-step") {
        out.orderStep = static_cast<float>(std::atof(value));
      } else if (name == "--order-detour") {
        out.orderDetour = std::atoi(value) != 0;
      } else if (name == "--reorders") {
        out.reorders = value;
      } else if (name == "--predict-variants") {
        out.predictVariants = value;
      } else if (name == "--order-form") {
        out.orderForm = std::atoi(value);
      } else if (name == "--order-group") {
        out.orderGroup = std::max(1, std::atoi(value));
      } else if (name == "--order-log") {
        out.orderLogPath = value;
      } else if (name == "--beat-log") {
        out.beatLogPath = value;
      } else if (name == "--loss") {
        out.path.lossPercent = Argument(value);
      } else if (name == "--latency-ms") {
        out.path.latencyMs = Argument(value);
      } else if (name == "--jitter-ms") {
        out.path.jitterMs = Argument(value);
      } else if (name == "--partition-at") {
        out.path.partitionAt = Argument(value);
      } else if (name == "--bandwidth-kbps") {
        out.path.bandwidthKbps = Argument(value);
      } else if (name == "--buffer-ms") {
        out.path.bufferMs = Argument(value);
      } else if (name == "--partition-for") {
        out.path.partitionFor = Argument(value);
      } else if (name == "--rebuild") {
        out.rebuild = value;
      } else if (name == "--chat-at") {
        out.chatAt = Argument(value);
      } else if (name == "--focus-army") {
        out.focusArmy = std::atoi(value);
      } else if (name == "--focus-army-at") {
        out.focusArmyAt = Argument(value);
      } else if (name == "--cameras-every") {
        out.camerasEvery = Argument(value);
      } else if (name == "--camera-at") {
        if (
          std::sscanf(value, "%f,%f,%f", &out.cameraX, &out.cameraZ, &out.cameraHalfWidth) != 3 ||
          out.cameraHalfWidth <= 0.0f
        ) {
          std::println(stderr, "--camera-at takes x,z,half-width (world units), not {}", value);
          return false;
        }
      } else if (name == "--speed-limit") {
        out.speedLimit = std::atoi(value);
      } else if (name == "--speed-limit-at") {
        out.speedLimitAt = Argument(value);
      } else {
        return false;
      }
    }
    return out.server.port != 0u && !out.token.empty();
  }

  void SendCommand(
    CClientLink& link,
    const std::uint8_t op,
    const std::vector<std::uint8_t>& payload = {}
  )
  {
    std::vector<std::uint8_t> message;
    const std::size_t whole = 3u + payload.size();
    message.push_back(static_cast<std::uint8_t>(ESeatMessage::Command));
    message.push_back(op);
    message.push_back(static_cast<std::uint8_t>(whole));
    message.push_back(static_cast<std::uint8_t>(whole >> 8));
    message.insert(message.end(), payload.begin(), payload.end());
    (void)link.SendReliable(message.data(), message.size());
  }

  void PutU32(
    std::vector<std::uint8_t>& out,
    const std::uint32_t value
  )
  {
    for (int shift = 0; shift < 32; shift += 8) {
      out.push_back(static_cast<std::uint8_t>(value >> shift));
    }
  }

  void PutFloat(
    std::vector<std::uint8_t>& out,
    const float value
  )
  {
    std::uint32_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    PutU32(out, bits);
  }

  /**
   * An order, in the bytes `CMarshaller::IssueCommand` writes: a unit, its command id, and either a target
   * entity (`targetId`) or the ground at `x`, `z`.
   */
  /**
   * `SimCallback({Func = 'BreakAlliance', Args = {From = army, To = other}})` as `CMarshaller::LuaSimCallback` writes
   * it: the name, the arguments in the Lua byte stream's tags (`LuaObject::ToByteStream`), no entities. Armies count
   * from 1 there.
   */
  /**
   * Issue #795: `SimCallback({Func = 'CheatSpawnUnit', Args = {army = army, pos = {x, y, z}, bpId = blueprint,
   * count = count, yaw = 0}})`, in the byte stream BreakAlliancePayload writes. FAF refuses it unless cheats are on.
   */
  [[nodiscard]] std::vector<std::uint8_t> SpawnPayload(
    const std::int32_t army,
    const std::string& blueprint,
    const int count,
    const float x,
    const float z
  )
  {
    std::vector<std::uint8_t> out;
    const auto putString = [&out](const char* const text) {
      out.insert(out.end(), text, text + std::strlen(text) + 1u);
    };
    const auto putNumber = [&out](const float value) {
      out.push_back(0u); // number
      std::uint8_t bytes[sizeof(value)];
      std::memcpy(bytes, &value, sizeof(value));
      out.insert(out.end(), bytes, bytes + sizeof(value));
    };
    const auto key = [&](const char* const name) {
      out.push_back(1u); // string key
      putString(name);
    };
    putString("CheatSpawnUnit");
    out.push_back(4u); // a table
    key("army");
    putNumber(static_cast<float>(army + 1));
    key("pos");
    out.push_back(4u);
    for (int i = 0; i < 3; ++i) {
      putNumber(static_cast<float>(i + 1));
      putNumber(i == 0 ? x : (i == 1 ? 0.0f : z));
    }
    out.push_back(5u);
    key("bpId");
    out.push_back(1u); // a string
    putString(blueprint.c_str());
    key("count");
    putNumber(static_cast<float>(count));
    key("yaw");
    putNumber(0.0f);
    out.push_back(5u); // its end
    PutU32(out, 0u);   // no entities
    return out;
  }

  /** `SimCallback({Func = 'SelfDestruct', Args = {}}, units)`: FAF kills the units at once, wrecks left. */
  [[nodiscard]] std::vector<std::uint8_t> SelfDestructPayload(
    const std::vector<std::uint32_t>& units
  )
  {
    std::vector<std::uint8_t> out;
    const char* const name = "SelfDestruct";
    out.insert(out.end(), name, name + std::strlen(name) + 1u);
    out.push_back(4u); // an empty table
    out.push_back(5u);
    PutU32(out, static_cast<std::uint32_t>(units.size()));
    for (const std::uint32_t id : units) {
      PutU32(out, id);
    }
    return out;
  }

  [[nodiscard]] std::vector<std::uint8_t> BreakAlliancePayload(
    const std::int32_t army,
    const std::int32_t other
  )
  {
    std::vector<std::uint8_t> out;
    const auto putString = [&out](const char* const text) {
      out.insert(out.end(), text, text + std::strlen(text) + 1u);
    };
    const auto putNumber = [&out](const float value) {
      out.push_back(0u); // number
      std::uint8_t bytes[sizeof(value)];
      std::memcpy(bytes, &value, sizeof(value));
      out.insert(out.end(), bytes, bytes + sizeof(value));
    };
    putString("BreakAlliance");
    out.push_back(4u); // a table
    out.push_back(1u); // string key
    putString("From");
    putNumber(static_cast<float>(army + 1));
    out.push_back(1u);
    putString("To");
    putNumber(static_cast<float>(other + 1));
    out.push_back(5u); // its end
    PutU32(out, 0u);   // no entities
    return out;
  }

  [[nodiscard]] std::vector<std::uint8_t> OrderPayload(
    const std::vector<std::uint32_t>& units,
    const std::uint32_t commandId,
    const moho::EUnitCommandType type,
    const std::uint32_t targetId,
    const float x,
    const float z,
    const bool formation = false,
    const float heading = 0.0f
  )
  {
    std::vector<std::uint8_t> out;
    PutU32(out, static_cast<std::uint32_t>(units.size()));
    for (const std::uint32_t unit : units) {
      PutU32(out, unit);
    }
    PutU32(out, commandId);
    PutU32(out, 0xFFFFFFFFu);
    out.push_back(static_cast<std::uint8_t>(type));
    PutU32(out, 0xFFFFFFFFu);
    if (targetId == kNoTarget) {
      out.push_back(0u); // AITARGET_None
    } else if (targetId != kGroundTarget) {
      out.push_back(1u); // AITARGET_Entity
      PutU32(out, targetId);
    } else {
      out.push_back(2u); // AITARGET_Ground
      PutFloat(out, x);
      PutFloat(out, 0.0f);
      PutFloat(out, z);
    }
    out.push_back(0u); // AITARGET_None
    if (formation) {
      // --order-form: the first formation script, facing the way the group goes, at its usual scale: what the game's
      // own click on a group carries.
      PutU32(out, 0u);
      PutFloat(out, std::cos(heading * 0.5f));
      PutFloat(out, 0.0f);
      PutFloat(out, std::sin(heading * 0.5f));
      PutFloat(out, 0.0f);
      PutFloat(out, 1.0f);
    } else {
      PutU32(out, 0xFFFFFFFFu);
    }
    out.push_back(0u); // no blueprint
    PutU32(out, 0u);   // no cells
    PutU32(out, 1u);
    PutU32(out, 1u);
    out.push_back(2u); // Lua nil
    out.push_back(1u); // clear the queue
    return out;
  }

  [[nodiscard]] std::vector<std::uint8_t> OrderPayload(
    const std::uint32_t unit,
    const std::uint32_t commandId,
    const moho::EUnitCommandType type,
    const std::uint32_t targetId,
    const float x,
    const float z
  )
  {
    return OrderPayload(std::vector<std::uint32_t>{unit}, commandId, type, targetId, x, z);
  }

  /** What the player's game would do with its views, as far as a frame goes. */
  struct SViews
  {
    double readyNow = -1.0;                     // issue #529: when the link had the message being taken whole
    std::map<std::int32_t, double> readyByBeat; // and for each view, when it was ready (seconds since start)
    scfa::remote::wire::SFrameCodec codec;
    scfa::remote::CClientFrameWindow window;
    scfa::remote::CClientFrameWindow teamWindow;
    scfa::remote::wire::SViewFrame frame;     // the newest of the player's own
    scfa::remote::wire::SViewFrame teamFrame; // and of their team's; empty without one
    bool haveFrame = false;
    bool haveInfo = false;
    float mapX = 0.0f;
    float mapZ = 0.0f;
    std::int32_t army = -1;
    std::uint32_t source = 0;
    bool noDecode = false;
    scfa::probe::CProbeRebuild* rebuild = nullptr; // `--rebuild`
    // Plan WP10.9 (`--display-model`): each decoded view's beat, the server's stamp and when it came; and each moving
    // entity's last positions, to tell how far off a made-up beat would have shown it.
    bool recordArrivals = false;
    std::vector<scfa::remote::client::SViewArrival> arrivals;
    struct STrack
    {
      std::uint32_t beat = 0;                   // of the newest position
      std::array<std::array<float, 3>, 3> at{}; // newest first
      std::uint32_t count = 0;                  // positions held, up to 3
    };
    std::unordered_map<std::uint32_t, STrack> tracks;
    std::array<std::vector<float>, 2> synthError; // a made-up beat 1 and 2 beats past the last real one: distance off
    int uid = 0;
    std::uint64_t launchInfos = 0;
    std::uint64_t tableMessages = 0; // `SessionTables`
    std::uint64_t poseBytes = 0;     // the views' pose lanes
    // Plan WP9.1 step 3: the views' effects lanes (remote/wire/EffectLane.h), each decoded.
    scfa::remote::wire::CEffectLaneReader effects;
    std::vector<scfa::remote::wire::SEffectLaneOp> effectOps;
    std::uint64_t effectBytes = 0;
    std::uint64_t effectLanes = 0; // with any op
    std::uint64_t effectOpCount = 0;
    std::uint64_t effectOpsByKind[static_cast<std::size_t>(moho::EEffectOp::Count)]{};
    std::uint64_t effectMaxLane = 0;
    std::uint64_t effectFailed = 0;
    std::uint64_t lanesSkipped = 0; // lanes this probe doesn't read: decals, sounds, a newer server's
    // The newest view's beat had game time (as the game client reads it: nobody paused, and the effects lane isn't
    // the one of a beat the sim didn't tick), and how many views had none.
    bool ticked = true;
    std::uint64_t untickedViews = 0;
    // Issue #795: the views' path lanes (remote/wire/PathLane.h), decoded; the paths wait for the predictor.
    std::uint64_t pathBytes = 0;
    std::uint64_t pathLanes = 0; // with any path
    std::uint64_t pathUnits = 0; // paths named, changes and clears
    std::uint64_t pathFailed = 0;
    std::vector<scfa::remote::wire::SPathLane> pendingPaths;
    // Plan WP5.14: the views' command-records lanes (remote/wire/CommandLane.h), each applied as the game client's view
    // client applies them: a record of a command it wasn't sent is dropped and counted (must stay 0).
    scfa::remote::wire::CCommandLaneReceiver commands;
    scfa::remote::wire::CCommandLaneReceiver::SBeat commandBeat;
    std::uint64_t commandLaneViews = 0; // views with the lane
    std::uint64_t commandMaxLane = 0;
    // Plan WP9.3: the lanes applied as the game client applies them (remote/client/EffectLaneApplier.h), against the
    // entities this probe's frames hold: ops on an effect it doesn't hold and creates on an entity it doesn't hold
    // (routing and the server's id translation must make both 0), creates of one held already (sent whole again after
    // its entity left the view and came back). The probe has no rules here, so it takes every blueprint as known.
    struct SEffectTarget final : scfa::remote::client::IEffectLaneTarget
    {
      SEffectTarget(
        const std::vector<std::uint32_t>& heldNow,
        const std::vector<std::uint32_t>& heldBefore
      ) noexcept
        : now(&heldNow)
        , before(&heldBefore)
      {}
      const std::vector<std::uint32_t>* now;    // the ids of the frames held, own and team, ascending
      const std::vector<std::uint32_t>* before; // those before the view just applied
      [[nodiscard]] bool HoldsEntity(
        const std::int32_t entity,
        const bool orRemoved
      ) const override
      {
        const auto id = static_cast<std::uint32_t>(entity);
        return entity >= 0 &&
          (std::binary_search(now->begin(), now->end(), id) ||
           (orRemoved && std::binary_search(before->begin(), before->end(), id)));
      }
      [[nodiscard]] bool Create(
        std::uint32_t,
        const scfa::remote::wire::SEffectLaneOp&,
        const std::string*,
        const std::string*
      ) override
      {
        return true;
      }
      void Change(
        std::uint32_t,
        const scfa::remote::wire::SEffectLaneOp&
      ) override
      {}
      void Destroy(
        std::uint32_t
      ) override
      {}
      void Light(
        const scfa::remote::wire::SEffectLaneOp&,
        const std::string*,
        const std::string*
      ) override
      {}
    };
    std::vector<std::uint32_t> heldIds;
    std::vector<std::uint32_t> previousIds;
    SEffectTarget effectTarget{heldIds, previousIds};
    scfa::remote::client::CEffectLaneApplier effectApplier{effectTarget};
    double beatMs = 0.0;
    double lateBase = 0.0; // the seconds at which beat 0 would have come
    bool haveLateBase = false;
    std::vector<float> lateMs; // each view's
    std::uint64_t views = 0;
    std::uint64_t failed = 0;
    std::uint64_t bytes = 0;
    std::uint64_t frameBytes = 0;
    std::uint64_t lastEntities = 0;
    std::uint64_t lastBeat = 0;
    std::uint64_t maxMessage = 0;
    std::uint64_t whole = 0; // views after the first whose frame came against nothing: after a reconnect
    std::uint64_t gameInfos = 0;
    std::uint64_t checks = 0;     // `ViewCheck`s compared
    std::uint64_t mismatches = 0; // and of them that didn't match
    bool askedWhole = false;      // a `ViewMismatch` went, and no check has matched since
    double damagedAt = -1.0;      // `--damage-at`'s time, once done
    double firstAt = -1.0;
    double lastAt = 0.0;
  };

  /**
   * Plan WP10.9 (`--display-model`): each entity of a decoded frame against where a made-up beat would have shown it
   * (remote/client/BeatSynthesis.h: carried on by the last real beat's motion), had this beat been made up from the one
   * before (1 beat past it) or from the one before that (2 beats past). Moving entities only, as a made-up beat moves
   * no other.
   */
  void TrackForSynthesis(
    SViews& out,
    const scfa::remote::wire::SViewFrame& frame,
    const std::uint32_t beat
  )
  {
    namespace wire = scfa::remote::wire;
    using scfa::remote::client::SSynthTransform;
    const auto at = [](const std::array<float, 3>& p) {
      SSynthTransform t;
      t.px = p[0];
      t.py = p[1];
      t.pz = p[2];
      return t;
    };
    for (const wire::SEntityRecord& record : frame.entities) {
      std::array<float, 3> now = record.farValue;
      if (!record.farPosition) {
        const wire::QuantizedPosition q =
          out.codec.deadReckoning ? wire::PredictPosition(record, beat, out.codec) : record.position;
        now = {out.codec.position.x.Decode(q[0]), out.codec.position.y.Decode(q[1]), out.codec.position.z.Decode(q[2])};
      }
      SViews::STrack& track = out.tracks[record.id];
      if (track.count != 0u && track.beat + 1u != beat) {
        track.count = 0; // a gap (a view it wasn't in): start again
      }
      for (int ahead = 1; ahead <= 2; ++ahead) {
        const auto newer = static_cast<std::size_t>(ahead - 1);
        if (track.count < static_cast<std::uint32_t>(ahead + 1) || track.at[newer] == track.at[newer + 1u]) {
          continue;
        }
        const SSynthTransform madeUp =
          scfa::remote::client::ExtrapolateTransform(at(track.at[newer + 1u]), at(track.at[newer]), ahead);
        out.synthError[newer].push_back(scfa::remote::client::PositionError(madeUp, at(now)));
      }
      track.at[2] = track.at[1];
      track.at[1] = track.at[0];
      track.at[0] = now;
      track.count = std::min<std::uint32_t>(track.count + 1u, 3u);
      track.beat = beat;
    }
  }

  void TakeView(
    SViews& out,
    const std::vector<std::uint8_t>& message,
    const double elapsed
  )
  {
    if (message.empty()) {
      return;
    }
    // The game client's own reader: a server since the fog byte sends one byte more than the first servers did.
    if (scfa::remote::client::SServerGameInfo info; scfa::remote::client::ReadGameInfo(message, info)) {
      const float sizes[2] = {info.mapSizeX, info.mapSizeZ};
      out.army = info.army;
      out.source = info.source;
      out.codec = scfa::remote::MakeViewCodec(sizes[0], sizes[1]);
      out.mapX = sizes[0];
      out.mapZ = sizes[1];
      out.haveInfo = true;
      if (out.rebuild != nullptr) {
        out.rebuild->OnGameInfo(sizes[0], sizes[1], out.army);
      }
      ++out.gameInfos;
      return;
    }
    if (message[0] == static_cast<std::uint8_t>(ESeatMessage::LaunchInfo)) {
      ++out.launchInfos;
      if (out.rebuild != nullptr && !out.rebuild->HasRules()) {
        const auto loaded = out.rebuild->OnLaunchInfo(std::span<const std::uint8_t>(message).subspan(1), out.uid);
        if (loaded) {
          std::println(
            "probe {}: {:.1f} s: rebuild: rules from the server's launch info ({} bytes)",
            out.uid,
            elapsed,
            message.size() - 1u
          );
        } else {
          std::println("probe {}: {:.1f} s: rebuild: {}", out.uid, elapsed, loaded.error());
        }
      }
      return;
    }
    if (message[0] == static_cast<std::uint8_t>(ESeatMessage::ContentNames)) {
      if (out.rebuild != nullptr) {
        out.rebuild->OnContentNames(message);
      }
      return;
    }
    if (message[0] == static_cast<std::uint8_t>(ESeatMessage::SessionTables)) {
      ++out.tableMessages;
      if (out.rebuild != nullptr) {
        out.rebuild->OnTables(message);
      }
      return;
    }
    if (message[0] != static_cast<std::uint8_t>(ESeatMessage::View)) {
      return;
    }
    ++out.views;
    out.bytes += message.size();
    out.maxMessage = std::max<std::uint64_t>(out.maxMessage, message.size());
    out.firstAt = out.firstAt < 0.0 ? elapsed : out.firstAt;
    out.lastAt = elapsed;

    ByteReader reader(message.data() + 1, message.size() - 1u);
    const std::uint64_t beat = reader.Varint();
    const std::uint64_t entities = reader.Varint();
    const std::uint64_t teamEntities = reader.Varint();
    if (out.noDecode) {
      out.lastEntities = entities;
      out.lastBeat = beat;
      return;
    }
    const std::uint64_t frameSize = reader.Varint();
    const std::uint8_t* const frame = reader.Bytes(frameSize);
    const std::uint64_t teamSize = reader.Varint();
    const std::uint8_t* const team = reader.Bytes(teamSize);
    bool ok = reader.Ok() && out.haveInfo;
    // The other lanes' sizes must add up to the message, to its last byte: army, grid, Lua.
    std::span<const std::uint8_t> lanes[3];
    for (int lane = 0; lane < 3 && ok; ++lane) {
      const std::uint64_t size = reader.Varint();
      const std::uint8_t* const bytes = reader.Bytes(size);
      ok = reader.Ok();
      if (ok) {
        lanes[lane] = std::span<const std::uint8_t>(bytes, size);
      }
    }
    // Plan WP8.1: a server that sends poses adds them as a sixth lane; plan WP9.1 step 3: the effect ops as a seventh.
    // Lanes after those are a newer server's, skipped.
    std::span<const std::uint8_t> poses;
    bool hasPoses = false;
    std::span<const std::uint8_t> effectLane;
    std::span<const std::uint8_t> commandLane; // plan WP5.14: the eighth
    bool hasCommands = false;
    scfa::remote::wire::SBeatState beatState; // the eleventh: who paused the game, whether the sim ticked
    for (int lane = 0; ok && !reader.AtEnd(); ++lane) {
      const std::uint64_t size = reader.Varint();
      const std::uint8_t* const bytes = reader.Bytes(size);
      ok = reader.Ok();
      if (!ok) {
        break;
      }
      if (lane == 0) {
        poses = std::span<const std::uint8_t>(bytes, size);
        hasPoses = true;
        out.poseBytes += size;
      } else if (lane == 1) {
        effectLane = std::span<const std::uint8_t>(bytes, size);
      } else if (lane == 2) {
        commandLane = std::span<const std::uint8_t>(bytes, size);
        hasCommands = true;
      } else if (lane == 5) {
        ok = scfa::remote::wire::ReadBeatState(std::span<const std::uint8_t>(bytes, size), beatState);
      } else if (lane == 6) {
        // Issue #795: the twelfth, own units' paths.
        out.pathBytes += size;
        scfa::remote::wire::SPathLane paths;
        if (!scfa::remote::wire::ReadPathLane(std::span<const std::uint8_t>(bytes, size), paths)) {
          ++out.pathFailed;
        } else if (paths.whole || !paths.paths.empty()) {
          ++out.pathLanes;
          out.pathUnits += paths.paths.size();
          out.pendingPaths.push_back(std::move(paths));
        }
      } else {
        ++out.lanesSkipped;
      }
    }
    if (ok && hasCommands) {
      ++out.commandLaneViews;
      out.commandMaxLane = std::max<std::uint64_t>(out.commandMaxLane, commandLane.size());
      const std::uint64_t failedBefore = out.commands.Counts().failures;
      (void)out.commands.Apply(commandLane, out.commandBeat);
      if (out.commands.Counts().failures != failedBefore && out.commands.Counts().failures <= 3u) {
        std::println(
          "probe: {:.1f} s: the command-records lane of beat {} didn't decode ({} bytes)",
          elapsed,
          static_cast<unsigned long long>(beat),
          commandLane.size()
        );
      }
    }
    if (ok) {
      out.ticked = scfa::remote::wire::BeatTicked(beatState, effectLane);
      out.untickedViews += out.ticked ? 0u : 1u;
      out.effectBytes += effectLane.size();
      out.effectMaxLane = std::max<std::uint64_t>(out.effectMaxLane, effectLane.size());
      if (out.effects.Read(effectLane, out.effectOps)) {
        out.effectLanes += out.effectOps.empty() ? 0u : 1u;
        out.effectOpCount += out.effectOps.size();
        for (const scfa::remote::wire::SEffectLaneOp& op : out.effectOps) {
          ++out.effectOpsByKind[static_cast<std::size_t>(op.op)];
        }
      } else {
        if (out.effectFailed < 3u) {
          std::println(
            "probe: {:.1f} s: the effects lane of beat {} didn't decode ({} bytes, {} ops before the fault)",
            elapsed,
            static_cast<unsigned long long>(beat),
            effectLane.size(),
            out.effectOps.size()
          );
        }
        ++out.effectFailed;
      }
    }
    const bool lanesOk = ok;
    ok = ok && reader.AtEnd();
    const char* why = !lanesOk ? "lanes" : (!ok ? "bytes after the lanes" : nullptr);
    if (
      ok && out.views > 1u &&
      scfa::remote::wire::PeekFrameBaseline(std::span<const std::uint8_t>(frame, frameSize)) ==
        scfa::remote::wire::kNoBaseline
    ) {
      ++out.whole;
      std::println(
        "probe: {:.1f} s: a whole view at beat {}, {} + {} entities",
        elapsed,
        static_cast<unsigned long long>(beat),
        static_cast<unsigned long long>(entities),
        static_cast<unsigned long long>(teamEntities)
      );
    }
    if (ok) {
      if (out.rebuild != nullptr) {
        out.rebuild->OnView(
          std::span<const std::uint8_t>(frame, frameSize),
          std::span<const std::uint8_t>(team, teamSize),
          lanes[0],
          lanes[1],
          poses,
          hasPoses,
          effectLane,
          commandLane
        );
      }
      scfa::remote::wire::SViewFrame decoded;
      ok = out.window.Decode(std::span<const std::uint8_t>(frame, frameSize), out.codec, decoded);
      why = ok ? nullptr : "own frame";
      if (ok && decoded.entities.size() != entities) {
        ok = false;
        why = "own frame's count";
      }
      scfa::remote::wire::SViewFrame teamDecoded;
      if (ok && teamSize != 0u) {
        ok = out.teamWindow.Decode(std::span<const std::uint8_t>(team, teamSize), out.codec, teamDecoded);
        why = ok ? nullptr : "team frame";
        if (ok && teamDecoded.entities.size() != teamEntities) {
          ok = false;
          why = "team frame's count";
        }
      }
      if (!ok && out.failed < 3u) {
        const auto frameIdOf = [](const std::uint8_t* const bytes, const std::uint64_t size) -> std::uint32_t {
          if (size == 0u) {
            return 0u;
          }
          scfa::remote::wire::BitReader header(std::span<const std::uint8_t>(bytes, size));
          (void)header.ReadBits(16);
          return header.ReadBits(32);
        };
        std::println(
          "probe: {:.1f} s: team frame {} on base {}, the last team frame decoded {}; own frame {} on base {}, the "
          "last own {}",
          elapsed,
          frameIdOf(team, teamSize),
          teamSize != 0u ? scfa::remote::wire::PeekFrameBaseline(std::span<const std::uint8_t>(team, teamSize)) : 0u,
          out.teamFrame.frameId,
          frameIdOf(frame, frameSize),
          scfa::remote::wire::PeekFrameBaseline(std::span<const std::uint8_t>(frame, frameSize)),
          out.frame.frameId
        );
        std::println(
          "probe: {:.1f} s: the view of beat {} didn't decode: {} (own {} of {}, team {} of {}, {} + {} bytes)",
          elapsed,
          static_cast<unsigned long long>(beat),
          why != nullptr ? why : "?",
          decoded.entities.size(),
          static_cast<unsigned long long>(entities),
          teamDecoded.entities.size(),
          static_cast<unsigned long long>(teamEntities),
          static_cast<unsigned long long>(frameSize),
          static_cast<unsigned long long>(teamSize)
        );
      }
      if (ok && out.recordArrivals && out.readyNow >= 0.0) {
        out.readyByBeat.try_emplace(static_cast<std::int32_t>(beat), out.readyNow);
      }
      if (ok && out.recordArrivals) {
        // Plan WP10.9: when the view came, and how far a made-up beat would have been off for each moving entity.
        out.arrivals.push_back(
          scfa::remote::client::SViewArrival{
            static_cast<std::int32_t>(beat), static_cast<double>(decoded.serverMs) / 1000.0, elapsed
          }
        );
        TrackForSynthesis(out, decoded, static_cast<std::uint32_t>(beat));
        TrackForSynthesis(out, teamDecoded, static_cast<std::uint32_t>(beat));
      }
      out.frameBytes += frameSize + teamSize;
      out.lastEntities = entities + teamEntities;
      out.lastBeat = beat;
      out.frame = std::move(decoded);
      out.teamFrame = std::move(teamDecoded);
      out.haveFrame = ok;
      // Plan WP9.3: the effects lane, after the frames whose entities it names. A view whose own frame came against
      // nothing is whole: the server takes this client to hold no effect then.
      out.previousIds.swap(out.heldIds);
      out.heldIds.clear();
      for (const scfa::remote::wire::SViewFrame* const held : {&out.frame, &out.teamFrame}) {
        for (const scfa::remote::wire::SEntityRecord& record : held->entities) {
          out.heldIds.push_back(record.id);
        }
      }
      std::sort(out.heldIds.begin(), out.heldIds.end());
      const bool whole = scfa::remote::wire::PeekFrameBaseline(std::span<const std::uint8_t>(frame, frameSize)) ==
        scfa::remote::wire::kNoBaseline;
      (void)out.effectApplier.Apply(effectLane, whole);
    }
    if (
      !ok && why != nullptr && out.failed < 3u &&
      (std::string_view(why) == "lanes" || std::string_view(why) == "bytes after the lanes")
    ) {
      std::println(
        "probe: {:.1f} s: the view of beat {} didn't decode: {}", elapsed, static_cast<unsigned long long>(beat), why
      );
    }
    out.failed += ok ? 0u : 1u;

    // How late against the earliest any view has come, as this clock and the server's share no start.
    if (out.beatMs > 0.0) {
      const double due = static_cast<double>(beat) * out.beatMs / 1000.0;
      const double offset = elapsed - due;
      if (!out.haveLateBase || offset < out.lateBase) {
        out.lateBase = offset;
        out.haveLateBase = true;
      }
      out.lateMs.push_back(static_cast<float>((offset - out.lateBase) * 1000.0));
    }
  }

  /** What's being watched of an order: it reaches the unit's queue, and the unit moves. */
  struct SOrderWatch
  {
    std::uint32_t unit = 0;
    std::vector<std::uint32_t> group; // issue #795 (--order-group): every unit the order moves, `unit` first
    std::uint32_t commandId = 0;
    scfa::remote::wire::QuantizedPosition from{};
    bool queued = false;
    bool moved = false;
    bool active = false;
    // Plan WPR.13: when it was sent (s since the probe started, the view beat then), and the server's answer.
    double sentAt = 0.0;
    std::uint32_t sentBeat = 0;
    double answeredAt = -1.0;
    std::uint64_t answerBeat = 0;
  };

  // Issue #529: one moment of the order schedule, and one order given from it.
  struct SScheduled
  {
    double at = 0.0;
    int count = 0;
  };

  struct SScheduledOrder
  {
    double givenAt = 0.0; // seconds after the first view
    std::uint64_t givenBeat = 0;
    std::uint64_t answerBeat = 0; // the beat the server ran it in
    double answeredAt = -1.0;
    int burst = 0;
  };

  [[nodiscard]] std::vector<SScheduled> ReadSchedule(
    const std::string& path
  )
  {
    std::vector<SScheduled> schedule;
    if (std::FILE* const file = std::fopen(path.c_str(), "r"); file != nullptr) {
      char line[256];
      while (std::fgets(line, sizeof(line), file) != nullptr) {
        SScheduled entry;
        if (line[0] != '#' && std::sscanf(line, "%lf %d", &entry.at, &entry.count) == 2 && entry.count > 0) {
          schedule.push_back(entry);
        }
      }
      std::fclose(file);
    }
    std::sort(schedule.begin(), schedule.end(), [](const SScheduled& a, const SScheduled& b) {
      return a.at < b.at;
    });
    return schedule;
  }

  [[nodiscard]] const scfa::remote::wire::SEntityRecord* OwnUnit(
    const SViews& views
  )
  {
    // An entity id holds its family and its army's source byte (remote/ViewIdMap.h); units are family 0.
    for (const scfa::remote::wire::SEntityRecord& record : views.frame.entities) {
      if (
        record.isUnit && (record.id >> 28u) == 0u && static_cast<std::int32_t>((record.id >> 20u) & 0xFFu) == views.army
      ) {
        return &record;
      }
    }
    return nullptr;
  }

  [[nodiscard]] const scfa::remote::wire::SEntityRecord* FindEntity(
    const SViews& views,
    const std::uint32_t id
  )
  {
    for (const scfa::remote::wire::SViewFrame* const frame : {&views.frame, &views.teamFrame}) {
      for (const scfa::remote::wire::SEntityRecord& record : frame->entities) {
        if (record.id == id) {
          return &record;
        }
      }
    }
    return nullptr;
  }

  [[nodiscard]] const char* AnswerText(
    const std::uint8_t answer
  ) noexcept
  {
    switch (static_cast<ECommandAnswer>(answer)) {
    case ECommandAnswer::Applied:
      return "applied";
    case ECommandAnswer::Refused:
      return "refused";
    case ECommandAnswer::Dropped:
      return "dropped";
    }
    return "?";
  }

  /** Plan WP2.2, WP2.13: what the probe saw of the lobby. */
  struct SLobbySeen
  {
    std::uint64_t messages = 0;
    std::string role = "none"; // from the server's Host or Join signal
    std::int32_t hostUid = 0;
    bool welcomed = false;
    std::int32_t hostedTime = 0;
    std::vector<std::int32_t> peers;       // from ConnectToPeer signals, in order
    std::vector<std::int32_t> established; // the last EstablishedPeers
    std::vector<std::int32_t> scriptFrom;  // senders of script data, as the relay wrote them
    std::vector<std::int32_t> deleted;     // from DisconnectFromPeer signals
    bool rejected = false;
  };

  /** One `Lobby` frame from the server: varint sender (0: the server's signal), then the message; printed and noted. */
  void TakeLobby(
    const int uid,
    const double elapsed,
    const std::vector<std::uint8_t>& frame,
    SLobbySeen& seen
  )
  {
    ByteReader reader(frame.data() + 1, frame.size() - 1u);
    const auto from = static_cast<std::int32_t>(reader.Varint());
    std::size_t at = 1u + scfa::remote::net::VarintSize(static_cast<std::uint64_t>(from));
    if (from == 0 && reader.Ok() && at < frame.size()) {
      ++seen.messages;
      scfa::remote::net::SRoomSignal signal;
      if (!scfa::remote::net::DecodeRoomSignal(std::span<const std::uint8_t>(frame).subspan(at), signal)) {
        std::println("probe {}: {:.1f} s: a malformed lobby signal", uid, elapsed);
        return;
      }
      using scfa::remote::net::ERoomSignal;
      switch (signal.kind) {
      case ERoomSignal::Host:
        seen.role = "host";
        std::println("probe {}: {:.1f} s: lobby: host it as \"{}\", map {}", uid, elapsed, signal.name, signal.text);
        break;
      case ERoomSignal::Join:
        seen.role = "join";
        seen.hostUid = signal.uid;
        std::println(
          "probe {}: {:.1f} s: lobby: join host \"{}\" (uid {}) as \"{}\"",
          uid,
          elapsed,
          signal.text,
          signal.uid,
          signal.name
        );
        break;
      case ERoomSignal::ConnectToPeer:
        seen.peers.push_back(signal.uid);
        std::println(
          "probe {}: {:.1f} s: lobby: connect to peer \"{}\" (uid {})", uid, elapsed, signal.name, signal.uid
        );
        break;
      case ERoomSignal::DisconnectFromPeer:
        seen.deleted.push_back(signal.uid);
        std::println("probe {}: {:.1f} s: lobby: peer {} left", uid, elapsed, signal.uid);
        break;
      case ERoomSignal::LaunchRefused:
        std::println("probe {}: {:.1f} s: lobby: launch refused: {}", uid, elapsed, signal.text);
        break;
      case ERoomSignal::Launching:
        std::println("probe {}: {:.1f} s: lobby: the server is starting the match", uid, elapsed);
        break;
      case ERoomSignal::MapTaken:
        std::println("probe {}: {:.1f} s: lobby: the map is {} now", uid, elapsed, signal.text);
        break;
      case ERoomSignal::MapRefused:
        std::println("probe {}: {:.1f} s: lobby: map refused: {}", uid, elapsed, signal.text);
        break;
      case ERoomSignal::Notice:
        std::println("probe {}: {:.1f} s: lobby: told: {}", uid, elapsed, signal.text);
        break;
      }
      return;
    }
    if (!reader.Ok() || at + 3u > frame.size()) {
      std::println("probe {}: {:.1f} s: a malformed lobby frame", uid, elapsed);
      return;
    }
    ++seen.messages;
    const std::uint8_t type = frame[at];
    const std::size_t end = frame.size();
    at += 3u;
    const auto string = [&] {
      std::string text;
      while (at < end && frame[at] != 0u) {
        text.push_back(static_cast<char>(frame[at++]));
      }
      ++at;
      return text;
    };
    const auto int32 = [&] {
      std::uint32_t bits = 0;
      for (std::size_t i = 0; i < 4u && at < end; ++i) {
        bits |= static_cast<std::uint32_t>(frame[at++]) << (8u * i);
      }
      return static_cast<std::int32_t>(bits);
    };
    switch (type) {
    case 102: { // Welcome
      const std::string hostName = string();
      const std::int32_t hostUid = int32();
      const std::int32_t assigned = int32();
      const std::string name = string();
      seen.hostedTime = int32();
      seen.welcomed = assigned == uid;
      std::println(
        "probe {}: {:.1f} s: lobby: welcome from host \"{}\" (uid {}): uid {}, name \"{}\", seed {}",
        uid,
        elapsed,
        hostName,
        hostUid,
        assigned,
        name,
        seen.hostedTime
      );
      break;
    }
    case 101:
      seen.rejected = true;
      std::println("probe {}: {:.1f} s: lobby: rejected, {}", uid, elapsed, string());
      break;
    case 103: { // NewPeer
      const std::string name = string();
      const auto address = static_cast<std::uint32_t>(int32());
      const std::uint16_t port = at + 2u <= end ? static_cast<std::uint16_t>(frame[at] | (frame[at + 1] << 8)) : 0u;
      at += 2u;
      const std::int32_t peer = int32();
      seen.peers.push_back(peer);
      std::println(
        "probe {}: {:.1f} s: lobby: new peer \"{}\" uid {} at {}.{}.{}.{}:{}",
        uid,
        elapsed,
        name,
        peer,
        address >> 24,
        (address >> 16) & 0xFFu,
        (address >> 8) & 0xFFu,
        address & 0xFFu,
        port
      );
      break;
    }
    case 104:
      seen.deleted.push_back(int32());
      std::println("probe {}: {:.1f} s: lobby: peer {} left", uid, elapsed, seen.deleted.back());
      break;
    case 105: { // EstablishedPeers
      seen.established.clear();
      for (std::int32_t peer = int32(); peer != -1 && at <= end; peer = int32()) {
        seen.established.push_back(peer);
      }
      std::string list;
      for (const std::int32_t peer : seen.established) {
        list += (list.empty() ? "" : " ") + std::to_string(peer);
      }
      std::println("probe {}: {:.1f} s: lobby: established {}", uid, elapsed, list);
      break;
    }
    case 106:
    case 107: {
      seen.scriptFrom.push_back(from);
      // Plan WPR.49: FAF lobby's game options as they arrived, after the relay.
      std::string options;
      scfa::server::SLuaBytesValue value;
      if (scfa::server::ParseLuaBytes(std::span<const std::uint8_t>(frame).subspan(at), value)) {
        const scfa::server::SLuaBytesValue* const type = value.Field("Type");
        const scfa::server::SLuaBytesValue* const table = value.Field("Options");
        if (type != nullptr && type->kind == scfa::server::SLuaBytesValue::EKind::String) {
          options = ", " + type->text; // plan WP17.6: every type, so a test sees what a player's requests became
          for (std::size_t i = 0;
               table != nullptr && table->kind == scfa::server::SLuaBytesValue::EKind::Table && i < table->keys.size();
               ++i) {
            const scfa::server::SLuaBytesValue& option = table->values[i];
            float number = 0.0f;
            std::memcpy(&number, option.raw, sizeof(float));
            const std::string text = option.kind == scfa::server::SLuaBytesValue::EKind::String ? option.text
              : option.kind == scfa::server::SLuaBytesValue::EKind::Boolean ? (option.raw[0] != 0u ? "true" : "false")
              : option.kind == scfa::server::SLuaBytesValue::EKind::Number  ? std::to_string(static_cast<int>(number))
                                                                            : std::string("?");
            options += " " + table->keys[i].text + "=" + text;
          }
        }
      }
      std::println(
        "probe {}: {:.1f} s: lobby: script data from uid {}, {} bytes{}", uid, elapsed, from, end - at, options
      );
      break;
    }
    default:
      std::println("probe {}: {:.1f} s: lobby: message {} from uid {}", uid, elapsed, type, from);
      break;
    }
  }

  /** Each scheduled action once, when its time has come. */
  [[nodiscard]] bool Due(
    double& at,
    const double elapsed
  ) noexcept
  {
    if (at < 0.0 || elapsed < at) {
      return false;
    }
    at = -1.0;
    return true;
  }
} // namespace

int main(
  const int argc,
  char** const argv
)
{
  SOptions options;
  if (!ReadOptions(argc, argv, options)) {
    std::println(
      "usage: scfa_server_probe --server <ip:port> --uid <n> --token <t> [--seconds <s>] [--no-load] [--pause-at <s> "
      "[--pause-every <s>]] [--resume-at <s>] [--forge-at <s>] [--vanish-at <s> [--vanish-for <s>]] [--reconnect <s>] "
      "[--fallback-server <ip:port> [--fallback-after <s>] [--resume-views] [--watch-other-host]] "
      "[--link-thread] [--no-congestion-control] "
      "[--leave-at <s>] [--end-game-at <s>] [--save-ask-at <s>] [--save-answer yes|no] "
      "[--rate-every <s>] [--order-at <s> [--order-every <s>]] [--attack-blip-at <s>] [--forge-id-at <s>] "
      "[--attack-hidden-at <s> --hidden-id <id>] [--fuzz-at <s> [--fuzz-count <n>]] [--flood-at <s>] "
      "[--break-alliance-at <s> --break-with <army>] [--save-views <file>] [--no-view-compression] [--damage-at <s>] "
      "[--lobby-name <name> [--lobby-say-to <uid> --lobby-say-at <s>] [--lobby-launch <match.lua> --lobby-launch-at "
      "<s>] [--lobby-map <s>:<scenario>]... "
      "[--lobby-options <key=value,...> --lobby-options-at <s>] [--lobby-player-options <key=value,...> "
      "--lobby-player-options-at <s> [--lobby-player-options-then <key=value,...> --lobby-player-options-then-at <s>]] "
      "[--lobby-request <Type> --lobby-request-at <s>] [--lobby-assign-slot <n> "
      "--lobby-assign-at <s>] [--lobby-eject-at <s>] [--lobby-established-at <s>]] [--speed-limit <step> "
      "--speed-limit-at <s>] [--focus-army <army> --focus-army-at <s>] [--cameras-every <s> [--camera-at "
      "<x,z,half-width>]] [--content-report rules|wrong] [--ui-mods <uid,...>|none] [--beat-ms <ms>] [--display-model "
      "<arrivals file>] [--loss <percent>] [--latency-ms <ms>] [--jitter-ms <ms>] [--partition-at <s> --partition-for "
      "<s>] [--lua-keys] [--bandwidth-kbps <kbit/s> [--buffer-ms <ms>]] [--rebuild <match.lua> /init <init.lua> "
      "[--host-effects]] [--orders <schedule> [--order-log <csv>] [--beat-log <csv>]] [--predict <csv> "
      "[--predict-depth <beats>] [--predict-paths 0|1] [--predict-guess 0|1] [--order-detour 0|1] [--order-group <n>] "
      "[--predict-variants <p|g|f|h|n>,...] [--reorders <s>:<dx>:<dz>,...] [--stop-after <s>] "
      "[--order-kind move|patrol|attack|attack-move] [--predict-first 0|1] [--order-step <units>] [--air 0|1] "
      "[--spawn <bp>:<n>[@<army>],... [--spawn-at <s>] [--spawn-in-trees 0|1]]]"
    );
    return 3;
  }

  scfa::probe::CProbeRebuild rebuild;
  rebuild.SetHostEffects(options.hostEffects);
  if (options.rebuild == "server") {
    // Plan WPR.55: no match file; the rules come with the server's LaunchInfo.
    if (auto started = rebuild.Start(); !started) {
      std::println("probe {}: rebuild: {}", options.uid, started.error());
      return 3;
    }
  } else if (!options.rebuild.empty()) {
    if (auto loaded = rebuild.Load(options.rebuild, options.uid); !loaded) {
      std::println("probe {}: rebuild: {}", options.uid, loaded.error());
      return 3;
    }
    std::println("probe {}: rebuild: rules of {} loaded", options.uid, options.rebuild);
  }
  CImpairedPath path;
  SEndpoint server = options.server;
  if (options.path.Any()) {
    if (
      auto started = path.Start(options.server, options.path, static_cast<std::uint32_t>(options.uid) + 1u); !started
    ) {
      std::println("probe {}: {}", options.uid, started.error());
      return 3;
    }
    server = path.PlayerSide();
  }
  ChannelConfig channelConfig;
  channelConfig.congestionControl = options.congestionControl;
  CClientLink link(options.uid, MakeToken(options.token), server, channelConfig);
  link.SetCompressionOffer(!options.noViewCompression);
  if (options.reconnect > 0.0) {
    link.SetReconnectWindow(static_cast<std::uint64_t>(options.reconnect * 1e6));
  }
  std::uint32_t reconnectsSeen = 0;
  SEndpoint otherHost = options.fallback; // issue #721
  std::uint64_t hostMovedAtUs = 0;
  std::uint32_t hostMoves = 0;
  // Issue #721: what this player holds by message kind, for `ResumeViews`; and the other host's checks against the
  // frames held after the same beat from this player's own host.
  std::uint64_t heldTablesBeat = 0;
  std::uint64_t heldLuaBeat = 0;
  bool resumeOwed = false;
  std::uint64_t resumesAsked = 0;
  std::unique_ptr<CClientLink> otherLink;
  bool watchJoined = false;
  std::map<std::uint64_t, std::array<std::uint64_t, 2>> ownChecks;
  std::map<std::uint64_t, std::array<std::uint64_t, 2>> otherChecks;
  std::uint64_t otherCompared = 0;
  std::uint64_t otherDiffer = 0;
  if (options.watchOther && options.hasFallback) {
    otherLink = std::make_unique<CClientLink>(options.uid, MakeToken(options.token), otherHost, channelConfig);
    if (auto opened = otherLink->Open(); !opened) {
      std::println("probe {}: the link to the other host: {}", options.uid, opened.error());
      otherLink.reset();
    }
  }
  if (auto opened = link.Open(); !opened) {
    std::println("probe {}: {}", options.uid, opened.error());
    return 3;
  }

  const auto start = std::chrono::steady_clock::now();
  if (options.linkThread) {
    link.StartPumpThread([start] {
      return static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - start).count()
      );
    }, 0, {});
  }
  bool joined = false;
  bool refused = false;
  bool speedLimitSent = false; // sent once: a new host gets it again
  bool vanished = false;
  double returnAt = -1.0;
  std::uint64_t beatMessages = 0;
  std::vector<std::string> luaKeysSeen; // `--lua-keys`
  bool luaKeysAfterPartition = false;
  std::uint64_t lastBeat = 0;
  std::uint64_t joins = 0;
  SLobbySeen lobby;
  std::vector<std::uint8_t> message;
  SViews views;
  views.beatMs = options.beatMs;
  views.noDecode = options.noDecode;
  views.recordArrivals = !options.displayModel.empty() || !options.beatLogPath.empty() || !options.orderLogPath.empty();
  views.rebuild = options.rebuild.empty() ? nullptr : &rebuild;
  views.uid = options.uid;
  // Left to the process's end to close.
  std::FILE* const saved = options.saveViews.empty() ? nullptr : std::fopen(options.saveViews.c_str(), "wb");
  std::deque<const char*> asked; // what each answer will be about, in order
  // Issue #529: the link's send count after each of those; a lost channel's leave no answer to wait for.
  std::deque<std::uint64_t> askedAt;
  std::uint64_t ordersLostWithChannel = 0;
  // Issue #529 (`--orders`): the schedule, the orders given from it and those still waiting for the server's answer.
  const std::vector<SScheduled> schedule =
    options.ordersPath.empty() ? std::vector<SScheduled>{} : ReadSchedule(options.ordersPath);
  if (!options.ordersPath.empty() && schedule.empty()) {
    std::println("probe {}: --orders: nothing scheduled in {}", options.uid, options.ordersPath);
    return 3;
  }
  std::size_t nextScheduled = 0;
  double playAt = -1.0; // when the first view came: the schedule's zero
  std::vector<SScheduledOrder> scheduledOrders;
  std::deque<std::size_t> scheduledWaiting;
  std::uint64_t scheduledSkipped = 0;
  std::uint32_t scheduledCursor = 0;
  std::uint64_t answers[3] = {};
  SRosterSeen rosterSeen;
  double nextCameraAt = 0.0; // plan WP11.1
  std::uint64_t camerasSent = 0;
  scfa::remote::wire::SRoster lastRoster{};
  std::uint32_t nextCommand = 1u;
  SOrderWatch watch;
  std::size_t reordersSent = 0; // issue #795: --reorders given so far
  // docs/servers/CLIENT_SERVER.md (`--predict`, with `--rebuild` for the blueprints and `--order-every` for the
  // orders): the game client's prediction of its own units (remote/client/OwnUnitPredictor.h) on the views this probe
  // gets, under a display that stands `--predict-depth` beats behind the newest view and ticks once a beat. The CSV has
  // a row per order sent (O), answer (A), view of the ordered unit (S: the server's place) and display tick (D: the
  // place shown with prediction, and the server's place at the display's beat, which is what a client without it
  // shows).
  struct SPredictVariant
  {
    std::string name; // empty: the only one
    bool paths = false;
    bool guess = false;
    std::unique_ptr<scfa::remote::client::COwnUnitPredictor> predictor =
      std::make_unique<scfa::remote::client::COwnUnitPredictor>();
    // Its own, so each variant's guess counts and times are its own (no answers cached for another variant).
    std::unique_ptr<scfa::remote::client::COwnRouteGuesser> guesser =
      std::make_unique<scfa::remote::client::COwnRouteGuesser>();
  };
  std::vector<SPredictVariant> variants;
  if (options.predictVariants.empty()) {
    SPredictVariant only;
    only.paths = options.predictPaths;
    only.guess = options.predictGuess;
    variants.push_back(std::move(only));
  } else {
    std::size_t start = 0;
    while (start < options.predictVariants.size()) {
      std::size_t end = options.predictVariants.find(',', start);
      end = end == std::string::npos ? options.predictVariants.size() : end;
      SPredictVariant variant;
      variant.name = options.predictVariants.substr(start, end - start);
      variant.paths = variant.name.find('p') != std::string::npos;
      variant.guess = variant.name.find('g') != std::string::npos;
      scfa::remote::client::SPredictConfig config;
      config.routeWhileFollowed = variant.name.find('f') != std::string::npos;
      config.stepKeepsFacing = variant.name.find('h') != std::string::npos;
      variant.predictor->SetConfig(config);
      variants.push_back(std::move(variant));
      start = end + 1u;
    }
  }
  std::FILE* predictLog = nullptr;
  std::int32_t predictNewest = -1;
  std::int32_t predictShown = -1;
  double predictTickAt = -1.0;
  std::deque<std::int32_t> predictLeads; // the last answers' beat minus the newest view's at sending
  const auto predictLead = [&predictLeads]() -> std::int32_t {
    // The game driver's rule (NetworkSimDriver::PredictLead).
    const std::vector<std::int32_t> leads(predictLeads.begin(), predictLeads.end());
    return scfa::remote::client::COwnUnitPredictor::LeadFromAnswers(leads);
  };
  if (!options.predictPath.empty()) {
    predictLog = std::fopen(options.predictPath.c_str(), "w");
    if (predictLog == nullptr) {
      std::println("probe {}: --predict: can't write {}", options.uid, options.predictPath);
      return 3;
    }
    std::fprintf(predictLog, "kind,seconds,beat,a,b,c,d,e,f\n");
  }
  // Issue #795: the route the game client guesses for an order, on the map and the views this probe rebuilt (needs
  // `--rebuild`); each guess is a G row: the result, then the corners as x;z pairs.
  for (SPredictVariant& variant : variants) {
    if (predictLog == nullptr || !variant.guess) {
      continue;
    }
    const std::string* const variantName = &variant.name;
    scfa::remote::client::COwnRouteGuesser* const guesser = variant.guesser.get();
    variant.predictor->SetRoutePlanner([&, variantName, guesser](
                                         const std::uint32_t id,
                                         const float fromX,
                                         const float fromZ,
                                         const float toX,
                                         const float toZ,
                                         std::vector<std::array<float, 2>>& corners
                                       ) {
      corners.clear();
      const moho::STIMap* const map = rebuild.Map();
      const scfa::remote::client::CSyncRebuilder* const held = rebuild.Rebuilder();
      if (map == nullptr || held == nullptr) {
        return;
      }
      const auto result = guesser->Guess(*map, *held, views.views, id, fromX, fromZ, toX, toZ, corners);
      std::string points;
      for (const std::array<float, 2>& corner : corners) {
        points += std::format("{}{:.2f};{:.2f}", points.empty() ? "" : " ", corner[0], corner[1]);
      }
      std::fprintf(
        predictLog,
        "G,%s,,%d,%.2f,%.2f,%.2f,%.2f,%s\n",
        variantName->c_str(),
        result ? static_cast<int>(*result) : -1,
        fromX,
        fromZ,
        toX,
        toZ,
        points.c_str()
      );
    });
  }
  bool orderWanted = false;
  bool blipWanted = false;
  bool forgedWanted = false;
  bool hiddenWanted = false;
  bool orderAnswered = false;
  bool orderApplied = false;
  bool ordered = options.orderAt >= 0.0;
  // --order-every: each finished order's figures (beats from the view it was sent at to the beat that ran it, ms to
  // the server's answer, ms to the first view holding it), when the next one is due, and orders given up on.
  std::vector<double> orderBeatsOn;
  std::vector<double> orderAnswerMs;
  std::vector<double> orderViewMs;
  double nextOrderAt = -1.0;
  double stopAt = -1.0; // `--stop-after`: when the last order's units are stopped
  std::uint64_t ordersSent = 0;
  std::uint64_t ordersUnseen = 0;
  std::uint32_t attackedBlip = 0u;
  int fuzzLeft = 0;
  bool flooding = false;
  std::uint64_t floodSent = 0;
  std::mt19937 fuzzRandom(static_cast<std::uint32_t>(options.uid) * 7919u + 1u);
  static constexpr moho::ECmdStreamOp kFuzzOps[] = {
    moho::ECmdStreamOp::CMDST_ProcessInfoPair,
    moho::ECmdStreamOp::CMDST_IssueCommand,
    moho::ECmdStreamOp::CMDST_IssueFactoryCommand,
    moho::ECmdStreamOp::CMDST_IncreaseCommandCount,
    moho::ECmdStreamOp::CMDST_DecreaseCommandCount,
    moho::ECmdStreamOp::CMDST_SetCommandTarget,
    moho::ECmdStreamOp::CMDST_SetCommandType,
    moho::ECmdStreamOp::CMDST_SetCommandCells,
    moho::ECmdStreamOp::CMDST_RemoveCommandFromQueue,
    moho::ECmdStreamOp::CMDST_LuaSimCallback,
  };

  // --rate-every: where the current interval started (time and view bytes so far) and when it ends.
  double rateFromAt = 0.0;
  std::uint64_t rateFromBytes = 0;
  // The live channel's datagram bytes in and out at the interval's start (a new channel after a reconnect starts at 0).
  std::uint64_t rateFromWireIn = 0;
  std::uint64_t rateFromWireOut = 0;
  double rateNextAt = options.rateEvery;
  // Issue #529: the longest time between two reads of the socket in each interval, and how often it passed 20 ms:
  // while this thread decodes a view the link isn't read, so acknowledgements wait and the round trip looks longer.
  std::uint64_t lastPumpUs = 0;
  std::uint64_t pumpGapMaxUs = 0;
  std::uint64_t pumpGapsOver20 = 0;
  for (;;) {
    const double elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    if (elapsed >= options.seconds) {
      break;
    }
    const auto nowUs = static_cast<std::uint64_t>(elapsed * 1e6);
    // Plan WPR.7: the view bytes of each interval, for the peaks a whole-session mean hides (the connection a player
    // needs is set by them). Counted from the first view, as the final KB/s is.
    if (options.rateEvery > 0.0 && elapsed >= rateNextAt) {
      const double span = elapsed - rateFromAt;
      const std::optional<scfa::remote::net::ChannelStats> channel = link.LiveChannelStats();
      const std::uint64_t wireIn = channel.has_value() ? channel->bytesReceived : 0u;
      const std::uint64_t wireOut = channel.has_value() ? channel->bytesSent : 0u;
      const auto wireRate = [span](const std::uint64_t now, const std::uint64_t from) {
        return span > 0.0 && now >= from ? static_cast<double>(now - from) / 1024.0 / span : 0.0;
      };
      // View bytes as decoded, the channel's datagram bytes in and out, its RTT (RFC 6298 smoothing over acked
      // datagrams) and the share of its last 256 sent datagrams counted lost; then, so far on this channel, the
      // server's datagrams received, those skipped and not (yet) filled by a late arrival, and those that came late.
      std::println(
        "probe {}: rate {:.0f}-{:.0f} s: {:.1f} KB/s, wire in {:.1f} out {:.1f} KB/s, rtt latest {:.1f} smoothed "
        "{:.1f} min {:.1f} var {:.1f} ms, loss {:.1f}%, in datagrams {} missing {} reordered {}",
        options.uid,
        rateFromAt,
        elapsed,
        span > 0.0 && views.views > 0 ? static_cast<double>(views.bytes - rateFromBytes) / 1024.0 / span : 0.0,
        wireRate(wireIn, rateFromWireIn),
        wireRate(wireOut, rateFromWireOut),
        channel.has_value() ? static_cast<double>(channel->rttLatestUs) / 1000.0 : -1.0,
        channel.has_value() ? static_cast<double>(channel->rttSmoothedUs) / 1000.0 : -1.0,
        channel.has_value() ? static_cast<double>(channel->rttMinUs) / 1000.0 : -1.0,
        channel.has_value() ? static_cast<double>(channel->rttVarUs) / 1000.0 : -1.0,
        channel.has_value() ? channel->lossRecent * 100.0 : -1.0,
        static_cast<unsigned long long>(channel.has_value() ? channel->datagramsReceived : 0u),
        static_cast<unsigned long long>(channel.has_value() ? channel->inboundMissing : 0u),
        static_cast<unsigned long long>(channel.has_value() ? channel->inboundReordered : 0u)
      );
      rateFromAt = elapsed;
      rateFromBytes = views.bytes;
      rateFromWireIn = wireIn;
      rateFromWireOut = wireOut;
      rateNextAt = elapsed + options.rateEvery;
      std::println(
        "probe {}: link reads {:.0f}-{:.0f} s: longest gap {:.1f} ms, {} over 20 ms",
        options.uid,
        rateFromAt - options.rateEvery,
        rateFromAt,
        static_cast<double>(pumpGapMaxUs) / 1000.0,
        static_cast<unsigned long long>(pumpGapsOver20)
      );
      pumpGapMaxUs = 0;
      pumpGapsOver20 = 0;
    }

    if (Due(returnAt, elapsed)) {
      vanished = false;
      link.Reconnect();
      std::println("probe {}: {:.1f} s: coming back", options.uid, elapsed);
    }
    if (vanished) {
      std::this_thread::sleep_for(std::chrono::milliseconds(20));
      // What arrives meanwhile stays in the socket, and fails as a stale channel's once back.
      continue;
    }

    if (lastPumpUs != 0u) {
      const std::uint64_t gapUs = nowUs - lastPumpUs;
      pumpGapMaxUs = std::max(pumpGapMaxUs, gapUs);
      pumpGapsOver20 += gapUs > 20'000u ? 1u : 0u;
    }
    lastPumpUs = nowUs;
    link.Pump(nowUs);
    // Issue #721: a carried player whose host is silent goes on with the other simulating player.
    if (
      const auto silentAfterUs = static_cast<std::uint64_t>(options.fallbackAfter * 1e6); options.hasFallback &&
      joins > 0u && link.SinceLastReceivedUs(nowUs) > silentAfterUs && nowUs - hostMovedAtUs > silentAfterUs
    ) {
      std::println(
        "probe {}: {:.1f} s: its host {} has been silent for {:.1f} s; going on with {}",
        options.uid,
        elapsed,
        server.Text(),
        static_cast<double>(link.SinceLastReceivedUs(nowUs)) / 1e6,
        otherHost.Text()
      );
      std::swap(server, otherHost);
      otherLink.reset(); // its seat there is this link's from now on
      link.MoveTo(server, nowUs);
      hostMovedAtUs = nowUs;
      ++hostMoves;
      // What it holds goes on only while the other host agreed with it: views that differ from the other host's
      // can't be continued by that host's changes, so the view comes whole.
      resumeOwed = options.resumeViews && otherDiffer == 0u;
      if (options.resumeViews && !resumeOwed) {
        std::println(
          "probe {}: {:.1f} s: the views held differ from the other host's; its view comes whole", options.uid, elapsed
        );
      }
    }
    if (otherLink) {
      otherLink->Pump(nowUs);
      if (otherLink->State() == CClientLink::EState::Connected && !watchJoined) {
        watchJoined = true;
        const auto kind = static_cast<std::uint8_t>(ESeatMessage::WatchViews);
        (void)otherLink->SendReliable(&kind, 1u);
        std::println(
          "probe {}: {:.1f} s: takes the checks of the other host {}", options.uid, elapsed, otherHost.Text()
        );
      }
      std::vector<std::uint8_t> checked;
      while (otherLink->TakeReliable(checked)) {
        if (checked.empty() || checked[0] != static_cast<std::uint8_t>(ESeatMessage::ViewCheck)) {
          continue;
        }
        ByteReader reader(checked.data() + 1, checked.size() - 1u);
        const std::uint64_t beat = reader.Varint();
        const std::uint8_t* const hashes = reader.Bytes(2u * sizeof(std::uint64_t));
        if (reader.Ok()) {
          std::memcpy(otherChecks[beat].data(), hashes, 2u * sizeof(std::uint64_t));
        }
      }
      // A beat both have: what this player holds after its own host's view against what the other host says a
      // player of this army holds.
      for (auto own = ownChecks.begin(); own != ownChecks.end();) {
        const auto other = otherChecks.find(own->first);
        if (other == otherChecks.end()) {
          ++own;
          continue;
        }
        ++otherCompared;
        if (own->second != other->second) {
          if (otherDiffer++ < 5u) {
            std::println(
              "probe {}: {:.1f} s: the view from its host {} differs at beat {} from what the other host {} holds",
              options.uid,
              elapsed,
              server.Text(),
              static_cast<unsigned long long>(own->first),
              otherHost.Text()
            );
          }
        }
        otherChecks.erase(other);
        own = ownChecks.erase(own);
      }
    }
    if (link.Reconnects() != reconnectsSeen) {
      reconnectsSeen = link.Reconnects();
      joined = false;
      // What went on the lost channel and isn't answered yet won't be: its answers are not waited for.
      const std::uint64_t atLoss = link.ReliableSendsAtLoss();
      while (!askedAt.empty() && askedAt.front() <= atLoss) {
        if (
          asked.front() != nullptr && std::strcmp(asked.front(), "scheduled order") == 0 && !scheduledWaiting.empty()
        ) {
          scheduledWaiting.pop_front();
          ++ordersLostWithChannel;
        }
        asked.pop_front();
        askedAt.pop_front();
      }
      std::println(
        "probe {}: {:.1f} s: {}; connecting again",
        options.uid,
        elapsed,
        link.LastReconnectForAddress() ? "the server answers but the link stays silent (address changed)"
                                       : "the link is lost"
      );
    }

    if (link.State() == CClientLink::EState::Refused) {
      std::println(
        "probe {}: {:.1f} s: refused, reason {}",
        options.uid,
        elapsed,
        link.Refusal() ? static_cast<int>(*link.Refusal()) : 0
      );
      refused = true;
      break;
    }
    if (link.State() == CClientLink::EState::Lost) {
      std::println("probe {}: {:.1f} s: the link is lost", options.uid, elapsed);
      break;
    }
    if (link.State() == CClientLink::EState::Connected && !joined) {
      joined = true;
      ++joins;
      if (speedLimitSent && joins > 1u) {
        // A host knows only what it was told on this link: the limit goes again, as a game says it to a new host.
        const std::vector<std::uint8_t> limit = scfa::remote::EncodeSpeedLimit(options.speedLimit);
        (void)link.SendReliable(limit.data(), limit.size());
        std::println("probe {}: {:.1f} s: speed limit {:+} sent again", options.uid, elapsed, options.speedLimit);
      }
      std::println("probe {}: {:.1f} s: connected", options.uid, elapsed);
      if (std::exchange(resumeOwed, false) && joins > 1u) {
        std::vector<std::uint8_t> resume;
        scfa::remote::net::ByteWriter writer(resume);
        writer.Byte(static_cast<std::uint8_t>(ESeatMessage::ResumeViews));
        writer.Varint(views.lastBeat);
        writer.Varint(heldTablesBeat);
        writer.Varint(heldLuaBeat);
        (void)link.SendReliable(resume.data(), resume.size());
        ++resumesAsked;
        std::println(
          "probe {}: {:.1f} s: asked the new host to go on after beat {} (tables {}, Lua {})",
          options.uid,
          elapsed,
          static_cast<unsigned long long>(views.lastBeat),
          static_cast<unsigned long long>(heldTablesBeat),
          static_cast<unsigned long long>(heldLuaBeat)
        );
      }
      if (!options.contentReport.empty() && joins == 1u) {
        scfa::remote::SContentReport report{0x1234u, 0x5678u};
        const bool fromRules = options.contentReport == "rules";
        if (fromRules && !rebuild.Content(report)) {
          std::println(
            "probe {}: {:.1f} s: no rules to report the content of (--rebuild <match.lua>)", options.uid, elapsed
          );
        } else {
          const std::vector<std::uint8_t> content = scfa::remote::EncodeContentReport(report);
          (void)link.SendReliable(content.data(), content.size());
          std::println(
            "probe {}: {:.1f} s: content reported ({}): blueprints {:016x}, mods {:016x}",
            options.uid,
            elapsed,
            fromRules ? "rules" : "made up",
            static_cast<unsigned long long>(report.blueprints),
            static_cast<unsigned long long>(report.mods)
          );
        }
      }
      if (!options.uiMods.empty() && joins == 1u) {
        std::vector<scfa::remote::SModEntry> mods;
        for (std::size_t start = 0; options.uiMods != "none" && start < options.uiMods.size();) {
          const std::size_t comma = std::min(options.uiMods.find(',', start), options.uiMods.size());
          mods.push_back(scfa::remote::SModEntry{true, options.uiMods.substr(start, comma - start), "1"});
          start = comma + 1;
        }
        const std::vector<std::uint8_t> report = scfa::remote::EncodeModReport(mods);
        (void)link.SendReliable(report.data(), report.size());
        std::println(
          "probe {}: {:.1f} s: mods reported: {} UI ({})", options.uid, elapsed, mods.size(), options.uiMods
        );
      }
      if (!options.noLoad && joins == 1u) {
        const auto kind = static_cast<std::uint8_t>(ESeatMessage::Loaded);
        (void)link.SendReliable(&kind, 1u);
      }
    }
    for (auto& [at, scenario] : options.lobbyMaps) {
      if (Due(at, elapsed)) {
        const std::vector<std::uint8_t> message = scfa::remote::net::EncodeMapPick(scenario);
        std::vector<std::uint8_t> frame;
        scfa::remote::net::ByteWriter writer(frame);
        writer.Byte(static_cast<std::uint8_t>(ESeatMessage::Lobby));
        writer.Varint(0u);
        writer.Bytes(message.data(), message.size());
        (void)link.SendReliable(frame.data(), frame.size());
        std::println("probe {}: {:.1f} s: lobby: picked the map {}", options.uid, elapsed, scenario);
      }
    }
    if (Due(options.lobbyLaunchAt, elapsed) && !options.lobbyLaunch.empty()) {
      static LuaPlus::LuaState sLaunchState(LuaPlus::LuaState::LIB_BASE);
      std::ifstream file(options.lobbyLaunch, std::ios::binary);
      std::stringstream text;
      text << file.rdbuf();
      LuaPlus::LuaObject config;
      if (file && moho::SCR_LuaDoString(text.str().c_str(), &sLaunchState)) {
        config = sLaunchState.GetGlobal("MatchConfig");
      }
      moho::CMessage request(moho::EMatchLobbyMsg::LOBMSG_DirectScriptData);
      bool encoded = false;
      if (config.IsTable()) {
        moho::CMessageStream stream(request, moho::CMessageStream::Access::kReadWrite);
        encoded = config.ToByteStream(stream);
      }
      if (!encoded) {
        std::println(
          "probe {}: {:.1f} s: lobby: no MatchConfig in {} to launch", options.uid, elapsed, options.lobbyLaunch
        );
      } else {
        const auto* const bytes = reinterpret_cast<const std::uint8_t*>(request.mBuff.start_) + 3;
        const std::size_t size = request.mBuff.Size() - 3u;
        const std::vector<std::uint8_t> message =
          scfa::remote::net::EncodeLaunchRequest(std::span<const std::uint8_t>(bytes, size));
        std::vector<std::uint8_t> frame;
        scfa::remote::net::ByteWriter writer(frame);
        writer.Byte(static_cast<std::uint8_t>(ESeatMessage::Lobby));
        writer.Varint(0u);
        writer.Bytes(message.data(), message.size());
        (void)link.SendReliable(frame.data(), frame.size());
        std::println(
          "probe {}: {:.1f} s: lobby: launch sent from {}, {} bytes", options.uid, elapsed, options.lobbyLaunch, size
        );
      }
    }
    if (Due(options.lobbyOptionsAt, elapsed) && options.lobbySayTo != 0) {
      // `{Type = 'GameOptions', Options = {key = value, ...}}`, as FAF lobby.lua's `SetGameOptions` broadcasts it.
      static LuaPlus::LuaState sOptionsState(LuaPlus::LuaState::LIB_BASE);
      LuaPlus::LuaObject data;
      data.AssignNewTable(&sOptionsState, 0, 2u);
      data.SetString("Type", "GameOptions");
      LuaPlus::LuaObject table;
      table.AssignNewTable(&sOptionsState, 0, 4u);
      const std::string& list = options.lobbyOptions;
      for (std::size_t start = 0; start < list.size();) {
        const std::size_t comma = std::min(list.find(',', start), list.size());
        const std::string pair = list.substr(start, comma - start);
        if (const std::size_t equals = pair.find('='); equals != std::string::npos) {
          table.SetString(pair.substr(0, equals).c_str(), pair.substr(equals + 1).c_str());
        }
        start = comma + 1;
      }
      data.SetObject("Options", table);
      moho::CMessage script(moho::EMatchLobbyMsg::LOBMSG_BroadcastScriptData);
      bool encoded = false;
      {
        moho::CMessageStream stream(script, moho::CMessageStream::Access::kReadWrite);
        encoded = data.ToByteStream(stream);
      }
      if (encoded) {
        std::vector<std::uint8_t> frame;
        scfa::remote::net::ByteWriter writer(frame);
        writer.Byte(static_cast<std::uint8_t>(ESeatMessage::Lobby));
        writer.Varint(static_cast<std::uint64_t>(options.lobbySayTo));
        writer.Bytes(reinterpret_cast<const std::uint8_t*>(script.mBuff.start_), script.mBuff.Size());
        (void)link.SendReliable(frame.data(), frame.size());
        std::println(
          "probe {}: {:.1f} s: lobby: game options to uid {}: {}",
          options.uid,
          elapsed,
          options.lobbySayTo,
          options.lobbyOptions
        );
      }
    }
    // Plan WP17.6: a player's own options, and a request to the host, as FAF lobby.lua sends them.
    const auto sendScript = [&](const moho::EMatchLobbyMsg kind, LuaPlus::LuaObject& data, const char* const what) {
      moho::CMessage script(kind);
      bool encoded = false;
      {
        moho::CMessageStream stream(script, moho::CMessageStream::Access::kReadWrite);
        encoded = data.ToByteStream(stream);
      }
      if (encoded) {
        std::vector<std::uint8_t> frame;
        scfa::remote::net::ByteWriter writer(frame);
        writer.Byte(static_cast<std::uint8_t>(ESeatMessage::Lobby));
        writer.Varint(static_cast<std::uint64_t>(options.lobbySayTo));
        writer.Bytes(reinterpret_cast<const std::uint8_t*>(script.mBuff.start_), script.mBuff.Size());
        (void)link.SendReliable(frame.data(), frame.size());
        std::println("probe {}: {:.1f} s: lobby: {} to uid {}", options.uid, elapsed, what, options.lobbySayTo);
      }
    };
    const auto sendPlayerOptions = [&](const std::string& list) {
      static LuaPlus::LuaState sPlayerState(LuaPlus::LuaState::LIB_BASE);
      LuaPlus::LuaObject data;
      data.AssignNewTable(&sPlayerState, 0, 3u);
      data.SetString("Type", "PlayerOptions");
      data.SetInteger("Slot", 1);
      LuaPlus::LuaObject table;
      table.AssignNewTable(&sPlayerState, 0, 4u);
      for (std::size_t start = 0; start < list.size();) {
        const std::size_t comma = std::min(list.find(',', start), list.size());
        const std::string pair = list.substr(start, comma - start);
        if (const std::size_t equals = pair.find('='); equals != std::string::npos) {
          const std::string key = pair.substr(0, equals);
          const std::string value = pair.substr(equals + 1);
          if (value == "true" || value == "false") {
            table.SetBoolean(key.c_str(), value == "true");
          } else {
            table.SetString(key.c_str(), value.c_str());
          }
        }
        start = comma + 1;
      }
      data.SetObject("Options", table);
      const std::string what = "player options " + list;
      sendScript(moho::EMatchLobbyMsg::LOBMSG_BroadcastScriptData, data, what.c_str());
    };
    if (Due(options.lobbyPlayerOptionsAt, elapsed) && options.lobbySayTo != 0) {
      sendPlayerOptions(options.lobbyPlayerOptions);
    }
    if (Due(options.lobbyPlayerOptionsThenAt, elapsed) && options.lobbySayTo != 0) {
      sendPlayerOptions(options.lobbyPlayerOptionsThen);
    }
    if (Due(options.lobbyAssignAt, elapsed) && options.lobbySayTo != 0 && options.lobbyAssignSlot > 0) {
      // Plan WP17.2: as the lobby's host, `HostUtils.TryAddPlayer`'s `SlotAssigned` for the participant told.
      static LuaPlus::LuaState sAssignState(LuaPlus::LuaState::LIB_BASE);
      LuaPlus::LuaObject data;
      data.AssignNewTable(&sAssignState, 0, 3u);
      data.SetString("Type", "SlotAssigned");
      data.SetInteger("Slot", options.lobbyAssignSlot);
      LuaPlus::LuaObject player;
      player.AssignNewTable(&sAssignState, 0, 2u);
      player.SetString("OwnerID", std::to_string(options.lobbySayTo).c_str());
      player.SetString("PlayerName", "assigned");
      data.SetObject("Options", player);
      const std::string what = "slot " + std::to_string(options.lobbyAssignSlot) + " assigned";
      sendScript(moho::EMatchLobbyMsg::LOBMSG_BroadcastScriptData, data, what.c_str());
    }
    if (Due(options.lobbyRequestAt, elapsed) && options.lobbySayTo != 0 && !options.lobbyRequest.empty()) {
      static LuaPlus::LuaState sRequestState(LuaPlus::LuaState::LIB_BASE);
      LuaPlus::LuaObject data;
      data.AssignNewTable(&sRequestState, 0, 2u);
      data.SetString("Type", options.lobbyRequest.c_str());
      data.SetInteger("RequestedSlot", 1);
      const std::string what = "request " + options.lobbyRequest;
      sendScript(moho::EMatchLobbyMsg::LOBMSG_DirectScriptData, data, what.c_str());
    }
    if (Due(options.lobbyEstablishedAt, elapsed) && options.lobbySayTo != 0) {
      // As `CMatchLobby::PushTask` (0x007C8BF0) broadcasts it: each peer's uid as int32, then -1. FAF's launch checks
      // every player's established connections (lobby.lua `EveryoneHasEstablishedConnections`).
      const std::int32_t uids[] = {static_cast<std::int32_t>(options.lobbySayTo), -1};
      const std::size_t size = 3u + sizeof(uids);
      std::vector<std::uint8_t> frame;
      scfa::remote::net::ByteWriter writer(frame);
      writer.Byte(static_cast<std::uint8_t>(ESeatMessage::Lobby));
      writer.Varint(static_cast<std::uint64_t>(options.lobbySayTo));
      writer.Byte(static_cast<std::uint8_t>(moho::EMatchLobbyMsg::LOBMSG_EstablishedPeers));
      writer.Byte(static_cast<std::uint8_t>(size));
      writer.Byte(static_cast<std::uint8_t>(size >> 8));
      writer.Bytes(reinterpret_cast<const std::uint8_t*>(uids), sizeof(uids));
      (void)link.SendReliable(frame.data(), frame.size());
      std::println(
        "probe {}: {:.1f} s: lobby: established connection to uid {} announced",
        options.uid,
        elapsed,
        options.lobbySayTo
      );
    }
    if (Due(options.lobbyEjectAt, elapsed) && options.lobbySayTo != 0) {
      // `CMatchLobby::KickPeer`: `LOBMSG_Rejected` with the reason, to the participant ejected.
      const std::string reason = "KickedByHost";
      const std::size_t size = 3u + reason.size() + 1u;
      std::vector<std::uint8_t> frame;
      scfa::remote::net::ByteWriter writer(frame);
      writer.Byte(static_cast<std::uint8_t>(ESeatMessage::Lobby));
      writer.Varint(static_cast<std::uint64_t>(options.lobbySayTo));
      writer.Byte(static_cast<std::uint8_t>(moho::EMatchLobbyMsg::LOBMSG_Rejected));
      writer.Byte(static_cast<std::uint8_t>(size));
      writer.Byte(static_cast<std::uint8_t>(size >> 8));
      writer.Bytes(reinterpret_cast<const std::uint8_t*>(reason.c_str()), reason.size() + 1u);
      (void)link.SendReliable(frame.data(), frame.size());
      std::println("probe {}: {:.1f} s: lobby: eject of uid {} sent", options.uid, elapsed, options.lobbySayTo);
    }
    if (Due(options.lobbySayAt, elapsed) && options.lobbySayTo != 0) {
      // A direct script message (`LOBMSG_DirectScriptData`, 107) through the relay; its bytes needn't be a Lua value
      // here.
      const std::string text = "hello from " + std::to_string(options.uid);
      std::vector<std::uint8_t> frame;
      scfa::remote::net::ByteWriter writer(frame);
      writer.Byte(static_cast<std::uint8_t>(ESeatMessage::Lobby));
      writer.Varint(static_cast<std::uint64_t>(options.lobbySayTo));
      const std::size_t size = 3u + text.size();
      writer.Byte(107u);
      writer.Byte(static_cast<std::uint8_t>(size));
      writer.Byte(static_cast<std::uint8_t>(size >> 8));
      writer.Bytes(reinterpret_cast<const std::uint8_t*>(text.data()), text.size());
      (void)link.SendReliable(frame.data(), frame.size());
      std::println("probe {}: {:.1f} s: lobby: script data to uid {}", options.uid, elapsed, options.lobbySayTo);
    }
    if (Due(options.focusArmyAt, elapsed)) {
      const std::vector<std::uint8_t> focus = scfa::remote::EncodeFocusArmy(options.focusArmy);
      (void)link.SendReliable(focus.data(), focus.size());
      std::println("probe {}: {:.1f} s: focus on army {} asked", options.uid, elapsed, options.focusArmy);
    }
    if (options.camerasEvery > 0.0 && elapsed >= nextCameraAt) {
      nextCameraAt = elapsed + options.camerasEvery;
      scfa::remote::SCameraReport camera;
      if (options.cameraHalfWidth > 0.0f) {
        // Plan WP8.2: a top-down camera over (x, z), half-width wide, as row vectors (clip = (x, y, z, 1) * M, as
        // GeomCamera3's): clip x from world x, clip y from world z, w 1, so a unit is on screen within the square.
        const float scale = 1.0f / options.cameraHalfWidth;
        camera.viewProjection[0] = scale;
        camera.viewProjection[9] = scale;
        camera.viewProjection[12] = -options.cameraX * scale;
        camera.viewProjection[13] = -options.cameraZ * scale;
        camera.viewProjection[15] = 1.0f;
      } else {
        camera.viewProjection[0] = static_cast<float>(elapsed);
      }
      const std::vector<std::uint8_t> cameras =
        scfa::remote::EncodeCameras(std::span<const scfa::remote::SCameraReport>(&camera, 1u));
      camerasSent += link.SendReliable(cameras.data(), cameras.size()) ? 1u : 0u;
    }
    if (Due(options.speedLimitAt, elapsed)) {
      // Plan WP10.7: as a server-mode game reports what it keeps up with.
      const std::vector<std::uint8_t> limit = scfa::remote::EncodeSpeedLimit(options.speedLimit);
      (void)link.SendReliable(limit.data(), limit.size());
      speedLimitSent = true;
      std::println("probe {}: {:.1f} s: speed limit {:+} sent", options.uid, elapsed, options.speedLimit);
    }
    if (options.chatAt >= 0.0 && !rosterSeen.chatted && elapsed >= options.chatAt && rosterSeen.connected > 1u) {
      rosterSeen.chatted = true;
      const std::vector<std::uint8_t> line = ChatLine("probe " + std::to_string(options.uid));
      for (const scfa::remote::wire::SRosterEntry& entry : lastRoster.entries) {
        if (entry.index == lastRoster.localIndex || !entry.connected) {
          continue;
        }
        const std::vector<std::uint8_t> chat = scfa::remote::EncodeChatMessage(entry.index, line);
        rosterSeen.chatSent += link.SendReliable(chat.data(), chat.size()) ? 1u : 0u;
      }
      std::println(
        "probe {}: {:.1f} s: chat sent to {} clients",
        options.uid,
        elapsed,
        static_cast<unsigned long long>(rosterSeen.chatSent)
      );
    }
    if (
      options.luaKeys && !luaKeysAfterPartition && options.path.partitionAt >= 0.0 &&
      elapsed >= options.path.partitionAt + options.path.partitionFor
    ) {
      luaKeysAfterPartition = true; // what comes after the return is listed afresh
      luaKeysSeen.clear();
    }
    while (link.TakeReliable(message)) {
      if (
        message.size() > 2u &&
        (message[0] == static_cast<std::uint8_t>(ESeatMessage::SessionTables) ||
         message[0] == static_cast<std::uint8_t>(ESeatMessage::LuaSync))
      ) {
        ByteReader reader(message.data() + 1, message.size() - 1u);
        const std::uint64_t beat = reader.Varint();
        std::uint64_t& held =
          message[0] == static_cast<std::uint8_t>(ESeatMessage::LuaSync) ? heldLuaBeat : heldTablesBeat;
        held = reader.Ok() ? std::max(held, beat) : held;
      }
      if (!message.empty() && message[0] == static_cast<std::uint8_t>(ESeatMessage::Lobby)) {
        TakeLobby(options.uid, elapsed, message, lobby);
        continue;
      }
      if (!message.empty() && message[0] == static_cast<std::uint8_t>(ESeatMessage::LuaSync) && options.luaKeys) {
        ByteReader reader(message.data() + 1, message.size() - 1u);
        const std::uint64_t beat = reader.Varint();
        const std::uint64_t size = reader.Varint();
        const std::uint8_t* const bytes = reader.Bytes(static_cast<std::size_t>(size));
        std::vector<std::uint8_t> table;
        std::vector<std::string> prints;
        scfa::server::SLuaBytesValue sync;
        if (reader.Ok()) {
          scfa::remote::wire::BitReader lane(std::span<const std::uint8_t>(bytes, static_cast<std::size_t>(size)));
          const bool decoded = scfa::remote::wire::DecodeLuaSyncLane(lane, table, prints) && !table.empty();
          if (!decoded && !table.empty()) {
            std::println(
              "probe {}: {:.1f} s: lua lane at beat {} not decoded",
              options.uid,
              elapsed,
              static_cast<unsigned long long>(beat)
            );
          }
          if (decoded && !scfa::server::ParseLuaBytes(table, sync)) {
            // A value the lobby's reader doesn't take (it reads lobby messages): name the keys a saved game's load
            // sends.
            std::string named;
            for (const std::string_view key :
                 {"FocusArmyChanged",
                  "UserUnitEnhancements",
                  "CampaignMode",
                  "EnhanceRestrict",
                  "MaxPingMarkers",
                  "AddTransmissions",
                  "Ping"}) {
              if (std::search(table.begin(), table.end(), key.begin(), key.end()) != table.end()) {
                named += (named.empty() ? "" : ", ") + std::string(key);
              }
            }
            std::println(
              "probe {}: {:.1f} s: lua table at beat {} ({} bytes) not read; it names: {}",
              options.uid,
              elapsed,
              static_cast<unsigned long long>(beat),
              table.size(),
              named.empty() ? "none of the resync keys" : named.c_str()
            );
          } else if (decoded) {
            std::string fresh;
            for (const scfa::server::SLuaBytesValue& key : sync.keys) {
              if (
                key.kind == scfa::server::SLuaBytesValue::EKind::String &&
                std::find(luaKeysSeen.begin(), luaKeysSeen.end(), key.text) == luaKeysSeen.end()
              ) {
                luaKeysSeen.push_back(key.text);
                fresh += (fresh.empty() ? "" : ", ") + key.text;
              }
            }
            if (!fresh.empty()) {
              std::println(
                "probe {}: {:.1f} s: lua keys first{} at beat {}: {}",
                options.uid,
                elapsed,
                luaKeysAfterPartition ? " after the partition" : "",
                static_cast<unsigned long long>(beat),
                fresh
              );
            }
          }
        }
        continue;
      }
      if (!message.empty() && message[0] == static_cast<std::uint8_t>(ESeatMessage::FocusArmy)) {
        if (const std::optional<int> granted = scfa::remote::DecodeFocusArmy(message); granted) {
          std::println("probe {}: {:.1f} s: focus granted on army {}", options.uid, elapsed, *granted);
        }
        continue;
      }
      if (!message.empty() && message[0] == static_cast<std::uint8_t>(ESeatMessage::CommandAnswer)) {
        ByteReader reader(message.data() + 1, message.size() - 1u);
        const std::uint64_t beat = reader.Varint();
        const std::uint8_t answer = reader.Byte();
        if (reader.Ok() && answer <= 2u) {
          ++answers[answer];
          const char* const what = asked.empty() ? nullptr : asked.front();
          if (!asked.empty()) {
            asked.pop_front();
            askedAt.pop_front();
          }
          if (what != nullptr && std::strcmp(what, "scheduled order") == 0) {
            if (!scheduledWaiting.empty()) {
              SScheduledOrder& order = scheduledOrders[scheduledWaiting.front()];
              scheduledWaiting.pop_front();
              order.answerBeat = beat;
              order.answeredAt = elapsed - playAt;
            }
          } else if (what != nullptr) {
            std::println(
              "probe {}: {:.1f} s: the {}: {}, beat {}",
              options.uid,
              elapsed,
              what,
              AnswerText(answer),
              static_cast<unsigned long long>(beat)
            );
            if (std::strcmp(what, "reorder") == 0 && predictLog != nullptr) {
              const bool applied = static_cast<ECommandAnswer>(answer) == ECommandAnswer::Applied;
              for (SPredictVariant& variant : variants) {
                variant.predictor->OnCommandAnswered(
                  applied ? std::optional<std::int32_t>(static_cast<std::int32_t>(beat)) : std::nullopt
                );
              }
              std::fprintf(
                predictLog, "A,%.3f,%llu,%u,,,,,,\n", elapsed, static_cast<unsigned long long>(beat), answer
              );
            }
            if (std::strcmp(what, "stop") == 0 && predictLog != nullptr) {
              const bool applied = static_cast<ECommandAnswer>(answer) == ECommandAnswer::Applied;
              for (SPredictVariant& variant : variants) {
                variant.predictor->OnCommandAnswered(
                  applied ? std::optional<std::int32_t>(static_cast<std::int32_t>(beat)) : std::nullopt
                );
              }
              std::fprintf(
                predictLog, "A,%.3f,%llu,%u,,,,,,\n", elapsed, static_cast<unsigned long long>(beat), answer
              );
            }
            if (std::strcmp(what, "order") == 0 && predictLog != nullptr) {
              const bool applied = static_cast<ECommandAnswer>(answer) == ECommandAnswer::Applied;
              for (SPredictVariant& variant : variants) {
                variant.predictor->OnCommandAnswered(
                  applied ? std::optional<std::int32_t>(static_cast<std::int32_t>(beat)) : std::nullopt
                );
              }
              if (applied) {
                predictLeads.push_back(static_cast<std::int32_t>(beat) - static_cast<std::int32_t>(watch.sentBeat));
                if (predictLeads.size() > 32u) {
                  predictLeads.pop_front();
                }
              }
              std::fprintf(
                predictLog, "A,%.3f,%llu,%u,,,,,,\n", elapsed, static_cast<unsigned long long>(beat), answer
              );
            }
            if (std::strcmp(what, "order") == 0) {
              orderAnswered = true;
              watch.answeredAt = elapsed;
              watch.answerBeat = beat;
              orderApplied = static_cast<ECommandAnswer>(answer) == ECommandAnswer::Applied;
            }
          }
        }
        continue;
      }
      if (message[0] == static_cast<std::uint8_t>(ESeatMessage::ViewCheck)) {
        // Plan WPR.30: what the server says this client holds, against what it decoded.
        ByteReader reader(message.data() + 1, message.size() - 1u);
        const std::uint64_t beat = reader.Varint();
        const std::uint8_t* const hashes = reader.Bytes(2u * sizeof(std::uint64_t));
        if (reader.Ok() && !views.noDecode && views.haveFrame) {
          std::uint64_t expected[2] = {};
          std::memcpy(expected, hashes, sizeof(expected));
          std::uint64_t held[2] = {};
          for (const auto& record : views.frame.entities) {
            held[0] += scfa::remote::wire::HashRecord(record);
          }
          for (const auto& record : views.teamFrame.entities) {
            held[1] += scfa::remote::wire::HashRecord(record);
          }
          ++views.checks;
          if (otherLink) {
            ownChecks[beat] = {held[0], held[1]};
          }
          if (held[0] != expected[0] || held[1] != expected[1]) {
            ++views.mismatches;
            if (!views.askedWhole) {
              views.askedWhole = true;
              const auto kind = static_cast<std::uint8_t>(ESeatMessage::ViewMismatch);
              (void)link.SendReliable(&kind, 1u);
              std::println(
                "probe {}: {:.1f} s: its frames don't match the server's check at beat {}; asked for them whole",
                options.uid,
                elapsed,
                static_cast<unsigned long long>(beat)
              );
            }
          } else if (views.askedWhole) {
            views.askedWhole = false;
            std::println(
              "probe {}: {:.1f} s: its frames match the server's check again at beat {}, {:.2f} s after the damage",
              options.uid,
              elapsed,
              static_cast<unsigned long long>(beat),
              views.damagedAt >= 0.0 ? elapsed - views.damagedAt : 0.0
            );
          }
        }
        continue;
      }
      if (message[0] == static_cast<std::uint8_t>(ESeatMessage::Roster)) {
        const std::optional<scfa::remote::wire::SRoster> roster = scfa::remote::DecodeRosterMessage(message);
        if (!roster) {
          ++rosterSeen.bad;
          continue;
        }
        ++rosterSeen.messages;
        rosterSeen.entries = roster->entries.size();
        rosterSeen.connected = 0;
        rosterSeen.localIndex = roster->localIndex;
        rosterSeen.localListed = false;
        for (const scfa::remote::wire::SRosterEntry& entry : roster->entries) {
          rosterSeen.connected += entry.connected ? 1u : 0u;
          rosterSeen.localListed =
            rosterSeen.localListed || (entry.index == roster->localIndex && entry.ownerId == options.uid);
        }
        if (rosterSeen.messages == 1u) {
          std::println(
            "probe {}: {:.1f} s: roster: {} clients, this one {}",
            options.uid,
            elapsed,
            roster->entries.size(),
            roster->localIndex
          );
        }
        lastRoster = *roster;
        continue;
      }
      if (message[0] == static_cast<std::uint8_t>(ESeatMessage::SaveVote)) {
        // Issue #577: the server's save vote; with --save-answer, this player answers once when asked.
        if (const auto vote = scfa::remote::DecodeSaveVoteState(message); vote) {
          std::println(
            "probe {}: {:.1f} s: save vote {} phase {}: {}{}{}",
            options.uid,
            elapsed,
            vote->id,
            static_cast<int>(vote->phase),
            vote->text,
            vote->file.empty() ? "" : " file ",
            vote->file
          );
          for (const scfa::remote::SSaveVoteVoter& voter : vote->voters) {
            if (
              voter.uid == options.uid && voter.answer == scfa::remote::ESaveVoteAnswer::Waiting &&
              vote->phase == scfa::remote::ESaveVotePhase::Voting && options.saveAnswer >= 0
            ) {
              const std::vector<std::uint8_t> answer = scfa::remote::EncodeSaveVoteAnswer(options.saveAnswer == 1);
              (void)link.SendReliable(answer.data(), answer.size());
              std::println(
                "probe {}: {:.1f} s: answered {}", options.uid, elapsed, options.saveAnswer == 1 ? "yes" : "no"
              );
            }
          }
        }
        continue;
      }
      if (message[0] == static_cast<std::uint8_t>(ESeatMessage::Chat)) {
        int sender = 0;
        std::span<const std::uint8_t> payload;
        if (!scfa::remote::DecodeChatMessage(message, sender, payload)) {
          ++rosterSeen.chatBad;
          continue;
        }
        ++rosterSeen.chatReceived;
        std::println("probe {}: {:.1f} s: chat from client {}, {} bytes", options.uid, elapsed, sender, payload.size());
        continue;
      }
      if (saved != nullptr) {
        const auto size = static_cast<std::uint32_t>(message.size());
        std::fwrite(&size, sizeof(size), 1, saved);
        std::fwrite(message.data(), 1, message.size(), saved);
        std::fflush(saved); // a probe is often stopped by a signal
      }
      views.readyNow = static_cast<double>(link.ReadyAtUs()) / 1e6;
      TakeView(views, message, elapsed);
      // A view takes a while to decode, and the link mustn't go quiet meanwhile.
      link.Pump(
        static_cast<std::uint64_t>(
          std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count() * 1e6
        )
      );
    }
    if (watch.active && views.haveFrame) {
      if (const auto* const record = FindEntity(views, watch.unit); record != nullptr) {
        const std::vector<std::int32_t>& commands = record->unit.detail->commands;
        if (
          !watch.queued &&
          std::find(commands.begin(), commands.end(), static_cast<std::int32_t>(watch.commandId)) != commands.end()
        ) {
          watch.queued = true;
          std::println(
            "probe {}: {:.1f} s: the order is on unit 0x{:08x}'s queue at beat {}",
            options.uid,
            elapsed,
            watch.unit,
            views.frame.beat
          );
          // Plan WPR.13: issue time to the first beat whose published commands hold the order (the beat the server's
          // answer names), and to the first view this player got of a beat that holds it.
          std::println(
            "probe {}: order latency: sent at view beat {}; the server ran it at beat {} ({} beats on), its answer "
            "after {:.0f} ms; first view holding it, beat {}, after {:.0f} ms",
            options.uid,
            watch.sentBeat,
            static_cast<unsigned long long>(watch.answerBeat),
            static_cast<long long>(watch.answerBeat) - static_cast<long long>(watch.sentBeat),
            watch.answeredAt < 0.0 ? -1.0 : (watch.answeredAt - watch.sentAt) * 1000.0,
            views.frame.beat,
            (elapsed - watch.sentAt) * 1000.0
          );
          if (watch.answeredAt >= 0.0) {
            orderBeatsOn.push_back(
              static_cast<double>(static_cast<long long>(watch.answerBeat) - static_cast<long long>(watch.sentBeat))
            );
            orderAnswerMs.push_back((watch.answeredAt - watch.sentAt) * 1000.0);
          }
          orderViewMs.push_back((elapsed - watch.sentAt) * 1000.0);
        }
        if (!watch.moved && !(record->position == watch.from)) {
          watch.moved = true;
          std::println(
            "probe {}: {:.1f} s: unit 0x{:08x} has moved at beat {}", options.uid, elapsed, watch.unit, views.frame.beat
          );
        }
      }
    }
    if (predictLog == nullptr) {
      views.pendingPaths.clear(); // nothing takes them
    }
    if (predictLog != nullptr && views.haveFrame && views.haveInfo) {
      const auto beat = static_cast<std::int32_t>(views.frame.beat);
      if (beat > predictNewest) {
        predictNewest = beat;
        rebuild.ForEachUnitOf(
          views.army,
          [&](
            const std::uint32_t id,
            const scfa::remote::client::SSynthTransform& at,
            const scfa::remote::client::SPredictMotion& motion
          ) {
          for (SPredictVariant& variant : variants) {
            variant.predictor->OnServerTransform(beat, id, at, motion);
          }
          if (id != 0u && (id == watch.unit || std::ranges::find(watch.group, id) != watch.group.end())) {
            std::fprintf(
              predictLog, "S,%.3f,%d,%.4f,%.4f,%d,%u,,,\n", elapsed, beat, at.px, at.pz, motion.leads ? 1 : 0, id
            );
          }
        }
        );
        for (const scfa::remote::wire::SPathLane& lane : views.pendingPaths) {
          for (SPredictVariant& variant : variants) {
            if (!variant.paths) {
              continue;
            }
            if (lane.whole) {
              variant.predictor->ForgetPaths();
            }
            for (const scfa::remote::wire::SUnitPath& path : lane.paths) {
              std::vector<std::array<float, 2>> corners;
              for (const scfa::remote::wire::SPathPoint& point : path.points) {
                corners.push_back(
                  {scfa::remote::wire::PathPointWorld(point[0]), scfa::remote::wire::PathPointWorld(point[1])}
                );
              }
              variant.predictor->OnServerPath(beat, path.id, corners);
            }
          }
        }
        views.pendingPaths.clear();
        for (SPredictVariant& variant : variants) {
          variant.predictor->EndServerBeat(beat, views.ticked);
        }
        if (!views.ticked) {
          std::fprintf(predictLog, "T,%.3f,%d,,,,,,,\n", elapsed, beat); // a beat without game time
        }
      }
      if (predictNewest >= 0 && elapsed >= predictTickAt) {
        // One display tick a beat; the display never passes the newest view (it waits), and jumps when far behind.
        predictTickAt = (predictTickAt < 0.0 ? elapsed : predictTickAt) + 0.1;
        const std::int32_t target = predictNewest - options.predictDepth;
        if (predictShown < 0 || target - predictShown > 4) {
          predictShown = target;
        } else if (predictShown < predictNewest) {
          ++predictShown;
        }
        const std::int32_t lead = options.predictDepth + predictLead();
        const std::vector<std::uint32_t> watched =
          watch.group.empty() && watch.unit != 0u ? std::vector<std::uint32_t>{watch.unit} : watch.group;
        for (SPredictVariant& variant : variants) {
          scfa::remote::client::COwnUnitPredictor& predictor = *variant.predictor;
          predictor.BeginDisplay(predictShown, lead, true);
          for (const std::uint32_t id : watched) {
            if (!predictor.Knows(id)) {
              continue;
            }
            scfa::remote::client::SSynthTransform last;
            scfa::remote::client::SSynthTransform shown;
            scfa::remote::client::SSynthTransform data;
            const bool led = predictor.Display(id, last, shown);
            if (predictor.RawAt(id, predictShown, data)) {
              // Issue #795: the facing shown and the data's, as yaw (radians from +z towards +x), so a slide (motion
              // the unit doesn't face) can be told from the places.
              const auto yawOf = [](const scfa::remote::client::SSynthTransform& t) {
                return std::atan2(2.0f * (t.qx * t.qz + t.qw * t.qy), 1.0f - 2.0f * (t.qx * t.qx + t.qy * t.qy));
              };
              std::fprintf(
                predictLog,
                "D,%.3f,%d,%d,%d,%.4f,%.4f,%.4f,%.4f,%d,%u,%s,%.4f,%.4f,%.3f\n",
                elapsed,
                predictShown,
                lead,
                predictNewest,
                led ? shown.px : data.px,
                led ? shown.pz : data.pz,
                data.px,
                data.pz,
                led ? 1 : 0,
                id,
                variant.name.c_str(),
                led ? yawOf(shown) : yawOf(data),
                yawOf(data),
                led ? predictor.ShownLeadOf(id) : 0.0f
              );
            }
          }
        }
      }
    }
    while (link.TakeUnreliable(message)) {
      if (!message.empty() && message[0] == static_cast<std::uint8_t>(ESeatMessage::Beat)) {
        ByteReader reader(message.data() + 1, message.size() - 1u);
        const std::uint64_t beat = reader.Varint();
        if (reader.Ok()) {
          ++beatMessages;
          lastBeat = beat;
        }
      }
    }

    if (Due(options.pauseAt, elapsed)) {
      SendCommand(link, kOpRequestPause);
      std::println(
        "probe {}: {:.1f} s: asked to pause, at beat {}",
        options.uid,
        elapsed,
        static_cast<unsigned long long>(lastBeat)
      );
      if (options.pauseEvery > 0.0) {
        options.resumeAt = elapsed + options.pauseEvery / 2.0;
        options.pauseAt = elapsed + options.pauseEvery;
      }
    }
    if (Due(options.resumeAt, elapsed)) {
      SendCommand(link, kOpResume);
      std::println(
        "probe {}: {:.1f} s: asked to resume, at beat {}",
        options.uid,
        elapsed,
        static_cast<unsigned long long>(lastBeat)
      );
    }
    if (views.haveFrame && views.haveInfo && Due(options.selfDestructAt, elapsed)) {
      // The units --spawn asked for (by blueprint, which needs --rebuild); without it every own unit but one.
      const scfa::remote::client::CSyncRebuilder* const rebuilder =
        views.rebuild != nullptr ? views.rebuild->Rebuilder() : nullptr;
      const scfa::remote::wire::SViewFrame* const shown =
        rebuilder != nullptr && rebuilder->Baseline() != nullptr ? rebuilder->Baseline() : &views.frame;
      const auto* const commander = OwnUnit(views);
      std::vector<std::uint32_t> units;
      for (const scfa::remote::wire::SEntityRecord& record : shown->entities) {
        if (
          !record.isUnit || (record.id >> 28u) != 0u ||
          static_cast<std::int32_t>((record.id >> 20u) & 0xFFu) != views.army
        ) {
          continue;
        }
        if (rebuilder != nullptr) {
          const std::string name = rebuilder->BlueprintName(record.blueprint);
          const std::string id = name.substr(name.find_last_of('/') + 1u);
          if (!id.empty() && options.spawn.find(id.substr(0, id.find('_'))) != std::string::npos) {
            units.push_back(record.id);
          }
        } else if (commander == nullptr || record.id != commander->id) {
          units.push_back(record.id);
        }
      }
      SendCommand(
        link, static_cast<std::uint8_t>(moho::ECmdStreamOp::CMDST_LuaSimCallback), SelfDestructPayload(units)
      );
      std::println("probe {}: {:.1f} s: asked FAF to self-destruct {} units", options.uid, elapsed, units.size());
    }
    if (views.haveFrame && !options.scalesAt.empty() && Due(options.scalesAt.front(), elapsed)) {
      options.scalesAt.erase(options.scalesAt.begin());
      // Each blueprint and mesh pair once, with how many entities show it and the scales they are drawn at.
      // The rebuilder's frame holds every entity; the newest decoded frame holds only the changed ones.
      const scfa::remote::client::CSyncRebuilder* const rebuilder =
        views.rebuild != nullptr ? views.rebuild->Rebuilder() : nullptr;
      const scfa::remote::wire::SViewFrame* const shown =
        rebuilder != nullptr && rebuilder->Baseline() != nullptr ? rebuilder->Baseline() : &views.frame;
      std::map<std::tuple<std::uint32_t, std::uint32_t, float, float, float>, std::uint32_t> seen;
      for (const scfa::remote::wire::SEntityRecord& record : shown->entities) {
        if (!record.isUnit || options.scalesUnits) {
          const auto& scale = record.appearance.scale;
          ++seen[{record.blueprint, record.appearance.mesh, scale[0], scale[1], scale[2]}];
        }
      }
      std::println(
        "probe {}: {:.1f} s: {} kinds of non-unit entity in view ({} entities)",
        options.uid,
        elapsed,
        seen.size(),
        shown->entities.size()
      );
      for (const auto& [key, count] : seen) {
        const auto& [blueprint, mesh, x, y, z] = key;
        std::println(
          "probe {}: scales: blueprint {} {} mesh {} {} scale ({:.4f}, {:.4f}, {:.4f}) x{}",
          options.uid,
          blueprint,
          rebuilder != nullptr ? rebuilder->BlueprintName(blueprint) : "",
          mesh,
          rebuilder != nullptr ? rebuilder->MeshName(mesh) : "",
          x,
          y,
          z,
          count
        );
      }
    }
    if (views.haveFrame && Due(options.damageAt, elapsed)) {
      // Plan WPR.31: a field that never changes, in the frame the next one decodes against, so the damage stays.
      if (
        scfa::remote::wire::SViewFrame* const kept = views.window.NewestFrame();
        kept != nullptr && !kept->entities.empty()
      ) {
        ++kept->entities[0].tickCreated;
        if (!views.frame.entities.empty()) {
          ++views.frame.entities[0].tickCreated;
        }
        views.damagedAt = elapsed;
        std::println(
          "probe {}: {:.1f} s: damaged entity 0x{:08x} of its own frame", options.uid, elapsed, kept->entities[0].id
        );
      }
    }
    if (
      views.haveFrame && views.haveInfo && !options.spawn.empty() && options.spawnAt >= 0.0 &&
      elapsed >= options.spawnAt
    ) {
      if (const auto* const commander = OwnUnit(views); commander != nullptr) {
        options.spawnAt = -1.0;
        const auto quantizer = scfa::remote::wire::SPositionQuantizer::ForMap(views.mapX, views.mapZ);
        float x = quantizer.x.Decode(commander->position[0]);
        float z = quantizer.z.Decode(commander->position[2]);
        if (options.spawnInTrees && rebuild.Rebuilder() != nullptr) {
          // Where the most reclaimable props stand within 5 units, up to 120 units from the commander: engineers there
          // have something in reach whichever way they are sent.
          std::vector<std::array<float, 2>> props;
          for (const auto& at : scfa::remote::client::ReclaimableHeld(*rebuild.Rebuilder(), rebuild.Map(), {}, -1)) {
            if (std::hypot(at.x - x, at.z - z) <= 120.0f) {
              props.push_back({at.x, at.z});
            }
          }
          std::size_t most = 0;
          std::array<float, 2> best{x, z};
          for (const std::array<float, 2>& at : props) {
            const auto beside = static_cast<std::size_t>(std::ranges::count_if(props, [&at](const auto& other) {
              return std::hypot(other[0] - at[0], other[1] - at[1]) <= 5.0f;
            }));
            if (beside > most) {
              most = beside;
              best = at;
            }
          }
          std::println(
            "probe {}: --spawn-in-trees: ({:.1f}, {:.1f}), {} of {} reclaimable props within 5 units",
            options.uid,
            best[0],
            best[1],
            most,
            props.size()
          );
          // Undoes the offset of the first row below.
          x = best[0] - (best[0] < views.mapX * 0.5f ? 8.0f : -8.0f);
          z = best[1] - (best[1] < views.mapZ * 0.5f ? 4.0f : -4.0f);
        }
        std::size_t start = 0;
        int row = 0;
        while (start < options.spawn.size()) {
          std::size_t end = options.spawn.find(',', start);
          end = end == std::string::npos ? options.spawn.size() : end;
          const std::string entry = options.spawn.substr(start, end - start);
          start = end + 1u;
          const std::size_t colon = entry.find(':');
          const std::string blueprint = entry.substr(0, colon);
          const int count = colon == std::string::npos ? 1 : std::max(1, std::atoi(entry.c_str() + colon + 1u));
          // "@<army>" after the count: that army's (an enemy to meet), not this seat's.
          const std::size_t of = entry.find('@');
          const std::int32_t owner = of == std::string::npos ? views.army : std::atoi(entry.c_str() + of + 1u);
          // In rows 6 units apart beside the commander, away from the map's nearer edge.
          const float spawnX = x + (x < views.mapX * 0.5f ? 8.0f : -8.0f);
          const float spawnZ = z + (z < views.mapZ * 0.5f ? 1.0f : -1.0f) * (4.0f + 6.0f * static_cast<float>(row++));
          SendCommand(
            link,
            static_cast<std::uint8_t>(moho::ECmdStreamOp::CMDST_LuaSimCallback),
            SpawnPayload(owner, blueprint, count, spawnX, spawnZ)
          );
          std::println(
            "probe {}: {:.1f} s: asked to spawn {} {} at ({:.1f}, {:.1f}); FAF refuses it unless cheats are on",
            options.uid,
            elapsed,
            count,
            blueprint,
            spawnX,
            spawnZ
          );
        }
      }
    }
    if (views.haveInfo && Due(options.breakAllianceAt, elapsed)) {
      SendCommand(
        link,
        static_cast<std::uint8_t>(moho::ECmdStreamOp::CMDST_LuaSimCallback),
        BreakAlliancePayload(views.army, options.breakWith)
      );
      std::println(
        "probe {}: {:.1f} s: broke the alliance of army {} with army {}, at beat {}",
        options.uid,
        elapsed,
        views.army,
        options.breakWith,
        static_cast<unsigned long long>(lastBeat)
      );
    }
    if (Due(options.forgeAt, elapsed)) {
      const std::vector<std::uint8_t> manyBeats = {0xA0, 0x86, 0x01, 0x00};
      SendCommand(link, kOpAdvance, manyBeats);
      SendCommand(link, kOpEndGame);
      std::println("probe {}: {:.1f} s: sent forged beats and a forged end of game", options.uid, elapsed);
    }
    // Issue #529: the scheduled orders that are due, each a short move of one of this player's units in turn, as the
    // lockstep players give theirs (src/headless/LiveLockstep.cpp).
    if (!schedule.empty() && views.haveFrame && views.haveInfo) {
      if (playAt < 0.0) {
        playAt = elapsed;
      }
      while (nextScheduled < schedule.size() && schedule[nextScheduled].at <= elapsed - playAt) {
        const SScheduled& due = schedule[nextScheduled++];
        for (int i = 0; i < due.count; ++i) {
          const scfa::remote::wire::SEntityRecord* unit = nullptr;
          const scfa::remote::wire::SEntityRecord* first = nullptr;
          for (const scfa::remote::wire::SEntityRecord& record : views.frame.entities) {
            if (
              !record.isUnit || (record.id >> 28u) != 0u ||
              static_cast<std::int32_t>((record.id >> 20u) & 0xFFu) != views.army
            ) {
              continue;
            }
            if (first == nullptr || record.id < first->id) {
              first = &record;
            }
            if (record.id > scheduledCursor && (unit == nullptr || record.id < unit->id)) {
              unit = &record;
            }
          }
          unit = unit != nullptr ? unit : first;
          if (unit == nullptr) {
            ++scheduledSkipped;
            continue;
          }
          scheduledCursor = unit->id;
          const auto quantizer = scfa::remote::wire::SPositionQuantizer::ForMap(views.mapX, views.mapZ);
          const float step = (scheduledOrders.size() % 2u) == 0u ? 8.0f : -8.0f;
          SendCommand(
            link,
            kOpIssueCommand,
            OrderPayload(
              unit->id,
              (views.source << 24u) | nextCommand++,
              moho::EUnitCommandType::UNITCOMMAND_Move,
              kGroundTarget,
              quantizer.x.Decode(unit->position[0]) + step,
              quantizer.z.Decode(unit->position[2])
            )
          );
          asked.push_back("scheduled order");
          askedAt.push_back(link.ReliableSends());
          scheduledWaiting.push_back(scheduledOrders.size());
          SScheduledOrder order;
          order.givenAt = elapsed - playAt;
          order.givenBeat = views.frame.beat;
          order.burst = due.count;
          scheduledOrders.push_back(order);
        }
      }
    }
    if (!options.reorders.empty() && watch.sentAt > 0.0 && !watch.group.empty() && views.haveFrame && views.haveInfo) {
      // Issue #795 (--reorders): the next re-order whose time after the first order has come.
      std::size_t start = 0;
      std::size_t index = 0;
      while (start < options.reorders.size()) {
        std::size_t end = options.reorders.find(',', start);
        end = end == std::string::npos ? options.reorders.size() : end;
        const std::string entry = options.reorders.substr(start, end - start);
        start = end + 1u;
        float after = 0.0f;
        float dx = 0.0f;
        float dz = 0.0f;
        if (index++ != reordersSent || std::sscanf(entry.c_str(), "%f:%f:%f", &after, &dx, &dz) != 3) {
          continue;
        }
        if (elapsed < watch.sentAt + after) {
          break;
        }
        const auto* const commander = FindEntity(views, watch.unit);
        if (commander == nullptr) {
          break;
        }
        const auto quantizer = scfa::remote::wire::SPositionQuantizer::ForMap(views.mapX, views.mapZ);
        const float x = quantizer.x.Decode(commander->position[0]) + dx;
        const float z = quantizer.z.Decode(commander->position[2]) + dz;
        SendCommand(
          link,
          kOpIssueCommand,
          OrderPayload(
            watch.group,
            (views.source << 24u) | nextCommand++,
            moho::EUnitCommandType::UNITCOMMAND_Move,
            kGroundTarget,
            x,
            z
          )
        );
        if (predictLog != nullptr) {
          scfa::remote::client::COwnUnitPredictor::SSentCommand move;
          move.move = true;
          move.ids = watch.group;
          move.x = x;
          move.z = z;
          move.expectedBeat = static_cast<std::int32_t>(views.frame.beat) + predictLead();
          for (SPredictVariant& variant : variants) {
            variant.predictor->OnCommandSent(move);
          }
          std::fprintf(predictLog, "O,%.3f,%u,%.4f,%.4f,,,,,\n", elapsed, views.frame.beat, x, z);
        }
        asked.push_back("reorder");
        askedAt.push_back(link.ReliableSends());
        ++reordersSent;
        std::println(
          "probe {}: {:.1f} s: re-ordered {} unit(s) to ({:.1f}, {:.1f}), at view beat {}",
          options.uid,
          elapsed,
          watch.group.size(),
          x,
          z,
          views.frame.beat
        );
        break;
      }
    }
    if (stopAt >= 0.0 && elapsed >= stopAt && watch.active && views.haveFrame) {
      stopAt = -1.0;
      SendCommand(
        link,
        kOpIssueCommand,
        OrderPayload(
          watch.group,
          (views.source << 24u) | nextCommand++,
          moho::EUnitCommandType::UNITCOMMAND_Stop,
          kNoTarget,
          0.0f,
          0.0f
        )
      );
      if (predictLog != nullptr) {
        scfa::remote::client::COwnUnitPredictor::SSentCommand stop;
        stop.stop = true;
        stop.ids = watch.group;
        stop.expectedBeat = static_cast<std::int32_t>(views.frame.beat) + predictLead();
        for (SPredictVariant& variant : variants) {
          variant.predictor->OnCommandSent(stop);
        }
        std::fprintf(predictLog, "X,%.3f,%u,,,,,,,\n", elapsed, views.frame.beat);
      }
      asked.push_back("stop");
      askedAt.push_back(link.ReliableSends());
      std::println(
        "probe {}: {:.1f} s: stopped {} unit(s), at view beat {}",
        options.uid,
        elapsed,
        watch.group.size(),
        views.frame.beat
      );
    }
    orderWanted = Due(options.orderAt, elapsed) || orderWanted;
    if (options.orderEvery > 0.0 && nextOrderAt >= 0.0 && elapsed >= nextOrderAt) {
      // The last order is done with: counted when its view came (above), else given up on.
      if (watch.active && !watch.queued) {
        ++ordersUnseen;
      }
      nextOrderAt = -1.0;
      orderWanted = true;
    }
    if (orderWanted && views.haveFrame && views.haveInfo) {
      if (const auto* const unit = OwnUnit(views); unit != nullptr) {
        orderWanted = false;
        const bool repeat = options.orderEvery > 0.0;
        watch = SOrderWatch{};
        watch.unit = unit->id;
        watch.group = {unit->id};
        if (options.orderGroup > 1 && rebuild.Rebuilder() == nullptr) {
          std::println("probe {}: --order-group needs --rebuild (the blueprints): ordering one unit", options.uid);
        }
        if (options.orderGroup > 1 && rebuild.Rebuilder() != nullptr) {
          // Issue #795: the player's other units that walk, sail or hover (not air, not structures), as a player's
          // box selection would take them, up to the count asked for.
          std::string picked;
          int unknown = 0;
          int immobile = 0;
          for (const scfa::remote::wire::SEntityRecord& record : views.frame.entities) {
            if (static_cast<int>(watch.group.size()) >= options.orderGroup) {
              break;
            }
            if (
              !record.isUnit || record.id == unit->id || (record.id >> 28u) != 0u ||
              static_cast<std::int32_t>((record.id >> 20u) & 0xFFu) != views.army
            ) {
              continue;
            }
            scfa::remote::client::CSyncRebuilder::SHeldView held;
            if (!rebuild.Rebuilder()->FindHeld(record.id, false, held) || !held.isUnit || held.blueprint == nullptr) {
              ++unknown;
              continue;
            }
            const auto* const blueprint = static_cast<const moho::RUnitBlueprint*>(held.blueprint);
            const moho::ERuleBPUnitMovementType motion = blueprint->Physics.MotionType;
            if (
              motion < moho::RULEUMT_Land || motion > moho::RULEUMT_AmphibiousFloating ||
              (motion == moho::RULEUMT_Air) != options.air
            ) {
              ++immobile;
              continue;
            }
            watch.group.push_back(record.id);
            picked += std::format(" 0x{:08x} {}", record.id, blueprint->mBlueprintId.c_str());
          }
          std::println(
            "probe {}: --order-group: {} unit(s): 0x{:08x} (the first) and{}; left out: {} structures or aircraft, {} "
            "not rebuilt",
            options.uid,
            watch.group.size(),
            unit->id,
            picked.empty() ? std::string{" no others"} : picked,
            immobile,
            unknown
          );
        }
        watch.commandId = (views.source << 24u) | nextCommand++;
        watch.from = unit->position;
        watch.active = true;
        watch.sentAt = elapsed;
        watch.sentBeat = views.frame.beat;
        // Repeated orders step 8 world units (--order-step) east and west of where the unit stands, in turn.
        const auto quantizer = scfa::remote::wire::SPositionQuantizer::ForMap(views.mapX, views.mapZ);
        const float stepX = (ordersSent % 2u) == 0u ? options.orderStep : -options.orderStep;
        float targetX = repeat ? quantizer.x.Decode(unit->position[0]) + stepX : views.mapX * 0.5f;
        float targetZ = repeat ? quantizer.z.Decode(unit->position[2]) : views.mapZ * 0.5f;
        if (options.orderDetour && !repeat && rebuild.Map() != nullptr && rebuild.Rebuilder() != nullptr) {
          // Issue #795: a point 10 to 30 units off whose route, as the client guesses it, leaves the straight line
          // the most at once (the first corner's way against the point's): the guessed route's test. Its own guesser:
          // the order's guess below is the one counted.
          scfa::remote::client::COwnRouteGuesser search;
          const float fromX = quantizer.x.Decode(unit->position[0]);
          const float fromZ = quantizer.z.Decode(unit->position[2]);
          float bestTurn = 0.0f;
          std::vector<std::array<float, 2>> corners;
          for (const float radius : {10.0f, 15.0f, 20.0f, 30.0f}) {
            for (int step = 0; step < 48; ++step) {
              const float angle = static_cast<float>(step) * (6.2831853f / 48.0f);
              const float toX = fromX + std::sin(angle) * radius;
              const float toZ = fromZ + std::cos(angle) * radius;
              const auto result = search.Guess(
                *rebuild.Map(), *rebuild.Rebuilder(), views.views, unit->id, fromX, fromZ, toX, toZ, corners
              );
              if (!result || *result != scfa::remote::client::ERouteResult::Found || corners.size() < 2u) {
                continue;
              }
              const float first = std::atan2(corners[0][0] - fromX, corners[0][1] - fromZ);
              float turn = std::abs(first - angle);
              turn = std::min(turn, 6.2831853f - turn);
              if (turn > bestTurn) {
                bestTurn = turn;
                targetX = toX;
                targetZ = toZ;
              }
            }
          }
          std::println(
            "probe {}: --order-detour: from ({:.1f}, {:.1f}) to ({:.1f}, {:.1f}), first corner {:.0f} degrees off the "
            "straight line",
            options.uid,
            fromX,
            fromZ,
            targetX,
            targetZ,
            bestTurn * 57.29578f
          );
        }
        // The order's kind (--order-kind): a move, a patrol or an attack on the ground point, told to the predictor
        // as the game client tells it (`CNetworkSimDriver::IssueCommand`).
        // --order-form: a group's move as the game sends it: with a formation (1), and as a formation move (2).
        const bool inFormation = options.orderForm > 0 && watch.group.size() > 1;
        const bool asFormation = inFormation && options.orderForm >= 2;
        moho::EUnitCommandType orderType =
          asFormation ? moho::EUnitCommandType::UNITCOMMAND_FormMove : moho::EUnitCommandType::UNITCOMMAND_Move;
        if (options.orderKind == "patrol") {
          orderType =
            asFormation ? moho::EUnitCommandType::UNITCOMMAND_FormPatrol : moho::EUnitCommandType::UNITCOMMAND_Patrol;
        } else if (options.orderKind == "attack-move") {
          orderType = asFormation ? moho::EUnitCommandType::UNITCOMMAND_FormAggressiveMove
                                  : moho::EUnitCommandType::UNITCOMMAND_AggressiveMove;
        } else if (options.orderKind == "attack") {
          orderType = moho::EUnitCommandType::UNITCOMMAND_Attack;
        }
        const float formHeading =
          std::atan2(targetX - quantizer.x.Decode(unit->position[0]), targetZ - quantizer.z.Decode(unit->position[2]));
        SendCommand(
          link,
          kOpIssueCommand,
          OrderPayload(
            watch.group, watch.commandId, orderType, kGroundTarget, targetX, targetZ, inFormation, formHeading
          )
        );
        if (predictLog != nullptr) {
          scfa::remote::client::COwnUnitPredictor::SSentCommand move;
          move.approach = scfa::remote::client::IsApproachOrder(orderType);
          move.move = !move.approach;
          move.guess = options.orderKind == "patrol";
          move.engages = options.orderKind == "attack-move";
          move.inFormation = asFormation && !move.approach;
          move.ids = watch.group;
          if (move.approach) {
            for (const std::uint32_t id : watch.group) {
              scfa::remote::client::CSyncRebuilder::SHeldView held;
              const bool found = rebuild.Rebuilder() != nullptr && rebuild.Rebuilder()->FindHeld(id, false, held);
              move.reach.push_back(
                scfa::remote::client::PredictReachOf(
                  found ? held.blueprint : nullptr, found && held.isUnit, orderType, 0.0f
                )
              );
            }
          }
          move.x = targetX;
          move.z = targetZ;
          if (options.predictFirst && rebuild.Rebuilder() != nullptr) {
            const std::span<const scfa::remote::wire::SArmyRecord> armies = rebuild.Armies();
            const auto began = std::chrono::steady_clock::now();
            scfa::remote::client::FillFirstTargets(
              *rebuild.Rebuilder(), rebuild.Map(), armies, views.army, orderType, move
            );
            const std::chrono::duration<double, std::micro> took = std::chrono::steady_clock::now() - began;
            const auto held =
              scfa::remote::client::ReclaimableHeld(*rebuild.Rebuilder(), rebuild.Map(), armies, views.army);
            std::println(
              "probe {}: first targets: {} of {} unit(s), {} reclaimable held, {:.0f} us",
              options.uid,
              std::ranges::count_if(
                move.first,
                [](const auto& first) {
              return first.has_value();
            }
              ),
              move.ids.size(),
              held.size(),
              took.count()
            );
            if (views.army >= 0 && static_cast<std::size_t>(views.army) < armies.size()) {
              const auto& own = armies[static_cast<std::size_t>(views.army)];
              std::println(
                "probe {}: stores: energy {:.0f} of {}, mass {:.0f} of {}",
                options.uid,
                own.economy[0],
                own.maxStorage[0],
                own.economy[1],
                own.maxStorage[1]
              );
            }
          }
          move.expectedBeat = static_cast<std::int32_t>(views.frame.beat) + predictLead();
          for (SPredictVariant& variant : variants) {
            variant.predictor->OnCommandSent(move);
          }
          std::fprintf(predictLog, "O,%.3f,%u,%.4f,%.4f,,,,,\n", elapsed, views.frame.beat, targetX, targetZ);
        }
        asked.push_back("order");
        askedAt.push_back(link.ReliableSends());
        ++ordersSent;
        if (repeat) {
          nextOrderAt = elapsed + options.orderEvery;
        }
        stopAt = options.stopAfter > 0.0 ? elapsed + options.stopAfter : -1.0;
        std::println(
          "probe {}: {:.1f} s: ordered unit 0x{:08x} to {}, command 0x{:08x}, at view beat {}",
          options.uid,
          elapsed,
          watch.unit,
          repeat ? "a spot beside it" : "the map's middle",
          watch.commandId,
          views.frame.beat
        );
      }
    }
    blipWanted = Due(options.attackBlipAt, elapsed) || blipWanted;
    if (blipWanted && views.haveFrame && views.haveInfo) {
      const auto* const unit = OwnUnit(views);
      const auto isBlip = [&views](const scfa::remote::wire::SEntityRecord& record) {
        // A blip of the player's own unit is theirs to leave out (remote/ViewPackets.h).
        return (record.id >> 28u) == 3u && static_cast<std::int32_t>((record.id >> 20u) & 0xFFu) != views.army;
      };
      const auto& blipFrame = views.teamFrame.entities.empty() ? views.frame : views.teamFrame;
      const auto blip = std::find_if(blipFrame.entities.begin(), blipFrame.entities.end(), isBlip);
      if (unit != nullptr && blip != blipFrame.entities.end()) {
        blipWanted = false;
        attackedBlip = blip->id;
        SendCommand(
          link,
          kOpIssueCommand,
          OrderPayload(
            unit->id,
            (views.source << 24u) | nextCommand++,
            moho::EUnitCommandType::UNITCOMMAND_Attack,
            attackedBlip,
            0.0f,
            0.0f
          )
        );
        asked.push_back("attack on a blip");
        askedAt.push_back(link.ReliableSends());
        std::println(
          "probe {}: {:.1f} s: ordered unit 0x{:08x} to attack blip 0x{:08x}, as this view numbers it, at view beat {}",
          options.uid,
          elapsed,
          unit->id,
          attackedBlip,
          views.frame.beat
        );
      }
    }
    forgedWanted = Due(options.forgeIdAt, elapsed) || forgedWanted;
    if (forgedWanted && views.haveFrame && views.haveInfo) {
      if (const auto* const unit = OwnUnit(views); unit != nullptr) {
        forgedWanted = false;
        SendCommand(
          link,
          kOpIssueCommand,
          OrderPayload(
            unit->id,
            (views.source << 24u) | nextCommand++,
            moho::EUnitCommandType::UNITCOMMAND_Attack,
            kForgedBlipId,
            0.0f,
            0.0f
          )
        );
        asked.push_back("attack on a blip it was never shown");
        askedAt.push_back(link.ReliableSends());
        std::println(
          "probe {}: {:.1f} s: ordered an attack on blip 0x{:08x}, which its view never had",
          options.uid,
          elapsed,
          kForgedBlipId
        );
      }
    }
    hiddenWanted = Due(options.attackHiddenAt, elapsed) || hiddenWanted;
    if (hiddenWanted && views.haveFrame && views.haveInfo) {
      if (const auto* const unit = OwnUnit(views); unit != nullptr) {
        hiddenWanted = false;
        watch.unit = unit->id;
        watch.commandId = (views.source << 24u) | nextCommand++;
        watch.from = unit->position;
        watch.active = true;
        SendCommand(
          link,
          kOpIssueCommand,
          OrderPayload(
            unit->id, watch.commandId, moho::EUnitCommandType::UNITCOMMAND_Attack, options.hiddenId, 0.0f, 0.0f
          )
        );
        asked.push_back("attack on a unit it can't see");
        askedAt.push_back(link.ReliableSends());
        std::println(
          "probe {}: {:.1f} s: ordered unit 0x{:08x} to attack unit 0x{:08x}, which its view {}, at view beat {}",
          options.uid,
          elapsed,
          unit->id,
          options.hiddenId,
          FindEntity(views, options.hiddenId) != nullptr ? "holds" : "doesn't hold",
          views.frame.beat
        );
      }
    }
    if (Due(options.fuzzAt, elapsed)) {
      fuzzLeft = options.fuzzCount;
      std::println("probe {}: {:.1f} s: sending {} commands of random bytes", options.uid, elapsed, options.fuzzCount);
    }
    for (int burst = 0; burst < 8 && fuzzLeft > 0; ++burst, --fuzzLeft) {
      std::vector<std::uint8_t> payload(fuzzRandom() % 400u);
      for (std::uint8_t& byte : payload) {
        byte = static_cast<std::uint8_t>(fuzzRandom());
      }
      asked.push_back(nullptr);
      askedAt.push_back(link.ReliableSends());
      SendCommand(link, static_cast<std::uint8_t>(kFuzzOps[fuzzRandom() % std::size(kFuzzOps)]), payload);
    }
    if (Due(options.floodAt, elapsed)) {
      flooding = true;
      std::println("probe {}: {:.1f} s: flooding the server with commands", options.uid, elapsed);
    }
    if (flooding) {
      for (int burst = 0; burst < 200; ++burst, ++floodSent) {
        SendCommand(link, kOpRequestPause);
      }
    }

    if (Due(options.vanishAt, elapsed)) {
      std::println(
        "probe {}: {:.1f} s: vanishing, at beat {}", options.uid, elapsed, static_cast<unsigned long long>(lastBeat)
      );
      vanished = true;
      joined = false;
      if (options.vanishFor > 0.0) {
        returnAt = elapsed + options.vanishFor;
      }
      continue;
    }
    if (Due(options.saveAskAt, elapsed)) {
      const std::vector<std::uint8_t> ask = scfa::remote::EncodeSaveVoteAsk();
      (void)link.SendReliable(ask.data(), ask.size());
      std::println("probe {}: {:.1f} s: asked for a save vote", options.uid, elapsed);
    }
    if (Due(options.endGameAt, elapsed)) {
      // The menu's End Game (`SessionEndGame`): the server sends the score history, then lets this seat go.
      const auto kind = static_cast<std::uint8_t>(ESeatMessage::EndingGame);
      (void)link.SendReliable(&kind, 1u);
      std::println("probe {}: {:.1f} s: ended the game", options.uid, elapsed);
    }
    if (Due(options.leaveAt, elapsed)) {
      const auto kind = static_cast<std::uint8_t>(ESeatMessage::Leaving);
      (void)link.SendReliable(&kind, 1u);
      link.Pump(nowUs);
      std::this_thread::sleep_for(std::chrono::milliseconds(200));
      link.Pump(nowUs + 200000u);
      std::println("probe {}: {:.1f} s: left", options.uid, elapsed);
      break;
    }

    link.Wait(5);
  }

  std::println(
    "probe {}: joined {} times, {} beat messages, last beat {}",
    options.uid,
    static_cast<unsigned long long>(joins),
    static_cast<unsigned long long>(beatMessages),
    static_cast<unsigned long long>(lastBeat)
  );
  if (options.hasFallback) {
    std::println("probe {}: host changes: {}, with {} at the end", options.uid, hostMoves, server.Text());
  }
  if (options.resumeViews) {
    std::println(
      "probe {}: asked a new host {} time(s) to go on from the views held",
      options.uid,
      static_cast<unsigned long long>(resumesAsked)
    );
  }
  if (options.watchOther) {
    std::println(
      "probe {}: the other host's checks: {} compared with the frames held, {} differ",
      options.uid,
      static_cast<unsigned long long>(otherCompared),
      static_cast<unsigned long long>(otherDiffer)
    );
  }
  {
    // Plan WP10.13: what came compressed (`--no-view-compression`: nothing was offered).
    const CClientLink::SCompressionStats compression = link.CompressionStats();
    std::println(
      "probe {}: compression: {}, {} messages came compressed, {} bytes from {} ({:.1f} %), {} failed, decoder {} KB",
      options.uid,
      options.noViewCompression ? "not offered" : "offered",
      static_cast<unsigned long long>(compression.messages),
      static_cast<unsigned long long>(compression.messageBytes),
      static_cast<unsigned long long>(compression.compressedBytes),
      compression.messageBytes == 0u
        ? 0.0
        : 100.0 * static_cast<double>(compression.compressedBytes) / static_cast<double>(compression.messageBytes),
      static_cast<unsigned long long>(compression.failures),
      static_cast<unsigned long long>(compression.decompressorBytes / 1024u)
    );
  }
  const double viewSeconds = views.lastAt - views.firstAt;
  std::println(
    "probe {}: path lanes: {} bytes ({:.2f} KB/s), {} with paths, {} paths, {} didn't decode",
    options.uid,
    static_cast<unsigned long long>(views.pathBytes),
    viewSeconds > 0.0 ? static_cast<double>(views.pathBytes) / 1024.0 / viewSeconds : 0.0,
    static_cast<unsigned long long>(views.pathLanes),
    static_cast<unsigned long long>(views.pathUnits),
    static_cast<unsigned long long>(views.pathFailed)
  );
  std::println(
    "probe {}: {} views, {} didn't decode, {} whole after the first, {} game infos, {} launch infos, {} session-table "
    "messages, {} checks ({} didn't match), last at beat {} with {} entities, {:.1f} KB/s (frames {:.1f}, poses "
    "{:.1f}), largest {} bytes",
    options.uid,
    static_cast<unsigned long long>(views.views),
    static_cast<unsigned long long>(views.failed),
    static_cast<unsigned long long>(views.whole),
    static_cast<unsigned long long>(views.gameInfos),
    static_cast<unsigned long long>(views.launchInfos),
    static_cast<unsigned long long>(views.tableMessages),
    static_cast<unsigned long long>(views.checks),
    static_cast<unsigned long long>(views.mismatches),
    static_cast<unsigned long long>(views.lastBeat),
    static_cast<unsigned long long>(views.lastEntities),
    viewSeconds > 0.0 ? static_cast<double>(views.bytes) / 1024.0 / viewSeconds : 0.0,
    viewSeconds > 0.0 ? static_cast<double>(views.frameBytes) / 1024.0 / viewSeconds : 0.0,
    viewSeconds > 0.0 ? static_cast<double>(views.poseBytes) / 1024.0 / viewSeconds : 0.0,
    static_cast<unsigned long long>(views.maxMessage)
  );
  {
    // Plan WP9.1 step 3: what the effects lanes carried. A beat is a tenth of a second of game time.
    const double perView = views.views != 0u ? 1.0 / static_cast<double>(views.views) : 0.0;
    using scfa::remote::client::EEffectSkip;
    const scfa::remote::client::SEffectApplyCounts& applied = views.effectApplier.Total();
    std::string kinds;
    for (std::size_t kind = 0; kind < static_cast<std::size_t>(moho::EEffectOp::Count); ++kind) {
      if (views.effectOpsByKind[kind] != 0u) {
        kinds += std::string(kinds.empty() ? "" : ", ") + moho::EffectOpName(static_cast<moho::EEffectOp>(kind)) + " " +
          std::to_string(views.effectOpsByKind[kind]);
      }
    }
    std::println(
      "probe {}: effects: {} ops in {} of {} views ({:.1f} a view), {} bytes ({:.1f} a view, the most {}), {:.2f} "
      "KB/s, {:.2f} KB/s at 10 beats a second, {} names taken, {} references to names not held, {} lanes didn't "
      "decode, {} later lanes skipped, {} ops on unknown effects, {} effects created again; {}\nprobe {}: effects "
      "applied: {} created, {} setters, {} lights, {} destroyed by script, {} dropped with their entity, {} at a whole "
      "view, {} aged out; skipped: {} creates or attaches on an entity not held, {} ops on an unknown effect, {} names "
      "not sent; {} held at the end",
      options.uid,
      static_cast<unsigned long long>(views.effectOpCount),
      static_cast<unsigned long long>(views.effectLanes),
      static_cast<unsigned long long>(views.views),
      static_cast<double>(views.effectOpCount) * perView,
      static_cast<unsigned long long>(views.effectBytes),
      static_cast<double>(views.effectBytes) * perView,
      static_cast<unsigned long long>(views.effectMaxLane),
      viewSeconds > 0.0 ? static_cast<double>(views.effectBytes) / 1024.0 / viewSeconds : 0.0,
      static_cast<double>(views.effectBytes) * perView * 10.0 / 1024.0,
      static_cast<unsigned long long>(views.effects.NamesTaken()),
      static_cast<unsigned long long>(views.effects.UnknownNames()),
      static_cast<unsigned long long>(views.effectFailed),
      static_cast<unsigned long long>(views.lanesSkipped),
      static_cast<unsigned long long>(applied.skipped[static_cast<std::size_t>(EEffectSkip::UnknownEffect)]),
      static_cast<unsigned long long>(applied.replaced),
      kinds.empty() ? "no ops" : kinds.c_str(),
      options.uid,
      static_cast<unsigned long long>(applied.created),
      static_cast<unsigned long long>(applied.setters),
      static_cast<unsigned long long>(applied.lights),
      static_cast<unsigned long long>(applied.destroyedByScript),
      static_cast<unsigned long long>(applied.droppedWithEntity),
      static_cast<unsigned long long>(applied.droppedWhole),
      static_cast<unsigned long long>(applied.agedOut),
      static_cast<unsigned long long>(applied.skipped[static_cast<std::size_t>(EEffectSkip::EntityNotHeld)]),
      static_cast<unsigned long long>(applied.skipped[static_cast<std::size_t>(EEffectSkip::UnknownEffect)]),
      static_cast<unsigned long long>(applied.skipped[static_cast<std::size_t>(EEffectSkip::UnknownName)]),
      views.effectApplier.Live()
    );
  }
  {
    // Plan WP5.14: what the command-records lanes carried, and what applying them did.
    const scfa::remote::wire::SCommandLaneCounts& commands = views.commands.Counts();
    const double perView = views.views != 0u ? 1.0 / static_cast<double>(views.views) : 0.0;
    std::println(
      "probe {}: commands: {} of {} views with the lane, {} bytes ({:.1f} a view, the most {}), {:.2f} KB/s at 10 "
      "beats a second; {} lanes with records, {} didn't decode, {} whole; {} descriptors, {} updates, {} removals, {} "
      "releases, {} forgotten at a whole lane; dropped: {} updates and {} removals of commands not sent; {} held at "
      "the end",
      options.uid,
      static_cast<unsigned long long>(views.commandLaneViews),
      static_cast<unsigned long long>(views.views),
      static_cast<unsigned long long>(commands.bytes),
      static_cast<double>(commands.bytes) * perView,
      static_cast<unsigned long long>(views.commandMaxLane),
      static_cast<double>(commands.bytes) * perView * 10.0 / 1024.0,
      static_cast<unsigned long long>(commands.lanes),
      static_cast<unsigned long long>(commands.failures),
      static_cast<unsigned long long>(commands.wholes),
      static_cast<unsigned long long>(commands.descriptors),
      static_cast<unsigned long long>(commands.updates),
      static_cast<unsigned long long>(commands.removals),
      static_cast<unsigned long long>(commands.releases),
      static_cast<unsigned long long>(commands.forgotten),
      static_cast<unsigned long long>(commands.droppedUpdates),
      static_cast<unsigned long long>(commands.droppedRemovals),
      views.commands.Held()
    );
  }
  std::println(
    "probe {}: answers: {} applied, {} refused, {} dropped{}",
    options.uid,
    static_cast<unsigned long long>(answers[0]),
    static_cast<unsigned long long>(answers[1]),
    static_cast<unsigned long long>(answers[2]),
    flooding ? (" (flooded)") : ""
  );
  std::println(
    "probe {}: roster: {} messages ({} bad), {} clients ({} connected), this one {} ({}); chat: {} sent, {} received, "
    "{} bad",
    options.uid,
    static_cast<unsigned long long>(rosterSeen.messages),
    static_cast<unsigned long long>(rosterSeen.bad),
    rosterSeen.entries,
    rosterSeen.connected,
    rosterSeen.localIndex,
    rosterSeen.localListed ? "listed with its uid" : "not listed",
    static_cast<unsigned long long>(rosterSeen.chatSent),
    static_cast<unsigned long long>(rosterSeen.chatReceived),
    static_cast<unsigned long long>(rosterSeen.chatBad)
  );
  if (!options.rebuild.empty()) {
    rebuild.Report(options.uid);
  }
  if (!options.lobbyName.empty()) {
    const auto list = [](const std::vector<std::int32_t>& uids) {
      std::string text;
      for (const std::int32_t uid : uids) {
        text += (text.empty() ? "" : " ") + std::to_string(uid);
      }
      return text.empty() ? std::string("none") : text;
    };
    std::println(
      "probe {}: lobby: {} messages, role {}, host {}, peers {}, script data from {}, left {}",
      options.uid,
      static_cast<unsigned long long>(lobby.messages),
      lobby.role,
      lobby.hostUid,
      list(lobby.peers),
      list(lobby.scriptFrom),
      list(lobby.deleted)
    );
  }
  if (options.camerasEvery > 0.0) {
    std::println("probe {}: {} camera updates sent", options.uid, static_cast<unsigned long long>(camerasSent));
  }
  if (!views.lateMs.empty()) {
    std::sort(views.lateMs.begin(), views.lateMs.end());
    const auto at = [&views](const double share) {
      return views.lateMs[std::min(
        views.lateMs.size() - 1u, static_cast<std::size_t>(static_cast<double>(views.lateMs.size()) * share)
      )];
    };
    std::println(
      "probe {}: views late by: median {:.0f} ms, 90% {:.0f} ms, 99% {:.0f} ms, worst {:.0f} ms",
      options.uid,
      at(0.5),
      at(0.9),
      at(0.99),
      views.lateMs.back()
    );
  }
  // Issue #529: per beat, when its view came and when the game client's display (its view buffer at the defaults)
  // started showing it; per scheduled order, the beat it ran in and when that beat's view came and was shown. Times
  // are seconds after the first view, as the schedule's.
  if ((!options.beatLogPath.empty() || !options.orderLogPath.empty()) && !views.arrivals.empty()) {
    const scfa::remote::client::SDisplayRun shownRun = scfa::remote::client::RunDisplayModel(
      views.arrivals, scfa::remote::client::EDisplayPolicy::Buffered, scfa::remote::client::SInterpConfig{}
    );
    const double zero = playAt >= 0.0 ? playAt : views.arrivals.front().localSeconds;
    std::map<std::int32_t, double> arrived;
    std::map<std::int32_t, double> stamped; // the server's clock in the view's frame (taken after the sim's beat)
    for (const scfa::remote::client::SViewArrival& arrival : views.arrivals) {
      arrived.try_emplace(arrival.beat, arrival.localSeconds - zero);
      stamped.try_emplace(arrival.beat, arrival.serverSeconds);
    }
    std::map<std::int32_t, double> shown;
    for (const scfa::remote::client::SBeatShown& beat : shownRun.shown) {
      shown.try_emplace(beat.beat, beat.seconds - zero);
    }
    if (!options.beatLogPath.empty()) {
      if (std::FILE* const file = std::fopen(options.beatLogPath.c_str(), "w"); file != nullptr) {
        // ready_s (issue #529): when the link had the view whole, before this program's own work on views queued it.
        // server_s: the server's clock when the sim had finished the beat (its own zero, not this program's).
        std::println(file, "beat,arrived_s,shown_s,ready_s,server_s");
        for (const auto& [beat, at] : arrived) {
          const auto it = shown.find(beat);
          const auto ready = views.readyByBeat.find(beat);
          std::println(
            file,
            "{},{:.4f},{:.4f},{:.4f},{:.3f}",
            beat,
            at,
            it != shown.end() ? it->second : -1.0,
            ready != views.readyByBeat.end() ? ready->second - zero : -1.0,
            stamped[beat]
          );
        }
        std::fclose(file);
      }
    }
    if (!options.orderLogPath.empty()) {
      if (std::FILE* const file = std::fopen(options.orderLogPath.c_str(), "w"); file != nullptr) {
        std::println(file, "seq,given_s,given_beat,ran_beat,answer_s,arrived_s,arrived_beat,shown_s,shown_beat,burst");
        std::size_t seq = 0;
        for (const SScheduledOrder& order : scheduledOrders) {
          double arrivedAt = -1.0;
          double shownAt = -1.0;
          std::int32_t arrivedBeat = -1;
          std::int32_t shownBeat = -1;
          if (order.answeredAt >= 0.0) {
            const auto ran = static_cast<std::int32_t>(order.answerBeat);
            if (const auto it = arrived.lower_bound(ran); it != arrived.end()) {
              arrivedBeat = it->first;
              arrivedAt = it->second;
            }
            if (const auto it = shown.lower_bound(ran); it != shown.end()) {
              shownBeat = it->first;
              shownAt = it->second;
            }
          }
          std::println(
            file,
            "{},{:.4f},{},{},{:.4f},{:.4f},{},{:.4f},{},{}",
            seq++,
            order.givenAt,
            order.givenBeat,
            order.answeredAt >= 0.0 ? static_cast<long long>(order.answerBeat) : -1LL,
            order.answeredAt,
            arrivedAt,
            arrivedBeat,
            shownAt,
            shownBeat,
            order.burst
          );
        }
        std::fclose(file);
      }
    }
    std::println(
      "probe {}: scheduled orders: {} given, {} answered, {} due with no unit",
      options.uid,
      scheduledOrders.size(),
      scheduledOrders.size() - scheduledWaiting.size() - ordersLostWithChannel,
      scheduledSkipped
    );
  }
  if (!options.displayModel.empty() && !views.arrivals.empty()) {
    // Plan WP10.9, WPR.14: the game client's display played over the arrivals measured here, before the view buffer
    // and with it; and how far off a made-up beat would have shown the moving entities.
    if (FILE* const file = std::fopen(options.displayModel.c_str(), "w"); file != nullptr) {
      std::println(file, "# beat server_seconds local_seconds");
      for (const scfa::remote::client::SViewArrival& arrival : views.arrivals) {
        std::println(file, "{} {:.4f} {:.4f}", arrival.beat, arrival.serverSeconds, arrival.localSeconds);
      }
      std::fclose(file);
    }
    using scfa::remote::client::EDisplayPolicy;
    using scfa::remote::client::SInterpConfig;
    const auto show = [&](const char* label, const EDisplayPolicy policy, const SInterpConfig& config) {
      const scfa::remote::client::SDisplayRun run =
        scfa::remote::client::RunDisplayModel(views.arrivals, policy, config);
      std::println("probe {}: {}", options.uid, scfa::remote::client::DescribeDisplayRun(label, run));
    };
    SInterpConfig off;
    off.enabled = false;
    SInterpConfig fixedOne;
    fixedOne.adaptive = false;
    fixedOne.synthBeats = 0;
    SInterpConfig adaptiveOnly;
    adaptiveOnly.synthBeats = 0;
    show("display, buffer off", EDisplayPolicy::Buffered, off);
    show("display, as before the buffer", EDisplayPolicy::Master, SInterpConfig{});
    show("display, fixed 1 beat, none made up", EDisplayPolicy::Buffered, fixedOne);
    show("display, adaptive, none made up", EDisplayPolicy::Buffered, adaptiveOnly);
    show("display, adaptive (default)", EDisplayPolicy::Buffered, SInterpConfig{});
    for (std::size_t ahead = 0; ahead < views.synthError.size(); ++ahead) {
      std::vector<float>& errors = views.synthError[ahead];
      if (errors.empty()) {
        continue;
      }
      std::sort(errors.begin(), errors.end());
      const auto at = [&errors](const double share) {
        return errors[std::min(
          errors.size() - 1u, static_cast<std::size_t>(static_cast<double>(errors.size()) * share)
        )];
      };
      std::println(
        "probe {}: synthesis {} beat{} past the last view: moving entities off by median {:.3f}, 95% {:.3f}, 99% "
        "{:.3f}, worst {:.3f} world units ({} entity-beats)",
        options.uid,
        ahead + 1u,
        ahead == 0u ? "" : "s",
        at(0.5),
        at(0.95),
        at(0.99),
        errors.back(),
        errors.size()
      );
    }
  }
  if (options.path.Any()) {
    std::println(
      "probe {}: network: loss {:.1f}%, latency {:.0f} ms, jitter {:.0f} ms: {} of {} datagrams lost",
      options.uid,
      options.path.lossPercent,
      options.path.latencyMs,
      options.path.jitterMs,
      static_cast<unsigned long long>(path.Lost()),
      static_cast<unsigned long long>(path.Seen())
    );
  }
  if (predictLog != nullptr) {
    for (const SPredictVariant& variant : variants) {
      const scfa::remote::client::SPredictStats& stats = variant.predictor->Stats();
      std::println(
        "probe {}{}{}: predict: {} moves and {} stops of {} commands, {} answers ({} refused, {} unpaired), {} places "
        "shown ({} ahead, {} past the newest view, {} held while the game stood: {} views without game time), {} "
        "corrections (mean {:.3f}, most {:.3f}), {} snapped, lead {} beats",
        options.uid,
        variant.name.empty() ? "" : " variant ",
        variant.name,
        static_cast<unsigned long long>(stats.moveCommands),
        static_cast<unsigned long long>(stats.stopCommands),
        static_cast<unsigned long long>(stats.commands),
        static_cast<unsigned long long>(stats.answered),
        static_cast<unsigned long long>(stats.refused),
        static_cast<unsigned long long>(stats.answerOrderLost),
        static_cast<unsigned long long>(stats.displayed),
        static_cast<unsigned long long>(stats.ledDisplayed),
        static_cast<unsigned long long>(stats.predictedDisplayed),
        static_cast<unsigned long long>(stats.heldUnticked),
        static_cast<unsigned long long>(views.untickedViews),
        static_cast<unsigned long long>(stats.corrections),
        stats.corrections != 0u ? stats.correctionSum / static_cast<double>(stats.corrections) : 0.0,
        stats.correctionMost,
        static_cast<unsigned long long>(stats.snaps),
        options.predictDepth + predictLead()
      );
    }
    for (const SPredictVariant& variant : variants) {
      const scfa::remote::client::COwnRouteGuesser& guesser = *variant.guesser;
      std::println(
        "probe {}{}{}: routes guessed: {} straight, {} round something, {} to the nearest reachable, {} boxed in, {} "
        "cut short ({:.1f} ms); routes from the server: {}",
        options.uid,
        variant.name.empty() ? "" : " variant ",
        variant.name,
        static_cast<unsigned long long>(guesser.Counts()[0]),
        static_cast<unsigned long long>(guesser.Counts()[1]),
        static_cast<unsigned long long>(guesser.Counts()[2]),
        static_cast<unsigned long long>(guesser.Counts()[3]),
        static_cast<unsigned long long>(guesser.Counts()[4]),
        guesser.Milliseconds(),
        static_cast<unsigned long long>(variant.predictor->Stats().paths)
      );
    }
    std::fclose(predictLog);
  }
  if (options.orderEvery > 0.0) {
    const auto describe = [](std::vector<double>& values) {
      if (values.empty()) {
        return std::string("none");
      }
      std::sort(values.begin(), values.end());
      const auto at = [&values](const double share) {
        return values[std::min(
          values.size() - 1u, static_cast<std::size_t>(static_cast<double>(values.size()) * share)
        )];
      };
      char text[160];
      std::snprintf(
        text, sizeof(text), "median %.0f, 90%% %.0f, 99%% %.0f, worst %.0f", at(0.5), at(0.9), at(0.99), values.back()
      );
      return std::string(text);
    };
    std::println(
      "probe {}: orders: {} sent, {} seen in a view, {} not seen before the next; beats on: {}; answer ms: {}; first "
      "view ms: {}",
      options.uid,
      static_cast<unsigned long long>(ordersSent),
      orderViewMs.size(),
      static_cast<unsigned long long>(ordersUnseen),
      describe(orderBeatsOn),
      describe(orderAnswerMs),
      describe(orderViewMs)
    );
  }
  if (refused) {
    return 1;
  }
  const bool orderDone =
    !ordered || (options.orderEvery > 0.0 ? !orderViewMs.empty() : orderAnswered && orderApplied && watch.queued);
  return joins > 0u && beatMessages > 0u && views.failed == 0u && orderDone ? 0 : 2;
}
