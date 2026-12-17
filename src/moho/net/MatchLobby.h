// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
#pragma once

#include <string>
#include <cstddef>
#include <cstdint>
#include <memory>

#include "Common.h"
#include "scfa/core/containers/String.h"
#include "IMessageReceiver.h"
#include "INetDatagramHandler.h"
#include "legacy/containers/AutoPtr.h"
#include "legacy/containers/Map.h"
#include "lua/LuaObject.h"
#include "moho/lua/CScrLuaObjectFactory.h"
#include "moho/script/CScriptObject.h"
#include "moho/task/CTask.h"
#include "SPeer.h"

struct lua_State;

namespace moho
{
  class CScrLuaInitForm;
  struct SSTICommandSource;

  class CMatchLobbyPeerFeatures;
  class INetConnector;
  class INetConnection;

  class MOHO_EMPTY_BASES CMatchLobby :
    public CScriptObject,
    public IMessageReceiver,
    public INetDatagramHandler,
    public CPushTask<CMatchLobby>,
    public CPullTask<CMatchLobby>
  {
  public:
    /**
     * Returns cached reflection type for `CMatchLobby`.
     */
    scfa::RType* GetClass() const override;

    /**
     * Packs `{this, GetClass()}` into an `RRef`.
     */
    scfa::RRef GetDerivedObjectRef() override;

    /**
     * Binds Lua lobby object state, initializes connector/session fields, and
     * registers lobby event handles with connector + wait-handle set.
     */
    CMatchLobby(
      const LuaPlus::LuaObject& clazz,
      INetConnector* connector,
      int32_t maxConnections,
      bool hasNAT,
      scfa::StrArg playerName,
      int32_t localUid
    );

    /**
     * Tears down lobby connector/socket/wait-handle wiring and destroys peer list.
     */
    ~CMatchLobby() override;

    fa::string GetErrorDescription() override;

    void ReceiveMessage(CMessage* message, CMessageDispatcher* dispatcher) override;

    /**
     * Handles discovery request datagrams and replies with discovery metadata.
     */
    void OnDatagram(CMessage* msg, INetDatagramSocket* sock, u_long address, u_short port) override;

    void OnJoin(CMessage* message, INetConnection* connection);

    void OnRejected(CMessage* message, INetConnection* connection);

    void OnWelcome(CMessage* message, const INetConnection* connection);

    void OnNewPeer(CMessage* message, INetConnection* connection);

    void OnDeletePeer(CMessage* message, INetConnection* connection);

    void OnEstablishedPeers(CMessage* message, INetConnection* connection);

    void OnScriptData(CMessage* message, INetConnection* connection);

    /**
     * Added in our engine implementation: takes a peer's `LOBMSG_PeerFeatures`.
     */
    void OnPeerFeatures(CMessage* message, INetConnection* connection);

    /**
     * Added in our engine implementation (experimental flow-field pathing): a player whose announcement says
     * the other flow-field choice can't play in this game. The host removes them; a client tells its player.
     */
    void CheckFlowField(SPeer& peer);

    /// Added in our engine implementation: with flow-field pathing on, a player who announced nothing within a
    /// few seconds of their link (a retail client, an old build) is treated as one without it.
    void CheckSilentFlowFieldPeers();

    /// Added in our engine implementation: whether every player of this lobby has this client's flow-field choice;
    /// `reason` says who not.
    [[nodiscard]] bool FlowFieldLaunchAllowed(std::string& reason) const;

    /// Added in our engine implementation: a game with the instant assist option on starts only when every player
    /// announced the feature (`EPeerFeature::InstantAssist`); `reason` says who didn't.
    [[nodiscard]] bool InstantAssistLaunchAllowed(const LuaPlus::LuaObject& gameOptions, std::string& reason) const;

    void OnConnectionFailed(CMessage* message, INetConnection* connection);

    void OnConnectionMade(const CMessage* message, INetConnection* connection);

    /**
     * Handles connection-loss state transitions and reconnect/eject behavior.
     */
    void Reconnect(INetConnection* connection);

    /**
     * Message-dispatch adapter that forwards one lost-link callback into
     * `Reconnect`.
     */
    void OnConnectionLost(CMessage* message, INetConnection* connection);

    void PeerDisconnected(SPeer* peer);

    void BroadcastMessage(const CMessage& msg);

    /**
     * Make a lobby-unique player name (case-insensitive), max length 24. Algorithm: - Truncate desired to 24. - If uid
     * != localUID and name equals host's name (stricmp == 0), append "1","2",...
     */
    fa::string MakeValidPlayerName(fa::string joiningName, int32_t uid);

    void Msg(scfa::StrArg msg);

    void Msgf(const char* fmt, ...);

    /**
     * @param localPeerUidBuf
     * @param newLocalNameBuf
     * @param hostPeerUidBuf
     */
    void ProcessConnectionToHostEstablished(
      const char** localPeerUidBuf,
      const char** newLocalNameBuf,
      const char** hostPeerUidBuf
    );

    void ProcessEjected();

    /**
     * Host-only eject helper that rejects self-eject and unknown uid targets,
     * then dispatches `KickPeer(peer, reason)` for the matched peer.
     */
    void EjectPeer(int32_t id, const char* reason);

    /**
     * @param address
     * @param port
     * @param name
     * @param uid
     */
    void ConnectToPeer(u_long address, u_short port, const fa::string& name, int32_t uid);

    /**
     * @param uid
     */
    void DisconnectFromPeer(int32_t uid);

    /**
     * @param peer
     * @param reason
     */
    void KickPeer(SPeer* peer, const char* reason);

    /**
     * Pull phase (run by `CPullTask<CMatchLobby>::Execute`): services the
     * discovery socket and pending LAN connections, then pulls incoming traffic.
     */
    void PullTask();

    /**
     * Push phase (run by `CPushTask<CMatchLobby>::Execute`): when peer replication is dirty, builds one
     * `LOBMSG_EstablishedPeers` payload, appends all established peer UIDs plus `-1` terminator.
     */
    void PushTask();

    void HostGame();

    void JoinGame(u_long address, u_short port, const char* remPlayerName, int remPlayerUid);

    /**
     * @param dat
     */
    void BroadcastScriptData(LuaPlus::LuaObject& dat);

    /**
     * @param id
     * @param dat
     */
    void SendScriptData(int32_t id, LuaPlus::LuaObject& dat);

    /**
     * @param state
     * @return
     */
    LuaPlus::LuaObject GetPeers(LuaPlus::LuaState* state);

    /**
     * @param dat
     */
    void LaunchGame(const LuaPlus::LuaObject& dat);

    /**
     * Logs one summary line for each lobby peer and forwards to connector
     * debug hook.
     */
    void DebugDump();

    /**
     * Resolves/creates owner peers and assigns deterministic client indices.
     */
    void AssignClientIndex(int32_t& clientIndex, int32_t ownerId, const char* plyName, int32_t& tmpUid);

    /**
     * Resolves or creates the per-owner command source id entry.
     */
    uint32_t AssignCommandSource(
      int timeouts,
      int32_t ownerId,
      fa::vector<SSTICommandSource>& commandSources,
      uint32_t& sourceId
    );

  private:
    SPeer* FindPeerByConnection(const INetConnection* connection);
    SPeer* FindPeerByUid(int32_t uid);

  public:
    INetConnector* connector{nullptr};
    int32_t maxConnections{0};
    HANDLE event{nullptr};
    bool joinedLobby{false};
    INetConnection* peerConnection{nullptr};
    bool mHasNAT{false};
    fa::string playerName;
    int32_t localUid{-1};
    TDatList<SPeer, void> peers;
    bool peersDirty{false};
    int32_t mNextId{0};
    fa::auto_ptr<INetDatagramSocket> mSocket;
    int32_t hostedTime{0};

    // Added in our engine implementation: who in the lobby runs our engine.
    std::unique_ptr<CMatchLobbyPeerFeatures> mPeerFeatures;
  };

  /**
   * Added in our engine implementation (issue #215): whether a lobby object exists, i.e. the lobby screen is up or a
   * game is being launched from it. Counted by CMatchLobby's constructor and destructor, outside the class.
   */
  [[nodiscard]] bool LOBBY_IsActive() noexcept;

  /**
   * Added in our engine implementation, server mode (plan WP2.8): the server has launched the match: the server
   * session's lobby, if one is open.
   */
  void LOBBY_ServerSessionLaunched();

  template <>
  class CScrLuaMetatableFactory<CMatchLobby> final : public CScrLuaObjectFactory
  {
  public:
    [[nodiscard]] static CScrLuaMetatableFactory& Instance();

  protected:
    LuaPlus::LuaObject Create(LuaPlus::LuaState* state) override;

  private:
    static CScrLuaMetatableFactory sInstance;
  };

  /**
   * Unwraps raw Lua callback state and forwards to
   * `cfunc_InternalCreateDiscoveryServiceL`.
   */
  int cfunc_InternalCreateDiscoveryService(lua_State* luaContext);

  /**
   * Publishes the global `InternalCreateDiscoveryService(...)` Lua binder.
   */
  CScrLuaInitForm* func_InternalCreateDiscoveryService_LuaFuncDef();

  int cfunc_InternalCreateDiscoveryServiceL(LuaPlus::LuaState* state);

  /**
   * Unwraps raw Lua callback state and forwards to `cfunc_InternalCreateLobbyL`.
   */
  int cfunc_InternalCreateLobby(lua_State* luaContext);

  /**
   * Publishes the global `InternalCreateLobby(...)` Lua binder.
   */
  CScrLuaInitForm* func_InternalCreateLobby_LuaFuncDef();

  /**
   * Validates and decodes one `InternalCreateLobby(...)` Lua call, resolves
   * connector/NAT lanes, constructs `CMatchLobby`, and pushes the lobby Lua object.
   */
  int cfunc_InternalCreateLobbyL(LuaPlus::LuaState* state);

  CScrLuaInitForm* register_InternalCreateDiscoveryService_LuaFuncDef();

  CScrLuaInitForm* register_InternalCreateLobby_LuaFuncDef();

  int cfunc_CMatchLobbyDestroy(lua_State* luaContext);

  int cfunc_CMatchLobbyDestroyL(LuaPlus::LuaState* state);

  CScrLuaInitForm* func_CMatchLobbyDestroy_LuaFuncDef();

  int cfunc_CMatchLobbyMakeValidGameName(lua_State* luaContext);

  int cfunc_CMatchLobbyMakeValidGameNameL(LuaPlus::LuaState* state);

  CScrLuaInitForm* func_CMatchLobbyMakeValidGameName_LuaFuncDef();

  int cfunc_CMatchLobbyMakeValidPlayerName(lua_State* luaContext);

  int cfunc_CMatchLobbyMakeValidPlayerNameL(LuaPlus::LuaState* state);

  CScrLuaInitForm* func_CMatchLobbyMakeValidPlayerName_LuaFuncDef();

  int cfunc_CMatchLobbyHostGame(lua_State* luaContext);

  CScrLuaInitForm* func_CMatchLobbyHostGame_LuaFuncDef();

  int cfunc_CMatchLobbyHostGameL(LuaPlus::LuaState* state);

  int cfunc_CMatchLobbyJoinGame(lua_State* luaContext);

  CScrLuaInitForm* func_CMatchLobbyJoinGame_LuaFuncDef();

  int cfunc_CMatchLobbyJoinGameL(LuaPlus::LuaState* state);

  int cfunc_CMatchLobbyBroadcastData(lua_State* luaContext);

  CScrLuaInitForm* func_CMatchLobbyBroadcastData_LuaFuncDef();

  int cfunc_CMatchLobbyBroadcastDataL(LuaPlus::LuaState* state);

  int cfunc_CMatchLobbySendData(lua_State* luaContext);

  int cfunc_CMatchLobbySendDataL(LuaPlus::LuaState* state);

  CScrLuaInitForm* func_CMatchLobbySendData_LuaFuncDef();

  int cfunc_CMatchLobbyGetPeers(lua_State* luaContext);

  CScrLuaInitForm* func_CMatchLobbyGetPeers_LuaFuncDef();

  int cfunc_CMatchLobbyGetPeersL(LuaPlus::LuaState* state);

  int cfunc_CMatchLobbyGetPeer(lua_State* luaContext);

  CScrLuaInitForm* func_CMatchLobbyGetPeer_LuaFuncDef();

  int cfunc_CMatchLobbyGetPeerL(LuaPlus::LuaState* state);

  int cfunc_CMatchLobbyGetLocalPlayerName(lua_State* luaContext);

  CScrLuaInitForm* func_CMatchLobbyGetLocalPlayerName_LuaFuncDef();

  int cfunc_CMatchLobbyGetLocalPlayerNameL(LuaPlus::LuaState* state);

  int cfunc_CMatchLobbyGetLocalPlayerID(lua_State* luaContext);

  CScrLuaInitForm* func_CMatchLobbyGetLocalPlayerID_LuaFuncDef();

  int cfunc_CMatchLobbyGetLocalPlayerIDL(LuaPlus::LuaState* state);

  int cfunc_CMatchLobbyIsHost(lua_State* luaContext);

  CScrLuaInitForm* func_CMatchLobbyIsHost_LuaFuncDef();

  int cfunc_CMatchLobbyIsHostL(LuaPlus::LuaState* state);

  int cfunc_CMatchLobbyGetLocalPort(lua_State* luaContext);

  CScrLuaInitForm* func_CMatchLobbyGetLocalPort_LuaFuncDef();

  int cfunc_CMatchLobbyGetLocalPortL(LuaPlus::LuaState* state);

  int cfunc_CMatchLobbyEjectPeer(lua_State* luaContext);

  int cfunc_CMatchLobbyEjectPeerL(LuaPlus::LuaState* state);

  CScrLuaInitForm* func_CMatchLobbyEjectPeer_LuaFuncDef();

  int cfunc_CMatchLobbyConnectToPeer(lua_State* luaContext);

  CScrLuaInitForm* func_CMatchLobbyConnectToPeer_LuaFuncDef();

  int cfunc_CMatchLobbyConnectToPeerL(LuaPlus::LuaState* state);

  int cfunc_CMatchLobbyDisconnectFromPeer(lua_State* luaContext);

  CScrLuaInitForm* func_CMatchLobbyDisconnectFromPeer_LuaFuncDef();

  int cfunc_CMatchLobbyDisconnectFromPeerL(LuaPlus::LuaState* state);

  int cfunc_CMatchLobbyLaunchGame(lua_State* luaContext);

  CScrLuaInitForm* func_CMatchLobbyLaunchGame_LuaFuncDef();

  int cfunc_CMatchLobbyLaunchGameL(LuaPlus::LuaState* state);

  int cfunc_CMatchLobbyDebugDump(lua_State* luaContext);

  CScrLuaInitForm* func_CMatchLobbyDebugDump_LuaFuncDef();

  int cfunc_CMatchLobbyDebugDumpL(LuaPlus::LuaState* state);

  /**
   * Publishes the global Lua binder definition for `ValidateIPAddress`.
   */
  CScrLuaInitForm* func_ValidateIPAddress_LuaFuncDef();
} // namespace moho
