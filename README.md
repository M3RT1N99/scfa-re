<div align="center">

<img src="docs/images/logo.png" alt="scfa-re logo" width="160">

# scfa-re

**A modern C++23 engine for *Supreme Commander: Forged Alliance***

[![Replay parity](https://img.shields.io/badge/replay%20parity-0%20desyncs%20on%203840-brightgreen)](#same-game-as-retail)
[![x64 vs retail](https://img.shields.io/badge/x64%20vs%20retail-2.16%C3%97%20in%2012--player%20games-blue)](#performance)
[![Windows](https://img.shields.io/badge/Windows-x64%20%7C%20x86-0078D6?logo=windows&logoColor=white)](#build)
[![Linux](https://img.shields.io/badge/Linux-x64-FCC624?logo=linux&logoColor=black)](#linux)
[![macOS](https://img.shields.io/badge/macOS-Apple%20silicon-000000?logo=apple&logoColor=white)](#macos-apple-silicon)
[![Line coverage](https://img.shields.io/badge/line%20coverage-73.2%25-yellowgreen)](tests/README.md#coverage)
[![Discord](https://img.shields.io/badge/Discord-join%20the%20server-5865F2?logo=discord&logoColor=white)](https://discord.gg/fFfH6ybKn)

[About](#about) · [Features](#features) · [Install](#install-a-release) · [Build](#build) · [Architecture](docs/ARCHITECTURE.md) · [Contributing](CONTRIBUTING.md) · [Discord](https://discord.gg/fFfH6ybKn)

</div>

> [!IMPORTANT]
> **What goes on here.** I keep optimizing the simulation to make it faster than the original retail binary, to see how far this old architecture can go. Every change keeps parity with retail: real recorded games must match retail's checksum at every recorded beat ([how](docs/RETAIL_REPLAY_PARITY.md)), and the rebuilt exe plays in the same multiplayer games as retail's `ForgedAlliance.exe`, side by side, without desyncs ([Same game as retail](#same-game-as-retail)).
>
> **Build it for yourself; hand out only the releases.** Anyone may build the engine from source and run their build on their own computer, to play, to test or to prepare a pull request; that includes the macOS client, which has no release yet. Only the signed releases from the [Releases](https://github.com/Draiget/scfa-re/releases) page may be offered to others, unmodified and from that page, as is, without warranty or support ([LICENSE](LICENSE)).

## About

The Moho engine behind *Supreme Commander: Forged Alliance* (2007), as readable C++23 that builds for x86 and x64 on Windows, and for Linux and macOS, with FAF's own fixes to the exe ported. Its renderers, network, dedicated server, editor and tools are new, and the remaining code that follows the original engine is being replaced with the project's own implementations. It plays real games bit for bit like FAF's patched `ForgedAlliance.exe`, so it can sit in the same multiplayer game as retail players, and it runs the game faster, over a better network, with modern renderers.

> An independent preservation and interoperability effort. Not affiliated with, endorsed by, or supported by the original publisher or developer. See [LEGAL.md](LEGAL.md).

## Features

### Performance

> [!IMPORTANT]
> Run the engine with FAF's game files, which setup installs, to get the speeds below. Every figure here was measured with FAF's game files, retail's runs included. A test that runs the engine on other game files, or compares it with retail running Forged Alliance's original files, measures something else, and its numbers can't be set against these.

The x64 build simulates a 12-player game **2.16 times as fast as retail** with 4 sim worker threads, and 1.65 times on one thread.

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/images/speed-vs-retail-dark.svg">
  <img alt="Game seconds simulated per real second over the game, retail against our x64 on one sim thread and with 4 sim worker threads. 12-player game: 1.65x and 2.16x retail's speed. 6-player AI game: 1.40x and 1.62x." src="docs/images/speed-vs-retail-light.svg">
</picture>

Measured on 11/12/2026: two vault replays played flat out in the game client, one game at a time on the same Windows PC, our build twice in each mode and retail once. Every finished run matched every recorded checksum.

| Replay | Retail | x64, one sim thread | x64, 4 sim worker threads |
|---|---|---|---|
| 26885749, 12 players, 54 min | 1803 s | 1090 s (1.65×) | 836 s (2.16×) |
| 26943656, 6 players with M28AI, 15 min | 291 s | 208 s (1.40×) | 180 s (1.62×) |

- **Where the speed comes from:** sim work that can run in parallel without changing the result runs on worker threads (recon, entity updates, sync packets, the Lua garbage collector), work whose result is already known isn't redone, and loading is faster (a 7-AI map from process start to the game UI in about 3.2 s instead of 5.1 s).
- **Exact:** a step runs in parallel only when the result is provably the same as serial, and every change has a switch that brings back the original code ([docs/SWITCHES.md](docs/SWITCHES.md)).
- **Scale:** x86 runs out of address space at about 60,000 units; x64 was still running at 90,000.

**8,000 units at once:** a synthetic replay spawns 8,000 land units in one tick, then they march across the map on attack-move for 400 ticks. Our x64 finishes in 31 s with 4 sim worker threads and 33 s on one thread, retail in 71 s: about 2.2 times as fast, and the game is running after 3.5 s instead of 23 s.

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/images/spawn-fight-8k-dark.svg">
  <img alt="Game ticks done against real seconds from process start, for 8,000 units spawned at once and then 400 ticks of them marching and firing. Ours with 4 sim worker threads: 31 s. Ours on one thread: 33 s. Retail: 71 s." src="docs/images/spawn-fight-8k-light.svg">
</picture>

Method and details: [docs/PERFORMANCE.md](docs/PERFORMANCE.md).

### Client-server games

A dedicated server (Linux) runs the game, and every player connects to it. The server sends each player what they see 10 times a second, and the player's game sends back the orders. Compared with the classic way, where every player runs the whole game and waits for everyone's orders:

- **Orders show sooner:** 166 ms after the click with no ping and 225-323 ms at 50-150 ms ping, against about 545 ms at any ping for the classic way.
- **One bad connection spoils the game only for that player.** With one terrible connection in a game, the other players' games didn't change.
- **About 4 games per CPU core** at normal game speed. 8 cores keep the heaviest game known, an 8v8, at about game speed +1.
- **Run it yourself:** `server-host` starts a server per lobby, a web dashboard makes tournament and custom lobbies, and the control service signs users in and spreads lobbies over several hosts ([docs/SERVER_DASHBOARD.md](docs/SERVER_DASHBOARD.md), [docs/CONTROL_SERVICE.md](docs/CONTROL_SERVICE.md)).

Not done yet: a player whose internet drops for 10 seconds or whose IP address changes can't reconnect to the game. Measurements: [docs/NETWORK_COMPARISON.md](docs/NETWORK_COMPARISON.md), [docs/SERVER_NETWORK_MEASUREMENTS.md](docs/SERVER_NETWORK_MEASUREMENTS.md).

### Native ICE networking

The game makes its own peer-to-peer links, with no ICE adapter running beside it. ICE finds a working path between two players, through home routers and over TURN relays when needed:

- **With players on this engine:** native ICE links (libjuice, or WebRTC) carry the game over the engine's own reliable, encrypted channel ([docs/NET_CHANNEL.md](docs/NET_CHANNEL.md)). In lab games with 5 % packet loss these games didn't freeze at all, where the shipped game through FAF's ICE adapter froze 12.7 s every minute.
- **With players on any other build:** the link is one that FAF's Java ICE adapter on their side accepts as its own. Through FAF's adapter this engine also freezes far less than the shipped game: 14 ms a minute against 604 ms at 1 % loss, measured in lab games where every player ran this engine through the adapter (mixed games weren't measured).

How it works: [docs/LAUNCHER_NATIVE_NETWORK.md](docs/LAUNCHER_NATIVE_NETWORK.md); measurements: [docs/NETWORK_COMPARISON.md](docs/NETWORK_COMPARISON.md).

### Same game as retail

Real games from the FAF replay vault (stock and community maps, 1–12 human players, games against the built-in AI and M28AI) play back on this engine with the same checksum as retail at every recorded beat. A replay that passes is the same game, bit for bit; a checksum mismatch is a desync. Live games mix too: retail, the rebuilt x86 and the rebuilt x64 played 21 minutes of AI-driven fighting in one game without a desync.

**On game version 3840, no replay has desynced.**

| Run | Build | Replays with a verdict | Pass | Desyncs | Crashes |
|---|---|---|---|---|---|
| 24/11/2026, random sample | release 2026.11.015 | 703 | **702 (99.86 %)** | **0** | 1 |
| 17/11/2026, nightly | master `816c37942` | 2,575 | **2,572 (99.88 %)** | **0** | 2 |

- **Live game splits count as passes.** In 6 sample and 18 nightly games the live players themselves recorded different checksums at one beat. The engine matches one side; no build can match both.
- **One more nightly replay, 28002823, is not counted as a desync.** The live players recorded another checksum, and the original `ForgedAlliance.exe` gives ours.
- **Open:** the crashes in 27990940 (both runs) and 28044601 (nightly).
- **Left out:** replays with sim mods or for another game version (287 in the sample, 1,368 in the nightly), and replays whose job ran out of time (10 and 1,057).

Method, per-replay results, earlier runs and the causes of past divergences: [docs/RETAIL_REPLAY_PARITY.md](docs/RETAIL_REPLAY_PARITY.md).

### Renderers and graphics

Direct3D 9 and 10 as the original shipped, plus Direct3D 11, Direct3D 12 and Vulkan; by default the game takes the newest one that starts ([docs/RENDERER_BACKENDS.md](docs/RENDERER_BACKENDS.md)). The display, borderless or exclusive full screen (Alt+Enter switches) and the graphics card are options and command-line switches ([docs/DISPLAY.md](docs/DISPLAY.md)). On top of the original look, each with its own setting:

- **Shadow filtering:** softer, filtered shadows, a larger shadow map and optional contact hardening ([docs/SHADOW_FILTERING.md](docs/SHADOW_FILTERING.md)).
- **Ambient occlusion:** darkens the feet of buildings, the gaps between units and the creases of their parts ([docs/AMBIENT_OCCLUSION.md](docs/AMBIENT_OCCLUSION.md)).
- **Dynamic lights:** explosions, muzzle flashes, beams and fire light the ground, units and water, with shadows; off by default ([docs/DYNAMIC_LIGHTS.md](docs/DYNAMIC_LIGHTS.md)).
- **Water:** waves, wakes and splashes from ships and shells, and terrain, buildings and trees in the reflection ([docs/WATER_SIMULATION.md](docs/WATER_SIMULATION.md), [docs/WATER_REFLECTIONS.md](docs/WATER_REFLECTIONS.md)).
- **Ray tracing** on Direct3D 12 and Vulkan GPUs that support it: shadows, ambient light, bounce light and water reflections; off by default ([docs/RAY_TRACING.md](docs/RAY_TRACING.md)).

All of it is drawing only: the simulation, replays and desync checks are unaffected.

![Water reflections on a sea map, Direct3D 12](docs/images/water_reflections_sea_d3d12.jpg)

### In-game launcher

The game starts into its own launcher. It signs in to FAF, lists FAF's games next to the dedicated servers' games and joins either, and keeps the engine and FAF's game files up to date ([Install a release](#install-a-release), [docs/LAUNCHER_HANDOFF.md](docs/LAUNCHER_HANDOFF.md)).

#### Sizing the menus and the game interface

In the launcher's **Options**, **Menu Settings** holds the two pre-game sizes and **Interface** the in-game UI scale (FAF's classic options dialog keeps all three under **Interface**). To make player names and chat easier to read, increase **Pre-game text size** and click **Apply**. Choose **Match menu scale** to make text follow the size of the controls again.

| Setting | What it changes |
|---|---|
| **Pre-game menu scale** | The game browser, lobby and other menus. Existing profiles start with their saved UI scale. |
| **Pre-game text size** | Text in those menus. Percentages use the original font size. To fit the rows, text is capped at 1.5 times the active menu scale. |
| **In-game UI scale** | The HUD in matches and replays. **Match in-game UI to display scale** lets this setting follow the monitor. |

For example, set the menu to **125%**, text to **150%** and the in-game UI to **100%**. A 14-point label then uses 21 points in the lobby and 14 points in a match. Applying a menu size change during a background battle ends that battle and returns you to Options.

### Map editor

![The map editor: the Terrain workspace on Seton's Clutch, with the brush modes, the 3D view and the texture layers](docs/images/editor-terrain.jpg)

`ScfaEditor_x64.exe` is a map editor built from the same engine. It draws with Direct3D 12 or Vulkan, opens maps from the game, any folder or the FAF vault, and plays them inside its own window. Started without arguments, it finds FAF's game data by itself.

- **Terrain:** 17 brush modes (erosion, rain, plateau, paths and ramps among them), stamps, symmetry about any centre, a node-based terrain generator with seed galleries, erosion presets, and height maps to and from Gaea and World Machine.
- **Texturing and environment:** layer painting with a mask generator, converting a map to another terrain shader, a node-based material editor, lighting, water, sky and decals, and moods and biomes to try on the map.
- **Objects:** markers, units, props and areas placed with symmetric copies, land, water and air path graphs, pathing overlays for each kind of unit, and statistics for each start position.
- **Missions and play:** a mission compiler with stages, dialogue, bases and platoons, a Lua editor and debugger, the map check, test plays inside the editor, packaging and upload to the FAF vault.
- **Assets and mods:** a particle editor, an asset browser, a unit lab for mod projects, and editor mods.

![Four more workspaces: the terrain generator, objects with the pathing overlay, environment looks and lighting, the material editor](docs/images/editor-tour.jpg)

Top row: the terrain generator, and objects with the pathing overlay. Bottom row: environment looks and lighting, and the material editor. [docs/MAP_EDITOR.md](docs/MAP_EDITOR.md) describes every tool and how to build and run it. Much of the terrain, texturing, generator, mission and unit tooling is Marlo's work from his FAF Studio editor ([credits](docs/MAP_EDITOR.md#credits)).

### Desync diagnostics

When a multiplayer game desyncs, three aids show why.

- **Desync recorder** (on by default in live multiplayer games, `/nodesyncdump` turns it off): keeps the state each beat hashes for the recent beats in memory, copied as bytes, and after a checksum mismatch writes a `desync_<game id>_beat<N>_army<A>.zip` dump into the folder of the game's log file. The game log names that folder when a game starts. `/desyncrecorder` records the full sync log instead, at a sim-time cost.
- **Dump compare** (`tools/cmd/desync-diff`): two players' dumps in, the first value that differs out: beat, entity, field.
- **Telemetry** (on by default in live multiplayer games, `/notelemetry` turns it off): one small OpenTelemetry log record per desync and per game end, without player names, user ids or paths, and the desync dump as `.tar.gz`, sent to the scfa-re desync server (`scfa-metrics.draiget.dev`). Unlike the records, a dump holds player names and the game's sync log. `/telemetryendpoint URL` and `/telemetrydumpendpoint URL` send to a server of your own instead; `tools/desync-server` is one, ready for Docker Compose or Kubernetes.

Setting up the collector and the receiver, and what they receive: [docs/DESYNC_DIAGNOSTICS.md](docs/DESYNC_DIAGNOSTICS.md). Every switch and field: [docs/SWITCHES.md](docs/SWITCHES.md#desync-telemetry).

### Replay viewer

A timeline bar at the bottom of the screen jumps to any point of a replay, using full saves of the game every 30 seconds of game time ([docs/REPLAY_VIEWER.md](docs/REPLAY_VIEWER.md)).

## Install a release

You need your own copy of Forged Alliance (Steam or GOG) and a FAF account. FAF's own client isn't needed: setup installs the engine, brings FAF's game files and keeps both up to date.

### Windows

1. **Download** `scfa-re-setup.exe` from the [latest release](https://github.com/Draiget/scfa-re/releases/latest). Setup isn't code-signed, so Windows may say it "protected your PC": choose **More info**, then **Run anyway**. Its SHA-256 is in the release's `SHA256SUMS.txt`.
2. **Run it.** It finds Forged Alliance (FAF's `fa_path.lua`, Steam, GOG, or `--fa-dir <folder>`) and checks that there's room and that the game isn't running.
3. **Sign in to FAF** when it asks: it shows a code and opens FAF's page in your browser. Setup then downloads FAF's latest game files into FAF's usual folder (`C:\ProgramData\FAForever`), each checked against FAF's MD5, and keeps the sign-in for the game, so you sign in once. When FAF's client already put the files there, this step is skipped.
4. **Play.** Setup downloads the engine, checks it against the release's SHA-256 list, installs it and adds a shortcut.

### Linux

x64, glibc 2.34 or newer: Ubuntu 22.04, Debian 12, Mint 21, RHEL 9 and later.

1. **Download** `scfa-re-setup-linux` from the [latest release](https://github.com/Draiget/scfa-re/releases/latest). Its SHA-256 is in the release's `SHA256SUMS.txt`.
2. **Run it:** `chmod +x scfa-re-setup-linux && ./scfa-re-setup-linux`. It finds Forged Alliance (FAF's `fa_path.lua`, Steam, including the Flatpak one, GOG, or `--fa-dir <folder>`).
3. **Sign in to FAF** when it asks, as on Windows. Setup downloads FAF's game files into FAF's data folder (the FAF client's, else `~/.faforever`) and keeps the sign-in.
4. **Play.** Setup installs the engine into `~/.local/share/faf-re/engine` and adds a menu entry, **Forged Alliance (scfa-re)**. It starts `scfa-launch`, which finds Forged Alliance and FAF's game files at every start.

### Staying up to date

A new release downloads while you're in the launcher and installs when you close the game, or at once with Restart now (Options, "Update automatically"). FAF's game updates download after you sign in and go into place without a restart. The launcher's top bar shows what is downloading and how far it is. An interrupted download waits and goes on from where it stopped.

**Setup's options:** run setup again to update. `--game-files` brings FAF's game files up to date and `--no-game-files` never downloads them, `--uninstall` removes exactly what it installed (FAF's game files and the FAF sign-in stay, as FAF's client uses the same ones), `--check` only runs the checks, and `--help` lists the rest. A setup file saved before 2026-12-08 can't find the current packages: download it again.

<details>
<summary><b>Install by hand</b></summary>

- **Windows x64:** unzip `scfa-engine-<version>-x64.zip` into `C:\ProgramData\FAForever\bin_x64` (create the folder; it sits next to FAF's `bin` folder), keeping the `scfa` folder as it is, and start it from there:

  ```
  main_x64.exe /init init_faf.lua /nobugreport /log C:\ProgramData\FAForever\logs\main_x64.log
  ```

  This leaves FAF's own `bin` folder alone; deleting `bin_x64` removes it.
- **Windows x86:** unzip `scfa-engine-<version>-x86.zip` into FAF's `bin` folder, next to `ForgedAlliance.exe` (keep that exe), and start `main.exe` the same way. Setup does this with `--x86`.
- **Linux x64:** extract `scfa-engine-<version>-linux-x64.tar.gz` into a folder of its own and start `./scfa-launch`.

Each package carries an `INSTALL.txt` with the steps.

</details>

If the game crashes, it writes `scfa_crash_<date>.txt` next to the exe, beside the log from `/log`.

## Report multiplayer connection problems

1. **Open the network panel** with **Ctrl+Shift+F11**, in the lobby or in the game. In the launcher's lobby, a click on the network line above the player list opens it too. In a player-to-player game started from the launcher, the panel lists every other player: whether the link is up, direct or relayed, its round trip, loss and resends. In a game on our server it shows the link to the server. The Log tab has the latest network log lines.
2. **Click Copy diagnostics** at the top right of the panel (Windows). It copies the game version, the state of each link and the latest network log lines.
3. **Paste it into an issue** on [Draiget/scfa-re](https://github.com/Draiget/scfa-re/issues), and say which player never connected.

On Windows, while the game runs its own player-to-player links, it also has an icon in the tray next to the clock. Its menu shows each player's link and has the panel, Reconnect, Copy diagnostics and Open log folder.

**Click a player's row** in the panel for **Reconnect**, **Relay only** and **No relay** on that player. If one player's link stays down, try Reconnect or Relay only. Tell us whether that brought the link up: it narrows the cause down a lot.

Copy the diagnostics before you quit: the network log lines in them are kept only while the game runs. The full log is in the file the game writes with `/log`. Setup's Windows shortcut writes it to `logs\main_x64.log` in FAF's data folder, usually `C:\ProgramData\FAForever` (`main.log` for x86), and the panel's Log folder button opens it. On Linux, Copy diagnostics, Log folder and the tray icon aren't there yet: attach the log file instead. A game started from FAF's own client links through FAF's ICE adapter, and the panel can only show that the adapter holds the links. More on the panel and the tray: [docs/LAUNCHER_NATIVE_NETWORK.md](docs/LAUNCHER_NATIVE_NETWORK.md).

## Build

Windows, with CMake and clang-cl, for x64 and x86. The C/C++ runtime is linked statically, so the executables need no MSVC runtime DLLs.

### Requirements

- **[LLVM](https://github.com/llvm/llvm-project/releases)** in `C:\Program Files\LLVM`, or set `LLVM_ROOT`. CI uses 22.1.7.
- **Visual Studio 2022 or Visual Studio 2026** with the C++ workload; Visual Studio Build Tools work too. The build uses its MSVC headers and static libraries and the Windows SDK, not the IDE. With Visual Studio 2026, also install Visual Studio 2022's toolset (below).
- **CMake 3.25+ and Ninja**, on `PATH` or from Visual Studio's "C++ CMake tools for Windows" component.
- **Git**.

CI and the releases build with MSVC 14.44, Visual Studio 2022's toolset. Visual Studio 2026 installs it as the component "MSVC v143 - VS 2022 C++ x64/x86 build tools"; its own default toolset, 14.50 or later, is not the one the releases are built with. The build takes the toolset of the developer prompt it runs in, else the default toolset of the newest Visual Studio installed. So with Visual Studio 2026, build from a prompt set up for 14.44 (`"<Visual Studio>\VC\Auxiliary\Build\vcvars64.bat" -vcvars_ver=14.44`), or configure with `-DSCFA_MSVC_TOOLS_DIR=<Visual Studio>\VC\Tools\MSVC\14.44.<build>`. A build folder keeps the toolset it was first configured with; `.\build.ps1 -Rebuild` configures it again.

### Building

```powershell
git clone --recursive https://github.com/Draiget/scfa-re.git
cd scfa-re
.\build.ps1
```

This builds x64 Release and copies `main_x64.exe` with its `.pdb`, the `scfa\` hook folder and the DXC DLLs into `C:\ProgramData\FAForever\bin_x64`, replacing the `main_x64.exe` you play with. Use `-Name` to keep that exe.

| Command | Result |
|---|---|
| `.\build.ps1 -Arch both` | x64 and x86 (x86 goes to `C:\ProgramData\FAForever\bin\main.exe`) |
| `.\build.ps1 -Arch x86 -Name main_test` | another exe name, to keep the current build alongside |
| `.\build.ps1 -NoBuild` | copies the last build only |

Other options: `-Configuration Debug`, `-Profile` (see [Profiling with Tracy](#profiling-with-tracy)), `-FafDir`, `-Out` (also copy into `out\<arch>\`), `-NoCopy`, `-Rebuild`, `-Jobs`.

Without `build.ps1`, using the presets in `CMakePresets.json`:

```powershell
cmake --preset clang-x64-release
cmake --build --preset clang-x64-release   # build/clang-x64-release/src/main_x64.exe
```

### Dependencies

Configuring brings `dependencies/` up to date: it clones missing submodules, fetches missing downloads pinned by commit or SHA256, and applies the FAF patches in `dependencies/patches/`. A submodule that isn't on its pinned commit, or whose patches changed, is reset first; anything changed or added in it goes into that submodule's own stash before the reset (`git -C dependencies/<name> stash list`), and configure says so. The full list is in [Libraries the engine uses](#libraries-the-engine-uses). `cmake -P cmake/ScfaDependencies.cmake` does the same without configuring.

### Linux

An x86-64 build with the pinned toolchain: clang, lld and libc++ of LLVM 18.1.8, CMake 3.28.3 and Ninja, installed on Ubuntu 22.04 by `tools/linux/toolchain.sh` (or the image in `tools/linux/Dockerfile`). The simulation must match the Windows builds bit for bit, so configuring refuses another clang or glibc release (`cmake/toolchains/linux-clang-pins.cmake`). The programs run on glibc 2.34 or newer: Ubuntu 22.04, Debian 12, Mint 21, RHEL 9 and later. It builds the headless simulation and its tests, the dedicated server, and the game client (in progress, #270).

```sh
cmake --preset linux-clang-x64-release
cmake --build --preset linux-clang-x64-release --target headless server

# The game client, in a build tree of its own (`tools/linux/toolchain.sh --client` adds the headers SDL3 builds against).
cmake --preset linux-clang-x64-release -B build/linux-client -DSCFA_POSIX_CLIENT=ON
cmake --build build/linux-client --target scfa_client
```

### macOS (Apple silicon)

A native arm64 build with Apple clang (Xcode 16.4 or its Command Line Tools: Apple clang 17.0.0), CMake 3.25+ and Ninja, for macOS 14 or later: the headless simulation and its tests, and the game client (in progress, #273).

```sh
cmake --preset macos-clang-arm64-release
cmake --build --preset macos-clang-arm64-release --target headless   # build/macos-clang-arm64-release/headless

# The game client, in a build tree of its own: Vulkan through MoltenVK, shaders through DXC built from source.
cmake --preset macos-clang-arm64-release -B build/macos-client -DSCFA_POSIX_CLIENT=ON
cmake --build build/macos-client --target scfa_client   # scfa_client, libMoltenVK.dylib, libdxcompiler.dylib
```

The client runs on the game's files (Forged Alliance's `gamedata`, `fonts`, `sounds`, `movies` and `maps`, and FAF's data folder with `bin/init_faf.lua` and a `fa_path.lua` naming the game folder): `scfa_client /init <FAF data>/bin/init_faf.lua /windowed 2048 1280`. Window sizes are in pixels, as on Windows: on a Retina display, 2048×1280 is a 1024×640 window.

Apple silicon has no x87 unit, so the simulation's x87 routines run in software there (`src/legacy/math/X87Soft.cpp`), checked against the x87 unit on x86-64 by `tools/x87-oracle`. A NaN made by an invalid operation has a positive sign on ARM and a negative one on x86; `tests/sim_math/known_macos-arm64.txt` lists the golden cases where that is the only difference.

### Android

An arm64 app for Android 13 or later and a GPU with Vulkan 1.3, or 1.1 with timeline semaphores and scalar block layout, built on a Linux or macOS host with the pinned NDK (`cmake/toolchains/android-pins.cmake`, looked for under `$ANDROID_HOME/ndk`), CMake 3.25+ and Ninja, and for the app JDK 17 and the Android SDK. The client is a shared library, `libscfa_client.so`, which the app's SDL activity starts (`android/`); DXC and FFmpeg are cross-built from their sources. The same presets build the headless simulation and its tests.

```sh
cmake --preset android-arm64-release -DSCFA_POSIX_CLIENT=ON
cmake --build --preset android-arm64-release --target scfa_client
cd android && ./gradlew assembleRelease   # app/build/outputs/apk/release/app-release.apk
```

The app's first start asks for Forged Alliance's folder, which it copies onto the phone, and downloads FAF's game files from FAF's update server (about 700 MB); every start after that goes straight to the game's menu. The fingers play by the touch scheme Griff, which gives the selection a route from a handle beside it, or as the mouse (Options → Gameplay → Touch controls; see [docs/TOUCH_CONTROLS.md](docs/TOUCH_CONTROLS.md)). Back is Escape. A player who leaves the app finds a game played alone, a replay or the campaign as they left it, for two hours; loading and downloads go on until they are done, and a lobby or a game with others for half an hour (`KeepRunning.java`, `src/moho/app/BackgroundRule.h`). Share log, in the game menu, on the launcher's bar and on the app icon's menu, hands the game's logs to the system's share sheet for a bug report. A release's app updates itself: the launcher downloads the next release's APK, and a tap on its notice hands it to Android's installer, which asks first. FAF's lobby can't be joined yet: FAF's unique_id has no Android version.

The game mode a player gives the game on the phone counts: *battery saver* holds it to 30 frames a second, *standard* and *performance* play by the game's own settings. `adb shell cmd game mode battery dev.draiget.scfare` sets one without the phone's panel.

To import the files again, for example when a copy lacks a language's voices, hold the app's icon and choose Game files: the same page opens. An import replaces the files it brings once all of them are in, and settings, saved games and replays stay.

### IDEs

- **Visual Studio 2022:** File → Open → Folder, then pick a preset.
- **VS Code:** install the recommended extensions (CMake Tools, C/C++). CMake Tools offers the same presets, and IntelliSense reads the configured preset.

### Profiling with Tracy

A profile build adds [Tracy](https://github.com/wolfpld/tracy) 0.14.1 instrumentation: zones for the sim beat and its phases, the sim and UI Lua garbage collection, the worker pool tasks, rendering, `Present`, the UI and UDP send/receive, a frame mark per rendered frame and per sim beat, thread names, and every engine allocation and free.

```powershell
.\build.ps1 -Profile    # or build_profile.bat; -> bin_x64\main_x64_profile.exe
.\run_tracy.bat         # the Tracy profiler; downloads it into tools\tracy\ on first run
```

A profile build is copied as `main_x64_profile.exe` (x86: `main_profile.exe`), so it never replaces the `main_x64.exe` you play with; `-Name` picks another name. Without `build.ps1`: `cmake --preset clang-x64-profile; cmake --build --preset clang-x64-profile` (also `clang-x86-profile`). The preset sets `SCFA_ENABLE_TRACY=ON`, and configuring fetches Tracy from GitHub.

The client collects only while a profiler is connected (`TRACY_ON_DEMAND`): start the game, then connect from the profiler; it listens on port 8086. Engine code uses the `FAF_PROFILE_*` macros from `src/scfa/core/profiling/Profiler.h`. In every other build they compile to nothing, so release builds are unchanged.

## What is and isn't here

- **Here:** the engine's C++ source with the project's changes, build files, tests, and the tooling used to check behaviour against the original.
- **Not here:** the game itself: no game binary or executable, and no assets, maps, sounds, movies or game scripts. **You need your own legitimately obtained copy of the game.** Nothing here distributes, circumvents or replaces it.

## Libraries the engine uses

CMake configure fetches all of them at the exact version below and applies the patches from `dependencies/patches/` where noted. All are compiled from source for x86 and x64, except the DirectX Shader Compiler and the DirectX SDK, which come as Microsoft's prebuilt files.

| Library | Version | Source | FAF patch |
|---|---|---|---|
| SDL | 3.4.18 (zlib) | [release archive](https://github.com/libsdl-org/SDL/releases/download/release-3.4.18/SDL3-3.4.18.tar.gz) | `sdl3_3_4_18_scfa_clipboard_window`, `sdl3_3_4_18_scfa_android_background`; built static by `cmake/deps/sdl3` (Windows) and `cmake/ScfaPosixClient.cmake`: the client's windows, input, clipboard, message boxes, pickers and the developer windows' renderer |
| Dear ImGui | 1.92.4, docking branch (MIT) | [v1.92.4-docking source archive](https://github.com/ocornut/imgui/archive/refs/tags/v1.92.4-docking.tar.gz) | none; the map editor's panels and the developer windows (log window, Lua debugger, emitter and reference editors) |
| zlib | 1.2.3 (zlib) | [madler/zlib](https://github.com/madler/zlib/tree/v1.2.3) (submodule) | `zlib_1_2_3_scfa_required` |
| FFmpeg | 7.1.3 (LGPL) | [Draiget/ffmpeg-mirror](https://github.com/Draiget/ffmpeg-mirror) (submodule) | none; linked statically, for SFD movies in place of CRI Sofdec/ADX. Configuration and licence: [SFD compatibility](docs/SCFA_SFD_COMPATIBILITY.md#ffmpeg-dependency-and-build) |
| FX11 | bec3b8fc (MIT) | [microsoft/FX11](https://github.com/microsoft/FX11) (submodule) | none |
| Vulkan headers | 1.4.304 (Apache-2.0 or MIT) | [KhronosGroup/Vulkan-Headers](https://github.com/KhronosGroup/Vulkan-Headers) (submodule) | none |
| libjuice | 1.7.6 (MPL-2.0) | [v1.7.6 source archive](https://github.com/paullouisageneau/libjuice/archive/refs/tags/v1.7.6.tar.gz) | three patches (`dependencies/patches/libjuice_1_7_6_scfa_*`); built by `cmake/deps/libjuice` as the ICE agent of `src/netlink` |
| libdatachannel | 0.24.6 (MPL-2.0) | [v0.24.6 source archive](https://github.com/paullouisageneau/libdatachannel/archive/refs/tags/v0.24.6.tar.gz) | `libdatachannel_0_24_6_scfa_algorithm_include`; built by `cmake/deps/libdatachannel` without media and WebSocket, on `scfa_juice`, for WebRTC data channels (#238) |
| usrsctp | commit fec583d5, the one libdatachannel 0.24.6 pins (BSD-3-Clause) | [commit archive](https://github.com/sctplab/usrsctp/archive/fec583d54493f879d2ae44a743423bf8a04371ab.tar.gz) | none; SCTP for libdatachannel, without IPv4/IPv6 sockets |
| plog | commit 94899e0b, the one libdatachannel 0.24.6 pins (MIT) | [commit archive](https://github.com/SergiusTheBest/plog/archive/94899e0b926ac1b0f4750bfbd495167b4a6ae9ef.tar.gz) | none; headers only, libdatachannel's log |
| Mbed TLS | 3.6.7 LTS (Apache-2.0 or GPL-2.0-or-later; used under Apache-2.0) | [release archive](https://github.com/Mbed-TLS/mbedtls/releases/download/mbedtls-3.6.7/mbedtls-3.6.7.tar.bz2) | none; DTLS for libdatachannel, `MBEDTLS_SSL_DTLS_SRTP` turned on through `cmake/deps/libdatachannel/scfa_mbedtls_config.h` |
| Monocypher | 4.0.2 (BSD-2-Clause or CC0, at the user's choice) | [4.0.2 source archive](https://github.com/LoupVaillant/Monocypher/archive/refs/tags/4.0.2.tar.gz) | none; encrypts and authenticates the [net channel](docs/NET_CHANNEL.md)'s datagrams |
| FreeType | 2.15.0 (FTL) | [freetype-2.15.0.tar.gz](https://download.savannah.gnu.org/releases/freetype/freetype-2.15.0.tar.gz) | none; built by `cmake/deps/freetype` as a static library, TrueType and CFF only, no bytecode interpreter. Portions of this software are copyright © 2026 The FreeType Project (www.freetype.org). All rights reserved. |
| msdfgen | 1.13 (MIT) | [v1.13 source archive](https://github.com/Chlumsky/msdfgen/archive/refs/tags/v1.13.tar.gz) | none; built by `cmake/deps/msdfgen` as a static library, for MSDF text |
| Zstandard | 1.5.7 (BSD-3-Clause) | [release archive](https://github.com/facebook/zstd/releases/download/v1.5.7/zstd-1.5.7.tar.gz) | none; built by `cmake/deps/zstd`, packs a returning player's save (#275) |
| libarchive | 3.8.11 (BSD-2-Clause) | [release archive](https://github.com/libarchive/libarchive/releases/download/v3.8.11/libarchive-3.8.11.tar.gz) | none; Android app only, built by `cmake/deps/libarchive` with its zip, RAR, 7z and tar readers, for the first start's import of Forged Alliance's files from an archive |
| XZ Utils (liblzma) | 5.8.5 (0BSD) | [release archive](https://github.com/tukaani-project/xz/releases/download/v5.8.5/xz-5.8.5.tar.gz) | none; Android app only, built by `cmake/deps/xz`, decoders only, for libarchive's 7z and tar.xz |
| DirectXTex | may2026 (MIT) | [tag source archive](https://github.com/microsoft/DirectXTex/archive/refs/tags/may2026.tar.gz) | none; built by `cmake/deps/directxtex`, CPU code only, decodes textures when `d3dx11_43.dll` is missing (#318) |
| FAudio | 26.10 (zlib) | [tag source archive](https://github.com/FNA-XNA/FAudio/archive/refs/tags/26.10.tar.gz) | none; Linux client only, built static over SDL3 by `cmake/ScfaPosixClient.cmake`, for XACT3 and X3DAudio sound (#258) |
| GoogleTest | 1.15.2 (BSD-3-Clause) | [tag source archive](https://github.com/google/googletest/archive/refs/tags/v1.15.2.tar.gz) | none; tests only, gtest and gtest_main without gmock |
| DirectX Shader Compiler | 1.9.2609 (University of Illinois/NCSA and MIT; Microsoft's license for its own parts) | [DXC release](https://github.com/microsoft/DirectXShaderCompiler/releases/tag/v1.9.2609) | none |
| DirectX SDK | June 2010 (Microsoft's license) | an installed SDK, else extracted from [Microsoft's installer](https://download.microsoft.com/download/A/E/7/AE743F1F-632B-4809-87A9-AA1BB3458E31/DXSDK_Jun10.exe) | none; D3DX9, XACT3 and X3DAudio |

Lua is part of the engine source: it carries the Lua 5.0 C API headers of LuaPlus build 1081 (`src/lua/luaplus/`, MIT; notices in `src/lua/luaplus/LICENSE`), not the LuaPlus library. The original's BugSplat crash reporter is not used. Graphics: Direct3D 9 and 10 as shipped, plus Direct3D 11, Direct3D 12 and Vulkan added here.

## SFD movie playback

The engine does not use or distribute the CRI Sofdec/ADX runtime. `.sfd` support is an independent implementation with FFmpeg and a bounded FAF metadata parser. The legacy `mwPly*`/`ADXM_*` names remain only as a compatibility facade for the recovered call sites. Embedded audio and optional external XACT sound/voice cues stay separate. Profile, dependency setup, validation and unsupported composition modes: [docs/SCFA_SFD_COMPATIBILITY.md](docs/SCFA_SFD_COMPATIBILITY.md).

## Donations

This rebuild took a lot of time and paid AI compute. If it is useful to you, donations in ETH are welcome: `0x8f614802906dF231b8fbC9a6f11C6728D2A13DDF`

## Credits

Built on years of engine study by [Hdt80bro](https://github.com/Hdt80bro), [4z0t](https://github.com/4z0t) and others.

The map editor's terrain, texturing, generator, mission and unit tools are largely [Marlo](https://github.com/UnsilentMarLo)'s work from his FAF Studio editor; [docs/MAP_EDITOR.md](docs/MAP_EDITOR.md#credits) lists what came from it.

### Contributors

Thanks to everyone whose code is part of the engine: [zhanghm18GIT](https://github.com/zhanghm18GIT), [M3RT1N99](https://github.com/M3RT1N99), [lL1l1](https://github.com/lL1l1), [SergiusDu](https://github.com/SergiusDu), [4z0t](https://github.com/4z0t), [GodFuper](https://github.com/GodFuper), [comsci20-lab](https://github.com/comsci20-lab), [UnsilentMarLo](https://github.com/UnsilentMarLo), [p4block](https://github.com/p4block), [WinoGarcia](https://github.com/WinoGarcia), [yajiedesign](https://github.com/yajiedesign), [Jaredl-Dev](https://github.com/Jaredl-Dev), [Juliansgith](https://github.com/Juliansgith), [Lightningbulb2](https://github.com/Lightningbulb2) and [ScottiDoes](https://github.com/ScottiDoes). The full record is the repository's [contributor list](https://github.com/Draiget/scfa-re/graphs/contributors) and its history.
