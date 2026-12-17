-- Engine hook (data/scfa, registered as a hook directory): appended to /lua/options/optionslogic.lua.
--
-- The renderer features the engine registers (src/moho/render/RenderFeatures.cpp: dynamic lights, anti-aliasing, ...) get one Options > Video
-- entry each, for the graphics API that is *running*: a feature the API cannot do has no entry, and the levels and the default are the ones
-- that API offers. The options module may be loaded before the device exists (reading the Graphics API option imports it), so the entries
-- are not added when options.lua loads but each time the options data is asked for, as soon as the engine knows the API; they are added once
-- per API. The level is stored as the key of the chosen state and applied to the feature's console variable. Changing the Graphics API needs
-- a restart, after which the list is built for the new API.
--
-- The Lua blocks of options.lua (and FAF's own file) keep working next to the registry: a feature whose key is already an option of the tab
-- (a block of options.lua, or FAF's file) is left out here, so every option shows once and a profile that stores the key keeps working.
-- Visual preset glue (issue #553). The engine decides the presets, their keys for each entry and every default
-- (src/moho/render/VisualPreset.cpp); the screen only has to show them: picking a preset puts its keys on the entries
-- (they wait for Apply like any change), and changing one of those entries by hand to a key the chosen preset doesn't
-- give shows Custom. Lua can't do this part in the engine: the values on the screen live in the screen's Lua.
local scfaPresetKey = nil      -- the Visual preset entry's key ('scfa_visual_preset'), once the engine listed it
local scfaChosenPreset = nil   -- the preset last picked on the screen (nil: the one the profile holds)
local scfaApplyingPreset = false

function ScfaApplyVisualPreset(name)
    scfaChosenPreset = name
    if name == 'custom' then
        return
    end
    scfaApplyingPreset = true
    for key, item in optionItemMap or {} do
        if item.presetKeys and item.presetKeys[name] ~= nil then
            SetValue(key, item.presetKeys[name], true)
        end
    end
    scfaApplyingPreset = false
end

local function ScfaPresetWatch(item, value)
    if scfaApplyingPreset or not scfaPresetKey then
        return
    end
    local chosen = scfaChosenPreset
    if chosen == nil then
        chosen = (Prefs.GetFromCurrentProfile('options') or {})[scfaPresetKey]
        local presetItem = optionItemMap[scfaPresetKey]
        if chosen == nil and presetItem then
            chosen = presetItem.default
        end
    end
    if chosen ~= 'custom' and item.presetKeys[chosen] ~= value then
        scfaChosenPreset = 'custom'
        SetValue(scfaPresetKey, 'custom', true)
    end
end

-- FAF's "Anti-Aliasing" entry (key antialiasing) is the renderer's multisampling, listed next to the engine's
-- post-process one (fxaa_on): it is named for what it is, and goes where the renderer offers no sample counts (only
-- Direct3D 9 does; GetAntiAliasingOptions is then just Off), like any feature the API cannot do. FAF's Fidelity presets
-- and the engine's startup still set it; those calls are dropped quietly then.
local scfaMsaaKey = 'antialiasing'
local scfaMsaaDropped = false

local function ScfaMsaaEntry(video)
    local getModes = rawget(_G, 'GetAntiAliasingOptions')
    local modes = getModes and getModes() or {}
    for index, item in video.items do
        if item.key == scfaMsaaKey then
            if table.getn(modes) > 1 then
                item.title = 'Multisample anti-aliasing (MSAA)'
            else
                table.remove(video.items, index)
                optionItemMap[scfaMsaaKey] = nil
                scfaMsaaDropped = true
            end
            return
        end
    end
end

-- The Advanced section of Options > Video. The original game's entries (FAF's file) come first, as they were; this
-- engine's graphics additions follow under one header, the Visual preset first, as it sets most of them at once.
-- An addition is a render feature of the registry or an options.lua block marked `advanced`. The registry entries
-- that cost no frames stay with the original ones: each is listed after the entry named here.
local scfaAdvancedTitle = 'Advanced: added by this engine, some lower the frame rate'
local scfaVisualPresetKey = 'scfa_visual_preset'
local scfaBasicFeatures = { fps_limit = 'vsync' }

-- The header in the player's language (the launcher's optionhelp.lua), English when it isn't there.
local function ScfaAdvancedTitle()
    local ok, help = pcall(import, '/scfa/modules/lua/ui/launcher/optionhelp.lua')
    local title = ok and help and help.Header and help.Header('advanced')
    return title or scfaAdvancedTitle
end

-- Global for tests/lua/LuaOptionsAdvancedTests.cpp.
function ScfaGroupAdvanced(video)
    local basic = {}
    local advanced = {}
    for _, item in video.items do
        if item.scfaAdvancedHeader then
            -- the header of an earlier sync: added again below
        elseif (item.renderFeature and not scfaBasicFeatures[item.key]) or item.advanced then
            if item.key == scfaVisualPresetKey then
                table.insert(advanced, 1, item)
            else
                table.insert(advanced, item)
            end
        else
            table.insert(basic, item)
        end
    end
    for key, afterKey in scfaBasicFeatures do
        local moving, from, anchor = nil, nil, nil
        for index, item in basic do
            if item.key == key then
                moving, from = item, index
            end
        end
        if moving then
            table.remove(basic, from)
            for index, item in basic do
                if item.key == afterKey then
                    anchor = index + 1
                end
            end
            table.insert(basic, anchor or (from <= table.getn(basic) and from or table.getn(basic) + 1), moving)
        end
    end
    if table.getn(advanced) > 0 then
        -- FAF's headers carry an empty key and default: the screens store and look items up by key.
        table.insert(basic, { title = ScfaAdvancedTitle(), type = 'header', key = '', default = '',
            scfaAdvancedHeader = true })
        for _, item in advanced do
            table.insert(basic, item)
        end
    end
    video.items = basic
end

-- The device's class (issue #666, src/moho/render/DeviceClass.cpp): low, medium or high. A profile starts on what suits
-- it, so the engine names the options that don't start the same in every class, with the state for each. The
-- registry's entries come with their default; the game's own options (the film and the battle behind the launcher) get
-- theirs here. FAF's GetCurrent stores every default in the profile, where it looks like a choice, so the profile
-- remembers the class it was filled for (scfa_device_class). On a device of another class each option still at the old
-- class's state takes the new one's, and what the player changed stays.
local scfaDevice = nil         -- GetRenderFeatures().device, once the engine knows the graphics card
local scfaDeviceClassField = 'scfa_device_class'

-- A state's key as a profile stores it, from the engine's text.
local function ScfaStoredKey(text)
    if text == 'true' or text == 'false' then
        return text == 'true'
    end
    local number = tonumber(text)
    if number ~= nil and tostring(number) == text then
        return number
    end
    return text
end

local function ScfaClassDefaults()
    for key, states in scfaDevice.options do
        local item = optionItemMap[key]
        if item and not item.renderFeature then
            item.default = ScfaStoredKey(states[scfaDevice.class])
        end
    end
end

local function ScfaFollowDeviceClass(current)
    local filledFor = Prefs.GetFromCurrentProfile(scfaDeviceClassField)
    if filledFor == scfaDevice.class then
        return
    end
    filledFor = filledFor or scfaDevice.olderProfile
    local changed = ''
    for key, states in scfaDevice.options do
        local state = states[scfaDevice.class]
        if states[filledFor] ~= state and tostring(current[key]) == states[filledFor] then
            current[key] = ScfaStoredKey(state)
            changed = changed .. ' ' .. key
        end
    end
    if changed ~= '' then
        LOG('options: filled for a device of the ' .. filledFor .. ' class, this one is ' .. scfaDevice.class
            .. ': changed' .. changed)
    end
    Prefs.SetToCurrentProfile('options', current)
    Prefs.SetToCurrentProfile(scfaDeviceClassField, scfaDevice.class)
    SavePreferences()
end

do
    local baseGetOptionsData = GetOptionsData
    local syncedApi = nil

    function GetOptionsData()
        local data = baseGetOptionsData()
        if GetRenderFeatures then
            -- The profile's options as stored (raw): the engine sets the Visual preset entry's default from them.
            local info = GetRenderFeatures(Prefs.GetFromCurrentProfile('options'))
            local video = data and data.video
            if info.api ~= '' and video and video.items then
                ScfaMsaaEntry(video)
            end
            -- The options of the ray-traced shadows (options.lua marks them requiresRayTracing) are listed wherever the engine has the
            -- commands; they do something only on a device that traces rays, so the others are left out once the device is known.
            if info.api ~= '' and not info.rayTracing then
                local video = data and data.video
                if video and video.items then
                    local kept = {}
                    for _, item in video.items do
                        if item.requiresRayTracing then
                            optionItemMap[item.key] = nil
                        else
                            table.insert(kept, item)
                        end
                    end
                    video.items = kept
                end
            end
            if info.api ~= '' and info.api ~= syncedApi then
                syncedApi = info.api
                local video = data and data.video
                if video and video.items then
                    -- drop the entries of an earlier sync, then add the ones of this API after the Graphics API entry
                    local kept = {}
                    for _, item in video.items do
                        if item.renderFeature then
                            optionItemMap[item.key] = nil
                        else
                            table.insert(kept, item)
                        end
                    end
                    video.items = kept
                    local function PositionAfter(key)
                        for index, item in video.items do
                            if item.key == key then
                                return index + 1
                            end
                        end
                        return nil
                    end
                    -- A feature is listed after the entry it names (a neighbour from FAF's file or another feature,
                    -- which is placed first when it is part of this list too). One that names none, or whose
                    -- neighbour is not on this tab, goes after the Graphics API entry, in the order the features
                    -- were registered, each after the last one placed that way.
                    local fallbackKey = 'graphics_api'
                    local function Place(feature)
                        if not optionItemMap[feature.key] then
                            local position = (feature.after ~= '' and PositionAfter(feature.after))
                            if not position then
                                position = PositionAfter(fallbackKey) or PositionAfter('graphics_api')
                                    or (table.getn(video.items) + 1)
                                fallbackKey = feature.key
                            end
                            -- The value a state sends to the console variable (the level when it names none), and
                            -- the keys a profile stores as numbers (options that existed before the registry). A
                            -- feature with numericKeys has only numbers; otherwise a key that is a whole number
                            -- ("0", "-1" of the ambient occlusion entry, which the old On / Off toggle stored as
                            -- numbers) is a number too, the others stay text.
                            local numeric = feature.numericKeys
                            local function KeyOf(text)
                                if numeric then
                                    return tonumber(text)
                                end
                                local number = tonumber(text)
                                if number ~= nil and tostring(number) == text then
                                    return number
                                end
                                return text
                            end
                            local states = {}
                            local valueOfKey = {}
                            for _, state in feature.states do
                                table.insert(states, { text = state.text, key = KeyOf(state.key) })
                                if state.value ~= '' then
                                    valueOfKey[KeyOf(state.key)] = state.value
                                else
                                    valueOfKey[KeyOf(state.key)] = tostring(state.level)
                                end
                            end
                            local console = feature.console
                            -- A feature stored under a new key (formerKey): a profile that holds nothing under it
                            -- gets the state it held under the former key as the default, unless that state is
                            -- formerKeyDropped (the old default, which the screen saved for every player). Read raw
                            -- (the engine's GetOptions): GetOption falls back on the defaults, which come from here.
                            local default = KeyOf(feature.default)
                            local rawOptions = rawget(_G, 'GetOptions')
                            if feature.formerKey and feature.formerKey ~= '' and rawOptions then
                                if rawOptions(feature.key) == nil then
                                    local former = rawOptions(feature.formerKey)
                                    if former ~= nil and tostring(former) ~= feature.formerKeyDropped
                                        and valueOfKey[KeyOf(tostring(former))] ~= nil then
                                        default = KeyOf(tostring(former))
                                    end
                                end
                            end
                            local item = {
                                title = feature.title,
                                key = feature.key,
                                type = 'toggle',
                                default = default,
                                restart = feature.restart,
                                tip = feature.tip,
                                renderFeature = true,
                                set = function(key, value, startup)
                                    -- a profile written while such a key was text ("0") still selects its state
                                    local send = valueOfKey[value]
                                    if send == nil and type(value) == 'string' and tonumber(value) ~= nil then
                                        send = valueOfKey[tonumber(value)]
                                    end
                                    if console and console ~= '' and send then
                                        ConExecute(console .. ' ' .. send)
                                    end
                                end,
                                custom = { states = states },
                            }
                            if feature.presets then
                                item.presetKeys = {}
                                for name, key in feature.presets do
                                    item.presetKeys[name] = KeyOf(key)
                                end
                                item.update = function(control, value)
                                    ScfaPresetWatch(item, value)
                                end
                            end
                            if feature.visualPreset then
                                scfaPresetKey = feature.key
                                scfaChosenPreset = nil
                                item.update = function(control, value)
                                    ScfaApplyVisualPreset(value)
                                end
                            end
                            table.insert(video.items, position, item)
                            optionItemMap[feature.key] = item
                        end
                    end
                    local pending = info.features
                    while table.getn(pending) > 0 do
                        local waiting = {}
                        for _, feature in pending do
                            local anchorPending = false
                            if feature.after ~= '' and not PositionAfter(feature.after) then
                                for _, other in pending do
                                    if other.key == feature.after and other.key ~= feature.key then
                                        anchorPending = true
                                    end
                                end
                            end
                            if anchorPending then
                                table.insert(waiting, feature)
                            else
                                Place(feature)
                            end
                        end
                        if table.getn(waiting) == table.getn(pending) then
                            -- features that name each other: list them in registration order
                            for _, feature in waiting do
                                Place(feature)
                            end
                            waiting = {}
                        end
                        pending = waiting
                    end
                    -- A Lua block of options.lua whose neighbour is a feature of this list (sun shafts) could not
                    -- find it when options.lua ran and went to the end of the tab; it names that neighbour in
                    -- `follows` and moves next to it now, in the order of the tab.
                    local following = {}
                    for _, item in video.items do
                        if item.follows and not item.renderFeature then
                            table.insert(following, item)
                        end
                    end
                    for _, item in following do
                        local anchor = PositionAfter(item.follows)
                        if anchor then
                            for index, other in video.items do
                                if other == item then
                                    table.remove(video.items, index)
                                    if index < anchor then
                                        anchor = anchor - 1
                                    end
                                    break
                                end
                            end
                            table.insert(video.items, anchor, item)
                        end
                    end
                    ScfaGroupAdvanced(video)
                end
                scfaDevice = info.device
                ScfaClassDefaults()
            end
        end
        return data
    end

    local baseGetCurrent = GetCurrent
    function GetCurrent()
        local current = baseGetCurrent()
        if scfaDevice then
            ScfaFollowDeviceClass(current)
        end
        return current
    end

    local baseSetValue = SetValue
    function SetValue(optionKey, value, skipUpdate)
        if optionKey == scfaMsaaKey then
            GetOptionsData()
            if scfaMsaaDropped then
                return
            end
        end
        return baseSetValue(optionKey, value, skipUpdate)
    end

    local baseSetCustomData = SetCustomData
    function SetCustomData(optionKey, newCustomData, newDefault)
        GetOptionsData()
        if optionKey == scfaMsaaKey and scfaMsaaDropped then
            return
        end
        -- The engine sets some of the game's own entries up itself, each with one default for every device
        -- (SetupFidelitySettings, SetupShadowQualitySettings).
        local states = scfaDevice and scfaDevice.options[optionKey]
        if states then
            newDefault = ScfaStoredKey(states[scfaDevice.class])
        end
        return baseSetCustomData(optionKey, newCustomData, newDefault)
    end
end

-- Issue #566: Alt+Enter (moho::APP_ToggleFullscreen) goes between a window and full screen. Leaving full screen
-- remembers its mode (a resolution or 'borderless'); going back takes it, or Borderless window the first time. With
-- `save` the choice is the profile's Primary Adapter, as the options screen would store it; a mode the command line
-- set (/windowed, /fullscreen, /borderless) is switched for this session only.
function ScfaToggleFullscreen(fullscreen, save)
    local current = Prefs.GetFromCurrentProfile('options') or {}
    local target
    if fullscreen then
        local mode = current.primary_adapter
        if save and type(mode) == 'string' and mode ~= 'windowed' and mode ~= 'overridden' then
            SetPreference('scfa_fullscreen_mode', mode)
        end
        target = 'windowed'
    else
        target = GetPreference('scfa_fullscreen_mode') or 'borderless'
    end
    ConExecute('SC_PrimaryAdapter ' .. target)
    ConExecute('SC_SecondaryAdapter ' .. tostring(target == 'windowed'))
    import('/scfa/modules/lua/ui/windowedmenu.lua').OnPrimaryAdapterChanged(target)
    if save then
        current.primary_adapter = target
        Prefs.SetToCurrentProfile('options', current)
        SavePreferences()
    end
end

-- The Video options go back to what this device starts on, as if the player had pressed Defaults and Apply there. It is
-- for settings that leave no picture to reach them in. The displays stay as they are. /resetgraphics does it at the
-- start; every game gets a new Lua state, whose options are applied as at the start, so the front end's data remembers
-- that it is done. The Android app has it in its icon's menu (Reset graphics), also for a game that runs.
do
    local resetField = 'scfa_graphics_reset'
    local kept = { primary_adapter = true, secondary_adapter = true }
    local baseApply = Apply

    --- Whether it could: the engine names the device's class.
    local function PutBack()
        local data = GetOptionsData()
        if not scfaDevice then
            return false
        end
        local wanted = {}
        for key, value in GetCurrent() do
            wanted[key] = value
        end
        for _, item in data.video.items do
            if item.default ~= nil and not kept[item.key] then
                wanted[item.key] = item.default
            end
        end
        LOG('options: graphics reset, the Video options are back on what a device of the ' .. scfaDevice.class
            .. ' class starts with')
        SetCurrent(wanted)
        return true
    end

    function Apply(startup)
        if startup and HasCommandLineArg and HasCommandLineArg('/resetgraphics') and not GetFrontEndData(resetField)
            and PutBack() then
            SetFrontEndData(resetField, true)
        end
        return baseApply(startup)
    end

    --- In a game that runs, for the engine (CScApp.cpp), when the player comes back from the Android icon's menu.
    function ScfaResetGraphics()
        if PutBack() then
            baseApply()
        end
    end
end
