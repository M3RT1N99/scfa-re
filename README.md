<div align="center">

<img src="docs/images/logo.png" alt="scfa-re logo" width="160">

# scfa-re

**A modern C++23 engine for *Supreme Commander: Forged Alliance***

[![Replay parity](https://img.shields.io/badge/replay%20parity-99.9%25%20pass%20on%203841-brightgreen)](#same-game-as-retail)
[![x64 vs retail](https://img.shields.io/badge/x64%20vs%20retail-1.77%C3%97%20one%20thread%2C%202.01%C3%97%204%20threads-blue)](#performance)
[![Windows](https://img.shields.io/badge/Windows-x64%20%7C%20x86-0078D6?logo=windows&logoColor=white)](#build)
[![Linux](https://img.shields.io/badge/Linux-x64-FCC624?logo=linux&logoColor=black)](#linux)
[![macOS](https://img.shields.io/badge/macOS-Apple%20silicon-000000?logo=apple&logoColor=white)](#macos-apple-silicon)
[![Line coverage](https://img.shields.io/badge/line%20coverage-73.2%25-yellowgreen)](tests/README.md#coverage)
[![Discord](https://img.shields.io/badge/Discord-join%20the%20server-5865F2?logo=discord&logoColor=white)](https://discord.gg/fFfH6ybKn)

[Website](https://scfa.draiget.dev) · [In Russian](README.ru.md) · [About](#about) · [Features](#features) · [Install](#install-a-release) · [Build](#build) · [Docs](docs/README.md) · [Changelog](docs/changelog/README.md) · [Architecture](docs/development/ARCHITECTURE.md) · [Contributing](CONTRIBUTING.md) · [Discord](https://discord.gg/fFfH6ybKn)

<img src="docs/images/battle-clear-day.jpg" alt="A battle by the sea on a clear day: a Galactic Colossus holds against the beams of a Monkeylord and a Megalith" width="100%">

<sub>From the running game with the modern graphics on. The interface is hidden, and the camera and exposure are set for the picture. More at <a href="https://scfa.draiget.dev">scfa.draiget.dev</a>.</sub>

</div>

> [!IMPORTANT]
> **What goes on here.** I keep optimizing the simulation to make it faster than the original retail binary, to see how far this old architecture can go. Every change keeps parity with retail: real recorded games must match retail's checksum at every recorded beat ([how](docs/development/RETAIL_REPLAY_PARITY.md)), and the rebuilt exe plays in the same multiplayer games as retail's `ForgedAlliance.exe`, side by side, without desyncs ([Same game as retail](#same-game-as-retail)).

## About

The Moho engine behind *Supreme Commander: Forged Alliance* (2007), as readable C++23 that builds for x86 and x64 on Windows, and for Linux and macOS, with FAF's own fixes to the exe ported. Its renderers, network, dedicated server, editor and tools are new, and the remaining code that follows the original engine is being replaced with the project's own implementations. It plays real games bit for bit like FAF's patched `ForgedAlliance.exe`, so it can sit in the same multiplayer game as retail players, and it runs the game faster, over a better network, with modern renderers. Screenshots, charts and downloads are also on the project's page, [scfa.draiget.dev](https://scfa.draiget.dev).

> An independent preservation and interoperability effort. Not affiliated with, endorsed by, or supported by the original publisher or developer. See [LEGAL.md](LEGAL.md).

## Players in Russia

[**README.ru.md**](README.ru.md) says in Russian what this is and how to install it; the [project's page](https://scfa.draiget.dev/ru/) is in Russian too. In short:

1. **Download setup** from GitHub: [Windows](https://github.com/Draiget/scfa-re/releases/latest/download/scfa-re-setup.exe), [Linux](https://github.com/Draiget/scfa-re/releases/latest/download/scfa-re-setup-linux), or the [latest release](https://github.com/Draiget/scfa-re/releases/latest) for macOS and Android.
2. **Run it and sign in to FAF.** It finds your copy of Forged Alliance and downloads the rest.

FAF's sign-in, FAF's game files and the project's page go through Cloudflare, and Russian providers limit connections to it. So the sign-in page may not open, or a download may stop. Installing again doesn't help.

## Features

### Performance

**1.77× retail's speed on one sim thread, 2.01× with 4 sim worker threads**: the median of six vault replays played in the game client, 17/12/2026. Same games as retail: every run matched every recorded checksum.

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/images/speed-vs-retail-2026-12-17-dark.svg">
  <img alt="Our x64 against retail on six vault replays, 17/12/2026. Speed as a multiple of retail's: median 1.77x on one sim thread, 2.01x with 4 sim worker threads. Slowest 1 % of beats: median 1.76x and 2.23x shorter than retail's." src="docs/images/speed-vs-retail-2026-12-17-light.svg">
</picture>

**8,000 units at once: 2.2× retail's speed**, and the game is running after 3.5 s instead of 23 s.

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/images/spawn-fight-8k-dark.svg">
  <img alt="Game ticks done against real seconds from process start, for 8,000 units spawned at once and then 400 ticks of them marching and firing. Ours with 4 sim worker threads: 31 s. Ours on one thread: 33 s. Retail: 71 s." src="docs/images/spawn-fight-8k-light.svg">
</picture>

**Headless, against our own build of 10/12: 1.12× faster, slowest beats 1.63× shorter** (68 replays, one sim thread, GitHub's Linux runners).

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/images/gh-speed-vs-baseline-dark.svg">
  <img alt="Headless, 68 vault replays on GitHub's Linux runners, one sim thread: master's speed as a multiple of the 10/12 build's per replay, median 1.12x; and the 10/12 build's p99 beat time divided by master's, median 1.63x." src="docs/images/gh-speed-vs-baseline-light.svg">
</picture>

Measured with FAF's game files, retail included; numbers taken with other game files can't be set against these. Every speed-up has a switch that restores the original code ([docs/reference/SWITCHES.md](docs/reference/SWITCHES.md)). Tables and method: [docs/measurements/PERFORMANCE.md](docs/measurements/PERFORMANCE.md).

### Client-server games

A dedicated server (Linux) runs the game, and every player connects to it. The server sends each player what they see 10 times a second, and the player's game sends back the orders. Compared with the classic way, where every player runs the whole game and waits for everyone's orders:

- **Orders show sooner:** 166 ms after the click with no ping and 225-323 ms at 50-150 ms ping, against about 545 ms at any ping for the classic way.
- **One bad connection spoils the game only for that player.** With one terrible connection in a game, the other players' games didn't change.
- **About 4 games per CPU core** at normal game speed. 8 cores keep the heaviest game known, an 8v8, at about game speed +1.
- **Run it yourself:** `server-host` starts a server per lobby, a web dashboard makes tournament and custom lobbies, and the control service signs users in and spreads lobbies over several hosts ([docs/servers/SERVER_DASHBOARD.md](docs/servers/SERVER_DASHBOARD.md), [docs/servers/CONTROL_SERVICE.md](docs/servers/CONTROL_SERVICE.md)).

Not done yet: a player whose internet drops for 10 seconds or whose IP address changes can't reconnect to the game. Measurements: [docs/measurements/NETWORK_COMPARISON.md](docs/measurements/NETWORK_COMPARISON.md), [docs/measurements/SERVER_NETWORK_MEASUREMENTS.md](docs/measurements/SERVER_NETWORK_MEASUREMENTS.md).

### Native ICE networking

The game makes its own peer-to-peer links, with no ICE adapter running beside it. ICE finds a working path between two players, through home routers and over TURN relays when needed:

- **With players on this engine:** native ICE links (libjuice, or WebRTC) carry the game over the engine's own reliable, encrypted channel ([docs/network/NET_CHANNEL.md](docs/network/NET_CHANNEL.md)). In lab games with 5 % packet loss these games didn't freeze at all, where the shipped game through FAF's ICE adapter froze 12.7 s every minute.
- **With players on any other build:** the link is one that FAF's Java ICE adapter on their side accepts as its own. Through FAF's adapter this engine also freezes far less than the shipped game: 14 ms a minute against 604 ms at 1 % loss, measured in lab games where every player ran this engine through the adapter (mixed games weren't measured).

How it works: [docs/network/LAUNCHER_NATIVE_NETWORK.md](docs/network/LAUNCHER_NATIVE_NETWORK.md); measurements: [docs/measurements/NETWORK_COMPARISON.md](docs/measurements/NETWORK_COMPARISON.md).

### Same game as retail

Real games from the FAF replay vault (stock and community maps, 1–12 human players, games against the built-in AI and M28AI) play back on this engine with the same checksum as retail at every recorded beat. A replay that passes is the same game, bit for bit; a checksum mismatch is a desync. Live games mix too: retail, the rebuilt x86 and the rebuilt x64 played 21 minutes of AI-driven fighting in one game without a desync.

**On game version 3841, the one FAF plays now, 2,354 of 2,355 replays pass and none has desynced.** The one crash is fixed.

| Run | Game version | Build | Replays with a verdict | Pass | Desyncs | Crashes |
|---|---|---|---|---|---|---|
| 25/12/2026, nightly set | 3841 | master `7d67a364b` | 2,355 | **2,354 (99.96 %)** | **0** | 1 |
| 24/11/2026, random sample | 3840 | release 2026.11.015 | 703 | **702 (99.86 %)** | **0** | 1 |
| 17/11/2026, nightly set | 3840 | master `816c37942` | 2,575 | **2,572 (99.88 %)** | **0** | 2 |

- **Live game splits count as passes.** In 22 games of the 3841 run, and 6 sample and 18 nightly games on 3840, the live players themselves recorded different checksums at one beat. The engine matches one side; no build can match both.
- **Five more replays are not counted.** The live players recorded another checksum, and the original `ForgedAlliance.exe` of that game version gives ours: 28139736, 28223942, 28227690 and 28234273 on 3841, 28002823 on 3840. In 28139736 the original gives either one, depending on how long the path of the maps folder is.
- **Fixed since the 3841 run:** the crash in 28221238 (`43d206fda`).
- **Open on 3840:** the crashes in 27990940 (both runs) and 28044601 (nightly).
- **Left out:** replays with sim mods or for another game version (1,138 on 3841; 287 in the sample and 1,368 in the nightly on 3840), and replays the run had no time for (1,503; 10 and 1,057).

Method, per-replay results, earlier runs and the causes of past divergences: [docs/development/RETAIL_REPLAY_PARITY.md](docs/development/RETAIL_REPLAY_PARITY.md).

### Renderers and graphics

Direct3D 9 and 10 as the original shipped, plus Direct3D 11, Direct3D 12 and Vulkan; by default the game takes the newest one that starts ([docs/graphics/RENDERER_BACKENDS.md](docs/graphics/RENDERER_BACKENDS.md)). The display, borderless or exclusive full screen (Alt+Enter switches) and the graphics card are options and command-line switches ([docs/playing/DISPLAY.md](docs/playing/DISPLAY.md)). On top of the original look, each with its own setting:

- **Shadow filtering:** softer, filtered shadows, a larger shadow map and optional contact hardening ([docs/graphics/SHADOW_FILTERING.md](docs/graphics/SHADOW_FILTERING.md)).
- **Ambient occlusion:** darkens the feet of buildings, the gaps between units and the creases of their parts ([docs/graphics/AMBIENT_OCCLUSION.md](docs/graphics/AMBIENT_OCCLUSION.md)).
- **Dynamic lights:** explosions, muzzle flashes, beams and fire light the ground, units and water, with shadows; off by default ([docs/graphics/DYNAMIC_LIGHTS.md](docs/graphics/DYNAMIC_LIGHTS.md)).
- **Water:** waves, wakes and splashes from ships and shells, and terrain, buildings and trees in the reflection ([docs/graphics/WATER_SIMULATION.md](docs/graphics/WATER_SIMULATION.md), [docs/graphics/WATER_REFLECTIONS.md](docs/graphics/WATER_REFLECTIONS.md)).
- **Ray tracing** on Direct3D 12 and Vulkan GPUs that support it: shadows, ambient light, bounce light and water reflections; off by default ([docs/graphics/RAY_TRACING.md](docs/graphics/RAY_TRACING.md)).

All of it is drawing only: the simulation, replays and desync checks are unaffected.

<p align="center">
  <img src="docs/images/battle-rain.jpg" alt="The battle from above in the rain, a shield dome lit up at the right" width="32%">
  <img src="docs/images/battle-coast.jpg" alt="Warships off a wooded coast on a clear day" width="32%">
  <img src="docs/images/battle-snow.jpg" alt="The battle from above in the snow, with craters and tracks, ships off the coast" width="32%">
</p>

Rain, a clear day on the coast, and snow with the craters and tracks of the fight. The interface is hidden here too.

### In-game launcher

The game starts into its own launcher. It signs in to FAF, lists FAF's games next to the dedicated servers' games and joins either, and keeps the engine and FAF's game files up to date ([Install a release](#install-a-release), [docs/network/LAUNCHER_HANDOFF.md](docs/network/LAUNCHER_HANDOFF.md)).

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

Top row: the terrain generator, and objects with the pathing overlay. Bottom row: environment looks and lighting, and the material editor. [docs/playing/MAP_EDITOR.md](docs/playing/MAP_EDITOR.md) describes every tool and how to build and run it. Much of the terrain, texturing, generator, mission and unit tooling is Marlo's work from his FAF Studio editor ([credits](docs/playing/MAP_EDITOR.md#credits)).

### Desync diagnostics

When a multiplayer game desyncs, three aids show why.

- **Desync recorder** (on by default in live multiplayer games, `/nodesyncdump` turns it off): keeps the state each beat hashes for the recent beats in memory, copied as bytes, and after a checksum mismatch writes a `desync_<game id>_beat<N>_army<A>.zip` dump into the folder of the game's log file. The game log names that folder when a game starts. `/desyncrecorder` records the full sync log instead, at a sim-time cost.
- **Dump compare** (`tools/cmd/desync-diff`): two players' dumps in, the first value that differs out: beat, entity, field.
- **Telemetry** (off unless the player agreed: `/telemetry` turns it on in live multiplayer games, `/notelemetry` off): one small OpenTelemetry log record per desync and per game end, without player names, user ids or paths, and the desync dump as `.tar.gz`, sent to the scfa-re desync server (`scfa-metrics.draiget.dev`). Unlike the records, a dump holds player names and the game's sync log. `/telemetryendpoint URL` and `/telemetrydumpendpoint URL` send to a server of your own instead; `tools/desync-server` is one, ready for Docker Compose or Kubernetes.

Setting up the collector and the receiver, and what they receive: [docs/network/DESYNC_DIAGNOSTICS.md](docs/network/DESYNC_DIAGNOSTICS.md). Every switch and field: [docs/reference/SWITCHES.md](docs/reference/SWITCHES.md#desync-telemetry).

### Replay viewer

A timeline bar at the bottom of the screen jumps to any point of a replay, using full saves of the game every 30 seconds of game time ([docs/playing/REPLAY_VIEWER.md](docs/playing/REPLAY_VIEWER.md)).

## Install a release

You need your own copy of Forged Alliance (Steam or GOG) and a FAF account. FAF's own client isn't needed: setup installs the engine, brings FAF's game files and keeps both up to date.

### Windows

1. **Download** `scfa-re-setup.exe` from the [latest release](https://github.com/Draiget/scfa-re/releases/latest). Setup isn't code-signed, so Windows may say it "protected your PC": choose **More info**, then **Run anyway**. Its SHA-256 is in the release's `SHA256SUMS.txt`.
2. **Run it.** It finds Forged Alliance (FAF's `fa_path.lua`, Steam, GOG, or `--fa-dir <folder>`) and checks that there's room and that the game isn't running. When the game isn't on the computer, setup offers to [download it from Steam](#forged-alliance-from-steam).
3. **Sign in to FAF** when it asks: it shows a code and opens FAF's page in your browser. Setup then downloads FAF's latest game files into FAF's usual folder (`C:\ProgramData\FAForever`), each checked against FAF's MD5, and keeps the sign-in for the game, so you sign in once. When FAF's client already put the files there, this step is skipped.
4. **Play.** Setup downloads the engine, checks it against the release's SHA-256 list, installs it and adds a shortcut.
5. **From FAF's own client too, if you like.** Setup asks whether that client should start this engine for FAF, FAF Beta and FAF Develop games and replays. Close the client first. Other featured mods still start FAF's game ([how it works](docs/network/LEGACY_GPGNET.md#getting-fafs-client-to-start-this-engine)).

### Linux

x64, any distribution whose glibc (`ldd --version`) is at least as new as the row `LINUX oldest-glibc` of [`cmake/settings/tools.cmake`](cmake/settings/tools.cmake).

1. **Download** `scfa-re-setup-linux` from the [latest release](https://github.com/Draiget/scfa-re/releases/latest). Its SHA-256 is in the release's `SHA256SUMS.txt`.
2. **Run it:** `chmod +x scfa-re-setup-linux && ./scfa-re-setup-linux`. It finds Forged Alliance (FAF's `fa_path.lua`, Steam, including the Flatpak one, GOG, or `--fa-dir <folder>`).
3. **Sign in to FAF** when it asks, as on Windows. Setup downloads FAF's game files into FAF's data folder (the FAF client's, else `~/.faforever`) and keeps the sign-in.
4. **Play.** Setup installs the engine into `~/.local/share/faf-re/engine` and adds **Forged Alliance (scfa-re)** to the menu and the desktop. It starts `scfa-launch`, which finds Forged Alliance and FAF's game files at every start.

### macOS

Every Mac with an Apple processor (M1 or later), with macOS from the row `MACOS oldest-macos` of [`cmake/settings/tools.cmake`](cmake/settings/tools.cmake) on.

1. **Download** `scfa-engine-<version>-macos-arm64.zip` from the [latest release](https://github.com/Draiget/scfa-re/releases/latest). Its SHA-256 is in the release's `SHA256SUMS.txt`.
2. **Unpack and move it.** Double-click the file, then move **Forged Alliance (scfa-re)** into Applications.
3. **Open it.** When the release's notes say that Apple has not checked the app, macOS asks for your word once: [Opening it the first time](docs/playing/MACOS.md#opening-it-the-first-time).
4. **Sign in to FAF** when it asks, as on Windows. The app finds Forged Alliance's files or asks for their folder: [Getting the game files](docs/playing/MACOS.md#getting-the-game-files).

### Forged Alliance from Steam

If you own Forged Alliance on Steam but it isn't installed, `scfa-re-setup --steam` downloads it (about 8.5 GB). Steam's own program isn't needed, so this also works on a Mac, where Steam doesn't install the game.

- **Sign in** by scanning a QR code with Steam's phone app, or with your account's name, password and Steam Guard code. The sign-in goes only to Steam and isn't saved.
- **The game** goes into a folder you choose, or `--fa-dir <folder>`. Only the parts the engine reads are downloaded.
- **An interrupted download** goes on from where it stopped when you run the same command again. On a finished game, the command checks every file and repairs damaged ones. In a copy that setup didn't download (`--fa-dir`), it asks first, as it replaces every file that differs from Steam's.
- **Language:** `--steam-language german` (or french, spanish, italian, russian, polish, czech, tchinese) adds that language's texts, and its speech where the game has it.

### Staying up to date

A new release downloads while you're in the launcher and installs when you close the game, or at once with Restart now (Options, "Update automatically"). FAF's game updates download after you sign in and go into place without a restart. The launcher's top bar shows what is downloading and how far it is. An interrupted download waits and goes on from where it stopped.

**Setup's options:** run setup again to update. `--game-files` brings FAF's game files up to date and `--no-game-files` never downloads them, `--faf-client` lets FAF's own client start this engine and `--no-faf-client` undoes that, `--uninstall` removes exactly what it installed (FAF's game files and the FAF sign-in stay, as FAF's client uses the same ones), `--check` only runs the checks, and `--help` lists the rest. A setup file saved before 2026-12-08 can't find the current packages: download it again.

<details>
<summary><b>Install by hand</b></summary>

- **Windows x64:** unzip `scfa-engine-<version>-x64.zip` into `C:\ProgramData\FAForever\bin_x64` (create the folder; it sits next to FAF's `bin` folder) and start it from there. The engine's own Lua, effects and interface textures are inside the exe; a `scfa` folder or `scfa-ui.nx2` an older package left there is no longer used and can be deleted:

  ```
  main_x64.exe /init init_faf.lua /nobugreport /log C:\ProgramData\FAForever\logs\main_x64.log
  ```

  This leaves FAF's own `bin` folder alone; deleting `bin_x64` removes it. If FAF's client starts this engine, clear its setting "Command Line Format for Executable" first.
- **Windows x86:** unzip `scfa-engine-<version>-x86.zip` into FAF's `bin` folder, next to `ForgedAlliance.exe` (keep that exe), and start `main.exe` the same way. Setup does this with `--x86`.
- **Linux x64:** extract `scfa-engine-<version>-linux-x64.tar.gz` into a folder of its own and start `./scfa-launch`.

Each package carries an `INSTALL.txt` with the steps.

</details>

If the game crashes, it writes `scfa_crash_<date>.txt` next to the exe, beside the log from `/log`.

To report a problem in a FAF Develop game, fill in the [FAF Develop report](https://github.com/Draiget/scfa-re/issues/new?template=faf-develop.yml).

## Report multiplayer connection problems

1. **Open the network panel** with **Ctrl+Shift+F11**, in the lobby or in the game. In the launcher's lobby, a click on the network line above the player list opens it too. In a player-to-player game started from the launcher, the panel lists every other player: whether the link is up, direct or relayed, its round trip, loss and resends. In a game on our server it shows the link to the server. The Log tab has the latest network log lines.
2. **Click Copy diagnostics** at the top right of the panel (Windows). It copies the game version, the state of each link and the latest network log lines.
3. **Paste it into an issue** on [Draiget/scfa-re](https://github.com/Draiget/scfa-re/issues), and say which player never connected.

On Windows, while the game runs its own player-to-player links, it also has an icon in the tray next to the clock. Its menu shows each player's link and has the panel, Reconnect, Copy diagnostics and Open log folder.

**Click a player's row** in the panel for **Reconnect**, **Relay only** and **No relay** on that player. If one player's link stays down, try Reconnect or Relay only. Tell us whether that brought the link up: it narrows the cause down a lot.

Copy the diagnostics before you quit: the network log lines in them are kept only while the game runs. The full log is in the file the game writes with `/log`. Setup's Windows shortcut writes it to `logs\main_x64.log` in FAF's data folder, usually `C:\ProgramData\FAForever` (`main.log` for x86), and the panel's Log folder button opens it. On Linux, Copy diagnostics, Log folder and the tray icon aren't there yet: attach the log file instead. A game started from FAF's own client links through FAF's ICE adapter, and the panel can only show that the adapter holds the links. More on the panel and the tray: [docs/network/LAUNCHER_NATIVE_NETWORK.md](docs/network/LAUNCHER_NATIVE_NETWORK.md).

## Build

Each task is [one command](#one-command-for-each-task), with the same words on macOS, Linux and Windows. [Android](#android), and [on Windows](#windows-1) `build.ps1` for the x86 game and for FAF's own folder, have their own parts below.

### One command for each task

First, in this order:

1. `./scfa path`, once, in the folder of the checkout (in `cmd`: `scfa path`). Then open a new terminal: from now on it is `scfa`, in every folder and in every shell. Inside a checkout it takes that one, elsewhere the one where `path` ran. `scfa path --remove` undoes it.
2. `scfa health` names what is missing on this computer and the command that installs it. It changes nothing.
3. `scfa play release` builds the game and starts it. The first build takes long, later ones build only what changed.

**Play with a friend.** Both computers need the same versions:

1. `scfa update` gets the newest release of the engine and the newest versions of your mods. Its last lines are your versions and the command for your friend, such as `scfa update 2026.12.004`.
2. Your friend runs that command. Compare the versions above it: they have to be the same.
3. Both start with `scfa play release`.

`scfa update engine` and `scfa update mods` do one of the two. `--latest` takes the newest commit in place of a release. Work of yours that is not upstream stays as it is, and the command says so. All of it: `scfa help update`.

Run the command in a terminal, from the checkout; on Windows write `scfa`. Or double-click its file in your checkout (on GitHub the link only shows it); on Linux that needs a file manager that runs scripts. What to install first: [macOS](#macos-apple-silicon), [Linux](#linux-1), [Windows](#windows-1).

| Command | What it does | File to double-click |
|---|---|---|
| **Set up this computer** | | |
| `scfa health` | says what this computer lacks to build, test and play, and what the caches take | [macOS](launch/macos/health.command), [Linux](launch/linux/health.sh), [Windows](launch/windows/health.cmd) |
| `scfa path` | makes `scfa` work in every folder; `path --remove` takes it back | only in a terminal |
| **Get the newest version** | | |
| `scfa update` | gets the newest release and the newest versions of your mods; `update --latest` takes the newest commit, `update 2026.12.004` that release. It builds and starts nothing | [macOS](launch/macos/update.command), [Linux](launch/linux/update.sh), [Windows](launch/windows/update.cmd) |
| `scfa fetch` | brings the build tools and libraries that this version names. Every command does it by itself when something is older; nothing goes into the system | [macOS](launch/macos/fetch.command), [Linux](launch/linux/fetch.sh), [Windows](launch/windows/fetch.cmd) |
| **Play** | | |
| `scfa play dev`, `scfa play release`, `scfa play debug` | builds the game from the sources that you have and starts it. `dev` is for daily work, `release` is the game as players get it, `debug` is not optimized, so slow: to look for a fault. A newer version comes only with `update` | dev: [macOS](launch/macos/play-dev.command), [Linux](launch/linux/play-dev.sh), [Windows](launch/windows/play-dev.cmd); release: [macOS](launch/macos/play-release.command), [Linux](launch/linux/play-release.sh), [Windows](launch/windows/play-release.cmd); debug: [macOS](launch/macos/play-debug.command), [Linux](launch/linux/play-debug.sh), [Windows](launch/windows/play-debug.cmd) |
| `scfa play release with 947 949` | plays the newest `master` with these open pull requests on top, in a folder of its own; `build`, `test`, `debug` and others take `with` too ([more](docs/development/COMMANDS.md#pull-requests-that-are-not-merged-yet)) | only in a terminal |
| **Change the engine** | | |
| `scfa build dev`, `scfa build release`, `scfa build debug` | builds the game and the server, and starts nothing. Behind it stand the parts: `scfa build dev headless`, or `all` | dev: [macOS](launch/macos/build-dev.command), [Linux](launch/linux/build-dev.sh), [Windows](launch/windows/build-dev.cmd); release: [macOS](launch/macos/build-release.command), [Linux](launch/linux/build-release.sh), [Windows](launch/windows/build-release.cmd); debug: [macOS](launch/macos/build-debug.command), [Linux](launch/linux/build-debug.sh), [Windows](launch/windows/build-debug.cmd) |
| `scfa test dev`, `scfa test release`, `scfa test debug` | runs every test in C++, the checks of the scripts and the recorded games. Behind it stand the parts: `scfa test dev server`; `changed` for what your change reaches; `-R <regex>` for the C++ tests whose name matches | dev: [macOS](launch/macos/test-dev.command), [Linux](launch/linux/test-dev.sh), [Windows](launch/windows/test-dev.cmd); release: [macOS](launch/macos/test-release.command), [Linux](launch/linux/test-release.sh), [Windows](launch/windows/test-release.cmd); debug: [macOS](launch/macos/test-debug.command), [Linux](launch/linux/test-debug.sh), [Windows](launch/windows/test-debug.cmd) |
| `scfa format` | formats the C++ lines, scripts and Python you changed, as the pull request check wants; `format --check` only looks | [macOS](launch/macos/format.command), [Linux](launch/linux/format.sh), [Windows](launch/windows/format.cmd) |
| `scfa check` | runs what a pull request must pass, as far as this computer can, and says how to repeat only what failed. `check --plan` runs nothing and prints which programs and tests your change reaches; `check --quick` runs the short checks and those tests while you work | [macOS](launch/macos/check.command), [Linux](launch/linux/check.sh), [Windows](launch/windows/check.cmd) |
| `scfa hooks` | says whether git checks a change before it pushes; `hooks install` has it run `check --quick` then, `hooks uninstall` takes that back. Local help, no proof for a merge | [macOS](launch/macos/hooks.command), [Linux](launch/linux/hooks.sh), [Windows](launch/windows/hooks.cmd) |
| **Look for faults** | | |
| `scfa debug debug`, `scfa debug release` | starts the game in the debugger | debug: [macOS](launch/macos/debug-debug.command), [Linux](launch/linux/debug-debug.sh), [Windows](launch/windows/debug-debug.cmd); release: [macOS](launch/macos/debug-release.command), [Linux](launch/linux/debug-release.sh), [Windows](launch/windows/debug-release.cmd) |
| `scfa test memory` | finds memory errors in what the tests run | [macOS](launch/macos/test-memory.command), [Linux](launch/linux/test-memory.sh), [Windows](launch/windows/test-memory.cmd) |
| `scfa test races` | finds data races between threads in what the tests run | [macOS](launch/macos/test-races.command), [Linux](launch/linux/test-races.sh), [Windows](launch/windows/test-races.cmd) |
| `scfa test dev replays`, `scfa test release replays`, `scfa test debug replays` | plays recorded games and compares every beat's checksum with the players'. Run it after a change to the simulation, a container, the network code or the replay code; it needs a network and the game's files | dev: [macOS](launch/macos/test-dev-replays.command), [Linux](launch/linux/test-dev-replays.sh), [Windows](launch/windows/test-dev-replays.cmd); release: [macOS](launch/macos/test-release-replays.command), [Linux](launch/linux/test-release-replays.sh), [Windows](launch/windows/test-release-replays.cmd); debug: [macOS](launch/macos/test-debug-replays.command), [Linux](launch/linux/test-debug-replays.sh), [Windows](launch/windows/test-debug-replays.cmd) |
| `scfa test release scripts` | looks for faults in scripts, Python and workflows | only in a terminal |
| `scfa test coverage` | runs every test and shows which lines of `src/` they reach | [macOS](launch/macos/test-coverage.command), [Linux](launch/linux/test-coverage.sh), [Windows](launch/windows/test-coverage.cmd) |
| **Make it faster** | | |
| `scfa perf` | starts the game as `play` does and lists the functions it spent its time in | [macOS](launch/macos/perf.command), [Linux](launch/linux/perf.sh), [Windows](launch/windows/perf.cmd) |
| `scfa profile` | records what the game runs on this computer, from a few recorded games, and optimizes every later build of the game for it. Takes hours, once; needs a network and the game's files | [macOS](launch/macos/profile.command), [Linux](launch/linux/profile.sh), [Windows](launch/windows/profile.cmd) |
| **Publish** | | |
| `scfa package` | makes the package that people download, for this system, and looks into it; `package --target android-arm64` makes that one. It publishes nothing: [docs/development/BUILDING.md](docs/development/BUILDING.md#the-game-that-people-download) | [macOS](launch/macos/package.command), [Linux](launch/linux/package.sh), [Windows](launch/windows/package.cmd) |
| **Free space** | | |
| `scfa clean` | deletes the builds, logs and temporary files of this checkout; `clean play` deletes one build | [macOS](launch/macos/clean.command), [Linux](launch/linux/clean.sh), [Windows](launch/windows/clean.cmd) |
| `scfa clean unused` | deletes from the shared cache what no checkout uses any more | [macOS](launch/macos/clean-unused.command), [Linux](launch/linux/clean-unused.sh), [Windows](launch/windows/clean-unused.cmd) |
| `scfa clean cache` | shows what emptying the shared cache would delete, and the line that does it | [macOS](launch/macos/clean-cache.command), [Linux](launch/linux/clean-cache.sh), [Windows](launch/windows/clean-cache.cmd) |
| `scfa clean all` | does the first two | [macOS](launch/macos/clean-all.command), [Linux](launch/linux/clean-all.sh), [Windows](launch/windows/clean-all.cmd) |

- **The game's options** may follow `play`: `scfa play release /windowed 2048 1280`. [Options in a network game](docs/reference/SWITCHES.md#options-in-a-network-game) says which are safe with other players.
- `scfa help` lists the commands. With the name of one, as in `scfa help test`, it says everything about it: its options, how long it takes, and where its results and logs are. [docs/reference/COMMAND-REFERENCE.md](docs/reference/COMMAND-REFERENCE.md) has the same for all commands.
- **You want to change the engine?** [docs/development/DEVELOPING.md](docs/development/DEVELOPING.md) goes from nothing to your first pull request, with the shortest command for each kind of change.
- [docs/development/BUILDING.md](docs/development/BUILDING.md) says which command to use for what, which settings of a build you may change, and which nobody may.
- [docs/development/COMMANDS.md](docs/development/COMMANDS.md) says why the commands and their cache are as they are, and what a change of them needs.
- **For scripts and AI agents** the output is short: when it does not go to a terminal, a long step prints one line at its start and one at its end, and after a failure the errors and the failed tests. The whole output is in `tmp/logs/`. `--quiet` and `--verbose`, right after the command, choose the form.
- **All your checkouts on one computer share one cache**, worktrees too: downloads, compiled code, what the linker compiled, on macOS and Linux also the pictures, and on macOS FFmpeg and the shader compiler. The first build fills it; another checkout then needs no network, and it compiles only what the cache lacks. `health` shows where it is and what it takes; [Shared cache](docs/reference/SWITCHES.md#shared-cache) says how to move it or to switch it off.
- **A further worktree,** for a second branch beside the first, needs no download and no submodule step by hand:

  ```
  git worktree add ../scfa-re-<name> -b <branch>
  cd ../scfa-re-<name>
  scfa build release
  ```

  When you are done with it, commit what you want to keep, then `git worktree remove --force ../scfa-re-<name>`: without `--force` git refuses once a build has fetched the submodules there, and with it changes that are not committed go too. After that `scfa clean unused` in another checkout frees what only it used of the shared cache.
- **The `clean` files** show what they would delete and ask before they do; in a terminal, `--dry-run` only shows it. The game, its settings, your sources, crash reports and a build that is running always stay.

### Windows

CMake and clang-cl build the game for x64 and x86. The C/C++ runtime is linked statically, so the executables need no MSVC runtime DLLs.

#### Requirements

- **[LLVM](https://github.com/llvm/llvm-project/releases)** in `C:\Program Files\LLVM`, or set `LLVM_ROOT`. The releases are built with `WINDOWS llvm` of [`cmake/settings/tools.cmake`](cmake/settings/tools.cmake).
- **Visual Studio** with the C++ workload; Visual Studio Build Tools work too. The build uses its MSVC headers and static libraries and the Windows SDK, not the IDE. A Visual Studio whose own toolset is a newer one also needs the toolset of the releases (below).
- **CMake and Ninja**, from their `RELEASE` in [`tools.cmake`](cmake/settings/tools.cmake) on, on `PATH` or from Visual Studio's "C++ CMake tools for Windows" component.
- **Git**.

CI and the releases build with the MSVC toolset of the row `WINDOWS msvc` of [`cmake/settings/tools.cmake`](cmake/settings/tools.cmake). A newer Visual Studio installs it as one of the components "MSVC ... C++ x64/x86 build tools"; its own default toolset is not the one the releases are built with. The build takes the toolset of the developer prompt it runs in, else the default toolset of the newest Visual Studio installed. So with a newer one, build from a prompt set up for that toolset (`"<Visual Studio>\VC\Auxiliary\Build\vcvars64.bat" -vcvars_ver=<release>`), or configure with `-DSCFA_MSVC_TOOLS_DIR=<Visual Studio>\VC\Tools\MSVC\<release>.<build>`. A build folder keeps the toolset it was first configured with; `.\build.ps1 -Rebuild` configures it again.

#### Building

```powershell
git clone --recursive https://github.com/Draiget/scfa-re.git
cd scfa-re
.\build.ps1
```

This builds x64 Release and copies `main_x64.exe` with its `.pdb`, the `scfa\` hook folder and the DXC DLLs into `C:\ProgramData\FAForever\bin_x64`, replacing the `main_x64.exe` you play with. Use `-Name` to keep that exe. Where Windows says that running scripts is disabled: `powershell -ExecutionPolicy Bypass -File build.ps1`, with the same options after it.

| Command | Result |
|---|---|
| `.\build.ps1 -Arch both` | x64 and x86 (x86 goes to `C:\ProgramData\FAForever\bin\main.exe`) |
| `.\build.ps1 -Arch x86 -Name main_test` | another exe name, to keep the current build alongside |
| `.\build.ps1 -NoBuild` | copies the last build only |

Other options: `-Configuration Debug`, `-Profile` (see [Profiling with Tracy](#profiling-with-tracy)), `-FafDir`, `-Out` (also copy into `out\<arch>\`), `-NoCopy`, `-Rebuild`, `-Jobs`.

For work on the engine, the [commands](#one-command-for-each-task) build x64 in a folder of their own and leave FAF's folders as they are. Once, in PowerShell or Git Bash (in `cmd` without `./`):

```powershell
./scfa path
```

Then in a new terminal, whichever you like:

```powershell
scfa health
scfa play release
```

`health` says what is missing and how to install it. `play` starts the x64 game from its build folder on the files of [FAF's client](https://faforever.com), which has to have started a game or a replay once. `test races` runs in [WSL](docs/development/COMMANDS.md#test-races-on-windows), with the build of Linux, and `debug` opens LLDB in a window of its own.

| From PowerShell | Works? |
|---|---|
| `scfa play release` after `./scfa path`, or `./scfa play release` in the root | yes |
| the full path, as in `C:\src\scfa-re\scfa play release` | only with the ending, `scfa.cmd` |
| an argument with `&` or `^` and no space in it, as in `'a&b'` | no; type the command in `cmd`, with `"a&b"` |
| an argument with the name of a variable between two `%`, as in `'%TEMP%'` | no; `cmd` puts the variable's value there |

### Dependencies

Configuring brings `dependencies/` up to date: it clones missing submodules, fetches missing downloads pinned by commit or SHA256, and applies the FAF patches in `dependencies/patches/`. What it downloaded is kept once for all your checkouts, in the [shared cache](docs/reference/SWITCHES.md#shared-cache), so a new worktree or clone needs no network for it. A submodule cloned this way holds only its pinned commit; `git -C dependencies/<name> fetch --unshallow` gets the others. A submodule that isn't on its pinned commit, or whose patches changed, is reset first; anything changed or added in it goes into that submodule's own stash before the reset (`git -C dependencies/<name> stash list`), and configure says so. The full list is in [Libraries the engine uses](#libraries-the-engine-uses). `cmake -P cmake/ScfaDependencies.cmake` does the same without configuring.

### Linux

An x86-64 or ARM64 build, for the processor of your computer, with the rows `LINUX` of [`cmake/settings/tools.cmake`](cmake/settings/tools.cmake): clang, lld and libc++ of LLVM, CMake and Ninja, installed on the Ubuntu of the row `LINUX image` by `tools/linux/toolchain.sh` (or the image in `tools/linux/Dockerfile`). The simulation must match the Windows builds bit for bit, so a release has one clang and one glibc; a build of your own takes newer ones too. The programs run on the glibc of the row `LINUX oldest-glibc` or a newer one. It builds the headless simulation and its tests, the dedicated server, and the game client (in progress, #270).

**1. Get the code and install the tools**, once, on that Ubuntu. The script installs the compiler, CMake, Ninja, ccache and, with `--client`, the headers of the window system.

```sh
sudo apt-get install -y git
```

Then, in one piece:

```sh
git clone https://github.com/Draiget/scfa-re.git
cd scfa-re
bash tools/linux/toolchain.sh --client
```

**2. Make the command yours,** once. `path` makes `scfa` work in every folder, without the `./` in front. It puts one small program into a folder of yours and says whether you need a new terminal.

```sh
./scfa path
```

**3. Check your computer,** in the new terminal. `health` changes nothing. It names what is still missing and how to install it.

```sh
scfa health
```

**4. Play.** The first build takes long; later ones build only what changed. `play` needs the folder of *Forged Alliance* and FAF's data folder, which it looks for as the [Linux release](#linux) does; for folders in other places, set `SCFA_FA_PATH`, `SCFA_DATA_DIR` and `SCFA_VAULT_PATH` (maps and mods).

```sh
scfa play release
```

The headless simulation and the server alone, without the client's headers. No command does this, because each builds the client or the tests:

```sh
cmake --preset linux-clang-x64-release
cmake --build --preset linux-clang-x64-release --target headless server
```

### macOS (Apple silicon)

To play, [install a release](#macos). `bash tools/release/macos/build.sh` makes the same app from your checkout: [docs/playing/MACOS.md](docs/playing/MACOS.md) is the guide for players.

For work on the engine, each task is [one command](#one-command-for-each-task). `scfa play release` builds the game client ([in progress](https://github.com/Draiget/scfa-re/issues/273)) as a native arm64 program and starts it. It runs on macOS from the row `MACOS oldest-macos` of [`cmake/settings/tools.cmake`](cmake/settings/tools.cmake) on.

**1. Install the tools**, once. First Apple's SDK, linker and debugger, with git, make and python3. It opens a window: wait until that is done.

```sh
xcode-select --install
```

Then, with [Homebrew](https://brew.sh), the tools of the build. `ccache` keeps what was compiled for the next build. `numpy` and `pillow`, with Chrome or Chromium, draw the pictures of "Updated UI visuals"; the game works without them.

```sh
brew install cmake ninja ccache numpy pillow
```

**2. Get the code and make the command yours,** once. `path` makes `scfa` work in every folder, without the `./` in front. It puts one small program into a folder of yours and says whether you need a new terminal.

```sh
git clone https://github.com/Draiget/scfa-re.git
cd scfa-re
./scfa path
```

**3. Check your Mac,** in the new terminal. `health` changes nothing. It names what is still missing and how to install it.

```sh
scfa health
```

**4. Play.** The first build takes long, because it also makes the shader compiler; later ones build only what changed.

```sh
scfa play release
```

- **The compiler** is the LLVM of the other systems, the row `MACOS llvm` in [`cmake/settings/tools.cmake`](cmake/settings/tools.cmake). Each command fetches it by itself, once: about 440 MB. Apple's tools give the SDK, the linker and the signing. [You need](docs/playing/MACOS.md#you-need) says which Xcode is new enough; its Command Line Tools do as well ([Apple's downloads](https://developer.apple.com/download/all/)). `health` checks both.
- **The game's files:** `play` looks for them as the [Linux release](#linux) does. It needs the folder of *Forged Alliance* ([how to get it](docs/playing/MACOS.md#getting-the-game-files)) and FAF's data folder, which the Mac app fills after a sign-in, and FAF's client when it starts a game or a replay. For folders in other places, set `SCFA_FA_PATH`, `SCFA_DATA_DIR` and `SCFA_VAULT_PATH` (maps and mods).
- **Window sizes** are in pixels, as on Windows: on a Retina display, 2048×1280 is a window of 1024×640.

Apple silicon has no x87 unit, so the simulation's x87 routines run in software there (`src/legacy/math/x87`), checked against an Intel x87 unit by `tools/x87-oracle` ([docs/development/X87_MATH.md](docs/development/X87_MATH.md)). A NaN made by an invalid operation has a positive sign on ARM and a negative one on x86. The engine turns it where a number leaves it, so the checksums agree ([`NanSign.h`](src/platform/NanSign.h)). The build sets and checks that math's [compiler settings](docs/development/X87_MATH.md#compiler-settings); there is nothing to pass.

### Android

An arm64 app for Android from the API level of the row `ANDROID oldest-android` on and a GPU with Vulkan 1.3, or 1.1 with timeline semaphores and scalar block layout, built on a Linux or macOS host with an NDK from `RELEASE` on (`ANDROID ndk` of [`cmake/settings/tools.cmake`](cmake/settings/tools.cmake), looked for under `$ANDROID_HOME/ndk`), CMake, Ninja and for the app a JDK from their `RELEASE` on, and the Android SDK. The client is a shared library, `libscfa_client.so`, which the app's SDL activity starts (`android/`); DXC and FFmpeg are cross-built from their sources. The same presets build the headless simulation and its tests.

The app is then `app/build/outputs/apk/release/app-release.apk` in `android`.

```sh
cmake --preset android-arm64-release -DSCFA_POSIX_CLIENT=ON
cmake --build --preset android-arm64-release --target scfa_client
cd android && ./gradlew assembleRelease
```

For generated maps the APK includes a headless Android build of OpenJDK. The Gradle build uses Python 3 to fetch
and check the archives of `LIBRARY map-java` in [`tools.cmake`](cmake/settings/tools.cmake),
from [MojoLauncher's Android OpenJDK build](https://github.com/MojoLauncher/android-openjdk-build-17-25).
The app unpacks the runtime into its private code cache only when a replay or match first needs it. Allow about
150 MiB for that copy, plus the generator and its maps. Each generator downloads once from
[FAF's Neroxis releases](https://github.com/FAForever/Neroxis-Map-Generator/releases). Android accepts the versions
listed in `AndroidGeneratorSha256` in `src/moho/app/MapGenerator.cpp` and verifies the JAR before running it.
Already installed maps also work without a listed generator. Choose Watch again to retry an interrupted generation.

The app's first start connects over Wi-Fi to a computer running scfa-re (**Options → Share to phone**): tap **Scan QR** (built-in camera scanner) or **PC / PIN** to transfer Forged Alliance's files, UI mods, and FAF's game files (FAF's init file and any missing packages come from FAF's update server, about 700 MB total). Without a computer, **Download from Steam** gets Forged Alliance's files (about 8.5 GB) with a Steam account that owns the game. Every start after that goes straight to the game's menu. The bottom **Game files** bar keeps **Default (internal)** storage or lets the player choose a custom folder on device storage (such as `/sdcard/SCFA`) so files, mods and replays survive reinstalls; FAF's data uses a visible `faf/` folder (migrating any legacy `.faforever/` automatically). The setup screen also has an `EN`/`RU` language toggle, and **Verify files** beside **Play** checks every FA and FAF file against the computer's share (missing files, size mismatches, and archive CRC32) with one-tap **Repair**. The fingers play by the touch scheme Griff, which gives the selection a route from a handle beside it, or as the mouse (Options → Gameplay → Touch controls; see [docs/playing/TOUCH_CONTROLS.md](docs/playing/TOUCH_CONTROLS.md)). Back is Escape. A player who leaves the app finds a game played alone, a replay or the campaign as they left it, for two hours; loading and downloads go on until they are done, and a lobby or a game with others for half an hour (`KeepRunning.java`, `src/moho/app/BackgroundRule.h`). Share log, in the game menu, on the launcher's bar and on the app icon's menu, hands the game's logs to the system's share sheet for a bug report. The launcher says when a newer release is out and opens its APK in the phone's browser; opening the download installs it over the app, whose files and settings stay. At the sign-in to FAF's lobby the app makes the unique_id from what Android tells an app about the phone: its id for this app, the maker, model, board and processor, and Android's version.

To verify files, sync UI mods, or change the **Game files** folder later, open **Options → Game files → Open** in the launcher (which restarts into setup) or hold the app's icon and choose **Game files**. An import replaces the files it brings once all of them are in, and settings, saved games and replays stay.

The game mode a player gives the game on the phone counts: *battery saver* holds it to 30 frames a second, *standard* and *performance* play by the game's own settings. `adb shell cmd game mode battery dev.draiget.scfare` sets one without the phone's panel.

### IDEs

- **Visual Studio:** File → Open → Folder, then pick a preset.
- **VS Code:** install the recommended extensions (CMake Tools, C/C++). CMake Tools offers the same presets, and IntelliSense reads the configured preset.

### Profiling with Tracy

A profile build adds [Tracy](https://github.com/wolfpld/tracy) instrumentation: zones for the sim beat and its phases, the sim and UI Lua garbage collection, the worker pool tasks, rendering, `Present`, the UI and UDP send/receive, a frame mark per rendered frame and per sim beat, thread names, and every engine allocation and free.

```powershell
.\build.ps1 -Profile    # -> bin_x64\main_x64_profile.exe
.\run_tracy.bat         # the Tracy profiler; downloads it into tools\tracy\ on first run
```

The profiler connects only to a game with the same release of Tracy: after its row in the file of versions was raised, make the profile build again.

A profile build is copied as `main_x64_profile.exe` (x86: `main_profile.exe`), so it never replaces the `main_x64.exe` you play with; `-Name` picks another name. Without `build.ps1`: `cmake --preset clang-x64-profile; cmake --build --preset clang-x64-profile` (also `clang-x86-profile`). The preset sets `SCFA_ENABLE_TRACY=ON`, and configuring fetches Tracy from GitHub.

The client collects only while a profiler is connected (`TRACY_ON_DEMAND`): start the game, then connect from the profiler; it listens on port 8086. Engine code uses the `FAF_PROFILE_*` macros from `src/scfa/core/profiling/Profiler.h`. In every other build they compile to nothing, so release builds are unchanged.

## What is and isn't here

- **Here:** the engine's C++ source with the project's changes, build files, tests, and the tooling used to check behaviour against the original.
- **Not here:** the game itself: no game binary or executable, and no assets, maps, sounds, movies or game scripts. **You need your own legitimately obtained copy of the game.** Nothing here distributes, circumvents or replaces it.
- **License:** [GNU AGPL 3.0 or later](LICENSE) for the engine's code; the terms are in [LEGAL.md](LEGAL.md).

## Libraries the engine uses

**[`cmake/settings/tools.cmake`](cmake/settings/tools.cmake) has a row for each**: its release, licence, purpose, address, digest and [patches](dependencies/patches). Configuring fetches, checks and patches them. Nearly all are compiled from source.

Lua is part of the engine source: it carries the Lua 5.0 C API headers of LuaPlus build 1081 (`src/lua/luaplus/`, MIT; notices in `src/lua/luaplus/LICENSE`), not the LuaPlus library. The UI's incremental collector (`src/lua/LuaGcIncremental.inl`) is ported from Lua 5.1.5 (MIT; notice at the top of that file). The software x87 follows the instruction procedures of softfpu (MIT; notice in [x87 math](docs/development/X87_MATH.md#sources)). The original's BugSplat crash reporter is not used. Graphics: Direct3D 9 and 10 as shipped, plus Direct3D 11, Direct3D 12 and Vulkan added here.

## SFD movie playback

The engine does not use or distribute the CRI Sofdec/ADX runtime. `.sfd` support is an independent implementation with FFmpeg and a bounded FAF metadata parser. The legacy `mwPly*`/`ADXM_*` names remain only as a compatibility facade for the recovered call sites. Embedded audio and optional external XACT sound/voice cues stay separate. Profile, dependency setup, validation and unsupported composition modes: [docs/graphics/SCFA_SFD_COMPATIBILITY.md](docs/graphics/SCFA_SFD_COMPATIBILITY.md).

## Donations

This rebuild took a lot of time and paid AI compute. If it is useful to you, donations in ETH are welcome: `0x8f614802906dF231b8fbC9a6f11C6728D2A13DDF`

## Credits

Built on years of engine study by [Hdt80bro](https://github.com/Hdt80bro), [4z0t](https://github.com/4z0t) and others.

The map editor's terrain, texturing, generator, mission and unit tools are largely [Marlo](https://github.com/UnsilentMarLo)'s work from his FAF Studio editor; [docs/playing/MAP_EDITOR.md](docs/playing/MAP_EDITOR.md#credits) lists what came from it.

### Contributors

Thanks to everyone whose code is part of the engine: [zhanghm18GIT](https://github.com/zhanghm18GIT), [M3RT1N99](https://github.com/M3RT1N99), [lL1l1](https://github.com/lL1l1), [SergiusDu](https://github.com/SergiusDu), [4z0t](https://github.com/4z0t), [GodFuper](https://github.com/GodFuper), [comsci20-lab](https://github.com/comsci20-lab), [UnsilentMarLo](https://github.com/UnsilentMarLo), [p4block](https://github.com/p4block), [WinoGarcia](https://github.com/WinoGarcia), [yajiedesign](https://github.com/yajiedesign), [Jaredl-Dev](https://github.com/Jaredl-Dev), [Juliansgith](https://github.com/Juliansgith), [Lightningbulb2](https://github.com/Lightningbulb2) and [ScottiDoes](https://github.com/ScottiDoes). The full record is the repository's [contributor list](https://github.com/Draiget/scfa-re/graphs/contributors) and its history.
