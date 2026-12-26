// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
#include "moho/app/SimulateStart.h"

// Added in our engine implementation: see SimulateStart.h.

#if SCFA_SERVER_MODE

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <filesystem>
#include <fstream>
#include <memory>
#include <set>
#include <span>
#include <system_error>
#include <thread>

#include "moho/app/ServerRoomUi.h"
#include "moho/app/WinApp.h"
#include "moho/client/Localization.h"
#include "moho/core/ThreadPlacement.h"
#include "moho/misc/SessionStartup.h"
#include "moho/misc/StartupHelpers.h"
#include "moho/net/CMessage.h"
#include "moho/net/CMessageStream.h"
#include "moho/net/CarryPlan.h"
#include "moho/net/IMessageReceiver.h"
#include "moho/net/INetConnection.h"
#include "moho/net/INetConnector.h"
#include "moho/net/MatchLobbyMsg.h"
#include "moho/net/NetConVars.h"
#include "online/SimulatingProgram.h"
#include "platform/EnvNames.h"
#include "platform/PlatformDefines.h"
#include "platform/Process.h"
#include "remote/client/ServerConnect.h"
#include "remote/net/CarryTunnel.h"
#include "scfa/core/containers/String.h"
#include "scfa/core/utils/Logging.h"
#include "update/Utf8Path.h"

namespace scfa
{
  void Logf(const char* fmt, ...);
} // namespace scfa

namespace
{
  // The game's entry sets it before main (headless/GameEntry.cpp), so it is constant-initialised.
  constinit bool sOwnExeSimulates = false;
} // namespace

void moho::SIMULATE_SetOwnExeSimulates(
  const bool simulates
) noexcept
{
  sOwnExeSimulates = simulates;
}

namespace
{
  using Clock = std::chrono::steady_clock;

#if SCFA_PLATFORM_WINDOWS
  constexpr const char* kProgramFile = sizeof(void*) == 8 ? "headless_live_x64.exe" : "headless_live.exe";
#else
  constexpr const char* kProgramFile = "headless_live"; // headless built with its live player (SCFA_HEADLESS_LIVE)
#endif

  // A simulating program loads the game's data before it serves, and the other simulating programs' links come up
  // within their own limit after that; a carried PC's host is no sooner there than its own program would be.
  constexpr double kJoinSeconds = 300.0;
  constexpr double kRetrySeconds = 1.0;
  constexpr auto kSignalScan = std::chrono::milliseconds(100);
  // Issue #720, a game over the lobby's links: what a link may send a second (views are more than a lockstep game's
  // orders), how much it may hold unsent before the tunnel drops instead of queueing, and how often it says its counts.
  constexpr std::int32_t kTunnelSendRate = 4 * 1024 * 1024;
  constexpr std::size_t kTunnelBacklog = 512u * 1024u;
  constexpr auto kTunnelSays = std::chrono::seconds(60);

  [[nodiscard]] bool ReadArg(
    const char* const option,
    std::string& value
  )
  {
    fa::vector<fa::string> args;
    if (!moho::CFG_GetArgOption(option, 1, &args) || args.empty()) {
      return false;
    }
    value = args[0].c_str();
    return true;
  }

  /**
   * The simulating programs' link offers between this PC and the other simulating PCs, over the links the lobby had to
   * them. A program leaves each offer as a file `sig-<from>-<to>-<n>.json` in its signal folder and reads the ones
   * addressed to it there; this carries the files across.
   */
  class CSignalRelay final : public moho::IMessageReceiver
  {
  public:
    CSignalRelay(
      moho::INetConnector* const connector,
      std::vector<std::pair<std::int32_t, moho::INetConnection*>> links,
      const std::int32_t uid,
      std::filesystem::path folder
    )
      : mConnector(connector)
      , mLinks(std::move(links))
      , mUid(uid)
      , mFolder(std::move(folder))
    {
      const auto type = static_cast<unsigned>(moho::EMatchLobbyMsg::LOBMSG_PeerFeatures);
      for (const auto& [peer, link] : mLinks) {
        link->PushReceiver(type, type + 1u, this);
      }
    }

    ~CSignalRelay()
    {
      mStop.store(true);
      if (mThread.joinable()) {
        mThread.join();
      }
      SayTunnel();
      for (const auto& [peer, link] : mLinks) {
        link->ScheduleDestroy();
      }
      RemoveAllLinkages();
      if (mConnector != nullptr) {
        mConnector->Push();
        mConnector->Destroy();
      }
    }

    /**
     * Issue #720: from here on the links are read and written on a thread of this relay's own, every millisecond or
     * so. A datagram of the game would otherwise wait for a frame on each PC, and the beats would come unevenly.
     */
    void RunOnOwnThread()
    {
      mThread = std::thread([this] {
        moho::PlaceNetworkThread(); // it hands on the beats of every PC of the game
        while (!mStop.load()) {
          PumpNow();
          std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
      });
    }

    /** Once a frame; does nothing when the relay runs on its own thread. */
    void Pump()
    {
      if (!mThread.joinable()) {
        PumpNow();
      }
    }

    void PumpNow()
    {
      if (mConnector == nullptr) {
        return;
      }
      mConnector->Pull();
      const auto now = Clock::now();
      if (now - mScannedAt >= kSignalScan) {
        mScannedAt = now;
        SendNew();
      }
      if (mTunnel) {
        mTunnel->Pump();
        if (now - mTunnelSaidAt >= kTunnelSays) {
          mTunnelSaidAt = now;
          SayTunnel();
        }
      }
      mConnector->Push();
    }

    /** Issue #720: from here on this PC's part of the game's datagrams travels over the lobby's links. */
    [[nodiscard]] scfa::remote::net::CCarryTunnel& OpenTunnel(
      const scfa::remote::net::IpAddress& local
    )
    {
      using scfa::remote::net::ECarryTunnelChannel;
      mTunnel = std::make_unique<scfa::remote::net::CCarryTunnel>(
        local,
        [this](
          const std::int32_t toUid, const ECarryTunnelChannel channel, const std::span<const std::uint8_t> datagram
        ) {
        const auto link = std::ranges::find(mLinks, toUid, &std::pair<std::int32_t, moho::INetConnection*>::first);
        // A link that can't keep up loses datagrams here, as a path would; what is sent has its own resends.
        if (link == mLinks.end() || link->second->UnsentBytes() > kTunnelBacklog) {
          ++mTunnelHeldBack;
          return;
        }
        moho::CMessage message(moho::EMatchLobbyMsg::LOBMSG_PeerFeatures);
        {
          moho::CMessageStream stream(message);
          stream.Write(moho::kLobbyCarryDatagram);
          stream.Write(static_cast<std::uint8_t>(channel));
          stream.Write(reinterpret_cast<const char*>(datagram.data()), datagram.size());
        }
        link->second->Write(message);
      }
      );
      mTunnelSaidAt = Clock::now();
      return *mTunnel;
    }

    void SayTunnel() const
    {
      if (!mTunnel) {
        return;
      }
      const scfa::remote::net::CCarryTunnel::SStats& stats = mTunnel->Stats();
      scfa::Logf(
        "SIMULATE: over the lobby's links so far: %llu datagrams sent, %llu taken, %llu dropped here, %llu held back "
        "by a "
        "full link.",
        static_cast<unsigned long long>(stats.sent - mTunnelHeldBack),
        static_cast<unsigned long long>(stats.taken),
        static_cast<unsigned long long>(stats.dropped),
        static_cast<unsigned long long>(mTunnelHeldBack)
      );
    }

    void ReceiveMessage(
      moho::CMessage* const message,
      moho::CMessageDispatcher* const dispatcher
    ) override
    {
      const auto size = static_cast<std::size_t>(message->GetMessageSize());
      const char* const payload = message->mBuff.start_ + 3;
      const std::uint8_t kind = size == 0u ? std::uint8_t{0} : static_cast<std::uint8_t>(payload[0]);
      if (kind != moho::kLobbyCarrySignal && kind != moho::kLobbyCarryDatagram) {
        return;
      }
      std::int32_t from = 0;
      for (const auto& [peer, link] : mLinks) {
        if (static_cast<moho::CMessageDispatcher*>(link) == dispatcher) {
          from = peer;
        }
      }
      if (kind == moho::kLobbyCarryDatagram) {
        if (mTunnel && from != 0 && size > 2u) {
          mTunnel->Take(
            from,
            static_cast<scfa::remote::net::ECarryTunnelChannel>(payload[1]),
            std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(payload) + 2, size - 2u)
          );
        }
        return;
      }
      Take(from, payload + 1, size - 1u);
    }

    /** One link offer of player `from`'s program, as its number and its text: left for this PC's program. */
    void Take(
      const std::int32_t from,
      const char* const payload,
      const std::size_t size
    )
    {
      constexpr std::size_t kHead = sizeof(std::int32_t);
      if (size < kHead) {
        return;
      }
      std::int32_t number = 0;
      std::memcpy(&number, payload, sizeof(number));
      if (from == 0 || number < 0 || mFolder.empty()) {
        return;
      }
      const std::string name =
        "sig-" + std::to_string(from) + "-" + std::to_string(mUid) + "-" + std::to_string(number);
      {
        std::ofstream file(mFolder / (name + ".tmp"), std::ios::binary | std::ios::trunc);
        file.write(payload + kHead, static_cast<std::streamsize>(size - kHead));
      }
      std::error_code ignored;
      std::filesystem::rename(mFolder / (name + ".tmp"), mFolder / (name + ".json"), ignored);
      mSeen.insert(name + ".json");
      scfa::Logf("SIMULATE: link offer %d from player %d taken (%u bytes).", number, from, unsigned(size - kHead));
    }

  private:
    void SendNew()
    {
      if (mFolder.empty()) {
        return; // a carried PC has no program, so no link offers
      }
      const std::string prefix = "sig-" + std::to_string(mUid) + "-";
      struct SFresh
      {
        std::int32_t to = 0;
        std::int32_t number = 0;
        std::filesystem::path path;
      };
      std::vector<SFresh> fresh;
      std::error_code error;
      for (const auto& entry : std::filesystem::directory_iterator(mFolder, error)) {
        const std::string name = entry.path().filename().string();
        if (!name.starts_with(prefix) || !name.ends_with(".json") || !mSeen.insert(name).second) {
          continue;
        }
        // sig-<from>-<to>-<n>.json
        const std::size_t toEnd = name.find('-', prefix.size());
        if (toEnd == std::string::npos) {
          continue;
        }
        fresh.push_back({std::atoi(name.c_str() + prefix.size()), std::atoi(name.c_str() + toEnd + 1), entry.path()});
      }
      std::ranges::sort(fresh, [](const SFresh& a, const SFresh& b) {
        return a.to != b.to ? a.to < b.to : a.number < b.number;
      });
      for (const SFresh& one : fresh) {
        const auto link = std::ranges::find(mLinks, one.to, &std::pair<std::int32_t, moho::INetConnection*>::first);
        if (link == mLinks.end()) {
          scfa::Warnf("SIMULATE: no link to player %d for a link offer of this PC's simulating program.", one.to);
          continue;
        }
        std::ifstream file(one.path, std::ios::binary);
        const std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
        moho::CMessage message(moho::EMatchLobbyMsg::LOBMSG_PeerFeatures);
        {
          moho::CMessageStream stream(message);
          stream.Write(moho::kLobbyCarrySignal);
          stream.Write(one.number);
          stream.Write(text.data(), text.size());
        }
        link->second->Write(message);
        scfa::Logf("SIMULATE: link offer %d sent to player %d (%u bytes).", one.number, one.to, unsigned(text.size()));
      }
    }

    moho::INetConnector* mConnector;
    std::vector<std::pair<std::int32_t, moho::INetConnection*>> mLinks;
    std::int32_t mUid;
    std::filesystem::path mFolder;
    std::set<std::string> mSeen;
    Clock::time_point mScannedAt{};
    std::unique_ptr<scfa::remote::net::CCarryTunnel> mTunnel;
    std::uint64_t mTunnelHeldBack = 0;
    Clock::time_point mTunnelSaidAt{};
    std::thread mThread;
    std::atomic<bool> mStop{false};
  };

  enum class EStage
  {
    ProgramLoads, // this PC's simulating program hasn't said that it serves
    Joining,      // the game asks its host for its seat, again while the host isn't there yet
    Joined,
  };

  struct SState
  {
    // The relay goes before the program: its links end first.
    std::unique_ptr<scfa::online::SimulatingProgram> program;
    std::unique_ptr<CSignalRelay> relay;
    scfa::remote::SServerConnectRequest request;
    EStage stage = EStage::Joining;
    Clock::time_point startedAt = Clock::now();
    Clock::time_point retryAt{};
    bool connecting = false;
    bool programEndSaid = false;
    // Issue #720: the links' send limits as they were before a game over the lobby's links raised them.
    bool rateRaised = false;
    std::int32_t savedSendRate = 0;
    std::int32_t savedBacklog = 0;

    SState() = default;
    SState(const SState&) = delete;
    SState& operator=(const SState&) = delete;
    ~SState()
    {
      if (rateRaised) {
        moho::net_MaxSendRate = savedSendRate;
        moho::net_MaxBacklog = savedBacklog;
      }
    }
  };

  // Stopped before the end by `SIMULATE_Stop`.
  std::unique_ptr<SState> sState;

  [[nodiscard]] double SecondsSince(
    const Clock::time_point since
  )
  {
    return std::chrono::duration<double>(Clock::now() - since).count();
  }

  /** The address this PC's game joins its own program at: the loopback one, or the one its sockets are held to. */
  [[nodiscard]] std::string OwnAddress()
  {
    const char* const held = std::getenv(SCFA_ENV("SERVER_LOCAL_ADDRESS"));
    return held != nullptr && *held != 0 ? std::string(held) : std::string("127.0.0.1");
  }

  /**
   * Issue #720: opens this PC's end of the game over the lobby's links. A simulating PC's program writes to
   * `programAt`; a carried PC's game joins at its own end instead of the simulating PCs' addresses.
   */
  [[nodiscard]] bool OpenTunnel(
    SState& state,
    moho::SSimulateLaunch& launch,
    std::string& programAt,
    std::string& error
  )
  {
    namespace net = scfa::remote::net;
    net::SEndpoint own;
    if (!state.relay || !net::ParseEndpoint(OwnAddress() + ":1", own)) {
      error = "the lobby's links can't carry this game";
      return false;
    }
    net::CCarryTunnel& tunnel = state.relay->OpenTunnel(own.address);
    if (launch.simulating) {
      net::SEndpoint seats;
      const auto lockstep = tunnel.OpenLockstep();
      if (!lockstep || !net::ParseEndpoint(launch.join, seats)) {
        error = "this PC's end of the lobby's links didn't open for its simulating program";
        return false;
      }
      tunnel.ServeSeats(seats);
      programAt = lockstep->Text();
    } else {
      const auto first = tunnel.OpenSeat(launch.hostUid);
      if (!first) {
        error = "this PC's end of the lobby's links didn't open: " + first.error();
        return false;
      }
      launch.join = first->Text();
    }
    // The PC this game goes on with when its own program, or the PC that carries it, ends.
    launch.fallback.clear();
    if (launch.secondUid != 0) {
      if (const auto second = tunnel.OpenSeat(launch.secondUid); second) {
        launch.fallback = second->Text();
      }
    }
    state.savedSendRate = moho::net_MaxSendRate;
    state.savedBacklog = moho::net_MaxBacklog;
    state.rateRaised = true;
    moho::net_MaxSendRate = std::max(moho::net_MaxSendRate, kTunnelSendRate);
    moho::net_MaxBacklog = std::max(moho::net_MaxBacklog, kTunnelSendRate);
    scfa::Logf(
      "SIMULATE: this game travels over the lobby's links%s%s.",
      programAt.empty() ? "" : "; this PC's simulating program writes to ",
      programAt.c_str()
    );
    return true;
  }

  [[nodiscard]] std::vector<std::string> EngineArgs()
  {
    std::vector<std::string> args;
    // The init file whose files are mounted now: the featured mod can have changed since the start
    // (DISK_SwitchGameData).
    if (std::string init; ReadArg("/init", init)) {
      args.emplace_back("/init");
      args.push_back(moho::DISK_PathText(moho::DISK_GetDataPathScriptFile()));
    }
    return args;
  }

  /** Where this game's replay goes, as a game that simulates itself writes it; empty when that has no place. */
  [[nodiscard]] std::string ReplayTarget()
  {
    try {
      const fa::string name = moho::Loc(moho::USER_GetLuaState(), "<LOC Engine0030>LastGame");
      return moho::VCR_ReplayTarget(name.c_str()).c_str();
    } catch (const std::exception& error) {
      scfa::Warnf(
        "SIMULATE: no place for the replay (%s); the simulating program keeps it in its folder.", error.what()
      );
      return {};
    }
  }

  [[nodiscard]] moho::ESimulateStart Fail(
    const std::string& text
  )
  {
    // The reason goes to the log first; the box waits for a click that an unattended run never gives.
    scfa::Warnf("SIMULATE: %s", text.c_str());
    sState.reset();
    scfa::remote::EndServerSession(0);
    moho::WIN_OkBox("Ack!", text.c_str());
    return moho::ESimulateStart::Failed;
  }
} // namespace

std::string moho::SIMULATE_ProgramPath()
{
  std::string given;
  if (ReadArg("/simulateprogram", given)) {
    return given;
  }
  const auto own = platform::process::CurrentProgram();
  if (!own) {
    return {};
  }
  // A game that has the live lockstep player inside starts its own exe again, without a window.
  if (sOwnExeSimulates) {
    return *own;
  }
  // Elsewhere the player is a program beside the game: <name>_headless_live for a build kept under another name,
  // otherwise the one name.
  const std::filesystem::path game = moho::PathFromUtf8(*own);
  std::filesystem::path named = game.parent_path() / (game.stem().string() + "_headless_live");
  named += game.extension();
  std::error_code error;
  if (std::filesystem::exists(named, error)) {
    return moho::PathToUtf8(named);
  }
  const std::filesystem::path program = game.parent_path() / kProgramFile;
  return std::filesystem::exists(program, error) ? moho::PathToUtf8(program) : std::string();
}

std::string moho::SIMULATE_OwnEndpoint(
  const std::uint16_t port,
  const bool listen
)
{
  // Every address of this PC, both IPv4 and IPv6, unless its sockets are held to one address.
  const char* const held = std::getenv(SCFA_ENV("SERVER_LOCAL_ADDRESS"));
  const bool isHeld = held != nullptr && *held != 0;
  return (listen && !isHeld ? std::string("[::]") : OwnAddress()) + ":" + std::to_string(port);
}

moho::ESimulateStart moho::SIMULATE_StartFromCommandLine()
{
  std::string match;
  if (!ReadArg("/simulate", match)) {
    return ESimulateStart::NotRequested;
  }
  const auto refuse = [](const std::string& text) {
    scfa::Warnf("SIMULATE: %s", text.c_str());
    moho::WIN_OkBox("Ack!", text.c_str());
    return ESimulateStart::Failed;
  };
  for (const char* const flag : {"/connectserver", "/hostgame", "/joingame", "/replay", "/load", "/scenario", "/map"}) {
    if (moho::CFG_GetArgOption(flag, 0, nullptr)) {
      return refuse(std::string("/simulate cannot be combined with ") + flag + ".");
    }
  }
  std::string uidText;
  std::string token;
  std::string listen;
  std::string signal;
  if (
    !ReadArg("/serveruid", uidText) || std::atoi(uidText.c_str()) <= 0 || !ReadArg("/servertoken", token) ||
    !ReadArg("/simulatelisten", listen) || !ReadArg("/simulatesignal", signal)
  ) {
    return refuse(
      "/simulate needs /serveruid and /servertoken (this PC's player in the match), /simulatelisten (address:port its "
      "simulating program serves at) and /simulatesignal (the folder the simulating programs share)."
    );
  }
  scfa::online::SimulatingProgramSpec spec;
  spec.program = SIMULATE_ProgramPath();
  if (spec.program.empty()) {
    return refuse(
      std::string("/simulate: this game can't simulate by itself, and there is no simulating program (") +
      kProgramFile + ") beside it."
    );
  }
  spec.matchFile = match;
  spec.uid = std::atoi(uidText.c_str());
  spec.listen = listen;
  spec.signalFolder = signal;
  (void)ReadArg("/simulatebind", spec.bindAddress);
  if (!ReadArg("/simulateout", spec.folder)) {
    spec.folder = moho::PathToUtf8(std::filesystem::temp_directory_path() / "scfa-simulate" / std::to_string(spec.uid));
  }
  spec.engineArgs = EngineArgs();

  auto state = std::make_unique<SState>();
  if (auto made = scfa::remote::MakeServerConnectRequest(listen, token, spec.uid, state->request); !made) {
    return refuse("/simulatelisten: " + made.error());
  }
  (void)ReadArg("/fallbackserver", state->request.fallback);
  auto program = scfa::online::SimulatingProgram::Start(spec);
  if (!program) {
    return refuse("The simulating program didn't start: " + program.error());
  }
  scfa::Logf("SIMULATE: started %s for player %d; it serves at %s.", spec.program.c_str(), spec.uid, listen.c_str());
  state->program = std::move(*program);
  state->stage = EStage::ProgramLoads;
  sState = std::move(state);
  return ESimulateStart::Started;
}

bool moho::SIMULATE_StartFromLobby(
  SSimulateLaunch launch,
  std::string& error
)
{
  // Whatever happens, the lobby's connector and links are this module's now.
  auto state = std::make_unique<SState>();
  std::filesystem::path folder;
  if (launch.simulating) {
    folder = std::filesystem::temp_directory_path() / "scfa-simulate" / std::to_string(launch.uid);
    std::error_code made;
    std::filesystem::create_directories(folder / "signal", made);
  }
  if (launch.connector != nullptr) {
    state->relay = std::make_unique<CSignalRelay>(
      launch.connector,
      std::move(launch.links),
      launch.uid,
      launch.simulating ? folder / "signal" : std::filesystem::path()
    );
  }
  std::string tunnelAt;
  if (launch.tunnel && !OpenTunnel(*state, launch, tunnelAt, error)) {
    return false;
  }
  if (
    auto made = scfa::remote::MakeServerConnectRequest(launch.join, launch.token, launch.uid, state->request); !made
  ) {
    error = made.error();
    return false;
  }
  state->request.fallback = launch.fallback;
  if (launch.simulating) {
    scfa::online::SimulatingProgramSpec spec;
    spec.program = SIMULATE_ProgramPath();
    spec.uid = launch.uid;
    spec.listen = launch.listen;
    spec.folder = moho::PathToUtf8(folder);
    spec.signalFolder = moho::PathToUtf8(folder / "signal");
    spec.matchFile = moho::PathToUtf8(folder / "match.lua");
    spec.recording = ReplayTarget();
    spec.tunnel = tunnelAt;
    spec.engineArgs = EngineArgs();
    {
      std::ofstream file(folder / "match.lua", std::ios::binary | std::ios::trunc);
      file << launch.matchText;
      if (!file) {
        error = "unwritable: " + spec.matchFile;
        return false;
      }
    }
    // Offers of an earlier game in this folder are not this game's.
    std::error_code ignored;
    for (const auto& entry : std::filesystem::directory_iterator(folder / "signal", ignored)) {
      std::filesystem::remove(entry.path(), ignored);
    }
    if (state->relay) {
      for (const auto& [from, offer] : launch.earlySignals) {
        state->relay->Take(from, offer.data(), offer.size());
      }
    }
    auto program = scfa::online::SimulatingProgram::Start(spec);
    if (!program) {
      error = "the simulating program didn't start: " + program.error();
      return false;
    }
    scfa::Logf(
      "SIMULATE: this PC simulates: started %s for player %d; it serves at %s and records to %s.",
      spec.program.c_str(),
      spec.uid,
      spec.listen.c_str(),
      spec.recording.empty() ? "its folder" : spec.recording.c_str()
    );
    state->program = std::move(*program);
    state->stage = EStage::ProgramLoads;
  } else {
    scfa::Logf(
      "SIMULATE: this PC is carried: player %d joins %s%s%s.",
      launch.uid,
      launch.join.c_str(),
      launch.fallback.empty() ? "" : ", second host ",
      launch.fallback.c_str()
    );
  }
  if (launch.tunnel && state->relay) {
    state->relay->RunOnOwnThread();
  }
  sState = std::move(state);
  return true;
}

moho::ESimulateStart moho::SIMULATE_Frame()
{
  if (!sState) {
    return ESimulateStart::NotRequested;
  }
  SState& state = *sState;
  if (state.relay) {
    state.relay->Pump();
  }
  switch (state.stage) {
  case EStage::ProgramLoads:
    if (!state.program->Running()) {
      return Fail(
        "This PC's simulating program ended before the game began: " + state.program->LastOutputLine() +
        "\n\nIts output: " + state.program->OutputFile()
      );
    }
    if (state.program->Serving()) {
      scfa::Logf("SIMULATE: the simulating program serves after %.1f s; joining it.", SecondsSince(state.startedAt));
      state.stage = EStage::Joining;
    } else if (SecondsSince(state.startedAt) > kJoinSeconds) {
      return Fail("This PC's simulating program takes too long to begin: " + state.program->LastOutputLine());
    }
    return ESimulateStart::NotRequested;
  case EStage::Joining: {
    std::string error;
    if (!state.connecting) {
      if (Clock::now() < state.retryAt) {
        return ESimulateStart::NotRequested;
      }
      if (!scfa::remote::BeginServerSession(state.request, error)) {
        return Fail("The game can't join " + state.request.endpoint + ": " + error);
      }
      state.connecting = true;
      return ESimulateStart::NotRequested;
    }
    switch (scfa::remote::PollServerSession(&moho::SERVERROOM_Start, error)) {
    case scfa::remote::EServerSessionStart::NotRequested:
      return ESimulateStart::NotRequested;
    case scfa::remote::EServerSessionStart::Started:
      scfa::Logf("SIMULATE: joined %s after %.1f s.", state.request.endpoint.c_str(), SecondsSince(state.startedAt));
      state.stage = EStage::Joined;
      return ESimulateStart::Started;
    case scfa::remote::EServerSessionStart::Failed:
      break;
    }
    state.connecting = false;
    if (SecondsSince(state.startedAt) > kJoinSeconds) {
      return Fail("The game couldn't join " + state.request.endpoint + ": " + error);
    }
    state.retryAt =
      Clock::now() + std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(kRetrySeconds));
    return ESimulateStart::NotRequested;
  }
  case EStage::Joined:
    if (!scfa::remote::ServerSessionStarted()) {
      scfa::Logf("SIMULATE: the game's session ended; so does this PC's part in it.");
      sState.reset();
      return ESimulateStart::NotRequested;
    }
    if (state.program && !state.programEndSaid && !state.program->Running()) {
      state.programEndSaid = true;
      scfa::Warnf(
        "SIMULATE: this PC's simulating program ended (%s); the game goes on with its second host, if it has one.",
        state.program->LastOutputLine().c_str()
      );
    }
    return ESimulateStart::NotRequested;
  }
  return ESimulateStart::NotRequested;
}

void moho::SIMULATE_Stop()
{
  sState.reset();
}

#else // !SCFA_SERVER_MODE

void moho::SIMULATE_SetOwnExeSimulates(
  const bool
) noexcept
{}

std::string moho::SIMULATE_ProgramPath()
{
  return {};
}

std::string moho::SIMULATE_OwnEndpoint(
  std::uint16_t,
  bool
)
{
  return {};
}

moho::ESimulateStart moho::SIMULATE_StartFromCommandLine()
{
  return ESimulateStart::NotRequested;
}

bool moho::SIMULATE_StartFromLobby(
  SSimulateLaunch,
  std::string& error
)
{
  error = "this build can't play a game with carried players";
  return false;
}

moho::ESimulateStart moho::SIMULATE_Frame()
{
  return ESimulateStart::NotRequested;
}

void moho::SIMULATE_Stop() {}

#endif
