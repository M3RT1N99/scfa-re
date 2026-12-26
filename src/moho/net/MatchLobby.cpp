// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
#include "moho/lua/ScrLuaUserData.h"
#include "moho/lua/CScrLuaInitForm.h"
#include "MatchLobby.h"

#include <algorithm>
#include <atomic>
#include <charconv>
#include <chrono>
#include <cstdarg>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <format>
#include <new>
#include <stdexcept>
#include <typeinfo>
#include <vector>

#include "CClientManagerImpl.h"
#include "CDiscoveryService.h"
#include "CMessageStream.h"
#include "CNetNullConnector.h"
#include "CNetUDPConnection.h"
#include "MatchLobbyMsg.h"
#include "scfa/core/containers/String.h"
#include "scfa/core/streams/BinaryReader.h"
#include "scfa/core/utils/Logging.h"
#include "INetConnection.h"
#include "INetDatagramSocket.h"
#include "INetNATTraversalProviderWeakPtrReflection.h"
#include "legacy/containers/Set.h"
#include "MatchLobbyCarry.h"
#include "MatchLobbyPeerFeatures.h"
#include "moho/app/SimulateStart.h"
#include "moho/sim/FafGameVersion.h"
#include "NetConVars.h"
#include "lua/LuaTableIterator.h"
#include "moho/app/CWaitHandleSet.h"
#include "moho/client/Localization.h"
#include "moho/console/CConCommand.h"
#include "moho/lua/CScrLuaClassBinder.h"
#include "moho/lua/CScrLuaBinder.h"
#include "moho/lua/CScrLuaObjectFactory.h"
#include "moho/misc/LaunchInfoBase.h"
#include "moho/net/LaunchInfoBuilder.h"
#include "moho/misc/StringUtils.h"
#include "moho/script/CScriptEvent.h"
#include "moho/sim/CWldSession.h"
#include "moho/sim/RRuleGameRules.h"
#include "moho/sim/SSTICommandSource.h"
#include "moho/sim/WldSessionInfo.h"
#include "moho/ui/UiRuntimeTypes.h"
#if SCFA_SERVER_MODE
#include <span>

#include "remote/client/ServerConnect.h"
#include "remote/client/ServerRelayConnector.h"
#endif
using namespace moho;

namespace moho
{
  /**
   * Stores comma-separated player names that should be ignored by lobby peer-connect flow.
   */
  fa::string lob_IgnoreNames{};

  /**
   * Console variable over `lob_IgnoreNames`.
   */
  TConVar<fa::string> gTConVar_lob_IgnoreNames(
    "lob_IgnoreNames",
    "Comma seperated list of names of people to ignore.  For debugging purposes.",
    &lob_IgnoreNames
  );

  int cfunc_CMatchLobbySendDataL(LuaPlus::LuaState* state);
  int cfunc_CMatchLobbyMakeValidPlayerNameL(LuaPlus::LuaState* state);
  int cfunc_InternalCreateDiscoveryServiceL(LuaPlus::LuaState* state);
  /**
   * Unwraps Lua boxed userdata payload and returns the typed
   * `boost::weak_ptr<INetNATTraversalProvider>` slot.
   */
  [[nodiscard]] std::weak_ptr<INetNATTraversalProvider>*
  func_GetCObj_NatTraversalProvider(LuaPlus::LuaObject valueObject);
  int cfunc_InternalCreateLobbyL(LuaPlus::LuaState* state);
  int cfunc_CMatchLobbyHostGameL(LuaPlus::LuaState* state);
  int cfunc_CMatchLobbyJoinGameL(LuaPlus::LuaState* state);
  int cfunc_CMatchLobbyBroadcastDataL(LuaPlus::LuaState* state);
  int cfunc_CMatchLobbyGetPeersL(LuaPlus::LuaState* state);
  int cfunc_CMatchLobbyGetPeerL(LuaPlus::LuaState* state);
  int cfunc_CMatchLobbyGetLocalPlayerNameL(LuaPlus::LuaState* state);
  int cfunc_CMatchLobbyGetLocalPlayerIDL(LuaPlus::LuaState* state);
  int cfunc_CMatchLobbyIsHostL(LuaPlus::LuaState* state);
  int cfunc_CMatchLobbyGetLocalPortL(LuaPlus::LuaState* state);
  int cfunc_CMatchLobbyConnectToPeerL(LuaPlus::LuaState* state);
  int cfunc_CMatchLobbyLaunchGameL(LuaPlus::LuaState* state);
  int cfunc_CMatchLobbyDebugDumpL(LuaPlus::LuaState* state);
  int cfunc_CMatchLobbyEjectPeerL(LuaPlus::LuaState* state);
  int cfunc_CMatchLobbyDisconnectFromPeerL(LuaPlus::LuaState* state);
  int cfunc_ValidateIPAddressL(LuaPlus::LuaState* state);
  int cfunc_ValidateIPAddress(lua_State* luaContext);
} // namespace moho

namespace
{
  constexpr const char* kInternalCreateDiscoveryServiceHelp = "InternalCreateDiscoveryService(class)";
  constexpr const char* kInternalCreateLobbyHelp = "InternalCreateLobby(class, string protocol, int localPort, int "
                                                   "maxConnections, string playerName, string playerUID, "
                                                   "Boxed<weak_ptr<INetNATTraversalProvider> > natTraversalProvider)";
  constexpr const char* kCMatchLobbyDestroyHelp = "CLobby.Destroy(self)";
  constexpr const char* kCMatchLobbyMakeValidGameNameHelp = "string CLobby.MakeValidGameName(self,origName)";
  constexpr const char* kCMatchLobbyMakeValidPlayerNameHelp = "string CLobby.MakeValidPlayerName(self,uid,origName)";
  constexpr const char* kCMatchLobbyHostGameHelp = "void CLobby.HostGame(self)";
  constexpr const char* kCMatchLobbyJoinGameHelp = "void CLobby.JoinGame(self, string-or-boxedInt32 address, "
                                                   "string-or-nil remotePlayerName, string remotePlayerUID)";
  constexpr const char* kCMatchLobbyBroadcastDataHelp = "void CLobby.BradcastData(self,table)";
  constexpr const char* kCMatchLobbyGetPeersHelp = "table CLobby.GetPeers(self)";
  constexpr const char* kCMatchLobbyGetPeerHelp = "table CLobby.GetPeer(self,uid)";
  constexpr const char* kCMatchLobbyGetLocalPlayerNameHelp = "string CLobby.GetLocalPlayerName(self)";
  constexpr const char* kCMatchLobbyGetLocalPlayerIdHelp = "int CLobby.GetLocalPlayerID(self)";
  constexpr const char* kCMatchLobbyIsHostHelp = "bool CLobby.IsHost(self)";
  constexpr const char* kCMatchLobbyGetLocalPortHelp = "int-or-nil CLobby.GetLocalPort(self)";
  constexpr const char* kCMatchLobbyConnectToPeerHelp = "void CLobby.ConnectToPeer(self,address,name,uid";
  constexpr const char* kCMatchLobbyLaunchGameHelp = "void CLobby.LaunchGame(self,gameConfig)";
  constexpr const char* kCMatchLobbyDebugDumpHelp = "void CLobby.DebugDump()";
  constexpr const char* kCMatchLobbySendDataHelp = "void CLobby.SendData(self,targetID,table)";
  constexpr const char* kCMatchLobbyEjectPeerHelp = "void CLobby.EjectPeer(self,targetID,reason)";
  constexpr const char* kCMatchLobbyDisconnectFromPeerHelp = "void CLobby.DisconnectFromPeer(self,uid";
  constexpr const char* kValidateIPAddressHelp = "str = ValidateIPAddress(ipaddr)";

  /**
   * Builds the delimiter set used to split `lob_IgnoreNames`; this is that same
   * comma-only content, expressed directly.
   */
  [[nodiscard]] fa::set<char> GetIgnoreNamesSeparators()
  {
    fa::set<char> separators;
    separators.insert(',');
    return separators;
  }

  /** Splits global `lob_IgnoreNames` CSV text into ignore-name tokens used by `CMatchLobby::ConnectToPeer`. */
  [[nodiscard]] fa::vector<fa::string> BuildLobbyIgnoreNameList(
    const fa::set<char>& separatorsParam
  )
  {
    fa::vector<fa::string> ignoreNames{};
    if (moho::lob_IgnoreNames.empty()) {
      return ignoreNames;
    }

    const fa::set<char> localSeparators(separatorsParam);

    // Checked against boost 1.34.1's split on 12 inputs (empty, leading, trailing and repeated separators).
    const char* const first = moho::lob_IgnoreNames.data();
    const char* const last = first + moho::lob_IgnoreNames.size();
    const char* tokenStart = first;
    for (const char* it = first;; ++it) {
      if (it == last || localSeparators.contains(*it)) {
        ignoreNames.push_back(fa::string(tokenStart, static_cast<std::size_t>(it - tokenStart)));
        if (it == last) {
          break;
        }
        tokenStart = it + 1;
      }
    }

    return ignoreNames;
  }

  [[nodiscard]] bool IsPeerNameInIgnoreList(
    const fa::vector<fa::string>& ignoreNames,
    const fa::string& peerName
  ) noexcept
  {
    const std::size_t peerNameLength = peerName.size();
    const char* const peerNameText = peerName.c_str();

    for (const fa::string& ignoredName : ignoreNames) {
      if (ignoredName.size() != peerNameLength) {
        continue;
      }

      if (std::memcmp(ignoredName.c_str(), peerNameText, peerNameLength) == 0) {
        return true;
      }
    }

    return false;
  }

  /**
   * Logs one line about lobby traffic that was dropped. A peer can send such traffic as fast as its link allows, so the
   * lines share a budget that refills every few seconds; lines past it are only counted.
   */
  void LogDroppedLobbyMessage(
    const char* fmt,
    ...
  )
  {
    using Clock = std::chrono::steady_clock;
    constexpr int kLinesPerWindow = 8;
    constexpr auto kWindow = std::chrono::seconds(10);

    static Clock::time_point sWindowStart{};
    static int sLinesInWindow = 0;
    static int sSuppressedLines = 0;

    const Clock::time_point now = Clock::now();
    if (now - sWindowStart >= kWindow) {
      if (sSuppressedLines != 0) {
        scfa::Warnf("LOBBY: %d more dropped-message lines suppressed.", sSuppressedLines);
      }
      sWindowStart = now;
      sLinesInWindow = 0;
      sSuppressedLines = 0;
    }

    if (sLinesInWindow >= kLinesPerWindow) {
      ++sSuppressedLines;
      return;
    }
    ++sLinesInWindow;

    va_list va;
    va_start(va, fmt);
    const fa::string line = scfa::STR_Va(fmt, va);
    va_end(va);
    scfa::Warnf("%s", line.c_str());
  }
} // namespace

namespace moho
{
  CScrLuaMetatableFactory<CMatchLobby> CScrLuaMetatableFactory<CMatchLobby>::sInstance{};

  CScrLuaMetatableFactory<CMatchLobby>& CScrLuaMetatableFactory<CMatchLobby>::Instance()
  {
    return sInstance;
  }

  LuaPlus::LuaObject CScrLuaMetatableFactory<CMatchLobby>::Create(
    LuaPlus::LuaState* const state
  )
  {
    return SCR_CreateSimpleMetatable(state);
  }

  /**
   * Allocates and stores the startup Lua metatable-factory index for
   * `CMatchLobby`.
   */
  int register_CScrLuaMetatableFactory_CMatchLobby_Index()
  {
    auto& instance = CScrLuaMetatableFactory<CMatchLobby>::Instance();
    instance.SetFactoryObjectIndexForRecovery(CScrLuaObjectFactory::AllocateFactoryObjectIndex());
    return 0;
  }
} // namespace moho

namespace
{
  struct CMatchLobbyFactoryIndexBootstrap
  {
    CMatchLobbyFactoryIndexBootstrap()
    {
      (void)moho::register_CScrLuaMetatableFactory_CMatchLobby_Index();
    }
  };

  CMatchLobbyFactoryIndexBootstrap gCMatchLobbyFactoryIndexBootstrap;
} // namespace

/**
 * Returns cached reflection type for `CMatchLobby`.
 */
scfa::RType* CMatchLobby::GetClass() const
{
  return scfa::RTypeOf<moho::CMatchLobby>();
}

/**
 * Returns reflection reference `{this, GetClass()}`.
 */
scfa::RRef CMatchLobby::GetDerivedObjectRef()
{
  return scfa::MakeSelfRef(this);
}

namespace
{
  // Added in our engine implementation (issue #215): live CMatchLobby objects,
  // for LOBBY_IsActive.
  std::atomic<int> sLiveLobbies{0};
  // Added in our engine implementation, server mode (plan WP2.8): the lobby made over the server session's
  // connector, while it lives.
  moho::CMatchLobby* sServerSessionLobby = nullptr;
} // namespace

bool moho::LOBBY_IsActive() noexcept
{
  return sLiveLobbies.load(std::memory_order_relaxed) > 0;
}

void moho::LOBBY_ServerSessionLaunched()
{
  // As `CMatchLobby::LaunchGame` ends a lobby: its script's `GameLaunched`,
  // which closes the lobby's screen and destroys the lobby; the server's launch
  // replaces the lobby's own.
  if (CMatchLobby* const lobby = sServerSessionLobby; lobby != nullptr) {
    lobby->RunScript("GameLaunched");
  }
}

void moho::LOBBY_EndServerSessionLobby()
{
  delete sServerSessionLobby; // its destructor clears the pointer; the script's object reads as discarded from here on
}

/**
 * Initializes Lua lobby object state, seeds local lobby identity fields, then
 * wires one manual-reset event to connector select + wait-handle dispatch.
 */
CMatchLobby::CMatchLobby(
  const LuaPlus::LuaObject& clazz,
  INetConnector* const connectorArg,
  const int32_t maxConnectionsArg,
  const bool hasNAT,
  const scfa::StrArg playerName,
  const int32_t localUidArg
)
  : CScriptObject(clazz, LuaPlus::LuaObject{}, LuaPlus::LuaObject{}, LuaPlus::LuaObject{})
  , connector(connectorArg)
  , maxConnections(maxConnectionsArg)
  , mHasNAT(hasNAT)
  , localUid(localUidArg)
  , mPeerFeatures(std::make_unique<CMatchLobbyPeerFeatures>(*this))
  , mCarry(std::make_unique<CMatchLobbyCarry>(*this))
{
  if (localUidArg != -1) {
    scfa::Logf("LOBBY: starting up with local uid %d [%s]", localUidArg, playerName);
  }

  const scfa::StrArg requestedPlayerName = playerName ? playerName : "";
  this->playerName = MakeValidPlayerName(fa::string(requestedPlayerName), localUidArg);

  event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  if (event == nullptr) {
    const fa::string errorText = WIN_GetLastError();
    throw std::runtime_error(scfa::STR_Printf("CreateEvent() failed: %s", errorText.c_str()).c_str());
  }

  this->connector->SelectEvent(event);
  WIN_GetWaitHandleSet()->AddHandle(event);

  mPeerFeatures->InstallSlotStyles(mLuaObj.GetActiveState()->m_state);

  // Added in our engine implementation (issue #215): counted last, so a
  // constructor that throws above (no destructor runs) leaves the count alone.
  sLiveLobbies.fetch_add(1, std::memory_order_relaxed);
}

/**
 * Releases connector/socket wait handles and destroys all peer/session links.
 */
CMatchLobby::~CMatchLobby()
{
  sLiveLobbies.fetch_sub(1, std::memory_order_relaxed); // Added in our engine implementation (issue #215)
  if (sServerSessionLobby == this) {
    sServerSessionLobby = nullptr; // Added in our engine implementation, server mode
  }

  if (mSocket != nullptr) {
    WIN_GetWaitHandleSet()->RemoveHandle(mSocket->CreateEvent());
  }

  if (connector != nullptr) {
    for (SPeer* peer : peers.owners()) {
      if (peer->peerConnection != nullptr) {
        peer->peerConnection->ScheduleDestroy();
        peer->peerConnection = nullptr;
      }
    }
    // Added in our engine implementation: the lobby lets go of its connections here, not in ~IMessageReceiver after
    // this body. From Destroy on, the UDP connector's thread deletes the connections, and each dispatcher's
    // destructor its linkages to this receiver, with no lock in common with this thread; until Destroy only Pull, on
    // this thread, deletes a connection.
    RemoveAllLinkages();
    connector->Push();
    connector->Destroy();
    connector = nullptr;
  }

  if (event != nullptr) {
    WIN_GetWaitHandleSet()->RemoveHandle(event);
    CloseHandle(event);
    event = nullptr;
  }

  while (!peers.empty()) {
    delete static_cast<SPeer*>(peers.mNext);
  }
}

fa::string CMatchLobby::GetErrorDescription()
{
  return CScriptObject::GetErrorDescription();
}

SPeer* CMatchLobby::FindPeerByConnection(
  const INetConnection* connection
)
{
  for (SPeer* peer : peers.owners()) {
    if (peer->peerConnection == connection) {
      return peer;
    }
  }
  return nullptr;
}

SPeer* CMatchLobby::FindPeerByUid(
  const int32_t uid
)
{
  for (SPeer* peer : peers.owners()) {
    if (peer->uid == uid) {
      return peer;
    }
  }
  return nullptr;
}

void CMatchLobby::ReceiveMessage(
  CMessage* message,
  CMessageDispatcher* dispatcher
)
{
  // CNetUDPConnection is caller, which have INetConnection `[dispatcher - 4].mReceivers[255]`.
  const auto connection = static_cast<INetConnection*>(dispatcher);
  const EMatchLobbyMsg type = message->GetType();

  // Every byte past the type is the sender's. A short read, a malformed script
  // payload, or a NewPeer naming a uid we already have throws; escaping here,
  // that aborted the lobby's pull thread and no lobby traffic was processed
  // again. Now it costs the message. Nothing below touches `this`, which a
  // script callback may have destroyed (FAF's lobby destroys itself in
  // `Ejected` and `ConnectionFailed`).
  try {
    switch (type) { // NOLINT(clang-diagnostic-switch-enum)
    case EMatchLobbyMsg::LOBMSG_Join:
      OnJoin(message, connection);
      break;
    case EMatchLobbyMsg::LOBMSG_Rejected:
      if (connection == peerConnection) {
        OnRejected(message, connection);
      } else {
        LogDroppedLobbyMessage("LOBBY: ignoring Rejected message that did not come from the host.");
      }
      break;
    case EMatchLobbyMsg::LOBMSG_Welcome:
      OnWelcome(message, connection);
      break;
    case EMatchLobbyMsg::LOBMSG_NewPeer:
      OnNewPeer(message, connection);
      break;
    case EMatchLobbyMsg::LOBMSG_DeletePeer:
      OnDeletePeer(message, connection);
      break;
    case EMatchLobbyMsg::LOBMSG_EstablishedPeers:
      OnEstablishedPeers(message, connection);
      break;
    case EMatchLobbyMsg::LOBMSG_BroadcastScriptData:
    case EMatchLobbyMsg::LOBMSG_DirectScriptData:
      OnScriptData(message, connection);
      break;
    case EMatchLobbyMsg::LOBMSG_PeerFeatures:
      OnPeerFeatures(message, connection);
      break;
    case EMatchLobbyMsg::LOBMSG_ConnFailed:
      OnConnectionFailed(message, connection);
      break;
    case EMatchLobbyMsg::LOBMSG_ConnMade:
      OnConnectionMade(message, connection);
      break;
    case EMatchLobbyMsg::LOBMSG_ConnLostErrored:
    case EMatchLobbyMsg::LOBMSG_ConnLostEof:
      OnConnectionLost(message, connection);
      break;
    default:
      LogDroppedLobbyMessage("LOBBY: ignoring lobby message of unknown type %d", static_cast<int32_t>(type));
      break;
    }
  } catch (const std::exception& ex) {
    LogDroppedLobbyMessage(
      "LOBBY: dropping malformed lobby message w/ type %d from conn=%p: %s",
      static_cast<int32_t>(type),
      static_cast<const void*>(connection),
      ex.what()
    );
  }
}

/**
 * Handles incoming lobby datagrams and replies to discovery requests.
 */
void CMatchLobby::OnDatagram(
  CMessage* msg,
  INetDatagramSocket* sock,
  const u_long address,
  const u_short port
)
{
  if (!msg || !sock) {
    return;
  }

  const auto data = reinterpret_cast<const uint8_t*>(msg->mBuff.start_);
  const size_t size = msg->mBuff.Size();
  if (!data || size == 0) {
    return;
  }

  const fa::string hostName = NET_GetHostName(address);

  if (msg->GetType() != EMatchLobbyMsg::LOBMSG_DiscoveryRequest) {
    LogDroppedLobbyMessage(
      "LOBBY: dropping unexpected message of type (%d) from %s:%d",
      static_cast<int>(data[0]),
      hostName.c_str(),
      static_cast<unsigned>(port)
    );
    return;
  }

  scfa::Logf("LOBBY: got a discovery request from %s:%d", hostName.c_str(), static_cast<unsigned>(port));

  LuaPlus::LuaObject cfg;
  RunScriptObj(cfg, "GameConfigRequested");

  CMessage reply(EMatchLobbyMsg::LOBMSG_DiscoveryResponse);
  CMessageStream s(reply);

  s.Write(static_cast<uint8_t>(0x0B));
  s.Write(static_cast<uint8_t>(0x01));
  s.Write(static_cast<uint8_t>(0x00));

  s.Write(static_cast<uint8_t>(connector->GetProtocol()));
  s.Write(connector->GetLocalPort());

  if (cfg.ToByteStream(s)) {
    sock->Send(&reply, address, port);
  } else {
    scfa::Warnf("Failed to serialize the Lua game config.");
  }
}

void CMatchLobby::OnJoin(
  CMessage* message,
  INetConnection* connection
)
{
  CMessageStream stream{message};
  const scfa::BinaryReader br{&stream};

  fa::string joiningName;
  br.ReadString(&joiningName);

  std::uint32_t requestedUid = 0;
  br.ReadExact(requestedUid);

  SPeer* player = FindPeerByConnection(connection);

  if (player == nullptr) {
    LogDroppedLobbyMessage("LOBBY: ignoring unexpected join (no player for conn=%p)", connection);
    return;
  }

  if (player->state != ENetworkPlayerState::kWaitingJoin) {
    const fa::string who = player->ToString();
    LogDroppedLobbyMessage(
      "LOBBY: ignoring unexpected join request (name=\"%s\", uid=%d) from %s",
      joiningName.c_str(),
      requestedUid,
      who.c_str()
    );
    return;
  }

  const auto fromStr = connection->ToString();
  scfa::Logf("LOBBY: Got join (name=\"%s\", uid=%u) from %s", joiningName.c_str(), requestedUid, fromStr.c_str());

  bool canAccept = true;
  // host
  if (peerConnection == nullptr) {
    int32_t connectedPlayersCount = 0;
    for (SPeer* it : peers.owners()) {
      if (it->state == ENetworkPlayerState::kEstablished) {
        connectedPlayersCount++;
      }
    }

    if (connectedPlayersCount >= maxConnections) {
      canAccept = false;
    }
  }

  if (!canAccept) {
    CMessage lobbyFull(EMatchLobbyMsg::LOBMSG_Rejected);
    CMessageStream lobbyFullStream(lobbyFull, CMessageStream::Access::kReadWrite);
    lobbyFullStream.Write("LobbyFull");

    connection->Write(lobbyFull);
    connection->ScheduleDestroy();
    // The rejected peer goes with its connection. Kept, it held a pointer the
    // connector frees, and the next GetPeers (the lobby's ping display) or
    // launch dereferenced it.
    delete player;
    return;
  }

  player->state = ENetworkPlayerState::kEstablished;
  peersDirty = true; // meaning "changed/dirty" ?

  if (player->uid == -1) {
    player->uid = mNextId++;
    scfa::Logf("LOBBY: assigned uid %d", player->uid);
  }

  CMessage accept(EMatchLobbyMsg::LOBMSG_Welcome);
  CMessageStream acceptStream(accept, CMessageStream::Access::kReadWrite);
  if (peerConnection == nullptr) {
    const auto normalized = MakeValidPlayerName(joiningName, player->uid);
    player->playerName.assign(normalized, 0, fa::string::npos);

    // Payload from the dump: hostName, hostUid, assignedUid, joiningNameConfirmed, hostedTime.
    acceptStream.Write(playerName);
    acceptStream.Write(localUid);
    acceptStream.Write(player->uid);
    acceptStream.Write(player->playerName);
    acceptStream.Write(hostedTime);
  }
  connection->Write(accept);
  mPeerFeatures->PeerEstablished(*player);
  mCarry->PeerEstablished(*player);

  LuaPlus::LuaState* l = mLuaObj.GetActiveState();
  const fa::string locMsg = Loc(l, "<LOC Engine0004>Connection to %s established.");
  Msg(LocFormat(locMsg.c_str(), {player->playerName.c_str()}).c_str());

  if (peerConnection == nullptr && mHasNAT) {
    for (SPeer* it : peers.owners()) {
      if (it->state == ENetworkPlayerState::kEstablished && it != player) {
        it->SendInfoTo(connection);
        player->SendInfoTo(it->peerConnection);
      }
    }
  }
}

void CMatchLobby::OnRejected(
  CMessage* message,
  [[maybe_unused]] INetConnection* connection
)
{
  CMessageStream s(message, CMessageStream::Access::kReadOnly);
  const scfa::BinaryReader br{&s};
  fa::string reason;
  br.ReadString(&reason);

  const char* str = reason.c_str();
  CallbackStr("Ejected", &str);
}

void CMatchLobby::OnWelcome(
  CMessage* message,
  const INetConnection* connection
)
{
  SPeer* peer = FindPeerByConnection(connection);

  if (peer == nullptr || peer->state != ENetworkPlayerState::kConnected) {
    LogDroppedLobbyMessage("LOBBY: dropping unexpected welcome message.");
    return;
  }

  peer->state = ENetworkPlayerState::kEstablished;
  peersDirty = true;

  if (connection == peerConnection) {
    // If this is a host.
    CMessageStream s(message, CMessageStream::Access::kReadOnly);
    const scfa::BinaryReader br{&s};

    fa::string hostDisplayName;
    int32_t hostUid = 0;     // read as 4 bytes
    int32_t assignedUid = 0; // read as 4 bytes
    fa::string renameSelfTo;
    int32_t sessionOrSeq = 0; // becomes hostedTime

    br.ReadString(&hostDisplayName);
    br.ReadExact(hostUid);
    br.ReadExact(assignedUid);
    br.ReadString(&renameSelfTo);
    br.ReadExact(sessionOrSeq);

    hostedTime = sessionOrSeq;

    // If host peer doesn't yet have uid, adopt and copy its display name
    if (peer->uid == -1) {
      peer->uid = hostUid;
      peer->playerName = hostDisplayName;
      scfa::Logf("LOBBY: welcomed by host \"%s\" (uid=%u)", hostDisplayName.c_str(), hostUid);
    }

    // Adopt our own local UID if not set; otherwise warn on mismatch
    if (localUid == -1) {
      localUid = assignedUid;
      scfa::Logf("LOBBY: assigned uid of %u by host", assignedUid);
    } else if (localUid != assignedUid) {
      scfa::Logf("LOBBY: host thinks our uid is %u, but we think it is %u", assignedUid, localUid);
    }

    if (playerName != renameSelfTo) {
      scfa::Logf("LOBBY: host has renamed us to %s", renameSelfTo.c_str());
      playerName = renameSelfTo;
    }

    // IDs in decimal text (original: base=10, buf size ~10)
    char hostPeerUidBuf[kPlayerUidBufSize]{};
    char localPeerUidBuf[kPlayerUidBufSize]{};
    std::to_chars(hostPeerUidBuf, hostPeerUidBuf + kPlayerUidBufSize, peer->uid);
    std::to_chars(localPeerUidBuf, localPeerUidBuf + kPlayerUidBufSize, localUid);

    const char* pHost = hostPeerUidBuf;
    const char* pLocal = localPeerUidBuf;
    const char* pName = const_cast<char*>(playerName.c_str());

    ProcessConnectionToHostEstablished(&pLocal, &pName, &pHost);
  }

  mPeerFeatures->PeerEstablished(*peer);
  mCarry->PeerEstablished(*peer);

  LuaPlus::LuaState* l = mLuaObj.GetActiveState();
  const fa::string locMsg = Loc(l, "<LOC Engine0004>Connection to %s established.");
  Msg(LocFormat(locMsg.c_str(), {peer->playerName.c_str()}).c_str());
}

void CMatchLobby::OnNewPeer(
  CMessage* message,
  INetConnection* connection
)
{
  if (connection != peerConnection) {
    // If this is not a host.
    const auto connStr = connection->ToString();
    LogDroppedLobbyMessage("LOBBY: dropping NewPeer msg from %s.", connStr.c_str());
    return;
  }

  CMessageStream s(message, CMessageStream::Access::kReadOnly);
  const scfa::BinaryReader br{&s};

  fa::string name{};
  std::uint32_t host{0}; // 4 bytes, as SPeer::SendInfoTo writes them, whatever this build's u_long is
  u_short port{0};
  int32_t uid{0};

  br.ReadString(&name);
  br.ReadExact(host);
  br.ReadExact(port);
  br.ReadExact(uid);

  ConnectToPeer(host, port, name, uid);
}

void CMatchLobby::OnDeletePeer(
  CMessage* message,
  INetConnection* connection
)
{
  if (connection != peerConnection) {
    // If this is not a host.
    const auto connStr = connection->ToString();
    LogDroppedLobbyMessage("LOBBY: dropping DeletePeer msg from %s.", connStr.c_str());
    return;
  }

  CMessageStream s(message, CMessageStream::Access::kReadOnly);
  const scfa::BinaryReader br{&s};

  int32_t uid{0};
  br.ReadExact(uid);
  scfa::Logf("LOBBY: got LOBMSG_DeletePeer, uid=%d", uid);

  // The host never deletes itself. Acting on it would free the host's peer
  // and schedule `peerConnection` for destruction while it stays our
  // "connected to a host" marker, so a later connection allocated at the same
  // address would pass every host-only check.
  if (const SPeer* const target = FindPeerByUid(uid); target != nullptr && target->peerConnection == peerConnection) {
    LogDroppedLobbyMessage("LOBBY: ignoring DeletePeer for the host itself (uid=%d).", uid);
    return;
  }

  DisconnectFromPeer(uid);
}

void CMatchLobby::OnEstablishedPeers(
  CMessage* message,
  INetConnection* connection
)
{
  SPeer* peer = FindPeerByConnection(connection);

  if (peer == nullptr) {
    const fa::string connStr = connection->ToString();
    LogDroppedLobbyMessage(
      "LOBBY: dropping EstablishedPeers message from unrecognized connection %s.", connStr.c_str()
    );
    return;
  }

  peer->establishedUids.clear();

  CMessageStream s(message, CMessageStream::Access::kReadOnly);
  const scfa::BinaryReader br{&s};

  while (true) {
    int32_t uid = 0;
    br.ReadExact(uid);
    if (uid == -1) {
      break;
    }
    peer->establishedUids.insert(uid);
  }

  fa::string joined;
  for (const int32_t uid : peer->establishedUids) {
    if (!joined.empty()) {
      joined.append(", ", 2);
    }

    joined.append(scfa::STR_Printf("%d", uid).c_str());
  }

  scfa::Logf("LOBBY: %s has opened connections to: %s", peer->ToString().c_str(), joined.c_str());

  LuaPlus::LuaObject obj;
  obj.AssignNewTable(mLuaObj.GetActiveState(), 0, 0);

  int idx = 1;
  char idBuf[kPlayerUidBufSize]{};
  for (const auto uid : peer->establishedUids) {
    // to_chars writes no terminator, and a shorter uid after a longer one
    // (the sender picks them; "-100" then "5") would keep the old tail.
    *std::to_chars(idBuf, idBuf + kPlayerUidBufSize - 1, uid).ptr = '\0';
    obj.SetString(idx++, idBuf);
  }

  char selfId[kPlayerUidBufSize]{};
  std::to_chars(selfId, selfId + kPlayerUidBufSize, peer->uid);

  RunScript("EstablishedPeers", selfId, &obj);
}

void CMatchLobby::OnScriptData(
  CMessage* message,
  INetConnection* connection
)
{
  CMessageStream s(message, CMessageStream::Access::kReadOnly);
  const scfa::BinaryReader br{&s};

  LuaPlus::LuaObject script;
  mLuaObj.SCR_FromByteStream(script, mLuaObj.m_state, &br);

  // Only a table can carry SenderID/SenderName. On anything else SetString
  // raises a Lua error with its operands still pushed, leaking Lua stack
  // slots for every such message a peer sends.
  if (!script.IsTable()) {
    LogDroppedLobbyMessage("LOBBY: ignoring script data that is not a table from conn=%p.", connection);
    return;
  }

  const SPeer* peer = FindPeerByConnection(connection);

  char idBuf[kPlayerUidBufSize]{};
  if (peer != nullptr) {
    std::to_chars(idBuf, idBuf + kPlayerUidBufSize, peer->uid);
    script.SetString("SenderID", idBuf);
    script.SetString("SenderName", peer->playerName.c_str());
  } else {
    std::to_chars(idBuf, idBuf + kPlayerUidBufSize, 0);
    script.SetString("SenderID", idBuf);

    const fa::string connStr = connection ? connection->ToString() : fa::string{};
    script.SetString("SenderName", connStr.c_str());
  }

  LuaCall("DataReceived", &script);
}

/**
 * Added in our engine implementation. Each side announces once its link is
 * established, so both uids are settled by the time anything is signed.
 */
void CMatchLobby::OnPeerFeatures(
  CMessage* message,
  INetConnection* connection
)
{
  SPeer* const peer = FindPeerByConnection(connection);
  if (peer == nullptr || peer->state != ENetworkPlayerState::kEstablished) {
    LogDroppedLobbyMessage("LOBBY: ignoring peer features from conn=%p.", connection);
    return;
  }

  if (mCarry->Receive(*peer, *message)) {
    return;
  }
  if (mPeerFeatures->Receive(*peer, localUid, *message)) {
    mPeerFeatures->PaintPeer(mLuaObj.GetActiveState()->m_state, peer->uid);
  }
  CheckFlowField(*peer);
}

namespace
{
  /// How long a player has to announce, after their link, before a flow-field lobby treats them as without it.
  constexpr std::chrono::seconds kFlowFieldAnnounceWait{6};

  [[nodiscard]] std::string FlowFieldMismatchText(
    const bool localFlowField,
    const char* const name
  )
  {
    return localFlowField
      ? std::string(name) + " doesn't play with experimental flow-field pathing, which this game uses."
      : std::string(name) + " plays with experimental flow-field pathing, which this game doesn't use.";
  }
} // namespace

void CMatchLobby::CheckFlowField(
  SPeer& peer
)
{
  using Agreement = CMatchLobbyPeerFeatures::EFlowFieldAgreement;
  if (
    mPeerFeatures->FlowFieldAgreement(peer.uid) != Agreement::Differs || !mPeerFeatures->TakeFlowFieldReport(peer.uid)
  ) {
    return;
  }
  const std::string text = FlowFieldMismatchText(mPeerFeatures->FlowField(), peer.playerName.c_str());
  scfa::Logf("LOBBY: %s", text.c_str());
  if (peerConnection == nullptr) {
    // The host: the player can't play here. The reason is what their lobby shows them.
    const std::string reason = mPeerFeatures->FlowField()
      ? "This game uses experimental flow-field pathing (path_FlowField 1); you play without it."
      : "You play with experimental flow-field pathing (path_FlowField 1); this game doesn't use it.";
    KickPeer(&peer, reason.c_str());
    return;
  }
  Msg(text.c_str());
}

void CMatchLobby::CheckSilentFlowFieldPeers()
{
  if (!mPeerFeatures->FlowField()) {
    return;
  }
  using Agreement = CMatchLobbyPeerFeatures::EFlowFieldAgreement;
  for (SPeer* const peer : peers.owners_safe()) {
    if (
      peer->state != ENetworkPlayerState::kEstablished || peer->peerConnection == nullptr ||
      mPeerFeatures->FlowFieldAgreement(peer->uid) != Agreement::Unknown ||
      mPeerFeatures->SinceEstablished(peer->uid) < kFlowFieldAnnounceWait ||
      !mPeerFeatures->TakeFlowFieldReport(peer->uid)
    ) {
      continue;
    }
    const std::string text = FlowFieldMismatchText(true, peer->playerName.c_str());
    scfa::Logf("LOBBY: %s (announced nothing)", text.c_str());
    if (peerConnection == nullptr) {
      KickPeer(peer, "This game uses experimental flow-field pathing; your game doesn't have it.");
    } else {
      Msg(text.c_str());
    }
  }
}

bool CMatchLobby::FlowFieldLaunchAllowed(
  std::string& reason
) const
{
  using Agreement = CMatchLobbyPeerFeatures::EFlowFieldAgreement;
  const bool local = mPeerFeatures->FlowField();
  if (local && net_LobbyPeerFeatures == 0) {
    reason = "Flow-field pathing needs the lobby's announcements (net_LobbyPeerFeatures 1) to check the players.";
    return false;
  }
  std::string names;
  for (const SPeer* const peer : peers.owners()) {
    if (peer->state != ENetworkPlayerState::kEstablished || peer->uid == localUid) {
      continue;
    }
    const Agreement agreement = mPeerFeatures->FlowFieldAgreement(peer->uid);
    // Without it, a player who announced nothing (an older build) is one
    // without it too.
    const bool fits = local ? agreement == Agreement::Agrees : agreement != Agreement::Differs;
    if (!fits) {
      names += names.empty() ? "" : ", ";
      names += peer->playerName.c_str();
    }
  }
  if (names.empty()) {
    return true;
  }
  reason = local ? "This game uses experimental flow-field pathing; these players don't have it on: " + names
                 : "These players have experimental flow-field pathing on, which this game doesn't use: " + names;
  return false;
}

bool CMatchLobby::SimOptionLaunchAllowed(
  const LuaPlus::LuaObject& gameOptions,
  const char* const option,
  const EPeerFeature feature,
  const char* const label,
  std::string& reason
) const
{
  if (!gameOptions.IsTable()) {
    return true;
  }
  const LuaPlus::LuaObject value = gameOptions[option];
  const bool on = value.IsBoolean() ? value.GetBoolean()
                                    : value.IsString() &&
      (scfa::STR_CompareNoCase(value.GetString(), "On") == 0 ||
       scfa::STR_CompareNoCase(value.GetString(), "true") == 0);
  // Only the host decides: it checked every player, and a joiner that refused would stay behind while the rest play.
  if (!on || peerConnection != nullptr) {
    return true;
  }
  if (net_LobbyPeerFeatures == 0) {
    reason = std::string(label) + " needs the lobby's announcements (net_LobbyPeerFeatures 1) to check the players.";
    return false;
  }
  std::string names;
  for (const SPeer* const peer : peers.owners()) {
    if (peer->state != ENetworkPlayerState::kEstablished || peer->uid == localUid) {
      continue;
    }
    if ((mPeerFeatures->AnnouncedMask(peer->uid) & PeerFeatureBit(feature)) == 0u) {
      names += names.empty() ? "" : ", ";
      names += peer->playerName.c_str();
    }
  }
  if (names.empty()) {
    return true;
  }
  reason =
    std::string(label) + " is on, and these players' games don't have it (turn it off to play with them): " + names;
  return false;
}

void CMatchLobby::OnConnectionFailed(
  [[maybe_unused]] CMessage* message,
  INetConnection* connection
)
{
  if (connection == peerConnection) {
    // If this is not a host.
    scfa::Logf("LOBBY: connection to master failed, abandoning.");
    auto reason = "HostLeft";
    CallbackStr("ConnectionFailed", &reason);
    return;
  }

  SPeer* peer = FindPeerByConnection(connection);

  // The transport raises ConnFailed only while a connect is outstanding, so
  // before this connection's ConnMade. The connection-event type bytes are
  // not reserved on the wire, though: a peer past that point can send one,
  // and acting on it swapped in a fresh connection under a peer still marked
  // established, whose own ConnMade then hit the unreachable assert.
  if (
    peer == nullptr || (peer->state != ENetworkPlayerState::kConnecting && peer->state != ENetworkPlayerState::kPending)
  ) {
    LogDroppedLobbyMessage("LOBBY: ignoring unexpected connection-failed event on conn=%p.", connection);
    return;
  }

  const auto peerStr = peer->ToString();
  scfa::Logf("LOBBY: connection to %s failed, trying again...", peerStr.c_str());

  INetConnection* newConn = connector->Connect(peer->address, peer->port);
  peer->peerConnection = newConn;

  // Subscribe lobby as receiver for a message range [0xC8..0xD2]
  newConn->PushReceiver(MSGTYPE_MatchLobbyBase, MSGTYPE_MatchLobbyEnd, this);

  connection->ScheduleDestroy();
}

void CMatchLobby::OnConnectionMade(
  [[maybe_unused]] const CMessage* message,
  INetConnection* connection
)
{
  SPeer* peer = FindPeerByConnection(connection);
  if (peer == nullptr) {
    LogDroppedLobbyMessage("LOBBY: ignoring connection-made event on unknown conn=%p.", connection);
    return;
  }

  fa::string peerStateStr;
  ENetworkPlayerStateToStr(peer->state, peerStateStr);
  const fa::string who = peer->ToString();

  // The transport injects exactly one ConnMade ahead of a connection's wire
  // data, while its peer is still connecting or pending. Any later one was sent
  // by the peer itself (the type byte is not reserved on the wire), so one
  // crafted message from any connected peer ended the process.
  if (peer->state != ENetworkPlayerState::kConnecting && peer->state != ENetworkPlayerState::kPending) {
    LogDroppedLobbyMessage(
      "LOBBY: ignoring connection-made event from %s, status=%s.", who.c_str(), peerStateStr.c_str()
    );
    return;
  }

  scfa::Logf("LOBBY: connection to %s established, status=%s.", who.c_str(), peerStateStr.c_str());

  if (peer->state == ENetworkPlayerState::kConnecting) {
    peer->state = ENetworkPlayerState::kConnected;
    connection->PushReceiver(MSGTYPE_MatchLobbyMsgStart, MSGTYPE_MatchLobbyMsgEnd, this);

    CMessage msg(EMatchLobbyMsg::LOBMSG_Join);
    CMessageStream s(msg, CMessageStream::Access::kReadWrite);

    s.Write(playerName);
    s.Write(localUid);

    connection->Write(msg);
  } else {
    peer->state = ENetworkPlayerState::kWaitingJoin;
    connection->PushReceiver(MSGTYPE_MatchLobbyMsgStart, MSGTYPE_MatchLobbyMsgEnd, this);
  }
}

/**
 * Handles connection-loss state transitions and reconnect/eject behavior.
 */
void CMatchLobby::Reconnect(
  INetConnection* connection
)
{
  if (connection == peerConnection) {
    // If this is not a host.
    scfa::Logf("LOBBY: the host disconnected.");
    auto reason = "HostLeft";
    CallbackStr("ConnectionFailed", &reason);
    return;
  }

  SPeer* peer = FindPeerByConnection(connection);

  switch (peer->state) {
  case ENetworkPlayerState::kConnecting:
  case ENetworkPlayerState::kConnected: {
    const auto peerStr = peer->ToString();
    scfa::Logf("LOBBY: connection to %s dropped, trying again", peerStr.c_str());
    const auto newConn = connector->Connect(peer->address, peer->port);
    peer->peerConnection = newConn;
    newConn->PushReceiver(MSGTYPE_MatchLobbyBase, MSGTYPE_MatchLobbyEnd, this);
    peer->state = ENetworkPlayerState::kConnecting;
    connection->ScheduleDestroy();
    break;
  }
  case ENetworkPlayerState::kPending:
    SCFA_ASSERT_UNREACHABLE("unreachable")
    break;
  case ENetworkPlayerState::kWaitingJoin: {
    const auto peerStr = peer->ToString();
    scfa::Logf("LOBBY: connection to %s dropped, waiting for a reconnect.", peerStr.c_str());
    peer->state = ENetworkPlayerState::kPending;
    const auto newConn = connector->Accept(peer->address, peer->port);
    peer->peerConnection = newConn;
    newConn->PushReceiver(MSGTYPE_MatchLobbyBase, MSGTYPE_MatchLobbyEnd, this);
    connection->ScheduleDestroy();
    break;
  }
  case ENetworkPlayerState::kEstablished: {
    peersDirty = true;
    const auto peerStr = peer->ToString();
    if (peerConnection != nullptr || !mHasNAT) {
      scfa::Logf("LOBBY: connection to %s dropped, waiting for a reconnect.", peerStr.c_str());

      LuaPlus::LuaState* l = mLuaObj.GetActiveState();
      const fa::string locMsg = Loc(l, "<LOC Engine0003>Lost connection to %s.");
      Msg(LocFormat(locMsg.c_str(), {peer->playerName.c_str()}).c_str());

      INetConnection* newConn;
      if (peer->uid < localUid && peerConnection != nullptr) {
        newConn = connector->Connect(peer->address, peer->port);
        peer->state = ENetworkPlayerState::kConnecting;
      } else {
        newConn = connector->Accept(peer->address, peer->port);
        peer->state = ENetworkPlayerState::kPending;
      }

      peer->peerConnection = newConn;
      newConn->PushReceiver(MSGTYPE_MatchLobbyBase, MSGTYPE_MatchLobbyEnd, this);
      connection->ScheduleDestroy();
    } else {
      scfa::Logf("LOBBY: connection to %s dropped, ejecting them.", peerStr.c_str());

      LuaPlus::LuaState* l = mLuaObj.GetActiveState();
      const fa::string locMsg = Loc(l, "<LOC Engine0002>%s disconnected.");
      Msg(LocFormat(locMsg.c_str(), {peer->playerName.c_str()}).c_str());

      peer->state = ENetworkPlayerState::kDisconnected;
      peersDirty = true;

      KickPeer(peer, "Disconnected");
    }
    break;
  }
  default:
    SCFA_ASSERT_UNREACHABLE("unreachable")
    break;
  }
}

/**
 * Adapts one message-receiver callback lane into `CMatchLobby::Reconnect`.
 */
void CMatchLobby::OnConnectionLost(
  [[maybe_unused]] CMessage* message,
  INetConnection* connection
)
{
  Reconnect(connection);
}

void CMatchLobby::PeerDisconnected(
  SPeer* peer
)
{
  peer->peerConnection->ScheduleDestroy();
  peer->ListUnlink();

  char idBuf[kPlayerUidBufSize]{};
  std::to_chars(idBuf, idBuf + kPlayerUidBufSize, peer->uid);

  const char* uidStr = idBuf;
  const char* nameStr = peer->playerName.c_str();
  // Passing uid first made the host look the leaver up by name, so the slot was
  // never cleared.
  CallbackStr("PeerDisconnected", &nameStr, &uidStr);

  if (peer->state == ENetworkPlayerState::kEstablished || peer->state == ENetworkPlayerState::kDisconnected) {
    peersDirty = true;
  }

  if (peerConnection == nullptr && mHasNAT) {
    CMessage msg(EMatchLobbyMsg::LOBMSG_DeletePeer);
    CMessageStream s(msg, CMessageStream::Access::kReadWrite);

    // Writing our own told every client to delete the host's peer instead.
    s.Write(peer->uid);

    BroadcastMessage(msg);
  }

  delete peer;
}

void CMatchLobby::BroadcastMessage(
  const CMessage& msg
)
{
  for (SPeer* it : peers.owners()) {
    if (it->state == ENetworkPlayerState::kEstablished) {
      it->peerConnection->Write(msg);
    }
  }
}

fa::string CMatchLobby::MakeValidPlayerName(
  fa::string joiningName,
  const int32_t uid
)
{
  static constexpr std::size_t maxLen = 24;

  const fa::string desired = joiningName;
  if (joiningName.size() > maxLen) {
    joiningName = desired.substr(0, maxLen);
  }

  int suffix = 1;
  while (true) {
    if (uid == localUid) {
      break;
    }

    if (scfa::STR_CompareNoCase(playerName.c_str(), joiningName.c_str()) == 0) {
      fa::string num = scfa::STR_Printf("%d", suffix++);
      const std::size_t keep = (num.size() < maxLen) ? (maxLen - num.size()) : 0;
      joiningName = desired.substr(0, keep) + num;
      continue;
    }

    bool conflict = false;
    for (SPeer* it : peers.owners()) {
      if (it->uid == uid) {
        continue;
      }

      if (scfa::STR_CompareNoCase(it->playerName.c_str(), joiningName.c_str()) == 0) {
        fa::string num = scfa::STR_Printf("%d", suffix++);
        const std::size_t keep = (num.size() < maxLen) ? (maxLen - num.size()) : 0;
        joiningName = desired.substr(0, keep) + num;
        conflict = true;
        break;
      }
    }

    if (conflict) {
      continue;
    }

    break;
  }

  return joiningName;
}

/**
 * Unwraps raw Lua callback context and forwards to
 * `cfunc_InternalCreateDiscoveryServiceL`.
 */
int moho::cfunc_InternalCreateDiscoveryService(
  lua_State* const luaContext
)
{
  return cfunc_InternalCreateDiscoveryServiceL(luaContext ? luaContext->stateUserData : nullptr);
}

/**
 * Validates one class argument, constructs one `CDiscoveryService`, and pushes
 * its script object back to Lua.
 */
int moho::cfunc_InternalCreateDiscoveryServiceL(
  LuaPlus::LuaState* const state
)
{
  moho::SCR_ExpectExactArgs(state, 1, kInternalCreateDiscoveryServiceHelp);

  const LuaPlus::LuaObject classObject(LuaPlus::LuaStackObject(state, 1));
  CDiscoveryService* const discoveryService = new CDiscoveryService(classObject);
  discoveryService->mLuaObj.PushStack(state);
  return 1;
}

/**
 * Publishes the global `InternalCreateDiscoveryService(...)` Lua binder.
 */
moho::CScrLuaInitForm* moho::func_InternalCreateDiscoveryService_LuaFuncDef()
{
  static CScrLuaBinder binder(
    moho::SCR_UserLuaInitSet(),
    "InternalCreateDiscoveryService",
    &moho::cfunc_InternalCreateDiscoveryService,
    nullptr,
    "<global>",
    kInternalCreateDiscoveryServiceHelp
  );
  return &binder;
}

/**
 * Unwraps raw Lua callback context and forwards to `cfunc_InternalCreateLobbyL`.
 */
int moho::cfunc_InternalCreateLobby(
  lua_State* const luaContext
)
{
  return cfunc_InternalCreateLobbyL(luaContext ? luaContext->stateUserData : nullptr);
}

/**
 * Unwraps Lua boxed userdata payload and returns the typed
 * `boost::weak_ptr<INetNATTraversalProvider>` slot.
 */
std::weak_ptr<moho::INetNATTraversalProvider>* moho::func_GetCObj_NatTraversalProvider(
  LuaPlus::LuaObject valueObject
)
{
  if (valueObject.IsTable()) {
    valueObject = valueObject.GetByName("_c_object");
  }

  const scfa::RRef userDataRef = moho::SCR_UserDataRef(valueObject);
  const scfa::RRef upcastRef = scfa::REF_UpcastPtr(userDataRef, scfa::ResolveWeakPtrINetNATTraversalProviderType());
  auto* const providerSlot = static_cast<std::weak_ptr<INetNATTraversalProvider>*>(upcastRef.mObj);
  if (providerSlot == nullptr) {
    throw std::bad_cast{};
  }
  return providerSlot;
}

/**
 * Validates and decodes one `InternalCreateLobby(...)` Lua call, resolves
 * connector/NAT lanes, constructs `CMatchLobby`, and pushes the lobby Lua object.
 */
int moho::cfunc_InternalCreateLobbyL(
  LuaPlus::LuaState* const state
)
{
  moho::SCR_ExpectExactArgs(state, 7, kInternalCreateLobbyHelp);

  const LuaPlus::LuaObject clazz(LuaPlus::LuaStackObject(state, 1));

  LuaPlus::LuaStackObject protocolArg(state, 2);
  const char* const protocolText = lua_tostring(state->m_state, 2);
  if (protocolText == nullptr) {
    LuaPlus::LuaStackObject::TypeError(&protocolArg, "string");
  }
  const ENetProtocolType protocol = NET_ProtocolFromString(protocolText ? protocolText : "");

  LuaPlus::LuaStackObject localPortArg(state, 3);
  if (lua_type(state->m_state, 3) != LUA_TNUMBER) {
    LuaPlus::LuaStackObject::TypeError(&localPortArg, "integer");
  }
  const int localPort = static_cast<int>(lua_tonumber(state->m_state, 3));

  LuaPlus::LuaStackObject maxConnectionsArg(state, 4);
  if (lua_type(state->m_state, 4) != LUA_TNUMBER) {
    LuaPlus::LuaStackObject::TypeError(&maxConnectionsArg, "integer");
  }
  const int maxConnections = static_cast<int>(lua_tonumber(state->m_state, 4));

  LuaPlus::LuaStackObject playerNameArg(state, 5);
  const char* const playerName = lua_tostring(state->m_state, 5);
  if (playerName == nullptr) {
    LuaPlus::LuaStackObject::TypeError(&playerNameArg, "string");
  }

  int uid = -1;
  if (lua_type(state->m_state, 6) != LUA_TNIL) {
    LuaPlus::LuaStackObject uidArg(state, 6);
    const char* const uidText = lua_tostring(state->m_state, 6);
    if (uidText == nullptr) {
      LuaPlus::LuaStackObject::TypeError(&uidArg, "string");
    }
    uid = std::atoi(uidText ? uidText : "");
  }

  std::weak_ptr<INetNATTraversalProvider> natTraversalProvider{};
  if (lua_type(state->m_state, 7) != LUA_TNIL) {
    const LuaPlus::LuaObject natTraversalProviderObject(LuaPlus::LuaStackObject(state, 7));
    natTraversalProvider = *func_GetCObj_NatTraversalProvider(natTraversalProviderObject);
  }

  std::weak_ptr<INetNATTraversalProvider> liveNatTraversalProvider{};
  if (!natTraversalProvider.expired()) {
    liveNatTraversalProvider = natTraversalProvider;
  }
  bool noNatTraversalProvider = (liveNatTraversalProvider.use_count() == 0);

  INetConnector* connector = nullptr;
#if SCFA_SERVER_MODE
  // Added in our engine implementation, server mode (plan WP2.12, WP2.13, WP12.1): in a server session the lobby's
  // connections are virtual, one per participant over the channel to the server
  // (remote/client/ServerRelayConnector.h), whatever protocol the lobby Lua names. The server names the participants
  // as FAF's lobby server does through launcher link (`ConnectToPeer`), so the lobby works as one with a
  // NAT-traversal provider: no `NewPeer` from its host, no connection accepted that wasn't announced, no LAN
  // discovery.
  if (INetConnector* const relay = scfa::remote::TakeServerLobbyConnector(); relay != nullptr) {
    connector = relay;
    noNatTraversalProvider = false;
  }
#endif
  if (connector != nullptr) {
    // the server session's
  } else if (protocol == ENetProtocolType::kTcp) {
    connector = NET_MakeTCPConnector(static_cast<u_short>(localPort));
  } else if (protocol == ENetProtocolType::kUdp) {
    connector = NET_MakeUDPConnector(static_cast<u_short>(localPort), liveNatTraversalProvider);
  } else {
    connector = new (std::nothrow) CNetNullConnector();
  }

  if (connector == nullptr) {
    lua_pushnil(state->m_state);
    (void)lua_gettop(state->m_state);
    return 1;
  }

  const fa::string protocolName = NET_GetProtocolName(protocol);
  const u_short gamePort = connector->GetLocalPort();
  scfa::Logf("LOBBY: Game port %d[%s] is open.", gamePort, protocolName.c_str());

  CMatchLobby* const lobby = new CMatchLobby(clazz, connector, maxConnections, noNatTraversalProvider, playerName, uid);
#if SCFA_SERVER_MODE
  if (dynamic_cast<scfa::remote::CServerRelayConnector*>(connector) != nullptr) {
    sServerSessionLobby = lobby;
  }
#endif
  lobby->mLuaObj.PushStack(state);
  return 1;
}

/**
 * Publishes the global `InternalCreateLobby(...)` Lua binder.
 */
moho::CScrLuaInitForm* moho::func_InternalCreateLobby_LuaFuncDef()
{
  static CScrLuaBinder binder(
    moho::SCR_UserLuaInitSet(),
    "InternalCreateLobby",
    &moho::cfunc_InternalCreateLobby,
    nullptr,
    "<global>",
    kInternalCreateLobbyHelp
  );
  return &binder;
}

moho::CScrLuaInitForm* moho::register_InternalCreateDiscoveryService_LuaFuncDef()
{
  return func_InternalCreateDiscoveryService_LuaFuncDef();
}

moho::CScrLuaInitForm* moho::register_InternalCreateLobby_LuaFuncDef()
{
  return func_InternalCreateLobby_LuaFuncDef();
}

/**
 * Converts raw Lua callback context into `LuaPlus::LuaState` and forwards to
 * `cfunc_CMatchLobbyDestroyL`.
 */
int moho::cfunc_CMatchLobbyDestroy(
  lua_State* const luaContext
)
{
  return cfunc_CMatchLobbyDestroyL(luaContext ? luaContext->stateUserData : nullptr);
}

/**
 * Publishes Lua binder metadata for `CMatchLobby:Destroy`.
 */
moho::CScrLuaInitForm* moho::func_CMatchLobbyDestroy_LuaFuncDef()
{
  static CScrLuaBinder binder(
    moho::SCR_UserLuaInitSet(),
    "Destroy",
    &moho::cfunc_CMatchLobbyDestroy,
    &CScrLuaMetatableFactory<CMatchLobby>::Instance(),
    "CLobby",
    kCMatchLobbyDestroyHelp
  );
  return &binder;
}

/**
 * Validates one Lua `self` arg, resolves optional `CMatchLobby*`, and deletes it
 * when present.
 */
int moho::cfunc_CMatchLobbyDestroyL(
  LuaPlus::LuaState* const state
)
{
  if (!state || !state->m_state) {
    return 0;
  }

  moho::SCR_ExpectExactArgs(state, 1, kCMatchLobbyDestroyHelp);

  LuaPlus::LuaObject lobbyObject(LuaPlus::LuaStackObject(state, 1));
  CMatchLobby* const lobby = SCR_FromLua_CMatchLobbyOpt(lobbyObject, state);
  if (lobby) {
    delete lobby;
  }

  return 0;
}

/**
 * Returns one copy of `sourceName` truncated to at most 32 bytes.
 */
[[nodiscard]] fa::string MakeValidGameName(
  const fa::string& sourceName
)
{
  return sourceName.substr(0, 32u);
}

/**
 * Validates `(self, origName)` Lua args, normalizes game name length to 32
 * bytes, and pushes the sanitized result.
 */
int moho::cfunc_CMatchLobbyMakeValidGameNameL(
  LuaPlus::LuaState* const state
)
{
  if (!state || !state->m_state) {
    return 0;
  }

  moho::SCR_ExpectExactArgs(state, 2, kCMatchLobbyMakeValidGameNameHelp);

  LuaPlus::LuaObject lobbyObject(LuaPlus::LuaStackObject(state, 1));
  (void)SCR_FromLua_CMatchLobbyOpt(lobbyObject, state);

  LuaPlus::LuaStackObject originalNameArg(state, 2);
  const char* const originalNameText = lua_tostring(state->m_state, 2);
  if (originalNameText == nullptr) {
    LuaPlus::LuaStackObject::TypeError(&originalNameArg, "string");
  }

  const fa::string validName = MakeValidGameName(fa::string(originalNameText ? originalNameText : ""));
  lua_pushstring(state->m_state, validName.c_str());
  return 1;
}

/**
 * Converts raw Lua callback context into `LuaPlus::LuaState` and forwards to
 * `cfunc_CMatchLobbyMakeValidGameNameL`.
 */
int moho::cfunc_CMatchLobbyMakeValidGameName(
  lua_State* const luaContext
)
{
  return cfunc_CMatchLobbyMakeValidGameNameL(luaContext ? luaContext->stateUserData : nullptr);
}

/**
 * Publishes Lua binder metadata for `CMatchLobby:MakeValidGameName`.
 */
moho::CScrLuaInitForm* moho::func_CMatchLobbyMakeValidGameName_LuaFuncDef()
{
  static CScrLuaBinder binder(
    moho::SCR_UserLuaInitSet(),
    "MakeValidGameName",
    &moho::cfunc_CMatchLobbyMakeValidGameName,
    &CScrLuaMetatableFactory<CMatchLobby>::Instance(),
    "CLobby",
    kCMatchLobbyMakeValidGameNameHelp
  );
  return &binder;
}

/**
 * Converts raw Lua callback context into `LuaPlus::LuaState` and forwards to
 * `cfunc_CMatchLobbyMakeValidPlayerNameL`.
 */
int moho::cfunc_CMatchLobbyMakeValidPlayerName(
  lua_State* const luaContext
)
{
  return cfunc_CMatchLobbyMakeValidPlayerNameL(luaContext ? luaContext->stateUserData : nullptr);
}

/**
 * Validates `(self, uid, name)` Lua args, normalizes the requested name via
 * `CMatchLobby::MakeValidPlayerName`, and pushes the sanitized result.
 */
int moho::cfunc_CMatchLobbyMakeValidPlayerNameL(
  LuaPlus::LuaState* const state
)
{
  moho::SCR_ExpectExactArgs(state, 3, kCMatchLobbyMakeValidPlayerNameHelp);

  LuaPlus::LuaObject lobbyObject(LuaPlus::LuaStackObject(state, 1));
  CMatchLobby* const lobby = SCR_FromLua_CMatchLobbyOpt(lobbyObject, state);

  LuaPlus::LuaStackObject uidArg(state, 2);
  const char* const uidText = lua_tostring(state->m_state, 2);
  if (uidText == nullptr) {
    LuaPlus::LuaStackObject::TypeError(&uidArg, "string");
  }
  const int32_t uid = std::atoi(uidText ? uidText : "");

  LuaPlus::LuaStackObject nameArg(state, 3);
  const char* const nameText = lua_tostring(state->m_state, 3);
  if (nameText == nullptr) {
    LuaPlus::LuaStackObject::TypeError(&nameArg, "string");
  }

  const fa::string requestedName{nameText ? nameText : ""};
  const fa::string validName = lobby->MakeValidPlayerName(requestedName, uid);
  lua_pushstring(state->m_state, validName.c_str());
  return 1;
}

/**
 * Publishes Lua binder metadata for `CMatchLobby:MakeValidPlayerName`.
 */
moho::CScrLuaInitForm* moho::func_CMatchLobbyMakeValidPlayerName_LuaFuncDef()
{
  static CScrLuaBinder binder(
    moho::SCR_UserLuaInitSet(),
    "MakeValidPlayerName",
    &moho::cfunc_CMatchLobbyMakeValidPlayerName,
    &CScrLuaMetatableFactory<CMatchLobby>::Instance(),
    "CLobby",
    kCMatchLobbyMakeValidPlayerNameHelp
  );
  return &binder;
}

/**
 * Converts raw Lua callback context into `LuaPlus::LuaState` and forwards to
 * `cfunc_CMatchLobbyHostGameL`.
 */
int moho::cfunc_CMatchLobbyHostGame(
  lua_State* const luaContext
)
{
  return cfunc_CMatchLobbyHostGameL(luaContext ? luaContext->stateUserData : nullptr);
}

/**
 * Validates one Lua `self` arg and dispatches `CMatchLobby::HostGame`.
 */
int moho::cfunc_CMatchLobbyHostGameL(
  LuaPlus::LuaState* const state
)
{
  moho::SCR_ExpectExactArgs(state, 1, kCMatchLobbyHostGameHelp);

  LuaPlus::LuaObject lobbyObject(LuaPlus::LuaStackObject(state, 1));
  CMatchLobby* const lobby = SCR_FromLua_CMatchLobby(lobbyObject, state);
  lobby->HostGame();
  return 0;
}

/**
 * Publishes Lua binder metadata for `CMatchLobby:HostGame`.
 */
moho::CScrLuaInitForm* moho::func_CMatchLobbyHostGame_LuaFuncDef()
{
  static CScrLuaBinder binder(
    moho::SCR_UserLuaInitSet(),
    "HostGame",
    &moho::cfunc_CMatchLobbyHostGame,
    &CScrLuaMetatableFactory<CMatchLobby>::Instance(),
    "CLobby",
    kCMatchLobbyHostGameHelp
  );
  return &binder;
}

/**
 * Converts raw Lua callback context into `LuaPlus::LuaState` and forwards to
 * `cfunc_CMatchLobbyJoinGameL`.
 */
int moho::cfunc_CMatchLobbyJoinGame(
  lua_State* const luaContext
)
{
  return cfunc_CMatchLobbyJoinGameL(luaContext ? luaContext->stateUserData : nullptr);
}

/**
 * Validates `(self,address,nameOrNil,uidOrNil)`, resolves host endpoint,
 * and dispatches `CMatchLobby::JoinGame`.
 */
int moho::cfunc_CMatchLobbyJoinGameL(
  LuaPlus::LuaState* const state
)
{
  moho::SCR_ExpectExactArgs(state, 4, kCMatchLobbyJoinGameHelp);

  LuaPlus::LuaObject lobbyObject(LuaPlus::LuaStackObject(state, 1));
  CMatchLobby* const lobby = SCR_FromLua_CMatchLobby(lobbyObject, state);

  const char* remotePlayerName = nullptr;
  if (lua_type(state->m_state, 3) != LUA_TNIL) {
    LuaPlus::LuaStackObject remoteNameArg(state, 3);
    remotePlayerName = lua_tostring(state->m_state, 3);
    if (remotePlayerName == nullptr) {
      LuaPlus::LuaStackObject::TypeError(&remoteNameArg, "string");
    }
  }

  int remotePlayerUid = -1;
  if (lua_type(state->m_state, 4) != LUA_TNIL) {
    LuaPlus::LuaStackObject remoteUidArg(state, 4);
    const char* const remoteUidText = lua_tostring(state->m_state, 4);
    if (remoteUidText == nullptr) {
      LuaPlus::LuaStackObject::TypeError(&remoteUidArg, "string");
    }
    remotePlayerUid = std::atoi(remoteUidText ? remoteUidText : "");
  }

  LuaPlus::LuaStackObject addressArg(state, 2);
  const char* const addressText = lua_tostring(state->m_state, 2);
  if (addressText == nullptr) {
    LuaPlus::LuaStackObject::TypeError(&addressArg, "string");
  }

  u_long hostAddress = 0;
  u_short hostPort = 0;
  if (!NET_GetAddrInfo(addressText, 0, false, hostAddress, hostPort) || hostPort == 0) {
    LuaPlus::LuaState::Error(state, "Could not resolve %s", addressText ? addressText : "");
  }

  lobby->JoinGame(hostAddress, hostPort, remotePlayerName, remotePlayerUid);
  return 0;
}

/**
 * Publishes Lua binder metadata for `CMatchLobby:JoinGame`.
 */
moho::CScrLuaInitForm* moho::func_CMatchLobbyJoinGame_LuaFuncDef()
{
  static CScrLuaBinder binder(
    moho::SCR_UserLuaInitSet(),
    "JoinGame",
    &moho::cfunc_CMatchLobbyJoinGame,
    &CScrLuaMetatableFactory<CMatchLobby>::Instance(),
    "CLobby",
    kCMatchLobbyJoinGameHelp
  );
  return &binder;
}

/**
 * Converts raw Lua callback context into `LuaPlus::LuaState` and forwards to
 * `cfunc_CMatchLobbyBroadcastDataL`.
 */
int moho::cfunc_CMatchLobbyBroadcastData(
  lua_State* const luaContext
)
{
  return cfunc_CMatchLobbyBroadcastDataL(luaContext ? luaContext->stateUserData : nullptr);
}

/**
 * Validates `(self,table)` and dispatches `CMatchLobby::BroadcastScriptData`.
 */
int moho::cfunc_CMatchLobbyBroadcastDataL(
  LuaPlus::LuaState* const state
)
{
  moho::SCR_ExpectExactArgs(state, 2, kCMatchLobbyBroadcastDataHelp);

  LuaPlus::LuaObject lobbyObject(LuaPlus::LuaStackObject(state, 1));
  CMatchLobby* const lobby = SCR_FromLua_CMatchLobby(lobbyObject, state);

  if (lua_type(state->m_state, 2) != LUA_TNIL) {
    LuaPlus::LuaObject scriptDataObject(LuaPlus::LuaStackObject(state, 2));
    lobby->BroadcastScriptData(scriptDataObject);
  }

  return 0;
}

/**
 * Publishes Lua binder metadata for `CMatchLobby:BroadcastData`.
 */
moho::CScrLuaInitForm* moho::func_CMatchLobbyBroadcastData_LuaFuncDef()
{
  static CScrLuaBinder binder(
    moho::SCR_UserLuaInitSet(),
    "BroadcastData",
    &moho::cfunc_CMatchLobbyBroadcastData,
    &CScrLuaMetatableFactory<CMatchLobby>::Instance(),
    "CLobby",
    kCMatchLobbyBroadcastDataHelp
  );
  return &binder;
}

/**
 * Converts raw Lua callback context into `LuaPlus::LuaState` and forwards to
 * `cfunc_CMatchLobbySendDataL`.
 */
int moho::cfunc_CMatchLobbySendData(
  lua_State* const luaContext
)
{
  return cfunc_CMatchLobbySendDataL(luaContext ? luaContext->stateUserData : nullptr);
}

/**
 * Validates `(self, targetId, table)` Lua args and dispatches one direct lobby
 * script-data message.
 */
int moho::cfunc_CMatchLobbySendDataL(
  LuaPlus::LuaState* const state
)
{
  moho::SCR_ExpectExactArgs(state, 3, kCMatchLobbySendDataHelp);

  LuaPlus::LuaObject lobbyObject(LuaPlus::LuaStackObject(state, 1));
  CMatchLobby* const lobby = SCR_FromLua_CMatchLobby(lobbyObject, state);

  LuaPlus::LuaObject scriptDataObject(LuaPlus::LuaStackObject(state, 3));

  LuaPlus::LuaStackObject targetIdArg(state, 2);
  const char* const targetIdText = lua_tostring(state->m_state, 2);
  if (targetIdText == nullptr) {
    LuaPlus::LuaStackObject::TypeError(&targetIdArg, "string");
  }
  const int32_t targetId = std::atoi(targetIdText ? targetIdText : "");

  lobby->SendScriptData(targetId, scriptDataObject);
  return 0;
}

/**
 * Publishes Lua binder metadata for `CMatchLobby:SendData`.
 */
moho::CScrLuaInitForm* moho::func_CMatchLobbySendData_LuaFuncDef()
{
  static CScrLuaBinder binder(
    moho::SCR_UserLuaInitSet(),
    "SendData",
    &moho::cfunc_CMatchLobbySendData,
    &CScrLuaMetatableFactory<CMatchLobby>::Instance(),
    "CLobby",
    kCMatchLobbySendDataHelp
  );
  return &binder;
}

/**
 * Added in our engine implementation: a peer's Lua table (`SPeer::ToLua`) with `features`, the names of what the player
 * announced in the lobby (PeerFeatures.h: `features.LobbyConnectionTest == true`).
 */
[[nodiscard]] static LuaPlus::LuaObject PeerAsLua(
  const CMatchLobby& lobby,
  LuaPlus::LuaState* const state,
  SPeer* const peer
)
{
  LuaPlus::LuaObject info = SPeer::ToLua(state, peer);
  const std::uint64_t mask = lobby.mPeerFeatures->AnnouncedMask(peer->uid);
  if (mask == 0u) {
    return info;
  }
  LuaPlus::LuaObject features;
  features.AssignNewTable(state, 0, 0);
  for (unsigned bit = 0; bit < 64u; ++bit) {
    if ((mask & (std::uint64_t{1} << bit)) == 0u) {
      continue;
    }
    if (const char* const name = PeerFeatureName(static_cast<EPeerFeature>(bit))) {
      features.SetBoolean(name, true);
    }
  }
  info.SetObject("features", features);
  return info;
}

/**
 * Returns one Lua peer table for matching uid, or `nil` when no peer matches.
 */
[[nodiscard]] static LuaPlus::LuaObject LookupPeerByUidAsLua(
  const int32_t uid,
  CMatchLobby* const lobby,
  LuaPlus::LuaState* const state
)
{
  for (SPeer* peer : lobby->peers.owners()) {
    if (peer->uid == uid) {
      return PeerAsLua(*lobby, state, peer);
    }
  }

  LuaPlus::LuaObject nilObject;
  nilObject.AssignNil(state);
  return nilObject;
}

/**
 * Converts raw Lua callback context into `LuaPlus::LuaState` and forwards to
 * `cfunc_CMatchLobbyGetPeersL`.
 */
int moho::cfunc_CMatchLobbyGetPeers(
  lua_State* const luaContext
)
{
  return cfunc_CMatchLobbyGetPeersL(luaContext ? luaContext->stateUserData : nullptr);
}

/**
 * Publishes Lua binder metadata for `CMatchLobby:GetPeers`.
 */
moho::CScrLuaInitForm* moho::func_CMatchLobbyGetPeers_LuaFuncDef()
{
  static CScrLuaBinder binder(
    moho::SCR_UserLuaInitSet(),
    "GetPeers",
    &moho::cfunc_CMatchLobbyGetPeers,
    &CScrLuaMetatableFactory<CMatchLobby>::Instance(),
    "CLobby",
    kCMatchLobbyGetPeersHelp
  );
  return &binder;
}

/**
 * Validates one Lua `self` arg and returns one table containing all peers.
 */
int moho::cfunc_CMatchLobbyGetPeersL(
  LuaPlus::LuaState* const state
)
{
  moho::SCR_ExpectExactArgs(state, 1, kCMatchLobbyGetPeersHelp);

  LuaPlus::LuaObject lobbyObject(LuaPlus::LuaStackObject(state, 1));
  CMatchLobby* const lobby = SCR_FromLua_CMatchLobby(lobbyObject, state);

  LuaPlus::LuaObject peersTable = lobby->GetPeers(state);
  peersTable.PushStack(state);
  return 1;
}

/**
 * Converts raw Lua callback context into `LuaPlus::LuaState` and forwards to
 * `cfunc_CMatchLobbyGetPeerL`.
 */
int moho::cfunc_CMatchLobbyGetPeer(
  lua_State* const luaContext
)
{
  return cfunc_CMatchLobbyGetPeerL(luaContext ? luaContext->stateUserData : nullptr);
}

/**
 * Publishes Lua binder metadata for `CMatchLobby:GetPeer`.
 */
moho::CScrLuaInitForm* moho::func_CMatchLobbyGetPeer_LuaFuncDef()
{
  static CScrLuaBinder binder(
    moho::SCR_UserLuaInitSet(),
    "GetPeer",
    &moho::cfunc_CMatchLobbyGetPeer,
    &CScrLuaMetatableFactory<CMatchLobby>::Instance(),
    "CLobby",
    kCMatchLobbyGetPeerHelp
  );
  return &binder;
}

/**
 * Validates `(self, uid)` and returns one peer table or `nil`.
 */
int moho::cfunc_CMatchLobbyGetPeerL(
  LuaPlus::LuaState* const state
)
{
  moho::SCR_ExpectExactArgs(state, 2, kCMatchLobbyGetPeerHelp);

  LuaPlus::LuaObject lobbyObject(LuaPlus::LuaStackObject(state, 1));
  CMatchLobby* const lobby = SCR_FromLua_CMatchLobby(lobbyObject, state);

  LuaPlus::LuaStackObject uidArg(state, 2);
  const char* const uidText = lua_tostring(state->m_state, 2);
  if (uidText == nullptr) {
    LuaPlus::LuaStackObject::TypeError(&uidArg, "string");
  }
  const int32_t uid = std::atoi(uidText ? uidText : "");

  LuaPlus::LuaObject peerObject = LookupPeerByUidAsLua(uid, lobby, state);
  peerObject.PushStack(state);
  return 1;
}

/**
 * Converts raw Lua callback context into `LuaPlus::LuaState` and forwards to
 * `cfunc_CMatchLobbyGetLocalPlayerNameL`.
 */
int moho::cfunc_CMatchLobbyGetLocalPlayerName(
  lua_State* const luaContext
)
{
  return cfunc_CMatchLobbyGetLocalPlayerNameL(luaContext ? luaContext->stateUserData : nullptr);
}

/**
 * Publishes Lua binder metadata for `CMatchLobby:GetLocalPlayerName`.
 */
moho::CScrLuaInitForm* moho::func_CMatchLobbyGetLocalPlayerName_LuaFuncDef()
{
  static CScrLuaBinder binder(
    moho::SCR_UserLuaInitSet(),
    "GetLocalPlayerName",
    &moho::cfunc_CMatchLobbyGetLocalPlayerName,
    &CScrLuaMetatableFactory<CMatchLobby>::Instance(),
    "CLobby",
    kCMatchLobbyGetLocalPlayerNameHelp
  );
  return &binder;
}

/**
 * Validates one Lua `self` arg and returns local player name text.
 */
int moho::cfunc_CMatchLobbyGetLocalPlayerNameL(
  LuaPlus::LuaState* const state
)
{
  moho::SCR_ExpectExactArgs(state, 1, kCMatchLobbyGetLocalPlayerNameHelp);

  LuaPlus::LuaObject lobbyObject(LuaPlus::LuaStackObject(state, 1));
  const CMatchLobby* const lobby = SCR_FromLua_CMatchLobby(lobbyObject, state);
  lua_pushstring(state->m_state, lobby->playerName.c_str());
  (void)lua_gettop(state->m_state);
  return 1;
}

/**
 * Converts raw Lua callback context into `LuaPlus::LuaState` and forwards to
 * `cfunc_CMatchLobbyGetLocalPlayerIDL`.
 */
int moho::cfunc_CMatchLobbyGetLocalPlayerID(
  lua_State* const luaContext
)
{
  return cfunc_CMatchLobbyGetLocalPlayerIDL(luaContext ? luaContext->stateUserData : nullptr);
}

/**
 * Publishes Lua binder metadata for `CMatchLobby:GetLocalPlayerID`.
 */
moho::CScrLuaInitForm* moho::func_CMatchLobbyGetLocalPlayerID_LuaFuncDef()
{
  static CScrLuaBinder binder(
    moho::SCR_UserLuaInitSet(),
    "GetLocalPlayerID",
    &moho::cfunc_CMatchLobbyGetLocalPlayerID,
    &CScrLuaMetatableFactory<CMatchLobby>::Instance(),
    "CLobby",
    kCMatchLobbyGetLocalPlayerIdHelp
  );
  return &binder;
}

/**
 * Validates one Lua `self` arg and returns local uid as text.
 */
int moho::cfunc_CMatchLobbyGetLocalPlayerIDL(
  LuaPlus::LuaState* const state
)
{
  moho::SCR_ExpectExactArgs(state, 1, kCMatchLobbyGetLocalPlayerIdHelp);

  LuaPlus::LuaObject lobbyObject(LuaPlus::LuaStackObject(state, 1));
  const CMatchLobby* const lobby = SCR_FromLua_CMatchLobby(lobbyObject, state);

  char uidBuffer[kPlayerUidBufSize]{};
  const auto toCharsResult = std::to_chars(uidBuffer, uidBuffer + kPlayerUidBufSize - 1, lobby->localUid);
  *toCharsResult.ptr = '\0';
  lua_pushstring(state->m_state, uidBuffer);
  (void)lua_gettop(state->m_state);
  return 1;
}

/**
 * Converts raw Lua callback context into `LuaPlus::LuaState` and forwards to
 * `cfunc_CMatchLobbyIsHostL`.
 */
int moho::cfunc_CMatchLobbyIsHost(
  lua_State* const luaContext
)
{
  return cfunc_CMatchLobbyIsHostL(luaContext ? luaContext->stateUserData : nullptr);
}

/**
 * Publishes Lua binder metadata for `CMatchLobby:IsHost`.
 */
moho::CScrLuaInitForm* moho::func_CMatchLobbyIsHost_LuaFuncDef()
{
  static CScrLuaBinder binder(
    moho::SCR_UserLuaInitSet(),
    "IsHost",
    &moho::cfunc_CMatchLobbyIsHost,
    &CScrLuaMetatableFactory<CMatchLobby>::Instance(),
    "CLobby",
    kCMatchLobbyIsHostHelp
  );
  return &binder;
}

/**
 * Validates one Lua `self` arg and returns whether no host connection is bound.
 */
int moho::cfunc_CMatchLobbyIsHostL(
  LuaPlus::LuaState* const state
)
{
  moho::SCR_ExpectExactArgs(state, 1, kCMatchLobbyIsHostHelp);

  LuaPlus::LuaObject lobbyObject(LuaPlus::LuaStackObject(state, 1));
  const CMatchLobby* const lobby = SCR_FromLua_CMatchLobby(lobbyObject, state);
  lua_pushboolean(state->m_state, lobby->peerConnection == nullptr);
  (void)lua_gettop(state->m_state);
  return 1;
}

/**
 * Converts raw Lua callback context into `LuaPlus::LuaState` and forwards to
 * `cfunc_CMatchLobbyGetLocalPortL`.
 */
int moho::cfunc_CMatchLobbyGetLocalPort(
  lua_State* const luaContext
)
{
  return cfunc_CMatchLobbyGetLocalPortL(luaContext ? luaContext->stateUserData : nullptr);
}

/**
 * Publishes Lua binder metadata for `CMatchLobby:GetLocalPort`.
 */
moho::CScrLuaInitForm* moho::func_CMatchLobbyGetLocalPort_LuaFuncDef()
{
  static CScrLuaBinder binder(
    moho::SCR_UserLuaInitSet(),
    "GetLocalPort",
    &moho::cfunc_CMatchLobbyGetLocalPort,
    &CScrLuaMetatableFactory<CMatchLobby>::Instance(),
    "CLobby",
    kCMatchLobbyGetLocalPortHelp
  );
  return &binder;
}

/**
 * Validates one Lua `self` arg and returns local connector port or `nil`.
 */
int moho::cfunc_CMatchLobbyGetLocalPortL(
  LuaPlus::LuaState* const state
)
{
  moho::SCR_ExpectExactArgs(state, 1, kCMatchLobbyGetLocalPortHelp);

  LuaPlus::LuaObject lobbyObject(LuaPlus::LuaStackObject(state, 1));
  const CMatchLobby* const lobby = SCR_FromLua_CMatchLobby(lobbyObject, state);
  if (lobby->connector == nullptr) {
    lua_pushnil(state->m_state);
    (void)lua_gettop(state->m_state);
    return 1;
  }

  const u_short localPort = lobby->connector->GetLocalPort();
  if (localPort == static_cast<u_short>(-1)) {
    lua_pushnil(state->m_state);
    (void)lua_gettop(state->m_state);
    return 1;
  }

  lua_pushnumber(state->m_state, static_cast<float>(localPort));
  (void)lua_gettop(state->m_state);
  return 1;
}

/**
 * Converts raw Lua callback context into `LuaPlus::LuaState` and forwards to
 * `cfunc_CMatchLobbyEjectPeerL`.
 */
int moho::cfunc_CMatchLobbyEjectPeer(
  lua_State* const luaContext
)
{
  return cfunc_CMatchLobbyEjectPeerL(luaContext ? luaContext->stateUserData : nullptr);
}

/**
 * Validates `(self, targetId, reason)` Lua args and ejects one peer by uid.
 */
int moho::cfunc_CMatchLobbyEjectPeerL(
  LuaPlus::LuaState* const state
)
{
  moho::SCR_ExpectExactArgs(state, 3, kCMatchLobbyEjectPeerHelp);

  LuaPlus::LuaObject lobbyObject(LuaPlus::LuaStackObject(state, 1));
  CMatchLobby* const lobby = SCR_FromLua_CMatchLobby(lobbyObject, state);

  LuaPlus::LuaStackObject reasonArg(state, 3);
  const char* const reasonText = lua_tostring(state->m_state, 3);
  if (reasonText == nullptr) {
    LuaPlus::LuaStackObject::TypeError(&reasonArg, "string");
  }

  LuaPlus::LuaStackObject targetIdArg(state, 2);
  const char* const targetIdText = lua_tostring(state->m_state, 2);
  if (targetIdText == nullptr) {
    LuaPlus::LuaStackObject::TypeError(&targetIdArg, "string");
  }
  const int32_t targetId = std::atoi(targetIdText ? targetIdText : "");

  lobby->EjectPeer(targetId, reasonText ? reasonText : "");
  return 0;
}

/**
 * Publishes Lua binder metadata for `CMatchLobby:EjectPeer`.
 */
moho::CScrLuaInitForm* moho::func_CMatchLobbyEjectPeer_LuaFuncDef()
{
  static CScrLuaBinder binder(
    moho::SCR_UserLuaInitSet(),
    "EjectPeer",
    &moho::cfunc_CMatchLobbyEjectPeer,
    &CScrLuaMetatableFactory<CMatchLobby>::Instance(),
    "CLobby",
    kCMatchLobbyEjectPeerHelp
  );
  return &binder;
}

/**
 * Converts raw Lua callback context into `LuaPlus::LuaState` and forwards to
 * `cfunc_CMatchLobbyConnectToPeerL`.
 */
int moho::cfunc_CMatchLobbyConnectToPeer(
  lua_State* const luaContext
)
{
  return cfunc_CMatchLobbyConnectToPeerL(luaContext ? luaContext->stateUserData : nullptr);
}

/**
 * Publishes Lua binder metadata for `CMatchLobby:ConnectToPeer`.
 */
moho::CScrLuaInitForm* moho::func_CMatchLobbyConnectToPeer_LuaFuncDef()
{
  static CScrLuaBinder binder(
    moho::SCR_UserLuaInitSet(),
    "ConnectToPeer",
    &moho::cfunc_CMatchLobbyConnectToPeer,
    &CScrLuaMetatableFactory<CMatchLobby>::Instance(),
    "CLobby",
    kCMatchLobbyConnectToPeerHelp
  );
  return &binder;
}

/**
 * Validates `(self,address,name,uid)`, resolves endpoint, and dispatches
 * `CMatchLobby::ConnectToPeer`.
 */
int moho::cfunc_CMatchLobbyConnectToPeerL(
  LuaPlus::LuaState* const state
)
{
  moho::SCR_ExpectExactArgs(state, 4, kCMatchLobbyConnectToPeerHelp);

  LuaPlus::LuaObject lobbyObject(LuaPlus::LuaStackObject(state, 1));
  CMatchLobby* const lobby = SCR_FromLua_CMatchLobby(lobbyObject, state);

  LuaPlus::LuaStackObject addressArg(state, 2);
  const char* const addressText = lua_tostring(state->m_state, 2);
  if (addressText == nullptr) {
    LuaPlus::LuaStackObject::TypeError(&addressArg, "string");
  }

  u_long address = 0;
  u_short port = 0;
  if (!NET_GetAddrInfo(addressText, 0, false, address, port) || port == 0) {
    LuaPlus::LuaState::Error(state, "Bad peer address \"%s\"", addressText ? addressText : "");
  }

  LuaPlus::LuaStackObject nameArg(state, 3);
  const char* const nameText = lua_tostring(state->m_state, 3);
  if (nameText == nullptr) {
    LuaPlus::LuaStackObject::TypeError(&nameArg, "string");
  }

  LuaPlus::LuaStackObject uidArg(state, 4);
  const char* const uidText = lua_tostring(state->m_state, 4);
  if (uidText == nullptr) {
    LuaPlus::LuaStackObject::TypeError(&uidArg, "string");
  }
  const int32_t uid = std::atoi(uidText ? uidText : "");

  lobby->ConnectToPeer(address, port, fa::string(nameText ? nameText : ""), uid);
  return 0;
}

/**
 * Converts raw Lua callback context into `LuaPlus::LuaState` and forwards to
 * `cfunc_CMatchLobbyDisconnectFromPeerL`.
 */
int moho::cfunc_CMatchLobbyDisconnectFromPeer(
  lua_State* const luaContext
)
{
  return cfunc_CMatchLobbyDisconnectFromPeerL(luaContext ? luaContext->stateUserData : nullptr);
}

/**
 * Validates `(self, uid)` Lua args and disconnects one peer by uid.
 */
int moho::cfunc_CMatchLobbyDisconnectFromPeerL(
  LuaPlus::LuaState* const state
)
{
  moho::SCR_ExpectExactArgs(state, 2, kCMatchLobbyDisconnectFromPeerHelp);

  LuaPlus::LuaObject lobbyObject(LuaPlus::LuaStackObject(state, 1));
  CMatchLobby* const lobby = SCR_FromLua_CMatchLobby(lobbyObject, state);

  LuaPlus::LuaStackObject peerUidArg(state, 2);
  const char* const peerUidText = lua_tostring(state->m_state, 2);
  if (peerUidText == nullptr) {
    LuaPlus::LuaStackObject::TypeError(&peerUidArg, "string");
  }
  const int32_t peerUid = std::atoi(peerUidText ? peerUidText : "");

  lobby->DisconnectFromPeer(peerUid);
  return 0;
}

/**
 * Publishes Lua binder metadata for `CMatchLobby:DisconnectFromPeer`.
 */
moho::CScrLuaInitForm* moho::func_CMatchLobbyDisconnectFromPeer_LuaFuncDef()
{
  static CScrLuaBinder binder(
    moho::SCR_UserLuaInitSet(),
    "DisconnectFromPeer",
    &moho::cfunc_CMatchLobbyDisconnectFromPeer,
    &CScrLuaMetatableFactory<CMatchLobby>::Instance(),
    "CLobby",
    kCMatchLobbyDisconnectFromPeerHelp
  );
  return &binder;
}

/**
 * Converts raw Lua callback context into `LuaPlus::LuaState` and forwards to
 * `cfunc_CMatchLobbyLaunchGameL`.
 */
int moho::cfunc_CMatchLobbyLaunchGame(
  lua_State* const luaContext
)
{
  return cfunc_CMatchLobbyLaunchGameL(luaContext ? luaContext->stateUserData : nullptr);
}

/**
 * Validates `(self,gameConfig)` and dispatches one launch-game request.
 */
int moho::cfunc_CMatchLobbyLaunchGameL(
  LuaPlus::LuaState* const state
)
{
  moho::SCR_ExpectExactArgs(state, 2, kCMatchLobbyLaunchGameHelp);

  LuaPlus::LuaObject lobbyObject(LuaPlus::LuaStackObject(state, 1));
  CMatchLobby* const lobby = SCR_FromLua_CMatchLobby(lobbyObject, state);

  LuaPlus::LuaObject gameConfigObject(LuaPlus::LuaStackObject(state, 2));
  lobby->LaunchGame(gameConfigObject);
  return 1;
}

/**
 * Publishes Lua binder metadata for `CMatchLobby:LaunchGame`.
 */
moho::CScrLuaInitForm* moho::func_CMatchLobbyLaunchGame_LuaFuncDef()
{
  static CScrLuaBinder binder(
    moho::SCR_UserLuaInitSet(),
    "LaunchGame",
    &moho::cfunc_CMatchLobbyLaunchGame,
    &CScrLuaMetatableFactory<CMatchLobby>::Instance(),
    "CLobby",
    kCMatchLobbyLaunchGameHelp
  );
  return &binder;
}

/**
 * Converts raw Lua callback context into `LuaPlus::LuaState` and forwards to
 * `cfunc_CMatchLobbyDebugDumpL`.
 */
int moho::cfunc_CMatchLobbyDebugDump(
  lua_State* const luaContext
)
{
  return cfunc_CMatchLobbyDebugDumpL(luaContext ? luaContext->stateUserData : nullptr);
}

/**
 * Validates one Lua `self` arg and dispatches `CMatchLobby::DebugDump`.
 */
int moho::cfunc_CMatchLobbyDebugDumpL(
  LuaPlus::LuaState* const state
)
{
  moho::SCR_ExpectExactArgs(state, 1, kCMatchLobbyDebugDumpHelp);

  LuaPlus::LuaObject lobbyObject(LuaPlus::LuaStackObject(state, 1));
  CMatchLobby* const lobby = SCR_FromLua_CMatchLobby(lobbyObject, state);
  lobby->DebugDump();
  return 0;
}

/**
 * Publishes Lua binder metadata for `CMatchLobby:DebugDump`.
 */
moho::CScrLuaInitForm* moho::func_CMatchLobbyDebugDump_LuaFuncDef()
{
  static CScrLuaBinder binder(
    moho::SCR_UserLuaInitSet(),
    "DebugDump",
    &moho::cfunc_CMatchLobbyDebugDump,
    &CScrLuaMetatableFactory<CMatchLobby>::Instance(),
    "CLobby",
    kCMatchLobbyDebugDumpHelp
  );
  return &binder;
}

/**
 * Validates one Lua `ipaddr` string, resolves host:port through `NET_GetAddrInfo`,
 * and returns either `"A.B.C.D:port"` or `nil`.
 */
int moho::cfunc_ValidateIPAddressL(
  LuaPlus::LuaState* const state
)
{
  moho::SCR_ExpectExactArgs(state, 1, kValidateIPAddressHelp);

  LuaPlus::LuaStackObject ipAddressArg(state, 1);
  const char* const ipAddressText = lua_tostring(state->m_state, 1);
  if (ipAddressText == nullptr) {
    LuaPlus::LuaStackObject::TypeError(&ipAddressArg, "string");
  }

  u_long address = 0;
  u_short port = 0;
  if (NET_GetAddrInfo(ipAddressText, 0, false, address, port)) {
    const fa::string host = NET_GetDottedOctetFromUInt32(address);
    const fa::string hostAndPort = scfa::STR_Printf("%s:%d", host.c_str(), static_cast<int>(port));
    lua_pushstring(state->m_state, hostAndPort.c_str());
    (void)lua_gettop(state->m_state);
  } else {
    lua_pushnil(state->m_state);
    (void)lua_gettop(state->m_state);
  }

  return 1;
}

/**
 * Converts raw Lua callback context into `LuaPlus::LuaState` and forwards
 * to `cfunc_ValidateIPAddressL`.
 */
int moho::cfunc_ValidateIPAddress(
  lua_State* const luaContext
)
{
  return cfunc_ValidateIPAddressL(luaContext ? luaContext->stateUserData : nullptr);
}

/**
 * Publishes the global Lua binder definition for `ValidateIPAddress`.
 */
moho::CScrLuaInitForm* moho::func_ValidateIPAddress_LuaFuncDef()
{
  static CScrLuaBinder binder(
    moho::SCR_UserLuaInitSet(),
    "ValidateIPAddress",
    &moho::cfunc_ValidateIPAddress,
    nullptr,
    "<global>",
    kValidateIPAddressHelp
  );
  return &binder;
}

void CMatchLobby::Msg(
  scfa::StrArg msg
)
{
  CallbackStr("SystemMessage", &msg);
}

void CMatchLobby::Msgf(
  const char* fmt,
  ...
)
{
  va_list va;
  va_start(va, fmt);
  const fa::string msg = scfa::STR_Va(fmt, va);
  va_end(va);

  const char* str = msg.c_str();
  CallbackStr("SystemMessage", &str);
}

/**
 * A `RunScript` instantiation: calls `self:ConnectionToHostEstablished( localPeerUid, newLocalName, hostPeerUid)` under
 * the weak guard; a script error is reported through LogScriptWarning (runtime_error).
 */
void CMatchLobby::ProcessConnectionToHostEstablished(
  const char** localPeerUidBuf,
  const char** newLocalNameBuf,
  const char** hostPeerUidBuf
)
{
  const char* const localPeerUid = (localPeerUidBuf && *localPeerUidBuf) ? *localPeerUidBuf : "";
  const char* const newLocalName = (newLocalNameBuf && *newLocalNameBuf) ? *newLocalNameBuf : "";
  const char* const hostPeerUid = (hostPeerUidBuf && *hostPeerUidBuf) ? *hostPeerUidBuf : "";
  (void)RunScript("ConnectionToHostEstablished", localPeerUid, newLocalName, hostPeerUid);
}

/**
 * A `RunScript` instantiation: calls `self:Ejected("KickedByHost")`; a script
 * error is reported through LogScriptWarning (runtime_error).
 */
void CMatchLobby::ProcessEjected()
{
  (void)RunScript("Ejected", "KickedByHost");
}

void CMatchLobby::ConnectToPeer(
  const u_long address,
  const u_short port,
  const fa::string& name,
  const int32_t uid
)
{
  for (SPeer* it : peers.owners()) {
    if (it->uid == uid) {
      const fa::string msg = scfa::STR_Printf("Attempting to add peer uid=%d a second time", uid);
      throw std::runtime_error(msg.c_str());
    }
  }

  if (uid == localUid) {
    const fa::string msg = scfa::STR_Printf("Attempting to add peer uid=%d, but that is ourselves.", uid);
    throw std::runtime_error(msg.c_str());
  }

  const fa::vector<fa::string> ignoreNames = BuildLobbyIgnoreNameList(GetIgnoreNamesSeparators());
  if (!ignoreNames.empty() && IsPeerNameInIgnoreList(ignoreNames, name)) {
    return;
  }

  INetConnection* connection;
  ENetworkPlayerState initial;
  if (uid < localUid && peerConnection) {
    connection = connector->Connect(address, port);
    initial = ENetworkPlayerState::kConnecting;
  } else {
    connection = connector->Accept(address, port);
    initial = ENetworkPlayerState::kPending;
  }

  connection->PushReceiver(MSGTYPE_MatchLobbyBase, MSGTYPE_MatchLobbyEnd, this);

  const auto validName = MakeValidPlayerName(name, uid);
  SPeer* peer = new SPeer(validName, uid, address, port, connection, initial);
  peers.push_back(peer);

  const auto connStr = peer->ToString();
  scfa::Logf("LOBBY: Adding a peer %s", connStr.c_str());

  LuaPlus::LuaState* l = mLuaObj.GetActiveState();
  const fa::string locMsg = Loc(l, "<LOC Engine0005>Connecting to %s...");
  Msg(LocFormat(locMsg.c_str(), {peer->playerName.c_str()}).c_str());
}

void CMatchLobby::DisconnectFromPeer(
  const int32_t uid
)
{
  if (localUid == uid) {
    scfa::Logf("LOBBY: we were ejected.");
    ProcessEjected();
    return;
  }

  SPeer* peer = FindPeerByUid(uid);
  if (peer != nullptr) {
    PeerDisconnected(peer);
    return;
  }

  scfa::Logf("LOBBY: removing unrecognized peer uid %d.", uid);
}

/**
 * Enforces host-only eject preconditions, scans the intrusive peer list for
 * one target uid, then dispatches `KickPeer`.
 */
void CMatchLobby::EjectPeer(
  const int32_t id,
  const char* const reason
)
{
  if (peerConnection != nullptr) {
    throw std::runtime_error("Only the host may eject players.");
  }

  if (id == localUid) {
    throw std::runtime_error("We cannot eject ourselves!");
  }

  using PeerNode = TDatListItem<SPeer, void>;
  PeerNode* const peersHead = static_cast<PeerNode*>(&peers);
  for (PeerNode* node = peers.mNext; node != peersHead; node = node->mNext) {
    auto* const peer = static_cast<SPeer*>(node);
    if (peer->uid == id) {
      KickPeer(peer, reason);
      return;
    }
  }

  throw std::runtime_error("Attempting to eject a peer we do not know.");
}

void CMatchLobby::KickPeer(
  SPeer* peer,
  const char* reason
)
{
  if (peerConnection != nullptr) {
    throw std::runtime_error("Only the host may eject players.");
  }

  if (peer->state != ENetworkPlayerState::kDisconnected) {
    CMessage msg(EMatchLobbyMsg::LOBMSG_Rejected);
    CMessageStream s(msg, CMessageStream::Access::kReadWrite);

    s.Write(reason);
    peer->peerConnection->Write(msg);
  }

  PeerDisconnected(peer);
}

/**
 * The pull phase `CPullTask<CMatchLobby>::Execute` runs on the before-events stage: services the discovery socket and
 * pending LAN connections, then pulls the connector's incoming traffic.
 */
void CMatchLobby::PullTask()
{
  if (mSocket != nullptr) {
    mSocket->Pull();
  }

  ResetEvent(event);
  if (connector == nullptr) {
    return;
  }

  u_long address;
  u_short port;
  while (connector->FindNextAddress(address, port)) {
    if (!mHasNAT || peerConnection != nullptr) {
      connector->Reject(address, port);
      LogDroppedLobbyMessage(
        "LOBBY: refusing unexpected connection from %s:%d", NET_GetDottedOctetFromUInt32(address).c_str(), port
      );
    } else {
      INetConnection* acceptedConnection = connector->Accept(address, port);
      scfa::Logf("LOBBY: LAN game link from %s.", acceptedConnection->ToString().c_str());
      acceptedConnection->PushReceiver(MSGTYPE_MatchLobbyBase, MSGTYPE_MatchLobbyEnd, this);

      SPeer* peer = new SPeer(fa::string{}, -1, address, port, acceptedConnection, ENetworkPlayerState::kPending);
      peer->ListLinkBefore(&peers);
    }
  }

  // A message of this pull can end the lobby: FAF's script destroys it in `Ejected`, `ConnectionFailed` and, on a
  // joiner, in `GameLaunched` when the host's launch arrives.
  const bool* const destroyed = CPullTask<CMatchLobby>::mDestroyFlag;
  connector->Pull();
  if (destroyed != nullptr && *destroyed) {
    return;
  }

  // Added in our engine implementation (flow-field pathing): players who never
  // announced.
  CheckSilentFlowFieldPeers();
  // Added in our engine implementation (issue #722): the host's choice of who simulates follows its players.
  mCarry->Frame();
}

/**
 * The push phase `CPushTask<CMatchLobby>::Execute` runs on the before-wait stage: when peer replication is dirty,
 * serializes established peer UIDs into one `LOBMSG_EstablishedPeers` packet and broadcasts it.
 */
void CMatchLobby::PushTask()
{
  if (!peersDirty) {
    return;
  }
  peersDirty = false;

  CMessage msg(EMatchLobbyMsg::LOBMSG_EstablishedPeers);
  CMessageStream s(msg, CMessageStream::Access::kReadWrite);
  for (SPeer* peer : peers.owners()) {
    s.Write(peer->uid);
  }

  s.Write<int32_t>(-1);
  BroadcastMessage(msg);
}

/**
 * Transitions lobby into host mode and opens LAN discovery socket when allowed.
 */
void CMatchLobby::HostGame()
{
  if (joinedLobby) {
    throw std::runtime_error{std::string{"Attempting to host or join after one was already done."}};
  }

  joinedLobby = true;
  if (mHasNAT && connector->GetProtocol() != ENetProtocolType::kNone) {
    INetDatagramSocket* sock = NET_OpenDatagramSocket(15000, this);
    mSocket = sock;

    if (mSocket != nullptr) {
      scfa::Logf("LOBBY: Waiting for discovery requests on port %d", 15000);
      WIN_GetWaitHandleSet()->AddHandle(mSocket->CreateEvent());
    } else {
      scfa::Logf("LOBBY: Could not create the discovery listener -- another game is probably hosted on this machine.");
    }
  }

  if (localUid == -1) {
    localUid = mNextId++;
    scfa::Logf("LOBBY: we are taking the uid %d", localUid);
  }

  hostedTime = scfa::time::GetSystemTimer().ElapsedCycles();
  RunScript("Hosting");
}

/**
 * Connects to host endpoint and seeds host peer state.
 */
void CMatchLobby::JoinGame(
  const u_long address,
  const u_short port,
  const char* remPlayerName,
  int remPlayerUid
)
{
  if (joinedLobby) {
    throw std::runtime_error("Attempting to host or join after one was already done.");
  }

  joinedLobby = true;
  peerConnection = connector->Connect(address, port);
  peerConnection->PushReceiver(MSGTYPE_MatchLobbyBase, MSGTYPE_MatchLobbyEnd, this);
  const u_long remoteAddress = peerConnection->GetAddr();
  const u_short remotePort = peerConnection->GetPort();
  SPeer* peer = new SPeer(
    fa::string(remPlayerName), remPlayerUid, remoteAddress, remotePort, peerConnection, ENetworkPlayerState::kConnecting
  );
  peer->ListLinkBefore(&peers);
  scfa::Logf("LOBBY: Connecting to the host at %s", peer->ToString().c_str());
  LuaPlus::LuaState* l = mLuaObj.GetActiveState();
  const fa::string locMsg = Loc(l, "<LOC Engine0001>Connecting to game host...");
  Msg(locMsg.c_str());
}

void CMatchLobby::BroadcastScriptData(
  LuaPlus::LuaObject& dat
)
{
  CMessage msg(EMatchLobbyMsg::LOBMSG_BroadcastScriptData);
  CMessageStream s(msg, CMessageStream::Access::kReadWrite);

  if (!dat.ToByteStream(s)) {
    throw std::runtime_error("CLobby::BroadcastScriptData(): could not encode the message.");
  }
  BroadcastMessage(msg);
#if SCFA_SERVER_MODE
  // Added in our engine implementation, server mode: the map the host's lobby changes to (lobby.lua's SetGameOptions
  // tells the players here) goes to the server too, which says at once when it can't play it, not at the launch.
  if (scfa::remote::ServerSessionUid() != 0 && peerConnection == nullptr) {
    const LuaPlus::LuaObject type = dat["Type"];
    const LuaPlus::LuaObject options = dat["Options"];
    if (type.IsString() && std::strcmp(type.GetString(), "GameOptions") == 0 && options.IsTable()) {
      if (const LuaPlus::LuaObject scenario = options["ScenarioFile"]; scenario.IsString()) {
        (void)scfa::remote::SendServerMapPick(scenario.GetString());
      }
    }
  }
#endif
}

/**
 * Sends a Lua script payload to a specific established peer uid.
 */
void CMatchLobby::SendScriptData(
  int32_t id,
  LuaPlus::LuaObject& dat
)
{
  CMessage msg(EMatchLobbyMsg::LOBMSG_DirectScriptData);
  CMessageStream s(msg, CMessageStream::Access::kReadWrite);

  if (!dat.ToByteStream(s)) {
    throw std::runtime_error(std::format("CLobby::SendScriptData(): failed to encode message to UID {}", id));
  }

  SPeer* peer = FindPeerByUid(id);
  if (peer != nullptr) {
    peer->peerConnection->Write(msg);
    return;
  }

  throw std::runtime_error(std::format("CLobby::SendScriptData(): sending to unknown UID {}?", id));
}

LuaPlus::LuaObject CMatchLobby::GetPeers(
  LuaPlus::LuaState* state
)
{
  LuaPlus::LuaObject ret;
  ret.AssignNewTable(state, 0, 0);
  int32_t index = 1;
  for (SPeer* it : peers.owners()) {
    auto info = PeerAsLua(*this, state, it);
    ret.SetObject(index++, &info);
  }
  return ret;
}

namespace
{
  /** `BuildLaunchInfo`'s participants: the lobby's peers, through its own bookkeeping. */
  class CMatchLobbyLaunchParticipants final : public moho::ILaunchParticipants
  {
  public:
    explicit CMatchLobbyLaunchParticipants(
      moho::CMatchLobby& lobby
    )
      : mLobby(lobby)
    {}

    [[nodiscard]] std::int32_t LocalUid() const override
    {
      return mLobby.localUid;
    }

    void BeginAssignments() override
    {
      mAssigning = true;
    }

    /** Whether a throw came from the part that hands out client indices and sources. */
    [[nodiscard]] bool Assigning() const noexcept
    {
      return mAssigning;
    }

    void AssignClientIndex(
      std::int32_t& clientIndex,
      const std::int32_t ownerId,
      const char* const name,
      std::int32_t& localIndex
    ) override
    {
      mLobby.AssignClientIndex(clientIndex, ownerId, name, localIndex);
    }

    std::uint32_t AssignCommandSource(
      const std::int32_t timeouts,
      const std::int32_t ownerId,
      fa::vector<moho::SSTICommandSource>& commandSources,
      std::uint32_t& localSource
    ) override
    {
      return mLobby.AssignCommandSource(timeouts, ownerId, commandSources, localSource);
    }

  private:
    moho::CMatchLobby& mLobby;
    bool mAssigning = false;
  };
} // namespace

void CMatchLobby::LaunchGame(
  const LuaPlus::LuaObject& dat
)
{
  // Added in our engine implementation (experimental flow-field pathing): every player of a game plays with the
  // same choice, so a game with players who differ doesn't start. A game with it on says so in its options,
  // which the launch (and the replay's header) carries to every sim that plays it (`SCFA_BeginSession`).
  if (std::string reason; !FlowFieldLaunchAllowed(reason)) {
    scfa::Logf("LOBBY: launch refused: %s", reason.c_str());
    Msg(reason.c_str());
    const char* reasonText = reason.c_str();
    CallbackStr("LaunchFailed", &reasonText);
    return;
  }
  if (
    std::string reason;
    !SimOptionLaunchAllowed(
      dat["GameOptions"], kScfaInstantAssistOption, EPeerFeature::InstantAssist, "Instant assist", reason
    ) ||
    !SimOptionLaunchAllowed(
      dat["GameOptions"], kScfaHandicapOption, EPeerFeature::ResourceBonus, "Player handicap", reason
    ) ||
    !SimOptionLaunchAllowed(
      dat["GameOptions"], kScfaBuildFromReachOption, EPeerFeature::BuildFromReach, "Build from range", reason
    )
  ) {
    scfa::Logf("LOBBY: launch refused: %s", reason.c_str());
    Msg(reason.c_str());
    const char* reasonText = reason.c_str();
    CallbackStr("LaunchFailed", &reasonText);
    return;
  }
  if (mPeerFeatures->FlowField()) {
    LuaPlus::LuaObject options = dat["GameOptions"];
    if (options.IsTable()) {
      options.SetBoolean(kScfaFlowFieldOption, true);
    }
  }
  // Added in our engine implementation (#712): a game whose players all run our engine names the sim fixes it plays
  // with in its options, so its replay plays with them whatever its game version. A player on FAF's own exe announces
  // nothing, and then no one records: every sim takes the fixes from the game version, as that exe does.
  bool recordSimFixes = net_LobbyPeerFeatures != 0;
  for (const SPeer* const peer : peers.owners()) {
    if (peer->state != ENetworkPlayerState::kEstablished || peer->uid == localUid) {
      continue;
    }
    if ((mPeerFeatures->AnnouncedMask(peer->uid) & PeerFeatureBit(EPeerFeature::SimFixRecord)) == 0u) {
      recordSimFixes = false;
    }
  }
  if (recordSimFixes) {
    LuaPlus::LuaObject options = dat["GameOptions"];
    SCFA_RecordSimFixes(options);
  } else if (
    LuaPlus::LuaObject options = dat["GameOptions"]; options.IsTable() && !options[kScfaSimFixesOption].IsNil()
  ) {
    // One a lobby script left behind would name fixes another player's exe doesn't follow. Only an existing key is
    // cleared: setting a missing one to nil still adds a slot, which changes the table's order for the sim's Lua.
    options.SetNil(kScfaSimFixesOption);
  }

#if SCFA_SERVER_MODE
  // Added in our engine implementation, server mode (plan WP2.14, WPR.55): the server starts the match. The host's
  // configuration goes to it to be checked; every client, the host too, takes its launch from the server, never
  // from the lobby's Launch message.
  if (scfa::remote::ServerSessionUid() != 0) {
    if (peerConnection == nullptr) {
      CMessage request(EMatchLobbyMsg::LOBMSG_DirectScriptData);
      bool encoded = false;
      {
        CMessageStream stream(request, CMessageStream::Access::kReadWrite); // done writing when it goes
        encoded = const_cast<LuaPlus::LuaObject&>(dat).ToByteStream(stream);
      }
      if (!encoded) {
        const char* reason = "The game configuration couldn't be sent to the server.";
        CallbackStr("LaunchFailed", &reason);
        return;
      }
      const auto* const bytes = reinterpret_cast<const std::uint8_t*>(request.mBuff.start_);
      const std::size_t size = request.mBuff.Size();
      constexpr std::size_t kHeaderBytes = 3u; // type, 16-bit size
      (void)scfa::remote::SendServerLaunchRequest(
        std::span<const std::uint8_t>(bytes + kHeaderBytes, size - kHeaderBytes)
      );
      scfa::Logf("LOBBY: launch sent to the server (%u bytes).", static_cast<unsigned>(size - kHeaderBytes));
    } else {
      scfa::Logf("LOBBY: the host launched; the server starts the match.");
    }
    return;
  }
#endif
  // Added in our engine implementation (issue #722): a game with carried players. Only the PCs the host's game chose
  // simulate, each in a program beside its game, and every game plays through a simulating PC's program. A simulating
  // PC keeps its links to the other simulating PCs, for their programs' link offers; in a game that travels over the
  // lobby's links (issue #720) every PC keeps the links its part of the game uses.
  {
    SSimulateLaunch part;
    std::string why;
    const ECarryLaunch carried = mCarry->TakeLaunch(dat, part, why);
    if (carried == ECarryLaunch::Plain && !why.empty()) {
      scfa::Logf("LOBBY: %s", why.c_str());
      Msg(why.c_str());
    }
    if (carried == ECarryLaunch::Carried) {
      if (part.simulating || part.tunnel) {
        connector->SelectEvent(nullptr);
        for (SPeer* const peer : peers.owners()) {
          INetConnection* const link = peer->peerConnection;
          if (link == nullptr) {
            continue;
          }
          // A link that is connecting again has no player messages yet: a carried player's game that launched first
          // has closed its links by now, and this lobby began a new one for it.
          link->DropReceiver(MSGTYPE_MatchLobbyBase, MSGTYPE_MatchLobbyEnd, this);
          link->DropReceiver(MSGTYPE_MatchLobbyMsgStart, MSGTYPE_MatchLobbyMsgEnd, this);
          const bool kept = std::ranges::any_of(part.links, [link](const auto& one) {
            return one.second == link;
          });
          if (!kept) {
            link->ScheduleDestroy();
          }
          peer->peerConnection = nullptr;
        }
        while (!peers.empty()) {
          delete static_cast<SPeer*>(peers.mNext);
        }
        part.connector = connector;
        connector = nullptr;
      }
      if (!SIMULATE_StartFromLobby(std::move(part), why)) {
        why = "The game with carried players can't start here: " + why;
      } else {
        scfa::Logf("LOBBY: launched a game with carried players.");
        RunScript("GameLaunched");
        return;
      }
    }
    if (carried != ECarryLaunch::Plain) {
      scfa::Logf("LOBBY: launch failed: %s", why.c_str());
      const char* reason = why.c_str();
      CallbackStr("LaunchFailed", &reason);
      return;
    }
  }
  // Added in our engine implementation (plan WP2.7): the launch info, army order, client
  // indices and command sources are built by `BuildLaunchInfo`, which a game server shares;
  // the participants are this lobby's peers, given their indices by `AssignClientIndex` /
  // `AssignCommandSource`.
  LuaPlus::LuaObject gameOptions = dat["GameOptions"];
  const bool isMultiplayer = connector->GetProtocol() != ENetProtocolType::kNone;
  CMatchLobbyLaunchParticipants participants(*this);
  SLaunchBuild build{};
  try {
    build = BuildLaunchInfo(dat, participants, hostedTime, isMultiplayer, USER_GetLuaState());
  } catch (...) {
    if (!participants.Assigning()) {
      throw;
    }
    // A client launches from the host's Launch message, so a malformed entry
    // (an observer that is not a table, say) can throw part-way through. That
    // left behind the connection-less peers AssignClientIndex had created and
    // the indices it had handed out: the lobby's next GetPeers dereferenced a
    // null connection, and a later launch reused the stale indices.
    for (SPeer* const peer : peers.owners_safe()) {
      if (peer->peerConnection == nullptr) {
        delete peer;
      } else {
        peer->mClientInd = -1;
        peer->mCmdSource = 0xFFu;
      }
    }
    throw;
  }
  if (build.failure != nullptr) {
    // Added in our engine implementation: a launch that fails here says why in the log, and a map that isn't
    // on this computer (no scenario) is named in the reason the lobby shows. Before, the log had nothing and
    // FAF's matchmaker lobby showed nothing: the player sat on its connection screen.
    const LuaPlus::LuaObject scenarioObject = gameOptions["ScenarioFile"];
    const char* const scenarioText = scenarioObject.IsString() ? scenarioObject.GetString() : nullptr;
    const std::string scenario = scenarioText != nullptr ? scenarioText : "";
    const std::string text = LaunchFailureText(build.failure, scenario, false); // keys stay keys for FAF's Lua
    scfa::Logf(
      "LOBBY: launch failed: %s (map %s)",
      LaunchFailureText(build.failure, scenario, true).c_str(),
      scenario.empty() ? "-" : scenario.c_str()
    );
    const char* reason = text.c_str();
    CallbackStr("LaunchFailed", &reason);
    return;
  }

  auto sessionInfo = fa::auto_ptr<SWldSessionInfo>(new SWldSessionInfo());
  sessionInfo->mIsBeingRecorded = true;
  sessionInfo->mIsReplay = false;
  sessionInfo->mIsMultiplayer = isMultiplayer;
  sessionInfo->mSourceId = build.localSourceId;
  const std::shared_ptr<LaunchInfoNew>& launchInfo = build.launchInfo;
  const int32_t clientIndex = build.clientCount;
  const int32_t localClientIndex = build.localClientIndex;

  const SLaunchSpeed launchSpeed = ReadLaunchSpeed(gameOptions);

  connector->SelectEvent(nullptr);
  sessionInfo->mClientManager = CLIENT_CreateClientManager(
    static_cast<std::size_t>(clientIndex), connector, launchSpeed.speed, launchSpeed.adjustable
  );
  connector = nullptr;

  sessionInfo->mClientManager->CreateLocalClient(
    playerName.c_str(), localClientIndex, localUid, sessionInfo->mSourceId
  );

  for (SPeer* peer : peers.owners()) {
    if (peer->mClientInd == -1) {
      continue;
    }

    if (peer->state == ENetworkPlayerState::kEstablished) {
      peer->peerConnection->RemoveReceiver(MSGTYPE_MatchLobbyBase, MSGTYPE_MatchLobbyEnd, this);
      peer->peerConnection->RemoveReceiver(MSGTYPE_MatchLobbyMsgStart, MSGTYPE_MatchLobbyMsgEnd, this);
      sessionInfo->mClientManager->CreateNetClient(
        peer->playerName.c_str(), peer->mClientInd, peer->uid, peer->mCmdSource, peer->peerConnection
      );
      peer->peerConnection = nullptr;
    } else {
      sessionInfo->mClientManager->CreateNullClient(
        peer->playerName.c_str(), peer->mClientInd, peer->uid, peer->mCmdSource
      );
    }
  }

  while (!peers.empty()) {
    SPeer* const peer = static_cast<SPeer*>(peers.mNext);
    if (peer->mClientInd != -1 && peer->state != ENetworkPlayerState::kEstablished) {
      IClient* const client = sessionInfo->mClientManager->GetClient(peer->mClientInd);
      if (client != nullptr) {
        client->Eject();
      }
    }

    if (peer->peerConnection != nullptr) {
      peer->peerConnection->ScheduleDestroy();
    }
    delete peer;
  }

  sessionInfo->mMapName = build.mapName;
  sessionInfo->mLaunchInfo = std::static_pointer_cast<LaunchInfoBase>(launchInfo);

  RunScript("GameLaunched");
  WLD_BeginSession(sessionInfo);
}

/**
 * Logs all current peers with connection-state labels, then calls connector
 * debug hook.
 */
void CMatchLobby::DebugDump()
{
  scfa::Logf("Peers:");
  for (SPeer* peer : peers.owners()) {
    fa::string peerState;
    ENetworkPlayerStateToStr(peer->state, peerState);
    const fa::string peerLabel = peer->ToString();
    scfa::Logf("  %p: %s: %s", static_cast<const void*>(peer), peerLabel.c_str(), peerState.c_str());
  }

  connector->Debug();
}

/**
 * Resolves/creates a peer owner record and assigns a stable per-owner client index.
 */
void CMatchLobby::AssignClientIndex(
  int32_t& clientIndex,
  const int32_t ownerId,
  const char* plyName,
  int32_t& tmpUid
)
{
  if (ownerId == localUid) {
    if (tmpUid == -1) {
      tmpUid = clientIndex++;
    }
    return;
  }

  SPeer* peer = FindPeerByUid(ownerId);
  if (peer == nullptr) {
    peer = new SPeer(fa::string(plyName), ownerId, 0, 0, nullptr, ENetworkPlayerState::kDisconnected);
    peer->ListLinkBefore(&peers);
  }
  if (peer->mClientInd == -1) {
    peer->mClientInd = clientIndex++;
  }
}

/**
 * Returns an owner-specific command-source id, creating source entries lazily.
 */
uint32_t CMatchLobby::AssignCommandSource(
  int timeouts,
  int32_t ownerId,
  fa::vector<SSTICommandSource>& commandSources,
  uint32_t& sourceId
)
{
  static constexpr uint32_t kInvalidCommandSourceId = 0xFF;

  if (localUid == ownerId) {
    if (sourceId == kInvalidCommandSourceId) {
      const uint32_t newId = static_cast<uint32_t>(commandSources.size());
      sourceId = newId;

      const SSTICommandSource entry{static_cast<std::uint32_t>(sourceId), playerName.c_str(), timeouts};
      AppendSSTICommandSource(commandSources, entry);
    }

    return sourceId;
  }

  SPeer* peer = FindPeerByUid(ownerId);

  if (peer == nullptr) {
    // Binary path assumes ownership uid resolves to an existing SPeer.
    SCFA_ASSERT_UNREACHABLE("unreachable")
    return kInvalidCommandSourceId;
  }

  if (peer->mCmdSource == kInvalidCommandSourceId) {
    peer->mCmdSource = static_cast<uint32_t>(commandSources.size());

    const SSTICommandSource entry{static_cast<std::uint32_t>(peer->mCmdSource), peer->playerName.c_str(), timeouts};
    AppendSSTICommandSource(commandSources, entry);
  }

  return peer->mCmdSource;
}

namespace
{
  /**
   * Publishes CMatchLobby's method table as `moho.lobby_methods`;
   * the front end reaches lobby objects through this table.
   */
  moho::CScrLuaInitForm* register_moho_lobby_methods()
  {
    static moho::CScrLuaClassBinder binder(
      moho::SCR_UserLuaInitSet(),
      "moho.lobby_methods",
      &moho::CScrLuaMetatableFactory<moho::CMatchLobby>::Instance(),
      "CLobby",
      ""
    );
    return &binder;
  }

  /**
   * Drives this file's Lua binder registrations.
   *
   * Nothing in this tree reproduces that array, so a thunk that no source line
   * names is simply never run - the binder is never constructed, the form never
   * joins its init-form set, and the global it publishes is missing at runtime
   * with no diagnostic beyond FAF's own "access to nonexistent global
   * variable".
   *
   * This object is that call, and it is also the source-level invocation
   * that keeps the thunks out of the linker's dead-strip.
   */
  struct CMatchLobbyLuaBinderBootstrap
  {
    CMatchLobbyLuaBinderBootstrap()
    {
      (void)::moho::register_InternalCreateDiscoveryService_LuaFuncDef();
      (void)::moho::register_InternalCreateLobby_LuaFuncDef();
      (void)register_moho_lobby_methods();
    }
  };

  const CMatchLobbyLuaBinderBootstrap gCMatchLobbyLuaBinderBootstrap{};
} // namespace

namespace
{
  /**
   * Drives this file's Lua binder definitions.
   *
   * Each `func_*_LuaFuncDef` builds a function-local `CScrLuaBinder` and links
   * it into its init-form set.
   *
   * This object is that call, and the source-level invocation that keeps these
   * definitions off the linker's dead-strip list.
   */
  struct CMatchLobbyLuaFuncDefBootstrap
  {
    CMatchLobbyLuaFuncDefBootstrap()
    {
      (void)::moho::func_CMatchLobbyDestroy_LuaFuncDef();
      (void)::moho::func_CMatchLobbyMakeValidGameName_LuaFuncDef();
      (void)::moho::func_CMatchLobbyMakeValidPlayerName_LuaFuncDef();
      (void)::moho::func_CMatchLobbyHostGame_LuaFuncDef();
      (void)::moho::func_CMatchLobbyJoinGame_LuaFuncDef();
      (void)::moho::func_CMatchLobbyBroadcastData_LuaFuncDef();
      (void)::moho::func_CMatchLobbySendData_LuaFuncDef();
      (void)::moho::func_CMatchLobbyGetPeers_LuaFuncDef();
      (void)::moho::func_CMatchLobbyGetPeer_LuaFuncDef();
      (void)::moho::func_CMatchLobbyGetLocalPlayerName_LuaFuncDef();
      (void)::moho::func_CMatchLobbyGetLocalPlayerID_LuaFuncDef();
      (void)::moho::func_CMatchLobbyIsHost_LuaFuncDef();
      (void)::moho::func_CMatchLobbyGetLocalPort_LuaFuncDef();
      (void)::moho::func_CMatchLobbyEjectPeer_LuaFuncDef();
      (void)::moho::func_CMatchLobbyConnectToPeer_LuaFuncDef();
      (void)::moho::func_CMatchLobbyDisconnectFromPeer_LuaFuncDef();
      (void)::moho::func_CMatchLobbyLaunchGame_LuaFuncDef();
      (void)::moho::func_CMatchLobbyDebugDump_LuaFuncDef();
      (void)::moho::func_ValidateIPAddress_LuaFuncDef();
    }
  };

  const CMatchLobbyLuaFuncDefBootstrap gCMatchLobbyLuaFuncDefBootstrap{};
} // namespace
