<!-- Made by tools/docs/lua_api.py from the source and data/lua-api.json: run its `render`, don't edit. -->

# Lua functions: interface

Interface: the player's side: the screen, the launcher, the lobby, replays. UI mods call these. 696 functions, 221 of them added by this engine ([only those](lua-added.md)). The text beside a function is the engine's own help line, the one the console command `LUADOC` prints, without the call it starts with. The small line under it has the arguments and what the function returns, with types where they are known: for the game's functions from FAF's annotated engine Lua, for the others from the help line's call or the notes kept for them. A method is called on its object (`unit:GetArmy()`), which is not listed as an argument. The name of a function this engine added or changed leads to its own section: its call with types, each argument and return value, and an example where one is written.

## Global functions

| Function | Help | Added |
|---|---|---|
| `AddBlinkyBox` | Arguments: `entityId: EntityId`, `onTime: number`, `offTime: number`, `totalTime: number` |  |
| `AddCommandFeedbackBlip` | Arguments: `meshInfo: MeshInfo`, `duration: number` |  |
| `AddConsoleOutputReciever` | Arguments: `func: fun(text: string): any` |  |
| `AddInputCapture` | Set a control as the current capture<br><sub>Arguments: `control: Control`</sub> |  |
| `AddSelectUnits` | Add these units to the currently Selected lists<br><sub>Arguments: `selection: UserUnit[]`</sub> |  |
| `AddToSessionExtraSelectList` | Add unit to the session extra select list<br><sub>Arguments: `unit: UserUnit`</sub> |  |
| `AnyInputCapture` | Returns true if there is anything currently on the capture stack<br><sub>Returns: `boolean`</sub> |  |
| `AudioSetLanguage` | Arguments: `language: Language` |  |
| `ClearBuildTemplates` | Clear and disable the build templates. |  |
| `ClearCurrentFactoryForQueueDisplay` | Takes no arguments |  |
| `ClearFrame` | Destroy all controls in frame, nil head will clear all frames<br><sub>Arguments: `head: number \| nil`</sub> |  |
| `ClearSessionExtraSelectList` | Clear the session extra select list |  |
| `ConExecute` | Perform a console command<br><sub>Arguments: `command: string`</sub> |  |
| `ConExecuteSave` | Perform a console command, saved to stack<br><sub>Arguments: `command: string`</sub> |  |
| `ConTextMatches` | Strings ContextMatches(string)<br><sub>Arguments: `text: string` · Returns: `string[]`</sub> |  |
| `CopyCurrentReplay` | Copy the current replay to another file<br><sub>Arguments: `profile: string`, `newFilename: FileName`</sub> |  |
| `CopyToClipboard` | Bool<br><sub>Arguments: `s: string` · Returns: `boolean`</sub> |  |
| `CreateUnitAtMouse` | CreateUnitAtMouse<br><sub>Arguments: `blueprintId: string`, `ownerArmyIndex: number`, `offsetMouseWorldPosX: number`, `offsetMouseWorldPosZ: number`, `rotation: number` · Returns: `UserUnit`</sub> |  |
| `CurrentTime` | Get the current time in seconds, counting from 0 at application start. This is wall-clock time and is unaffected by gameplay.<br><sub>Returns: `number`</sub> |  |
| `DebugFacilitiesEnabled` | Returns true if debug facilities are enabled.<br><sub>Returns: `boolean`</sub> |  |
| `DecreaseBuildCountInQueue` | Arguments: `queueIndex: number`, `count: number` |  |
| `DeleteCommand` | Arguments: `commandId: number` |  |
| `DisableWorldSounds` | DisableWorldSounds |  |
| `EjectSessionClient` | Eject another client from your session<br><sub>Arguments: `clientIndex: number`</sub> |  |
| `EnableWorldSounds` | EnableWorldSounds |  |
| `EngineStartFrontEndUI` | Kill current UI and start main menu from top |  |
| `EngineStartSplashScreens` | Kill current UI and start splash screens |  |
| `EntityCategoryContains` | See if a unit category contains this unit<br><sub>Arguments: `category: EntityCategory`, `unit: Unit` · Returns: `boolean`</sub> |  |
| `EntityCategoryFilterDown` | Filter a list of units to only those found in the category<br><sub>Arguments: `category: EntityCategory`, `units: Unit[]` · Returns: `Unit[]`</sub> |  |
| `EntityCategoryFilterOut` | Filter a list of units to exclude those found in the category<br><sub>Arguments: `category: EntityCategory`, `units: UserUnit[]` · Returns: `UserUnit[]`</sub> |  |
| `ExecLuaInSim` | Execute some lua code in the sim<br><sub>Arguments: `func: string`, `arg: any`</sub> |  |
| `ExitApplication` | ExitApplication - request that the application shut down |  |
| `ExitGame` | Quits the sim, but not the app |  |
| `FlushEvents` | Flush mouse/keyboard events |  |
| `FormatTime` | Format a string displaying the time specified in seconds<br><sub>Arguments: `seconds: number` · Returns: `string`</sub> |  |
| `GameTick` | Get the current game time in ticks. The game time is the simulation time, that stops when the game is paused.<br><sub>Returns: `number`</sub> |  |
| `GameTime` | Get the current game time in seconds. The game time is the simulation time, that stops when the game is paused.<br><sub>Returns: `number`</sub> |  |
| `GenerateBuildTemplateFromSelection` | Generate and enable build templates from the current selection. |  |
| `GetActiveBuildTemplate` | Get active build template back to lua.<br><sub>Returns: `UIBuildTemplate`</sub> |  |
| `GetAntiAliasingOptions` | Returns: `number[]` |  |
| `GetArmiesTable` | Returns: `ArmiesTable` |  |
| `GetArmyAvatars` | Return a table of avatar units for the army<br><sub>Returns: `UserUnit[]`</sub> |  |
| `GetArmyScore` | Arguments: `armyIndex: number` · Returns: `number` |  |
| `GetAssistingUnitsList` | Get a list of units assisting me<br><sub>Arguments: `units: UserUnit[]` · Returns: `UserUnit[]`</sub> |  |
| `GetAttachedUnitsList` | Get a list of units blueprint attached to transports<br><sub>Arguments: `units: UserUnit[]` · Returns: `UserUnit[]`</sub> |  |
| `GetBlueprint` | Arguments: `object: Object` · Returns: `Blueprint` |  |
| `GetCamera` | Arguments: `name: string` · Returns: `Camera` |  |
| `GetCommandLineArg` | Arguments: `option: string`, `maxArgs: number` · Returns: `(string \| number \| integer)[] \| false` |  |
| `GetCurrentUIState` | Returns 'splash', 'frontend' or 'game' depending on the current state of the ui<br><sub>Returns: `'splash' \| 'frontend' \| 'game' \| 'none'`</sub> |  |
| `GetCursor` | Returns: `UICursor` |  |
| `GetDepositsAroundPoint` | (X, Z, Radius, Type)<br><sub>Arguments: `x: number`, `z: number`, `radius: number`, `type: PatchedDepositType` · Returns: `PatchedDepositResult[]`</sub> |  |
| [`GetDisplayScale`](lua/globals-interface.md#getdisplayscale) | The system's scale of the display the game window is on: 1.0 at 100 %, 1.5 at 150 %. Absent on the original executable.<br><sub>Returns: `number`</sub> | 2026.11.014 |
| `GetEconomyTotals` | Returns: `EconomyTotals` |  |
| [`GetEngineInfo`](lua/globals-interface.md#getengineinfo) | The engine running the UI: Name 'faf-re', Version (release or nightly tag), Commit, TestedGameVersions (the FAF game versions its replay checks play), OldestGameVersion and LatestGameVersion (the FAF game versions whose engine patches it carries), FafClientStart (FAF's client started this game or replay). Absent on the original executable.<br><sub>Returns: `table`</sub> | 2026.11.014 |
| [`GetEnvironment`](lua/globals-interface.md#getenvironment) | The hour, daylight, weather, fog and exposure being drawn now, whether the map has an environment file, and what the map and the scripts ask (asked).<br><sub>Returns: `environment: table`</sub> | 2026.12.005 |
| `GetFireState` | Get the right fire state for the units passed in<br><sub>Arguments: `units: UserUnit[]` · Returns: `FireState`</sub> |  |
| `GetFocusArmy` | Returns: `integer` |  |
| `GetFrame` | Return the root UI frame for a given head<br><sub>Arguments: `head: 0 \| 1` · Returns: `Frame \| nil`</sub> |  |
| `GetFrontEndData` | Arguments: `key: string` · Returns: `any` |  |
| `GetGameSpeed` | Return the current game speed<br><sub>Returns: `number`</sub> |  |
| `GetGameTime` | Returns a formatted string displaying the time the game has been played<br><sub>Returns: `string`</sub> |  |
| `GetGameTimeSeconds` | Returns game time in seconds<br><sub>Returns: `number`</sub> |  |
| `GetHighlightCommand` | Return table of command or nil<br><sub>Returns: `UIHighlightedCommand?`</sub> |  |
| `GetIdleEngineers` | Return a table of idle engineer units for the army<br><sub>Returns: `UserUnit[]`</sub> |  |
| `GetIdleFactories` | Return a table of idle factory units for the army<br><sub>Returns: `UserUnit[]`</sub> |  |
| `GetInputCapture` | Returns the current capture control, or nil if none<br><sub>Returns: `Control \| nil`</sub> |  |
| `GetIsAutoMode` | See if anyone in the list is auto building<br><sub>Arguments: `units: UserUnit[]` · Returns: `boolean`</sub> |  |
| `GetIsAutoSurfaceMode` | See if anyone in the list is auto surfacing<br><sub>Arguments: `units: UserUnit[]` · Returns: `boolean`</sub> |  |
| `GetIsPaused` | Is anyone ins this list builder paused?<br><sub>Arguments: `units: UserUnit[]` · Returns: `boolean`</sub> |  |
| `GetIsSubmerged` | Determine if units are submerged (-1), not submerged(1) or unable to tell (0)<br><sub>Arguments: `units: UserUnit[]` · Returns: `SubmergeStatus`</sub> |  |
| `GetMouseScreenPos` | Returns: `Vector2` |  |
| `GetMouseWorldPos` | Returns: `Vector` |  |
| `GetMovieVolume` | Returns: `number` |  |
| `GetNumRootFrames` | Returns the current number of root frames (typically one per head<br><sub>Returns: `number`</sub> |  |
| `GetOptions` | Arguments: `key: string` · Returns: `any` |  |
| `GetPreference` | Arguments: `string: string`, `default: any` (optional) · Returns: `any` |  |
| [`GetReclaimZoomThreshold`](lua/globals-interface.md#getreclaimzoomthreshold) | Camera zoom threshold below which props (trees, rocks, wrecks) can be picked for reclaim. Absent on the original executable.<br><sub>Returns: `number`</sub> | 2026.12.005 |
| [`GetRenderFeatures`](lua/globals-interface.md#getrenderfeatures) | The renderer features of the active graphics API, for the Options screen | 2026.12.001 |
| [`GetReplayKeyframeTicks`](lua/globals-interface.md#getreplaykeyframeticks) | The ticks with a keyframe to move back to, in order.<br><sub>Returns: `table`</sub> | 2026.11.014 |
| [`GetReplayMomentLines`](lua/globals-interface.md#getreplaymomentlines) | The replay's key moments found ahead of the viewer, as lines of text, from line `from` (1 if not given) on, empty when nothing prepares the replay ahead; and whether more can come (the hidden process still runs). Absent on the original executable.<br><sub>Arguments: `from: number` (optional) · Returns: `lines: table`, `more: boolean`</sub> | 2026.12.005 |
| [`GetReplayTotalTicks`](lua/globals-interface.md#getreplaytotalticks) | The replay's length in ticks; 0 when not known.<br><sub>Returns: `number`</sub> | 2026.11.014 |
| `GetResourceSharing` | Returns: `boolean` |  |
| `GetRolloverInfo` | Returns: `RolloverInfo` |  |
| `GetScriptBit` | Get the state for the script big<br><sub>Arguments: `unit: UserUnit`, `bit: number` · Returns: `boolean`</sub> |  |
| `GetSelectedUnits` | Return a table of the currently selected units<br><sub>Returns: `UserUnit[]`</sub> |  |
| `GetSessionClients` | Return a table of the various clients in the current session.<br><sub>Returns: `Client[]`</sub> |  |
| `GetSimRate` | Returns: `number` |  |
| `GetSimTicksPerSecond` | Returns: `number` |  |
| `GetSpecialFileInfo` | Get information on a profile based file, nil if unable to find<br><sub>Arguments: `profileName: string`, `basename: string`, `type: string` · Returns: `table`</sub> |  |
| `GetSpecialFilePath` | Given the base name of a special file, retuns the complete path<br><sub>Arguments: `profilename: string`, `filename: string`, `type: string` · Returns: `string`</sub> |  |
| `GetSpecialFiles` | Returns a table of strings which are the names of files in special locations (currently SaveFile, Replay)<br><sub>Arguments: `type: string` · Returns: `{ extension: string, directory: string, files: table<string, string[]> }`</sub> |  |
| `GetSpecialFolder` | Arguments: `type: string` · Returns: `string` |  |
| `GetSystemTime` | Returns a formatted string displaying the System time<br><sub>Returns: `string`</sub> |  |
| `GetSystemTimeSeconds` | Returns System time in seconds<br><sub>Returns: `number`</sub> |  |
| `GetTextureDimensions` | Arguments: `filename: FileName`, `border: number` (optional) · Returns: `width: number`, `height: number` |  |
| `GetTimeForProfile` | (OriginTime) |  |
| `GetUIControlsAlpha` | Get the alpha multiplier for 2d UI controls<br><sub>Returns: `number`</sub> |  |
| `GetUnitById` | Arguments: `id: EntityId` · Returns: `UserUnit \| Unit` |  |
| `GetUnitCommandData` | Given a set of units, gets the union of orders and unit categories (for determining builds)<br><sub>Arguments: `unitSet: UserUnit[]` · Returns: `orders: string[]`, `availableToggles: CommandCap[]`, `buildableCategories: EntityCategory`</sub> |  |
| `GetUnitCommandFromCommandCap` | Given a RULEUCC type command, return the equivalent UNITCOMMAND command<br><sub>Arguments: `rule: EngineCommandCap` · Returns: `string \| "None"`</sub> |  |
| `GetValidAttackingUnits` | Return a table of the currently selected units<br><sub>Returns: `UserUnit[]`</sub> |  |
| `GetVolume` | Arguments: `category: string` · Returns: `number` |  |
| `GpgNetActive` | Returns: `boolean` |  |
| `GpgNetSend` | Arguments: `command: string`, `...: number \| string` |  |
| `HasCommandLineArg` | Arguments: `option` · Returns: `boolean` |  |
| `HasLocalizedVO` | Arguments: `language: Language` |  |
| `IncreaseBuildCountInQueue` | DecreaseBuildCountInQueue(queueIndex, count)<br><sub>Arguments: `queueIndex: number`, `count: number`</sub> |  |
| `InternalCreateBitmap` | For internal use by CreateBitmap()<br><sub>Arguments: `bitmap: Bitmap`, `parent: Control`</sub> |  |
| `InternalCreateBorder` | For internal use by CreateBorder()<br><sub>Arguments: `border: Border`, `parent: Control`</sub> |  |
| `InternalCreateDiscoveryService` | Arguments: `serviceClass: fa-class` · Returns: `UILobbyDiscoveryService` |  |
| `InternalCreateDragger` | For internal use by CreateDragger()<br><sub>Arguments: `dragger: Dragger`</sub> |  |
| `InternalCreateEdit` | Arguments: `edit: Edit`, `parent: Control` |  |
| `InternalCreateFrame` | For internal use by CreateFrame()<br><sub>Arguments: `frame: Frame`</sub> |  |
| `InternalCreateGroup` | For internal use by CreateGroup()<br><sub>Arguments: `group: Group`, `parent: Control`</sub> |  |
| `InternalCreateHistogram` | For internal use by CreateHistogram()<br><sub>Arguments: `histogram: Histogram`, `parent: Control`</sub> |  |
| `InternalCreateItemList` | For internal use by CreateItemList()<br><sub>Arguments: `itemList: ItemList`, `parent: Control`</sub> |  |
| `InternalCreateLobby` | Arguments: `lobbyComClass: T`, `protocol: UILobbyProtocols`, `localPort: number`, `maxConnections: number`, `playerName: string`, `playerUID: string` (optional), `natTraversalProvider: userdata` (optional) · Returns: `T` |  |
| `InternalCreateMapPreview` | Arguments: `mapPreview: MapPreview`, `parent: Control` |  |
| `InternalCreateMesh` | For internal use by CreateMesh()<br><sub>Arguments: `mesh: Mesh`, `parent: Control`</sub> |  |
| `InternalCreateMovie` | For internal use by CreateMovie()<br><sub>Arguments: `movie: Movie`, `parent: Control`</sub> |  |
| `InternalCreateScrollbar` | For internal use by CreateScrollBar()<br><sub>Arguments: `scrollBar: Scrollbar`, `parent: Control`, `axis: ScrollAxis`</sub> |  |
| `InternalCreateText` | Arguments: `text: Text`, `parent: Control` |  |
| `InternalCreateWldUIProvider` | Create the C++ script object<br><sub>Arguments: `wldUIProvider: WldUIProvider`</sub> |  |
| `InternalCreateWorldMesh` | For internal use by WorldMesh()<br><sub>Arguments: `worldMesh: WorldMesh`</sub> |  |
| `InternalSaveGame` | Save the current session.<br><sub>Arguments: `filename: string`, `friendlyname: string`, `oncompletion: fun(worked: boolean, errmsg: string)`</sub> |  |
| `IsAlly` | Arguments: `army1: Army`, `army2: Army` · Returns: `boolean` |  |
| `IsEnemy` | Arguments: `army1: Army`, `army2: Army` · Returns: `boolean` |  |
| `IsKeyDown` | Arguments: `keyCode: string \| number` · Returns: `boolean` |  |
| `IsNeutral` | Arguments: `army1: Army`, `army2: Army` · Returns: `boolean` |  |
| `IsObserver` | Returns: `boolean` |  |
| `IssueBlueprintCommand` | Arguments: `command: UserUnitBlueprintCommand`, `blueprintid: UnitId`, `count: number`, `clear: boolean` (optional) |  |
| `IssueCommand` | Arguments: `command: UserUnitCommand`, `luaParams: table \| string \| number \| boolean` (optional), `clear: boolean` (optional) |  |
| `IssueDockCommand` | Arguments: `clear: boolean` |  |
| `IssueUnitCommand` | Arguments: `unitList: UserUnit[]`, `command: UserUnitCommand`, `luaParams: table \| string \| number \| boolean` (optional), `clear: boolean` (optional) |  |
| `IsTransportPreOrdersEnabled` | &gt; bool - returns whether transport cargo pre-orders and drop ghosts are enabled |  |
| `KeycodeMauiToMSW` | Given a char code from a key event, returns the MS Windows char code<br><sub>Arguments: `charcode: number` · Returns: `number`</sub> |  |
| `KeycodeMSWToMaui` | Given a MS Windows char code, returns the Maui char code<br><sub>Arguments: `charcode: number` · Returns: `number`</sub> |  |
| `LaunchGPGNet` | Takes no arguments |  |
| `LaunchReplaySession` | Starts a replay of a given file, returns false if unable to launch<br><sub>Arguments: `filename: string` · Returns: `boolean`</sub> |  |
| `LaunchSinglePlayerSession` | Launch a new single player session.<br><sub>Arguments: `sessionInfo: UIScenarioInfo`</sub> |  |
| [`LoadFont`](lua/globals-interface.md#loadfont) | Load a .ttf or .otf under /mods/&lt;mod&gt;/fonts/ and return the family to pass to SetFont, or nil when it is refused<br><sub>Arguments: `path: string` · Returns: `string`</sub> | 2026.11.014 |
| `LoadSavedGame` | Arguments: `filename: string` · Returns: `boolean` |  |
| `MapBorderAdd` | Arguments: `blueprintId: string` |  |
| `MapBorderClear` | Takes no arguments |  |
| `OpenURL` | Open the default browser window to the specified URL<br><sub>Arguments: `url: string`</sub> |  |
| `ParseEntityCategory` | Parse a string to generate a new entity category<br><sub>Arguments: `cat: UnparsedCategory` · Returns: `EntityCategory`</sub> |  |
| `PauseSound` | Arguments: `category: string`, `pause: boolean` |  |
| `PauseVoice` | Arguments: `category: string`, `pause: boolean` |  |
| `PlaySound` | Arguments: `sound: SoundHandle`, `prepareOnly: boolean` (optional) · Returns: `SoundHandle` |  |
| `PlayTutorialVO` | Arguments: `params: any` |  |
| `PlayVoice` | Arguments: `sound: SoundHandle`, `duck: boolean` (optional) · Returns: `SoundHandle` |  |
| `PostDragger` | Make 'dragger' the active dragger from a particular frame. You can pass nil to cancel the current dragger.<br><sub>Arguments: `originFrame: Frame`, `keycode: 'LBUTTON' \| 'MBUTTON' \| 'RBUTTON'`, `dragger: Dragger \| nil`</sub> |  |
| `PrefetchSession` | Start a background load with the given map and mods. If hipri is true, this will interrupt any previous loads in progress.<br><sub>Arguments: `mapname: string`, `mods: ModInfo[]`, `hipri: boolean` (optional)</sub> |  |
| `print` | Print a log message |  |
| [`QueueMoveCommand`](lua/globals-interface.md#queuemovecommand) | Arguments: `commandId: number`, `targetCommandId: number` · Returns: `boolean` | 2026.11.016 |
| [`QueueTakeFirst`](lua/globals-interface.md#queuetakefirst) | Arguments: `commandId: number` · Returns: `boolean` | 2026.11.016 |
| `Random` | Arguments: `min: number`, `max: number` · Returns: `number` |  |
| `RemoveConsoleOutputReciever` | Arguments: `handler: function` |  |
| `RemoveFromSessionExtraSelectList` | Remove unit from the session extra select list<br><sub>Arguments: `unit: UserUnit`</sub> |  |
| `RemoveInputCapture` | Remove the control from the capture array (always first from back)<br><sub>Arguments: `control: Control`</sub> |  |
| `RemoveProfileDirectories` | Removes the profile directory and all special files<br><sub>Arguments: `profile: string`</sub> |  |
| `RemoveSpecialFile` | Remove a profile based file from the disc<br><sub>Arguments: `profilename: string`, `basename: string`, `type: string`</sub> |  |
| `RenderOverlayEconomy` | Arguments: `render: boolean` |  |
| `RenderOverlayIntel` | Arguments: `render: boolean` |  |
| `RenderOverlayMilitary` | Arguments: `render: boolean` |  |
| [`ReplayCancelSeek`](lua/globals-interface.md#replaycancelseek) | Stops a seek where it is. | 2026.11.014 |
| [`ReplaySeek`](lua/globals-interface.md#replayseek) | Moves the replay to a tick, either way, keeping the view.<br><sub>Arguments: `tick: number`</sub> | 2026.11.014 |
| [`ReplaySeekKind`](lua/globals-interface.md#replayseekkind) | What ReplaySeek(tick) would do now: 'load' a keyframe or 'play' forward; nil when nothing or not known yet.<br><sub>Arguments: `tick: number` · Returns: `string`</sub> | 2026.11.014 |
| [`ReplaySeekProgress`](lua/globals-interface.md#replayseekprogress) | targetTick, currentTick, progress, restarting; nil when not seeking.<br><sub>Returns: `table`</sub> | 2026.11.014 |
| [`ResetEnvironment`](lua/globals-interface.md#resetenvironment) | Takes back everything SetEnvironment asked on this side. | 2026.12.005 |
| `RestartSession` | Restart the current mission/skirmish/etc |  |
| `SavePreferences` | Takes no arguments |  |
| [`SelectCargoUnits`](lua/globals-interface.md#selectcargounits) | Arguments: `unitList: table`, `addToCurSel: boolean` (optional) | 2026.11.016 |
| `SelectUnits` | Select the specified units<br><sub>Arguments: `units: UserUnit[]` (optional)</sub> |  |
| `SessionCanRestart` | Return true iff the active session can be restarted.<br><sub>Returns: `boolean`</sub> |  |
| `SessionEndGame` | End the current game session. The session says active, we just disconnect from everyone else and freeze play. |  |
| `SessionGetCommandSourceNames` | Return a table of command sources.<br><sub>Returns: `string[]`</sub> |  |
| `SessionGetLocalCommandSource` | Return the local command source. Returns 0 if the local client can't issue commands.<br><sub>Returns: `number`</sub> |  |
| `SessionGetScenarioInfo` | Return the table of scenario info that was originally passed to the sim on launch.<br><sub>Returns: `UISessionScenarioInfo`</sub> |  |
| `SessionIsActive` | Return true iff there is a session currently running<br><sub>Returns: `boolean`</sub> |  |
| `SessionIsBeingRecorded` | Return true iff the active session is a being recorded.<br><sub>Returns: `boolean`</sub> |  |
| `SessionIsGameOver` | Return true iff the session has been won or lost yet.<br><sub>Returns: `boolean`</sub> |  |
| `SessionIsMultiplayer` | Return true iff the active session is a multiplayer session.<br><sub>Returns: `boolean`</sub> |  |
| `SessionIsObservingAllowed` | Return true iff observing is allowed in the active session.<br><sub>Returns: `boolean`</sub> |  |
| `SessionIsPaused` | Return true iff the session is paused.<br><sub>Returns: `boolean`</sub> |  |
| `SessionIsReplay` | Return true iff the active session is a replay session.<br><sub>Returns: `boolean`</sub> |  |
| `SessionRequestPause` | Pause the world simulation. |  |
| `SessionResume` | Resume the world simulation. |  |
| `SessionSendChatMessage` | Arguments: `client: number \| number[]` (optional), `message: table \| number \| string` |  |
| `SetActiveBuildTemplate` | Set this as an active build template.<br><sub>Arguments: `template: UIBuildTemplate`</sub> |  |
| `SetAutoMode` | See if anyone in the list is auto building<br><sub>Arguments: `units: UserUnit[]`, `mode: boolean`</sub> |  |
| `SetAutoSurfaceMode` | See if anyone in the list is auto surfacing<br><sub>Arguments: `units: UserUnit[]`, `mode: boolean`</sub> |  |
| `SetCurrentFactoryForQueueDisplay` | Arguments: `unit: UserUnit` · Returns: `UIBuildQueue` |  |
| `SetCursor` | Arguments: `cursor: UICursor` |  |
| [`SetEnvironment`](lua/globals-interface.md#setenvironment) | Asks for a time of day, weather, fog and exposure, laid over what was asked before: { time = { cycle, hour, dayMinutes, dayShare, nightLight, nightColor, duskColor }, weather = { kind, amount, ramp, programme, loopMinutes }, fog = { density, height, color, dawn, haze }, exposure = { bias, key } }. Visual only; the player's options decide what of it shows.<br><sub>Arguments: `environment: table`</sub> | 2026.12.005 |
| `SetFireState` | Set the specific fire state for the units passed in<br><sub>Arguments: `units: UserUnit[]`, `fireState: FireState`</sub> |  |
| `SetFocusArmy` | Arguments: `armyIndex: number` |  |
| `SetFrontEndData` | Arguments: `key: string`, `data: any` |  |
| `SetGameSpeed` | Set the desired game speed<br><sub>Arguments: `speed: number`</sub> |  |
| `SetInvertMidMouseButton` | SetInvertMidMouseButton<br><sub>Arguments: `flag: boolean`</sub> |  |
| `SetMovieVolume` | 0.0 - 2.0<br><sub>Arguments: `volume: number`</sub> |  |
| `SetOverlayFilter` | Arguments: `overlay: string`, `categories: EntityCategory`, `normalColor: Color`, `selectColor: Color`, `rolloverColor: Color`, `inner1: number`, `inner2: number`, `outer1: number`, `outer2: number` |  |
| `SetOverlayFilters` | Arguments: `list: RangeOverlay[]` |  |
| `SetPaused` | Pause builders in this list<br><sub>Arguments: `units: UserUnit[]`, `pause: boolean`</sub> |  |
| `SetPreference` | Arguments: `key: string`, `obj: any` |  |
| `SetUIControlsAlpha` | Set the alpha multiplier for 2d UI controls<br><sub>Arguments: `alpha: number`</sub> |  |
| `SetVolume` | Arguments: `category: string`, `volume: number` |  |
| `SimCallback` | Execute a lua function in sim callback = { Func = function name (in the SimCallbacks.lua module) to call Args = Arguments as a lua object } If bool is specified and true, sends the current selection with the command<br><sub>Arguments: `callback: SimCallback`, `addUnitSelection: boolean` (optional)</sub> |  |
| `SoundIsPrepared` | Arguments: `handle: SoundHandle` · Returns: `boolean` |  |
| `StartSound` | Arguments: `handle: SoundHandle` |  |
| `StopAllSounds` | StopAllSounds |  |
| `StopSound` | Arguments: `handle: SoundHandle`, `immediate: boolean` (optional) |  |
| `SyncPlayableRect` | Arguments: `region: Rectangle` |  |
| `TeamColorMode` | Arguments: `mode: boolean \| string` |  |
| `ToggleFireState` | Set the right fire state for the units passed in<br><sub>Arguments: `units: UserUnit[]`, `fireState: FireState`</sub> |  |
| `ToggleScriptBit` | Set the right fire state for the units passed in<br><sub>Arguments: `units: UserUnit[]`, `bit: number`, `state: boolean`</sub> |  |
| `UISelectAndZoomTo` | Arguments: `userunit: UserUnit`, `seconds: number` (optional) |  |
| `UISelectionByCategory` | Selects units based on a category expression<br><sub>Arguments: `expression: string`, `addToCurSel: boolean`, `inViewFrustum: boolean`, `nearestToMouse: boolean`, `mustBeIdle: boolean`</sub> |  |
| `UIZoomTo` | Arguments: `units: UserUnit[]`, `seconds: number` (optional) |  |
| `UnProject` | Arguments: `view: WorldView`, `point: Vector2` · Returns: `Vector` |  |
| `ValidateIPAddress` | Arguments: `ipaddr: string` · Returns: `string` |  |
| `ValidateUnitsList` | Validate a list of units<br><sub>Arguments: `units: UserUnit[]` · Returns: `UserUnit[]`</sub> |  |
| `WorldIsLoading` | Returns: `boolean` |  |
| `WorldIsPlaying` | Returns: `boolean` |  |

## `_` functions

| Function | Help | Added |
|---|---|---|
| `_c_CreateCursor` | Arguments: `cursor: UICursor`, `spec: fa-class \| nil` |  |
| `_c_CreateDecal` | Create a decal in the user layer<br><sub>Arguments: `decal: UserDecal`, `spec: fa-class \| nil`</sub> |  |

## CameraImpl

| Function | Help | Added |
|---|---|---|
| `CameraImpl:DisableEaseInOut` | Takes no arguments |  |
| `CameraImpl:EnableEaseInOut` | Takes no arguments |  |
| `CameraImpl:GetFocusPosition` | Returns: `Vector` |  |
| `CameraImpl:GetMaxZoom` | Returns: `number` |  |
| `CameraImpl:GetMinZoom` | Returns: `number` |  |
| `CameraImpl:GetTargetZoom` | Returns: `number` |  |
| `CameraImpl:GetZoom` | Returns: `number` |  |
| `CameraImpl:HoldRotation` | Takes no arguments |  |
| `CameraImpl:MoveTo` | Arguments: `position: Vector`, `orientationHPR: Vector`, `zoom: number`, `seconds: number` |  |
| `CameraImpl:MoveToRegion` | Camera:MoveTo(region[,seconds])<br><sub>Arguments: `region: Rectangle`, `seconds: number` (optional)</sub> |  |
| `CameraImpl:NoseCam` | Arguments: `ent: Unit`, `pitchAdjust: boolean`, `zoom: number`, `seconds: number`, `transition: any` |  |
| `CameraImpl:Reset` | Takes no arguments |  |
| `CameraImpl:RestoreSettings` | Arguments: `settings: UserCameraSettings` |  |
| `CameraImpl:RevertRotation` | Takes no arguments |  |
| `CameraImpl:SaveSettings` | Returns: `UserCameraSettings` |  |
| `CameraImpl:SetAccMode` | Arguments: `accTypeName: UserCameraAccelerationModes` |  |
| `CameraImpl:SetMaxZoomMult` | Set zoom scale to allow zooming past or before the point where map fills control<br><sub>Arguments: `max: number`</sub> |  |
| `CameraImpl:SetTargetZoom` | Arguments: `zoom: any` |  |
| `CameraImpl:SetZoom` | Arguments: `zoom: any`, `seconds: any` |  |
| `CameraImpl:SnapTo` | Arguments: `position: any`, `orientationHPR: any`, `zoom: any` |  |
| `CameraImpl:Spin` | Arguments: `headingRate: number`, `zoomRate: number` (optional) |  |
| `CameraImpl:TargetEntities` | Arguments: `ents: UserUnit[]`, `zoom: number`, `seconds: number` |  |
| `CameraImpl:TrackEntities` | Arguments: `ents: UserUnit[]`, `zoom: number`, `seconds: number` |  |
| `CameraImpl:UseGameClock` | Takes no arguments |  |
| `CameraImpl:UseSystemClock` | Takes no arguments |  |

## CDiscoveryService

| Function | Help | Added |
|---|---|---|
| `CDiscoveryService:Destroy` | CDiscoveryService.Destory(self) |  |
| `CDiscoveryService:GetGameCount` | CDiscoveryService.GetCount(self)<br><sub>Returns: `number`</sub> |  |
| `CDiscoveryService:Reset` | Takes no arguments |  |

## CLobby

| Function | Help | Added |
|---|---|---|
| `CLobby:BroadcastData` | Void CLobby.BradcastData(self,table)<br><sub>Arguments: `data: UILobbyData`</sub> |  |
| `CLobby:ConnectToPeer` | Void CLobby.ConnectToPeer(self,address,name,uid<br><sub>Arguments: `address: GPGNetAddress`, `name: string`, `peerId: UILobbyPeerId`</sub> |  |
| `CLobby:DebugDump` | Takes no arguments |  |
| `CLobby:Destroy` | Takes no arguments |  |
| `CLobby:DisconnectFromPeer` | Void CLobby.DisconnectFromPeer(self,uid<br><sub>Arguments: `peerId: UILobbyPeerId`</sub> |  |
| `CLobby:EjectPeer` | Arguments: `peerId: UILobbyPeerId`, `reason: string` |  |
| [`CLobby:GetCarryPlan`](lua/CLobby.md#clobbygetcarryplan) | Who simulates and who is carried in the game this lobby would launch.<br><sub>Returns: `table`</sub> | 2026.12.005 |
| `CLobby:GetLocalPlayerID` | Returns: `UILobbyPeerId` |  |
| `CLobby:GetLocalPlayerName` | Returns: `string` |  |
| `CLobby:GetLocalPort` | Int-or-nil CLobby.GetLocalPort(self)<br><sub>Returns: `number \| nil`</sub> |  |
| `CLobby:GetPeer` | Arguments: `peerId: UILobbyPeerId` · Returns: `Peer` |  |
| `CLobby:GetPeers` | Returns: `Peer[]` |  |
| `CLobby:HostGame` | Takes no arguments |  |
| `CLobby:IsHost` | Returns: `boolean` |  |
| `CLobby:JoinGame` | Arguments: `address: GPGNetAddress`, `remotePlayerName: string \| nil` (optional), `remotePlayerPeerId: UILobbyPeerId` (optional) |  |
| `CLobby:LaunchGame` | Arguments: `gameConfig: UILobbyLaunchConfiguration` |  |
| `CLobby:MakeValidGameName` | Arguments: `origName: string` · Returns: `string` |  |
| `CLobby:MakeValidPlayerName` | Arguments: `peerId: UILobbyPeerId`, `origName: string` · Returns: `string` |  |
| `CLobby:SendData` | Arguments: `peerId: UILobbyPeerId`, `data: UILobbyData` |  |
| [`CLobby:SetCarriedPlayers`](lua/CLobby.md#clobbysetcarriedplayers) | The lobby host's choice of a game in which only the fastest PCs simulate.<br><sub>Arguments: `on: boolean`</sub> | 2026.12.005 |

## CLuaWldUIProvider

| Function | Help | Added |
|---|---|---|
| `CLuaWldUIProvider:Destroy` | Destroy the wldUIProvider |  |

## CMauiBitmap

| Function | Help | Added |
|---|---|---|
| `CMauiBitmap:GetFrame` | Takes no arguments |  |
| `CMauiBitmap:GetNumFrames` | Takes no arguments |  |
| `CMauiBitmap:InternalSetSolidColor` | Arguments: `color: string` |  |
| `CMauiBitmap:Loop` | Arguments: `loop: boolean` |  |
| `CMauiBitmap:Play` | Takes no arguments |  |
| `CMauiBitmap:SetBackwardPattern` | Takes no arguments |  |
| [`CMauiBitmap:SetBars`](lua/CMauiBitmap.md#cmauibitmapsetbars) | Filled rectangles drawn as GPU shapes where the GPU can, five values each: left, top, width, height in screen pixels from the bitmap's top-left, and a colour; replaces a SetPlot graph<br><sub>Arguments: `bars: table \| nil`</sub> | 2026.12.005 |
| `CMauiBitmap:SetColorMask` | Arguments: `color: string` |  |
| `CMauiBitmap:SetForwardPattern` | Takes no arguments |  |
| `CMauiBitmap:SetFrame` | Arguments: `frame: number` |  |
| `CMauiBitmap:SetFramePattern` | Arguments: `pattern: number[]` |  |
| `CMauiBitmap:SetFrameRate` | Arguments: `frameRate: number` |  |
| `CMauiBitmap:SetLoopPingPongPattern` | Takes no arguments |  |
| `CMauiBitmap:SetNewTexture` | Arguments: `filename: string \| string[]`, `border: number` (optional) |  |
| [`CMauiBitmap:SetPicture`](lua/CMauiBitmap.md#cmauibitmapsetpicture) | A picture of the interface's vector pack drawn by the GPU in place of the texture, `color` its currentColor, its strokes `strokeScale` times as wide; false when it can't be (no pack, no such picture, no GPU path): the texture stays<br><sub>Arguments: `name: string \| nil`, `color: string` (optional), `strokeScale: number` (optional) · Returns: `boolean`</sub> | 2026.12.005 |
| `CMauiBitmap:SetPingPongPattern` | Takes no arguments |  |
| [`CMauiBitmap:SetPlot`](lua/CMauiBitmap.md#cmauibitmapsetplot) | A line graph across the bitmap drawn as GPU shapes where the GPU can: values spread evenly, the last at the right edge over `slots` places, `top` at the top; widths in design units<br><sub>Arguments: `values: table \| nil`, `top: number`, `lineColor: string`, `lineWidth: number`, `fillColor: string` (optional), `slots: number` (optional)</sub> | 2026.12.005 |
| [`CMauiBitmap:SetShapes`](lua/CMauiBitmap.md#cmauibitmapsetshapes) | Vector layers drawn in place of the texture where the GPU can, each { kind = 'box'\|'line'\|'circle', l, t, r, b, w, h, cut, round, notch, fill, scan, line, core, glow, halo, haloBlur, intensity, wash, washColor, washAlpha, washBlur, edge, edgeColor, shadow, shadowAlpha, shadowDrop, alpha, points, anchor }, lengths in design units times scale<br><sub>Arguments: `layers: table \| nil`, `scale: number` (optional)</sub> | 2026.12.005 |
| `CMauiBitmap:SetTiled` | Arguments: `tiled: boolean` |  |
| `CMauiBitmap:SetUV` | Arguments: `u0: number`, `v0: number`, `u1: number`, `v1: number` |  |
| `CMauiBitmap:ShareTextures` | Allows two bitmaps to use the same textures<br><sub>Arguments: `bitmap: Bitmap`</sub> |  |
| `CMauiBitmap:Stop` | Takes no arguments |  |
| `CMauiBitmap:UseAlphaHitTest` | Arguments: `doHit: boolean` |  |

## CMauiBorder

| Function | Help | Added |
|---|---|---|
| `CMauiBorder:SetNewTextures` | Arguments: `vertical: string \| nil`, `horizontal: string \| nil`, `upperLeft: string \| nil`, `upperRight: string \| nil`, `lowerLeft: string \| nil`, `lowerRight: string \| nil` |  |
| `CMauiBorder:SetSolidColor` | Arguments: `color: string` |  |

## CMauiControl

| Function | Help | Added |
|---|---|---|
| `CMauiControl:AbandonKeyboardFocus` | Takes no arguments |  |
| `CMauiControl:AcquireKeyboardFocus` | Arguments: `blocksKeyDown: boolean` |  |
| `CMauiControl:ApplyFunction` | Applys a function to this control and all children, function will recieve the control object as the only parameter<br><sub>Arguments: `func`</sub> |  |
| `CMauiControl:ClearChildren` | Takes no arguments |  |
| `CMauiControl:Destroy` | Destroy a control. |  |
| `CMauiControl:DisableHitTest` | Hit testing will be skipped for this control<br><sub>Arguments: `recursive: boolean` (optional)</sub> |  |
| `CMauiControl:Dump` | Dump |  |
| `CMauiControl:EnableHitTest` | Hit testing will be checked for this control<br><sub>Arguments: `recursive: boolean` (optional)</sub> |  |
| `CMauiControl:GetAlpha` | Returns: `number` |  |
| [`CMauiControl:GetClip`](lua/CMauiControl.md#cmauicontrolgetclip) | Return whether child controls are clipped to this control's bounds<br><sub>Returns: `boolean`</sub> | 2026.12.005 |
| `CMauiControl:GetCurrentFocusControl` | Takes no arguments |  |
| `CMauiControl:GetName` | Returns: `string` |  |
| `CMauiControl:GetParent` | Return the parent of this control, or nil if it doesn't have one.<br><sub>Returns: `Control`</sub> |  |
| `CMauiControl:GetRenderPass` | Returns: `number` |  |
| `CMauiControl:GetRootFrame` | Returns: `Frame` |  |
| `CMauiControl:Hide` | Stop rendering and hit testing the control |  |
| `CMauiControl:HitTest` | Given x,y coordinates, tells you if the control is under the coordinates<br><sub>Arguments: `x`, `y` · Returns: `boolean`</sub> |  |
| `CMauiControl:IsHidden` | Determine if the control is hidden<br><sub>Returns: `boolean`</sub> |  |
| `CMauiControl:IsHitTestDisabled` | Determine if hit testing is disabled<br><sub>Returns: `boolean`</sub> |  |
| [`CMauiControl:IsTransitioning`](lua/CMauiControl.md#cmauicontrolistransitioning) | Whether a transition of this control runs<br><sub>Returns: `boolean`</sub> | 2026.12.005 |
| `CMauiControl:NeedsFrameUpdate` | Returns: `boolean` |  |
| `CMauiControl:SetAlpha` | Set the alpha of a given control, if children is true, also sets childrens alpha<br><sub>Arguments: `alpha: number`, `children: boolean` (optional)</sub> |  |
| [`CMauiControl:SetClip`](lua/CMauiControl.md#cmauicontrolsetclip) | Clip child quads and lines (and axis-aligned glyphs) to this control's bounds<br><sub>Arguments: `clip: boolean`</sub> | 2026.12.005 |
| [`CMauiControl:SetDrawApart`](lua/CMauiControl.md#cmauicontrolsetdrawapart) | True: a new draw begins with this control. For one that changes often, so that what is drawn before it can stay the last frame's (ui_DrawApart)<br><sub>Arguments: `apart`</sub> | next release |
| `CMauiControl:SetHidden` | Set the hidden state of the control<br><sub>Arguments: `hidden: boolean`</sub> |  |
| [`CMauiControl:SetHideTransition`](lua/CMauiControl.md#cmauicontrolsethidetransition) | The transition Hide() plays before the control leaves the screen; IsHidden() is true at once<br><sub>Arguments: `spec: table \| nil`</sub> | 2026.12.005 |
| `CMauiControl:SetName` | Arguments: `name: string` |  |
| `CMauiControl:SetNeedsFrameUpdate` | Arguments: `needsIt: boolean` |  |
| `CMauiControl:SetParent` | Change the control's parent<br><sub>Arguments: `newParentControl: Control`</sub> |  |
| `CMauiControl:SetRenderPass` | Arguments: `pass: number` · Returns: `number` |  |
| [`CMauiControl:SetShowTransition`](lua/CMauiControl.md#cmauicontrolsetshowtransition) | The transition Show() plays (see Transition)<br><sub>Arguments: `spec: table \| nil`</sub> | 2026.12.005 |
| `CMauiControl:Show` | Start rendering and hit testing the control |  |
| [`CMauiControl:Transition`](lua/CMauiControl.md#cmauicontroltransition) | Fades, slides or scales the control and its children as drawn, in the engine: { alpha, x, y, scale, scalex, scaley (one side alone; each a target, or { from, to }), seconds = 0.2, delay = 0, ease = 'out' ('linear', 'in', 'inout', 'back'), notify = false (calls OnTransitionDone(self, leaving) at the end) }. Layout and hit test stay.<br><sub>Arguments: `spec: table`</sub> | 2026.12.005 |

## CMauiCursor

| Function | Help | Added |
|---|---|---|
| `CMauiCursor:Hide` | Cursor:Show() |  |
| `CMauiCursor:ResetToDefault` | Takes no arguments |  |
| `CMauiCursor:SetDefaultTexture` | Arguments: `filename: string`, `hotspotX: number`, `hotspotY: number` |  |
| `CMauiCursor:SetNewTexture` | Cursor:SetTexture(filename, hotspotX, hotspotY)<br><sub>Arguments: `filename: string`, `hotspotX: number`, `hotspotY: number`</sub> |  |
| `CMauiCursor:Show` | Takes no arguments |  |

## CMauiEdit

| Function | Help | Added |
|---|---|---|
| `CMauiEdit:AbandonFocus` | Takes no arguments |  |
| `CMauiEdit:AcquireFocus` | Takes no arguments |  |
| `CMauiEdit:ClearText` | Takes no arguments |  |
| `CMauiEdit:DisableInput` | Edit:Disable() |  |
| `CMauiEdit:EnableInput` | Takes no arguments |  |
| `CMauiEdit:GetBackgroundColor` | Returns: `string` |  |
| `CMauiEdit:GetCaretColor` | Returns: `string` |  |
| `CMauiEdit:GetCaretPosition` | Int GetCaretPosition<br><sub>Returns: `number`</sub> |  |
| `CMauiEdit:GetFontHeight` | Returns: `number` |  |
| `CMauiEdit:GetForegroundColor` | Returns: `Color` |  |
| `CMauiEdit:GetHighlightBackgroundColor` | Returns: `Color` |  |
| `CMauiEdit:GetHighlightForegroundColor` | Returns: `Color` |  |
| `CMauiEdit:GetMaxChars` | Returns: `number` |  |
| `CMauiEdit:GetStringAdvance` | Number Edit:GetAdvance(string) - get the advance of a string using the same font as the control<br><sub>Arguments: `text: string`</sub> |  |
| `CMauiEdit:GetText` | Returns: `string` |  |
| `CMauiEdit:IsBackgroundVisible` | Returns: `boolean` |  |
| `CMauiEdit:IsCaretVisible` | Returns: `boolean` |  |
| `CMauiEdit:IsEnabled` | Returns: `boolean` |  |
| `CMauiEdit:SetCaretCycle` | Arguments: `seconds: number`, `minAlpha: number`, `maxAlpha: number` |  |
| `CMauiEdit:SetCaretPosition` | Arguments: `pos: number` |  |
| `CMauiEdit:SetDropShadow` | Arguments: `show: boolean` |  |
| `CMauiEdit:SetMaxChars` | Arguments: `size: number` |  |
| `CMauiEdit:SetNewBackgroundColor` | Arguments: `color: string` |  |
| `CMauiEdit:SetNewCaretColor` | Arguments: `color: string` |  |
| `CMauiEdit:SetNewFont` | Arguments: `family: string`, `pointsize: number` |  |
| `CMauiEdit:SetNewForegroundColor` | Arguments: `color: string` |  |
| `CMauiEdit:SetNewHighlightBackgroundColor` | Arguments: `color: string` |  |
| `CMauiEdit:SetNewHighlightForegroundColor` | SetNewHightlightForegroundColor(color)<br><sub>Arguments: `color: string`</sub> |  |
| `CMauiEdit:SetText` | Arguments: `text: string` |  |
| `CMauiEdit:ShowBackground` | Arguments: `show: boolean` |  |
| `CMauiEdit:ShowCaret` | Arguments: `show: boolean` |  |

## CMauiFrame

| Function | Help | Added |
|---|---|---|
| `CMauiFrame:GetTargetHead` | Takes no arguments |  |
| `CMauiFrame:GetTopmostDepth` | Returns: `number` |  |
| `CMauiFrame:SetTargetHead` | Arguments: `head: number` |  |

## CMauiHistogram

| Function | Help | Added |
|---|---|---|
| `CMauiHistogram:SetData` | Arguments: `data: {color: string, data: number[]}[]` |  |
| `CMauiHistogram:SetXIncrement` | Arguments: `inc: number` |  |
| `CMauiHistogram:SetYIncrement` | Arguments: `inc: number` |  |

## CMauiItemList

| Function | Help | Added |
|---|---|---|
| `CMauiItemList:AddItem` | Add an new item to an itemlist. The new item must be a string. Returns the itemlist itself so you can chain calls.<br><sub>Arguments: `text: LocalizedString \| number`</sub> |  |
| `CMauiItemList:DeleteAllItems` | Returns: `ItemList` |  |
| `CMauiItemList:DeleteItem` | Arguments: `index: number` · Returns: `ItemList` |  |
| `CMauiItemList:Empty` | Returns: `boolean` |  |
| `CMauiItemList:GetItem` | Arguments: `index: number` · Returns: `LocalizedString \| number` |  |
| `CMauiItemList:GetItemCount` | Returns: `number` |  |
| `CMauiItemList:GetRowHeight` | Returns: `number` |  |
| `CMauiItemList:GetSelection` | Returns: `number` |  |
| `CMauiItemList:GetStringAdvance` | Number ItemList:GetAdvance(string) - get the advance of a string using the same font as the control<br><sub>Arguments: `text: string` · Returns: `number`</sub> |  |
| `CMauiItemList:ModifyItem` | Arguments: `index: number`, `string: string` · Returns: `ItemList` |  |
| `CMauiItemList:NeedsScrollBar` | Returns true if a scrollbar is needed, else false<br><sub>Returns: `boolean`</sub> |  |
| `CMauiItemList:ScrollToBottom` | Takes no arguments |  |
| `CMauiItemList:ScrollToTop` | Takes no arguments |  |
| `CMauiItemList:SetNewColors` | Arguments: `foreground: Color`, `background: Color`, `selectedForeground: Color`, `selectedBackground: Color`, `mouseoverForeground: Color`, `mouseoverBackground: Color` |  |
| `CMauiItemList:SetNewFont` | Set the font to use in this ItemList control<br><sub>Arguments: `family: string`, `pointsize: number`</sub> |  |
| `CMauiItemList:SetSelection` | Arguments: `index: number` |  |
| `CMauiItemList:ShowItem` | Arguments: `index: number` |  |
| `CMauiItemList:ShowMouseoverItem` | Enable or disable the showing of the mouseover item<br><sub>Arguments: `show: boolean`</sub> |  |
| `CMauiItemList:ShowSelection` | Enable or disable the highlighting of the selected item<br><sub>Arguments: `show: boolean`</sub> |  |

## CMauiLuaDragger

| Function | Help | Added |
|---|---|---|
| `CMauiLuaDragger:Destroy` | Destroy this dragger |  |

## CMauiMesh

| Function | Help | Added |
|---|---|---|
| `CMauiMesh:SetMesh` | Arguments: `mesh: string` |  |
| `CMauiMesh:SetOrientation` | Arguments: `quaternion: Quaternion` |  |

## CMauiMovie

| Function | Help | Added |
|---|---|---|
| `CMauiMovie:GetFrameRate` | Returns the frame rate of the movie in FPS |  |
| `CMauiMovie:GetNumFrames` | Returns the number of frames in the movie<br><sub>Returns: `number`</sub> |  |
| `CMauiMovie:InternalSet` | Arguments: `filename: string` · Returns: `boolean` |  |
| `CMauiMovie:IsLoaded` | Returns: `boolean` |  |
| `CMauiMovie:Loop` | Arguments: `loop: boolean` |  |
| `CMauiMovie:Play` | Takes no arguments |  |
| `CMauiMovie:Stop` | Takes no arguments |  |

## CMauiScrollbar

| Function | Help | Added |
|---|---|---|
| `CMauiScrollbar:DoScrollLines` | Arguments: `lines: number` |  |
| `CMauiScrollbar:DoScrollPages` | Arguments: `pages: number` |  |
| `CMauiScrollbar:SetNewTextures` | Arguments: `background: string`, `thumbMiddle: string`, `thumbTop: string`, `thumbBottom: string` |  |
| `CMauiScrollbar:SetScrollable` | Set the scrollable object connected to this scrollbar<br><sub>Arguments: `scrollable: Control`</sub> |  |

## CMauiText

| Function | Help | Added |
|---|---|---|
| `CMauiText:GetStringAdvance` | Number Text:GetAdvance(string) - get the advance of a string using the same font as the text control<br><sub>Arguments: `text: string` · Returns: `number`</sub> |  |
| `CMauiText:GetText` | Returns: `string` |  |
| [`CMauiText:GetTextScale`](lua/CMauiText.md#cmauitextgettextscale) | Returns: `number` | 2026.11.014 |
| `CMauiText:SetCenteredHorizontally` | Arguments: `doCenter: boolean` |  |
| `CMauiText:SetCenteredVertically` | Arguments: `doCenter: boolean` |  |
| `CMauiText:SetDropShadow` | Arguments: `shadow: boolean` |  |
| [`CMauiText:SetEllipsis`](lua/CMauiText.md#cmauitextsetellipsis) | With SetClipToWidth, a text wider than the control ends in '...' at the last whole character that fits, instead of being cut through a letter<br><sub>Arguments: `on: boolean`</sub> | 2026.12.005 |
| `CMauiText:SetNewClipToWidth` | Will cause the control to only render as many charachters as fit in its width<br><sub>Arguments: `clip: boolean`</sub> |  |
| `CMauiText:SetNewColor` | Arguments: `color: string` |  |
| `CMauiText:SetNewFont` | Arguments: `family: string`, `pointsize: number` |  |
| `CMauiText:SetText` | Arguments: `text: string \| number` |  |
| [`CMauiText:SetTextScale`](lua/CMauiText.md#cmauitextsettextscale) | Draw the text larger or smaller without moving the layout. The pivots say which point of the control stays put, 0 to 1 across it; the middle by default<br><sub>Arguments: `scale: number`, `pivotX: number` (optional), `pivotY: number` (optional)</sub> | 2026.11.014 |

## CUIMapPreview

| Function | Help | Added |
|---|---|---|
| `CUIMapPreview:ClearTexture` | CUIMapPreview::ClearTexture() |  |
| `CUIMapPreview:SetTexture` | Arguments: `textureName: string` · Returns: `boolean` |  |
| `CUIMapPreview:SetTextureFromMap` | Arguments: `mapName: string` · Returns: `boolean` |  |

## CUIWorldMesh

| Function | Help | Added |
|---|---|---|
| `CUIWorldMesh:Destroy` | Destroy this world mesh |  |
| `CUIWorldMesh:GetInterpolatedAlignedBox` | Returns: `Vector` |  |
| `CUIWorldMesh:GetInterpolatedOrientedBox` | Returns: `Vector` |  |
| `CUIWorldMesh:GetInterpolatedPosition` | Returns: `Vector` |  |
| `CUIWorldMesh:GetInterpolatedScroll` | Returns: `Vector` |  |
| `CUIWorldMesh:GetInterpolatedSphere` | Returns: `Vector` |  |
| `CUIWorldMesh:IsHidden` | Returns: `boolean` |  |
| `CUIWorldMesh:SetAuxiliaryParameter` | Arguments: `param: number` |  |
| `CUIWorldMesh:SetColor` | Arguments: `hidden: boolean` |  |
| `CUIWorldMesh:SetFractionCompleteParameter` | Arguments: `param: number` |  |
| `CUIWorldMesh:SetFractionHealthParameter` | Arguments: `param: number` |  |
| `CUIWorldMesh:SetHidden` | Arguments: `hidden: boolean` |  |
| `CUIWorldMesh:SetLifetimeParameter` | Arguments: `param: number` |  |
| `CUIWorldMesh:SetMesh` | Arguments: `spec: table` |  |
| `CUIWorldMesh:SetScale` | Arguments: `scale: Vector` |  |
| `CUIWorldMesh:SetStance` | Arguments: `position: Vector`, `orientation: Quaternion` (optional) |  |

## CUIWorldView

| Function | Help | Added |
|---|---|---|
| `CUIWorldView:__init` | Arguments: `parentControl: Control`, `cameraName: string`, `depth: number`, `isMiniMap: boolean`, `trackCamera: boolean` (optional) |  |
| `CUIWorldView:CameraReset` | moho.UIWorldView:Reset() |  |
| `CUIWorldView:EnableResourceRendering` | Arguments: `enable: boolean` |  |
| `CUIWorldView:GetRightMouseButtonOrder` | Takes no arguments |  |
| `CUIWorldView:GetScreenPos` | (vector2f\|nil) = GetScreenPos(unit)<br><sub>Arguments: `unit: Unit` · Returns: `Vector2 \| nil`</sub> |  |
| `CUIWorldView:GetsGlobalCameraCommands` | Arguments: `getsCommands: boolean` |  |
| `CUIWorldView:HasHighlightCommand` | Returns: `boolean` |  |
| `CUIWorldView:IsCartographic` | Returns: `boolean` |  |
| `CUIWorldView:IsInputLocked` | Arguments: `camera: Camera` (optional) |  |
| [`CUIWorldView:IsInView`](lua/CUIWorldView.md#cuiworldviewisinview) | Arguments: `position: Vector` · Returns: `boolean` | 2026.11.016 |
| `CUIWorldView:IsResourceRenderingEnabled` | Returns: `boolean` |  |
| `CUIWorldView:LockInput` | Arguments: `camera: Camera` |  |
| `CUIWorldView:Project` | Given a point in world space, projects the point to control space<br><sub>Arguments: `position: Vector` · Returns: `Vector2`</sub> |  |
| `CUIWorldView:ProjectMultiple` | Arguments: `positions: table<T, Vector>` · Returns: `table<T, Vector2>` |  |
| `CUIWorldView:SetCartographic` | Arguments: `cartographic: boolean` |  |
| `CUIWorldView:SetCustomRender` | Arguments: `bool: boolean` |  |
| `CUIWorldView:SetHighlightEnabled` | Arguments: `enabled: boolean` |  |
| `CUIWorldView:ShowConvertToPatrolCursor` | Returns: `boolean` |  |
| `CUIWorldView:UnlockInput` | Arguments: `camera: Camera` |  |
| `CUIWorldView:ZoomScale` | Cause the world to zoom based on wheel rotation event<br><sub>Arguments: `x: number`, `y: number`, `wheelRot: number`, `wheelDelta: number`</sub> |  |

## `FafChat_` functions

| Function | Help | Added |
|---|---|---|
| [`FafChat_Channel`](lua/FafChat.md#fafchat_channel) | A channel's topic and users.<br><sub>Arguments: `channel: string` · Returns: `table`</sub> | 2026.11.016 |
| [`FafChat_Join`](lua/FafChat.md#fafchat_join) | Joins a channel.<br><sub>Arguments: `channel: string` · Returns: `ok: boolean`, `why: string`</sub> | 2026.11.016 |
| [`FafChat_Leave`](lua/FafChat.md#fafchat_leave) | Leaves a channel.<br><sub>Arguments: `channel: string` · Returns: `ok: boolean`, `why: string`</sub> | 2026.11.016 |
| [`FafChat_Lines`](lua/FafChat.md#fafchat_lines) | A channel's lines from a number on.<br><sub>Arguments: `channel: string`, `from: number` · Returns: `table`</sub> | 2026.11.016 |
| [`FafChat_Private`](lua/FafChat.md#fafchat_private) | A private conversation with that player among the channels.<br><sub>Arguments: `nick: string`</sub> | 2026.11.016 |
| [`FafChat_Say`](lua/FafChat.md#fafchat_say) | Says it in the channel.<br><sub>Arguments: `channel: string`, `text: string` · Returns: `ok: boolean`, `why: string`</sub> | 2026.11.016 |
| [`FafChat_Start`](lua/FafChat.md#fafchat_start) | Signs in to the FAF server's chat.<br><sub>Returns: `ok: boolean`, `why: string`</sub> | 2026.11.016 |
| [`FafChat_Status`](lua/FafChat.md#fafchat_status) | The chat's state, nick and channels.<br><sub>Returns: `table`</sub> | 2026.11.016 |

## `FafGameFiles_` functions

| Function | Help | Added |
|---|---|---|
| [`FafGameFiles_ApplyNow`](lua/FafGameFiles.md#fafgamefiles_applynow) | Puts the staged FAF game files into place and mounts them, no restart (no game running); then build the front end again (EngineStartFrontEndUI).<br><sub>Returns: `ok: boolean`, `why: string`</sub> | 2026.12.001 |
| [`FafGameFiles_InstallMod`](lua/FafGameFiles.md#fafgamefiles_installmod) | Downloads and installs an add-on featured mod's latest files alongside the loaded FAF game files (FafGameFiles_State).<br><sub>Arguments: `mod: string` · Returns: `bool`, `string`</sub> | next release |
| [`FafGameFiles_Prepare`](lua/FafGameFiles.md#fafgamefiles_prepare) | Readies FAF's game files of that version (FafGameFiles_State).<br><sub>Arguments: `mod: string`, `version: number`, `modVersion: number` · Returns: `boolean`</sub> | 2026.11.016 |
| [`FafGameFiles_ReplayVersion`](lua/FafGameFiles.md#fafgamefiles_replayversion) | A replay's featured mod and game version.<br><sub>Arguments: `path: string` · Returns: `info: table`, `why: string`</sub> | 2026.11.016 |
| [`FafGameFiles_State`](lua/FafGameFiles.md#fafgamefiles_state) | The game files download: state, step, message, key, result (init file).<br><sub>Returns: `table`</sub> | 2026.11.016 |
| [`FafGameFiles_Update`](lua/FafGameFiles.md#fafgamefiles_update) | Stages FAF's latest game files for the next start (FafGameFiles_UpdateState).<br><sub>Returns: `ok: boolean`, `why: string`</sub> | 2026.12.001 |
| [`FafGameFiles_UpdateState`](lua/FafGameFiles.md#fafgamefiles_updatestate) | The latest game files check: state, step, message, result ('current &lt;version&gt;' or 'staged &lt;version&gt;'), and this start's apply: applied, applyRefused (log lines).<br><sub>Returns: `table`</sub> | 2026.12.001 |

## `FafLibrary_` functions

| Function | Help | Added |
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

## `FafOnline_` functions

| Function | Help | Added |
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

## `Griff_` functions

| Function | Help | Added |
|---|---|---|
| [`Griff_Answer`](lua/Griff.md#griff_answer) | griff.lua's answer to the engine's question<br><sub>Arguments: `answer: number`</sub> | 2026.12.004 |
| [`Griff_Box`](lua/Griff.md#griff_box) | The selection's units on the screen, for Griff's handle, and the map's view; count 0: nothing is selected<br><sub>Arguments: `count: number`, `middleX: number`, `middleY: number`, `left: number`, `top: number`, `right: number`, `bottom: number`, `viewLeft: number`, `viewTop: number`, `viewRight: number`, `viewBottom: number`</sub> | 2026.12.004 |
| [`Griff_Draft`](lua/Griff.md#griff_draft) | Griff's draft opens with this building, or takes it for its next plans<br><sub>Arguments: `blueprintId: string`</sub> | 2026.12.004 |
| [`Griff_DraftEnd`](lua/Griff.md#griff_draftend) | Griff's empty draft ends, as an order mode is armed | 2026.12.004 |
| [`Griff_DraftPlans`](lua/Griff.md#griff_draftplans) | How many plans Griff's draft holds; -1 without a draft<br><sub>Returns: `number`</sub> | 2026.12.004 |
| [`Griff_DraftRefused`](lua/Griff.md#griff_draftrefused) | An order mode was refused while the draft has plans: a hint asks for its tick or cross first | 2026.12.004 |
| [`Griff_Ended`](lua/Griff.md#griff_ended) | Griff's game is over: what it set of FAF's goes back | 2026.12.004 |
| [`Griff_Escapes`](lua/Griff.md#griff_escapes) | Whether Griff's Esc, the cross, shows: the draft, an armed command mode or the selection to put away<br><sub>Returns: `boolean`</sub> | 2026.12.004 |
| `Griff_Frame` | A frame of the session's UI, for Griff's work after its paint |  |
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

## `IN_` functions

| Function | Help | Added |
|---|---|---|
| `IN_AddKeyMapTable` | Add a set of key mappings<br><sub>Arguments: `keyMapTable: table<string, string>`</sub> |  |
| `IN_ClearKeyMap` | Clears all key mappings |  |
| `IN_RemoveKeyMapTable` | Removes the keys from the key map<br><sub>Arguments: `keyMapTable: table<string, string>`</sub> |  |

## `ScfaDisk_` functions

| Function | Help | Added |
|---|---|---|
| `ScfaDisk_FileInfo` | The engine's DiskGetFileInfo, never cached.<br><sub>Arguments: `path` · Returns: `FileInfo\|false`</sub> |  |

## `ScfaLibrary_` functions

| Function | Help | Added |
|---|---|---|
| [`ScfaLibrary_HasMap`](lua/ScfaLibrary.md#scfalibrary_hasmap) | Whether the game can see the map's files.<br><sub>Arguments: `folder: string` · Returns: `boolean`</sub> | 2026.12.005 |

## `ScfaLogs_` functions

| Function | Help | Added |
|---|---|---|
| [`ScfaLogs_Share`](lua/ScfaLogs.md#scfalogs_share) | The game's logs to the system's share sheet (Android), for a bug report.<br><sub>Returns: `ok: boolean`, `why: string`</sub> | 2026.12.004 |

## `ScfaNet_` functions

| Function | Help | Added |
|---|---|---|
| [`ScfaNet_Graph`](lua/ScfaNet.md#scfanet_graph) | The net graph's numbers now: net_Graph's level, and the lockstep driver's beats and waits or a server game's view buffer, lanes and prediction.<br><sub>Returns: `table`</sub> | 2026.12.005 |
| [`ScfaNet_Links`](lua/ScfaNet.md#scfanet_links) | How this game's players are linked: the session's mode, who runs the links, and each link's numbers.<br><sub>Returns: `table`</sub> | 2026.12.001 |
| [`ScfaNet_PeerStyle`](lua/ScfaNet.md#scfanet_peerstyle) | A lobby player's own name colour (rrggbb), or nil.<br><sub>Arguments: `id: string` · Returns: `string`</sub> | 2026.12.001 |
| [`ScfaNet_ReconnectPeer`](lua/ScfaNet.md#scfanet_reconnectpeer) | Request a reconnect for one native link using its text ID from ScfaNet_Links.<br><sub>Arguments: `id: string` · Returns: `boolean`</sub> | 2026.12.005 |

## `ScfaPhoneShare_` functions

| Function | Help | Added |
|---|---|---|
| [`ScfaPhoneShare_ApkState`](lua/ScfaPhoneShare.md#scfaphoneshare_apkstate) | {state, path, name, source, error, received, total}.<br><sub>Returns: `table`</sub> | 2026.12.005 |
| [`ScfaPhoneShare_CancelApk`](lua/ScfaPhoneShare.md#scfaphoneshare_cancelapk) | Stops an active APK download, keeping the .part file for resume. | 2026.12.005 |
| [`ScfaPhoneShare_PrepareApk`](lua/ScfaPhoneShare.md#scfaphoneshare_prepareapk) | Finds a local/cached APK or downloads the latest release APK from GitHub.<br><sub>Returns: `boolean`</sub> | 2026.12.005 |
| [`ScfaPhoneShare_Qr`](lua/ScfaPhoneShare.md#scfaphoneshare_qr) | A QR code of the text: {size, rows}, each row a string of # (dark) and . (light); nil and why when it's too long.<br><sub>Arguments: `text: string` · Returns: `code: table`, `why: string`</sub> | 2026.12.004 |
| [`ScfaPhoneShare_Start`](lua/ScfaPhoneShare.md#scfaphoneshare_start) | Shares Forged Alliance's and FAF's game files with the Android app on this network (ScfaPhoneShare_State), and the mods in the mounted folders with their list; ScfaPhoneShare_Start('apk') shares only the ready APK. True and the mods it leaves out with why, or false and why not.<br><sub>Arguments: `uiMods: table \| string`, `folders: table` · Returns: `ok: boolean`, `result: table \| string`</sub> | 2026.12.004 |
| [`ScfaPhoneShare_State`](lua/ScfaPhoneShare.md#scfaphoneshare_state) | {running, apkOnly, stopped, port, pin, phone, sent, filesSent, total, files, hasApk, apkSize, apkSent, apkDownloaded, announcing, addresses}.<br><sub>Returns: `table`</sub> | 2026.12.004 |
| [`ScfaPhoneShare_Stop`](lua/ScfaPhoneShare.md#scfaphoneshare_stop) | Stops the share; a transfer under way ends. | 2026.12.004 |

## `ScfaProfile_` functions

| Function | Help | Added |
|---|---|---|
| [`ScfaProfile_Answer`](lua/ScfaProfile.md#scfaprofile_answer) | What became of the last file dialog, once: {chosen=, why=, data=}; nil until then.<br><sub>Returns: `table`</sub> | 2026.12.005 |
| [`ScfaProfile_Export`](lua/ScfaProfile.md#scfaprofile_export) | Asks where to save a profile; ScfaProfile_Answer() says when it is.<br><sub>Arguments: `name: string`, `table: table` · Returns: `ok: boolean`, `why: string`</sub> | 2026.12.005 |
| [`ScfaProfile_Import`](lua/ScfaProfile.md#scfaprofile_import) | Asks for a saved profile; ScfaProfile_Answer() has it then.<br><sub>Returns: `ok: boolean`, `why: string`</sub> | 2026.12.005 |
| [`ScfaProfile_Platform`](lua/ScfaProfile.md#scfaprofile_platform) | 'windows', 'linux', 'macos' or 'android'.<br><sub>Returns: `string`</sub> | 2026.12.005 |

## `ScfaSave_` functions

| Function | Help | Added |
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

## `ScfaSimProbe_` functions

| Function | Help | Added |
|---|---|---|
| [`ScfaSimProbe_Parse`](lua/ScfaSimProbe.md#scfasimprobe_parse) | A probe curve's text as a table (build, cpu, cpus, time, seconds, gcBase, gcPerByte, steps), or nil.<br><sub>Arguments: `text: string` · Returns: `table`</sub> | 2026.12.005 |
| [`ScfaSimProbe_Start`](lua/ScfaSimProbe.md#scfasimprobe_start) | Measures this PC's sim speed in the background.<br><sub>Returns: `boolean`</sub> | 2026.12.005 |
| [`ScfaSimProbe_State`](lua/ScfaSimProbe.md#scfasimprobe_state) | The sim-speed probe: running, step, steps, elapsed, finished, outcome, curve, stale.<br><sub>Returns: `table`</sub> | 2026.12.005 |

## `ScfaSimSpeed_` functions

| Function | Help | Added |
|---|---|---|
| [`ScfaSimSpeed_Busy`](lua/ScfaSimSpeed.md#scfasimspeed_busy) | A sim-speed prediction is being made; ask ScfaSimSpeed_Predict again when it is done.<br><sub>Returns: `boolean`</sub> | 2026.12.005 |
| [`ScfaSimSpeed_NoteGame`](lua/ScfaSimSpeed.md#scfasimspeed_notegame) | The game now starting (players, ai, mapSize, map, simMods), so its end refines this PC's curve.<br><sub>Arguments: `game: table`</sub> | 2026.12.005 |
| [`ScfaSimSpeed_Predict`](lua/ScfaSimSpeed.md#scfasimspeed_predict) | The sim speed the players' probe curves predict for a game (count, curves, players, ai, mapSize, requested, lag), from similar reference games; nil without them.<br><sub>Arguments: `game: table` · Returns: `table`</sub> | 2026.12.005 |

## `ScfaUi_` functions

| Function | Help | Added |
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

## `ScfaUpdate_` functions

| Function | Help | Added |
|---|---|---|
| [`ScfaUpdate_Install`](lua/ScfaUpdate.md#scfaupdate_install) | Installs the staged release once the game ends; restart: start the game again after (quit this one).<br><sub>Arguments: `restart: boolean` · Returns: `ok: boolean`, `why: string`</sub> | 2026.12.001 |
| [`ScfaUpdate_LastResult`](lua/ScfaUpdate.md#scfaupdate_lastresult) | The last install by setup ({tag, ok, message}) once, or nil.<br><sub>Returns: `table`</sub> | 2026.12.001 |
| [`ScfaUpdate_Start`](lua/ScfaUpdate.md#scfaupdate_start) | Downloads and checks a GitHub release for install (ScfaUpdate_State).<br><sub>Arguments: `release: table` · Returns: `boolean`</sub> | 2026.12.001 |
| [`ScfaUpdate_State`](lua/ScfaUpdate.md#scfaupdate_state) | The update download: state, step, message, key (tag), received, total.<br><sub>Returns: `table`</sub> | 2026.12.001 |
| [`ScfaUpdate_System`](lua/ScfaUpdate.md#scfaupdate_system) | This build's package, its folder, canInstall and why not.<br><sub>Returns: `table`</sub> | 2026.12.001 |

## ScriptedDecal

| Function | Help | Added |
|---|---|---|
| `ScriptedDecal:Destroy` | Kill it |  |
| [`ScriptedDecal:SetOrientation`](lua/ScriptedDecal.md#scripteddecalsetorientation) | Set the heading in radians about +y; the decal stays centred on its position<br><sub>Arguments: `heading: number`</sub> | 2026.11.014 |
| `ScriptedDecal:SetPosition` | Set the position based on wolrd coords<br><sub>Arguments: `pos: Vector`</sub> |  |
| `ScriptedDecal:SetPositionByScreen` | Set the position based on screen space mouse coords<br><sub>Arguments: `pos: Vector2`</sub> |  |
| `ScriptedDecal:SetScale` | Scale the text<br><sub>Arguments: `scale: Vector`</sub> |  |
| `ScriptedDecal:SetTexture` | Set the texture and add it to the decal manager<br><sub>Arguments: `tex: string`</sub> |  |

## `Touch_` functions

| Function | Help | Added |
|---|---|---|
| [`Touch_ReadsRightButton`](lua/Touch.md#touch_readsrightbutton) | Whether a control's handler of a click reads the right button (event.Modifiers.Right), so that a finger's rest on the control is a right click also while its tip shows. False for what is no script function. Engine addition (issue #480).<br><sub>Arguments: `handler: function` · Returns: `boolean`</sub> | 2026.12.005 |
| [`Touch_Screen`](lua/Touch.md#touch_screen) | Whether the game takes a touch screen's fingers itself, as on a phone, so that the touch schemes (Touch_SetScheme) apply. Engine addition (issue #480).<br><sub>Returns: `boolean`</sub> | 2026.12.004 |
| [`Touch_SetFingers`](lua/Touch.md#touch_setfingers) | Whether this game's touch screen fingers act as in the menus (a tap clicks, a drag scrolls a list), as for a game shown behind the menus, or as in a game. Outside a game they act as in the menus. Engine addition (issue #480).<br><sub>Arguments: `menu: boolean`</sub> | 2026.12.004 |
| [`Touch_SetHud`](lua/Touch.md#touch_sethud) | The UI factor of the session's HUD, by which the touch scheme Griff sizes its handle. Engine addition (issue #480).<br><sub>Arguments: `factor: number`</sub> | 2026.12.004 |
| [`Touch_SetMenuBoxes`](lua/Touch.md#touch_setmenuboxes) | Screen-pixel boxes of open in-game dialogs and panels whose touch gestures use menu fingers (tap, slider drag, scroll/fling) instead of game fingers.<br><sub>Arguments: `left`, `top`, `right`, `bottom`, `...`</sub> | next release |
| [`Touch_SetScheme`](lua/Touch.md#touch_setscheme) | How a touch screen's fingers play from now on: 'griff' (the touch scheme Griff), 'griff_enhanced' (Griff with what is being tried out in it), 'mouse' (a finger as the mouse) or 'off' (SDL's mouse, as on a desktop). Griff's pieces in FAF's UI come with the next game's UI. Engine addition (issue #480).<br><sub>Arguments: `scheme: string`</sub> | 2026.12.004 |
| [`Touch_TipShown`](lua/Touch.md#touch_tipshown) | Whether a hover tip shows, FAF's tooltip or the launcher's tip: one that a finger held on the screen stays after the lift until the next finger comes, and the rest that read it clicks nothing, unless the right click of the tip's control does something of its own (rightClicks). Engine addition (issue #480).<br><sub>Arguments: `shown: boolean`, `rightClicks: boolean`</sub> | 2026.12.005 |

## `UI_` functions

| Function | Help | Added |
|---|---|---|
| `UI_DrawCircle` | Arguments: `pos: Vector`, `size: number`, `color: Color`, `thickness: number` (optional) |  |
| `UI_DrawLine` | Arguments: `position1: Vector`, `position2: Vector`, `color: Color`, `thickness: number` (optional) |  |
| `UI_DrawRect` | Arguments: `pos: Vector`, `size: number`, `color: Color`, `thickness: number` (optional) |  |

## UserUnit

| Function | Help | Added |
|---|---|---|
| `UserUnit:AddSelectionSet` | Add a selection set name to a unit<br><sub>Arguments: `string`</sub> |  |
| `UserUnit:CanAttackTarget` | Arguments: `target: UserUnit`, `rangeCheck: boolean` |  |
| [`UserUnit:ClearSelectionBracketPositionOverride`](lua/UserUnit.md#userunitclearselectionbracketpositionoverride) | Clear selection bracket center position override | 2026.11.016 |
| `UserUnit:GetArmy` | Returns the army index<br><sub>Returns: `number`</sub> |  |
| `UserUnit:GetBlueprint` | Returns: `UnitBlueprint` |  |
| `UserUnit:GetBuildRate` | Return current unit build rate<br><sub>Returns: `number`</sub> |  |
| `UserUnit:GetCommandQueue` | Returns table of commands<br><sub>Returns: `UICommandInfo[]`</sub> |  |
| `UserUnit:GetCreator` | Returns the units creator, or nil<br><sub>Returns: `UserUnit \| nil`</sub> |  |
| `UserUnit:GetCustomName` | Get the current custom name, nil if none<br><sub>Returns: `string \| nil`</sub> |  |
| `UserUnit:GetEconData` | Returns a table of economy data<br><sub>Returns: `EconData`</sub> |  |
| `UserUnit:GetEntityId` | Returns: `EntityId` |  |
| `UserUnit:GetFocus` | Returns the unit this unit is currently focused on, or nil<br><sub>Returns: `UserUnit \| nil`</sub> |  |
| `UserUnit:GetFootPrintSize` | Returns: `{SizeX: number, SizeZ: number}` |  |
| `UserUnit:GetFractionComplete` | Returns: `number` |  |
| `UserUnit:GetFuelRatio` | Returns: `number` |  |
| `UserUnit:GetGuardedEntity` | Returns the units guard target, or nil<br><sub>Returns: `UserUnit \| nil`</sub> |  |
| `UserUnit:GetHealth` | Return current health<br><sub>Returns: `number`</sub> |  |
| `UserUnit:GetInterpolatedPosition` | Returns: `Vector` |  |
| `UserUnit:GetMaxHealth` | Return max health<br><sub>Returns: `number`</sub> |  |
| `UserUnit:GetMissileInfo` | Returns a table of the missile info for this unit<br><sub>Returns: `MissileInfo`</sub> |  |
| `UserUnit:GetPosition` | Returns the current world posititon of the unit<br><sub>Returns: `Vector`</sub> |  |
| `UserUnit:GetSelectionSets` | Get table of all selection sets unit belongs to<br><sub>Returns: `string[]`</sub> |  |
| `UserUnit:GetShieldRatio` | Returns: `number` |  |
| `UserUnit:GetStat` | Arguments: `name: string`, `defaultVal: number` (optional) · Returns: `{Value: number}` |  |
| `UserUnit:GetUnitId` | Returns: `string` |  |
| `UserUnit:GetWorkProgress` | Returns: `number` |  |
| `UserUnit:HasSelectionSet` | See if a unit belongs to a given selection set<br><sub>Arguments: `selSet: string` · Returns: `boolean`</sub> |  |
| `UserUnit:HasUnloadCommandQueuedUp` | See if this unit already has an unload from transport queued up<br><sub>Returns: `boolean`</sub> |  |
| `UserUnit:IsAutoMode` | Returns: `boolean` |  |
| `UserUnit:IsAutoSurfaceMode` | Returns: `boolean` |  |
| `UserUnit:IsDead` | Return true if the unit has been destroyed<br><sub>Returns: `boolean`</sub> |  |
| `UserUnit:IsIdle` | Return true if the unit is idle<br><sub>Returns: `boolean`</sub> |  |
| `UserUnit:IsInCategory` | Arguments: `category: CategoryName` · Returns: `boolean` |  |
| `UserUnit:IsOverchargePaused` | Return current overcharge paused status<br><sub>Returns: `boolean`</sub> |  |
| `UserUnit:IsRepeatQueue` | Returns: `boolean` |  |
| `UserUnit:IsStunned` | Returns: `boolean` |  |
| `UserUnit:ProcessInfo` | UserUnit:ProcessInfoPair()<br><sub>Arguments: `command: 'SetAutoMode' \| 'SetFireState' \| 'SetAutoSurfaceMode' \| 'SetRepeatQueue' \| 'SetPaused' \| 'CustomName' \| 'ToggleScriptBit' \| 'PlayNoStagingPlatformsVO' \| 'PlayBusyStagingPlatformsVO'`, `value: boolean \| string`</sub> |  |
| `UserUnit:RemoveSelectionSet` | Remove a selection set name from a unit<br><sub>Arguments: `selSet: string`</sub> |  |
| `UserUnit:SetCustomName` | Set a custom name for the unit<br><sub>Arguments: `name: string`</sub> |  |
| [`UserUnit:SetSelectionBracketPositionOverride`](lua/UserUnit.md#userunitsetselectionbracketpositionoverride) | Override selection bracket center position<br><sub>Arguments: `position: Vector`</sub> | 2026.11.016 |
