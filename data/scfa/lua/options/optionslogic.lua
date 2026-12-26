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

-- FAF's own list: the answer to a question while the list below is being made (the end of this file).
local fafGetOptionsData = GetOptionsData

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
    -- a row the chosen preset leaves alone (no value for it) changes freely
    local wanted = item.presetKeys[chosen]
    if chosen ~= 'custom' and wanted ~= nil and wanted ~= value then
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

-- Options > Video, easy to read: first the screen rows (graphics card, display, frame rate, render resolution and
-- the frame rate it holds) and the Graphics preset, which sets everything below it; then every other row under a
-- named group, in the order listed here. A row in no group (a new render feature or an options.lua block marked
-- `advanced`) goes under More. FAF's Fidelity presets row is left out: the Graphics preset sets its rows too
-- (options.lua), so one choice sets them all.
local scfaVisualPresetKey = 'scfa_visual_preset'
local scfaFafPresetKey = 'fidelity_presets'
local scfaFafPresetDropped = false
-- render features that stay with the screen rows, each moved after the row named, in this order
local scfaBasicOrder = { { 'fps_limit', 'vsync' }, { 'render_scale', 'fps_limit' },
    { 'render_scale_fps', 'render_scale' } }
local scfaBasicFeatures = {}
for _, pair in scfaBasicOrder do
    scfaBasicFeatures[pair[1]] = pair[2]
end
local scfaVideoGroups = {
    { name = 'detail', keys = { 'fidelity', 'texture_level', 'texture_anisotropy', 'ground_relief', 'level_of_detail',
        'splat_budget_tier' } },
    { name = 'lighting', keys = { 'modern_lighting', 'hdr', 'hdr_auto_exposure', 'hdr_exposure_level', 'hdr_contrast',
        'ambient_occlusion', 'ray_traced_ao_optin', 'ray_bounce_optin', 'atmosphere' } },
    { name = 'glow', keys = { 'hdr_bloom', 'bloom_render', 'bloom_intensity', 'bloom_wide_level', 'grade_on' } },
    { name = 'effects', keys = { 'dynamic_lights_optin', 'dynlights_quality', 'particle_quality', 'soft_particles',
        'splat_stack', 'wreck_glow', 'hit_marks', 'shield_ripples', 'hidden_units' } },
    { name = 'shadows', keys = { 'shadow_quality', 'shadow_resolution', 'shadow_render_distance', 'shadow_filtering',
        'shadow_cascades', 'hill_shadows', 'cloud_shadows' } },
    { name = 'water', keys = { 'water_quality', 'water_reflections', 'ray_water_optin', 'water_detail',
        'water_caustics', 'water_sim', 'water_sim_foam', 'water_sim_wakes' } },
    { name = 'world', keys = { 'render_skydome', 'sky_sim', 'world_border', 'grass_tufts', 'weather',
        'day_night' } },
    { name = 'image', keys = { 'antialiasing', 'fxaa_on', 'taa', 'sharpen_level', 'render_scale_fast' } },
}
local scfaGroupTitles = {
    screen = 'Screen and performance', detail = 'Detail', lighting = 'Lighting', glow = 'Glow and colour',
    effects = 'Effects', shadows = 'Shadows', water = 'Water', world = 'Sky, grass and weather',
    image = 'Edges and sharpness', more = 'More', glass = 'Glass',
}
-- key -> { group name, rank in the group }
local scfaGroupOf = {}
for _, group in scfaVideoGroups do
    for rank, key in group.keys do
        scfaGroupOf[key] = { group.name, rank }
    end
end

-- A group's header in the player's language (the launcher's optionhelp.lua), English when it isn't there.
local function ScfaGroupTitle(name)
    local ok, help = pcall(import, '/scfa/modules/lua/ui/launcher/optionhelp.lua')
    local title = ok and help and help.Header and help.Header(name)
    return title or scfaGroupTitles[name]
end

-- Global for tests/lua/LuaOptionsAdvancedTests.cpp.
function ScfaGroupAdvanced(video)
    local basic = {}
    local grouped = { more = {} }
    for _, group in scfaVideoGroups do
        grouped[group.name] = {}
    end
    local preset = nil
    for _, item in video.items do
        local group = scfaGroupOf[item.key]
        if item.scfaAdvancedHeader then
            -- a header of an earlier sync: added again below
        elseif item.key == scfaFafPresetKey then
            if optionItemMap then
                optionItemMap[item.key] = nil
            end
            scfaFafPresetDropped = true
        elseif item.key == scfaVisualPresetKey then
            preset = item
        elseif group then
            table.insert(grouped[group[1]], item)
        elseif (item.renderFeature and not scfaBasicFeatures[item.key]) or item.advanced then
            table.insert(grouped.more, item)
        else
            table.insert(basic, item)
        end
    end
    for _, pair in scfaBasicOrder do
        local key, afterKey = pair[1], pair[2]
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
    -- the preset first, as most players need only it; the screen rows under a header of their own after it
    local screen = basic
    basic = {}
    if preset then
        table.insert(basic, preset)
    end
    if preset and table.getn(screen) > 0 then
        table.insert(basic, { title = ScfaGroupTitle('screen'), type = 'header', key = '', default = '',
            scfaAdvancedHeader = true, scfaGroup = 'screen' })
    end
    for _, item in screen do
        table.insert(basic, item)
    end
    local order = {}
    for _, group in scfaVideoGroups do
        table.insert(order, group.name)
    end
    table.insert(order, 'more')
    for _, name in order do
        local rows = grouped[name]
        if name ~= 'more' then
            table.sort(rows, function(a, b) return scfaGroupOf[a.key][2] < scfaGroupOf[b.key][2] end)
        end
        if table.getn(rows) > 0 then
            -- FAF's headers carry an empty key and default: the screens store and look items up by key.
            table.insert(basic, { title = ScfaGroupTitle(name), type = 'header', key = '', default = '',
                scfaAdvancedHeader = true, scfaGroup = name })
            for _, item in rows do
                table.insert(basic, item)
            end
        end
    end
    video.items = basic
end

-- The device's class (issue #666, src/moho/render/DeviceClass.cpp): lowest, low, medium or high. A profile starts on what suits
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

-- Whether a profile filled for the class holds in `value` what the game put there: the class's start now, or the one of an
-- earlier version (DeviceClass.cpp, kFormerStarts).
local function ScfaIsStart(states, class, value)
    value = tostring(value)
    if value == states[class] then
        return true
    end
    for _, former in states.former[class] or {} do
        if value == former then
            return true
        end
    end
    return false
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
        if states[filledFor] ~= state and ScfaIsStart(states, filledFor, current[key]) then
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
            -- The profile's options as stored (raw): the engine sets the Visual preset entry's default from them. Without a
            -- profile there are none, and FAF's Prefs would answer with the options' defaults, which it asks this function for.
            local info = GetRenderFeatures(GetPreference('profile.current') and Prefs.GetFromCurrentProfile('options'))
            local video = data and data.video
            if info.api ~= '' and video and video.items then
                ScfaMsaaEntry(video)
            end
            -- The ray-traced options (options.lua and the registry mark them requiresRayTracing) are listed wherever the engine has the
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
            -- Options marked requiresGpuPasses draw with passes only Direct3D 12 and Vulkan have: left out elsewhere.
            if info.api ~= '' and info.api ~= 'd3d12' and info.api ~= 'vulkan' then
                local video = data and data.video
                if video and video.items then
                    local kept = {}
                    for _, item in video.items do
                        if item.requiresGpuPasses then
                            optionItemMap[item.key] = nil
                        else
                            table.insert(kept, item)
                        end
                    end
                    video.items = kept
                end
            end
            if info.api ~= '' and info.api == syncedApi then
                -- A state can say what it gives in the window as it is now (Render resolution's Default).
                for _, feature in info.features do
                    local item = optionItemMap[feature.key]
                    if item and item.renderFeature and item.custom and item.custom.states then
                        for index, state in feature.states do
                            if item.custom.states[index] then
                                item.custom.states[index].text = state.text
                            end
                        end
                    end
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
                    -- rows of FAF's and of options.lua with preset values (hdr, sky_sim, fidelity, ...): changing one
                    -- by hand shows Custom too
                    for _, row in video.items do
                        if row.presetKeys and not row.renderFeature and not row.scfaPresetWatched then
                            local watched = row
                            local own = row.update -- FAF's rows (fidelity) may have one of their own: it still runs
                            watched.scfaPresetWatched = true
                            watched.update = function(control, value)
                                if own then
                                    own(control, value)
                                end
                                ScfaPresetWatch(watched, value)
                            end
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
        -- FAF's GetCurrent took its copy of the profile before options.lua (and its migration) loaded, and saves that copy
        -- when a key is missing: the engine's opt-in options' old defaults are turned into the new ones here too (#712)
        local ok, changed = pcall(function()
            return import('/scfa/modules/lua/ui/fafstart.lua').MigrateSavedDefaults(current)
        end)
        if ok and changed then
            import('/lua/user/prefs.lua').SetToCurrentProfile('options', current)
            SavePreferences()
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
        -- FAF's quality rows show Custom on its Fidelity presets row, which the Graphics preset replaces
        if optionKey == scfaFafPresetKey and scfaFafPresetDropped then
            return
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
        -- The profile can hold a full-screen mode while the menus are in a window (windowedmenu.lua): that is the one.
        -- Not when the command line set the window (no `save`): the profile's mode was not asked for in this session.
        local mode = current.primary_adapter
        local held = save and type(mode) == 'string' and mode ~= 'windowed' and mode ~= 'overridden'
        target = held and mode or GetPreference('scfa_fullscreen_mode') or 'borderless'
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
    local kept = { primary_adapter = true, secondary_adapter = true, display_monitor = true }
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

-- Added in our engine implementation (issue #729): Interface > Language applies at once in the menus and the launcher
-- (language.lua); in a match FAF's game interface keeps the text it was built with, and a screen over FAF's main menu
-- (a lobby, the replays) can't be built again, so only there does it still ask for a restart. Decided each time the
-- options are listed, which is also when Apply reads them.
do
    local baseGetOptionsData = GetOptionsData

    function GetOptionsData()
        local data = baseGetOptionsData()
        for _, tab in data or {} do
            if type(tab) == 'table' and type(tab.items) == 'table' then
                for _, item in tab.items do
                    if item.key == 'selectedlanguage' then
                        local ok, Language = pcall(import, '/scfa/modules/lua/ui/language.lua')
                        if ok then
                            item.restart = Language.NeedsRestart() or nil
                            item.set = Language.OnChosen
                            -- FAF's options.lua takes the language at its load as the default, for Reset.
                            item.default = rawget(_G, '__language') or item.default
                        end
                    end
                end
            end
        end
        return data
    end
end

-- Added in our engine implementation: the options in the player's language. The rows of Options > Video are named
-- from the launcher's optionhelp.lua (a row whose title the game translates itself, `<LOC ...>`, is left to it; one
-- the game has no string for in this language is not) and so are the group headers. A row without an entry in FAF's
-- tooltip table gets one: FAF's options screen shows only that table, and names a row without an entry "No
-- Description". Its text is read when it is shown: the help in the player's language, else the row's own tip.
local scfaTipRows = {} -- option key -> the row listed last under it (a new sync of the render features makes new rows)
local function ScfaRowTooltip(key)
    return setmetatable({}, {
        __index = function(_, field)
            local item = scfaTipRows[key]
            if not item then
                return nil
            end
            if field == 'title' then
                return item.title
            elseif field == 'description' then
                local ok, help = pcall(import, '/scfa/modules/lua/ui/launcher/optionhelp.lua')
                local known = ok and type(help) == 'table'
                local text = known and help.Translated and help.Translated(item.key) or item.tip
                return text or (known and help.Help and help.Help(item.key)) or ''
            end
        end,
    })
end

-- Whether the game's own strings translate `title`: it carries a `<LOC key>` tag and LOC gives another text for it
-- than the English one after the tag.
local function ScfaGameTranslates(title)
    if string.sub(title, 1, 5) ~= '<LOC ' then
        return false
    end
    local translate = rawget(_G, 'LOC')
    local close = string.find(title, '>', 1, true)
    if not translate or not close then
        return true
    end
    local ok, text = pcall(translate, title)
    return not ok or text ~= string.sub(title, close + 1)
end

-- Global for tests/lua/LuaOptionsAdvancedTests.cpp.
function ScfaTranslateRows(data)
    local okHelp, help = pcall(import, '/scfa/modules/lua/ui/launcher/optionhelp.lua')
    if not okHelp or type(help) ~= 'table' then
        help = {}
    end
    local okTips, tips = pcall(import, '/lua/ui/help/tooltips.lua')
    local tooltips = okTips and type(tips) == 'table' and type(tips.Tooltips) == 'table' and tips.Tooltips or nil
    for _, tab in data or {} do
        if type(tab) == 'table' and type(tab.items) == 'table' then
            for _, item in tab.items do
                if item.scfaAdvancedHeader then
                    item.title = ScfaGroupTitle(item.scfaGroup) or item.title
                elseif type(item.key) == 'string' and item.key ~= '' and type(item.title) == 'string' then
                    local own = help.Title and help.Title(item.key) or nil
                    if own or item.scfaOwnTitle then
                        -- the row's own title is kept: English, and any language without one, shows it again
                        item.scfaOwnTitle = item.scfaOwnTitle or item.title
                        if own and ScfaGameTranslates(item.scfaOwnTitle) then
                            own = nil
                        end
                        item.title = own or item.scfaOwnTitle
                    end
                    local tipKey = 'options_' .. item.key
                    scfaTipRows[item.key] = item
                    if tooltips and rawget(tooltips, tipKey) == nil
                        and (item.tip or (help.Help and help.Help(item.key) ~= '')) then
                        tooltips[tipKey] = ScfaRowTooltip(item.key)
                    end
                end
            end
        end
    end
end

-- Each time the options are listed, so a language chosen in Options shows at the next listing.
do
    local baseGetOptionsData = GetOptionsData

    function GetOptionsData()
        local data = baseGetOptionsData()
        ScfaTranslateRows(data)
        return data
    end
end

-- FAF's Prefs answers with the options' defaults while there is no profile (FAForever/fa#7454), so whatever the blocks
-- above load or ask for can want the options again while they are being listed: FAF's menus read the UI scale as they
-- load. It then gets them as FAF has them, instead of listing them without end.
do
    local baseGetOptionsData = GetOptionsData
    local listing = false

    function GetOptionsData()
        if listing then
            return fafGetOptionsData()
        end
        listing = true
        local ok, data = pcall(baseGetOptionsData)
        listing = false
        if not ok then
            error(data, 0)
        end
        return data
    end
end
