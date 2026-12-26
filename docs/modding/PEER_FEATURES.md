# Peer features

Some features only work when every player in a game runs our engine. This page is the one place that says which features those are, how players learn what each other supports, and how to add one. Issue #285.

Don't add another way to detect our builds, or a new message type for a feature. Add an entry here.

## How it works

With `net_PeerFeatures 1`, each client sends one `CLIMSG_PeerFeatures` message (type 58) to every peer as its game finishes loading. It says which features this client supports and which build it is. A client that never announces supports nothing, which is how a retail client looks.

The message travels on the ordered game link, so it works on every kind of link: direct, relay, ICE adapter or native. Nothing enters the command stream, so the sim and replays never see it.

To ask, use `mPeerFeatures` on the client manager, under its lock:

```cpp
manager.mPeerFeatures->EveryoneSupports(manager, EPeerFeature::OrderStreamCheck); // this client and everyone still in the game
manager.mPeerFeatures->PeerSupports(clientIndex, EPeerFeature::OrderStreamCheck); // one client
```

A server game's client manager has no lockstep clients, so `EveryoneSupports` finds no one to ask and says yes. A feature that must also stay off there asks `EveryPlayerSupports`, which needs this client's own lockstep client. With others in the game it also needs this client to have announced the feature: a player with `net_PeerFeatures` off still hears the others, and would otherwise be the only one to have it.

## In the lobby

A game link only exists once a game has begun, so while players are still in the lobby the same announcement travels as a lobby message: `LOBMSG_PeerFeatures` (type 112), with the same format as below. Each client sends it to a player as their lobby link is established, with `net_LobbyPeerFeatures` on, which is the default. Having received one is what says that player runs our engine: `CLobbyPeerFeatures::PeerRunsOurEngine` in `src/moho/net/MatchLobbyPeerFeatures.h`.

Feature traffic for the lobby goes in this message with a first byte other than 0, as it does in the game.

The lobby script reads what a player announced from `CLobby.GetPeers` and `CLobby.GetPeer`: a player that announced has `features`, a table of the names of its features (`features.LobbyConnectionTest == true`); one that announced nothing, as a retail client, has none.

## Features

| Feature | Bit | Announced when | What it means |
|---|---|---|---|
| `OrderStreamCheck` | 0 | `net_CheckOrderStreams` was on as the game began | This client's acks carry `CommandStreamCheck`'s hash after their fields. With `net_PeerFeatures` on, a peer's hash is compared only once it announced this; off, the ack's size says it, as before |
| `SkewCorrection` | 1 | `wld_SkewCorrection` was on as the game began | This client's display clock keeps to real time; the correction only runs when every player announces this |
| `FastAck` | 2 | `net_FastRetransmit` was on as the game began | This client acknowledges within `net_FastAckDelay`, which the shared start takes off that peer's ping |
| `SignedStyle` | 3 | In the lobby, when this client has a valid style key | This client answers a style challenge |
| `Rejoin` | 4 | `net_RejoinAccept` is on | A client that restarts can take its seat back (#275). With any client that didn't announce it, a lost link behaves as in the original game |
| `ServerSession` | 5 | Always, in a build with server mode (`SCFA_SERVER_MODE`) | This client can play a game whose only sim runs on a game server (`/connectserver`, a launcher's `JoinServer`). It is announced to a launcher too, see below |
| `FlowFieldPathing` | 6 | `path_FlowField` was on when the lobby was made (in the game: the session plays with it) | This client plays with experimental flow-field pathing. It changes what the sim computes, so a lobby only starts a game whose players all announce it or all don't; with it on, a player who announced nothing within 6 seconds counts as without it, and the host removes players who differ (`CLobby::CheckFlowField`, [SWITCHES.md](../reference/SWITCHES.md#flow-field-pathing-experimental)) |
| `SessionSave` | 7 | `net_SessionSave` is on (the default) | This client takes part in a multiplayer save vote and saves at the agreed beat ([MULTIPLAYER_SAVES.md](../playing/MULTIPLAYER_SAVES.md)). The game menu offers the save only when every player announces it |
| `LobbyConnectionTest` | 8 | Always, in the lobby | This client's lobby answers the host's connection test ([CONNECTION_TEST.md](../playing/CONNECTION_TEST.md)). The host starts it only when every connected player announced it. Its probes and echoes are the test's own lobby script messages |
| `InstantAssist` | 9 | Always | This client's sim has instant assist (`sim_FixInstantAssist`, [SWITCHES.md](../reference/SWITCHES.md)): with the lobby option **Instant Assist** on, an engineer told to assist a factory or other structure it already stands in build range of works from where it stands. It changes what the sim computes, so the host starts a game with the option on only when every connected player announced it: the lobby hook holds the launch before FAF's lobby sends it (`data/scfa/lua/ui/lobby/lobby.lua`), and the host's engine refuses it too (`CMatchLobby::SimOptionLaunchAllowed`), which keeps the host out of such a game but can't call back the Launch FAF's lobby has already sent |
| `NativeLinks` | 10 | `net_NativeNet` or `/nativenet`: the game runs its peer links itself | Nothing changes for the other players; the in-game Connectivity window (Remastered UI look) shows this player's links as the game's own, and a player that announced nothing as an outside adapter or an older engine |
| `SimFixRecord` | 11 | Always | This client names the sim fixes a game plays with in its launch (`ScenarioInfo.Options.ScfaSimFixes`, comma-separated), and a replay with that record plays with exactly those fixes whatever its game version. Each player's engine records only when every connected player announced it: a player on FAF's own exe announces nothing, so in such a game every sim takes its fixes from the game version, as that exe does |
| `QueueOverReclaim` | 12 | Always | With the client switch `ui_QueueOverReclaim` on ([SWITCHES.md](../reference/SWITCHES.md)), a building can be placed over a structure that one of the player's queued reclaim orders targets. It is allowed only in a lockstep game where every player still in it announced this (`CPeerFeatures::EveryPlayerSupports`): a game with a player on FAF's own exe, on an older build or with `net_PeerFeatures` off (that player's own client included) and every server game (its roster carries no announcements, and its client manager has no lockstep clients for `EveryoneSupports` to ask) keep the placement check everyone else has. A game alone always has it |
| `Takeover` | 13 | `net_RejoinAccept` is on | In a game with carried players (#717) this client lets a carried player take the client seat kept for it and simulate from then on (#725): it gives that player the game's save, and plays the seat from the beat a `TakeoverAdmit` message (kind 13) names. A simulating player offers a kept seat only when every simulating player announced this |
| `CarriedPlayers` | 14 | In the lobby, on builds that can join a game server | This client can play a lobby game in which only the fastest PCs simulate (#722, [CARRIED_PLAYERS_LOBBY.md](../network/CARRIED_PLAYERS_LOBBY.md)). After the announcement it tells each player its offer (lobby kind 6: speed, upload, the port its simulating program serves at, and a byte of flags: it has that program, its lobby links run through a relay, its game can play over the lobby's links); the host answers with its plan (kind 7: who simulates, who is carried by whom, the seat tokens this player may know, then a byte of flags that an older game's plan lacks: bit 0, the game travels over the lobby's links). Kind 8 carries the simulating programs' link offers between simulating PCs after launch. Kind 9 carries one datagram of a game that travels over the lobby's links: a byte for its channel (0 between simulating programs, 1 from a carried game to the PC that carries it, 2 back), then the datagram; a game still in its lobby ignores it. A lobby with a player that didn't announce it plays a plain P2P game |
| `QueueOverDying` | 15 | Always | With the client switch `ui_QueueOverDying` on ([SWITCHES.md](../reference/SWITCHES.md)), a building can be placed over a destroyed structure whose body is still there; this client holds the order until it is gone. It is allowed in the same games as `QueueOverReclaim`'s placement: a lockstep game where every player still in it announced this, and a game alone. It is a feature of its own because the builds that announced `QueueOverReclaim` first don't have it |
| `ResourceBonus` | 16 | Always | This client's sim has the player handicap (`sim_FixResourceBonus`, [SWITCHES.md](../reference/SWITCHES.md)): with the lobby option **Player Handicap** on, the host gives players extra income (`ScenarioInfo.Options.ScfaResourceBonus`, a table of player name to percent, at most 100). It changes what the sim computes, so a game with the option on starts only when every connected player announced it, checked in the lobby hook and in the host's engine as `InstantAssist` is |
| `BuildFromReach` | 17 | Always | This client's sim can build from the edge of the range (`sim_FixBuildFromReach`, [SWITCHES.md](../reference/SWITCHES.md)): with the lobby option **Build From Range** on, an engineer builds from as far away as it can reach, where it reaches as many of its queued buildings as it can. It changes what the sim computes, so a game with the option on starts only when every connected player announced it, by the same two checks as `InstantAssist` |

`SignedStyle` is announced only in the lobby. A player who announces it can prove a style with a key: the other player sends a random challenge (kind 1), and the answer (kind 2) is the colour with a signature over both players' ids, the challenge and the colour (`src/remote/net/StyleProof.h`). Lobby kinds 3 to 5 pass a multiplayer save to a player who hasn't got it ([MULTIPLAYER_SAVES.md](../playing/MULTIPLAYER_SAVES.md)). The engine keeps only the public key. The key file is `peer_style.key` beside the exe, or `/peerstylekey <file>`. A client built on a Mac has it beside `scfa_client.app`; the packaged Mac app needs the switch, because a file added to an app breaks its signature. The file holds the seed in hex, then the colour as `rrggbb`. A proven colour shows on the player's name in the lobby: the engine wraps the lobby script's `SetSlotInfo` (`CLobbyPeerFeatures::InstallSlotStyles`), with no script file of its own.

## To the launcher

A launcher can't see the game links, so it asks: started with `/gpgnetfeatures`, the game sends GPGNet `PeerFeatures <mask> <build>` right after it connects, before its first `GameState`. The mask is the announcement's, as decimal text (GPGNet's numbers are 32-bit); only the features a build has whatever the session's switches are in it, today `ServerSession`. A launcher reads bit 5 before it answers the game's `Idle` with `JoinServer` instead of `CreateLobby`. Without the switch nothing is sent, and a retail game ignores the switch, so it never answers.

## Adding a feature

1. Add one entry to `EPeerFeature` in `src/moho/net/PeerFeatures.h`, with the next unused bit. Bits never change or get reused, because other builds read them.
2. Set its bit in `CPeerFeatures::LocalMask`, so a client only announces what this session really does.
3. Add a row to the table above.
4. Before you use it, ask `EveryoneSupports` or `PeerSupports`.
5. Send the feature's own messages as `CLIMSG_PeerFeatures` with a first byte other than 0, not as a new message type. Only types 58 and 59 are free below the client range's end of 60, and 59 is kept in reserve.

A feature that changes what the sim computes is not covered by this page, except to keep players with different choices out of one game, as `FlowFieldPathing` does. What the sim runs is decided by the game's launch, which every player takes from the same options. [CONTRIBUTING.md](../../CONTRIBUTING.md) rule 1 applies to it.

## Message format

All integers are little-endian.

| Bytes | Field | Meaning |
|---|---|---|
| 1 | kind | 0: announcement. Other values are feature traffic (1 to 8: rejoin, 9 to 12: multiplayer saves, 13 and 14: a carried player taking its seat), and a client that doesn't know one ignores it |
| 1 | format | 1 |
| 8 | mask | One bit per `EPeerFeature`. A bit this build doesn't know is ignored |
| rest | build | Short commit hash, NUL-terminated. A later format adds its fields after this |

## Retail clients

A retail client gets one small message per game from each of our clients that has the switch on. From reading the binary: `CNetClient`'s constructor registers the client range up to 60 (`0x0053BBE2` pushes `0x3C`), and `CClientBase::Process` logs `CClientBase::Queue(): Ignoring message type 58` (`0x0053C2E0`) and returns. Retail logging that line, once per announcing peer, was confirmed in the compatibility games below.

The compatibility games (#285) put the shipped game, our x86 and our x64 in one game with the switch on for ours, once on direct links (`tools/scenarios/3p-peer-features-matrix.yaml`) and once behind FAF's Java adapter (`3p-peer-features-matrix-adapter.yaml`). Both passed on 2026-11-07 at `0ccf4a8ec`: each of ours listed the other's features and compared only the other's order stream reports, retail logged the ignored message once per peer of ours, nothing desynced, and every player's replay played with matching checksums. `net_PeerFeatures` still stays off by default: the features that need it (rejoin, its order checks) are off by default too, and with it off a retail peer gets no extra message at all. A launcher that runs the game's own links turns it on together with rejoin ([LAUNCHER_NATIVE_NETWORK.md](../network/LAUNCHER_NATIVE_NETWORK.md#when-the-game-crashes-in-a-match)).

In the lobby a retail client gets one small message from each of our clients. From reading the binary: the jump table at `0x007C6454` sends type 112 to `LOBBY: Ignoring unrecognized lobby message` (`0x007C6412`), which logs and returns. It never announces, so it gets nothing more.

## Other mechanisms, and why they stay

| Mechanism | Purpose | Why it isn't this |
|---|---|---|
| ICE ufrag prefix `fnl+` plus a probe (#234, `src/netlink/Link.h`) | Link setup: WebRTC and the net channel between our peers | It has to decide before a game link exists |
| `SWireHello` (`src/remote/wire/WireVersion.h`) | Client and dedicated server | It decides whether the two can play at all, with no negotiation |
