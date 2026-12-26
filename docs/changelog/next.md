<!-- Made by tools/docs/changelog.py from data/next.json: change that file, then run `changelog.py render`. -->

# scfa-re: not released yet

On master, in no release yet. Last change 2026-12-26 · up to [`caf7e25`](https://github.com/Draiget/scfa-re/commit/caf7e25fb6540eda909e81636ac1d57965511159) · changes since [2026.12.005](2026.12.005.md) · [every commit](https://github.com/Draiget/scfa-re/compare/2026.12.005...master)

<img src="badges/new.svg" alt="New" height="18" align="absmiddle"> 9 &nbsp; <img src="badges/changed.svg" alt="Changed" height="18" align="absmiddle"> 1 &nbsp; <img src="badges/faster.svg" alt="Faster" height="18" align="absmiddle"> 3 &nbsp; <img src="badges/fixed.svg" alt="Fixed" height="18" align="absmiddle"> 11

## Speed

- <img src="badges/faster.svg" alt="Faster" height="18" align="absmiddle"> With the network graph open, the windows around it cost the graphics card less to draw. <a href="https://github.com/Draiget/scfa-re/commit/11ca65f4d" title="Commit 11ca65f"><img src="badges/commit.svg" alt="commit 11ca65f" height="14" align="absmiddle"></a>
- <img src="badges/faster.svg" alt="Faster" height="18" align="absmiddle"> With hundreds of maps or mods the menu no longer stops for seconds the first time it lists them after a start of the PC. [#1152](https://github.com/Draiget/scfa-re/pull/1152) <a href="https://github.com/Draiget/scfa-re/commit/e57af1140" title="Commit e57af11"><img src="badges/commit.svg" alt="commit e57af11" height="14" align="absmiddle"></a>
- <img src="badges/faster.svg" alt="Faster" height="18" align="absmiddle"> On Windows the interface now rarely freezes for a few milliseconds while it checks which keys are held down. <a href="https://github.com/Draiget/scfa-re/commit/8767d31c3" title="Commit 8767d31"><img src="badges/commit.svg" alt="commit 8767d31" height="14" align="absmiddle"></a>

## Gameplay

- <img src="badges/new.svg" alt="New" height="18" align="absmiddle"> New lobby option Build From Range: engineers build from as far away as they can reach, and stop where they reach the most of what they have queued, so they drive less. Every player needs this engine. [#1158](https://github.com/Draiget/scfa-re/pull/1158) <a href="https://github.com/Draiget/scfa-re/commit/2bb3896e5" title="Commit 2bb3896"><img src="badges/commit.svg" alt="commit 2bb3896" height="14" align="absmiddle"></a>

## Interface

- <img src="badges/new.svg" alt="New" height="18" align="absmiddle"> Touch scrolling in menus, lists, the lobby chat and in-game windows follows your finger smoothly and glides on, and the launcher's scroll bars no longer cover the rows. [#1162](https://github.com/Draiget/scfa-re/pull/1162) <a href="https://github.com/Draiget/scfa-re/commit/ac01048d8" title="Commit ac01048"><img src="badges/commit.svg" alt="commit ac01048" height="14" align="absmiddle"></a>
- <img src="badges/fixed.svg" alt="Fixed" height="18" align="absmiddle"> The lobby's sim speed estimate is closer to how recorded games really ran, and more of its slowdown warnings are right. <a href="https://github.com/Draiget/scfa-re/commit/ab4a08cf8" title="Commit ab4a08c"><img src="badges/commit.svg" alt="commit ab4a08c" height="14" align="absmiddle"></a>
- <img src="badges/fixed.svg" alt="Fixed" height="18" align="absmiddle"> Measuring your PC's sim speed in the lobby takes about a minute at most, and it is repeated when another program was busy meanwhile. <a href="https://github.com/Draiget/scfa-re/commit/964b4ab55" title="Commit 964b4ab"><img src="badges/commit.svg" alt="commit 964b4ab" height="14" align="absmiddle"></a>
- <img src="badges/fixed.svg" alt="Fixed" height="18" align="absmiddle"> Fixed the loading screen and fitted glass dialog borders overlapping the map preview on Android and small screens. [#1163](https://github.com/Draiget/scfa-re/pull/1163) <a href="https://github.com/Draiget/scfa-re/commit/ec9f1f85f" title="Commit ec9f1f8"><img src="badges/commit.svg" alt="commit ec9f1f8" height="14" align="absmiddle"></a>

## Launcher

- <img src="badges/new.svg" alt="New" height="18" align="absmiddle"> The launcher has a "Report a bug" button that sends your description with the logs and the last crash, no account needed; after a crash it offers to send the report. <a href="https://github.com/Draiget/scfa-re/commit/fc0f51dcf" title="Commit fc0f51d"><img src="badges/commit.svg" alt="commit fc0f51d" height="14" align="absmiddle"></a>
- <img src="badges/new.svg" alt="New" height="18" align="absmiddle"> Co-op, tutorials and Nomads download their missing game files by themselves when you are signed in to FAF (on Android: co-op), and long messages on the co-op page are no longer cut off. [#1164](https://github.com/Draiget/scfa-re/pull/1164) <a href="https://github.com/Draiget/scfa-re/commit/5ea917a57" title="Commit 5ea917a"><img src="badges/commit.svg" alt="commit 5ea917a" height="14" align="absmiddle"></a>
- <img src="badges/fixed.svg" alt="Fixed" height="18" align="absmiddle"> Playing a co-op campaign mission alone no longer spawns three extra allied commanders. [#1157](https://github.com/Draiget/scfa-re/pull/1157) <a href="https://github.com/Draiget/scfa-re/commit/be2e4bb6d" title="Commit be2e4bb"><img src="badges/commit.svg" alt="commit be2e4bb" height="14" align="absmiddle"></a>

## Replays

- <img src="badges/fixed.svg" alt="Fixed" height="18" align="absmiddle"> Opening a live game shown with a delay no longer freezes; a screen says it waits and starts by itself. <a href="https://github.com/Draiget/scfa-re/commit/43c05a3cf" title="Commit 43c05a3"><img src="badges/commit.svg" alt="commit 43c05a3" height="14" align="absmiddle"></a>

## Graphics

- <img src="badges/new.svg" alt="New" height="18" align="absmiddle"> Above Full HD, a profile without a saved Render resolution, as each new one, draws the 3D view at 75% of each side, but not under Full HD; Options > Video has it as Default. [#949](https://github.com/Draiget/scfa-re/pull/949) <a href="https://github.com/Draiget/scfa-re/commit/b9b015a81" title="Commit b9b015a"><img src="badges/commit.svg" alt="commit b9b015a" height="14" align="absmiddle"></a>
- <img src="badges/fixed.svg" alt="Fixed" height="18" align="absmiddle"> Far hills no longer show dark triangles when Ground depth is on. <a href="https://github.com/Draiget/scfa-re/commit/99b189b62" title="Commit 99b189b"><img src="badges/commit.svg" alt="commit 99b189b" height="14" align="absmiddle"></a>
- <img src="badges/fixed.svg" alt="Fixed" height="18" align="absmiddle"> Range rings no longer become overly thick when Render Scale is below 100%. [#1160](https://github.com/Draiget/scfa-re/pull/1160) <a href="https://github.com/Draiget/scfa-re/commit/5ce54fe80" title="Commit 5ce54fe"><img src="badges/commit.svg" alt="commit 5ce54fe" height="14" align="absmiddle"></a>

## Network

- <img src="badges/new.svg" alt="New" height="18" align="absmiddle"> Server lobbies have a new option, Spectator Delay: spectators watch 10 minutes behind unless changed. <a href="https://github.com/Draiget/scfa-re/commit/650bb4938" title="Commit 650bb49"><img src="badges/commit.svg" alt="commit 650bb49" height="14" align="absmiddle"></a>
- <img src="badges/fixed.svg" alt="Fixed" height="18" align="absmiddle"> In games on a server, engineers that are reclaiming no longer slide away and back when you give them an attack-move. <a href="https://github.com/Draiget/scfa-re/commit/caf7e25fb" title="Commit caf7e25"><img src="badges/commit.svg" alt="commit caf7e25" height="14" align="absmiddle"></a>

## Crash and desync reports

- <img src="badges/fixed.svg" alt="Fixed" height="18" align="absmiddle"> The game no longer crashes when it sends a report while its log folder holds a file with an unusual name. <a href="https://github.com/Draiget/scfa-re/commit/2f7470d39" title="Commit 2f7470d"><img src="badges/commit.svg" alt="commit 2f7470d" height="14" align="absmiddle"></a>

## Linux, macOS and Android

- <img src="badges/fixed.svg" alt="Fixed" height="18" align="absmiddle"> On Windows, the picture no longer stands still for seconds when it needs a file that is still loading in the background on a busy computer. [#1156](https://github.com/Draiget/scfa-re/pull/1156) <a href="https://github.com/Draiget/scfa-re/commit/325c0ba2a" title="Commit 325c0ba"><img src="badges/commit.svg" alt="commit 325c0ba" height="14" align="absmiddle"></a>

## Lua API and mods

- <img src="badges/new.svg" alt="New" height="18" align="absmiddle"> **6 new Lua functions** for mods and interface scripts: `CMauiControl:SetDrawApart`, `FafGameFiles_InstallMod`, `FafLibrary_BugReportInfo`, `FafLibrary_SendBugReport`, `FafLibrary_ShowBugReports`, `Touch_SetMenuBoxes`. [What each one does](https://github.com/Draiget/scfa-re/blob/master/docs/reference/lua-added.md).
- <img src="badges/new.svg" alt="New" height="18" align="absmiddle"> New console variable `wnd_SwitchDisplayMode` (default 0) lets full screen switch the display to the chosen resolution, as before. [#1154](https://github.com/Draiget/scfa-re/pull/1154) <a href="https://github.com/Draiget/scfa-re/commit/dbc10cc9a" title="Commit dbc10cc"><img src="badges/commit.svg" alt="commit dbc10cc" height="14" align="absmiddle"></a>

## Other changes

- <img src="badges/new.svg" alt="New" height="18" align="absmiddle"> Full screen at a lower resolution no longer switches the monitor on Direct3D 11, 12 and Vulkan: the game enlarges its picture itself, with a filter that keeps text sharper than plain smoothing, and Alt+Tab no longer changes the monitor's mode. [#1154](https://github.com/Draiget/scfa-re/pull/1154) <a href="https://github.com/Draiget/scfa-re/commit/dbc10cc9a" title="Commit dbc10cc"><img src="badges/commit.svg" alt="commit dbc10cc" height="14" align="absmiddle"></a>
- <img src="badges/changed.svg" alt="Changed" height="18" align="absmiddle"> The game is built with the newest versions of its compiler and libraries on every system. [#1147](https://github.com/Draiget/scfa-re/pull/1147) <a href="https://github.com/Draiget/scfa-re/commit/c253a7dcf" title="Commit c253a7d"><img src="badges/commit.svg" alt="commit c253a7d" height="14" align="absmiddle"></a>
- <img src="badges/fixed.svg" alt="Fixed" height="18" align="absmiddle"> On Linux, a crash that damaged the game's memory now leaves a crash report. <a href="https://github.com/Draiget/scfa-re/commit/f9b5109c1" title="Commit f9b5109"><img src="badges/commit.svg" alt="commit f9b5109" height="14" align="absmiddle"></a>

[All versions](README.md)
