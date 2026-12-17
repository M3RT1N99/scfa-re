-- Engine hook (data/scfa, mounted by the engine at /scfa and
-- registered as a hook directory): appended to /lua/options/options.lua.
--
-- Adds the renderer choice to the Video tab. The engine reads the option
-- `graphics_api` once, when it creates the device (CScApp::CreateDevice), so a
-- change needs a restart; `restart = true` makes the options screen say so and
-- offer it. `auto` takes the newest renderer that starts (Direct3D 12, Vulkan,
-- Direct3D 11, Direct3D 9). A command-line switch (/d3d9, /d3d11, /d3d12,
-- /vulkan, /D3D10) overrides the option, and a chosen renderer that cannot
-- start falls back to Direct3D 9.
--
-- FAF's own options.lua may carry these entries (issue #327); an entry whose key
-- is already in the tab is left out here, so it shows once, with FAF's text.
--
-- A Video entry of this engine's graphics additions carries `advanced = true`: the options screen lists it
-- under the Advanced header, after the original game's entries, with the render feature registry's entries
-- (optionslogic.lua, ScfaGroupAdvanced).

local function HasOptionKey(items, key)
    for _, item in items do
        if item.key == key then
            return true
        end
    end
    return false
end

do
    local graphicsApi = {
        title = "Graphics API",
        key = 'graphics_api',
        type = 'toggle',
        default = 'auto',
        restart = true,
        tip = "The renderer the game draws with. Automatic uses the newest one this PC can start. "
            .. "Takes effect after a restart; if the chosen renderer cannot start, the game uses Direct3D 9.",
        custom = {
            states = {
                { text = "<LOC OPTIONS_GRAPHICS_API_AUTO>Automatic (newest available)", key = 'auto' },
                { text = "Direct3D 9", key = 'd3d9' },
                { text = "Direct3D 11", key = 'd3d11' },
                { text = "Direct3D 12", key = 'd3d12' },
                { text = "Vulkan", key = 'vulkan' },
            },
        },
    }

    local video = options and options.video
    if video and video.items and not HasOptionKey(video.items, graphicsApi.key) then
        -- After Vertical Sync, with the other display settings; at the end of
        -- the tab when that entry is missing.
        local position = table.getn(video.items) + 1
        for index, item in video.items do
            if item.key == 'vsync' then
                position = index + 1
                break
            end
        end
        table.insert(video.items, position, graphicsApi)
    end
end

-- Issue #566: where and on which card the game draws. Display (key display_monitor): the display full screen and
-- Borderless window go on, applied at once (SC_Display); Automatic keeps the display the window is on. Graphics card
-- (key graphics_adapter): the card the renderer draws on, by name, after a restart; Automatic takes the fastest (a
-- discrete card before an integrated one on Vulkan; on Windows' Direct3D the card Windows gives the game). The engine
-- fills both lists when the renderer has started (moho::SetupDisplayAndCardSettings); the states here are what an
-- options screen shows before that.
do
    local video = options and options.video
    if video and video.items then
        local display = {
            title = "Display",
            key = 'display_monitor',
            type = 'toggle',
            default = 0,
            verify = true,
            set = function(key, value, startup)
                if not startup then
                    ConExecute("SC_Display " .. tostring(value or 0))
                end
            end,
            custom = {
                states = {
                    { text = "Automatic (where the window is)", key = 0 },
                },
            },
        }
        local card = {
            title = "Graphics card",
            key = 'graphics_adapter',
            type = 'toggle',
            default = 'auto',
            restart = true,
            custom = {
                states = {
                    { text = "Automatic (the fastest)", key = 'auto' },
                },
            },
        }
        -- A new profile starts in a borderless window at the display's own resolution, not in FAF's (and retail's)
        -- 1024x768 full screen, which changes the display's mode. The engine sets the same default with the list.
        for _, item in video.items do
            if item.key == 'primary_adapter' then
                item.default = 'borderless'
                local states = item.custom and item.custom.states
                local listed = false
                for _, state in states or {} do
                    listed = listed or state.key == 'borderless'
                end
                if states and not listed then
                    table.insert(states, 1, { text = "Borderless window (desktop resolution)", key = 'borderless' })
                end
                break
            end
        end
        -- Display before Primary Adapter: a change of both moves the game first, then sets the mode there.
        if not HasOptionKey(video.items, display.key) then
            local position = 1
            for index, item in video.items do
                if item.key == 'primary_adapter' then
                    position = index
                    break
                end
            end
            table.insert(video.items, position, display)
        end
        -- The card next to the Graphics API, which also takes a restart.
        if not HasOptionKey(video.items, card.key) then
            local position = table.getn(video.items) + 1
            for index, item in video.items do
                if item.key == 'graphics_api' then
                    position = index + 1
                    break
                end
            end
            table.insert(video.items, position, card)
        end
    end
end

-- The replay viewer's keyframes: saved game states it moves back to. Compressed, in replay_keyframes next to the exe
-- (scfa_replay_keyframes in the temporary folder when the exe's folder can't be written).
do
    local gameplay = options and options.gameplay
    if gameplay and gameplay.items then
        local function Add(item)
            if not HasOptionKey(gameplay.items, item.key) then
                table.insert(gameplay.items, item)
            end
        end
        Add({
            title = "Replay keyframe cache (MB)",
            key = 'replay_keyframe_budget',
            type = 'slider',
            default = 2048,
            tip = "Disk space a replay may use for its saved positions, in the replay_keyframes folder next to the game, or in "
                .. "scfa_replay_keyframes in the system's temporary folder when the game's folder can't be written. "
                .. "Over this, the oldest are thinned out, and moving far back takes longer. Cleared when the next replay starts.",
            set = function(key, value, startup)
                ConExecute("replay_KeyframeMaxMB " .. tostring(value))
            end,
            custom = {
                min = 256,
                max = 16384,
                inc = 256,
            },
        })
        Add({
            title = "Replay keyframe spacing (seconds)",
            key = 'replay_keyframe_spacing',
            type = 'slider',
            default = 30,
            tip = "Game time between a replay's saved positions. Closer ones make moves shorter and use more of the cache. "
                .. "The background preparation takes a new value from the next replay.",
            set = function(key, value, startup)
                ConExecute("replay_KeyframeEvery " .. tostring(math.floor(value) * 10))
            end,
            custom = {
                min = 10,
                max = 300,
                inc = 10,
            },
        })
        Add({
            title = "Replay background preparation",
            key = 'replay_keyframe_prepare',
            type = 'toggle',
            default = 1,
            tip = "A hidden low-priority copy of the game saves positions ahead of a replay you watch, so a first jump forward "
                .. "can load one. Off saves CPU, and jumps forward play through the game instead.",
            set = function(key, value, startup)
                ConExecute("replay_PrepareKeyframes " .. tostring(value))
            end,
            custom = {
                states = {
                    {text = "<LOC _On>", key = 1},
                    {text = "<LOC _Off>", key = 0},
                },
            },
        })
    end
end

-- Transport cargo pre-orders and drop ghosts (ui_TransportPreOrders):
do
    local command = 'ui_TransportPreOrders'
    local function Supported()
        local kind = type(ConTextMatches)
        if kind ~= 'function' and kind ~= 'cfunction' then
            return false
        end
        local ok, matches = pcall(ConTextMatches, command)
        if not ok or type(matches) ~= 'table' then
            return false
        end
        for _, name in ipairs(matches) do
            if name == command then
                return true
            end
        end
        return false
    end

    local gameplay = options and options.gameplay
    if Supported() and gameplay and gameplay.items and not HasOptionKey(gameplay.items, 'transport_preorders') then
        local entry = {
            title = "Transport Cargo Pre-orders",
            key = 'transport_preorders',
            type = 'toggle',
            default = 0,
            tip = "Allow issuing pre-orders and previewing drop ghosts for units inside transports.",
            set = function(key, value, startup)
                -- A missing or malformed preference takes the default (off).
                if value ~= 1 then
                    value = 0
                end
                ConExecute("ui_TransportPreOrders " .. tostring(value))
            end,
            custom = {
                states = {
                    { text = "<LOC _On>", key = 1 },
                    { text = "<LOC _Off>", key = 0 },
                },
            },
        }

        local position = table.getn(gameplay.items) + 1
        for index, item in ipairs(gameplay.items) do
            if item.key == 'assist_to_upgrade' or item.title == '<LOC OPTIONS_0323>Commands' then
                position = index + 1
                break
            end
        end
        table.insert(gameplay.items, position, entry)
    end
end

-- Planned factory pre-orders (ui_FactoryPreOrders): off unless the player turns it on.
do
    local command = 'ui_FactoryPreOrders'
    local function Supported()
        local kind = type(ConTextMatches)
        if kind ~= 'function' and kind ~= 'cfunction' then
            return false
        end
        local ok, matches = pcall(ConTextMatches, command)
        if not ok or type(matches) ~= 'table' then
            return false
        end
        for _, name in ipairs(matches) do
            if name == command then
                return true
            end
        end
        return false
    end

    local gameplay = options and options.gameplay
    if Supported() and gameplay and gameplay.items and not HasOptionKey(gameplay.items, 'factory_preorders') then
        local entry = {
            title = "Planned Factory Pre-orders",
            key = 'factory_preorders',
            type = 'toggle',
            default = 0,
            tip = "Select a factory an engineer is ordered to build before it is started, and give it build orders, "
                .. "a rally point and repeat. They are sent to the factory when its construction starts.",
            set = function(key, value, startup)
                -- A missing or malformed preference takes the default (off).
                if value ~= 1 then
                    value = 0
                end
                ConExecute("ui_FactoryPreOrders " .. tostring(value))
            end,
            custom = {
                states = {
                    { text = "<LOC _On>", key = 1 },
                    { text = "<LOC _Off>", key = 0 },
                },
            },
        }

        local position = table.getn(gameplay.items) + 1
        for index, item in ipairs(gameplay.items) do
            if item.key == 'transport_preorders' or item.key == 'assist_to_upgrade' then
                position = index + 1
                break
            end
        end
        table.insert(gameplay.items, position, entry)
    end
end

-- Queue editing from the game view (ui_QueueReorder, ui_QueueTakeFirstKeepsRest): client-only,
-- sent as ordinary orders. Older executables have neither command, so neither option is shown.
-- Queue editing is off unless the player turns it on, so the game plays like the original by default.
do
    local function Supported(command)
        local kind = type(ConTextMatches)
        if kind ~= 'function' and kind ~= 'cfunction' then
            return false
        end
        local ok, matches = pcall(ConTextMatches, command)
        if not ok or type(matches) ~= 'table' then
            return false
        end
        for _, name in ipairs(matches) do
            if name == command then
                return true
            end
        end
        return false
    end

    local function Toggle(command, key, title, tip, default)
        return {
            title = title,
            key = key,
            type = 'toggle',
            default = default,
            tip = tip,
            set = function(key, value, startup)
                -- A missing or malformed preference takes the default.
                if value ~= 0 and value ~= 1 then
                    value = default
                end
                ConExecute(command .. " " .. tostring(value))
            end,
            custom = {
                states = {
                    { text = "<LOC _On>", key = 1 },
                    { text = "<LOC _Off>", key = 0 },
                },
            },
        }
    end

    local gameplay = options and options.gameplay
    if gameplay and gameplay.items then
        local entries = {}
        if Supported('ui_QueueReorder') and not HasOptionKey(gameplay.items, 'queue_reorder') then
            table.insert(entries, Toggle('ui_QueueReorder', 'queue_reorder', "Queue Editing",
                "Hold Shift and Alt and right-click a queued order to make the selected units do it first. " ..
                "Hold Alt when you drop a dragged order on another one to move it there in the queue. " ..
                "Off while Alt forces attack-move.", 0))
        end
        if Supported('ui_QueueTakeFirstKeepsRest') and not HasOptionKey(gameplay.items, 'queue_take_first_keeps_rest') then
            table.insert(entries, Toggle('ui_QueueTakeFirstKeepsRest', 'queue_take_first_keeps_rest',
                "Queue Editing: Keep Earlier Orders",
                "On: an order done first goes to the front and the units keep the orders that were before it. " ..
                "Off: those units drop the orders that were before it.", 1))
        end

        local position = table.getn(gameplay.items) + 1
        for index, item in ipairs(gameplay.items) do
            if item.key == 'transport_preorders' or item.key == 'assist_to_upgrade' then
                position = index + 1
                if item.key == 'transport_preorders' then
                    break
                end
            end
        end
        for offset, entry in ipairs(entries) do
            table.insert(gameplay.items, position + offset - 1, entry)
        end
    end
end


-- Local rendering only. Older executables must neither show this option nor
-- receive an unknown command when preferences are applied at startup.
do
    local command = 'ren_SplatBudgetTier'
    local function Supported()
        -- The engine's Lua reports C functions as 'cfunction'.
        local kind = type(ConTextMatches)
        if kind ~= 'function' and kind ~= 'cfunction' then
            return false
        end
        local ok, matches = pcall(ConTextMatches, command)
        if not ok or type(matches) ~= 'table' then
            return false
        end
        for _, name in ipairs(matches) do
            if name == command then
                return true
            end
        end
        return false
    end

    local video = options and options.video
    if video and video.items and Supported() then
        local position = table.getn(video.items) + 1
        local present = false
        for index, item in ipairs(video.items) do
            if item.key == 'splat_budget_tier' then
                present = true
            elseif item.key == 'fidelity' then
                position = index + 1
            end
        end
        if not present then
            table.insert(video.items, position, {
                title = 'Ground splat limit',
                key = 'splat_budget_tier',
                advanced = true,
                type = 'toggle',
                default = 0,
                set = function(key, value, startup)
                    if not Supported() then
                        return
                    end
                    -- Do not concatenate unvalidated preference text into a command.
                    if value ~= 0 and value ~= 1 and value ~= 2 and value ~= 3 then
                        value = 0
                    end
                    ConExecute(command .. ' ' .. tostring(value))
                end,
                custom = {
                    states = {
                        { text = 'Original', key = 0 },
                        { text = 'Enhanced (about 4x)', key = 1 },
                        { text = 'Very high (about 10x)', key = 2 },
                        { text = 'Extreme (about 20x)', key = 3 },
                    },
                },
            })
        end
    end
end

-- Shadow maps up to 4096, for the renderers newer than Direct3D 9. The engine holds Direct3D 9 at 2048 (Shadow::Init).
do
    local video = options and options.video
    if video and video.items then
        for _, item in video.items do
            if item.key == 'shadow_resolution' and item.custom then
                item.custom.max = 4096
                break
            end
        end
    end
end

-- Ray-traced shadows (ren_RayTracedShadows) and ray-traced ambient occlusion (ren_RayAo), on Direct3D 12 and Vulkan
-- devices that can trace rays. Shown only by an engine that has the commands, as the others.
-- Ray-traced shadows, the ray-traced ambient light and the explosion and weapon lights are off until the player turns
-- them on. Their keys changed when the default went from on to off: the options screen saves every value, defaults
-- too, so the old keys hold 1 for everyone who ran a build that had them on.
do
    local function Supported(command)
        -- The engine's Lua reports C functions as 'cfunction'.
        local kind = type(ConTextMatches)
        if kind ~= 'function' and kind ~= 'cfunction' then
            return false
        end
        local ok, matches = pcall(ConTextMatches, command)
        if not ok or type(matches) ~= 'table' then
            return false
        end
        for _, name in ipairs(matches) do
            if name == command then
                return true
            end
        end
        return false
    end

    local video = options and options.video
    if video and video.items and Supported('ren_RayTracedShadows') then
        local position = table.getn(video.items) + 1
        for index, item in ipairs(video.items) do
            if item.key == 'shadow_cascades' or item.key == 'shadow_resolution' then
                position = index + 1
            end
        end
        table.insert(video.items, position, {
            title = 'Ray-traced shadows',
            key = 'ray_traced_shadows_optin',
            advanced = true,
            requiresRayTracing = true,
            type = 'toggle',
            default = 0,
            tip = 'Experimental. Sun shadows of the ground, units and buildings traced by ray instead of read from the shadow map: '
                .. 'no map resolution, and hills shade the ground, within the range the shadow map covers. Needs a graphics card '
                .. 'that can trace rays, on Direct3D 12 or Vulkan; elsewhere the shadow map stays. It replaces Shadow Filtering and '
                .. 'the contact shadows while it is on, and can show dark patches on slopes at low sun.',
            set = function(key, value, startup)
                ConExecute('ren_RayTracedShadows ' .. tostring(value))
            end,
            custom = {
                states = {
                    { text = '<LOC _On>', key = 1 },
                    { text = '<LOC _Off>', key = 0 },
                },
            },
        })
        if Supported('ren_RayAo') then
            table.insert(video.items, position + 1, {
                title = 'Ray-traced ambient light',
                key = 'ray_traced_ao_optin',
                advanced = true,
                requiresRayTracing = true,
                type = 'toggle',
                default = 0,
                tip = 'With ray-traced shadows on: the shading of nooks, the ground around buildings and units '
                    .. 'under each other, traced by ray instead of read from the screen.',
                set = function(key, value, startup)
                    ConExecute('ren_RayAo ' .. tostring(value))
                end,
                custom = {
                    states = {
                        { text = '<LOC _On>', key = 1 },
                        { text = '<LOC _Off>', key = 0 },
                    },
                },
            })
        end
        if Supported('ren_DynamicLights') then
            table.insert(video.items, math.min(position + 3, table.getn(video.items) + 1), {
                title = 'Explosion and weapon lights',
                key = 'dynamic_lights_optin',
                advanced = true,
                type = 'toggle',
                default = 0,
                tip = 'Direct3D 12 and Vulkan: explosions, muzzle flashes, engines, projectiles and beams light the '
                    .. 'ground and the units around them (a simple screen-space version). It does nothing while the '
                    .. '"Dynamic Lights" option is not Off: those lights, with shadows, replace it and the two never run together.',
                set = function(key, value, startup)
                    ConExecute('ren_DynamicLights ' .. tostring(value))
                end,
                custom = {
                    states = {
                        { text = '<LOC _On>', key = 1 },
                        { text = '<LOC _Off>', key = 0 },
                    },
                },
            })
        end
        if Supported('ren_RaySunAngle') then
            table.insert(video.items, math.min(position + 2, table.getn(video.items) + 1), {
                title = 'Soft ray-traced shadows',
                key = 'ray_soft_shadows_optin',
                advanced = true,
                requiresRayTracing = true,
                type = 'toggle',
                default = 0,
                tip = 'With ray-traced shadows on: the sun is a disc, not a point, so shadows are sharp where '
                    .. 'they start and soften further from their caster. Costs several times the hard shadows '
                    .. '(about 10 ms a frame on a Radeon RX 7900 XTX with a few hundred units on screen) and the '
                    .. 'soft edge is grainy.',
                set = function(key, value, startup)
                    ConExecute('ren_RaySunAngle ' .. ((value == 1) and '3' or '0'))
                end,
                custom = {
                    states = {
                        { text = '<LOC _On>', key = 1 },
                        { text = '<LOC _Off>', key = 0 },
                    },
                },
            })
        end
    end
end

-- HDR lighting (ren_Hdr, ren_HdrCurve), on Direct3D 11, 12 and Vulkan: off until the player turns it on.
do
    local function Supported(command)
        -- The engine's Lua reports C functions as 'cfunction'.
        local kind = type(ConTextMatches)
        if kind ~= 'function' and kind ~= 'cfunction' then
            return false
        end
        local ok, matches = pcall(ConTextMatches, command)
        if not ok or type(matches) ~= 'table' then
            return false
        end
        for _, name in ipairs(matches) do
            if name == command then
                return true
            end
        end
        return false
    end

    local video = options and options.video
    if video and video.items and Supported('ren_Hdr') then
        local position = table.getn(video.items) + 1
        for index, item in ipairs(video.items) do
            if item.key == 'atmosphere' then
                position = index + 1
            end
        end
        table.insert(video.items, position, {
            title = 'HDR lighting',
            key = 'hdr',
            advanced = true,
            follows = 'atmosphere',
            type = 'toggle',
            default = 0,
            tip = 'Direct3D 12 and Vulkan: the world is lit with room above white, so explosions, the sun and bright '
                .. 'lights keep their detail. Soft changes only the brightest parts; Film shapes the whole picture like a film camera, '
                .. 'which also shifts the colours of selection brackets and range rings.',
            set = function(key, value, startup)
                local mode = tonumber(value) or 0
                if mode == 2 then
                    ConExecute('ren_HdrCurve 2')
                elseif mode == 1 then
                    ConExecute('ren_HdrCurve 1')
                end
                ConExecute('ren_Hdr ' .. (mode > 0 and '1' or '0'))
            end,
            custom = {
                states = {
                    { text = 'Soft', key = 2 },
                    { text = 'Film', key = 1 },
                    { text = '<LOC _Off>', key = 0 },
                },
            },
        })
    end
end

-- Computed sky and clouds (ren_SkySim, ren_Clouds) on Direct3D 12 and Vulkan, and weather (ren_Weather) on
-- Direct3D 9, 12 and Vulkan: off until the player turns them on.
do
    local function Supported(command)
        -- The engine's Lua reports C functions as 'cfunction'.
        local kind = type(ConTextMatches)
        if kind ~= 'function' and kind ~= 'cfunction' then
            return false
        end
        local ok, matches = pcall(ConTextMatches, command)
        if not ok or type(matches) ~= 'table' then
            return false
        end
        for _, name in ipairs(matches) do
            if name == command then
                return true
            end
        end
        return false
    end

    local video = options and options.video
    if video and video.items and Supported('ren_SkySim') then
        local position = table.getn(video.items) + 1
        for index, item in ipairs(video.items) do
            if item.key == 'hdr' or item.key == 'atmosphere' then
                position = index + 1
            end
        end
        table.insert(video.items, position, {
            title = 'Sky',
            key = 'sky_sim',
            advanced = true,
            follows = 'hdr',
            type = 'toggle',
            default = 0,
            tip = 'Direct3D 12 and Vulkan: a sky lit by the map\'s sun, in the map\'s own colours, with or without '
                .. 'clouds. Clouds show only above the horizon, never over the battlefield.',
            set = function(key, value, startup)
                local mode = tonumber(value) or 0
                ConExecute('ren_Clouds ' .. (mode == 2 and '1' or '0'))
                ConExecute('ren_SkySim ' .. (mode > 0 and '1' or '0'))
            end,
            custom = {
                states = {
                    { text = 'With clouds', key = 2 },
                    { text = 'Clear', key = 1 },
                    { text = 'Classic', key = 0 },
                },
            },
        })
        if Supported('ren_Weather') then
            table.insert(video.items, position + 1, {
                title = 'Weather',
                key = 'weather',
                advanced = true,
                follows = 'sky_sim',
                type = 'toggle',
                default = 0,
                tip = 'Direct3D 9, 12 and Vulkan: rain, snow or a storm on any map, seen only by you. Wet ground and '
                    .. 'snow build up over a minute. Fades out when zoomed far out so units stay easy to see.',
                set = function(key, value, startup)
                    ConExecute('ren_Weather ' .. tostring(tonumber(value) or 0))
                end,
                custom = {
                    states = {
                        { text = 'Rain', key = 1 },
                        { text = 'Snow', key = 2 },
                        { text = 'Storm', key = 3 },
                        { text = '<LOC _Off>', key = 0 },
                    },
                },
            })
        end
    end
end

-- The Visual preset (scfa_visual_preset), water quality, reflections, caustics, simulation and detail (water_quality,
-- water_reflections, water_caustics, water_sim, water_detail) and the sharper near shadows (shadow_cascades) are entries
-- of the render feature registry too (src/moho/render/VisualPresetFeatures.cpp): the engine picks their defaults for
-- the graphics card (issue #553).

-- Texture filtering (texture_anisotropy), anti-aliasing (fxaa_on), temporal anti-aliasing (taa), sharpening
-- (sharpen_level), colour grading (grade_on), the wide glow (bloom_wide_level), the render scale (render_scale), sun
-- shafts and height fog (atmosphere) and the ray-traced bounce light and water reflections (ray_bounce_optin,
-- ray_water_optin) are Options > Video entries of the render feature registry (src/moho/render/ImageQualityFeatures.cpp, optionslogic.lua), which lists each for the graphics
-- API that is running. The ones that were Lua blocks here keep their option keys and number keys, so saved profiles keep working.

-- Ambient occlusion: the entry (key 'ambient_occlusion') is built from the engine's render feature registry
-- (src/moho/render/AmbientOcclusion.cpp, optionslogic.lua) for the graphics API that runs, one option for every
-- occlusion kernel: Off, Standard (ren_Ao's own, the old On), and the GTAO levels Low, Medium and High. The keys of
-- Off ("0") and Standard ("-1") are the values the old On / Off toggle stored.

-- Interface text (ren_MsdfText, ren_MsdfTextMinSize), on every renderer: smooth text from MSDF atlases, smooth text
-- with the small sizes on the original Windows (GDI) glyphs, or the original glyphs everywhere. A mod's own font has
-- no GDI version and keeps its atlas either way. Shown only by an engine that has the commands.
do
    local function Supported(command)
        -- The engine's Lua reports C functions as 'cfunction'.
        local kind = type(ConTextMatches)
        if kind ~= 'function' and kind ~= 'cfunction' then
            return false
        end
        local ok, matches = pcall(ConTextMatches, command)
        if not ok or type(matches) ~= 'table' then
            return false
        end
        for _, name in ipairs(matches) do
            if name == command then
                return true
            end
        end
        return false
    end

    -- FAF's options.lua may carry this entry too (FAForever/fa#7372); then it shows once, with FAF's text.
    local video = options and options.video
    if video and video.items and not HasOptionKey(video.items, 'interface_text')
        and Supported('ren_MsdfText') and Supported('ren_MsdfTextMinSize') then
        -- Option values are levels, so a saved preference never reaches the commands as text.
        -- 13: the GDI glyphs' hinting matters most below about 13 px, where MSDF text is softer and dimmer.
        local modes = {
            [0] = { on = '0', minSize = '1' },
            [1] = { on = '1', minSize = '13' },
            [2] = { on = '1', minSize = '1' },
        }
        table.insert(video.items, {
            title = 'Interface text',
            key = 'interface_text',
            type = 'toggle',
            default = 2,
            tip = 'Smooth draws interface text from distance-field atlases, sharp at any size. Original draws it with '
                .. 'the Windows glyphs, as the original game does. Small text original keeps text with a font size under 13 '
                .. 'on the Windows glyphs.',
            set = function(key, value, startup)
                local mode = modes[value] or modes[2]
                ConExecute('ren_MsdfTextMinSize ' .. mode.minSize)
                ConExecute('ren_MsdfText ' .. mode.on)
            end,
            custom = {
                states = {
                    { text = '<LOC OPTIONS_INTERFACE_TEXT_SMOOTH>Smooth', key = 2 },
                    { text = '<LOC OPTIONS_INTERFACE_TEXT_SMALL_ORIGINAL>Small text original', key = 1 },
                    { text = '<LOC OPTIONS_INTERFACE_TEXT_ORIGINAL>Original', key = 0 },
                },
            },
        })
    end
end

-- FAF's UI Scale controls the HUD. The launcher and lobby have their own layout
-- and text choices. Only the HUD can follow the display after initial setup.
do
    if rawget(_G, 'GetDisplayScale') then
        local UiScale = import('/scfa/modules/lua/ui/uiscale.lua')

        -- A touch screen's steps above 200 %, where FAF's and the text sizes below end.
        local function AddTouchSteps(states)
            for _, step in UiScale.Steps do
                if step > 2 then
                    table.insert(states, { text = step * 100 .. "%", key = step })
                end
            end
        end

        for _, tab in options do
            local items = type(tab) == 'table' and tab.items
            if items then
                for index, item in items do
                    if item.key == 'ui_scale' then
                        item.title = "In-game UI scale"
                        item.restart = nil
                        AddTouchSteps(item.custom.states)
                        item.set = function(key, value, startup)
                            if not startup and type(value) == 'number' then
                                UiScale.OnChosen(value)
                            end
                        end
                        if not HasOptionKey(items, 'ui_scale_auto') then
                            table.insert(items, index + 1, {
                                title = "Match in-game UI to display scale",
                                key = 'ui_scale_auto',
                                type = 'toggle',
                                -- Reset to defaults follows the display; a profile without the setting yet gets
                                -- it from uiscale.lua's StartupScale (on for UI Scale unset or 100 %).
                                default = true,
                                set = function(key, value, startup)
                                    if not startup then
                                        UiScale.OnFollowChosen(value == true)
                                    end
                                end,
                                custom = {
                                    states = {
                                        { text = "<LOC _On>", key = true },
                                        { text = "<LOC _Off>", key = false },
                                    },
                                },
                            })
                        end
                        if not HasOptionKey(items, 'menu_scale') then
                            local textSizes = { { text = "Match menu scale", key = 0 } }
                            for _, percent in ipairs({80, 90, 100, 110, 125, 150, 175, 200}) do
                                table.insert(textSizes, { text = percent .. "%", key = percent / 100 })
                            end
                            AddTouchSteps(textSizes)
                            table.insert(items, index, {
                                title = "Pre-game menu scale",
                                key = 'menu_scale',
                                type = 'toggle',
                                default = 1,
                                set = UiScale.OnMenuChosen,
                                custom = { states = item.custom.states },
                            })
                            table.insert(items, index + 1, {
                                title = "Pre-game text size",
                                key = 'menu_text_scale',
                                type = 'toggle',
                                default = 0,
                                set = UiScale.OnMenuChosen,
                                custom = { states = textSizes },
                            })
                        end
                        break
                    end
                end
            end
        end
    end
end

-- Reduce motion (/scfa/modules/lua/ui/launcher/anim.lua): the launcher's page, dialog, list and hover animations
-- put at their end at once. After the interface scale entries, where the interface's own settings are.
do
    for _, tab in options do
        local items = type(tab) == 'table' and tab.items
        if items and not HasOptionKey(items, 'scfa_reduce_motion') then
            local at = nil
            for index, item in items do
                if item.key == 'ui_scale_auto' or (item.key == 'ui_scale' and not at) then
                    at = index
                end
            end
            if at then
                table.insert(items, at + 1, {
                    title = "Reduce motion",
                    key = 'scfa_reduce_motion',
                    type = 'toggle',
                    default = false,
                    custom = {
                        states = {
                            { text = "<LOC _Off>", key = false },
                            { text = "<LOC _On>", key = true },
                        },
                    },
                })
                break
            end
        end
    end
end

-- Updated UI visuals (/scfa/modules/lua/ui/remaster/remaster.lua): the in-game interface in the remastered look.
-- Off by default; switched on or off during a game or a replay, the interface is laid out again at once. After "Use
-- Factional UI Skin", which also changes how the interface looks.
do
    for _, tab in options do
        local items = type(tab) == 'table' and tab.items
        if items and not HasOptionKey(items, 'scfa_ui_remaster') then
            local at = nil
            for index, item in items do
                if item.key == 'skin_change_on_start' then
                    at = index
                end
            end
            if at then
                table.insert(items, at + 1, {
                    title = "Updated UI visuals",
                    key = 'scfa_ui_remaster',
                    type = 'toggle',
                    default = false,
                    set = function(key, value, startup)
                        import('/scfa/modules/lua/ui/remaster/remaster.lua').OnChosen(value, startup)
                    end,
                    custom = {
                        states = {
                            { text = "<LOC _Off>", key = false },
                            { text = "<LOC _On>", key = true },
                        },
                    },
                })
                break
            end
        end
    end
end

-- Battle behind the launcher (/scfa/modules/lua/ui/launcher/battle.lua): AI armies fight on a small map behind
-- the launcher's pages. Off gives the menu movie back. After Reduce motion.
do
    for _, tab in options do
        local items = type(tab) == 'table' and tab.items
        if items and not HasOptionKey(items, 'scfa_menu_battle') then
            local at = nil
            for index, item in items do
                if item.key == 'scfa_reduce_motion' then
                    at = index
                end
            end
            if at then
                table.insert(items, at + 1, {
                    title = "Battle behind the launcher",
                    key = 'scfa_menu_battle',
                    type = 'toggle',
                    default = true,
                    custom = {
                        states = {
                            { text = "<LOC _On>", key = true },
                            { text = "<LOC _Off>", key = false },
                        },
                    },
                })
                break
            end
        end
    end
end

-- Updates of this engine (/scfa/modules/lua/ui/launcher/updates.lua): on, a new release downloads by itself
-- and installs when the game closes; off, the launcher only says one is out. After the battle behind the launcher.
do
    for _, tab in options do
        local items = type(tab) == 'table' and tab.items
        if items and not HasOptionKey(items, 'scfa_auto_update') then
            local at = nil
            for index, item in items do
                if item.key == 'scfa_menu_battle' then
                    at = index
                end
            end
            if at then
                table.insert(items, at + 1, {
                    title = "Update automatically",
                    key = 'scfa_auto_update',
                    type = 'toggle',
                    default = true,
                    custom = {
                        states = {
                            { text = "<LOC _On>", key = true },
                            { text = "<LOC _Off>", key = false },
                        },
                    },
                })
                break
            end
        end
    end
end

-- The battle's sound (/scfa/modules/lua/ui/launcher/battle.lua): off, the battle behind the launcher is silent
-- (its weapons, explosions, voices and music); on, it plays them. Inserted after the update toggle, which goes
-- under the battle behind the launcher too, so this one ends right under the battle.
do
    for _, tab in options do
        local items = type(tab) == 'table' and tab.items
        if items and not HasOptionKey(items, 'scfa_menu_battle_sound') then
            local at = nil
            for index, item in items do
                if item.key == 'scfa_menu_battle' then
                    at = index
                end
            end
            if at then
                table.insert(items, at + 1, {
                    title = "Battle sound",
                    key = 'scfa_menu_battle_sound',
                    type = 'toggle',
                    default = false,
                    custom = {
                        states = {
                            { text = "<LOC _On>", key = true },
                            { text = "<LOC _Off>", key = false },
                        },
                    },
                })
                break
            end
        end
    end
end

-- Keep these in FAF's per-profile options so Apply, Revert and Defaults work like other controls.
-- The new launcher groups them with the existing menu settings on its own tab.
do
    local items = options.ui and options.ui.items
    local function Toggle(key, title, tip, default)
        if items and not HasOptionKey(items, key) then
            table.insert(items, {
                key = key, title = title, tip = tip, type = 'toggle', default = default,
                custom = { states = {
                    { text = '<LOC _On>', key = true },
                    { text = '<LOC _Off>', key = false },
                } },
            })
        end
    end
    Toggle('scfa_menu_toasts', 'Menu notification pop-ups',
        'Show pop-ups in the corner of the launcher. The bell still keeps notices when this is off.', true)
    if rawget(_G, 'FafOnline_DesktopNotice') then
        Toggle('scfa_menu_desktop', 'Windows notifications',
            'Show alerts when another app has focus. Message text stays in scfa-re. Requires the network tray icon.', true)
    end
    Toggle('scfa_menu_match_sound', 'Match found sound',
        'Play a chime when matchmaking finds a game, even when the launcher is minimised.', true)
    Toggle('scfa_menu_message_notices', 'Private messages and mentions',
        'Notify me about direct messages and chat mentions outside the conversation I am reading.', true)
    Toggle('scfa_menu_party_notices', 'Party invitations',
        'Notify me when someone invites me to join a matchmaking party.', true)
    Toggle('scfa_menu_friend_notices', 'Friend status changes',
        'Notify me when friends come online or go offline.', true)
    Toggle('scfa_menu_ice_debug', 'Auto-open ICE debug panel',
        'Show network connections and the log when a multiplayer lobby opens. Press Ctrl+Shift+F11 to toggle the panel.', false)
    Toggle('scfa_lobby_rotate_invitations', 'Invite players in my game title',
        'While you host in the classic lobby, add a short invitation after your title in the game list, a different one each minute. Your own title comes back before the game starts.', false)
end

-- Discord (issue #561, the engine's Discord status, moho/app/OnlineLauncher.cpp UpdateDiscord): the FAF game the
-- player hosts, waits in or plays shows on their Discord profile, and friends may join an open one from there. Both
-- on unless turned off; after the update toggle.
do
    for _, tab in options do
        local items = type(tab) == 'table' and tab.items
        if items and not HasOptionKey(items, 'scfa_discord_status') then
            local at = nil
            for index, item in items do
                if item.key == 'scfa_auto_update' then
                    at = index
                end
            end
            if at then
                table.insert(items, at + 1, {
                    title = "Show my game in Discord",
                    key = 'scfa_discord_status',
                    type = 'toggle',
                    default = true,
                    custom = {
                        states = {
                            { text = "<LOC _On>", key = true },
                            { text = "<LOC _Off>", key = false },
                        },
                    },
                })
                table.insert(items, at + 2, {
                    title = "Friends may join from Discord",
                    key = 'scfa_discord_join',
                    type = 'toggle',
                    default = true,
                    custom = {
                        states = {
                            { text = "<LOC _On>", key = true },
                            { text = "<LOC _Off>", key = false },
                        },
                    },
                })
                break
            end
        end
    end
end

-- Steam (issue #560, the engine's Steam status, moho/app/SteamStatus.cpp): Steam shows the player in Supreme Commander:
-- Forged Alliance, counts the time played, and its overlay draws over the game. Both on unless turned off; after the
-- Discord toggles. The engine reads them at start (the overlay only then) and the status again each second.
do
    for _, tab in options do
        local items = type(tab) == 'table' and tab.items
        if items and not HasOptionKey(items, 'scfa_steam_status') then
            local at = nil
            for index, item in items do
                if item.key == 'scfa_discord_join' or (not at and item.key == 'scfa_auto_update') then
                    at = index
                end
            end
            if at then
                table.insert(items, at + 1, {
                    title = "Show my game in Steam",
                    key = 'scfa_steam_status',
                    type = 'toggle',
                    default = true,
                    custom = {
                        states = {
                            { text = "<LOC _On>", key = true },
                            { text = "<LOC _Off>", key = false },
                        },
                    },
                })
                table.insert(items, at + 2, {
                    title = "Steam overlay",
                    key = 'scfa_steam_overlay',
                    type = 'toggle',
                    default = true,
                    custom = {
                        states = {
                            { text = "<LOC _On>", key = true },
                            { text = "<LOC _Off>", key = false },
                        },
                    },
                })
                break
            end
        end
    end
end

-- Distant 3D sounds (`snd_DistantSounds`): 3D sounds stay audible at any zoom, still only where the
-- player has explored (`snd_CheckLOS`), fading to the chosen level at a distance; 0 keeps the original.
-- Local audio only. Older executables must neither show this option nor receive an unknown command
-- when preferences are applied at startup.
do
    local command = 'snd_DistantSounds'
    local function Supported()
        local kind = type(ConTextMatches)
        if kind ~= 'function' and kind ~= 'cfunction' then
            return false
        end
        local ok, matches = pcall(ConTextMatches, command)
        if not ok or type(matches) ~= 'table' then
            return false
        end
        for _, name in ipairs(matches) do
            if name == command then
                return true
            end
        end
        return false
    end

    local sound = options and options.sound
    if Supported() and sound and sound.items and not HasOptionKey(sound.items, 'snd_DistantSounds') then
        table.insert(sound.items, {
            title = "<LOC options_distant_sounds_title>Distant 3D Sounds Min Volume",
            tip = "Keeps battle sounds audible when the camera is zoomed out or far away, in areas you have explored. "
                .. "Sounds play at full volume up close and fade to this level at a distance, in place of each sound's own fade. "
                .. "0: the original game's fades, and sounds beyond the camera's range are not played.",
            key = 'snd_DistantSounds',
            type = 'slider',
            default = 0,
            set = function(key, value, startup)
                -- A missing or malformed preference takes the default (off).
                value = tonumber(value) or 0
                if value < 0 or value > 100 then
                    value = 0
                end
                ConExecute(command .. " " .. tostring(value / 100))
            end,
            custom = {
                min = 0,
                max = 100,
                inc = 5,
            },
        })
    end
end

-- Touch screens (issue #480, docs/TOUCH_CONTROLS.md): how the fingers play where the game takes a touch screen's fingers
-- itself (Touch_Screen), first on the Gameplay tab: the touch scheme Griff, a finger as the mouse, or SDL's own mouse of
-- the first finger. A change holds at once; Griff's pieces in FAF's UI come with the next game.
do
    local items = options.gameplay and options.gameplay.items
    if items and not HasOptionKey(items, 'touch_scheme') and rawget(_G, 'Touch_Screen') and Touch_Screen() then
        table.insert(items, 1, {
            title = "Touch controls",
            key = 'touch_scheme',
            type = 'toggle',
            default = 'griff',
            tip = "How the fingers play. Griff: a drag from the handle beside the selection gives it a route, a tap "
                .. "selects or orders, and the rail at the top left has Box and Plus. A finger as the mouse: a tap "
                .. "clicks, a held finger is the right button, two fingers move the camera. Off: the first finger is a "
                .. "plain mouse.",
            set = function(key, value, startup)
                Touch_SetScheme(value)
            end,
            custom = {
                states = {
                    { text = "Griff", key = 'griff' },
                    { text = "A finger as the mouse", key = 'mouse' },
                    { text = "<LOC _Off>", key = 'off' },
                },
            },
        })
    end
end

-- Windowed Menu & Lobby: switches to windowed mode in the launcher, main menu, and lobby,
-- restoring Primary Adapter when a real match starts.
do
    local video = options and options.video
    if video and video.items then
        local adapter
        for _, item in video.items do
            if item.key == 'primary_adapter' and item.set then
                adapter = item
                break
            end
        end
        -- Wrapped after the loop: the game's Lua leaves a loop's locals open at a break, so oldSet, taken inside the
        -- loop, became whatever the next loop put in its place.
        if adapter then
            local oldSet = adapter.set
            adapter.set = function(key, value, startup)
                oldSet(key, value, startup)
                if not startup then
                    import('/scfa/modules/lua/ui/windowedmenu.lua').OnPrimaryAdapterChanged(value)
                end
            end
        end

        if not HasOptionKey(video.items, 'windowed_menu') then
            local position = table.getn(video.items) + 1
            for index, item in video.items do
                if item.key == 'lock_fullscreen_cursor_to_window' then
                    position = index + 1
                    break
                end
            end
            table.insert(video.items, position, {
                title = "Windowed Menu & Lobby",
                key = 'windowed_menu',
                type = 'toggle',
                default = 0,
                tip = "Automatically switches to windowed mode in the menu and lobby, restoring your Primary Adapter display mode when a match starts.",
                set = function(key, value, startup)
                    import('/scfa/modules/lua/ui/windowedmenu.lua').OnOptionSet(value, startup)
                end,
                custom = {
                    states = {
                        { text = "<LOC _Off>", key = 0 },
                        { text = "<LOC _On>", key = 1 },
                    },
                },
            })
        end
    end
end

-- A phone's browser gets the engine's releases (ScfaUpdate_System's `app`): nothing downloads by itself there. Last, as
-- the Discord and Steam options above find their place behind this one.
do
    local system = rawget(_G, 'ScfaUpdate_System') and ScfaUpdate_System()
    for _, tab in system and system.app and options or {} do
        local items = type(tab) == 'table' and tab.items or {}
        for index = table.getn(items), 1, -1 do
            if items[index].key == 'scfa_auto_update' then
                table.remove(items, index)
            end
        end
    end
end
