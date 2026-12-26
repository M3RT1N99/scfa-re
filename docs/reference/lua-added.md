<!-- Made by tools/docs/lua_api.py from the source and data/lua-api.json: run its `render`, don't edit. -->

# Lua functions this engine adds

232 of the engine's 1476 Lua functions are not in the original game or in FAF's patches to it: mods and FAF's Lua can call them only on scfa-re. A script that must also run on FAF's game checks first, for example `if rawget(_G, 'GetRenderFeatures') then ... end`, or for a method `if unit.SetSelectionBracketPositionOverride then ... end`.

*Since* is the first release that has the function; *next release* means it is on master and not in a release yet. The full lists, with the game's own functions: [simulation](lua-sim.md), [interface](lua-interface.md), [both](lua-both.md), [start-up](lua-startup.md).

The text beside a function is the engine's own help line, the one the console command `LUADOC` prints, without the call it starts with. The small line under it has the arguments and what the function returns, with types where they are known: for the game's functions from FAF's annotated engine Lua, for the others from the help line's call or the notes kept for them. A method is called on its object (`unit:GetArmy()`), which is not listed as an argument. The name of a function this engine added or changed leads to its own section: its call with types, each argument and return value, and an example where one is written.

## Simulation (11)

The game's rules: units, armies, AI. Mods that change gameplay call these.

### Global functions

| Function | What it does | Since |
|---|---|---|
| [`CreateLight`](lua/globals-simulation.md#createlight) | Arguments: `entity: Entity \| nil`, `bone: string \| number \| nil`, `r: number`, `g: number`, `b: number`, `radius: number`, `intensity: number` · Returns: `id: number` | 2026.12.001 |
| [`DestroyLight`](lua/globals-simulation.md#destroylight) | Arguments: `id: number` · Returns: `ok: boolean` | 2026.12.001 |
| [`DrawScreenTable`](lua/globals-simulation.md#drawscreentable) | Debug lines pinned at screen pixels x, y, drawn this tick; each row a string or { label, value }<br><sub>Arguments: `x: number`, `y: number`, `rows: table`, `color: Color` (optional), `size: number` (optional)</sub> | 2026.12.005 |
| [`DrawWorldText`](lua/globals-simulation.md#drawworldtext) | A debug label at a point on the map, drawn this tick<br><sub>Arguments: `position: Vector`, `text: string \| number \| boolean`, `color: Color`, `size: number` (optional)</sub> | 2026.12.005 |
| [`ResetEnvironment`](lua/globals-simulation.md#resetenvironment) | Takes back everything SetEnvironment asked on this side. | 2026.12.005 |
| [`SetEnvironment`](lua/globals-simulation.md#setenvironment) | Asks for a time of day, weather, fog and exposure, laid over what was asked before: { time = { cycle, hour, dayMinutes, dayShare, nightLight, nightColor, duskColor }, weather = { kind, amount, ramp, programme, loopMinutes }, fog = { density, height, color, dawn, haze }, exposure = { bias, key } }. Visual only; the player's options decide what of it shows.<br><sub>Arguments: `environment: table`</sub> | 2026.12.005 |
| [`SetLight`](lua/globals-simulation.md#setlight) | Arguments: `id: number`, `r: number`, `g: number`, `b: number`, `radius: number`, `intensity: number` · Returns: `ok: boolean` | 2026.12.001 |
| [`SetLightOffset`](lua/globals-simulation.md#setlightoffset) | Arguments: `id: number`, `x: number`, `y: number`, `z: number` · Returns: `ok: boolean` | 2026.12.001 |
| [`SetLightPosition`](lua/globals-simulation.md#setlightposition) | Arguments: `id: number`, `x: number`, `y: number`, `z: number` · Returns: `ok: boolean` | 2026.12.001 |
| [`SetLightSpot`](lua/globals-simulation.md#setlightspot) | Arguments: `id: number`, `dx: number`, `dy: number`, `dz: number`, `coneDegrees: number` · Returns: `ok: boolean` | 2026.12.001 |

### UnitWeapon

| Function | What it does | Since |
|---|---|---|
| [`UnitWeapon:SetWeaponBusy`](lua/UnitWeapon.md#unitweaponsetweaponbusy) | Arguments: `busy: boolean` | 2026.12.005 |

## Interface (221)

The player's side: the screen, the launcher, the lobby, replays. UI mods call these.

### Global functions

| Function | What it does | Since |
|---|---|---|
| [`GetDisplayScale`](lua/globals-interface.md#getdisplayscale) | The system's scale of the display the game window is on: 1.0 at 100 %, 1.5 at 150 %. Absent on the original executable.<br><sub>Returns: `number`</sub> | 2026.11.014 |
| [`GetEngineInfo`](lua/globals-interface.md#getengineinfo) | The engine running the UI: Name 'faf-re', Version (release or nightly tag), Commit, TestedGameVersions (the FAF game versions its replay checks play), OldestGameVersion and LatestGameVersion (the FAF game versions whose engine patches it carries), FafClientStart (FAF's client started this game or replay). Absent on the original executable.<br><sub>Returns: `table`</sub> | 2026.11.014 |
| [`GetEnvironment`](lua/globals-interface.md#getenvironment) | The hour, daylight, weather, fog and exposure being drawn now, whether the map has an environment file, and what the map and the scripts ask (asked).<br><sub>Returns: `environment: table`</sub> | 2026.12.005 |
| [`GetReclaimZoomThreshold`](lua/globals-interface.md#getreclaimzoomthreshold) | Camera zoom threshold below which props (trees, rocks, wrecks) can be picked for reclaim. Absent on the original executable.<br><sub>Returns: `number`</sub> | 2026.12.005 |
| [`GetRenderFeatures`](lua/globals-interface.md#getrenderfeatures) | The renderer features of the active graphics API, for the Options screen | 2026.12.001 |
| [`GetReplayKeyframeTicks`](lua/globals-interface.md#getreplaykeyframeticks) | The ticks with a keyframe to move back to, in order.<br><sub>Returns: `table`</sub> | 2026.11.014 |
| [`GetReplayMomentLines`](lua/globals-interface.md#getreplaymomentlines) | The replay's key moments found ahead of the viewer, as lines of text, from line `from` (1 if not given) on, empty when nothing prepares the replay ahead; and whether more can come (the hidden process still runs). Absent on the original executable.<br><sub>Arguments: `from: number` (optional) · Returns: `lines: table`, `more: boolean`</sub> | 2026.12.005 |
| [`GetReplayTotalTicks`](lua/globals-interface.md#getreplaytotalticks) | The replay's length in ticks; 0 when not known.<br><sub>Returns: `number`</sub> | 2026.11.014 |
| [`LoadFont`](lua/globals-interface.md#loadfont) | Load a .ttf or .otf under /mods/&lt;mod&gt;/fonts/ and return the family to pass to SetFont, or nil when it is refused<br><sub>Arguments: `path: string` · Returns: `string`</sub> | 2026.11.014 |
| [`QueueMoveCommand`](lua/globals-interface.md#queuemovecommand) | Arguments: `commandId: number`, `targetCommandId: number` · Returns: `boolean` | 2026.11.016 |
| [`QueueTakeFirst`](lua/globals-interface.md#queuetakefirst) | Arguments: `commandId: number` · Returns: `boolean` | 2026.11.016 |
| [`ReplayCancelSeek`](lua/globals-interface.md#replaycancelseek) | Stops a seek where it is. | 2026.11.014 |
| [`ReplaySeek`](lua/globals-interface.md#replayseek) | Moves the replay to a tick, either way, keeping the view.<br><sub>Arguments: `tick: number`</sub> | 2026.11.014 |
| [`ReplaySeekKind`](lua/globals-interface.md#replayseekkind) | What ReplaySeek(tick) would do now: 'load' a keyframe or 'play' forward; nil when nothing or not known yet.<br><sub>Arguments: `tick: number` · Returns: `string`</sub> | 2026.11.014 |
| [`ReplaySeekProgress`](lua/globals-interface.md#replayseekprogress) | targetTick, currentTick, progress, restarting; nil when not seeking.<br><sub>Returns: `table`</sub> | 2026.11.014 |
| [`ResetEnvironment`](lua/globals-interface.md#resetenvironment) | Takes back everything SetEnvironment asked on this side. | 2026.12.005 |
| [`SelectCargoUnits`](lua/globals-interface.md#selectcargounits) | Arguments: `unitList: table`, `addToCurSel: boolean` (optional) | 2026.11.016 |
| [`SetEnvironment`](lua/globals-interface.md#setenvironment) | Asks for a time of day, weather, fog and exposure, laid over what was asked before: { time = { cycle, hour, dayMinutes, dayShare, nightLight, nightColor, duskColor }, weather = { kind, amount, ramp, programme, loopMinutes }, fog = { density, height, color, dawn, haze }, exposure = { bias, key } }. Visual only; the player's options decide what of it shows.<br><sub>Arguments: `environment: table`</sub> | 2026.12.005 |

### CLobby

| Function | What it does | Since |
|---|---|---|
| [`CLobby:GetCarryPlan`](lua/CLobby.md#clobbygetcarryplan) | Who simulates and who is carried in the game this lobby would launch.<br><sub>Returns: `table`</sub> | 2026.12.005 |
| [`CLobby:SetCarriedPlayers`](lua/CLobby.md#clobbysetcarriedplayers) | The lobby host's choice of a game in which only the fastest PCs simulate.<br><sub>Arguments: `on: boolean`</sub> | 2026.12.005 |

### CMauiBitmap

| Function | What it does | Since |
|---|---|---|
| [`CMauiBitmap:SetBars`](lua/CMauiBitmap.md#cmauibitmapsetbars) | Filled rectangles drawn as GPU shapes where the GPU can, five values each: left, top, width, height in screen pixels from the bitmap's top-left, and a colour; replaces a SetPlot graph<br><sub>Arguments: `bars: table \| nil`</sub> | 2026.12.005 |
| [`CMauiBitmap:SetPicture`](lua/CMauiBitmap.md#cmauibitmapsetpicture) | A picture of the interface's vector pack drawn by the GPU in place of the texture, `color` its currentColor, its strokes `strokeScale` times as wide; false when it can't be (no pack, no such picture, no GPU path): the texture stays<br><sub>Arguments: `name: string \| nil`, `color: string` (optional), `strokeScale: number` (optional) · Returns: `boolean`</sub> | 2026.12.005 |
| [`CMauiBitmap:SetPlot`](lua/CMauiBitmap.md#cmauibitmapsetplot) | A line graph across the bitmap drawn as GPU shapes where the GPU can: values spread evenly, the last at the right edge over `slots` places, `top` at the top; widths in design units<br><sub>Arguments: `values: table \| nil`, `top: number`, `lineColor: string`, `lineWidth: number`, `fillColor: string` (optional), `slots: number` (optional)</sub> | 2026.12.005 |
| [`CMauiBitmap:SetShapes`](lua/CMauiBitmap.md#cmauibitmapsetshapes) | Vector layers drawn in place of the texture where the GPU can, each { kind = 'box'\|'line'\|'circle', l, t, r, b, w, h, cut, round, notch, fill, scan, line, core, glow, halo, haloBlur, intensity, wash, washColor, washAlpha, washBlur, edge, edgeColor, shadow, shadowAlpha, shadowDrop, alpha, points, anchor }, lengths in design units times scale<br><sub>Arguments: `layers: table \| nil`, `scale: number` (optional)</sub> | 2026.12.005 |

### CMauiControl

| Function | What it does | Since |
|---|---|---|
| [`CMauiControl:GetClip`](lua/CMauiControl.md#cmauicontrolgetclip) | Return whether child controls are clipped to this control's bounds<br><sub>Returns: `boolean`</sub> | 2026.12.005 |
| [`CMauiControl:IsTransitioning`](lua/CMauiControl.md#cmauicontrolistransitioning) | Whether a transition of this control runs<br><sub>Returns: `boolean`</sub> | 2026.12.005 |
| [`CMauiControl:SetClip`](lua/CMauiControl.md#cmauicontrolsetclip) | Clip child quads and lines (and axis-aligned glyphs) to this control's bounds<br><sub>Arguments: `clip: boolean`</sub> | 2026.12.005 |
| [`CMauiControl:SetDrawApart`](lua/CMauiControl.md#cmauicontrolsetdrawapart) | True: a new draw begins with this control. For one that changes often, so that what is drawn before it can stay the last frame's (ui_DrawApart)<br><sub>Arguments: `apart`</sub> | next release |
| [`CMauiControl:SetHideTransition`](lua/CMauiControl.md#cmauicontrolsethidetransition) | The transition Hide() plays before the control leaves the screen; IsHidden() is true at once<br><sub>Arguments: `spec: table \| nil`</sub> | 2026.12.005 |
| [`CMauiControl:SetShowTransition`](lua/CMauiControl.md#cmauicontrolsetshowtransition) | The transition Show() plays (see Transition)<br><sub>Arguments: `spec: table \| nil`</sub> | 2026.12.005 |
| [`CMauiControl:Transition`](lua/CMauiControl.md#cmauicontroltransition) | Fades, slides or scales the control and its children as drawn, in the engine: { alpha, x, y, scale, scalex, scaley (one side alone; each a target, or { from, to }), seconds = 0.2, delay = 0, ease = 'out' ('linear', 'in', 'inout', 'back'), notify = false (calls OnTransitionDone(self, leaving) at the end) }. Layout and hit test stay.<br><sub>Arguments: `spec: table`</sub> | 2026.12.005 |

### CMauiText

| Function | What it does | Since |
|---|---|---|
| [`CMauiText:GetTextScale`](lua/CMauiText.md#cmauitextgettextscale) | Returns: `number` | 2026.11.014 |
| [`CMauiText:SetEllipsis`](lua/CMauiText.md#cmauitextsetellipsis) | With SetClipToWidth, a text wider than the control ends in '...' at the last whole character that fits, instead of being cut through a letter<br><sub>Arguments: `on: boolean`</sub> | 2026.12.005 |
| [`CMauiText:SetTextScale`](lua/CMauiText.md#cmauitextsettextscale) | Draw the text larger or smaller without moving the layout. The pivots say which point of the control stays put, 0 to 1 across it; the middle by default<br><sub>Arguments: `scale: number`, `pivotX: number` (optional), `pivotY: number` (optional)</sub> | 2026.11.014 |

### CUIWorldView

| Function | What it does | Since |
|---|---|---|
| [`CUIWorldView:IsInView`](lua/CUIWorldView.md#cuiworldviewisinview) | Arguments: `position: Vector` · Returns: `boolean` | 2026.11.016 |

### `FafChat_` functions

| Function | What it does | Since |
|---|---|---|
| [`FafChat_Channel`](lua/FafChat.md#fafchat_channel) | A channel's topic and users.<br><sub>Arguments: `channel: string` · Returns: `table`</sub> | 2026.11.016 |
| [`FafChat_Join`](lua/FafChat.md#fafchat_join) | Joins a channel.<br><sub>Arguments: `channel: string` · Returns: `ok: boolean`, `why: string`</sub> | 2026.11.016 |
| [`FafChat_Leave`](lua/FafChat.md#fafchat_leave) | Leaves a channel.<br><sub>Arguments: `channel: string` · Returns: `ok: boolean`, `why: string`</sub> | 2026.11.016 |
| [`FafChat_Lines`](lua/FafChat.md#fafchat_lines) | A channel's lines from a number on.<br><sub>Arguments: `channel: string`, `from: number` · Returns: `table`</sub> | 2026.11.016 |
| [`FafChat_Private`](lua/FafChat.md#fafchat_private) | A private conversation with that player among the channels.<br><sub>Arguments: `nick: string`</sub> | 2026.11.016 |
| [`FafChat_Say`](lua/FafChat.md#fafchat_say) | Says it in the channel.<br><sub>Arguments: `channel: string`, `text: string` · Returns: `ok: boolean`, `why: string`</sub> | 2026.11.016 |
| [`FafChat_Start`](lua/FafChat.md#fafchat_start) | Signs in to the FAF server's chat.<br><sub>Returns: `ok: boolean`, `why: string`</sub> | 2026.11.016 |
| [`FafChat_Status`](lua/FafChat.md#fafchat_status) | The chat's state, nick and channels.<br><sub>Returns: `table`</sub> | 2026.11.016 |

### `FafGameFiles_` functions

| Function | What it does | Since |
|---|---|---|
| [`FafGameFiles_ApplyNow`](lua/FafGameFiles.md#fafgamefiles_applynow) | Puts the staged FAF game files into place and mounts them, no restart (no game running); then build the front end again (EngineStartFrontEndUI).<br><sub>Returns: `ok: boolean`, `why: string`</sub> | 2026.12.001 |
| [`FafGameFiles_InstallMod`](lua/FafGameFiles.md#fafgamefiles_installmod) | Downloads and installs an add-on featured mod's latest files alongside the loaded FAF game files (FafGameFiles_State).<br><sub>Arguments: `mod: string` · Returns: `bool`, `string`</sub> | next release |
| [`FafGameFiles_Prepare`](lua/FafGameFiles.md#fafgamefiles_prepare) | Readies FAF's game files of that version (FafGameFiles_State).<br><sub>Arguments: `mod: string`, `version: number`, `modVersion: number` · Returns: `boolean`</sub> | 2026.11.016 |
| [`FafGameFiles_ReplayVersion`](lua/FafGameFiles.md#fafgamefiles_replayversion) | A replay's featured mod and game version.<br><sub>Arguments: `path: string` · Returns: `info: table`, `why: string`</sub> | 2026.11.016 |
| [`FafGameFiles_State`](lua/FafGameFiles.md#fafgamefiles_state) | The game files download: state, step, message, key, result (init file).<br><sub>Returns: `table`</sub> | 2026.11.016 |
| [`FafGameFiles_Update`](lua/FafGameFiles.md#fafgamefiles_update) | Stages FAF's latest game files for the next start (FafGameFiles_UpdateState).<br><sub>Returns: `ok: boolean`, `why: string`</sub> | 2026.12.001 |
| [`FafGameFiles_UpdateState`](lua/FafGameFiles.md#fafgamefiles_updatestate) | The latest game files check: state, step, message, result ('current &lt;version&gt;' or 'staged &lt;version&gt;'), and this start's apply: applied, applyRefused (log lines).<br><sub>Returns: `table`</sub> | 2026.12.001 |

### `FafLibrary_` functions

| Function | What it does | Since |
|---|---|---|
| [`FafLibrary_Api`](lua/FafLibrary.md#faflibrary_api) | Reads FAF's API (/data/... or /me); FafLibrary_Job(id).data has it.<br><sub>Arguments: `path: string`, `query: table` (optional) · Returns: `id: number`</sub> | 2026.11.016 |
| [`FafLibrary_BugReportInfo`](lua/FafLibrary.md#faflibrary_bugreportinfo) | What a bug report attaches: {files, sends, crash, offer}.<br><sub>Returns: `info: table`</sub> | next release |
| [`FafLibrary_DeleteReview`](lua/FafLibrary.md#faflibrary_deletereview) | Takes the player's review off FAF.<br><sub>Arguments: `options: table` · Returns: `id: number`, `why: string`</sub> | 2026.11.016 |
| [`FafLibrary_DownloadReplay`](lua/FafLibrary.md#faflibrary_downloadreplay) | Downloads that game's replay; FafLibrary_Job(id) follows it.<br><sub>Arguments: `gameId: string`, `name: string` · Returns: `id: number`</sub> | 2026.11.016 |
| [`FafLibrary_Downloads`](lua/FafLibrary.md#faflibrary_downloads) | The map, mod and replay downloads under way: {kind, name, received, total, waiting, retryIn}.<br><sub>Returns: `table`</sub> | 2026.12.001 |
| [`FafLibrary_Events`](lua/FafLibrary.md#faflibrary_events) | FAF's community events catalogue, as the job's data.<br><sub>Returns: `id: number`</sub> | 2026.11.016 |
| [`FafLibrary_GenerateMap`](lua/FafLibrary.md#faflibrary_generatemap) | Makes a generated map (FAF's map generator) in the maps folder; FafLibrary_Job(id) follows it.<br><sub>Arguments: `options: table` · Returns: `id: number`, `why: string`</sub> | 2026.12.004 |
| [`FafLibrary_HasFetchedMod`](lua/FafLibrary.md#faflibrary_hasfetchedmod) | Whether an earlier replay left that mod in the app's cache.<br><sub>Arguments: `uid: string` · Returns: `boolean`</sub> | 2026.12.005 |
| [`FafLibrary_InstallMap`](lua/FafLibrary.md#faflibrary_installmap) | Downloads a map from FAF's vault into the maps folder, mounted at once; without a url, the map in the folder `name`.<br><sub>Arguments: `options: table` · Returns: `id: number`</sub> | 2026.11.016 |
| [`FafLibrary_InstallMod`](lua/FafLibrary.md#faflibrary_installmod) | Downloads a mod from FAF's vault and makes it usable at once.<br><sub>Arguments: `options: table` · Returns: `id: number`</sub> | 2026.11.016 |
| [`FafLibrary_Job`](lua/FafLibrary.md#faflibrary_job) | A search's or download's state, and its answer once done (then forgotten).<br><sub>Arguments: `id: number` · Returns: `table`</sub> | 2026.11.016 |
| [`FafLibrary_LocalReplays`](lua/FafLibrary.md#faflibrary_localreplays) | The replays on this computer: {path, file, source, size, time}.<br><sub>Returns: `table`</sub> | 2026.11.016 |
| [`FafLibrary_LocalTime`](lua/FafLibrary.md#faflibrary_localtime) | Seconds since 1970 or an ISO time, as this computer's local time.<br><sub>Arguments: `when: number \| string` · Returns: `string`</sub> | 2026.11.016 |
| [`FafLibrary_MapPreview`](lua/FafLibrary.md#faflibrary_mappreview) | A map's small preview from the content server, as Thumbnail.<br><sub>Arguments: `folder: string` · Returns: `path: string`, `id: number`</sub> | 2026.11.016 |
| [`FafLibrary_ModsFolder`](lua/FafLibrary.md#faflibrary_modsfolder) | The vault's mods folder on disk.<br><sub>Returns: `string`</sub> | 2026.11.016 |
| [`FafLibrary_MountThumbnails`](lua/FafLibrary.md#faflibrary_mountthumbnails) | Makes the pictures downloaded since the last call readable.<br><sub>Returns: `boolean`</sub> | 2026.11.016 |
| [`FafLibrary_News`](lua/FafLibrary.md#faflibrary_news) | FAF's news posts or categories; FafLibrary_Job(id).data.<br><sub>Arguments: `options: table` · Returns: `id: number`</sub> | 2026.11.016 |
| [`FafLibrary_PrepareReplay`](lua/FafLibrary.md#faflibrary_preparereplay) | A file LaunchReplaySession plays (a FAF replay decoded).<br><sub>Arguments: `path: string` · Returns: `ok: boolean`, `result: string`</sub> | 2026.11.016 |
| [`FafLibrary_Releases`](lua/FafLibrary.md#faflibrary_releases) | This engine's releases on GitHub, newest first, as the job's data.<br><sub>Returns: `id: number`</sub> | 2026.11.016 |
| [`FafLibrary_RemoveMap`](lua/FafLibrary.md#faflibrary_removemap) | Takes a vault map out of the game and off the disk.<br><sub>Arguments: `folder: string` · Returns: `ok: boolean`, `why: string`</sub> | 2026.11.016 |
| [`FafLibrary_RemoveMod`](lua/FafLibrary.md#faflibrary_removemod) | Takes a mod out of the game and off the disk.<br><sub>Arguments: `folder: string` · Returns: `ok: boolean`, `why: string`</sub> | 2026.11.016 |
| [`FafLibrary_ReplayInfo`](lua/FafLibrary.md#faflibrary_replayinfo) | What a replay's head says (title, map, players, mods...).<br><sub>Arguments: `path: string` · Returns: `info: table`, `why: string`</sub> | 2026.11.016 |
| [`FafLibrary_ReplayLength`](lua/FafLibrary.md#faflibrary_replaylength) | The game's length in a replay, in game seconds.<br><sub>Arguments: `path: string` · Returns: `seconds: number`, `why: string`</sub> | 2026.11.016 |
| [`FafLibrary_Report`](lua/FafLibrary.md#faflibrary_report) | Sends the player's report of another player to FAF's moderators.<br><sub>Arguments: `options: table` · Returns: `id: number`, `why: string`</sub> | 2026.11.016 |
| [`FafLibrary_SaveReview`](lua/FafLibrary.md#faflibrary_savereview) | Writes the player's review of a map, mod or game to FAF.<br><sub>Arguments: `options: table` · Returns: `id: number`, `why: string`</sub> | 2026.11.016 |
| [`FafLibrary_SearchMods`](lua/FafLibrary.md#faflibrary_searchmods) | Searches FAF's mod vault; FafLibrary_Job(id) has the answer.<br><sub>Arguments: `query: table` · Returns: `id: number`</sub> | 2026.11.016 |
| [`FafLibrary_SearchReplays`](lua/FafLibrary.md#faflibrary_searchreplays) | Searches FAF's replay vault; FafLibrary_Job(id) has the answer.<br><sub>Arguments: `query: table` · Returns: `id: number`</sub> | 2026.11.016 |
| [`FafLibrary_SendBugReport`](lua/FafLibrary.md#faflibrary_sendbugreport) | Sends a bug report with the logs and the last crashes to this engine's developers.<br><sub>Arguments: `report: table` · Returns: `id: number`, `why: string`</sub> | next release |
| [`FafLibrary_ShowBugReports`](lua/FafLibrary.md#faflibrary_showbugreports) | Opens the folder of the bug reports that weren't sent.<br><sub>Returns: `opened: boolean`</sub> | next release |
| [`FafLibrary_StopJob`](lua/FafLibrary.md#faflibrary_stopjob) | Ends a download or a generated map's making that nobody wants any more.<br><sub>Arguments: `id: number`</sub> | 2026.12.005 |
| [`FafLibrary_TakeSharedMods`](lua/FafLibrary.md#faflibrary_takesharedmods) | The UI mods the app took from a computer into the mods folder; their list, nil without any.<br><sub>Returns: `table`</sub> | 2026.12.005 |
| [`FafLibrary_Thumbnail`](lua/FafLibrary.md#faflibrary_thumbnail) | A picture of FAF's content server: its game path, or a download.<br><sub>Arguments: `url: string` · Returns: `path: string`, `id: number`</sub> | 2026.11.016 |
| [`FafLibrary_Upload`](lua/FafLibrary.md#faflibrary_upload) | Uploads a vault map or mod folder to FAF.<br><sub>Arguments: `options: table` · Returns: `id: number`, `why: string`</sub> | 2026.11.016 |
| [`FafLibrary_UseFetchedMods`](lua/FafLibrary.md#faflibrary_usefetchedmods) | The mods in the app's cache that the replay just launched needs, until it ends.<br><sub>Arguments: `uids: table`</sub> | 2026.12.005 |
| [`FafLibrary_UtcDate`](lua/FafLibrary.md#faflibrary_utcdate) | The UTC date that many days back, as 2026-10-28T00:00:00Z.<br><sub>Arguments: `daysAgo: number` · Returns: `string`</sub> | 2026.11.016 |
| [`FafLibrary_UtcNow`](lua/FafLibrary.md#faflibrary_utcnow) | Seconds since 1970, UTC.<br><sub>Returns: `number`</sub> | 2026.11.016 |

### `FafOnline_` functions

| Function | What it does | Since |
|---|---|---|
| [`FafOnline_Avatar`](lua/FafOnline.md#fafonline_avatar) | The address of the picture FAF gave a player and its tip; nothing without.<br><sub>Arguments: `login: string` · Returns: `url: string`, `tip: string`</sub> | 2026.12.005 |
| [`FafOnline_CancelServerRequest`](lua/FafOnline.md#fafonline_cancelserverrequest) | Cancels the player's request for a game on our servers.<br><sub>Returns: `ok: boolean`, `why: string`</sub> | 2026.11.016 |
| [`FafOnline_CancelSignIn`](lua/FafOnline.md#fafonline_cancelsignin) | Stops waiting for the browser's approval. | 2026.11.016 |
| [`FafOnline_Contacts`](lua/FafOnline.md#fafonline_contacts) | Friends and foes: online ones with login, country, clan and rating, others by id.<br><sub>Returns: `table`</sub> | 2026.11.016 |
| [`FafOnline_DesktopNotice`](lua/FafOnline.md#fafonline_desktopnotice) | Show a launcher notification while another application has focus.<br><sub>Arguments: `title: string`, `text: string`</sub> | 2026.12.004 |
| [`FafOnline_FeaturedModFiles`](lua/FafOnline.md#fafonline_featuredmodfiles) | Whether the game can play on that featured mod (with a restart).<br><sub>Arguments: `mod: string` · Returns: `ok: boolean`, `why: string`</sub> | 2026.11.016 |
| [`FafOnline_ForgetServerRequest`](lua/FafOnline.md#fafonline_forgetserverrequest) | Drops a finished request once shown. | 2026.11.016 |
| [`FafOnline_GameListReady`](lua/FafOnline.md#fafonline_gamelistready) | Whether FAF's lobby has supplied the first game list, even an empty one.<br><sub>Returns: `boolean`</sub> | 2026.12.005 |
| [`FafOnline_Games`](lua/FafOnline.md#fafonline_games) | Open and running games. With open and a revision, returns changed open games or nil and the current revision.<br><sub>Returns: `table`</sub> | 2026.11.016 |
| [`FafOnline_Host`](lua/FafOnline.md#fafonline_host) | Hosts a P2P game on FAF.<br><sub>Arguments: `options: table` · Returns: `ok: boolean`, `why: string`</sub> | 2026.11.016 |
| [`FafOnline_HostedGame`](lua/FafOnline.md#fafonline_hostedgame) | The game this player hosts (running, status, listed, joining), or nil.<br><sub>Returns: `table`</sub> | 2026.12.004 |
| [`FafOnline_HostServerGame`](lua/FafOnline.md#fafonline_hostservergame) | Hosts a game on a server this game starts, listed on the master server.<br><sub>Arguments: `options: table` · Returns: `ok: boolean`, `why: string`</sub> | 2026.12.004 |
| [`FafOnline_Join`](lua/FafOnline.md#fafonline_join) | Asks FAF to join that game; the match starts in this game.<br><sub>Arguments: `uid: string`, `password: string` (optional) · Returns: `ok: boolean`, `why: string`</sub> | 2026.11.016 |
| [`FafOnline_JoinServer`](lua/FafOnline.md#fafonline_joinserver) | Joins a game on our servers or a player's, or says why not.<br><sub>Arguments: `key: string`, `code: string` (optional) · Returns: `ok: boolean`, `why: string`</sub> | 2026.11.016 |
| [`FafOnline_LiveReplay`](lua/FafOnline.md#fafonline_livereplay) | Check, start, poll or cancel a live replay.<br><sub>Arguments: `uid: string` (optional), `checkOnly: boolean` (optional) · Returns: `ok: boolean`, `why: string`</sub> | 2026.12.005 |
| [`FafOnline_MatchProblem`](lua/FafOnline.md#fafonline_matchproblem) | The match's lobby couldn't start the game: logged, and the launcher shows it.<br><sub>Arguments: `text: string`</sub> | 2026.12.004 |
| [`FafOnline_OpenSignInPage`](lua/FafOnline.md#fafonline_opensigninpage) | Hands FAF's sign-in page to the browser (again). | 2026.11.016 |
| [`FafOnline_Party`](lua/FafOnline.md#fafonline_party) | This player's matchmaker party: owner, members, invites.<br><sub>Returns: `table`</sub> | 2026.11.016 |
| [`FafOnline_PartyAccept`](lua/FafOnline.md#fafonline_partyaccept) | Joins the party of the player who invited this one.<br><sub>Arguments: `id: string` · Returns: `ok: boolean`, `why: string`</sub> | 2026.11.016 |
| [`FafOnline_PartyDecline`](lua/FafOnline.md#fafonline_partydecline) | Forgets a party invite.<br><sub>Arguments: `id: string` · Returns: `ok: boolean`, `why: string`</sub> | 2026.11.016 |
| [`FafOnline_PartyInvite`](lua/FafOnline.md#fafonline_partyinvite) | Invites a player into this player's matchmaker party.<br><sub>Arguments: `id: string` · Returns: `ok: boolean`, `why: string`</sub> | 2026.11.016 |
| [`FafOnline_PartyKick`](lua/FafOnline.md#fafonline_partykick) | The party's owner removes a member.<br><sub>Arguments: `id: string` · Returns: `ok: boolean`, `why: string`</sub> | 2026.11.016 |
| [`FafOnline_PartyLeave`](lua/FafOnline.md#fafonline_partyleave) | Leaves the matchmaker party.<br><sub>Returns: `ok: boolean`, `why: string`</sub> | 2026.11.016 |
| [`FafOnline_Player`](lua/FafOnline.md#fafonline_player) | What FAF's lobby said about a player: id, country, clan, avatar, ratings; or nil.<br><sub>Arguments: `login: string` · Returns: `table`</sub> | 2026.11.016 |
| [`FafOnline_Players`](lua/FafOnline.md#fafonline_players) | The players online in FAF's lobby whose login holds the text.<br><sub>Arguments: `text: string`, `limit: number` (optional) · Returns: `list: table`, `total: number`</sub> | 2026.11.016 |
| [`FafOnline_PlayReplayOn`](lua/FafOnline.md#fafonline_playreplayon) | Starts the game again on a replay's own game files (FafGameFiles_Prepare's init file), playing the replay; quit this one after.<br><sub>Arguments: `init: string`, `replay: string` · Returns: `ok: boolean`, `why: string`</sub> | 2026.11.016 |
| [`FafOnline_Queues`](lua/FafOnline.md#fafonline_queues) | FAF's matchmaker queues and this player's search.<br><sub>Returns: `table`</sub> | 2026.11.016 |
| [`FafOnline_ReplayFilesDone`](lua/FafOnline.md#fafonline_replayfilesdone) | On a replay's own game files: the replay is over (or there is none), so the game goes back.<br><sub>Returns: `boolean`</sub> | 2026.11.016 |
| [`FafOnline_RequestServerGame`](lua/FafOnline.md#fafonline_requestservergame) | Asks our control service for a game the player hosts.<br><sub>Arguments: `options: table` · Returns: `ok: boolean`, `why: string`</sub> | 2026.11.016 |
| [`FafOnline_RestartGame`](lua/FafOnline.md#fafonline_restartgame) | Starts the game again on the files it was started on (options that take effect at a start), or with check only says whether it could; quit this one after.<br><sub>Arguments: `check: boolean` (optional) · Returns: `ok: boolean`, `why: string`</sub> | 2026.12.005 |
| [`FafOnline_RestartOn`](lua/FafOnline.md#fafonline_restarton) | Starts the game again on that featured mod's files, with the action for the new start; quit this one after.<br><sub>Arguments: `mod: string`, `action: table` · Returns: `ok: boolean`, `why: string`</sub> | 2026.11.016 |
| [`FafOnline_RetryLobby`](lua/FafOnline.md#fafonline_retrylobby) | Connects to FAF's lobby again now, when the connection failed.<br><sub>Returns: `boolean`</sub> | 2026.11.016 |
| [`FafOnline_ReturnFromReplayFiles`](lua/FafOnline.md#fafonline_returnfromreplayfiles) | On a replay's own game files: starts the game again on the files it was first started on; quit this one after.<br><sub>Returns: `ok: boolean`, `why: string`</sub> | 2026.11.016 |
| [`FafOnline_ReturnInit`](lua/FafOnline.md#fafonline_returninit) | On a replay's own game files, the init file the game goes back to; else nil.<br><sub>Returns: `string`</sub> | 2026.11.016 |
| [`FafOnline_Search`](lua/FafOnline.md#fafonline_search) | Starts or stops searching in a matchmaker queue.<br><sub>Arguments: `queue: string`, `on: boolean` · Returns: `ok: boolean`, `why: string`</sub> | 2026.11.016 |
| [`FafOnline_Server`](lua/FafOnline.md#fafonline_server) | The FAF server played on (name, title) and the servers there are, each with the account its kept sign-in is for.<br><sub>Returns: `table`</sub> | 2026.11.016 |
| [`FafOnline_ServerGames`](lua/FafOnline.md#fafonline_servergames) | The games on our servers, from the control services in control-services.txt.<br><sub>Returns: `table`</sub> | 2026.11.016 |
| [`FafOnline_ServerRequest`](lua/FafOnline.md#fafonline_serverrequest) | The player's request for a game on our servers, or nil.<br><sub>Returns: `table`</sub> | 2026.11.016 |
| [`FafOnline_SetFactions`](lua/FafOnline.md#fafonline_setfactions) | The factions the matchmaker may give this player.<br><sub>Arguments: `list: table` · Returns: `ok: boolean`, `why: string`</sub> | 2026.11.016 |
| [`FafOnline_SetFoe`](lua/FafOnline.md#fafonline_setfoe) | Adds that FAF player to the foes, or removes them.<br><sub>Arguments: `id: string`, `on: boolean` · Returns: `ok: boolean`, `why: string`</sub> | 2026.11.016 |
| [`FafOnline_SetFriend`](lua/FafOnline.md#fafonline_setfriend) | Adds that FAF player to the friends, or removes them.<br><sub>Arguments: `id: string`, `on: boolean` · Returns: `ok: boolean`, `why: string`</sub> | 2026.11.016 |
| [`FafOnline_SetServer`](lua/FafOnline.md#fafonline_setserver) | Plays on FAF's main or test server from now on.<br><sub>Arguments: `name: string` · Returns: `ok: boolean`, `why: string`</sub> | 2026.11.016 |
| [`FafOnline_SignIn`](lua/FafOnline.md#fafonline_signin) | Starts FAF's sign-in by device code. | 2026.11.016 |
| [`FafOnline_SignOut`](lua/FafOnline.md#fafonline_signout) | Forgets the kept sign-in and leaves FAF's lobby; with forgetBrowser also opens FAF's sign-out page in the browser. Returns ok, why.<br><sub>Arguments: `forgetBrowser: boolean` (optional) · Returns: `ok: boolean`, `why: string`</sub> | 2026.11.016 |
| [`FafOnline_Social`](lua/FafOnline.md#fafonline_social) | The player's FAF friends and foes: {friends = {[id] = true}, foes = {...}}.<br><sub>Returns: `table`</sub> | 2026.11.016 |
| [`FafOnline_Status`](lua/FafOnline.md#fafonline_status) | The in-game launcher's FAF sign-in, lobby and match state. Absent on the original executable.<br><sub>Returns: `table`</sub> | 2026.11.016 |
| [`FafOnline_StopHostedGame`](lua/FafOnline.md#fafonline_stophostedgame) | Takes the hosted game off the list and ends its server. | 2026.12.004 |
| [`FafOnline_SwitchTo`](lua/FafOnline.md#fafonline_switchto) | Mounts that featured mod's game files in place of the current ones, with no new start; the menus' Lua has to be built anew after.<br><sub>Arguments: `mod: string` · Returns: `ok: boolean`, `why: string`</sub> | 2026.12.005 |
| [`FafOnline_TakeDiscordJoin`](lua/FafOnline.md#fafonline_takediscordjoin) | The FAF game (uid) a friend's Join click in Discord asked for, once.<br><sub>Returns: `string \| nil`</sub> | 2026.12.004 |
| [`FafOnline_TakeResume`](lua/FafOnline.md#fafonline_takeresume) | What to do after a restart on another featured mod (once), or nil.<br><sub>Returns: `table`</sub> | 2026.11.016 |

### `Griff_` functions

| Function | What it does | Since |
|---|---|---|
| [`Griff_Answer`](lua/Griff.md#griff_answer) | griff.lua's answer to the engine's question<br><sub>Arguments: `answer: number`</sub> | 2026.12.004 |
| [`Griff_Box`](lua/Griff.md#griff_box) | The selection's units on the screen, for Griff's handle, and the map's view; count 0: nothing is selected<br><sub>Arguments: `count: number`, `middleX: number`, `middleY: number`, `left: number`, `top: number`, `right: number`, `bottom: number`, `viewLeft: number`, `viewTop: number`, `viewRight: number`, `viewBottom: number`</sub> | 2026.12.004 |
| [`Griff_Draft`](lua/Griff.md#griff_draft) | Griff's draft opens with this building, or takes it for its next plans<br><sub>Arguments: `blueprintId: string`</sub> | 2026.12.004 |
| [`Griff_DraftEnd`](lua/Griff.md#griff_draftend) | Griff's empty draft ends, as an order mode is armed | 2026.12.004 |
| [`Griff_DraftPlans`](lua/Griff.md#griff_draftplans) | How many plans Griff's draft holds; -1 without a draft<br><sub>Returns: `number`</sub> | 2026.12.004 |
| [`Griff_DraftRefused`](lua/Griff.md#griff_draftrefused) | An order mode was refused while the draft has plans: a hint asks for its tick or cross first | 2026.12.004 |
| [`Griff_Ended`](lua/Griff.md#griff_ended) | Griff's game is over: what it set of FAF's goes back | 2026.12.004 |
| [`Griff_Escapes`](lua/Griff.md#griff_escapes) | Whether Griff's Esc, the cross, shows: the draft, an armed command mode or the selection to put away<br><sub>Returns: `boolean`</sub> | 2026.12.004 |
| [`Griff_Ghost`](lua/Griff.md#griff_ghost) | The mesh of a building of Griff's draft and its scale, for its ghost<br><sub>Arguments: `blueprintId: string` · Returns: `mesh: string`, `scale: number`</sub> | 2026.12.004 |
| [`Griff_Groups`](lua/Griff.md#griff_groups) | Each frame: Griff's groups kept, and with `places` their icons, four numbers each into it (x, y, count, all selected); answers how many, their side in the picture's pixels and the colour of one's own strategic icons<br><sub>Arguments: `places: table` (optional)</sub> | 2026.12.004 |
| [`Griff_GroupStored`](lua/Griff.md#griff_groupstored) | A group of Griff's control groups was stored, by Plus's append (or while FAF's option to steal from other control groups is On) or not: the ids of the units it held before and of those now<br><sub>Arguments: `group: number`, `appended: number`, `before: string`, `after: string`</sub> | 2026.12.004 |
| [`Griff_Hud`](lua/Griff.md#griff_hud) | How the touch layer has Griff's rail, undo button and draft's tick and cross: looks, undo, undoLeft<br><sub>Returns: `looks: number`, `undo: number`, `undoLeft: number`</sub> | 2026.12.004 |
| [`Griff_HudPlaces`](lua/Griff.md#griff_hudplaces) | Where griffhud.lua drew Box, Plus, the undo's button, the draft's tick and cross and the tick with Plus's +<br><sub>Arguments: `left: number`, `top: number`, `right: number`, `bottom: number`, `aside: number`, `...: number`</sub> | 2026.12.004 |
| [`Griff_Marked`](lua/Griff.md#griff_marked) | The waypoint a resting finger marked for deletion: x, y, z where FAF draws it, and whether FAF's cursor hovers it<br><sub>Returns: `x: number`, `y: number`, `z: number`, `hovered: boolean`</sub> | 2026.12.004 |
| [`Griff_Opened`](lua/Griff.md#griff_opened) | What the player opened of FAF's that shows, which Griff's pieces step aside from<br><sub>Arguments: `left: number`, `top: number`, `right: number`, `bottom: number`, `...: number`</sub> | 2026.12.004 |
| [`Griff_Ordered`](lua/Griff.md#griff_ordered) | FAF's UI gave an order: a watched gesture's is its record's, any other ends that<br><sub>Arguments: `commandType: string`, `attackMove: number`, `clear: number`, `unitIds: string`, `targetId: string`</sub> | 2026.12.004 |
| [`Griff_Plans`](lua/Griff.md#griff_plans) | Griff's draft for its ghosts: x, y, z and flags of each plan, line place and aim into places, their buildings' ids into ids; how many<br><sub>Arguments: `places: table`, `ids: table` · Returns: `number`</sub> | 2026.12.004 |
| [`Griff_Shown`](lua/Griff.md#griff_shown) | What Griff shows of the touch layer's and the game's (GriffShown.h): the piece's numbers into values; how many<br><sub>Arguments: `piece: number`, `values: table` · Returns: `number`</sub> | 2026.12.004 |
| [`Griff_Wanted`](lua/Griff.md#griff_wanted) | Whether the touch scheme Griff is on (Touch_SetScheme), so that it wants Griff_Box<br><sub>Returns: `boolean`</sub> | 2026.12.004 |
| [`Griff_Waypoint`](lua/Griff.md#griff_waypoint) | As FAF's command graph draws an order of so many units at this world place on the main map: its waypoint's half side and its order line's width, in world units<br><sub>Arguments: `x: number`, `y: number`, `z: number`, `units: number` · Returns: `halfSide: number`, `lineWidth: number`</sub> | 2026.12.004 |

### `ScfaLibrary_` functions

| Function | What it does | Since |
|---|---|---|
| [`ScfaLibrary_HasMap`](lua/ScfaLibrary.md#scfalibrary_hasmap) | Whether the game can see the map's files.<br><sub>Arguments: `folder: string` · Returns: `boolean`</sub> | 2026.12.005 |

### `ScfaLogs_` functions

| Function | What it does | Since |
|---|---|---|
| [`ScfaLogs_Share`](lua/ScfaLogs.md#scfalogs_share) | The game's logs to the system's share sheet (Android), for a bug report.<br><sub>Returns: `ok: boolean`, `why: string`</sub> | 2026.12.004 |

### `ScfaNet_` functions

| Function | What it does | Since |
|---|---|---|
| [`ScfaNet_Graph`](lua/ScfaNet.md#scfanet_graph) | The net graph's numbers now: net_Graph's level, and the lockstep driver's beats and waits or a server game's view buffer, lanes and prediction.<br><sub>Returns: `table`</sub> | 2026.12.005 |
| [`ScfaNet_Links`](lua/ScfaNet.md#scfanet_links) | How this game's players are linked: the session's mode, who runs the links, and each link's numbers.<br><sub>Returns: `table`</sub> | 2026.12.001 |
| [`ScfaNet_PeerStyle`](lua/ScfaNet.md#scfanet_peerstyle) | A lobby player's own name colour (rrggbb), or nil.<br><sub>Arguments: `id: string` · Returns: `string`</sub> | 2026.12.001 |
| [`ScfaNet_ReconnectPeer`](lua/ScfaNet.md#scfanet_reconnectpeer) | Request a reconnect for one native link using its text ID from ScfaNet_Links.<br><sub>Arguments: `id: string` · Returns: `boolean`</sub> | 2026.12.005 |

### `ScfaPhoneShare_` functions

| Function | What it does | Since |
|---|---|---|
| [`ScfaPhoneShare_ApkState`](lua/ScfaPhoneShare.md#scfaphoneshare_apkstate) | {state, path, name, source, error, received, total}.<br><sub>Returns: `table`</sub> | 2026.12.005 |
| [`ScfaPhoneShare_CancelApk`](lua/ScfaPhoneShare.md#scfaphoneshare_cancelapk) | Stops an active APK download, keeping the .part file for resume. | 2026.12.005 |
| [`ScfaPhoneShare_PrepareApk`](lua/ScfaPhoneShare.md#scfaphoneshare_prepareapk) | Finds a local/cached APK or downloads the latest release APK from GitHub.<br><sub>Returns: `boolean`</sub> | 2026.12.005 |
| [`ScfaPhoneShare_Qr`](lua/ScfaPhoneShare.md#scfaphoneshare_qr) | A QR code of the text: {size, rows}, each row a string of # (dark) and . (light); nil and why when it's too long.<br><sub>Arguments: `text: string` · Returns: `code: table`, `why: string`</sub> | 2026.12.004 |
| [`ScfaPhoneShare_Start`](lua/ScfaPhoneShare.md#scfaphoneshare_start) | Shares Forged Alliance's and FAF's game files with the Android app on this network (ScfaPhoneShare_State), and the mods in the mounted folders with their list; ScfaPhoneShare_Start('apk') shares only the ready APK. True and the mods it leaves out with why, or false and why not.<br><sub>Arguments: `uiMods: table \| string`, `folders: table` · Returns: `ok: boolean`, `result: table \| string`</sub> | 2026.12.004 |
| [`ScfaPhoneShare_State`](lua/ScfaPhoneShare.md#scfaphoneshare_state) | {running, apkOnly, stopped, port, pin, phone, sent, filesSent, total, files, hasApk, apkSize, apkSent, apkDownloaded, announcing, addresses}.<br><sub>Returns: `table`</sub> | 2026.12.004 |
| [`ScfaPhoneShare_Stop`](lua/ScfaPhoneShare.md#scfaphoneshare_stop) | Stops the share; a transfer under way ends. | 2026.12.004 |

### `ScfaProfile_` functions

| Function | What it does | Since |
|---|---|---|
| [`ScfaProfile_Answer`](lua/ScfaProfile.md#scfaprofile_answer) | What became of the last file dialog, once: {chosen=, why=, data=}; nil until then.<br><sub>Returns: `table`</sub> | 2026.12.005 |
| [`ScfaProfile_Export`](lua/ScfaProfile.md#scfaprofile_export) | Asks where to save a profile; ScfaProfile_Answer() says when it is.<br><sub>Arguments: `name: string`, `table: table` · Returns: `ok: boolean`, `why: string`</sub> | 2026.12.005 |
| [`ScfaProfile_Import`](lua/ScfaProfile.md#scfaprofile_import) | Asks for a saved profile; ScfaProfile_Answer() has it then.<br><sub>Returns: `ok: boolean`, `why: string`</sub> | 2026.12.005 |
| [`ScfaProfile_Platform`](lua/ScfaProfile.md#scfaprofile_platform) | 'windows', 'linux', 'macos' or 'android'.<br><sub>Returns: `string`</sub> | 2026.12.005 |

### `ScfaSave_` functions

| Function | What it does | Since |
|---|---|---|
| [`ScfaSave_Answer`](lua/ScfaSave.md#scfasave_answer) | This player's answer to the running save vote.<br><sub>Arguments: `yes: boolean`</sub> | 2026.12.004 |
| [`ScfaSave_Arm`](lua/ScfaSave.md#scfasave_arm) | The next game starts from this multiplayer save.<br><sub>Arguments: `path: string`, `replacements: table` (optional) · Returns: `ok: boolean`, `why: string`</sub> | 2026.12.004 |
| [`ScfaSave_Armed`](lua/ScfaSave.md#scfasave_armed) | The id of the save the next game starts from, or nil.<br><sub>Returns: `string`</sub> | 2026.12.004 |
| [`ScfaSave_Available`](lua/ScfaSave.md#scfasave_available) | Whether this multiplayer game can be saved by a vote.<br><sub>Returns: `ok: boolean`, `reason: string`</sub> | 2026.12.004 |
| [`ScfaSave_Disarm`](lua/ScfaSave.md#scfasave_disarm) | The next game starts fresh. | 2026.12.004 |
| [`ScfaSave_Fetch`](lua/ScfaSave.md#scfasave_fetch) | Gets a lobby player's copy of a multiplayer save.<br><sub>Arguments: `hostId: string`, `id: string` · Returns: `ok: boolean`, `why: string`</sub> | 2026.12.004 |
| [`ScfaSave_FetchState`](lua/ScfaSave.md#scfasave_fetchstate) | The save being fetched: phase, id, received, total, path, text.<br><sub>Returns: `table`</sub> | 2026.12.004 |
| [`ScfaSave_Find`](lua/ScfaSave.md#scfasave_find) | The path of a multiplayer save with that id, or nil.<br><sub>Arguments: `id: string` · Returns: `string`</sub> | 2026.12.004 |
| [`ScfaSave_Launch`](lua/ScfaSave.md#scfasave_launch) | A save's header with the scenario and each army's player options.<br><sub>Arguments: `path: string` · Returns: `info: table`, `why: string`</sub> | 2026.12.004 |
| [`ScfaSave_List`](lua/ScfaSave.md#scfasave_list) | The multiplayer saves in the save folder: path, id, map, time, beat, players, sameBuild.<br><sub>Returns: `table`</sub> | 2026.12.004 |
| [`ScfaSave_Request`](lua/ScfaSave.md#scfasave_request) | Asks every active player to agree to save the game (and rehost it).<br><sub>Arguments: `rehost: boolean` (optional) · Returns: `ok: boolean`, `reason: string`</sub> | 2026.12.004 |
| [`ScfaSave_State`](lua/ScfaSave.md#scfasave_state) | The save vote: phase, text, path, asker, askerIsLocal, secondsLeft, canAnswer, voters.<br><sub>Returns: `table`</sub> | 2026.12.004 |

### `ScfaSimProbe_` functions

| Function | What it does | Since |
|---|---|---|
| [`ScfaSimProbe_Parse`](lua/ScfaSimProbe.md#scfasimprobe_parse) | A probe curve's text as a table (build, cpu, cpus, time, seconds, gcBase, gcPerByte, steps), or nil.<br><sub>Arguments: `text: string` · Returns: `table`</sub> | 2026.12.005 |
| [`ScfaSimProbe_Start`](lua/ScfaSimProbe.md#scfasimprobe_start) | Measures this PC's sim speed in the background.<br><sub>Returns: `boolean`</sub> | 2026.12.005 |
| [`ScfaSimProbe_State`](lua/ScfaSimProbe.md#scfasimprobe_state) | The sim-speed probe: running, step, steps, elapsed, finished, outcome, curve, stale.<br><sub>Returns: `table`</sub> | 2026.12.005 |

### `ScfaSimSpeed_` functions

| Function | What it does | Since |
|---|---|---|
| [`ScfaSimSpeed_Busy`](lua/ScfaSimSpeed.md#scfasimspeed_busy) | A sim-speed prediction is being made; ask ScfaSimSpeed_Predict again when it is done.<br><sub>Returns: `boolean`</sub> | 2026.12.005 |
| [`ScfaSimSpeed_NoteGame`](lua/ScfaSimSpeed.md#scfasimspeed_notegame) | The game now starting (players, ai, mapSize, map, simMods), so its end refines this PC's curve.<br><sub>Arguments: `game: table`</sub> | 2026.12.005 |
| [`ScfaSimSpeed_Predict`](lua/ScfaSimSpeed.md#scfasimspeed_predict) | The sim speed the players' probe curves predict for a game (count, curves, players, ai, mapSize, requested, lag), from similar reference games; nil without them.<br><sub>Arguments: `game: table` · Returns: `table`</sub> | 2026.12.005 |

### `ScfaUi_` functions

| Function | What it does | Since |
|---|---|---|
| [`ScfaUi_Backdrop`](lua/ScfaUi.md#scfaui_backdrop) | The glass panels whose world is drawn blurred, each { left, top, right, bottom, cutTopLeft, cutTopRight, cutBottomRight, cutBottomLeft } in screen pixels, and the control of each, whose transitions the blur follows; returns whether the last frame drew a world behind the interface.<br><sub>Arguments: `areas: table` · Returns: `boolean`</sub> | 2026.12.005 |
| [`ScfaUi_Box`](lua/ScfaUi.md#scfaui_box) | A rounded box, as a texture path.<br><sub>Arguments: `widthPixels: number`, `heightPixels: number`, `radiusPixels: number`, `fill: string`, `border: string` (optional), `borderWidth: number` (optional) · Returns: `string`</sub> | 2026.12.001 |
| [`ScfaUi_BusyBox`](lua/ScfaUi.md#scfaui_busybox) | Where the box the engine shows while the window stalls hangs (under control; the screen's top middle when nil), its words and its look.<br><sub>Arguments: `control: Control \| nil`, `text: string`, `remastered: boolean`, `lightArgb: number`</sub> | 2026.12.005 |
| [`ScfaUi_Corner`](lua/ScfaUi.md#scfaui_corner) | One rounded corner (0 top left, clockwise), as a texture path.<br><sub>Arguments: `corner: number`, `radiusPixels: number`, `fill: string`, `border: string` (optional), `borderWidth: number` (optional) · Returns: `string`</sub> | 2026.12.001 |
| [`ScfaUi_Edges`](lua/ScfaUi.md#scfaui_edges) | For each shown control whose layout reads, seven entries in out (control, left, top, right, bottom, depth, alpha); changed when out held other values; gone counts destroyed controls and, with ownerKey, those whose field ownerKey is no longer owner.<br><sub>Arguments: `controls: table`, `out: table`, `ownerKey: string` (optional), `owner: any` (optional) · Returns: `changed: boolean`, `shown: number`, `gone: number`</sub> | 2026.12.005 |
| [`ScfaUi_FrameOnChange`](lua/ScfaUi.md#scfaui_frameonchange) | Calls control's OnFrame only when a control ScfaUi_Edges read changed or was shown or hidden, at least once in most + 1 frames, and in the next frame; 0 calls it every frame again.<br><sub>Arguments: `control: Control`, `most: number`</sub> | 2026.12.005 |
| [`ScfaUi_GraphBars`](lua/ScfaUi.md#scfaui_graphbars) | Whether ui_GraphBars is on: the net graph draws its bars as one GPU shape list per lane.<br><sub>Returns: `boolean`</sub> | 2026.12.005 |
| [`ScfaUi_Icon`](lua/ScfaUi.md#scfaui_icon) | An icon drawn from SVG elements, as a texture path.<br><sub>Arguments: `svgElements: string`, `sizePixels: number`, `color: string`, `strokeWidth: number` (optional), `viewBox: number` (optional) · Returns: `string`</sub> | 2026.12.001 |
| [`ScfaUi_LoadingInfo`](lua/ScfaUi.md#scfaui_loadinginfo) | The game that is loading: { replay, multiplayer, saved, player = this player's name, scenario = its scenario table, armies = { each army's setup, in order } }; nil when no game loads.<br><sub>Returns: `table`</sub> | 2026.12.005 |
| [`ScfaUi_NativeLayout`](lua/ScfaUi.md#scfaui_nativelayout) | Whether ui.lua solves the layout of its builds in the engine (ui_NativeLayout).<br><sub>Returns: `boolean`</sub> | 2026.12.005 |
| [`ScfaUi_QuietFrames`](lua/ScfaUi.md#scfaui_quietframes) | Whether ui_QuietFrames leaves out calls now; wake = true counts a change only Lua knows of, so every control that asked (ScfaUi_FrameOnChange) is called in the next frame.<br><sub>Arguments: `wake: boolean` (optional) · Returns: `boolean`</sub> | 2026.12.005 |
| [`ScfaUi_ShapesActive`](lua/ScfaUi.md#scfaui_shapesactive) | Whether Bitmap:SetShapes layers are drawn on this renderer; without it a bitmap draws its texture instead.<br><sub>Returns: `boolean`</sub> | 2026.12.005 |
| [`ScfaUi_ShapeScale`](lua/ScfaUi.md#scfaui_shapescale) | Screen pixels per design unit for every Bitmap:SetShapes layer (the interface's scale), set when given.<br><sub>Arguments: `scale: number` (optional) · Returns: `number`</sub> | 2026.12.005 |
| [`ScfaUi_SolveLayout`](lua/ScfaUi.md#scfaui_solvelayout) | The edges of a ui.lua build solved in one call: 19 rule numbers per node, the root's 6 and 4 inputs per node, 6 numbers per node into out.<br><sub>Arguments: `rules: table`, `inputs: table`, `scale: number`, `out: table` · Returns: `boolean`</sub> | 2026.12.005 |
| [`ScfaUi_Svg`](lua/ScfaUi.md#scfaui_svg) | SVG documents drawn at that size, each blurred and faded on its own and laid over each other, as a texture path.<br><sub>Arguments: `widthPixels: number`, `heightPixels: number`, `layers: table` · Returns: `string`</sub> | 2026.12.005 |

### `ScfaUpdate_` functions

| Function | What it does | Since |
|---|---|---|
| [`ScfaUpdate_Install`](lua/ScfaUpdate.md#scfaupdate_install) | Installs the staged release once the game ends; restart: start the game again after (quit this one).<br><sub>Arguments: `restart: boolean` · Returns: `ok: boolean`, `why: string`</sub> | 2026.12.001 |
| [`ScfaUpdate_LastResult`](lua/ScfaUpdate.md#scfaupdate_lastresult) | The last install by setup ({tag, ok, message}) once, or nil.<br><sub>Returns: `table`</sub> | 2026.12.001 |
| [`ScfaUpdate_Start`](lua/ScfaUpdate.md#scfaupdate_start) | Downloads and checks a GitHub release for install (ScfaUpdate_State).<br><sub>Arguments: `release: table` · Returns: `boolean`</sub> | 2026.12.001 |
| [`ScfaUpdate_State`](lua/ScfaUpdate.md#scfaupdate_state) | The update download: state, step, message, key (tag), received, total.<br><sub>Returns: `table`</sub> | 2026.12.001 |
| [`ScfaUpdate_System`](lua/ScfaUpdate.md#scfaupdate_system) | This build's package, its folder, canInstall and why not.<br><sub>Returns: `table`</sub> | 2026.12.001 |

### ScriptedDecal

| Function | What it does | Since |
|---|---|---|
| [`ScriptedDecal:SetOrientation`](lua/ScriptedDecal.md#scripteddecalsetorientation) | Set the heading in radians about +y; the decal stays centred on its position<br><sub>Arguments: `heading: number`</sub> | 2026.11.014 |

### `Touch_` functions

| Function | What it does | Since |
|---|---|---|
| [`Touch_ReadsRightButton`](lua/Touch.md#touch_readsrightbutton) | Whether a control's handler of a click reads the right button (event.Modifiers.Right), so that a finger's rest on the control is a right click also while its tip shows. False for what is no script function. Engine addition (issue #480).<br><sub>Arguments: `handler: function` · Returns: `boolean`</sub> | 2026.12.005 |
| [`Touch_Screen`](lua/Touch.md#touch_screen) | Whether the game takes a touch screen's fingers itself, as on a phone, so that the touch schemes (Touch_SetScheme) apply. Engine addition (issue #480).<br><sub>Returns: `boolean`</sub> | 2026.12.004 |
| [`Touch_SetFingers`](lua/Touch.md#touch_setfingers) | Whether this game's touch screen fingers act as in the menus (a tap clicks, a drag scrolls a list), as for a game shown behind the menus, or as in a game. Outside a game they act as in the menus. Engine addition (issue #480).<br><sub>Arguments: `menu: boolean`</sub> | 2026.12.004 |
| [`Touch_SetHud`](lua/Touch.md#touch_sethud) | The UI factor of the session's HUD, by which the touch scheme Griff sizes its handle. Engine addition (issue #480).<br><sub>Arguments: `factor: number`</sub> | 2026.12.004 |
| [`Touch_SetMenuBoxes`](lua/Touch.md#touch_setmenuboxes) | Screen-pixel boxes of open in-game dialogs and panels whose touch gestures use menu fingers (tap, slider drag, scroll/fling) instead of game fingers.<br><sub>Arguments: `left`, `top`, `right`, `bottom`, `...`</sub> | next release |
| [`Touch_SetScheme`](lua/Touch.md#touch_setscheme) | How a touch screen's fingers play from now on: 'griff' (the touch scheme Griff), 'griff_enhanced' (Griff with what is being tried out in it), 'mouse' (a finger as the mouse) or 'off' (SDL's mouse, as on a desktop). Griff's pieces in FAF's UI come with the next game's UI. Engine addition (issue #480).<br><sub>Arguments: `scheme: string`</sub> | 2026.12.004 |
| [`Touch_TipShown`](lua/Touch.md#touch_tipshown) | Whether a hover tip shows, FAF's tooltip or the launcher's tip: one that a finger held on the screen stays after the lift until the next finger comes, and the rest that read it clicks nothing, unless the right click of the tip's control does something of its own (rightClicks). Engine addition (issue #480).<br><sub>Arguments: `shown: boolean`, `rightClicks: boolean`</sub> | 2026.12.005 |

### UserUnit

| Function | What it does | Since |
|---|---|---|
| [`UserUnit:ClearSelectionBracketPositionOverride`](lua/UserUnit.md#userunitclearselectionbracketpositionoverride) | Clear selection bracket center position override | 2026.11.016 |
| [`UserUnit:SetSelectionBracketPositionOverride`](lua/UserUnit.md#userunitsetselectionbracketpositionoverride) | Override selection bracket center position<br><sub>Arguments: `position: Vector`</sub> | 2026.11.016 |
