# Architecture

How the engine is put together, in diagrams. Each view answers one question; the pages linked under each one go into the details.

1. [Programs and services](#1-programs-and-services): what gets built, and what it talks to.
2. [Source layers](#2-source-layers): which folder may use which.
3. [Threads](#3-threads): what runs where in the game process.
4. [One beat, from click to screen](#4-one-beat-from-click-to-screen): the lockstep pipeline.
5. [Inside a sim beat](#5-inside-a-sim-beat): the order of work in `Sim::AdvanceBeat`.
6. [Rendering](#6-rendering): renderer backends and the order of a frame.
7. [Lockstep networking](#7-lockstep-networking): how game datagrams reach the other players.
8. [Client-server games](#8-client-server-games): the dedicated server and the client without a sim.
9. [Online services](#9-online-services): sign-in, lobbies, replays.

*Snapshot: 14/12/2026. Class and file names are the ones in `src/`; a beat is one sim step, 10 per second of game time.*

## 1. Programs and services

```mermaid
flowchart LR
    subgraph built["Built from this repository"]
        game["main_x64.exe<br/>game client + in-game launcher"]
        editor["ScfaEditor_x64.exe<br/>map editor"]
        headless["headless_x64<br/>replays, parity, tools"]
        server["server_x64 / server<br/>dedicated server, one per lobby"]
        host["server-host<br/>starts servers per lobby"]
        ctl["control-service<br/>master server"]
    end
    subgraph faf["FAF services"]
        lobby["Lobby server"]
        api["User service / API<br/>sign-in, vault"]
        replays["Replay service"]
        turn["STUN / TURN"]
    end
    gamedata[("FAF game files<br/>Lua, blueprints, maps")]

    game --> gamedata
    editor --> gamedata
    headless --> gamedata
    server --> gamedata
    game -- "sign-in, lobby, matchmaker" --> lobby
    game --> api
    game -- "live replay" --> replays
    game -- "ICE" --> turn
    game -- "games list, hosting" --> ctl
    host -- "register, heartbeat" --> ctl
    host --> server
    game == "views / orders" ==> server
    editor --> api
```

| Program | Target | What it is | Entry point | More |
|---|---|---|---|---|
| `main_x64.exe` (`main.exe` on x86) | `scfa_main` | The game: window, renderer, UI, sim, network, and the in-game launcher | `src/moho/app/WinMain.cpp`, `CScApp` | [LAUNCHER_HANDOFF.md](../network/LAUNCHER_HANDOFF.md) |
| `ScfaEditor_x64.exe` | `scfa_editor` | Map editor on the same engine, D3D12 or Vulkan | `src/editor/EdMain.cpp` | [MAP_EDITOR.md](../playing/MAP_EDITOR.md) |
| `headless_x64` | `headless` | The sim with no window: replay playback, checksum checks, dumps for tools | `src/headless/HeadlessMain.cpp` | [RETAIL_REPLAY_PARITY.md](RETAIL_REPLAY_PARITY.md) |
| `server_x64` / `server` | `server` | Dedicated server: the sim, seats, per-player views; no window, D3D or XACT | `src/server/ServerMain.cpp` | [CLIENT_SERVER.md](../servers/CLIENT_SERVER.md) |
| `server-host`, `control-service` | Go, `tools/cmd/` | Host agent and master server for server games | `tools/cmd/*/main.go` | [CONTROL_SERVICE.md](../servers/CONTROL_SERVICE.md), [SERVER_DASHBOARD.md](../servers/SERVER_DASHBOARD.md) |

The game and the editor link the object library `scfa_engine`, which holds the whole engine. Headless and the server link `scfa_sim`, the same objects without UI, graphics and audio (`src/CMakeLists.txt`), so a sim change that reaches for those fails to link there. The sim is the same compiled code in all four.

## 2. Source layers

```mermaid
flowchart TB
    subgraph apps["Programs"]
        app["moho/app<br/>CScApp, WinMain, launcher UI"]
        ed["editor"]
        hl["headless"]
        srv["server"]
    end
    subgraph modes["Network modes and online"]
        online["online<br/>FAF sign-in, lobby, vault, replays"]
        netlink["netlink<br/>ICE links: libjuice, WebRTC"]
        remote["remote<br/>server views, client rebuild"]
        rnet["remote/net<br/>NetChannel: reliable, encrypted UDP"]
    end
    subgraph moho["moho: the engine"]
        sim["sim, entity, unit, ai, path,<br/>collision, projectile, vision"]
        user["render, ui, audio, effects,<br/>particles, terrain, movie"]
        mnet["net<br/>client manager, lobby, UDP connector"]
        shared["lua, script, task, resource,<br/>serialization, math, core"]
    end
    subgraph base["Foundation"]
        gal["scfa/gal<br/>graphics abstraction + backends"]
        gcore["scfa/core<br/>reflection, streams, containers"]
        lua["lua<br/>Lua 5.0 VM, LuaPlus"]
        legacy["legacy<br/>containers, math, threads"]
        platform["platform<br/>Windows, POSIX, SDL"]
    end

    apps --> modes
    apps --> moho
    modes --> moho
    remote --> rnet
    netlink --> rnet
    sim --> shared
    user --> shared
    user --> gal
    mnet --> shared
    moho --> base
    gal --> platform
```

- **Sim code is everything that changes the game's result.** It must stay bit for bit equal to retail; CONTRIBUTING.md lists the sim folders and the rules for changing them. Render, UI and audio only read what the sim publishes.
- **`moho/net` is the retail lockstep network**; `netlink`, `remote` and `online` are this engine's additions on top of it, and leave the lockstep packets as retail sends them.
- **`platform`** is the only place that names an operating system; everything above it uses `SCFA_PLATFORM_WINDOWS` / `_POSIX` (`src/platform/PlatformDefines.h`).

## 3. Threads

```mermaid
flowchart LR
    subgraph main["Main thread"]
        m1["window messages, input"]
        m2["UI Lua state, CUIManager"]
        m3["CWldSession::DoBeat<br/>apply sync packet"]
        m4["render a frame"]
    end
    subgraph issue["Issue thread<br/>CSimDriver::ThreadRun"]
        i1["pace beats: sim rate, net_Lag"]
        i2["beat the client manager"]
    end
    subgraph simt["Sim thread<br/>CSimDriver::ThreadCreateSim"]
        s1["decode commands"]
        s2["Sim::AdvanceBeat<br/>sim Lua state"]
        s3["Sim::Sync"]
    end
    simw["Sim worker pool<br/>CSimWorkerPool"]
    userw["User worker pool<br/>CUserWorkerPool"]
    netth["libjuice / libdatachannel<br/>threads"]

    i2 -- "beats ready" --> s1
    s2 -- "parallel phases" --> simw
    s3 -- "SSyncData queue" --> m3
    m4 -- "decals, fog circles" --> userw
    netth -- "datagrams" --> i2
```

| Thread | Does | Code |
|---|---|---|
| Main | Window, input, the UI's Lua state, applying each beat's sync packet to the user-side world, rendering | `CScApp::Main`, `CWldSession`, `WRenViewport` |
| Issue | Decides the last beat that may be issued, from the sim rate and `net_Lag`, advances the marshaller to it, and lets the sim run once the clients have supplied a beat | `CSimDriver::ThreadRun` |
| Sim | Builds the sim, then runs every beat: decode commands, `Sim::AdvanceBeat`, `Sim::Sync`, checksum | `CSimDriver::ThreadCreateSim` |
| Sim workers | Work inside a beat that is provably the same in parallel as serial (recon, entity coordinates, sync packets, path searches). Each job runs under the sim thread's FPU state | `src/moho/sim/SimWorkerPool.h` |
| User workers | Main-thread jobs split up with the same result and order (decals, fog-of-war circles) | `src/moho/app/UserWorkerPool.h` |
| Link threads | libjuice and libdatachannel run their own threads and hand received datagrams in | `src/netlink/Link.h`, `WebRtc.h` |

The sim thread runs at 24-bit x87 precision, as retail did; `/threadplacement` can pin the main, sim and issue threads to cores of their own (`src/moho/core/ThreadPlacement.h`). [PERFORMANCE.md](../measurements/PERFORMANCE.md) and [SWITCHES.md](../reference/SWITCHES.md) cover the parallel phases and the switch that turns each one off.

Every place in `src` that starts a thread, the work it does and the place it asks for are listed in the one table `kThreadStarts` in `tests/launch/ThreadRules.cpp`, which the architecture tests hold to the sources. Threads that load ahead or work in the background give way below the frame and the simulation. While a frame waits for a file that one of them is loading, that thread is lifted (`platform::LoaderLift`). Some threads ask for nothing yet: the table says which. On macOS these stand with the loaders, also one that a frame may wait for, as the builder of a drawing pipeline ([#1059](https://github.com/Draiget/scfa-re/issues/1059)). On Linux and Android giving way is the policy `SCHED_BATCH`: a loader that wakes up waits for the turn of the thread that runs, and one that computes without a pause still gets its full share of a busy processor. On macOS, a process that never takes an application role (a dedicated server, or a headless run started from a terminal) has its top quality-of-service classes treated as the default one, so there the classes above do not separate the frame, the simulation and the loaders. On Windows, three threads keep a higher priority than the frame and the simulation, as they did before: the issue thread at `THREAD_PRIORITY_HIGHEST`, the UDP connector at priority 2 and the frame sampler at `THREAD_PRIORITY_TIME_CRITICAL`.

## 4. One beat, from click to screen

A lockstep game: every player runs the whole sim, and beat `N` runs only when every player's commands for it have arrived.

```mermaid
sequenceDiagram
    autonumber
    actor P as Player
    participant UI as UI Lua (main thread)
    participant M as CMarshaller
    participant CM as CClientManagerImpl
    participant Peers as Other players
    participant D as CDecoder (sim thread)
    participant S as Sim
    participant W as CWldSession (main thread)
    participant R as Renderer

    P->>UI: click: move order
    UI->>M: ICommandSink call (IssueCommand)
    M->>CM: CMDST_* message for the next issued beat
    CM->>Peers: this player's stream (CNetClient per peer)
    Peers-->>CM: their streams for the same beat
    CM->>D: merged command stream for beat N
    Note over D: every message is also appended to the replay
    D->>S: commands applied under each command source
    S->>S: AdvanceBeat (section 5)
    S->>S: Sync: SSyncData for the focus army
    S-->>CM: VerifyChecksum (MD5 of the sim state)
    S-->>W: SSyncData queued (GetSyncData)
    W->>W: DoBeat: create, update, delete user entities
    W->>R: interpolated between beats every frame
```

- **Clients** behind `CClientManagerImpl` (`src/moho/net`) are all `IClient`s: `CLocalClient` for this player, `CNetClient` for each other player, `CReplayClient` when playing a replay file, `CNullClient` as a placeholder. A replay is the same merged command stream read back from a file, which is why headless can play it and compare checksums.
- **Checksums** go to every player; a mismatch is a desync. [DESYNC_DIAGNOSTICS.md](../network/DESYNC_DIAGNOSTICS.md) covers the recorder that dumps the state when one happens.
- **`SSyncData`** (`src/moho/sim/SimDriver.h`) is the only way sim state reaches the user side: new and updated entities and units, deleted ids, commands, army stats, audio requests, decals, poses, camera shakes. Render code never reads `Sim`.

## 5. Inside a sim beat

The order of `Sim::AdvanceBeat` (`src/moho/sim/SimTick.cpp`), named after its profiler zones. Steps marked *parallel* can use the sim workers; their results equal the serial order.

```mermaid
flowchart TB
    a["RulesUpdate<br/>blueprint and rules hooks into sim Lua"] --> b["PathUpdate<br/>background path budget"]
    b --> c["ArmiesTick<br/>each army's OnTick; path searches ahead (parallel)"]
    c --> d["TaskStages<br/>unit tasks, sim Lua threads, disk watcher"]
    d --> e["Recon<br/>intel, blips (parallel + serial)"]
    e --> f["EffectManager, FormationDb"]
    f --> g["KillCleanup"]
    g --> h["AdvanceCoords<br/>entity transforms, position history,<br/>collision bounds (parallel)"]
    h --> i["ExtraUnitData, DeletionQueue,<br/>EffectDecalCleanup"]
    i --> j["Checksum<br/>every sim_ChecksumPeriod beats"]
    j --> k["LuaGC<br/>full sim Lua collection every 70 ticks"]
    k --> sync["CSimDriver: Sim::Sync -> SSyncData (parallel walk)<br/>VerifyChecksum"]
```

Game logic beyond the engine lives in FAF's Lua (units, weapons, AI), run by the sim's Lua state on the sim thread. The engine side of each Lua call is listed under `src/moho/*/…LuaFunction*`. [RETAIL_REPLAY_PARITY.md](RETAIL_REPLAY_PARITY.md) explains how parity with retail is measured.

## 6. Rendering

```mermaid
flowchart TB
    subgraph user["User-side world (main thread)"]
        sess["CWldSession<br/>user entities, interpolated"]
        ui["CUIManager<br/>Maui controls, world views"]
    end
    subgraph moho_r["moho/render"]
        vp["WRenViewport::Render<br/>per world view"]
        feat["features: shadows, AO, dynamic lights,<br/>water, ray tracing, post effects"]
        d3d["CD3DDevice, ID3D* sheets"]
    end
    subgraph gal["scfa/gal"]
        dev["Device, Effect, PipelineState,<br/>buffers, textures, targets"]
        fx["effects: .fx from game files<br/>translated at load time"]
    end
    subgraph backends["scfa/gal/backends"]
        b12["Direct3D 12<br/>DXIL via DXC"]
        bvk["Vulkan 1.1+<br/>SPIR-V via DXC"]
        b11["Direct3D 11<br/>Effects 11"]
        b9["Direct3D 9 / 10<br/>as shipped"]
    end

    sess --> vp
    ui --> vp
    vp --> feat
    feat --> d3d
    d3d --> dev
    dev --> fx
    dev --> b12
    dev --> bvk
    dev --> b11
    dev --> b9
```

The order of one world view in `WRenViewport::RenderWorldView` (`src/moho/app/WRenViewport.cpp`):

```mermaid
flowchart LR
    sky["Sky dome"] --> tn["Terrain normals"] --> sh["Shadows<br/>sun cascades"] --> ter["Composite terrain"] --> refl["Reflections"]
    refl --> mesh["Meshes"] --> cloud["Cloud shadows"] --> eff["Effects<br/>particles, beams"]
    eff --> wat["Water mask, refraction copy,<br/>water, rain, precipitation"]
    wat --> bound["Playable boundary,<br/>fog of war"] --> refr["Refracting effects"] --> post["Post effects<br/>TAA / FXAA / SMAA, bloom, HDR"]
```

- **Backend choice:** newest that starts, falling back in order (`CScApp::CreateDevice`, `RendererAttemptOrder`); x64 tries Direct3D 12, Vulkan, Direct3D 11, then Direct3D 9. [RENDERER_BACKENDS.md](../graphics/RENDERER_BACKENDS.md).
- **Shaders:** the game's `.fx` files are preprocessed and patched at load time; Direct3D 12 and Vulkan compile them through the engine's effect layer (`src/scfa/gal/effects`) with DXC and keep a pipeline cache on disk.
- **Features** each have their own page: [SHADOW_FILTERING.md](../graphics/SHADOW_FILTERING.md), [AMBIENT_OCCLUSION.md](../graphics/AMBIENT_OCCLUSION.md), [DYNAMIC_LIGHTS.md](../graphics/DYNAMIC_LIGHTS.md), [LIGHTING_V2.md](../graphics/LIGHTING_V2.md), [WATER_SIMULATION.md](../graphics/WATER_SIMULATION.md), [WATER_REFLECTIONS.md](../graphics/WATER_REFLECTIONS.md), [RAY_TRACING.md](../graphics/RAY_TRACING.md), [DISPLAY.md](../playing/DISPLAY.md). None of them feeds back into the sim.

## 7. Lockstep networking

The lobby and the game's packets are retail's (`CMatchLobby`, `CNetUDPConnection`). What changes is the path each datagram takes.

```mermaid
flowchart LR
    subgraph game["Game process"]
        lobbyc["CMatchLobby<br/>lobby"]
        cm["CClientManagerImpl"]
        conn["CNetUDPConnector<br/>one per game"]
        pt{"peer transport<br/>for this address?"}
        sock["UDP socket<br/>retail path"]
        gc["NetChannel game channel<br/>both ends on our engine"]
        link["netlink::Link<br/>ICE on libjuice"]
        rtc["WebRtcChannel<br/>libdatachannel"]
    end
    peer_ours["Player on this engine"]
    peer_adapter["Player on another build<br/>through FAF's ICE adapter"]

    lobbyc --> conn
    cm --> conn
    conn --> pt
    pt -- "no" --> sock
    pt -- "yes" --> gc
    gc --> link
    gc --> rtc
    pt -- "yes, retail packets" --> link
    link -- "adapter-compatible ICE" --> peer_adapter
    link --> peer_ours
    rtc --> peer_ours
```

- **Peer transports** (`src/moho/net/NetPeerTransport.h`, issue #232) sit beside `CNetUDPConnector`: a datagram for an address with a transport goes there instead of the socket, and incoming datagrams enter the same receive path.
- **Native ICE** (`src/moho/net/NetlinkPeers.h`, `src/netlink/`): one `netlink::Link` per peer, behaving on the wire like a link of FAF's Java ICE adapter, so players on other builds can join. Between two of our builds the link can be WebRTC instead.
- **Game channel:** when both ends run this engine (asked once through the peer announcement, `src/moho/net/PeerFeatures.h`), the game stream rides a `NetChannel`: acks, resends, redundant copies of game datagrams, XChaCha20-Poly1305 with keys from the players' ICE credentials. [NET_CHANNEL.md](../network/NET_CHANNEL.md), [PEER_FEATURES.md](../modding/PEER_FEATURES.md).
- **Pacing:** `LagControl` sets the order delay from the slowest peer's round trip when `net_LagAuto` is on (`src/moho/net/LagControl.h`).

How a link is set up, with the game signed in to FAF's lobby server itself (no GPGNet, no ICE adapter):

```mermaid
sequenceDiagram
    autonumber
    participant A as Game A (launcher + engine)
    participant L as FAF lobby server
    participant B as Game B (launcher + engine)

    A->>L: sign in (access token), join game
    L-->>A: IceServers, JoinGame / ConnectToPeer (offer = 1)
    L-->>B: ConnectToPeer A (offer = 0)
    A->>L: IceMsg [B, candidates]
    L-->>B: IceMsg [A, candidates]
    B->>L: IceMsg [A, candidates]
    L-->>A: IceMsg [B, candidates]
    A-->>B: ICE checks, then game datagrams ('d' + datagram)
    Note over A,B: CMatchLobby and the game run over this link as over a socket
```

[LAUNCHER_NATIVE_NETWORK.md](../network/LAUNCHER_NATIVE_NETWORK.md) lists the messages; [LAUNCHER_LINK_MESSAGES.md](../network/LAUNCHER_LINK_MESSAGES.md) the launcher link; [NETWORK_COMPARISON.md](../measurements/NETWORK_COMPARISON.md) the measurements.

## 8. Client-server games

One server runs the only sim; each player's game has no sim and shows what the server sends.

```mermaid
flowchart LR
    subgraph srv["server process"]
        snet["CServerNet<br/>own thread, UDP socket"]
        seats["CServerClient<br/>one seat per player"]
        ssim["CSimDriver + Sim<br/>same sim code"]
        route["SyncRouting<br/>per-army Sync tables"]
        views["ServerViews<br/>per-army frames, own threads"]
        oracle["Visibility oracle<br/>what the army may see"]
        rlog["Replay log"]
    end
    subgraph cli["Player's game"]
        ndrv["CNetworkSimDriver<br/>no sim"]
        svc["CServerViewClient<br/>merge own + team frames"]
        reb["CSyncRebuilder<br/>frames -> SSyncData"]
        buf["CInterpBuffer<br/>a few beats of delay"]
        pred["COwnUnitPredictor<br/>own units ahead"]
        sess["CWldSession::DoBeat<br/>render as usual"]
    end

    ndrv -- "orders (CMarshaller messages)" --> snet
    snet --> seats --> ssim
    ssim --> route --> views
    ssim --> views
    oracle --> views
    ssim --> rlog
    views -- "View frames, reliable NetChannel" --> svc
    svc --> reb --> buf --> sess
    pred --> sess
```

- **Seats don't wait:** each beat the server issues is queued on every seat whatever its player sent, so one slow player holds nobody up (`src/remote/ServerClient.h`).
- **Views:** each army's frame is the world as that army's lockstep client would hold it, minus what the visibility oracle withholds, encoded against the previous frame (`src/remote/ViewFrames.h`, `src/server/ServerViews.h`).
- **On the client** the rebuilt `SSyncData` goes into the same `CWldSession::DoBeat` as in lockstep, so UI and rendering don't know which mode they are in. `net_ClientPredict` shows the player's own units where the server will have them.
- **Before launch** the lobby runs through the server's relay (`src/server/RoomRelay.h`) with the same `CMatchLobby` messages.

[CLIENT_SERVER.md](../servers/CLIENT_SERVER.md), [CONTROL_SERVICE.md](../servers/CONTROL_SERVICE.md), [SERVER_NETWORK_MEASUREMENTS.md](../measurements/SERVER_NETWORK_MEASUREMENTS.md), [MULTIPLAYER_SAVES.md](../playing/MULTIPLAYER_SAVES.md).

## 9. Online services

The in-game launcher (`src/moho/app/OnlineLauncher.cpp`, `src/online/`) does what FAF's client does for the game, in the same process.

```mermaid
flowchart LR
    subgraph proc["Game process"]
        launcher["Launcher UI"]
        auth["FafAuth<br/>OAuth sign-in"]
        fss["FafServerSession<br/>lobby WebSocket"]
        glink["GameLink<br/>launcher link, in memory"]
        engine["Engine: CMatchLobby,<br/>netlink peers"]
        rr["ReplayRelay"]
        cs["ControlService client"]
        upd["LauncherUpdates<br/>engine + game files"]
        handoff["LauncherHandoff<br/>/scfahandoff"]
    end
    fafclient["FAF client<br/>optional"]
    hydra["FAF sign-in"]
    lobby["FAF lobby server"]
    replay["FAF replay service"]
    own["Replay folder, FAF/<br/>the player's own copy"]
    ctl["control-service"]
    rel["GitHub releases"]

    launcher --> auth --> hydra
    launcher --> fss --> lobby
    fss <--> glink <--> engine
    engine --> rr --> replay
    rr -- "the recording, once the game ends or the player quits" --> own
    launcher --> cs --> ctl
    launcher --> upd --> rel
    fafclient -- "token + what to play" --> handoff --> fss
```

- **GPGNet only for the legacy launch:** the game signs in to FAF's lobby server itself; the lobby's messages for the game reach the engine through `GameLink` in memory. FAF's client, when used, only hands over the sign-in and the game to join ([LAUNCHER_HANDOFF.md](../network/LAUNCHER_HANDOFF.md)). FAF's unchanged Java client can start it over GPGNet and its ICE adapter, for any featured mod ([LEGACY_GPGNET.md](../network/LEGACY_GPGNET.md)).
- **Server games** are listed live from the control service and joined like FAF games ([CONTROL_SERVICE.md](../servers/CONTROL_SERVICE.md)).
