-- Engine hook (data/scfa, mounted by the engine at /scfa and registered
-- as a hook directory): appended to /lua/ui/game/gamemain.lua.
--
-- A replay gets the timeline bar. The engine's own modules lie under /scfa/modules, a
-- path no FAF file has, so they are never taken as hooks of FAF's files. FAF's Lua may
-- carry the timeline itself (issue #327, /lua/ui/game/replay_timeline.lua); its own
-- CreateUI then makes the bar, so this doesn't.

-- Issue #477: in a replay, a pause the pause button didn't ask for (FAF's desync dialog calls
-- SessionRequestPause, so does the chat's /pause) stops only this viewer and never shows up as
-- Sync.PausedBy, the one way the button learns of a pause. The button then showed the other state
-- and each click did the opposite of what it showed. The engine calls OnUserPause for every pause
-- and resume asked on this machine, so in a replay the button follows it. A live game's button
-- follows the sim's pause as before.
local OldOnUserPause = OnUserPause
function OnUserPause(pause)
    OldOnUserPause(pause)
    if not SessionIsReplay() then
        return
    end
    local tabs = import('/lua/ui/game/tabs.lua')
    local controls = rawget(tabs, 'controls')
    if not controls or not controls.tabs or not rawget(tabs, 'OnPause') then
        return
    end
    for _, tab in controls.tabs do
        if tab.Data and tab.Data.pause then
            if tab:IsChecked() ~= (pause and true or false) then
                tabs.OnPause(pause and true or false)
            end
            return
        end
    end
end

if not DiskGetFileInfo('/lua/ui/game/replay_timeline.lua') then
    local OldCreateUI = CreateUI
    function CreateUI(isReplay)
        OldCreateUI(isReplay)
        if isReplay then
            import('/scfa/modules/lua/ui/game/replay_timeline.lua').Create()
        end
    end
end

-- ============================================================================
-- Transport Cargo Holograms Hook
-- ============================================================================

local Holograms = nil
local function GetHolograms()
    if not Holograms then
        local ok, mod = pcall(import, '/scfa/modules/lua/ui/game/transport_holograms.lua')
        if ok and type(mod) == 'table' then
            Holograms = mod
        end
    end
    return Holograms
end

local function OnHologramBeat()
    local holo = GetHolograms()
    if holo then
        local updateFn = rawget(holo, 'Update')
        if updateFn then
            pcall(updateFn)
        end
    end
end

-- Queue editing (ui_QueueReorder) uses Shift+Alt+right-click on an order and Alt at an order's drop.
-- With FAF's "hold Alt to force attack-move" option on, Alt belongs to that order, so queue editing
-- stays off for the game.
local function QueueReorderYieldsAlt()
    local ok, options = pcall(function()
        return import('/lua/user/prefs.lua').GetFieldFromCurrentProfile('options')
    end)
    if not ok or type(options) ~= 'table' then
        return
    end
    local kind = type(ConTextMatches)
    if kind ~= 'function' and kind ~= 'cfunction' then
        return
    end
    local found, matches = pcall(ConTextMatches, 'ui_QueueReorder')
    if not found or type(matches) ~= 'table' or table.getn(matches) == 0 then
        return
    end
    if options.alt_to_force_attack_move == 'On' then
        ConExecute('ui_QueueReorder 0')
        LOG('Queue editing is off: Alt forces attack-move in this profile')
    else
        -- The switch lasts for the process: a game after the Alt option went off follows the queue
        -- editing option again. A profile that never set the option keeps queue editing off.
        ConExecute('ui_QueueReorder ' .. ((options.queue_reorder == 1) and '1' or '0'))
    end
end

local oldCreateUI = CreateUI
function CreateUI(isReplay)
    if oldCreateUI then oldCreateUI(isReplay) end
    QueueReorderYieldsAlt()
    if AddBeatFunction then
        AddBeatFunction(OnHologramBeat)
    elseif rawget(_G, 'AddBeatFunction') then
        rawget(_G, 'AddBeatFunction')(OnHologramBeat)
    end
end

local oldOnSelectionChanged = OnSelectionChanged
function OnSelectionChanged(oldSelection, newSelection, added, removed)
    if newSelection and table.getn(newSelection) > 0 then
        local holo = GetHolograms()
        local regFn = holo and rawget(holo, 'RegisterTransport')
        if regFn then
            for _, u in ipairs(newSelection) do
                if u and u.IsInCategory and u:IsInCategory('TRANSPORTATION') then
                    pcall(regFn, u)
                end
            end
        end
    end
    if oldOnSelectionChanged then
        oldOnSelectionChanged(oldSelection, newSelection, added, removed)
    end
end

-- ============================================================================
-- The launcher's changelog preview (game option ScfaPreview): the overlay that names the two copies, lists what the
-- preview shows, restarts the fight and goes back to the launcher (Esc too).
-- ============================================================================

local previewCreateUI = CreateUI
function CreateUI(isReplay)
    previewCreateUI(isReplay)
    local options = SessionGetScenarioInfo().Options or {}
    if not isReplay and type(options.ScfaPreview) == 'table' then
        local ok, why = pcall(function()
            import('/scfa/modules/lua/ui/game/unitpreview.lua').Open(options.ScfaPreview)
        end)
        if not ok then
            WARN('UNIT PREVIEW: the overlay failed: ' .. tostring(why))
        end
    end
end

-- ============================================================================
-- The launcher's background battle (game option ScfaMenuBattle): no HUD, the launcher over the world
-- (/scfa/modules/lua/ui/launcher/battle.lua).
-- ============================================================================
local function MenuBattle()
    local options = SessionGetScenarioInfo().Options or {}
    return options.ScfaMenuBattle == true or options.ScfaMenuBattle == 'true'
end
--- The battle's HUD hidden (HideGameUI toggles: only while it shows). FAF builds and expands the HUD as the game
--- starts running, and its opening animations show parts again after that, so the battle asks for a few seconds.
--- `again`: each group is hidden even when it is, as a window resize shows panels inside a hidden group (the orders).
function ScfaBattleHideHud(again)
    if not gameUIHidden then
        HideGameUI('on')
        return true
    end
    -- Hidden by the flag, yet an opening animation may have shown a cluster again. The score panel is made after the
    -- flag is set (CreateGameInterface hides the HUD before OnFirstUpdate makes it) with its tab shown, outside both
    -- clusters: the tab stood at the top right of the battle once the launcher faded away to watch it.
    local shown = false
    local score = import('/lua/ui/game/score.lua').controls or {}
    for _, group in { controlClusterGroup, statusClusterGroup, score.collapseArrow, score.bg } do
        if group and (again or not group:IsHidden()) then
            shown = shown or not group:IsHidden()
            group:Hide()
        end
    end
    return shown
end
local battleOnFirstUpdate = OnFirstUpdate
function OnFirstUpdate()
    battleOnFirstUpdate()
    if not SessionIsReplay() and MenuBattle() then
        ScfaBattleHideHud()
        LOG('MENU BATTLE: the HUD is hidden')
    end
end
-- No loading screen for the battle: while it loads (the user Lua state, which started it) the provider builds the
-- launcher where FAF plays its loading movie; when the game's UI comes (the session's state) it skips FAF's "IN
-- TRANSIT" picture and the HUD's opening animations, which would show the HUD again.
local battleCreateWldUIProvider = CreateWldUIProvider
function CreateWldUIProvider()
    local Battle = import('/scfa/modules/lua/ui/launcher/battle.lua')
    import('/scfa/modules/lua/ui/uiscale.lua').BeginScreen(Battle.Loading() or Battle.InBattle())
    battleCreateWldUIProvider()
    local made = provider
    if not made then
        return
    end
    if Battle.Loading() then
        local fafStart = made.StartLoadingDialog
        made.StartLoadingDialog = function(self)
            supressExitDialog = true
            if not Battle.OnLoadingDialog() then
                fafStart(self) -- the launcher failed: FAF's loading screen after all
            end
        end
        made.UpdateLoadingDialog = function(self, elapsedTime)
        end
        return
    end
    local ok, battle = pcall(MenuBattle)
    if ok and battle then
        made.StopLoadingDialog = function(self)
            GetCursor():Show()
        end
    else
        import('/scfa/modules/lua/ui/windowedmenu.lua').RestoreForGame()
    end
end

local battleCreateUI = CreateUI
function CreateUI(isReplay)
    local menuBattle = not isReplay and MenuBattle()
    import('/scfa/modules/lua/ui/uiscale.lua').BeginScreen(menuBattle)
    battleCreateUI(isReplay)
    if menuBattle then
        local ok, why = pcall(function()
            import('/scfa/modules/lua/ui/launcher/battle.lua').OnGameUI()
        end)
        if not ok then
            WARN('MENU BATTLE: ' .. tostring(why))
        end
    else
        -- A game after the battle (a FAF match ends it from the launcher): the volumes it turned down come back.
        local ok, why = pcall(function()
            import('/scfa/modules/lua/ui/launcher/battle.lua').OnOtherGameUI()
        end)
        if not ok then
            WARN('MENU BATTLE: ' .. tostring(why))
        end
    end
end

-- ============================================================================
-- Multiplayer saves (issue #575): the vote panel watches the engine's save vote during a multiplayer game.
-- ============================================================================
local saveVoteCreateUI = CreateUI
function CreateUI(isReplay)
    saveVoteCreateUI(isReplay)
    if not isReplay then
        local ok, why = pcall(function()
            import('/scfa/modules/lua/ui/game/savevote.lua').Start()
        end)
        if not ok then
            WARN('SAVE VOTE: ' .. tostring(why))
        end
    end
end

-- ============================================================================
-- Touch screens (issue #480, docs/TOUCH_CONTROLS.md): each game says whose its fingers are, the menus' for the
-- launcher's background battle, the game's otherwise. The touch scheme Griff follows the game's UI at the HUD's factor:
-- its module reports the selection for Griff's handle each frame and shows Griff's pieces in FAF's UI while a touch
-- screen plays with Griff (Griff_Wanted). A desktop has no touch layer (Touch_Screen), so Griff's module doesn't start
-- there: no frame updates, no command-mode behaviour, no wrapped order calls.
-- ============================================================================
local touchCreateUI = CreateUI
function CreateUI(isReplay)
    local menuBattle = not isReplay and MenuBattle()
    local touchScreen = rawget(_G, 'Touch_Screen') and Touch_Screen()
    if touchScreen and rawget(_G, 'Touch_SetFingers') then
        Touch_SetFingers(menuBattle)
    end
    touchCreateUI(isReplay)
    if menuBattle or not touchScreen or not rawget(_G, 'Griff_Box') then
        return
    end
    local ok, why = pcall(function()
        Touch_SetHud(import('/lua/maui/layouthelpers.lua').GetPixelScaleFactor())
        import('/scfa/modules/lua/ui/griff/griff.lua').Start(GetGameParent())
    end)
    if not ok then
        WARN('Griff: ' .. tostring(why))
    end
end
