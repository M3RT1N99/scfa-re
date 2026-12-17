# tools

Development tools for the engine. The main one is **mpemu**, a Go multiplayer test harness: it runs real game instances (retail or rebuilt) against an emulated FAF client and lobby server, on one machine or several, and checks what happened. The folder also holds the runtime observer and a few checkers.

## Contents

| Path | What it is |
|---|---|
| `cmd/mpemu` | Runs multiplayer sessions against an emulated FAF client + lobby server and checks them. `mpemu agent` serves one test PC's players |
| `cmd/mpemu-server` | The hub: icebreaker signalling API, STUN/TURN, the director–agent control channel and a latching game relay. Deployment: [deploy/README.md](deploy/README.md) |
| `cmd/fakegame` | Stand-in for the game process: speaks GPGNet, pings every peer over UDP and reports what it measured (`/loadtime` delays `Idle` as the game's loading does) |
| `cmd/fafclient` | Emulates the mainline FAF client's side of the ICE adapter contract and the lobby server's pairing, so any adapter (FAF's `faf-ice-adapter.jar`, ours) runs unchanged; see [docs/LAUNCHER_ADAPTER_CONTRACT.md](../docs/LAUNCHER_ADAPTER_CONTRACT.md) |
| `setup` (C++) | `scfa-re-setup`, the players' one-step installer for Windows and Linux, built with the engine (CMake target `scfa_re_setup`) and attached to every release by `nightly-release.yml`: checks FAF's client data, Forged Alliance, free space and that the engine isn't running, signs in to FAF and brings FAF's game files when they're missing, downloads the release package for the system, checks it against `SHA256SUMS.txt` and the signed `release.json`, installs it (staged, rolled back on failure) and adds a shortcut; `--check`, `--uninstall`, `--package FILE`, `--version TAG`, `--x86`. FAF's sign-in, the game files, downloads, token sealing and the release check are the game's own code (`src/update`, `src/online`); tests: `scfa_setup_tests` |
| `release-sign` (C++) | `scfa-release-sign`: signs a release's `release.json` with the project's Ed25519 key and checks the signature, with the game's own key and check (`src/update/ReleaseSigning.h`) |
| `cmd/desync-diff` | Compares players' desync dumps from one game and prints the first value that differs (`compare`), rebuilds a missing side from the replay (`rebuild`), and is the desync server's dump receiver (`serve`). See [cmd/desync-diff/README.md](cmd/desync-diff/README.md) |
| `cmd/turnsrv` | `turnsrv` on its own (prints its URLs and one set of credentials), for testing ICE agents such as `scfa_juice_gather` |
| `cmd/control-service` | The dedicated servers' web side: FAF sign-in, roles, tournament allowlists, organised lobbies and players' requests across `server-host` machines, live state cached in Redis and pushed as Server-Sent Events. See [docs/CONTROL_SERVICE.md](../docs/CONTROL_SERVICE.md) |
| `cmd/rtt-probe` | Measures this machine's ping to dedicated-server hosts on their UDP echo (`server-host --rtt-echo`) and prints the median, spread and loss; with `--control` it takes the hosts from `control-service` and reports the result for placement by ping. See [docs/CONTROL_SERVICE.md](../docs/CONTROL_SERVICE.md) |
| `cmd/oidc-mock` | A local OpenID provider (package `oidcmock`) that signs a configured FAF user in without a password, for trying `control-service` without FAF's provider |
| `cmd/server-scenario` | Runs a dedicated-server scenario (`scenarios/server/*.yaml`, `kind: server`) on Linux: the server with remote seats played by `scfa_server_probe` and the rest by AIs, seats killed and started again, then each seat's decode and frame-check counts and a headless playback of the server's replay. Build with `GOOS=linux go build ./cmd/server-scenario`; usage in its doc comment |
| `scenarios/` | YAML scenarios for mpemu; `scenarios/server/` holds those for `cmd/server-scenario` |
| `fontfuzz/` | `scfa_fontfuzz`: fuzzes what a mod's font goes through, the structure check, the cook and the atlas that comes back. Build it with `-DSCFA_FONTFUZZ_SANITIZE=ON` in its own build folder |
| `difffuzz/` | Differential fuzzing of pure leaf functions, retail against recovered, and `scfa_math_dump`, the same functions compared across Windows and Linux; see [difffuzz/README.md](difffuzz/README.md) |
| `sfd-inspect/` | Independent SFD diagnostics and parser tests; see [sfd-inspect/README.md](sfd-inspect/README.md) |

The rest of this page covers mpemu. It is one Go module (`faf-main/tools`): shared packages at the top level, each program in `cmd/<app>`.

| Package | Role |
|---|---|
| `gpgnet` | GPGNet wire codec (int / string / binary data args) and the launcher-side endpoint a game connects to: the original exe, fakegame and builds of ours from before the handoff |
| `handoff` | Games of ours, which have no GPGNet: the launcher's side of the handoff (`/scfahandoff`, [docs/LAUNCHER_HANDOFF.md](../docs/LAUNCHER_HANDOFF.md)) and a stand-in FAF lobby server on 127.0.0.1 (sign-in, `game_host` / `game_join` / `game_launch`, target-game messages, `IceMsg` routing, the API's ICE session, the replay service); `FakeEngine` plays the engine's side in tests |
| `launcher` | The director (lobby-server half): `HostGame`, full-mesh `JoinGame`/`ConnectToPeer`, `DisconnectFromPeer` on leave, per-mode addressing; local seats directly, remote seats through the hub |
| `seat` | One player's game where it runs (client half): GPGNet endpoint, `CreateLobby` on `Idle`, lobby port, adapter and game processes, private prefs; for a game of ours the handoff instead, its messages on the stand-in lobby |
| `hub` | Envelopes, hub server (mailboxes, agent presence, per-run relays, ICE/TURN record forwarding) and client |
| `agent` | Runs seats for a remote director with this machine's paths, streams their records back |
| `icebreaker` | Stand-in for faf-icebreaker (the signalling service faf-pioneer talks to): token, session, SSE events, log upload |
| `bus` | In-process queue replacing RabbitMQ: per-user mailboxes that hold messages until the peer subscribes |
| `turnsrv` | Embedded Pion TURN/STUN replacing eturnal, same shared-secret REST credentials |
| `relay` | UDP pair proxy for runs without WebRTC: latency, jitter, loss, duplication, partitions |
| `journal` | The run's database: every GPGNet message, signalling event, TURN allocation, relay counter and process exit, queryable and mirrored to `journal.jsonl` |
| `scenario` | YAML scenarios, step runner, assertions, interactive console |
| `procs` | Child processes in a kill-on-close job object: nothing survives mpemu |
| `fakegame` | Library behind `cmd/fakegame` |
| `rttprobe` | The ping probe's packet format (shared with `server-host`'s echo) and the prober behind `cmd/rtt-probe`, for the launcher too |
| `fafclient` | Library behind `cmd/fafclient`: the client's JSON-RPC (JJsonRpc framing), adapter launch, lobby-server pairing and `IceMsg` relay |

## Build

```powershell
.\build.ps1          # bin\mpemu.exe, bin\mpemu-server.exe, bin\fakegame.exe, and bin\faf-adapter.exe from ..\..\faf-pioneer if present
.\build.ps1 -Debug   # no optimisation, for Delve / VS Code / GoLand
go test ./...
```

`-Pioneer <path>` points at another faf-pioneer checkout. Without the adapter, mode `ice` needs `-adapter <faf-adapter.exe>`.

## Network modes

| Mode | Game UDP path | Needs |
|---|---|---|
| `direct` | game ↔ game on 127.0.0.1 (across machines: each agent's LAN address) | nothing |
| `relay` | game ↔ mpemu relay ↔ game; links can be impaired or cut | nothing |
| `ice` | game ↔ faf-pioneer adapter ↔ WebRTC data channel ↔ adapter ↔ game, signalled via mpemu's icebreaker, optionally forced through mpemu's TURN | `bin\faf-adapter.exe` |

No Docker, database, RabbitMQ or eturnal is involved: all of it runs inside mpemu.

## Games of ours: the handoff

Our engine takes `/gpgnet` for any featured mod, through FAF's adapter (the legacy launch, [docs/LEGACY_GPGNET.md](../docs/LEGACY_GPGNET.md); `launch: gpgnet` with `init: init_fafdevelop.lua`, scenario `2p-legacy-jar`). Otherwise a FAF client hands it the player's sign-in and the game to play over a one-time loopback channel, and the game signs in to FAF's lobby server and runs the lobby and every peer link itself ([docs/LAUNCHER_HANDOFF.md](../docs/LAUNCHER_HANDOFF.md), [docs/LAUNCHER_NATIVE_NETWORK.md](../docs/LAUNCHER_NATIVE_NETWORK.md)). mpemu plays both: the client's side of the handoff, and the lobby server (package `handoff`, on 127.0.0.1 only).

**Which seats.** mpemu reads each player's exe's version resource, as a FAF client does: `ScfaOutsideLaunch` `handoff-signed` is a game of ours started by a handoff; anything else, or no version resource (the original `ForgedAlliance.exe`, fakegame, builds of ours from before the handoff), keeps `/gpgnet` exactly as before. `launch: handoff | gpgnet` on `game` or on a player overrides the file (a Linux build has no version resource).

**What a seat of ours does:**

1. It opens the player's account in the run's stand-in lobby and listens on 127.0.0.1 with a new nonce, then starts the game with `/scfahandoff 127.0.0.1:<port> <nonce>` in place of `/gpgnet ...`; every other switch stays (`/windowed`, `/log`, `/prefs`, `/players`, `/team`, `/startspot`, `/gameoptions`, `/nativenet`, `/nativenetbind`, ...). The game's environment points its in-game launcher at the lobby: `SCFA_ONLINE_WS`, `SCFA_ONLINE_API`, `SCFA_ONLINE_USER_SERVICE`, `SCFA_ONLINE_OAUTH`, `SCFA_ONLINE_CHAT` and `SCFA_ONLINE_TEST_UNIQUE_ID` (the `SCFA_` names win over the `FAF_` ones the engine also reads).
2. It checks the game's hello and nonce and answers with a token of that player and the intent: the host (the scenario's first `host:` step, else the first player) `{"kind": "host", "title", "map"}` on the scenario's map and the featured mod the game was started on; every other player `{"kind": "join", "game": "<game id>"}`, the uid the lobby gives the host's game (`gameId`, default 100). The answer comes at once: the engine waits only 15 s for it. A `{"want": "token"}` gets a fresh token; the game's states (`signed_in`, `asked`, `lobby`, `game`, `ended`, `failed`) are journaled as `handoff` records.
3. The lobby signs the game in by that token (`session`, `auth`, `welcome` with the seat's name and uid as `me`), lists the game (`game_info`), answers `game_host` with `game_launch` at once, and holds each `game_join` until the host's game reports `GameState Lobby`. The game then fetches its ICE session from the lobby's API (`/ice/session/game/<uid>`: the ICE servers and `forceRelay` the mode gives that player) and, inside the process, sends itself `IceServers` and `CreateLobby`; mpemu sends neither.
4. From there the director drives it as before: `HostGame`, `JoinGame` / `ConnectToPeer` (in the lobby server's form, the lower id offering), `DisconnectFromPeer` and `send:` steps go to the game as `{"command", "target": "game", "args"}` on its lobby connection, and everything the game sends (`GameState`, `GameEnded`, `Desync`, `Stats`, ...) comes back the same way. They are journaled as `gpgnet.out` / `gpgnet.in`, and the lobby connection's start and end as `gpgnet.connect` / `gpgnet.close`, so scenarios and their checks read the same. The lobby routes `IceMsg [receiver, text]` to the receiver as `IceMsg [sender, text]`, to a seat behind FAF's adapter through the run's IceMsg relay. Lobby events are `lobby.event` records.
5. `saveReplays`: the in-game launcher streams the replay to FAF's replay service instead of `/savereplay`, so the lobby's replay service writes it to `<run>\replay-<uid>.scfareplay`.

**Per mode:**

| Mode | Games of ours |
|---|---|
| `direct` | handoff, native links on host candidates; every player must be ours (the original exe's plain UDP links can't meet ICE) |
| `relay` | the same, with no relay between the games: `link:` steps and `isolate:` / `restore:` shape every netlink link's own sends (`SCFA_NETLINK_TEST_SHAPING`; `from` and `to` aren't told apart, `isolate` blocks the player's links, `restore` clears every impairment) |
| `contract` | `adapter: native` players are ours, started by a handoff, with mpemu's TURN servers; `jar` and native adapters stay for the original exe, which speaks GPGNet with them. A host behind the jar is listed in the stand-in lobby for ours to join |
| `ice`, `server` | refused: every game there is started with `/gpgnet` |

Refused before anything starts, with the reason: a player of ours on an agent or with a hub (the lobby is on this machine's loopback), an init file that names no featured mod (`init.lua`; the engine hosts and joins only on `init_<mod>.lua`'s mod), and a `rejoin:` step for a game of ours (the scenario ends `NOT RUNNABLE`): the game holds its own lobby connection and dies with it, so no launcher replays `JoinGame` and `ConnectToPeer` to a game that starts again ([docs/LAUNCHER_NATIVE_NETWORK.md](../docs/LAUNCHER_NATIVE_NETWORK.md#when-the-game-crashes-in-a-match)). Rejoin scenarios still run with the original exe and with builds from before the handoff. The rig has no matchmaker queues, so no seat gets the `queue` intent.

## Use

```powershell
# Check the whole stack without the game (no windows): all modes, plus the multi-machine path with a local hub and two agent processes.
.\bin\mpemu.exe selftest

# N instances, host + join, then an interactive console (help lists the commands).
.\bin\mpemu.exe lobby -n 2 -mode relay
.\bin\mpemu.exe lobby -n 2 -mode ice -force-relay

# A scripted scenario; exit code 0 = PASS. Output lands in runs\<time>-<name>\.
.\bin\mpemu.exe run scenarios\2p-direct-smoke.yaml
.\bin\mpemu.exe run scenarios\2p-recovered-vs-original.yaml
```

### Scenarios

| File | Checks |
|---|---|
| `2p-direct-smoke.yaml` | Baseline: two shipped-game instances launch and play 2 minutes, no desync, no crash |
| `2p-ice-turn.yaml` | The production path: faf-pioneer adapters, TURN relay forced (`relayOnly`, `minTurnAllocations`) |
| `3p-relay-lag-and-drop.yaml` | 150 ms ± 30 ms and 3 % loss on one link, a 20 s partition, then a crash; survivors stay in sync |
| `3p-kill-uneven-leaver-data.yaml` | A killed player nobody is told about, after one survivor lost 1.5 s of its data; both survivors eject it through their Connectivity dialogs and must end its command source on the same tick |
| `3p-kill-eject-race.yaml` | The same with ~1 beat of difference and one survivor ejecting at once: reproduces the retail eject race (game 27869686). Fails whenever the difference is exactly one beat |
| `2p-recovered-vs-original.yaml` | Recovered `main.exe` against `ForgedAlliance.exe` in one match; divergence shows up as a `Desync` report |
| `2p-recovered-hosts-original.yaml` | Recovered `main.exe` hosts, retail joins: the host-side lobby path |
| `2p-main-x86-vs-x64.yaml` | Our x86 `main.exe` against our x64 `main_x64.exe` (`-prebuilt`: with prebuilt bases, so the checksums cover a running economy); `2p-main-x86-vs-x86.yaml` is its baseline |
| `3p-original-x86-x64-ai.yaml` | Retail, our x86 and our x64 in one AI-driven free-for-all ([live multiplayer parity](../docs/RETAIL_REPLAY_PARITY.md)); `3p-retail-control-ai.yaml` is the all-retail control |
| `2p-debug-main.yaml` | Player 2 is started by you under the debugger; mpemu prints its command line and waits |

Variants ending in `-synclog` add `/synclog` on every client: one checksum log per beat, so the first diverging input can be found by diffing the same beat's logs.

### What every game instance gets

```
/init <FAF bin>\init.lua /nobugreport /gpgnet 127.0.0.1:<port> /log <run>\game-<uid>.log
/windowed 1600 1000 /players N /team T /startspot S /nosound /prefs mpemu-p<uid>.prefs /position x y
```

A game of ours gets `/scfahandoff 127.0.0.1:<port> <nonce>` where the others get `/gpgnet 127.0.0.1:<port>`, `/nativenet`, and no `/savereplay` (see [Games of ours](#games-of-ours-the-handoff)).

- **Always windowed.** `/windowed W H` is always passed (the engine's own flag, 0x008D02D0), and a scenario with `/fullscreen` is rejected when it loads. Size: `game.window`.
- **Private preferences.** The engine resolves `/prefs` as a *file name inside* `%LOCALAPPDATA%\Gas Powered Games\Supreme Commander Forged Alliance`; a path silently gives empty preferences. Each instance gets a copy of `Game.prefs` there as `mpemu-p<uid>.prefs`, moved into the run directory afterwards. Your `Game.prefs` is never written. `prefs: shared` turns this off.
- **Autolobby** (`lobby: auto`) launches by itself once every player is connected to every other. It indexes players by start spot, so start spots must be 1..N and unique (mpemu assigns them).

## Several machines

```
 director (mpemu run/lobby)        agent (mpemu agent)         agent (mpemu agent)
   local seats                       seats on PC 2                seats on PC 3
        \                                 |                            /
         `------------ outbound HTTPS to the hub (mpemu-server) ------'
                      icebreaker + TURN + control + game relay
```

- **Connections:** everyone connects *to* the hub, so NAT on any side is fine. Players name the agent that runs them (`agent: pc2`; empty = the director's machine).
- **Modes:** `direct` uses the LAN addresses the agents advertise; `relay` sends every pair through the hub's relay, which learns each game's public address from its first packet (impairment and partitions work as locally); `ice` uses the hub's icebreaker and TURN.
- **Host names** in `JoinGame` and `ConnectToPeer` are resolved by each seat on its own machine, so a hub name that resolves differently in the LAN and on the internet still works.
- **TLS:** the API is TLS under a key derived from the secret, so a hub known only by an internal DNS name needs no certificate. [deploy/README.md](deploy/README.md) covers the deployed hubs and how to install another.

Hub URL and secret come from the environment, never from committed files:

```powershell
$env:MPEMU_HUB = 'https://faftest.zontwelg.net:8443'     # internet hub (altair); LAN: https://<lan-hub-host>:8443
$env:MPEMU_SECRET_FILE = "$env:APPDATA\mpemu\secret"     # same secret everywhere
.\bin\mpemu.exe selftest -remote                         # check the hub from this PC (fakegame, no windows)
.\bin\mpemu.exe agent -name pc2                          # on every PC with players
.\bin\mpemu.exe lobby -n 2 -agents ",pc2" -mode relay    # director; player 1 here, player 2 on pc2
```

## Scenario format

```yaml
name: example
timeout: 10m
mode: relay                # direct | relay | ice
lobby: auto                # auto | normal
map: SCMP_009              # map folder name for HostGame
game:
  exe: '%ProgramData%\FAForever\bin\ForgedAlliance.exe'
  window: { width: 1600, height: 1000 }
  nosound: true
  tile: true
  spawn: true              # false: print the command line and wait (debugger)
  saveReplays: true        # each instance records <run>\replay-<uid>.scfareplay
  launch: handoff          # gpgnet | handoff; empty reads each exe's version resource (a player may override it)
ice: { forceRelay: false, noTurn: false, logLevel: 0 }
link: { latency: 0ms }     # default impairment for new relay links
players:
  - { uid: 1, name: Alpha }
  - { uid: 2, name: Bravo, exe: '%ProgramData%\FAForever\bin\main.exe' }
steps:
  - start: all
  - host: 1
  - join: others
  - waitState: { uids: all, state: Launching, timeout: 5m }
  - wait: 60s
  - link: { from: 1, to: 2, latency: 150ms, jitter: 20ms, loss: 0.02 }   # oneWay: true for one direction
  - isolate: 2             # cut all of player 2's links; restore: 2 undoes it
  - kill: 2                # terminate, as a crash would
  - send: { uid: 1, cmd: Chat, args: [hello] }
  - waitMessage: { uid: 1, cmd: GameState, arg: Ended, timeout: 20m }
  - check: { noDesync: true }
  - interactive: true      # console until "continue" / "quit"
expect:
  allLaunched: true
  noDesync: true
  noCrash: true            # no game/adapter exited unless mpemu killed it
  present: [{ uid: 2, cmd: GameState, arg: Launching }]
  absent:  [{ cmd: Bottleneck }]
  minTurnAllocations: 2
  relayOnly: true
  peerStats: { minAnswered: 20, maxAvgRtt: 50ms, maxLoss: 0.02 }   # fakegame only
  logsAgree:               # these players' game logs match the same lines (groups compared)
    - { uids: [1, 2], pattern: '(Army \d+ \S+) has been abandoned by all players' }
```

## Debugging

- **The engine:** set `spawn: false` on a player (see `2p-debug-main.yaml`). mpemu prints the exact working directory and arguments, and writes `debug-args-<uid>.txt` and `start-game-<uid>.cmd` into the run directory. Run the exe from `%ProgramData%\FAForever\bin`; elsewhere it dies at startup. A game of ours also needs the stand-in lobby's `SCFA_ONLINE_*` variables, which mpemu prints and `start-game-<uid>.cmd` sets; its handoff takes one game, so start it once per run.
- **The Go side:** everything except the games and adapters runs in the one mpemu process: `dlv debug ./cmd/mpemu -- lobby -n 2`.
- **The adapter:** `mpemu-server` gives you the icebreaker and TURN on fixed ports and prints ready-made access tokens. Run `faf-adapter` under a debugger against it.
- **After the fact:** `journal.jsonl` holds the whole run, `result.json` the verdict. In `ice` mode the icebreaker's `GET /debug/state` shows members, pending queue depth and TURN allocations live.

## Known limits

- **faf-pioneer offer race:** faf-pioneer restarts a peer whose first WebRTC offer is still unanswered when `ConnectToPeer` arrives (`addPeerIfMissing` treats the peer as inactive, and `scheduleReconnection` only spares peers in the `connecting` state). The other side is never told, so it answers the old offer and the two never agree again ("stable->SetRemote(answer)"). The real game loads for seconds before `Idle`, and ICE usually finishes in that time; through a distant TURN server a game that is ready almost at once hits the race every time. The remote ICE selftest therefore gives fakegame `/loadtime 4s`; drop that to reproduce the bug.
- **faf-pioneer message limits:** its GPGNet reader (`faf/stream_reader.go`) drops the connection on a message with more than 10 arguments or a string over 64 KiB. End-of-game `JsonStats` exceeds that in larger games, so in `ice` mode the adapter can lose its launcher link exactly at game end. mpemu's own codec has no such limit.
- **One GPU:** several instances share it, so mpemu keeps them windowed; exclusive fullscreen instances fail to create their D3D9 device.
- **Games of ours reach the control service:** once signed in, the in-game launcher follows our control services' lobbies: those listed in `control-services.txt` in `%LOCALAPPDATA%\scfa-re\online`, else the built-in one on the internet (`OnlineLauncher.cpp` `ControlServiceAddresses`), with the test token. `SCFA_ONLINE_CONTROL` only adds to that list, so a run of games of ours is loopback-only only on a machine whose `control-services.txt` exists (an empty file lists none).
