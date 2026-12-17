-- scfa-re hook of FAF's lua/ui/lobby/lobby.lua (plan WP17.6): in a lobby a tournament organiser runs on a game server,
-- the screen shows what the organiser set and changes nothing. A player chats, readies up and leaves; nobody kicks,
-- moves, starts the game or changes an option, faction, colour or team. The server drops such requests anyway
-- (src/server/RoomRelay.cpp); this keeps every screen showing the same lobby. The engine sets the global
-- ServerLobbyControl to 'organiser' before the lobby's Lua runs (src/moho/app/ServerRoomUi.cpp); elsewhere it is nil,
-- and this hook does nothing. The engine appends this file to FAF's (SCR_LuaDoFileConcat), so FAF's file-level locals
-- GUI and UpdateGame are in scope here. FAF's Lua errors on reading an undefined global: if a later lobby.lua renames
-- either, the pcalls below leave a warning in the log instead of a broken lobby.
do
    local saidLocked = false
    local function LockLobbyScreen()
        if rawget(_G, 'ServerLobbyControl') ~= 'organiser' or not GUI then
            return
        end
        local disabled = 0
        local function Off(control)
            if control and control.Disable then
                control:Disable()
                disabled = disabled + 1
            end
        end
        Off(GUI.launchGameButton)
        Off(GUI.gameoptionsButton)
        Off(GUI.becomeObserver)
        Off(GUI.AIFillButton)
        Off(GUI.AIClearButton)
        Off(GUI.restrictedUnitsOrPresetsBtn)
        Off(GUI.loadButton)
        -- The observer panel's lobby-changing buttons (lobby.lua: default options, random map, close empty slots, auto
        -- teams, auto balance) and the AI fill choosers. The CPU test, Settings, patch notes, briefing and Exit stay.
        Off(GUI.defaultOptions)
        Off(GUI.randMap)
        Off(GUI.closeEmptySlots)
        Off(GUI.autoTeams)
        Off(GUI.PenguinAutoBalance)
        Off(GUI.AIFillCombo)
        Off(GUI.TeamCountSelector)
        if GUI.slots then
            for _, slot in GUI.slots do
                Off(slot.name)
                Off(slot.faction)
                Off(slot.color)
                Off(slot.team)
            end
        end
        if not saidLocked then
            saidLocked = true
            LOG('scfa-re lobby hook (WP17.6): an organiser runs this lobby; ' .. disabled .. ' controls are read-only')
        end
    end

    local function Lock()
        local locked, why = pcall(LockLobbyScreen)
        if not locked then
            WARN('scfa-re lobby hook (WP17.6): ' .. tostring(why))
        end
    end

    -- The host's HostUtils.RefreshButtonEnabledness turns options, map, teams and launch back on whenever someone's
    -- readiness changes; HostUtils is made when a lobby is, so it's wrapped the first time the lobby refreshes.
    local function WrapHostRefresh()
        if HostUtils and type(HostUtils.RefreshButtonEnabledness) == 'function' and not rawget(HostUtils, 'ScfaLocked') then
            local OriginalRefresh = HostUtils.RefreshButtonEnabledness
            HostUtils.RefreshButtonEnabledness = function(...)
                local result = OriginalRefresh(unpack(arg))
                Lock()
                return result
            end
            rawset(HostUtils, 'ScfaLocked', true)
        end
    end

    local hooked, problem = pcall(function()
        local OriginalUpdateGame = UpdateGame
        if type(OriginalUpdateGame) ~= 'function' then
            error('UpdateGame is not a function here')
        end
        UpdateGame = function(...)
            local result = OriginalUpdateGame(unpack(arg))
            pcall(WrapHostRefresh)
            Lock()
            return result
        end
        -- SetSlotInfo turns a player's own colour, faction and team back on whenever their slot is drawn.
        local OriginalSetSlotInfo = SetSlotInfo
        if type(OriginalSetSlotInfo) == 'function' then
            SetSlotInfo = function(...)
                local result = OriginalSetSlotInfo(unpack(arg))
                Lock()
                return result
            end
        end
    end)
    if not hooked then
        WARN('scfa-re lobby hook (WP17.6) not installed: ' .. tostring(problem))
    end
end

-- An observer's "become a player" button lists the open seats to pick from. FAF's own button sends no seat, and the
-- host gives the first free one; a pick goes out as FAF's seat request (DoSlotBehavior 'occupy').
do
    local function OpenSeats()
        return import('/scfa/modules/lua/ui/room/roomview.lua').OpenSeats(gameInfo, numOpenSlots)
    end
    local function Restoring()
        local Restore = import('/scfa/modules/lua/ui/lobby/restore.lua')
        return Restore.Active and Restore.Active()
    end

    local create = CreateUI
    CreateUI = function(maxPlayers)
        create(maxPlayers)
        -- A game FAF's Java client started over GPGNet says it plays through the client's ICE adapter
        -- (/scfa/modules/lua/ui/lobby/legacy_notice.lua). A moment later, over our lobby screen, which the wrapper
        -- below builds after this one returns.
        if rawget(_G, 'ScfaLegacyAdapterLink') == true then
            local lobbyScreen = GUI
            ForkThread(function()
                WaitSeconds(0.5)
                local noticed, why = pcall(function()
                    import('/scfa/modules/lua/ui/lobby/legacy_notice.lua').Show(lobbyScreen)
                end)
                if not noticed then
                    WARN('scfa-re lobby hook: legacy launch notice: ' .. tostring(why))
                end
            end)
        end
        local screen = GUI
        local button = screen.becomeObserver
        if not button then return end
        local click = button.OnClick
        local function Pick(slot)
            if GUI ~= screen or not IsObserver(localPlayerID) then return end
            -- The roster can change while the list is open.
            for _, open in OpenSeats() do
                if open == slot then
                    DoSlotBehavior(slot, 'occupy')
                    return
                end
            end
        end
        button.OnClick = function(self, ...)
            -- FAF's own request (the host gives any free seat) while the open seats aren't known yet (before FAF's
            -- first slot update for the map) and while a restored game holds empty seats for its saved players.
            if not IsObserver(localPlayerID) or not gameInfo.firstUpdateAvailableSlotsDone or Restoring() then
                return click(self, unpack(arg))
            end
            local items = {}
            local seats = OpenSeats()
            for _, slot in seats do
                table.insert(items, { 'Slot ' .. slot, slot = slot })
            end
            if table.getn(items) == 0 then
                AddChatText('No open player slots.')
                return
            end
            local view = import('/scfa/modules/lua/ui/room/roomview.lua').Current()
            local menu = import('/scfa/modules/lua/ui/launcher/widgets.lua').Dropdown(
                view and not view.classic and view.observe or button, items, function(item) Pick(item.slot) end)
            -- The room view's own test picks from the list as a click on a row would.
            screen.scfaSeatList = { menu = menu, seats = seats, Pick = Pick }
        end
    end
end

--- Engine addition (plan WP2.14): on a game server a launch is a request the server may refuse. FAF's TryLaunch
--- flattens gameInfo (GameInfo.Flatten) and leaves windowed mode before it sends the launch, as a launch in a
--- peer-to-peer lobby always goes ahead. Until the server answers, the lobby keeps running (its ping thread walks
--- gameInfo.PlayerOptions:pairs() every second), so on a game server the host's game info is made whole again as soon
--- as the launch is sent, as a joiner's lobby rebuilds the host's flat game info (GameInfo.CreateGameInfo).
do
    local function RestoreGameInfo()
        if gameInfo and gameInfo.PlayerOptions and gameInfo.PlayerOptions.pairs == nil then
            gameInfo = GameInfo.CreateGameInfo(LobbyComm.maxPlayerSlots, gameInfo)
        end
    end
    local wrapped, problem = pcall(function()
        local launch = TryLaunch
        if type(launch) ~= 'function' then
            error('TryLaunch is not a function here')
        end
        TryLaunch = function(skipNoObserversCheck)
            launch(skipNoObserversCheck)
            if rawget(_G, 'ServerLobbySession') then
                local restored, why = pcall(RestoreGameInfo)
                if not restored then
                    WARN('scfa-re lobby (WP2.14): the game info was not rebuilt after the launch: ' .. tostring(why))
                end
            end
        end
    end)
    if not wrapped then
        WARN('scfa-re lobby (WP2.14): ' .. tostring(problem))
    end

    --- The game server refused the launch (`ELobbySignal::LaunchRefused`, sent to everyone in the lobby): back into the
    --- lobby, in a window when the player chose Windowed Menu & Lobby (the launch left it), and the reason in the chat.
    function ServerLaunchRefused(text)
        local restored, why = pcall(function()
            RestoreGameInfo()
            import('/scfa/modules/lua/ui/windowedmenu.lua').ApplyIfInMenu()
            UpdateGame()
        end)
        if not restored then
            WARN('scfa-re lobby (WP2.14): the lobby was not restored after a refused launch: ' .. tostring(why))
        end
        AddChatText(text)
    end
end

--- Engine addition (instant assist, lobbyoptions.lua): with the game option Instant Assist on, the launch waits until
--- every connected player's engine announced the feature (CLobby.GetPeers `features.InstantAssist`). FAF's TryLaunch
--- sends the launch to everyone before the engine sees it, so the check is here: a player without it would start a
--- game whose sim differs. The engine refuses such a launch too (CMatchLobby::InstantAssistLaunchAllowed).
do
    --- The names of the connected players whose engine didn't announce instant assist, when `options` turn it on.
    function ScfaInstantAssistMissing(options, peers)
        local missing = {}
        if type(options) ~= 'table' or options.FafInstantAssist ~= 'On' then
            return missing
        end
        for _, peer in peers or {} do
            if peer.status == 'Established' and not (type(peer.features) == 'table' and peer.features.InstantAssist) then
                table.insert(missing, tostring(peer.name))
            end
        end
        return missing
    end

    local wrapped, problem = pcall(function()
        local launch = TryLaunch
        if type(launch) ~= 'function' then
            error('TryLaunch is not a function here')
        end
        TryLaunch = function(skipNoObserversCheck)
            local options = gameInfo and gameInfo.GameOptions
            local missing = {}
            if type(options) == 'table' and options.FafInstantAssist == 'On' then
                local peers = lobbyComm and lobbyComm.GetPeers and lobbyComm:GetPeers() or {}
                missing = ScfaInstantAssistMissing(options, peers)
            end
            if table.getn(missing) > 0 then
                AddChatText("Instant Assist is on, and these players' games don't have it " ..
                    "(turn it off to play with them): " .. table.concat(missing, ', '))
                return
            end
            launch(skipNoObserversCheck)
        end
    end)
    if not wrapped then
        WARN('scfa-re lobby (instant assist): ' .. tostring(problem))
    end
end

-- Menu Settings' "Auto-open ICE debug panel": the network panel opens with each multiplayer lobby.
do
    local originalCreateUI = CreateUI
    function CreateUI(maxPlayers)
        originalCreateUI(maxPlayers)
        if singlePlayer then return end
        if GUI.scfaIceDebugApplied then return end
        GUI.scfaIceDebugApplied = true
        -- A manual Ctrl+Shift+F11 change should survive a layout rebuild.
        if Prefs.GetOption('scfa_menu_ice_debug') == true then
            ConExecute('net_ShowPanel 1')
        end
    end
end

--- The classic lobby's row order: humans by rating (unrated after rated), then AI, then open seats, then hidden rows;
--- equal entries keep their slot order. `players` is gameInfo.PlayerOptions, `hidden[slot]` is true for a hidden row.
--- Returns the slot numbers in display order.
function ScfaRatingOrder(players, hidden, count)
    local order = {}
    for slot = 1, count do
        local player = players[slot]
        local group = 4
        if not hidden[slot] then
            if player then
                group = player.Human and 1 or 2
            else
                group = 3
            end
        end
        local rating = player and tonumber(player.PL)
        -- Another player's options come over the network: NaN compares false both ways and breaks table.sort.
        if rating ~= rating then rating = nil end
        table.insert(order, { slot = slot, group = group, rating = rating })
    end
    table.sort(order, function(a, b)
        if a.group ~= b.group then return a.group < b.group end
        if a.group == 1 and a.rating ~= b.rating then
            if not a.rating then return false end
            if not b.rating then return true end
            return a.rating > b.rating
        end
        return a.slot < b.slot
    end)
    local slots = {}
    for position, entry in ipairs(order) do
        slots[position] = entry.slot
    end
    return slots
end

do
    local originalUpdate = UpdateGame
    -- Rows move on screen only: every player keeps the seat, team and start position they had.
    local function SortClassicLobbyRows()
        if not GUI or not GUI.labelGroup or not GUI.slots or not gameInfo or not gameInfo.PlayerOptions then return end
        local count = table.getn(GUI.slots)
        local hidden = {}
        for slot = 1, count do
            hidden[slot] = GUI.slots[slot]:IsHidden()
        end
        local order = ScfaRatingOrder(gameInfo.PlayerOptions, hidden, count)
        local key = ''
        for _, slot in ipairs(order) do
            key = key .. slot .. ','
        end
        -- Kept on the column labels, which each new lobby screen makes again.
        if GUI.labelGroup.scfaRowOrder == key then return end
        GUI.labelGroup.scfaRowOrder = key
        -- FAF's own chain (CreateUI): the first row below the column labels, each next one 3 below the row above, so
        -- the rounding at each step matches FAF's at every UI scale.
        local above = nil
        for _, slot in ipairs(order) do
            local row = GUI.slots[slot]
            if above then
                LayoutHelpers.Below(row, above, 3)
            else
                LayoutHelpers.Below(row, GUI.labelGroup)
            end
            above = row
        end
    end

    -- Only the look of the list: a failure here leaves the rows where they were and the lobby working.
    local saidSortFailed = false
    local function SortRowsSafely()
        local ok, problem = pcall(SortClassicLobbyRows)
        if not ok and not saidSortFailed then
            saidSortFailed = true
            WARN('scfa-re lobby rating order: ' .. tostring(problem))
        end
    end

    -- FAF also redraws individual slots on joins, leaves and seat changes.
    -- Their shared refresh can run midway through a roster update.
    local refreshBeforeRatingSort = refreshObserverList
    refreshObserverList = function()
        refreshBeforeRatingSort()
        local screen = GUI
        if not screen or not screen.uiCreated or screen.ratingSortQueued then return end
        screen.ratingSortQueued = true
        ForkThread(function()
            WaitFrames(1)
            screen.ratingSortQueued = false
            if GUI == screen and screen.uiCreated then SortRowsSafely() end
        end)
    end

    UpdateGame = function(...)
        local result = originalUpdate(unpack(arg))
        SortRowsSafely()
        return result
    end
end

--- Engine addition (in-game launcher plan, WP4): the in-game launcher's own test (SCFA_ONLINE_AUTOTEST, set only by
--- that test) ticks the host's ready box and presses Launch here, as a player would (FAF's TryLaunch wants every human
--- ready, the host too); nothing else calls it. True when it pressed.
--- Test hook (SCFA_SERVER_TEST_LOBBY): this player's Ready ticked in their slot. 'pressed' when it ticked it now,
--- 'ready' when it already was, false without a slot of theirs.
function ScfaTestReady()
    if not (GUI and GUI.slots and gameInfo) then
        return false
    end
    for slot, player in gameInfo.PlayerOptions:pairs() do
        local row = GUI.slots[slot]
        if player.OwnerID == localPlayerID and row and row.ready then
            if player.Ready then
                return 'ready'
            end
            row.ready:SetCheck(true)
            return 'pressed'
        end
    end
    return false
end

function ScfaTestPressLaunch()
    if not (GUI and GUI.launchGameButton and GUI.launchGameButton.OnClick and gameInfo and GUI.slots) then
        return false
    end
    for slot, player in gameInfo.PlayerOptions:pairs() do
        LOG('SERVER LOBBY TEST: slot ' .. tostring(slot) .. ' owner ' .. tostring(player.OwnerID) .. ' country ' ..
            tostring(player.Country))
    end
    for slot, player in gameInfo.PlayerOptions:pairs() do
        local row = GUI.slots[slot]
        if player.OwnerID == localPlayerID and not player.Ready and row and row.ready then
            row.ready:SetCheck(true)
        end
    end
    GUI.launchGameButton.OnClick(GUI.launchGameButton)
    return true
end

--- Each peer's round trip in ms, by peer id as a string: FAF's lobby ping (lobbyComm:GetPeers()) where it has one,
--- else the engine link's (ScfaNet_Links().peers[].rttMs).
function ScfaPeerPings(peers, links)
    local pings = {}
    for _, peer in pairs(peers or {}) do
        if peer.id and peer.ping and peer.ping > 0 then
            pings[tostring(peer.id)] = math.floor(peer.ping)
        end
    end
    for _, link in ipairs(links and links.peers or {}) do
        local id = tostring(link.id)
        if not pings[id] and link.rttMs and link.rttMs >= 0 then
            pings[id] = math.floor(link.rttMs + 0.5)
        end
    end
    return pings
end

--- A classic slot's ping text: '-' for this player, the round trip in ms, '...' until one is measured, '' for an AI
--- or an empty seat.
function ScfaPingText(player, pings, localID)
    if not (player and player.Human) then
        return ''
    end
    if tostring(player.OwnerID) == tostring(localID) then
        return '-'
    end
    local ping = pings[tostring(player.OwnerID)]
    return ping and (ping .. ' ms') or '...'
end

do
    -- Show measured peer latency over the classic lobby's ping bars.
    local function StartClassicPingReadings()
        local header = GUI.labelGroup
        local slots = GUI.slots
        local cells = {}
        for index, loopSlot in ipairs(slots) do
            -- Lua 5.0 keeps one loop variable for every pass: the closure needs its own copy.
            local slot = loopSlot
            local cell = UIUtil.CreateText(slot.pingGroup, '', 13, 'Arial')
            LayoutHelpers.AtCenterIn(cell, slot.pingGroup)
            cell.Depth:Set(function() return slot.pingStatus.Depth() + 2 end)
            cell:SetDropShadow(true)
            cell:DisableHitTest()
            cells[index] = cell
        end
        ForkThread(function()
            while lobbyComm and GUI and GUI.labelGroup == header and not IsDestroyed(header) do
                local pings = ScfaPeerPings(lobbyComm:GetPeers(), rawget(_G, 'ScfaNet_Links') and ScfaNet_Links())
                for index, cell in ipairs(cells) do
                    cell:SetText(ScfaPingText(gameInfo.PlayerOptions[index], pings, localPlayerID))
                end
                WaitSeconds(1)
            end
        end)
    end

    local originalCreateUI = CreateUI
    function CreateUI(maxPlayers)
        originalCreateUI(maxPlayers)
        if not singlePlayer then
            -- A lobby whose slots differ (another FAF version, a UI mod) keeps working without the column.
            local ok, problem = pcall(StartClassicPingReadings)
            if not ok then
                WARN('scfa-re lobby ping column not shown: ' .. tostring(problem))
            end
        end
    end
end

--- Engine addition (in-game launcher, WP5b): scfa-re's lobby screen (/scfa/modules/lua/ui/room/roomview.lua)
--- draws over this lobby. ScfaLobbyApi is all it touches: reads of this file's state and the calls FAF's own
--- controls make, so the lobby's logic, network and host rules stay FAF's. Built after CreateUI; any error leaves
--- FAF's screen showing. Chat lines go to both screens.
do
    local api = {}
    api.GameInfo = function() return gameInfo end
    -- The lobby's connection while it is alive: FAF's ConnectionFailed and Ejected destroy it (its methods go)
    -- before they clear lobbyComm, and the screen may paint in between.
    local function Comm()
        return lobbyComm and lobbyComm.IsHost and lobbyComm or nil
    end
    api.IsHost = function() return Comm() and Comm():IsHost() or false end
    api.HostID = function() return hostID end
    api.LocalPlayerID = function() return localPlayerID end
    api.LocalSlot = function() return localPlayerID and FindSlotForID(localPlayerID) or nil end
    api.IsSinglePlayer = function() return singlePlayer end
    api.GameName = function() return gameName or '' end
    api.NumSlots = function() return numOpenSlots end
    api.GUI = function() return GUI end
    api.IsColorFree = function(index, slot) return IsColorFree(index, slot) end
    api.ShowMapPositions = function(control, scenario) ShowMapPositions(control, scenario) end
    api.ConfigureMapListeners = function(control, scenario) ConfigureMapListeners(control, scenario) end

    --- The slot's menu as FAF's name control has it (SetSlotInfo, ClearSlotInfo): nothing on your own slot.
    api.SlotMenu = function(slot)
        local hostKey = api.IsHost() and 'host' or 'client'
        local player = gameInfo.PlayerOptions[slot]
        if player then
            if player.Human and IsLocallyOwned(slot) then
                return nil
            end
            return GetSlotMenuTables(player.Human and 'player' or 'ai', hostKey, slot)
        end
        local state = 'open'
        if gameInfo.ClosedSlots[slot] and gameInfo.SpawnMex[slot] and gameInfo.AdaptiveMap then
            state = 'closed_spawn_mex'
        elseif gameInfo.ClosedSlots[slot] then
            state = 'closed'
        end
        return GetSlotMenuTables(state, hostKey)
    end
    api.SlotAction = function(slot, key, text) DoSlotBehavior(slot, key, text) end

    --- A new map, as the map dialog's selectBehavior does it for the host (no other option changed).
    api.SetMap = function(scenarioFile)
        if not api.IsHost() then
            return
        end
        local options = {}
        if gameInfo.GameOptions.ScenarioFile and string.lower(scenarioFile) ~= string.lower(gameInfo.GameOptions.ScenarioFile) then
            local scenario = MapUtil.LoadScenario(gameInfo.GameOptions.ScenarioFile)
            if scenario and scenario.options then
                for _, value in scenario.options do
                    gameInfo.GameOptions[value.key] = nil
                end
            end
        end
        options['ScenarioFile'] = scenarioFile
        ClearBadMapFlags()
        HostUtils.UpdateMods()
        SetGameOptions(options)
    end
    api.SetOption = function(key, value)
        if not api.IsHost() then
            return
        end
        SetGameOption(key, value)
        if key == 'AutoTeams' then
            AssignAutoTeams()
        end
    end
    api.Launch = function()
        if GUI.launchGameButton then
            GUI.launchGameButton.OnClick(GUI.launchGameButton)
        end
    end
    api.ToggleReady = function()
        local slot = localPlayerID and FindSlotForID(localPlayerID)
        local row = slot and GUI.slots[slot]
        if row and row.ready then
            row.ready:SetCheck(not gameInfo.PlayerOptions[slot].Ready)
        end
    end
    --- What FAF's chat field does with a line (commands such as /whisper included).
    api.Chat = function(text)
        if GUI.chatEdit and GUI.chatEdit.OnEnterPressed then
            GUI.chatEdit:SetText(text)
            GUI.chatEdit.OnEnterPressed(GUI.chatEdit, text)
            GUI.chatEdit:SetText('')
        end
    end
    --- A player's CPU benchmark (CPU_Benchmarks, the score FAF's slot bar shows; lower is faster), or nil.
    api.Cpu = function(name) return name and CPU_Benchmarks[name] or nil end
    --- The ping to a peer in milliseconds (lobbyComm's peers), or nil.
    api.Ping = function(id)
        if not Comm() or not id then
            return nil
        end
        for _, peer in Comm():GetPeers() do
            if tostring(peer.id) == tostring(id) and peer.ping then
                return math.floor(peer.ping)
            end
        end
        return nil
    end
    --- A peer as the lobby sees it (lobbyComm:GetPeers: id, name, status 'Established' once linked, ping,
    --- establishedPeers), or nil.
    api.Peer = function(id)
        if not Comm() or not id then
            return nil
        end
        for _, peer in Comm():GetPeers() do
            if peer.id == id then
                return peer
            end
        end
        return nil
    end
    --- The sim mods of the game, each a mod table (name, uid...).
    api.GameMods = function() return Mods.GetGameMods(gameInfo.GameMods) or {} end
    --- Every mod on this computer FAF's mod manager lists (Mods.AllSelectableMods: uid -> mod_info).
    api.AllMods = function() return Mods.AllSelectableMods() or {} end
    --- The mods picked for this lobby, game and interface ones (Mods.GetSelectedMods: uid -> true).
    api.SelectedMods = function() return Mods.GetSelectedMods() or {} end
    --- Whether every player in the lobby has mod `uid` (the lists each peer sent, as FAF's mod manager checks).
    api.EveryoneHasMod = function(uid)
        for _, peerMods in availableMods or {} do
            if not peerMods[uid] then
                return false
            end
        end
        return true
    end
    --- Whether a mod needs another that isn't installed (Mods.GetDependencies' `missing`).
    api.ModMissingDependencies = function(uid)
        local ok, dependencies = pcall(Mods.GetDependencies, uid)
        return ok and dependencies and dependencies.missing and true or false
    end
    --- The game's and the player's interface mods as FAF's mod manager hands them over (OnModsChanged: the host's
    --- game mods go to everyone).
    api.SetMods = function(simMods, uiMods)
        OnModsChanged(simMods, uiMods)
    end
    --- The mod manager as FAF opens it: the host picks the game's mods, everyone else sees them and picks UI mods.
    api.OpenMods = function()
        if api.IsHost() then
            import('/lua/ui/lobby/modsmanager.lua').CreateDialog(GUI, true, availableMods, OnModsChanged)
        elseif GUI.gameoptionsButton then
            GUI.gameoptionsButton.OnClick(GUI.gameoptionsButton)
        end
    end
    --- FAF's unit manager: the host changes the restrictions as the map dialog's Unit Manager does (they go out with
    --- SetGameOptions); everyone else sees them, as FAF's client button shows them.
    api.OpenRestrictions = function()
        local unitsManager = import('/lua/ui/lobby/unitsmanager.lua')
        if api.IsHost() then
            unitsManager.CreateDialog(GUI, gameInfo.GameOptions.RestrictedCategories, function(restricted)
                SetGameOptions({ RestrictedCategories = restricted })
            end, function() end, true)
        else
            unitsManager.CreateDialog(GUI, gameInfo.GameOptions.RestrictedCategories, function() end, function() end, false)
        end
    end
    --- FAF's presets dialog (host only).
    api.OpenPresets = function()
        if api.IsHost() and not singlePlayer then
            import('/lua/ui/lobby/presets.lua').CreateUI(GUI)
        end
    end
    --- FAF's own map and options dialog (the host's): every option page, presets and more.
    api.OpenAdvanced = function()
        if api.IsHost() and GUI.gameoptionsButton then
            GUI.gameoptionsButton.OnClick(GUI.gameoptionsButton)
        end
    end
    ScfaLobbyApi = api

    local wrapped, problem = pcall(function()
        local createUI = CreateUI
        if type(createUI) ~= 'function' then
            error('CreateUI is not a function here')
        end
        CreateUI = function(maxPlayers)
            createUI(maxPlayers)
            local ok, why = pcall(function()
                local view = import('/scfa/modules/lua/ui/room/roomview.lua')
                if view.Wanted() then
                    view.Create(api)
                    -- FAF's chat line has the keyboard here, and its Esc (a phone's Back) asks about leaving: the
                    -- dialog or list on top goes first, our screen's or FAF's.
                    local escPressed = GUI.chatEdit.OnEscPressed
                    GUI.chatEdit.OnEscPressed = function(self, text)
                        return import('/scfa/modules/lua/ui/launcher/widgets.lua').CloseNewest()
                            or import('/lua/ui/controls/popups/popup.lua').CloseNewest()
                            or escPressed(self, text)
                    end
                end
            end)
            if not ok then
                WARN('scfa-re lobby: our screen failed to build, FAF\'s shows: ' .. tostring(why))
            end
        end
        -- A lost game (the host left, the connection failed, a kick) is said on our screen when it shows, instead of
        -- FAF's dialog under it; its OK leaves the lobby as FAF's OK does.
        local initLobbyComm = InitLobbyComm
        if type(initLobbyComm) == 'function' then
            InitLobbyComm = function(a, b, c, d, e)
                initLobbyComm(a, b, c, d, e)
                local comm = lobbyComm
                for _, entry in { { 'ConnectionFailed', 'ConnectionFailed' }, { 'Ejected', 'Ejected' } } do
                    local event, stringKey = entry[1], entry[2]
                    local original = comm and comm[event]
                    if original then
                        comm[event] = function(self, reason)
                            original(self, reason)
                            pcall(function()
                                local text = LOCF(Strings[stringKey], Strings[reason] or reason)
                                local view = import('/scfa/modules/lua/ui/room/roomview.lua')
                                if view.OnClosed(text, ReturnToMenu) and GUI.connectionFailedDialog then
                                    GUI.connectionFailedDialog:Destroy()
                                    GUI.connectionFailedDialog = false
                                end
                            end)
                        end
                    end
                end
            end
        end
        local addChatText = AddChatText
        if type(addChatText) == 'function' then
            AddChatText = function(text, playerID, scrollToBottom)
                addChatText(text, playerID, scrollToBottom)
                pcall(function()
                    local name = playerID and FindNameForID(playerID) or nil
                    local color = nil
                    for _, player in gameInfo.PlayerOptions:pairs() do
                        if player.OwnerID == playerID and player.Human then
                            color = gameColors.PlayerColors[player.PlayerColor]
                        end
                    end
                    import('/scfa/modules/lua/ui/room/roomview.lua').OnChat(text, name, color)
                end)
            end
        end
    end)
    if not wrapped then
        WARN('scfa-re lobby: not installed: ' .. tostring(problem))
    end
end

--- Engine addition: a host may let the game's title invite players (Options, Menu Settings, "Invite players in my game
--- title", scfa_lobby_rotate_invitations, off by default). Once a minute the classic lobby's title gets the next
--- invitation after the title the host chose. Each change is one title update to FAF's server, which every client's
--- game list receives, so the rate stays low. The host's own title comes back when the option goes off, when the
--- lobby shows scfa-re's room view, and before a launch, so the game is saved under it. FAF's server keeps the first
--- 128 characters of a title (its game_stats.gameName column), so the host's title is cut to leave room for the
--- invitation. The setting is read on every tick, so turning it on or off in an open lobby takes effect.
do
    local kInvitationSeconds = 60
    local kTitleMaxChars = 128
    ScfaInvitations = { 'Come and join', 'Join us now', 'All welcome' }

    --- The title shown with invitation `index` after the host's title `base`, within FAF's title length.
    function ScfaInvitationTitle(base, index)
        local suffix = ' - ' .. ScfaInvitations[index]
        return string.sub(base, 1, kTitleMaxChars - string.len(suffix)) .. suffix
    end

    local function Enabled()
        return Prefs.GetOption('scfa_lobby_rotate_invitations') == true
    end

    -- The hosted room's rotation: room, base (the host's title), advertised (the title last sent, nil when it is the
    -- host's own), nextIndex, held (a launch was tried: skip one tick).
    local rotation = nil
    -- Set once TryLaunch is wrapped below; without it a game could be saved under an invitation, so none is sent.
    local launchGuarded = false

    local function Publish(r, title)
        gameInfo.GameOptions.Title = title
        GpgNetSend('GameOption', 'Title', title)
        r.room:BroadcastData { Type = 'GameOptions', Options = { Title = title } }
        SetGameTitleText(title)
    end

    -- The host's own title back, while the one shown is still the invitation this sent.
    local function RestoreTitle(r)
        if r.advertised and (gameInfo.GameOptions.Title or '') == r.advertised then
            Publish(r, r.base)
        end
        r.advertised = nil
    end

    local function Tick(r)
        if not (GUI and GUI.uiCreated and GUI.titleText and not IsDestroyed(GUI.titleText)) then
            return
        end
        local title = gameInfo.GameOptions.Title or ''
        if title ~= r.advertised then
            -- Not the invitation sent last: the host's own title (or one they set meanwhile).
            if r.advertised and string.find(title, '[\128-\255]') and not string.find(r.base, '[\128-\255]') then
                -- FAF's server refuses a title that isn't ASCII and keeps the one it had, the invitation: it gets
                -- the host's previous title back, as it would have without invitations.
                GpgNetSend('GameOption', 'Title', r.base)
            end
            r.base = title
            r.advertised = nil
        end
        if r.held then
            r.held = false
            return
        end
        local views = import('/scfa/modules/lua/ui/room/roomview.lua')
        local view = views.Current and views.Current()
        if not launchGuarded or not Enabled() or (view and not view.classic) then
            RestoreTitle(r)
            return
        end
        if r.base == '' then
            -- No title set: FAF's game name, or the room view's match title.
            if gameName and gameName ~= 'GPGNetGame' then r.base = gameName end
            if view and view.match and view.match.title then r.base = view.match.title end
        end
        -- FAF's server would refuse an invitation after a title that isn't ASCII.
        if r.base == '' or r.base == 'GPGNetGame' or string.find(r.base, '[\128-\255]') then
            return
        end
        local nextTitle = ScfaInvitationTitle(r.base, r.nextIndex)
        r.nextIndex = math.mod(r.nextIndex, table.getn(ScfaInvitations)) + 1
        Publish(r, nextTitle)
        r.advertised = nextTitle
    end

    local hostGame = HostGame
    HostGame = function(desiredGameName, scenarioFileName, inSinglePlayer)
        hostGame(desiredGameName, scenarioFileName, inSinglePlayer)
        local room = lobbyComm
        -- On a game server the organiser's title stands (ServerRoomUi.cpp sets ServerLobbySession).
        if not room or inSinglePlayer or rawget(_G, 'ServerLobbySession') then
            return
        end
        local r = { room = room, base = '', nextIndex = 1, held = false }
        rotation = r
        ForkThread(function()
            while true do
                WaitSeconds(kInvitationSeconds)
                if rotation ~= r or lobbyComm ~= room or not room.IsHost or not room:IsHost() then
                    return
                end
                Tick(r)
            end
        end)
    end

    -- FAF's TryLaunch sends the game's options (the title among them) to the players and the server: the host's own
    -- title goes first.
    local wrapped, problem = pcall(function()
        local tryLaunch = TryLaunch
        if type(tryLaunch) ~= 'function' then
            error('TryLaunch is not a function here')
        end
        TryLaunch = function(skipNoObserversCheck)
            local r = rotation
            if r and lobbyComm == r.room and r.advertised then
                RestoreTitle(r)
                r.held = true
            end
            tryLaunch(skipNoObserversCheck)
        end
        launchGuarded = true
    end)
    if not wrapped then
        WARN('scfa-re lobby invitations: off, the title could not be restored before a launch: ' .. tostring(problem))
    end

    -- FAF's presets (presets.lua getPresetFromSettings) save the game's options from GetGameSettings(): a preset saved
    -- while an invitation shows keeps the host's title.
    local getGameSettings = GetGameSettings
    if type(getGameSettings) == 'function' then
        GetGameSettings = function()
            local info = getGameSettings()
            local r = rotation
            if not (r and r.advertised and info and info.GameOptions and info.GameOptions.Title == r.advertised) then
                return info
            end
            local copy = {}
            for key, value in info do
                copy[key] = value
            end
            copy.GameOptions = {}
            for key, value in info.GameOptions do
                copy.GameOptions[key] = value
            end
            copy.GameOptions.Title = r.base
            return copy
        end
    end
end

--- A game the in-game launcher joined on a game server: FAF's "Trying to connect" dialog (CreateLobby) becomes the
--- launcher's waiting window, same size and place as the one since Create game (launcher.lua's ShowServerJoinScreen),
--- so the whole join reads as one window. FAF's lobby closes it as it closes its own (`GUI.connectdialog:Close()`, when
--- the lobby has its state); its Leave does what FAF's Abort did. Elsewhere (FAF's games, a game started without the
--- in-game launcher) nothing changes.
do
    local wrapped, problem = pcall(function()
        local createLobby = CreateLobby
        local returnToMenu = ReturnToMenu
        if type(createLobby) ~= 'function' then
            error('CreateLobby is not a function here')
        end
        CreateLobby = function(protocol, localPort, desiredPlayerName, localPlayerUID, natTraversalProvider, over,
                               exitBehavior, playerHasSupcom)
            createLobby(protocol, localPort, desiredPlayerName, localPlayerUID, natTraversalProvider, over, exitBehavior,
                playerHasSupcom)
            local launcher = rawget(_G, '__modules') and __modules['/scfa/modules/lua/ui/launcher/launcher.lua']
            if not rawget(_G, 'ServerLobbySession') or not launcher or not GUI or not GUI.connectdialog then
                return
            end
            local shown, why = pcall(function()
                local box = launcher.ShowServerJoinScreen(GUI,
                    'Opening the lobby', 'Connected to the game server; the lobby screen loads.',
                    function()
                        returnToMenu(false)
                    end)
                GUI.connectdialog:Close()
                GUI.connectdialog = box
            end)
            if not shown then
                WARN('scfa-re lobby: FAF\'s connect dialog stays: ' .. tostring(why))
            end
        end
    end)
    if not wrapped then
        WARN('scfa-re lobby: no join window: ' .. tostring(problem))
    end
end

--- Engine addition (multiplayer saves, issue #576): a host can restore a multiplayer save in this lobby
--- (/scfa/modules/lua/ui/lobby/restore.lua). Two message types join FAF's own (MessageHandlers), the launch waits until
--- the lobby matches the save, and the save's layout comes back whenever players join or move. ScfaLobbyApi.Restore is
--- what our lobby screen calls (Start, Stop, Describe, List). Names defined in this file live in the lobby module, not
--- in _G, so restore.lua gets the lobby's functions through L.
do
    local installed, problem = pcall(function()
        local Restore = import('/scfa/modules/lua/ui/lobby/restore.lua')
        if not Restore.Available() then
            return
        end
        local L = {
            GameInfo = function() return gameInfo end,
            HostUtils = function() return HostUtils end,
            Comm = function() return lobbyComm end,
            HostID = function() return hostID end,
            LocalPlayerID = function() return localPlayerID end,
            IsHost = function() return lobbyComm and lobbyComm.IsHost and lobbyComm:IsHost() or false end,
            FindSlotForID = function(id) return FindSlotForID(id) end,
            SetPlayerOptions = function(slot, options) return SetPlayerOptions(slot, options) end,
            SetGameOptions = function(options) return SetGameOptions(options) end,
            AddChatText = function(text) return AddChatText(text) end,
        }
        Restore.Install(L, MessageHandlers)
        -- Test switch: /restoresavelobbylaunch ticks the host's Ready and launches once the lobby matches the save and
        -- every human is ready (the others tick theirs with /scfatestlaunch). Started once, by whichever way the host
        -- started the restore (the /restoresavelobby switch or the lobby screen's Load save).
        local watchingLaunch = false
        local WatchRestoreLaunch = function()
            if watchingLaunch or not HasCommandLineArg('/restoresavelobbylaunch') then
                return
            end
            watchingLaunch = true
            ForkThread(function()
                local lastWrong = nil
                for _ = 1, 240 do
                    WaitSeconds(1)
                    if not Restore.Active() then
                        watchingLaunch = false
                        return
                    end
                    pcall(ScfaTestReady)
                    local everyoneReady = true
                    for _, player in gameInfo.PlayerOptions:pairs() do
                        if player.Human and not player.Ready then
                            everyoneReady = false
                        end
                    end
                    local wrong = Restore.Check(L)
                    if wrong and wrong ~= lastWrong then
                        LOG('SAVE LOBBY: not launching yet: ' .. wrong)
                    end
                    lastWrong = wrong
                    if not wrong and everyoneReady then
                        LOG('SAVE LOBBY: the lobby matches the save, launching')
                        TryLaunch(true)
                        return
                    end
                end
                watchingLaunch = false
            end)
        end
        local restoreApi = {
            List = function() return ScfaSave_List() end,
            Start = function(path)
                local ok, why = Restore.Start(L, path)
                if ok then
                    WatchRestoreLaunch()
                end
                return ok, why
            end,
            Stop = function() Restore.Stop(L) end,
            Active = function() return Restore.Active() end,
            Describe = function() return Restore.Describe() end,
            View = function() return Restore.View(L) end, -- the save, the seats and the status, for every player
            Usable = function() return L.IsHost() and not singlePlayer end,
        }
        if ScfaLobbyApi then
            ScfaLobbyApi.Restore = restoreApi
        end

        local tryLaunch = TryLaunch
        TryLaunch = function(skipNoObserversCheck)
            if Restore.Active() then
                local wrong = Restore.Check(L)
                if not wrong then
                    Restore.FillOpenSeats(L)
                    wrong = Restore.Check(L)
                end
                if wrong then
                    LOG('SAVE LOBBY: launch refused: ' .. wrong)
                    AddChatText(wrong)
                    return
                end
            end
            tryLaunch(skipNoObserversCheck)
        end

        -- Test switches, once the host's lobby is up (FAF's UpdateGame runs then). Restore.Start keeps the save's
        -- layout itself as players join and move.
        local updateGame = UpdateGame
        local busy = false
        local startedFromArg = false
        UpdateGame = function(...)
            local result = updateGame(unpack(arg))
            if busy or not L.IsHost() then
                return result
            end
            busy = true
            local ok, why = pcall(function()
                -- Test switch: /restoresavelobby <path> starts the restore as soon as this host's lobby is up.
                if not startedFromArg and HasCommandLineArg('/restoresavelobby') then
                    startedFromArg = true
                    local args = GetCommandLineArg('/restoresavelobby', 1)
                    local path = args and args[1] or ''
                    if path == 'latest' then
                        local newest = false
                        for _, save in ScfaSave_List() or {} do
                            if not newest or save.time >= newest.time then
                                newest = save
                            end
                        end
                        path = newest and newest.path or ''
                    end
                    local started, startWhy = Restore.Start(L, path)
                    -- Test switch: /restoresavelobbyoption <key> <value> changes one game option after the restore
                    -- set the save's, as a host who edits the options would (the launch must refuse it).
                    if started and HasCommandLineArg('/restoresavelobbyoption') then
                        local option = GetCommandLineArg('/restoresavelobbyoption', 2)
                        if option and option[1] and option[2] then
                            L.SetGameOptions({ [option[1]] = option[2] })
                        end
                    end
                    if started then
                        WatchRestoreLaunch()
                    end
                    if not started then
                        LOG('SAVE LOBBY: the save can\'t be restored: ' .. tostring(startWhy))
                        AddChatText('The save can\'t be restored: ' .. tostring(startWhy))
                    end
                end
            end)
            busy = false
            if not ok then
                WARN('scfa-re lobby restore: ' .. tostring(why))
            end
            return result
        end
    end)
    if not installed then
        WARN('scfa-re lobby restore not installed: ' .. tostring(problem))
    end
end

--- Engine addition, test switch: /scfatestlaunch <players> makes an automated game in the normal lobby launch without
--- clicks. Each player ticks their Ready box once they have a slot; the host presses Launch (the button's own handler,
--- so a mod's launch rules still run) once that many humans hold slots and all are ready. Nothing else sets it.
if HasCommandLineArg('/scfatestlaunch') then
    local wanted = tonumber((GetCommandLineArg('/scfatestlaunch', 1) or {})[1] or '') or 2
    ForkThread(function()
        local presses = 0
        for _ = 1, 600 do
            WaitSeconds(1)
            local button = GUI and GUI.launchGameButton
            if (SessionIsActive and SessionIsActive()) or (button and IsDestroyed(button)) then
                return
            end
            local ok, why = pcall(function()
                if not (gameInfo and GUI and GUI.slots) then
                    return
                end
                ScfaTestReady()
                if not (lobbyComm and lobbyComm:IsHost()) or presses >= 6 then
                    return
                end
                local humans, ready = 0, 0
                for _, player in gameInfo.PlayerOptions:pairs() do
                    if player.Human then
                        humans = humans + 1
                        if player.Ready then
                            ready = ready + 1
                        end
                    end
                end
                if humans >= wanted and ready == humans then
                    presses = presses + 1
                    LOG('LOBBY TEST: ' .. humans .. ' players ready, pressing Launch')
                    ScfaTestPressLaunch()
                    return 'pressed'
                end
            end)
            if not ok then
                WARN('LOBBY TEST: ' .. tostring(why))
            elseif why == 'pressed' then
                WaitSeconds(9)
            end
        end
    end)
end
-- Command stream comparisons are local to this client and apply to the next game.
do
    local key = 'scfa_lobby_check_order_streams'
    local function ApplyChecksums(enabled)
        ConExecute('net_CheckOrderStreams ' .. (enabled and '1' or '0'))
    end

    local create = CreateUI
    CreateUI = function(maxPlayers)
        create(maxPlayers)
        -- Only a saved "off" is set here: a profile that never chose, or chose "on", keeps the engine's startup value
        -- (1, or 2 from /con, which stops the game on a mismatch).
        if not singlePlayer and GetPreference(key) == false then
            ApplyChecksums(false)
        end
    end

    local show = ShowLobbyOptionsDialog
    ShowLobbyOptionsDialog = function()
        show()
        if singlePlayer then return end
        local dialog = GUI.lobbyOptionsDialog
        local content = dialog.content
        content.Height:Set(content.Height() + LayoutHelpers.ScaleNumber(32))
        dialog.Height:Set(content.Height())
        local check = UIUtil.CreateCheckbox(content, '/CHECKBOX/', 'Check player order streams')
        LayoutHelpers.AtLeftIn(check, content, 20)
        LayoutHelpers.AtBottomIn(check, content, 57)
        Tooltip.AddCheckboxTooltip(check, {
            text = 'Order checksums',
            body = 'Compare player orders in the next game and report mismatched orders in chat.',
        })
        check:SetCheck(GetPreference(key, true) ~= false, true)
        check.OnCheck = function(self, enabled)
            SetPreference(key, enabled)
            ApplyChecksums(enabled)
        end
    end
end

--- Engine addition: the host's connection test (connectiontest.lua, docs/CONNECTION_TEST.md). Each lobby connection
--- takes the test's messages, and the classic multiplayer screen gets a Lag Test button beside its Settings button
--- (GUI.LobbyOptions), where FAF's layout leaves room at every window size; FAF's own controls don't move. Players
--- whose engine has the test announce it (EPeerFeature::LobbyConnectionTest); the script reads that from
--- CLobby.GetPeers. A connectiontest.lua that fails leaves the lobby as it was.
do
    local function ConnectionTest()
        local ok, module = pcall(import, '/scfa/lua/ui/lobby/connectiontest.lua')
        if not ok then
            WARN('scfa-re lobby connection test not loaded: ' .. tostring(module))
            return nil
        end
        if type(module) == 'table' and type(module.Attach) == 'function' and type(module.Show) == 'function' then
            return module
        end
        return nil
    end

    local setup = InitLobbyComm
    if type(setup) == 'function' then
        InitLobbyComm = function(...)
            setup(unpack(arg))
            local test = lobbyComm and ConnectionTest()
            if test then
                local ok, problem = pcall(test.Attach, lobbyComm)
                if not ok then
                    WARN('scfa-re lobby connection test not attached: ' .. tostring(problem))
                end
            end
        end
    end

    local create = CreateUI
    CreateUI = function(maxPlayers)
        create(maxPlayers)
        if singlePlayer or not lobbyComm then
            return
        end
        local test = ConnectionTest()
        if not test then
            return
        end
        local ok, problem = pcall(function()
            test.Show(GUI, GUI.LobbyOptions)
        end)
        if not ok then
            WARN('scfa-re lobby Lag Test button not shown: ' .. tostring(problem))
        end
    end
end

-- Unify lobby windowed mode with the Windowed Menu & Lobby option (windowedmenu.lua). The lobby's "Windowed mode"
-- checkbox stores the same choice, so the option is brought up to date before the switch.
do
    local env = getfenv(1)
    local WindowedMenu = import('/scfa/modules/lua/ui/windowedmenu.lua')
    if type(rawget(env, 'SetWindowedLobby')) == 'function' then
        rawset(env, 'SetWindowedLobby', function(windowed)
            WindowedMenu.SyncOption()
            WindowedMenu.Apply(windowed)
        end)
    end
    local oldReallyCreateLobby = rawget(env, 'ReallyCreateLobby')
    if type(oldReallyCreateLobby) == 'function' then
        rawset(env, 'ReallyCreateLobby', function(...)
            local results = { oldReallyCreateLobby(unpack(arg)) }
            WindowedMenu.ApplyIfInMenu()
            return unpack(results)
        end)
    end
end
