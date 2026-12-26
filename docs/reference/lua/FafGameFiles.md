<!-- Made by tools/docs/lua_api.py from the source and data/lua-api.json: run its `render`, don't edit. -->

# Lua: `FafGameFiles_` functions

7 functions this engine adds or changes. [All of them](../lua-added.md) · [the reference](../README.md)

## FafGameFiles_ApplyNow

```lua
boolean, string FafGameFiles_ApplyNow()
```

*Interface · since 2026.12.001 · [source](../../../src/moho/app/LauncherUpdates.cpp)*

Puts the staged FAF game files into place and mounts them, no restart (no game running); then build the front end again (EngineStartFrontEndUI).

**Returns**

1. `boolean` **ok**: true when it worked
2. `string` **why**: the reason when it did not

## FafGameFiles_InstallMod

```lua
bool, string FafGameFiles_InstallMod( string mod )
```

*Interface · since next release · [source](../../../src/moho/app/LauncherUpdates.cpp)*

Downloads and installs an add-on featured mod's latest files alongside the loaded FAF game files (FafGameFiles_State).

**Arguments**

1. `string` **mod**

**Returns**

1. `bool`
2. `string`

## FafGameFiles_Prepare

```lua
boolean FafGameFiles_Prepare( string mod, number version, number modVersion )
```

*Interface · since 2026.11.016 · [source](../../../src/moho/app/LauncherUpdates.cpp)*

Readies FAF's game files of that version (FafGameFiles_State).

**Arguments**

1. `string` **mod**: the featured mod's name, such as `'faf'`
2. `number` **version**: the game version
3. `number` **modVersion**: the featured mod's own version

**Returns**

1. `boolean`: true when the work started; `FafGameFiles_State` follows it

## FafGameFiles_ReplayVersion

```lua
table, string FafGameFiles_ReplayVersion( string path )
```

*Interface · since 2026.11.016 · [source](../../../src/moho/app/LauncherUpdates.cpp)*

A replay's featured mod and game version.

**Arguments**

1. `string` **path**: a replay's file

**Returns**

1. `table` **info**: `mod`, `loadedMod`, `engine`, `map` and `mapPath`; nil when the replay can't be read
2. `string` **why**: the reason when `info` is nil

## FafGameFiles_State

```lua
table FafGameFiles_State()
```

*Interface · since 2026.11.016 · [source](../../../src/moho/app/LauncherUpdates.cpp)*

The game files download: state, step, message, key, result (init file).

**Returns**

1. `table`: `state`, `step`, `message`, `key` and `result` (the init file to start on)

## FafGameFiles_Update

```lua
boolean, string FafGameFiles_Update()
```

*Interface · since 2026.12.001 · [source](../../../src/moho/app/LauncherUpdates.cpp)*

Stages FAF's latest game files for the next start (FafGameFiles_UpdateState).

**Returns**

1. `boolean` **ok**: true when it worked
2. `string` **why**: the reason when it did not

## FafGameFiles_UpdateState

```lua
table FafGameFiles_UpdateState()
```

*Interface · since 2026.12.001 · [source](../../../src/moho/app/LauncherUpdates.cpp)*

The latest game files check: state, step, message, result ('current <version>' or 'staged <version>'), and this start's apply: applied, applyRefused (log lines).

**Returns**

1. `table`: `state`, `step`, `message`, `result` (`'current <version>'` or `'staged <version>'`), and what this start applied: `applied`, `applyRefused`
