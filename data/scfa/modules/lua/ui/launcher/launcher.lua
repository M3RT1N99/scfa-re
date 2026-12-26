-- The in-game launcher: the screen the game opens on instead of FAF's main menu (main.lua's CreateUI, hooked in
-- /scfa/lua/ui/menus/main.lua). Games online (FAF's and our servers') on its main page; skirmish, campaign,
-- LAN, replays, mods and options open FAF's own screens as FAF's main menu does (main.lua ButtonSkirmish ...
-- ButtonOptions) and come back here; FAF's own main menu is one button away.
--
-- Its look is its own (theme.lua): a command console inside the game. Every call into FAF's screens is protected: if
-- one fails to open, the launcher says which and stays. If the launcher itself fails to build, the hook shows FAF's
-- main menu instead.
--
-- The online part talks to the engine through the FafOnline_* functions (src/moho/app/OnlineLauncher.cpp), which
-- only client builds with the online library have. No sign-in data, join line or token ever reaches Lua.

local UIUtil = import('/lua/ui/uiutil.lua')
local LayoutHelpers = import('/lua/maui/layouthelpers.lua')
local Bitmap = import('/lua/maui/bitmap.lua').Bitmap
local Group = import('/lua/maui/group.lua').Group
local Movie = import('/lua/maui/movie.lua').Movie
local Prefs = import('/lua/user/prefs.lua')
local Theme = import('/scfa/modules/lua/ui/launcher/theme.lua')
local Look = import('/scfa/modules/lua/ui/launcher/look.lua')
local Frame = import('/scfa/modules/lua/ui/remaster/frame.lua')
local Lang = import('/scfa/modules/lua/ui/launcher/lang.lua')
local T = Lang.T
local N = Lang.N
local Mark = Lang.Mark
local C = Theme.Colors
local Scale = Theme.Scale

-- What a game is and how it's shown, shared with the Co-op page (gamecards.lua).
local GameCards = import('/scfa/modules/lua/ui/launcher/gamecards.lua')
local JoinObserve = import('/scfa/modules/lua/ui/launcher/joinobserve.lua')
local FeaturedMods = GameCards.FeaturedMods

local kRailWidth = 214
-- The launcher's own lines, in units, in a window with room and in a low one (Theme.Low): the bar at the top, the strip
-- of pages under it, the status bar, and the margins of the page between them. The sides keep clear of a phone's
-- camera hole, which lies in the middle of a short edge of the glass, some 6 mm deep; the bars have nothing there.
local kRoomy = { bar = 64, strip = 40, overStrip = 10, underStrip = 14, underBar = 22, sides = 36, overStatus = 18,
    status = 28 }
local kLowMetrics = { bar = 44, strip = 36, overStrip = 0, underStrip = 8, underBar = 0, sides = 36, overStatus = 6,
    status = 22 }
local function Metrics()
    return Theme.Low() and kLowMetrics or kRoomy
end
-- The pages under Play (the top bar's Play tab and its strip of modes).
local kPlayPages = { online = true, matchmaking = true, coop = true, training = true, lan = true }
local kVaultPages = { maps = true, mods = true } -- FAF's vault: Maps and Mods, a strip under the top bar like Play's
local kRankPages = { leaderboards = true, tournaments = true } -- Leaderboards and Tournaments, under Leaderboards
local kChatPages = { chat = true, contacts = true } -- Chat and Contacts, under Chat
local kNewsPages = { news = true, events = true, links = true } -- News, Events and Links, under News
-- The pages in the order the bar and the strips show them: a page further on slides in from the right, one before
-- from the left (anim.lua PageIn).
local kPageOrder = { 'online', 'matchmaking', 'lan', 'training', 'coop', 'chat', 'contacts', 'leaderboards', 'tournaments',
    'replays', 'maps', 'mods', 'units', 'news', 'events', 'links', 'changelog', 'options' }
local Anim = import('/scfa/modules/lua/ui/launcher/anim.lua')
-- The battle behind the launcher (battle.lua): what starts a game or a full screen ends it first.
local Battle = import('/scfa/modules/lua/ui/launcher/battle.lua')
local SwitchMod = import('/scfa/modules/lua/ui/launcher/switchmod.lua')
local Downloads = import('/scfa/modules/lua/ui/launcher/downloads.lua')
local MapFetch = import('/scfa/modules/lua/ui/launcher/mapfetch.lua')
local kRefreshSeconds = 0.5

-- One launcher at a time; a new CreateUI replaces it.
local current = false
-- The page shown last: the launcher built again (a UI scale change rebuilds the front end) opens on it.
local lastShownPage = false
-- What the launcher took up on another featured mod's files (Resume: 'host true', 'join'), for the test walk.
resumedThisStart = false

--- Whether the game opens on the launcher: on, unless the player turned it off (options key scfa_launcher = false)
--- or the game started with /nolauncher.
function Wanted()
    if HasCommandLineArg('/nolauncher') then
        return false
    end
    return Prefs.GetOption('scfa_launcher') ~= false
end

--- What a failed build left on screen goes, so FAF's menu can take its place.
function Cleanup()
    if current and current.root then
        current.root:Destroy()
    end
    current = false
end

local function Online()
    return rawget(_G, 'FafOnline_Status') ~= nil
end

--- FAF's servers (main, test), each with the account its kept sign-in is for ('' for none): FafOnline_Server. Each
--- server keeps its own sign-in, so a switch to one that keeps one signs in at once.
local function FafServers()
    if not rawget(_G, 'FafOnline_Server') then
        return {}
    end
    return FafOnline_Server().servers or {}
end

--- Whose sign-in a server keeps, for a menu: the account, "signed in" (one kept before names were), or "not signed in".
local function KeptSignIn(account)
    if not account or account == '' then
        return T('not signed in')
    end
    return account == '?' and T('signed in') or account
end

--- A sign-in card's server button: "Main server", with the account its kept sign-in is for.
local function ServerChoiceLabel(name, account)
    local label = name == 'main' and T('Main server') or T('Test server')
    if account and account ~= '' and account ~= '?' then
        -- A long name is cut to fit the button (FAF names run to 20 letters).
        if string.len(account) > 16 then
            account = string.sub(account, 1, 15) .. '...'
        end
        label = label .. ' (' .. account .. ')'
    end
    return label
end

-- ---------------------------------------------------------------------------------------------------------------
-- Profiles. A profile holds the player's options (video, sound, keys, lobby choices), so one is never swapped for a
-- blank one: the FAF login renames the profile in use, or copies it, or switches to the one named after it.

local function Profiles()
    return GetPreference('profile.profiles') or {}
end

local function CurrentProfileIndex()
    local current = GetPreference('profile.current')
    local profiles = Profiles()
    if current and current > 0 and profiles[current] then
        return current
    end
    return nil
end

local function CopyTable(value)
    if type(value) ~= 'table' then
        return value
    end
    local copy = {}
    for key, inner in value do
        copy[key] = CopyTable(inner)
    end
    return copy
end

--- A first start: a profile made at once (FAF's profile dialog asked for a name first). Named after the FAF login
--- once the player signs in.
local function EnsureProfile()
    if CurrentProfileIndex() then
        return
    end
    local profiles = Profiles()
    if table.getn(profiles) > 0 then
        SetPreference('profile.current', 1) -- a damaged current index: the first profile
        LOG('LAUNCHER: profile ' .. tostring(profiles[1].Name) .. ' in use')
        return
    end
    local name = 'Player'
    if Prefs.CreateProfile(name) then
        Prefs.SetToCurrentProfile('scfa_profile_auto', true)
        import('/scfa/modules/lua/ui/uiscale.lua').Seed()
        SavePreferences()
        LOG('LAUNCHER: made the profile ' .. name .. ' (named after the FAF login once signed in)')
    end
end

--- Switches to profile `index` and writes the preferences.
local function UseProfile(index)
    SetPreference('profile.current', index)
    SavePreferences()
    LOG('LAUNCHER: profile ' .. tostring(Profiles()[index] and Profiles()[index].Name) .. ' in use')
end

--- After FAF's sign-in: the profile named after the login in use. One named so already: switched to. Else the profile
--- in use takes the login's name, unless it already belongs to another FAF login; then a copy of it does.
local function ProfileForLogin(login)
    if not login or login == '' then
        return
    end
    local profiles = Profiles()
    local current = CurrentProfileIndex()
    for index, profile in profiles do
        if profile.Name == login then
            if index ~= current then
                UseProfile(index)
            end
            Prefs.SetToCurrentProfile('scfa_profile_login', login)
            return
        end
    end
    if not current then
        if Prefs.CreateProfile(login) then
            Prefs.SetToCurrentProfile('scfa_profile_login', login)
            SavePreferences()
            LOG('LAUNCHER: made the profile ' .. login)
        end
        return
    end
    local profile = profiles[current]
    local owner = profile.scfa_profile_login
    if not owner or owner == login then
        local before = profile.Name
        profile.Name = login
        profile.scfa_profile_login = login
        profile.scfa_profile_auto = nil
        SetPreference('profile.profiles', profiles)
        SavePreferences()
        LOG('LAUNCHER: the profile ' .. tostring(before) .. ' is now ' .. login .. ', named after the FAF login')
        return
    end
    local copy = CopyTable(profile)
    copy.Name = login
    copy.scfa_profile_login = login
    table.insert(profiles, copy)
    SetPreference('profile.profiles', profiles)
    UseProfile(table.getn(profiles))
    LOG('LAUNCHER: made the profile ' .. login .. ' from ' .. tostring(profile.Name) .. ' (that one is ' .. owner .. '\'s)')
end

local ModName = GameCards.ModName
local ModFiles = GameCards.ModFiles
local SearchFirst = GameCards.SearchFirst
local ModShort = GameCards.ModShort
local RatingText = GameCards.RatingText
local TeamFigures = GameCards.TeamFigures
local WhyNotJoinable = GameCards.WhyNotJoinable
local StatBlock = GameCards.StatBlock
local TagRow = GameCards.TagRow
local NetworkKind = GameCards.NetworkKind
local GameTags = GameCards.GameTags
local DetailsPanel = GameCards.DetailsPanel
local HoverCard = GameCards.HoverCard

-- The shared pieces (widgets.lua).
local Widgets = import('/scfa/modules/lua/ui/launcher/widgets.lua')
local UI = import('/scfa/modules/lua/ui/core/ui.lua')
local LocalScenario = Widgets.LocalScenario
local MapTitle = Widgets.MapTitle
local MapPicture = Widgets.MapPicture
local Modal = Widgets.Modal
local Message = Widgets.Message
local FrameUnits = Widgets.FrameUnits
local ScrollMark = Widgets.ScrollMark
local VirtualList = Widgets.VirtualList

-- ---------------------------------------------------------------------------------------------------------------
-- The games: tiles in a grid, or rows in a list, with controls only for what is on screen.

--- One game as a tile: its map, title, players, average rating, tags and host.
local function MakeTile(grid, launcher)
    -- In a low window three lines beside a small map: the title, the figures without their captions, and the map's name
    -- with the host.
    local low = Theme.Low()
    local edge = low and 6 or 10
    local tile = Theme.Panel(grid, C.panel, C.line, 'card')
    local frame = Theme.Panel(tile, C.field, C.line)
    LayoutHelpers.AtLeftTopIn(frame, tile, edge, edge)
    frame.Bottom:Set(function() return tile.Bottom() - Scale(edge) end)
    frame.Width:Set(function() return frame.Bottom() - frame.Top() end)
    MapPicture(frame)
    tile.frame = frame
    if not low then
        local strip = Theme.Rect(frame, 'c0000000')
        strip.Left:Set(function() return frame.Left() + 1 end)
        strip.Right:Set(function() return frame.Right() - 1 end)
        strip.Bottom:Set(function() return frame.Bottom() - 1 end)
        strip.Height:Set(Scale(20))
        strip.Width:Set(function() return strip.Right() - strip.Left() end)
        strip:DisableHitTest()
        strip.Depth:Set(function() return frame.Depth() + 3 end)
        tile.mapName = Theme.Cell(frame, 11, C.text)
        tile.mapName.Left:Set(function() return frame.Left() + Scale(6) end)
        tile.mapName.Right:Set(function() return frame.Right() - Scale(4) end)
        LayoutHelpers.AtVerticalCenterIn(tile.mapName, strip)
        tile.mapName.Depth:Set(function() return strip.Depth() + 1 end)
    end
    tile.lock = Theme.Icon(frame, 'lock', 14, C.text)
    LayoutHelpers.AtRightTopIn(tile.lock, frame, 6, 6)
    tile.lock.Depth:Set(function() return frame.Depth() + 4 end)

    local left = function() return frame.Right() + Scale(low and 10 or 14) end
    -- P2P or server, at the top right: an icon per kind (an icon's colour is fixed) and the word.
    tile.kindText = Theme.Text(tile, '', 10, C.subtle, true)
    tile.kindText.Right:Set(function() return tile.Right() - Scale(low and 8 or 12) end)
    LayoutHelpers.AtTopIn(tile.kindText, tile, 13)
    tile.kindIcons = {}
    for _, name in { 'server', 'p2p' } do
        local icon = Theme.Icon(tile, name, 13, name == 'server' and C.accent or C.subtle, 2)
        icon.Right:Set(function() return tile.kindText.Left() - Scale(5) end)
        LayoutHelpers.AtTopIn(icon, tile, 11)
        tile.kindIcons[name] = icon
    end
    tile.title = Theme.Cell(tile, low and 14 or 15, C.text, true)
    tile.title.Left:Set(left)
    tile.title.Right:Set(function() return tile.kindText.Left() - Scale(26) end)
    LayoutHelpers.AtTopIn(tile.title, tile, low and 6 or 10)
    tile.players = StatBlock(tile, low and '' or T('Players'))
    tile.players.Left:Set(left)
    tile.rating = StatBlock(tile, low and '' or T('Avg. rating'))
    tile.rating.Left:Set(function() return tile.players.Left() + Scale(low and 52 or 86) end)
    tile.tags = TagRow(tile, 3)
    tile.tags.Right:Set(function() return tile.Right() - Scale(low and 6 or 12) end)
    if low then
        for _, block in { tile.players, tile.rating } do
            LayoutHelpers.AtVerticalCenterIn(block, tile)
            block.Height:Set(block.value.Height)
        end
        tile.tags.Left:Set(function() return tile.rating.Left() + Scale(48) end)
        LayoutHelpers.AtVerticalCenterIn(tile.tags, tile)
    else
        LayoutHelpers.AtTopIn(tile.players, tile, 34)
        LayoutHelpers.AtTopIn(tile.rating, tile, 34)
        tile.tags.Left:Set(left)
        LayoutHelpers.AtTopIn(tile.tags, tile, 76)
    end
    tile.host = Theme.Cell(tile, 12, C.muted)
    tile.host.Left:Set(left)
    tile.host.Right:Set(function() return tile.Right() - Scale(low and 6 or 12) end)
    tile.host.Bottom:Set(function() return tile.Bottom() - Scale(low and 7 or 10) end)
    tile.brackets = Theme.Brackets(tile, C.accent, false, 10)

    tile.SetHover = function(self, selected, hover)
        self:SetColors(selected and C.selected or (hover and Theme.HoverOn(C.panel) or C.panel),
            selected and C.accent or (hover and C.lineStrong or C.line))
    end
    tile.Bind = function(self, item, selected, hover)
        self.item = item
        Theme.SetVisible(self, item ~= nil)
        if not item then
            return
        end
        local status = launcher.lastStatus or {}
        local dim = item.color ~= nil
        frame:SetMap(item.map)
        Theme.SetVisible(self.lock, item.password and true or false)
        Theme.SetText(self.title, item.title)
        Theme.SetColor(self.title, selected and C.accent or (dim and C.muted or C.text))
        local kindWord, kindIcon, kindColor = NetworkKind(item)
        Theme.SetText(self.kindText, low and '' or kindWord)
        Theme.SetColor(self.kindText, kindColor)
        for name, icon in self.kindIcons do
            Theme.SetVisible(icon, name == kindIcon)
        end
        Theme.SetText(self.players.value, string.format('%d / %d', GameCards.Seats(item), item.maxPlayers))
        local _, average = TeamFigures(item)
        Theme.SetText(self.rating.value, average and tostring(average) or '-')
        Theme.SetColor(self.rating.value, average and C.gold or C.subtle)
        self.tags:SetTags(GameTags(item, status))
        local mapName = GameCards.MapName(item.map)
        if low then
            Theme.SetText(self.host, mapName .. '  -  ' .. (item.host or ''))
        else
            Theme.SetText(self.mapName, mapName)
            Theme.SetText(self.host, item.source == 'server' and T('Server: %s', item.host or '') or
                T('Host: %s', item.host or ''))
        end
        self:SetColors(selected and C.selected or (hover and Theme.HoverOn(C.panel) or C.panel),
            selected and C.accent or (hover and C.lineStrong or C.line))
        for _, bracket in self.brackets do
            Theme.SetVisible(bracket, selected)
        end
    end
    return tile
end

-- The list view's columns: title, from and to (shares of the width), what the column sorts by.
local kListColumns = {
    { Mark('Type'), 0, 0.08, function(item) return (NetworkKind(item)) end },
    { Mark('Title'), 0.08, 0.33, function(item) return item.title end },
    { Mark('Map'), 0.33, 0.50, function(item) return GameCards.MapName(item.map) end },
    { Mark('Players'), 0.50, 0.62, function(item) return GameCards.Seats(item) end },
    { Mark('Avg. rating'), 0.62, 0.78, function(item)
        local _, average = TeamFigures(item)
        return average
    end },
    { Mark('Info'), 0.78, 0.88, function(item)
        return RatingText(item) or (item.source == 'server' and '' or ModShort(item.featuredMod))
    end },
    { Mark('Host'), 0.88, 1.0, function(item) return item.host end },
}

--- `items` in the order `sort` (Widgets.SortState) picks; the tiles and the list show the same order.
local function SortedGames(items, sort)
    for _, column in kListColumns do
        if column[1] == sort.column then
            return Widgets.Sorted(items, column[4], sort.down)
        end
    end
    return items
end

--- The column and direction a pick in the Sort by menu sets: the same column keeps its direction, nil is the default.
local function PickedSort(sort, column)
    return column, column ~= nil and column == sort.column and sort.down or false
end

--- The Sort by button's text.
local function SortLabel(sort)
    return sort.column and T('Sort by %s', T(sort.column)) or T('Sort by')
end

--- Rows for the Custom Games toolbar. The list/grid buttons mark the right edge, beside the details in a low
--- window. Measure the translated controls, including the selected sort column, in the same pixels as the available
--- space. Keep the filters and sort together unless even a row of their own would overlap.
local function ToolbarRows(view, low)
    local gap = Scale(low and 8 or 18)
    local required = view.sortBy.Width() + Scale(4) + view.sortDirection.Width()
    if low then
        required = required + gap + view.filterButton.Width()
    else
        for _, box in view.filterList do
            required = required + gap + box.Width()
        end
    end
    if view.search.Right() + gap + required + Scale(12) <= view.listButton.Left() then
        return 1
    end
    return required <= view.gridButton.Right() - view.games.Left() and 2 or 3
end

--- One game as a row of the list.
local function MakeRow(grid, launcher)
    local row = Theme.Panel(grid, C.panel, C.line)
    local function Column(index, size, color, bold)
        local from, to = kListColumns[index][2], kListColumns[index][3]
        local cell = Theme.Cell(row, size, color, bold)
        cell.Left:Set(function() return row.Left() + math.floor(row.Width() * from) + Scale(10) end)
        cell.Right:Set(function() return row.Left() + math.floor(row.Width() * to) - Scale(4) end)
        LayoutHelpers.AtVerticalCenterIn(cell, row)
        return cell
    end
    row.source = Column(1, 10, C.subtle, true)
    row.title = Column(2, 13, C.text, true)
    row.map = Column(3, 12, C.muted)
    row.players = Column(4, 13, C.text, true)
    row.rating = Column(5, 13, C.gold)
    row.info = Column(6, 11, C.muted)
    row.host = Column(7, 12, C.muted)
    row.SetHover = function(self, selected, hover)
        self:SetColors(selected and C.selected or (hover and Theme.HoverOn(C.panel) or C.panel),
            selected and C.accent or (hover and C.lineStrong or C.line))
    end
    row.Bind = function(self, item, selected, hover)
        self.item = item
        Theme.SetVisible(self, item ~= nil)
        if not item then
            return
        end
        local _, average = TeamFigures(item)
        local kindWord, _, kindColor = NetworkKind(item)
        Theme.SetText(self.source, kindWord)
        Theme.SetColor(self.source, kindColor)
        Theme.SetText(self.title, item.password and T('[locked] %s', item.title) or item.title)
        Theme.SetColor(self.title, selected and C.accent or (item.color and C.muted or C.text))
        Theme.SetText(self.map, GameCards.MapName(item.map))
        Theme.SetText(self.players, string.format('%d / %d', GameCards.Seats(item), item.maxPlayers))
        Theme.SetText(self.rating, average and tostring(average) or '-')
        Theme.SetText(self.info, RatingText(item) or (item.source == 'server' and '' or ModShort(item.featuredMod)))
        Theme.SetText(self.host, item.host or '')
        self:SetColors(selected and C.selected or (hover and Theme.HoverOn(C.panel) or C.panel),
            selected and C.accent or (hover and C.lineStrong or C.line))
    end
    return row
end

local function GameGrid(parent, launcher)
    local grid = Group(parent, 'launcher games')
    grid.items = {}
    grid.top = 1
    grid.cells = {}
    grid.mode = Prefs.GetFromCurrentProfile('scfa_launcher_view') or 'grid'
    grid.selectedKey = false
    grid.hoverKey = false
    -- Both views share the list headers' sort keys and profile setting.
    grid.sort = Widgets.SortState('games')
    local header = Group(grid)
    header.Left:Set(grid.Left)
    header.Right:Set(function() return grid.Right() - Scale(10) end)
    header.Top:Set(grid.Top)
    local headHeight = Theme.Touch() and 30 or 22
    LayoutHelpers.SetHeight(header, headHeight)
    header.Width:Set(function() return header.Right() - header.Left() end)
    local sortPaints = {}
    grid.hoverCell = nil
    for _, loopColumn in kListColumns do
        -- Lua 5.0 keeps one loop variable for every pass: the closures below need their own copy.
        local column = loopColumn
        local label = Theme.Cell(header, 10, C.subtle, true)
        LayoutHelpers.AtVerticalCenterIn(label, header)
        label:SetText(Theme.Upper(T(column[1])))
        table.insert(sortPaints, Widgets.SortTitle(header, label, column[1], function()
            return header.Left() + math.floor(header.Width() * column[2]) + Scale(10)
        end, function()
            return header.Left() + math.floor(header.Width() * column[3]) - Scale(4)
        end, grid.sort, function()
            grid:ScrollToFloat(1)
            launcher:Refresh()
        end))
    end
    -- Where the rows start, under the titles.
    local function HeadRoom()
        return grid.mode == 'list' and Scale(headHeight + 4) or 0
    end

    local viewport = Group(grid)
    viewport:DisableHitTest()
    viewport.Left:Set(grid.Left)
    viewport.Right:Set(function() return grid.Right() - Scale(10) end)
    local function ViewportTop()
        return grid.Top() + HeadRoom()
    end
    viewport.Top:Set(ViewportTop)
    viewport.Bottom:Set(grid.Bottom)
    Theme.SizeFromEdges(viewport)
    viewport:SetClip(true)
    local content = Widgets.ScrollContent(viewport)
    grid.viewport = viewport
    grid.content = content
    grid.rowPitch = 1
    grid.exactRows = 1

    function grid:Geometry()
        if self.mode == 'list' then
            return 1, Scale(38), Scale(4)
        end
        local low = Theme.Low()
        local gap = Scale(low and 8 or 12)
        local cols = math.max(1, math.floor((self.Width() + gap) / (Scale(low and 230 or 300) + gap)))
        if not low then
            return cols, Scale(132), gap
        end
        -- The rows of a low window take its whole height.
        local rows = math.max(1, math.floor((self.Height() + gap) / (Scale(70) + gap)))
        return cols, math.floor((self.Height() + gap) / rows) - gap, gap
    end

    function grid:Rebuild()
        for _, cell in self.cells do
            cell:Destroy()
        end
        self.cells = {}
        self.hoverCell = nil
        local cols, cellHeight, gap = self:Geometry()
        local head = HeadRoom()
        local rows = math.max(1, math.floor((self.Height() - head + gap) / (cellHeight + gap)))
        local pitch = cellHeight + gap
        self.rowPitch = pitch
        local exactRows = math.max(1, (self.Height() - head + gap) / math.max(1, pitch))
        self.exactRows = exactRows
        local cellWidth = math.floor((self.Width() - Scale(10) - (cols - 1) * gap) / cols)
        local allocRows = math.max(rows + 2, math.ceil(exactRows) + 2)
        for r = 1, allocRows do
            for c = 1, cols do
                local cell = (self.mode == 'list' and MakeRow or MakeTile)(content, launcher)
                local x = (c - 1) * (cellWidth + gap)
                local y = (r - 1) * pitch
                cell.Left:Set(function() return content.Left() + x end)
                cell.Top:Set(function() return content.Top() + y end)
                cell.Width:Set(cellWidth)
                cell.Height:Set(cellHeight)
                Theme.HitArea(cell, function(self, event)
                    if event.Type == 'WheelRotation' then
                        grid:ScrollWheel(event)
                        if grid.onHover then
                            grid.onHover(nil)
                        end
                        return true
                    end
                    local item = cell.item
                    if not item then
                        return false
                    end
                    if event.Type == 'MouseEnter' then
                        local prev = grid.hoverCell
                        grid.hoverKey = item.key
                        grid.hoverCell = cell
                        if prev and prev ~= cell and prev.item then
                            prev:SetHover(prev.item.key == grid.selectedKey, false)
                        end
                        cell:SetHover(item.key == grid.selectedKey, true)
                        if grid.onHover then
                            grid.onHover(item, cell)
                        end
                    elseif event.Type == 'MouseExit' then
                        if grid.hoverKey == item.key then
                            grid.hoverKey = false
                            if grid.hoverCell == cell then
                                grid.hoverCell = nil
                            end
                            cell:SetHover(item.key == grid.selectedKey, false)
                            if grid.onHover then
                                grid.onHover(nil)
                            end
                        end
                    elseif (event.Type == 'ButtonPress' or event.Type == 'ButtonDClick') and event.Modifiers.Left then
                        Theme.ClickSound()
                        launcher:SelectGame(item.key)
                        if event.Type == 'ButtonDClick' then
                            launcher:JoinSelected()
                        end
                        return true
                    end
                    return false
                end)
                table.insert(self.cells, cell)
            end
        end
        self.cols = cols
        self.rows = rows
        self.shape = self.mode .. ':' .. cols .. 'x' .. rows .. ':' .. self.Width() .. 'x' .. self.Height()
    end

    local rowScroller = Widgets.RowScroller(grid, content, {
        exactShown = function() return grid.exactRows or grid.rows or 1 end,
        total = function() return math.ceil(table.getn(grid.items) / math.max(1, grid.cols or 1)) end,
        pitch = function() return grid.rowPitch end,
        paint = function(fromScroller) grid:Paint(fromScroller) end,
    })

    function grid:Scrolled()
        return rowScroller:Scrolled()
    end

    function grid:Scroll(rows)
        rowScroller:ScrollBy(rows)
    end

    function grid:ScrollWheel(event)
        rowScroller:Wheel(event, self.mode == 'list' and 2.5 or 0.65)
    end

    function grid:ScrollToFloat(first)
        rowScroller:Jump(first)
    end

    function grid:ResetScroll()
        rowScroller:SyncTo(1)
    end

    function grid:SetItems(items)
        self.items = SortedGames(items, self.sort)
        self:Paint()
    end

    function grid:SetMode(mode)
        self.mode = mode
        -- The mode is a plain field. Re-evaluate the cached top so the first row leaves the sortable titles clear.
        viewport.Top:Set(ViewportTop)
        Prefs.SetToCurrentProfile('scfa_launcher_view', mode)
        self.shape = false
        self:ResetScroll()
        self:Paint()
    end

    function grid:Paint(fromScroller)
        local cols, cellHeight, gap = self:Geometry()
        local rows = math.max(1, math.floor((self.Height() - HeadRoom() + gap) / (cellHeight + gap)))
        Theme.SetVisible(header, self.mode == 'list')
        if self.mode == 'list' then
            for _, paint in sortPaints do
                paint()
            end
        end
        if self.shape ~= self.mode .. ':' .. cols .. 'x' .. rows .. ':' .. self.Width() .. 'x' .. self.Height() then
            self:Rebuild()
        end
        rowScroller:SyncPaint(fromScroller)
        self.hoverCell = nil
        for i, cell in self.cells do
            local item = self.items[(self.top - 1) * self.cols + i]
            local hovered = item ~= nil and item.key == self.hoverKey
            if hovered then
                self.hoverCell = cell
            end
            cell:Bind(item, item ~= nil and item.key == self.selectedKey, hovered)
        end
        if self.mark then
            self.mark:Update()
        end
    end

    grid.mark = ScrollMark(grid, grid)
    Theme.WheelArea(viewport, function(_, _, event)
        grid:ScrollWheel(event)
    end)
    return grid
end

-- ---------------------------------------------------------------------------------------------------------------
-- The multiplayer page.

local function SortGames(a, b)
    if (a.source == 'server') ~= (b.source == 'server') then
        return a.source == 'server'
    end
    if (a.state == 'open') ~= (b.state == 'open') then
        return a.state == 'open'
    end
    if (a.color == nil) ~= (b.color == nil) then
        return a.color == nil
    end
    if a.players ~= b.players then
        return a.players > b.players
    end
    return a.title < b.title
end

local function Matches(game, filter)
    if filter == '' then
        return true
    end
    for _, text in { game.title, game.map, game.host, MapTitle(game.map) } do
        if string.find(string.lower(text or ''), filter, 1, true) then
            return true
        end
    end
    return false
end

--- Tabs: labels with a count each, the chosen one in cyan and underlined.
local Tabs = Widgets.Tabs

local function BuildOnlinePage(launcher, page)
    local view = {}
    launcher.online = view
    -- One list for FAF's games and our servers' games, our servers' first; the heading counts the open ones.
    view.tab = 'all'

    -- Under the top bar's Play strip: the list's own heading, Games with its count (no page title of its own).
    view.tabs = Tabs(page, { { 'all', T('Games') } }, function(key)
        view.grid:ResetScroll()
        launcher:Refresh()
    end)
    view.tabs.Left:Set(page.Left)
    LayoutHelpers.AtTopIn(view.tabs, page, 0)
    view.tabs.Right:Set(page.Right)

    -- The account is in the launcher's top bar.

    local low = Theme.Low()
    local top = page.Top
    if low then
        Theme.SetVisible(view.tabs, false) -- the line under the games counts them
    else
        local divider = Theme.Rect(page, C.line)
        divider.Left:Set(page.Left)
        divider.Right:Set(page.Right)
        divider.Top:Set(function() return view.tabs.Bottom() end)
        divider.Height:Set(1)
        divider.Width:Set(function() return divider.Right() - divider.Left() end)
        divider:DisableHitTest()
        top = function() return divider.Bottom() + Scale(16) end
    end

    if not Online() then
        local card = Theme.Panel(page, C.panel, C.line)
        LayoutHelpers.SetDimensions(card, 520, 140)
        LayoutHelpers.AtCenterIn(card, page)
        Theme.Brackets(card, C.accent)
        local text = Theme.Text(card, T('Online play is not part of this build of the game.'), 15, C.muted)
        LayoutHelpers.AtCenterIn(text, card)
        view.unavailable = true
        return
    end

    -- Signed out or signing in: one card in the middle, as high as a low window lets it.
    local signIn = Theme.Panel(page, C.panel, C.line)
    LayoutHelpers.SetDimensions(signIn, 560, low and 286 or 420)
    LayoutHelpers.AtCenterIn(signIn, page, low and 0 or 20)
    Theme.Brackets(signIn, C.accent, true)
    view.signIn = signIn
    local at = low and { head = 16, text = 44, code = 66, url = 108, note = 126, page = 148, server = 192, button = 14 } or
        { head = 70, text = 106, code = 134, url = 186, note = 208, page = 240, server = 292, button = 26 }
    if not low then
        local signIcon = Theme.Icon(signIn, 'user', 30, C.accent, 1.6)
        LayoutHelpers.AtHorizontalCenterIn(signIcon, signIn)
        LayoutHelpers.AtTopIn(signIcon, signIn, 26)
    end
    view.signHead = Theme.Title(signIn, T('Sign in to FAF'), 18)
    LayoutHelpers.AtHorizontalCenterIn(view.signHead, signIn)
    LayoutHelpers.AtTopIn(view.signHead, signIn, at.head)
    view.signText = Theme.Text(signIn, '', 13, C.muted)
    LayoutHelpers.AtHorizontalCenterIn(view.signText, signIn)
    LayoutHelpers.AtTopIn(view.signText, signIn, at.text)
    view.signCode = Theme.Title(signIn, '', 30, C.accent)
    LayoutHelpers.AtHorizontalCenterIn(view.signCode, signIn)
    LayoutHelpers.AtTopIn(view.signCode, signIn, at.code)
    -- The page's address, cut to the panel (it is long; Copy link takes all of it), and how the hand-off went.
    view.signUrl = Theme.Cell(signIn, 12, C.subtle)
    view.signUrl.Width:Set(function() return signIn.Width() - Scale(60) end)
    LayoutHelpers.AtLeftIn(view.signUrl, signIn, 30)
    LayoutHelpers.AtTopIn(view.signUrl, signIn, at.url)
    view.pageNote = Theme.Text(signIn, '', 12, C.muted)
    LayoutHelpers.AtHorizontalCenterIn(view.pageNote, signIn)
    LayoutHelpers.AtTopIn(view.pageNote, signIn, at.note)
    view.signButton = Theme.Button(signIn, T('Sign in with FAF'), function()
        local status = FafOnline_Status()
        if status.signIn == 'waiting' or status.signIn == 'working' then
            FafOnline_CancelSignIn()
        else
            FafOnline_SignIn()
        end
        launcher:Refresh()
    end, 'primary', { width = 220, icon = 'external' })
    LayoutHelpers.AtHorizontalCenterIn(view.signButton, signIn)
    LayoutHelpers.AtBottomIn(view.signButton, signIn, at.button)
    -- Which FAF server: the main one or FAF's test server, each with a sign-in of its own (FafOnline_SetServer). A
    -- button names the account the server keeps a sign-in for: picking it signs in at once.
    view.serverChoices = {}
    if rawget(_G, 'FafOnline_Server') then
        local servers = FafServers()
        local count = table.getn(servers)
        for i, server in servers do
            local index = i - 1
            local name = server.name
            local choice = Theme.Choice(signIn, ServerChoiceLabel(name, server.account), 220, function()
                launcher:SetServer(name)
            end)
            choice.Left:Set(function()
                return signIn.Left() + math.floor(signIn.Width() / 2) - Scale(count * 115) + Scale(index * 230)
            end)
            LayoutHelpers.AtTopIn(choice, signIn, at.server)
            choice.server = name
            table.insert(view.serverChoices, choice)
        end
    end
    -- Under the address: open it again, or copy it for a browser of the player's choosing.
    view.openPage = Theme.Button(signIn, T('Open the page again'), function()
        FafOnline_OpenSignInPage()
        launcher:Refresh()
    end, 'secondary', { width = 210, icon = 'external' })
    view.openPage.Right:Set(function() return signIn.Left() + signIn.Width() / 2 - Scale(6) end)
    LayoutHelpers.AtTopIn(view.openPage, signIn, at.page)
    view.copyLink = Theme.Button(signIn, T('Copy link'), function()
        local status = FafOnline_Status()
        if status.url ~= '' and CopyToClipboard(status.url) then
            view.copiedAt = GetSystemTimeSeconds()
            view.copyLink:SetLabel(T('Copied'))
        end
    end, 'secondary', { width = 210, icon = 'copy' })
    view.copyLink.Left:Set(function() return signIn.Left() + signIn.Width() / 2 + Scale(6) end)
    LayoutHelpers.AtTopIn(view.copyLink, signIn, at.page)

    -- Signed in: the toolbar, the games, the details.
    local games = Group(page, 'online games')
    games.Left:Set(page.Left)
    games.Right:Set(page.Right)
    games.Top:Set(top)
    games.Bottom:Set(page.Bottom)
    view.games = games

    view.hostButton = Theme.Button(games, T('Create game'), function()
        launcher:OpenHostDialog()
    end, 'primary', { icon = 'plus' })
    LayoutHelpers.AtLeftTopIn(view.hostButton, games, 0, 0)

    view.search = Theme.TextField(games, low and 150 or 260, low and T('Search games') or T('Search games, maps, hosts'), 'search',
        40)
    view.search.Left:Set(function() return view.hostButton.Right() + Scale(low and 8 or 12) end)
    LayoutHelpers.AtTopIn(view.search, games, 0)
    view.search:OnChange(function()
        view.grid:ResetScroll()
        launcher:Refresh()
    end)

    view.filters = {}
    view.filterList = {}
    local lastFilter
    local sortWidth = 156
    local function OneRow()
        return ToolbarRows(view, low) == 1
    end
    view.toolbarOneRow = OneRow
    local function FilterLeft()
        return OneRow() and view.search.Right() + Scale(low and 8 or 18) or games.Left()
    end
    local function FilterTop()
        return OneRow() and games.Top() or view.hostButton.Bottom() + Scale(8)
    end
    local function SetSort(column, down)
        view.grid.sort:Set(column, down)
        view.grid:ScrollToFloat(1)
        launcher:Refresh()
    end
    view.sortBy = Theme.Button(games, T('Sort by'), function()
        local sort = view.grid.sort
        local items = { { T('Default order'), color = not sort.column and C.accent or C.text } }
        for _, column in kListColumns do
            local key = column[1]
            table.insert(items, { T(key), key = key, color = key == sort.column and C.accent or C.text })
        end
        Widgets.Dropdown(view.sortBy, items, function(item)
            SetSort(PickedSort(sort, item.key))
        end)
    end, 'secondary', { icon = 'chevronDown', size = 12 })
    -- At least sortWidth, wider when the column's name (or its translation) needs it.
    view.sortBy.Width:Set(function()
        local fit = Scale(32 + 8) + view.sortBy.text.Width() + view.sortBy.icon.Width()
        return math.max(Scale(sortWidth), fit)
    end)
    view.sortDirection = Theme.Button(games, '', function()
        local sort = view.grid.sort
        if sort.column then SetSort(sort.column, not sort.down) end
    end, 'secondary', { width = 34, icon = 'sortUp' })
    for _, entry in { { 'hidePrivate', T('Hide private') }, { 'hideModded', T('Hide sim mods') },
        { 'showStarted', T('Show started') } } do
        local key = entry[1]
        local box = Theme.Checkbox(games, entry[2], function(self)
            Prefs.SetToCurrentProfile('scfa_launcher_' .. key, self.on)
            view.grid:ResetScroll()
            launcher:Refresh()
        end)
        box:SetOn(Prefs.GetFromCurrentProfile('scfa_launcher_' .. key) and true or false)
        local after = lastFilter
        box.Left:Set(after and function() return after.Right() + Scale(18) end or FilterLeft)
        box.Top:Set(after and after.Top or FilterTop)
        view.filters[key] = box
        table.insert(view.filterList, box)
        lastFilter = box
    end
    if low then
        -- The toolbar stands over the list alone, beside the details: the filters open from one button.
        for _, box in view.filterList do
            Theme.SetVisible(box, false)
        end
        view.filterButton = Theme.Button(games, T('Filters'), function()
            local items = {}
            for _, box in view.filterList do
                table.insert(items, { box.label, box = box, ticked = box.on })
            end
            Widgets.Dropdown(view.filterButton, items, function(item)
                item.box:SetOn(not item.box.on)
                item.box.onToggle(item.box)
            end, { width = 190 })
        end, 'secondary', { width = 110, icon = 'chevronDown', caps = false })
        view.filterButton.Left:Set(FilterLeft)
        view.filterButton.Top:Set(FilterTop)
    end

    -- Grid or list.
    view.listButton = Theme.Button(games, '', function()
        view.grid:SetMode('list')
        launcher:Refresh()
    end, 'ghost', { icon = 'list', width = 34 })
    view.gridButton = Theme.Button(games, '', function()
        view.grid:SetMode('grid')
        launcher:Refresh()
    end, 'ghost', { icon = 'grid', width = 34 })
    LayoutHelpers.AtTopIn(view.listButton, games, 0)
    LayoutHelpers.AtTopIn(view.gridButton, games, 0)

    -- The details panel when there is room for it beside two tiles; else Join goes into the footer.
    local listArea = Group(games)
    listArea.Left:Set(games.Left)
    listArea.Top:Set(function()
        return view.sortBy.Bottom() + Scale(low and 8 or 16)
    end)
    listArea.Bottom:Set(function() return games.Bottom() - Scale(low and 20 or 30) end)
    local wide = function() return low or LayoutHelpers.InvScaleNumber(games.Width()) >= 940 end
    view.details = DetailsPanel(games, launcher)
    view.details.Right:Set(games.Right)
    view.details.Top:Set(low and games.Top or listArea.Top)
    view.details.Bottom:Set(games.Bottom)
    view.details.Width:Set(Scale(low and 270 or 320))
    view.details.Left:Set(function() return view.details.Right() - view.details.Width() end)
    listArea.Right:Set(function()
        return wide() and view.details.Left() - Scale(low and 12 or 16) or games.Right()
    end)
    view.gridButton.Right:Set(low and listArea.Right or games.Right)
    view.listButton.Right:Set(function() return view.gridButton.Left() - Scale(4) end)
    local firstFilter = view.filterButton or view.filterList[1]
    view.sortBy.Top:Set(function()
        return ToolbarRows(view, low) == 3 and firstFilter.Bottom() + Scale(8) or firstFilter.Top()
    end)
    view.sortDirection.Top:Set(view.sortBy.Top)
    view.sortBy.Right:Set(function() return view.sortDirection.Left() - Scale(4) end)
    view.sortDirection.Right:Set(function()
        return OneRow() and view.listButton.Left() - Scale(12) or view.gridButton.Right()
    end)
    view.wide = wide

    view.grid = GameGrid(listArea, launcher)
    LayoutHelpers.FillParent(view.grid, listArea)
    view.grid.Width:Set(function() return view.grid.Right() - view.grid.Left() end)
    view.grid.Height:Set(function() return view.grid.Bottom() - view.grid.Top() end)
    -- The teams of the game under the mouse, over the list; a finger is over nothing, the details show them.
    view.hover = HoverCard(games, launcher)
    if not Theme.Touch() then
        view.grid.onHover = function(item, cell)
            view.hover:Want(item, cell)
        end
    end

    -- What the list says when it has no games (loading, a failure and why): wrapped and centred, at most 640 wide.
    view.empty = Theme.Paragraph(listArea, 14, C.subtle)
    view.empty.centered = true
    local function Margin()
        return math.max(0, math.floor((listArea.Right() - listArea.Left() - Scale(640)) / 2))
    end
    view.empty.Left:Set(function() return listArea.Left() + Margin() end)
    view.empty.Right:Set(function() return listArea.Right() - Margin() end)
    view.empty.Top:Set(function()
        return listArea.Top() + math.floor((listArea.Bottom() - listArea.Top() - view.empty.Height()) / 2)
    end)
    -- While FAF's lobby connects and sends its games: dots over the message.
    view.loader = Theme.Loader(listArea)
    LayoutHelpers.AtHorizontalCenterIn(view.loader, listArea)
    view.loader.Bottom:Set(function() return view.empty.Top() - Scale(14) end)
    Theme.SetVisible(view.loader, false)
    -- FAF's lobby failed: the engine tries again by itself; this tries now.
    view.retryLobby = Theme.Button(listArea, T('Try again'), function()
        if rawget(_G, 'FafOnline_RetryLobby') then
            FafOnline_RetryLobby()
        end
        launcher:Refresh()
    end, 'secondary', { width = 150, icon = 'refresh' })
    LayoutHelpers.AtHorizontalCenterIn(view.retryLobby, listArea)
    view.retryLobby.Top:Set(function() return view.empty.Bottom() + Scale(18) end)
    Theme.SetVisible(view.retryLobby, false)

    view.footer = Theme.Cell(games, 12, C.subtle)
    view.footer.Left:Set(games.Left)
    view.footer.Right:Set(function() return listArea.Right() - Scale(150) end)
    view.footer.Bottom:Set(function() return games.Bottom() - Scale(low and 1 or 6) end)
    view.footerJoin = Theme.Button(games, T('Join'), function()
        if view.footerAction == 'cancel' then
            launcher:CancelServerRequest()
        elseif view.footerAction == 'rejoin' then
            launcher:Join({ source = 'server', uid = view.footerRejoin })
        else
            launcher:JoinSelected()
        end
    end, 'primary', { width = 120, height = low and 34 or 26 })
    view.footerJoin.Right:Set(listArea.Right)
    view.footerJoin.Bottom:Set(games.Bottom)
    --- The footer's button, shown or not. In a low window the games make room for it only then.
    view.ShowFooterJoin = function(self, shown)
        Theme.SetVisible(self.footerJoin, shown)
        if low and self.footerJoinShown ~= shown then
            self.footerJoinShown = shown
            listArea.Bottom:Set(function() return games.Bottom() - Scale(shown and 42 or 20) end)
        end
    end
end

--- One lobby of FafOnline_ServerGames() as the games list's item, or nil when it isn't listed (ended, failed or
--- stopped). The games list and /launcherservercardtest both make their items here.
function ServerGameItem(lobby)
    local state = nil
    if lobby.state == 'starting' or lobby.state == 'lobby' then
        state = 'open'
    elseif lobby.state == 'game' or lobby.state == 'playing' then
        state = 'playing'
    end
    if not state then
        return nil
    end
    return {
        source = 'server', uid = lobby.key, title = lobby.name ~= '' and lobby.name or lobby.key,
        map = lobby.map, players = lobby.humans, maxPlayers = lobby.humanSeats, featuredMod = '',
        host = lobby.host, state = state, password = lobby.password or false, joinable = lobby.joinable, why = lobby.why,
        seated = lobby.seated, minConnectionKBps = lobby.minConnectionKBps or 0,
    }
end

-- A welcome can precede the game list by several frames. While waiting, poll only the
-- native ready flag. A received list can be empty, or every game can be filtered out.
local function PendingGameList(status)
    local ready = rawget(_G, 'FafOnline_GameListReady')
    if ready and (status.signIn == 'working' or
        (status.signIn == 'signedin' and status.lobby ~= 'failed' and not ready())) then
        return ready
    end
end

local function RefreshOnline(launcher)
    local view = launcher.online
    if not view then
        return
    end
    if view.unavailable then
        return
    end
    local status = launcher.lastStatus -- Launcher:Refresh took it just now
    launcher.gameListPoll = PendingGameList(status)

    local signedIn = status.signIn == 'signedin'
    local waiting = status.signIn == 'waiting' or status.signIn == 'working'
    Theme.SetVisible(view.signIn, not signedIn)
    if signedIn and view.games:IsHidden() then
        Theme.SetVisible(view.games, true)
        -- The Show showed every piece the page keeps hidden (brackets of disabled buttons, the hover card).
        Theme.RepaintAll()
    else
        Theme.SetVisible(view.games, signedIn)
    end
    if not launcher.hosted and signedIn and status.login ~= '' and launcher.profileLogin ~= status.login then
        launcher.profileLogin = status.login
        local ok, why = pcall(ProfileForLogin, status.login)
        if not ok then
            WARN('LAUNCHER: the profile for ' .. status.login .. ' failed: ' .. tostring(why))
        end
    end
    local lobbyText = ({ off = 'not connected', connecting = 'connecting', signedin = 'FAF lobby connected',
        failed = 'FAF lobby failed' })[status.lobby] or status.lobby
    if status.server == 'test' then
        lobbyText = string.gsub(lobbyText, 'FAF lobby', 'test server')
    end
    -- The buttons' accounts again when the server or its sign-in changed (FafServers reads the kept sign-ins).
    local serverKey = tostring(status.server) .. '/' .. tostring(status.signIn)
    if view.serverChoices and view.serverChoices[1] and view.serverKey ~= serverKey then
        view.serverKey = serverKey
        local kept = {}
        for _, server in FafServers() do
            kept[server.name] = server.account
        end
        for _, choice in view.serverChoices do
            Theme.SetText(choice.text, ServerChoiceLabel(choice.server, kept[choice.server]))
        end
    end
    for _, choice in view.serverChoices or {} do
        choice.selected = choice.server == (status.server or 'main')
        choice:Paint(false)
    end

    if not signedIn then
        launcher.openGames = nil
        local haveCode = waiting and status.code ~= ''
        Theme.SetVisible(view.openPage, haveCode)
        Theme.SetVisible(view.copyLink, haveCode)
        if view.copiedAt and GetSystemTimeSeconds() - view.copiedAt > 2 then
            view.copiedAt = nil
            view.copyLink:SetLabel(T('Copy link'))
        end
        if haveCode then
            Theme.SetText(view.signHead, '')
            Theme.SetText(view.signText, T('Approve the sign-in in your browser. It shows this code:'))
            Theme.SetText(view.signCode, status.code)
            Theme.SetText(view.signUrl, status.url)
            -- How the hand-off to the browser went (the engine opens the page when the code comes).
            local pageOpen = status.pageOpen or ''
            local note, color = T('%d s left', status.secondsLeft), C.muted
            if pageOpen == 'opening' then
                note = T('Opening your browser...')
            elseif pageOpen == 'opened' then
                note = T('Opened in your browser. Not there? Copy the link.  (%d s left)',
                    status.secondsLeft)
            elseif pageOpen ~= '' then
                note, color = T("Your browser didn't open: %s. Copy the link into it.", pageOpen), C.bad
            end
            Theme.SetText(view.pageNote, note)
            Theme.SetColor(view.pageNote, color)
            view.signButton:SetLabel(T('Cancel'))
        else
            Theme.SetText(view.pageNote, '')
            Theme.SetText(view.signHead, waiting and T('Asking FAF') or T('Sign in to FAF'))
            Theme.SetText(view.signText, status.message ~= '' and status.message or
                T("Your browser opens FAF's page; the game signs in once you approve."))
            Theme.SetText(view.signCode, '')
            Theme.SetText(view.signUrl, '')
            view.signButton:SetLabel(waiting and T('Cancel') or T('Sign in with FAF'))
        end
        view.tabs:Set(view.tab, {})
        return
    end

    view.hostButton:SetEnabled(not launcher.hosted and status.lobby == 'signedin' and
        status.match ~= 'preparing' and status.match ~= 'running')
    launcher:Resume(status)
    local filter = string.lower(view.search.edit:GetText())
    view.search:Refresh()
    local hidePrivate = view.filters.hidePrivate.on
    local hideModded = view.filters.hideModded.on
    local showStarted = view.filters.showStarted.on

    if showStarted then launcher.openGames = nil end
    local listed = showStarted and FafOnline_Games() or GameCards.OpenGames(launcher)
    local all = {}
    for _, game in listed do
        game.source = 'faf'
        table.insert(all, game)
    end
    if rawget(_G, 'FafOnline_ServerGames') then
        for _, lobby in FafOnline_ServerGames() do
            local item = ServerGameItem(lobby)
            if item then
                table.insert(all, item)
            end
        end
    end
    local counts = { all = 0 }
    local items = {}
    local shownTotal = 0
    for _, game in all do
        if game.state == 'open' then
            counts.all = counts.all + 1
        end
        do
            local visible = (showStarted or game.state == 'open' or game.seated) and Matches(game, filter) and
                not (hidePrivate and (game.password or game.visibility == 'friends')) and
                not (hideModded and game.simMods and game.simMods > 0)
            if game.state == 'open' or showStarted then
                shownTotal = shownTotal + 1
            end
            if visible then
                game.key = game.source .. ':' .. game.uid
                game.color = WhyNotJoinable(game, status) and C.muted or nil
                table.insert(items, game)
            end
        end
    end
    table.sort(items, SortGames)
    view.tabs:Set(view.tab, counts)
    view.grid:SetItems(items)
    view.hover:Follow(items)
    -- A co-op game here shows its mission's name, which the Co-op page reads.
    if launcher.pages.coop then
        for _, game in items do
            if game.featuredMod == 'coop' then
                -- Give the game cards a frame to draw before constructing another page.
                if launcher.coopView then
                    launcher.coopView:WantMissions()
                else
                    launcher.preloadHint = launcher.preloadHint or 'coop'
                end
                break
            end
        end
    end

    local selected = nil
    for _, item in items do
        if item.key == view.grid.selectedKey then
            selected = item
        end
    end
    view.selected = selected
    local wide = view.wide()
    Theme.SetVisible(view.details, wide)
    if wide then
        view.details:ShowGame(selected, status)
    end

    local empty = ''
    -- FAF's lobby not there yet: the games are still on their way, whatever the filters say.
    local loading = status.lobby == 'connecting' or status.lobby == 'off' or launcher.gameListPoll ~= nil
    if loading and table.getn(items) == 0 then
        empty = status.lobby == 'off' and T('Connecting to the FAF lobby...') or T('Loading games from the FAF lobby...')
    elseif status.lobby == 'failed' and table.getn(items) == 0 then
        -- The engine's message starts with its own "the lobby: ".
        local why = string.gsub(status.lobbyMessage or '', '^the lobby: ', '')
        if status.lobbyKicked then
            -- Signed in elsewhere (FAF's own client, another game): Try again takes the session back.
            empty = T('%s. Try again takes this game back online.', (string.gsub(why, '%.$', '')))
        else
            local server = status.server == 'test' and T("the FAF test server's lobby") or T('the FAF lobby')
            empty = why ~= '' and T('No connection to %s: %s.', server, why) or T('No connection to %s.', server)
            if (status.lobbyRetryIn or 0) > 0 then
                empty = empty .. ' ' .. T('Trying again in %d s.', status.lobbyRetryIn)
            end
        end
    elseif table.getn(items) == 0 then
        if filter ~= '' or hidePrivate or hideModded then
            empty = T('No game matches the search and filters.')
        else
            empty = T('No open games right now. Create one.')
        end
    end
    if view.emptyText ~= empty or view.emptyFailed ~= (status.lobby == 'failed') then
        view.emptyText = empty
        view.emptyFailed = status.lobby == 'failed'
        view.empty:SetText(empty, status.lobby == 'failed' and C.bad or C.subtle)
    end
    Theme.SetVisible(view.loader, loading and table.getn(items) == 0)
    Theme.SetVisible(view.retryLobby, status.lobby == 'failed' and table.getn(items) == 0 and
        rawget(_G, 'FafOnline_RetryLobby') ~= nil)

    local footer
    local footerColor = C.subtle
    local request = launcher:FollowServerRequest(status)
    view.footerAction = request and request.action or nil
    view.footerRejoin = request and request.lobbyKey or nil
    if request then
        footer = request.text
        footerColor = request.color
    elseif launcher.hosted then
        footer = T('You stay connected to the lobby. Switching games requires confirmation.')
    elseif status.match == 'preparing' or status.match == 'running' then
        footer = status.matchMessage ~= '' and status.matchMessage or T('Starting the game')
        footerColor = C.accent
    elseif launcher.modInstall then
        footer = launcher.modInstall.message
        footerColor = C.accent
    elseif status.match == 'failed' and status.matchMessage ~= '' then
        footer = status.matchMessage
        footerColor = C.bad
    elseif launcher.lastError then
        footer = launcher.lastError
        footerColor = C.bad
    elseif launcher.resume then
        local mod = ModName(launcher.resume.mod)
        footer = launcher.resume.kind == 'join' and T('Joining the game on %s once the FAF lobby answers.', mod) or
            launcher.resume.kind == 'search' and T('Searching for a match once the FAF lobby answers.') or
            T('Creating your game on %s once the FAF lobby answers.', mod)
        footerColor = C.accent
    elseif loading then
        footer = T('Connecting to the FAF lobby. Create game unlocks once it answers.')
        footerColor = C.accent
    elseif selected and not wide then
        local why = WhyNotJoinable(selected, status)
        footer = why or T('%s on %s, hosted by %s', selected.title, MapTitle(selected.map), selected.host)
        footerColor = why and C.warn or C.text
    elseif selected and selected.source == 'faf' and selected.featuredMod ~= '' and
        selected.featuredMod ~= status.loadedMod and not WhyNotJoinable(selected, status) then
        footer = T("Joining starts the game again on %s's files.", ModName(selected.featuredMod))
        footerColor = C.accent
    else
        footer = Theme.Clicks('Showing %d of %d games. Click a game for details, double-click to join.',
            table.getn(items), shownTotal)
    end
    Theme.SetText(view.footer, footer)
    Theme.SetColor(view.footer, footerColor)
    view:ShowFooterJoin(view.footerAction ~= nil or not wide)
    view.footerJoin:SetLabel((view.footerAction == 'cancel' and T('Cancel')) or
        (view.footerAction == 'rejoin' and T('Rejoin')) or T('Join'))
    if view.footerAction then
        view.footerJoin:SetEnabled(not request.cancelling and status.match ~= 'preparing' and status.match ~= 'running')
    else
        view.footerJoin:SetEnabled(selected ~= nil and WhyNotJoinable(selected, status) == nil and
            status.match ~= 'preparing' and (launcher.hosted or status.match ~= 'running'))
    end
    view.listButton.icon:SetIcon('list', view.grid.mode == 'list' and C.accent or C.muted)
    view.gridButton.icon:SetIcon('grid', view.grid.mode == 'grid' and C.accent or C.muted)
    local sort = view.grid.sort
    view.sortBy:SetLabel(SortLabel(sort))
    view.sortDirection:SetIconName(sort.down and 'sortDown' or 'sortUp')
    view.sortDirection:SetEnabled(sort.column ~= nil)
end


-- ---------------------------------------------------------------------------------------------------------------
-- The host dialog.

--- The players a game on our servers needs: players against players, not one player against the AI (the control
--- service, the host and the game server check it too).
kMinServerPlayers = 2

-- What a queued request waits for (the host's `waiting_for`), as the player reads it.
local kWaitingFor = {
    games = Mark('The server runs as many player games as it takes at once; yours starts when one ends.'),
    cores = Mark('The server waits for free CPU cores for your game.'),
    memory = Mark('The server waits for free memory for your game.'),
    network = Mark('The server waits for network room for your game.'),
    ports = Mark('The server waits for a free network port.'),
}

-- The waiting window's game (map and players), kept for its later form, ShowServerJoinScreen.
local serverJoinSummary = ''
local kJoinBoxWidth = 540
local kJoinBoxHeight = 268

-- The waiting window's text, in both its forms: title, the game, the big line with the loader beside it, the detail.
local function JoinBoxContents(panel, summary, bigText, bigColor)
    local head = Theme.Title(panel, T('Your game on our server'), 18)
    LayoutHelpers.AtLeftTopIn(head, panel, 26, 22)
    local what = Theme.Cell(panel, 12, C.muted)
    LayoutHelpers.AtLeftTopIn(what, panel, 26, 52)
    LayoutHelpers.AtRightIn(what, panel, 26)
    what:SetText(summary or '')
    local big = Theme.Text(panel, bigText, 24, bigColor, true)
    LayoutHelpers.AtLeftTopIn(big, panel, 26, 86)
    local loader = Theme.Loader(panel)
    loader.Left:Set(function() return big.Right() + Scale(16) end)
    loader.Top:Set(function() return big.Top() + math.floor((big.Height() - loader.Height()) / 2) end)
    local detail = Theme.Paragraph(panel, 12, C.muted)
    LayoutHelpers.AtLeftTopIn(detail, panel, 26, 132)
    LayoutHelpers.AtRightIn(detail, panel, 26)
    return big, loader, detail
end

--- The window that follows a request for a game on our servers after Create game: its place in the host's queue and
--- what it waits for, the time waited, Cancel request and Hide (the online page's footer follows it on). Once the
--- launcher joins the game's lobby it says how the join goes (connecting to the game server, or why it failed); the
--- game server's answer replaces the launcher's screen, and ShowServerJoinScreen draws the window again in the same
--- place until the lobby has its state. It closes by itself when the request is gone, and back on the launcher.
function OpenWaitingBox(launcher, summary)
    if launcher.waitingBox then
        launcher.waitingBox:Destroy()
        launcher.waitingBox = false
    end
    local cover = Modal(launcher.root, kJoinBoxWidth, kJoinBoxHeight)
    local panel = cover.panel
    launcher.waitingBox = cover
    local asked = GetSystemTimeSeconds()
    serverJoinSummary = summary or ''

    local big, loader, detail = JoinBoxContents(panel, summary, T('Asking our server'), C.text)
    local elapsed = Theme.Cell(panel, 12, C.subtle)
    LayoutHelpers.AtLeftIn(elapsed, panel, 26)
    elapsed.Right:Set(function() return panel.Left() + Scale(220) end) -- a cell's width comes from both its edges
    LayoutHelpers.AtBottomIn(elapsed, panel, 30)

    local function Close()
        if launcher.waitingBox == cover then
            launcher.waitingBox = false
        end
        cover:Destroy()
    end
    local hide = Theme.Button(panel, T('Hide'), Close, 'secondary', { width = 110 })
    LayoutHelpers.AtRightIn(hide, panel, 26)
    LayoutHelpers.AtBottomIn(hide, panel, 22)
    local cancel = Theme.Button(panel, T('Cancel request'), function()
        launcher:CancelServerRequest()
    end, 'secondary', { width = 160 })
    cancel.Right:Set(function() return hide.Left() - Scale(12) end)
    LayoutHelpers.AtBottomIn(cancel, panel, 22)
    cover.cancelButton = cancel -- for the test walk

    local shownText = {}
    local function Say(control, key, text, color)
        if (key == 'big' or key == 'detail') and shownText[key] ~= text and text ~= '' then
            LOG('LAUNCHER: waiting window: ' .. text)
        end
        if control.lines then -- a paragraph: its colour goes with its text
            if shownText[key] ~= text or shownText[key .. ' colour'] ~= color then
                shownText[key], shownText[key .. ' colour'] = text, color
                control:SetText(text, color)
            end
            return
        end
        if shownText[key] ~= text then
            shownText[key] = text
            Theme.SetText(control, text)
        end
        if color then
            Theme.SetColor(control, color)
        end
    end
    local function Update()
        local request = rawget(_G, 'FafOnline_ServerRequest') and FafOnline_ServerRequest() or nil
        local status = FafOnline_Status()
        if not request then
            Close()
            return
        end
        -- The join (FollowServerRequest presses it once the request has the player's seat): this window says how it
        -- goes until the game server answers and its screen replaces the launcher's.
        local joining = status.match == 'preparing' or status.match == 'running'
        local tried = launcher.requestJoined == request.ref
        if joining or (tried and (status.match == 'failed' or launcher.lastError)) then
            Theme.SetVisible(cancel, false)
            Say(elapsed, 'elapsed', '')
            if joining then
                Theme.SetVisible(loader, true)
                Say(big, 'big', T('Joining your game'), C.accent)
                Say(detail, 'detail', (status.matchMessage ~= '' and status.matchMessage or
                    T('Connecting to the game server')) .. '.', C.muted)
            else
                Theme.SetVisible(loader, false)
                Say(big, 'big', T('Couldn\'t join your game'), C.bad)
                Say(detail, 'detail', status.match == 'failed' and status.matchMessage or tostring(launcher.lastError),
                    C.muted)
                hide:SetLabel(T('Close'))
            end
            return
        end
        if request.joined then
            Close() -- back on the launcher from its lobby or game
            return
        end
        local over = request.state == 'ended' or request.state == 'refused' or request.state == 'cancelled' or
            request.state == 'failed'
        local waited = math.floor(GetSystemTimeSeconds() - asked)
        Say(elapsed, 'elapsed', over and '' or
            T('Waiting %d:%02d', math.floor(waited / 60), math.mod(waited, 60)))
        Theme.SetVisible(loader, not over)
        if over then
            local title = T(({ ended = Mark('Your game has ended'), cancelled = Mark('Request cancelled'),
                refused = Mark('Our server refused the game'), failed = Mark('The request failed') })[request.state])
            Say(big, 'big', title, (request.state == 'refused' or request.state == 'failed') and C.bad or C.text)
            Say(detail, 'detail', request.message or '', C.muted)
            Theme.SetVisible(cancel, false)
            hide:SetLabel(T('Close'))
            return
        end
        cancel:SetEnabled(not request.cancelling and request.state ~= 'game')
        if request.cancelling then
            Say(big, 'big', T('Cancelling'), C.text)
            Say(detail, 'detail', '', C.muted)
        elseif request.state == 'queued' then
            local position = request.position or 0
            local place = T('In line')
            if position == 1 then
                place = T('Next in line')
            elseif position > 1 then
                place = T('%s in line', Lang.Ordinal(position))
            end
            Say(big, 'big', place, C.accent)
            local ahead = ''
            if position > 1 then
                ahead = N(position - 1, '%d request waits ahead of yours.', '%d requests wait ahead of yours.') .. ' '
            end
            local waitingFor = kWaitingFor[request.waitingFor or '']
            local why = waitingFor and T(waitingFor) or
                (position == 1 and T('It starts as soon as the server has room.') or '')
            Say(detail, 'detail', ahead .. why, C.muted)
        elseif request.state == 'downloading' then
            -- The server doesn't have the map: it fetches it from FAF's map vault, then the game starts as usual.
            local done, total = request.downloadDone or 0, request.downloadTotal or 0
            local got = T('%.1f MB so far', done / 1048576)
            if done <= 0 then
                got = T('starting the download')
            elseif total > 0 then
                got = T('%.1f of %.1f MB (%d%%)', done / 1048576, total / 1048576,
                    math.floor(100 * done / total))
            end
            Say(big, 'big', T('Getting the map'), C.accent)
            Say(detail, 'detail', T("Our server doesn't have this map yet and is downloading it from FAF's map " ..
                'vault: %s. It keeps the map for later games.', got), C.muted)
        elseif request.state == 'starting' then
            Say(big, 'big', T('Starting your game'), C.accent)
            Say(detail, 'detail', T('The server is starting the game; its lobby opens in a few seconds.'), C.muted)
        elseif request.state == 'lobby' or request.state == 'game' then
            Say(big, 'big', T('Your game is ready'), C.accent)
            Say(detail, 'detail', T('Joining its lobby.'), C.muted)
        else
            Say(big, 'big', T('Asking our server'), C.text)
            Say(detail, 'detail', '', C.muted)
        end
    end
    -- Updated a few times a second on a control of its own (a hidden one gets no frames).
    local ticker = Group(panel)
    ticker:DisableHitTest()
    LayoutHelpers.SetDimensions(ticker, 1, 1)
    LayoutHelpers.AtLeftTopIn(ticker, panel, 0, 0)
    local since = 1
    ticker:SetNeedsFrameUpdate(true)
    ticker.OnFrame = function(self, delta)
        since = since + delta
        if since >= 0.25 then
            since = 0
            local ok, err = pcall(Update)
            if not ok then
                WARN('LAUNCHER: the waiting window failed: ' .. tostring(err))
                ticker:SetNeedsFrameUpdate(false)
            end
        end
    end
    Update()
    cover.Close = Close
    return cover
end

--- The waiting window once the launcher's screen is gone, same size and place, so a join reads as one window from
--- Create game to the lobby: SERVERROOM_StartForLauncher (ServerRoomUi.cpp) shows it on the bare frame when the game
--- server answers, in place of FAF's empty gpgnet screen, and the lobby hook (/scfa/lua/ui/lobby/lobby.lua) in place of
--- FAF's "Trying to connect" dialog, which the lobby closes (`:Close()`) once it has its state. `onLeave`: a Leave
--- button. Returns the window.
function ShowServerJoinScreen(parent, bigText, detailText, onLeave)
    parent = parent or GetFrame(0)
    local cover = Theme.Rect(parent, 'e0020508')
    LayoutHelpers.FillParent(cover, parent)
    Theme.SizeFromEdges(cover)
    cover.Depth:Set(function() return parent.Depth() + 500 end)
    cover.HandleEvent = function(self, event)
        return true
    end
    local panel = Theme.Panel(cover, C.panel, C.lineStrong, 'pop')
    LayoutHelpers.SetDimensions(panel, kJoinBoxWidth, kJoinBoxHeight)
    LayoutHelpers.AtCenterIn(panel, parent)
    panel.Depth:Set(function() return cover.Depth() + 1 end)
    Theme.Brackets(panel, C.accent, true)
    local _, _, detail = JoinBoxContents(panel, serverJoinSummary, bigText, C.accent)
    detail:SetText(detailText or '', C.muted)
    if onLeave then
        local leave = Theme.Button(panel, T('Leave'), function()
            onLeave()
        end, 'secondary', { width = 110 })
        LayoutHelpers.AtRightIn(leave, panel, 26)
        LayoutHelpers.AtBottomIn(leave, panel, 22)
    end
    LOG('LAUNCHER: waiting window: ' .. tostring(bigText))
    cover.Close = function(self)
        self:Destroy()
    end
    return cover
end

local function MapFolder(scenarioPath)
    local _, _, folder = string.find(scenarioPath or '', '^/maps/([^/]+)/')
    return folder and string.lower(folder) or nil
end

-- Where the pieces of Create game stand, in units from its panel's corner: `edge` the margin at the sides, the captions
-- of the fields as {left, top} with each field 16 under its own, `side` the right end of the fields and `maps` the left
-- one of the maps. In one column, or in a low window in two, with the buttons under them and the maps down the whole
-- right side.
local kHostRoomy = { edge = 26, head = 22, note = 52, places = 14, title = { 26, 84 }, second = { 26, 144 },
    seatsNote = { 204, 168 }, mods = { 26, 204 }, modNote = 92, sees = { 26, 322 }, rating = { 26, 382 }, side = 366,
    maps = 400, mapTop = 100, field = 340, choice = 166, limit = 100, picture = 124, bottom = 22 }
local kHostLow = { edge = 22, head = 14, note = 42, places = 10, title = { 22, 64 }, second = { 214, 64 },
    seatsNote = { 214, 118 }, mods = { 22, 124 }, modNote = 52, sees = { 22, 200 }, rating = { 214, 200 }, side = 398,
    maps = 428, mapTop = 64, field = 184, choice = 88, limit = 52, picture = 84, bottom = 14 }

local function OpenHostDialog(launcher)
    local status = FafOnline_Status()
    local frameWidth, frameHeight = FrameUnits()
    local low = Theme.Low()
    local at = low and kHostLow or kHostRoomy
    local cover = Modal(launcher.root, math.min(low and 940 or 820, frameWidth - (low and 16 or 24)),
        low and frameHeight - 16 or math.max(452, math.min(580, frameHeight - 24)))
    local panel = cover.panel
    launcher.hostDialog = cover

    -- What stays where it is whatever is picked, as a table (ui.lua): the head, the captions, the fields and the map's
    -- picture and name. The choices, the map list and the buttons are made below.
    local function Spot(spot, right, down)
        return { left = spot[1] + right, top = spot[2] + down }
    end
    local fixedSpecs = {
        { 'title', id = 'head', text = T('Create game'), size = low and 18 or 20, at = { left = at.edge, top = at.head } },
        { 'label', id = 'note', text = T("Hosted on FAF: players on FAF's own client see it and can join."), size = 12,
            color = C.muted, at = { left = at.edge, top = at.note } },
        { 'caption', text = T('Title'), at = Spot(at.title, 0, 0) },
        { 'field', id = 'title', width = at.field, hint = T("The game's name"), maxChars = 60, at = Spot(at.title, 0, 16) },
        { 'caption', id = 'passwordLabel', text = T('Password'), at = Spot(at.second, 0, 0) },
        { 'field', id = 'password', width = at.field, hint = T('None: anyone can join'), icon = 'lock', maxChars = 40,
            at = Spot(at.second, 0, 16) },
        { 'caption', text = T('Featured mod'), at = Spot(at.mods, 0, 0) },
        { 'caption', id = 'visLabel', text = T('Who sees it'), at = Spot(at.sees, 0, 0) },
        { 'caption', id = 'seatsLabel', text = T('Players'), at = Spot(at.second, 0, 0) },
        { 'caption', id = 'ratingLabel', text = T('Rating range'), at = Spot(at.rating, 0, 0) },
        { 'field', id = 'min', width = at.limit, hint = T('Any'), maxChars = 5, at = Spot(at.rating, 0, 16) },
        { 'label', id = 'dash', text = '-', size = 14, color = C.subtle,
            at = Spot(at.rating, at.limit + (low and 4 or 8), 23) },
        { 'field', id = 'max', width = at.limit, hint = T('Any'), maxChars = 5,
            at = Spot(at.rating, at.limit + (low and 14 or 22), 16) },
        { 'checkbox', id = 'enforce', label = T('Enforce'), at = Spot(at.rating, 2 * at.limit + (low and 22 or 36), 16) },
        -- on the player's own computer: the join code others need (the master server hands out seats only with it)
        { 'caption', id = 'codeLabel', text = T('Join code'), at = Spot(at.sees, 0, 0) },
        { 'field', id = 'code', width = at.side - at.edge, hint = T('None: anyone signed in can join'), icon = 'lock',
            maxChars = 40, at = Spot(at.sees, 0, 16) },
    }
    -- the map: its picture, its name and facts beside it, the search under it (or beside it, low)
    if not low then
        table.insert(fixedSpecs, { 'caption', text = T('Map'), at = { left = at.maps, top = 84 } })
    end
    table.insert(fixedSpecs, { 'custom', id = 'frame', make = function(parent)
        local frame = Theme.Panel(parent, C.field, C.line)
        frame.Height:Set(Scale(at.picture))
        frame.Width:Set(Scale(at.picture))
        MapPicture(frame)
        return frame
    end, at = { left = at.maps, top = at.mapTop } })
    table.insert(fixedSpecs, { 'text', id = 'mapTitle', size = 15, color = C.text, bold = true,
        at = { rightOf = { 'frame', 14 }, right = at.edge, alignTop = 'frame' } })
    table.insert(fixedSpecs, { 'text', id = 'mapInfo', size = 12, color = C.muted,
        at = { alignLeft = 'mapTitle', right = at.edge, below = { 'mapTitle', 4 } } })
    table.insert(fixedSpecs, { 'field', id = 'mapSearch', width = 300, hint = T('Search maps'), icon = 'search', maxChars = 40,
        at = { left = not low and at.maps or nil, alignLeft = low and 'mapTitle' or nil, right = at.edge } })
    local fixed = UI.Build(panel, fixedSpecs)
    local note = fixed.note
    -- Where it runs: on FAF (the players' games link to each other), or on one of our servers, which runs the game and
    -- sends each player what their army sees. Our servers only when a control service of ours is set up.
    local where = 'faf'
    local whereChoices = {}
    local ApplyWhere -- below
    local canServer = rawget(_G, 'FafOnline_RequestServerGame') ~= nil and (status.serverCount or 0) > 0
    -- 'own': a server this game starts on the player's own computer, listed on our master server (docs/servers/CLIENT_SERVER.md).
    local places = { { 'faf', T('On FAF P2P') }, { 'server', T('Client-Server') } }
    if canServer and rawget(_G, 'FafOnline_HostServerGame') then
        table.insert(places, { 'own', T('On my PC') })
    end
    if canServer then
        local count = table.getn(places)
        for i, entry in places do
            local value = entry[1]
            local choice = Theme.Choice(panel, entry[2], 150, function(self)
                where = value
                for _, other in whereChoices do
                    other.selected = other.value == value
                    other:Paint(false)
                end
                ApplyWhere()
            end)
            choice.value = value
            choice.selected = value == where
            choice:Paint(false)
            -- Above the description's line, so a long one never runs under them.
            LayoutHelpers.AtRightTopIn(choice, panel, at.edge + (count - i) * 158, at.places)
            whereChoices[i] = choice
        end
    end
    cover.whereChoices = whereChoices -- for the test walk

    --- Places `control` right and down of the caption that stands at `spot`.
    local function Place(control, spot, right, down)
        LayoutHelpers.AtLeftTopIn(control, panel, spot[1] + right, spot[2] + down)
    end

    local titleField = fixed.title
    titleField.edit:SetText(Prefs.GetFromCurrentProfile('scfa_host_title') or
        (status.login ~= '' and T("%s's game", status.login) or T('My game')))
    titleField:Refresh()
    local passwordLabel, passwordField = fixed.passwordLabel, fixed.password

    local modChoices = {}
    local modNoteRefresh = nil -- set once the note exists
    local chosenMod = SwitchMod.ModForMaps(status)
    chosenMod = chosenMod ~= '' and chosenMod or 'faf'
    for i, mod in FeaturedMods do
        local id = mod.id
        local choice = Theme.Choice(panel, mod.name, at.choice, function(self)
            chosenMod = id
            for _, other in modChoices do
                other.selected = other.id == id
                other:Paint(false)
            end
            if modNoteRefresh then
                modNoteRefresh()
            end
        end)
        choice.id = id
        local ready, why = ModFiles(id, status)
        choice.enabled = ready or (GameCards.CanInstallMod and GameCards.CanInstallMod(id, status) and true or false)
        choice.why = why
        choice.selected = id == chosenMod
        choice:Paint(false)
        local perRow = low and 4 or 2
        Place(choice, at.mods, math.mod(i - 1, perRow) * (at.choice + 8), 16 + math.floor((i - 1) / perRow) * 38)
        modChoices[i] = choice
    end
    local modNote = Theme.Cell(panel, 11, C.subtle)
    Place(modNote, at.mods, 0, at.modNote)
    modNote.Right:Set(function() return panel.Left() + Scale(at.side) end)
    local tip = Theme.Tip(panel, 340)
    -- What the pick means (a new start on another featured mod's files, where they can't change in place) under the
    -- choices; why a greyed one can't be picked in a tip by it.
    local function ModNote(hovered)
        if hovered and not hovered.enabled then
            tip:Say(ModName(hovered.id) .. ': ' .. tostring(hovered.why) .. '.', C.warn, hovered)
            return
        end
        tip:Quiet()
        if chosenMod ~= status.loadedMod and not SwitchMod.Possible(chosenMod) then
            Theme.SetText(modNote, T("The game starts again on %s's files, then creates it.", ModName(chosenMod)))
            Theme.SetColor(modNote, C.accent)
        else
            Theme.SetText(modNote, '')
        end
    end
    for _, choice in modChoices do
        local this = choice
        this.onDisabledHover = function(over)
            ModNote(over and this or nil)
        end
    end
    modNoteRefresh = function() ModNote() end
    ModNote()
    cover.modChoices = modChoices -- for the test walk

    local visLabel = fixed.visLabel
    local visibility = 'public'
    local visChoices = {}
    for i, entry in { { 'public', T('Everyone') }, { 'friends', T('Friends only') } } do
        local value = entry[1]
        local choice = Theme.Choice(panel, entry[2], at.choice, function(self)
            visibility = value
            for _, other in visChoices do
                other.selected = other.value == value
                other:Paint(false)
            end
        end)
        choice.value = value
        choice.selected = value == visibility
        choice:Paint(false)
        Place(choice, at.sees, (i - 1) * (at.choice + 8), 16)
        visChoices[i] = choice
    end

    -- On our server: how many of the map's start spots are players. Our servers host players against players, so 2
    -- or more; the AI (Rush) takes the spots left. Remembered between dialogs (0: every spot a player).
    local seatsLabel = fixed.seatsLabel
    local wantedPlayers = Prefs.GetFromCurrentProfile('scfa_server_players') or 0
    local shownSpots = 0 -- the picked map's start spots (ShowMap, below)
    local function PlayersOn(spots)
        if wantedPlayers < kMinServerPlayers or wantedPlayers > spots then
            return spots
        end
        return wantedPlayers
    end
    local playersButton
    local playersNote = Theme.Cell(panel, 11, C.subtle)
    playersNote.Left:Set(function() return panel.Left() + Scale(at.seatsNote[1]) end)
    playersNote.Right:Set(function() return panel.Left() + Scale(at.side) end)
    LayoutHelpers.AtTopIn(playersNote, panel, at.seatsNote[2])
    local function RefreshPlayers()
        if shownSpots < kMinServerPlayers then
            playersButton:SetLabel(T('Players'))
            Theme.SetText(playersNote, N(shownSpots, 'This map has %d start spot: too few.',
                'This map has %d start spots: too few.'))
            Theme.SetColor(playersNote, C.warn)
            return
        end
        local players = PlayersOn(shownSpots)
        playersButton:SetLabel(N(players, '%d player', '%d players'))
        if where == 'own' then
            Theme.SetText(playersNote, players < shownSpots and
                N(shownSpots - players, '%d spot stays empty', '%d spots stay empty') or '')
        else
            Theme.SetText(playersNote, players < shownSpots and T('AI (Rush) takes the other %d', shownSpots - players)
                or T('No AI'))
        end
        Theme.SetColor(playersNote, C.subtle)
    end
    local function SetPlayers(players)
        wantedPlayers = players >= shownSpots and 0 or players
        Prefs.SetToCurrentProfile('scfa_server_players', wantedPlayers)
        RefreshPlayers()
    end
    playersButton = Theme.Button(panel, T('Players'), function()
        local items = {}
        for n = kMinServerPlayers, math.max(kMinServerPlayers, shownSpots) do
            table.insert(items, { N(n, '%d player', '%d players'), key = n,
                color = n == PlayersOn(shownSpots) and C.accent or C.text })
        end
        Widgets.Dropdown(playersButton, items, function(item)
            SetPlayers(item.key)
        end, { width = 166 })
    end, 'secondary', { width = 166, icon = 'chevronDown', size = 12 })
    Place(playersButton, at.second, 0, 16)
    cover.SetPlayers = SetPlayers -- for the test walk

    local ratingLabel, minField, dash, maxField, enforce = fixed.ratingLabel, fixed.min, fixed.dash, fixed.max, fixed.enforce

    -- What each place takes: FAF's own settings, or the seats on our server (its game runs FAF's files, open to all).
    local fafOnly = { passwordLabel, passwordField, minField, dash, maxField, enforce, visLabel, ratingLabel }
    for _, choice in visChoices do
        table.insert(fafOnly, choice)
    end
    local serverOnly = { seatsLabel, playersButton, playersNote }
    local codeLabel, codeField = fixed.codeLabel, fixed.code
    local ownOnly = { codeLabel, codeField }
    ApplyWhere = function()
        local onServer = where == 'server' or where == 'own'
        for _, control in fafOnly do
            Theme.SetVisible(control, not onServer)
        end
        for _, control in serverOnly do
            Theme.SetVisible(control, onServer)
        end
        for _, control in ownOnly do
            Theme.SetVisible(control, where == 'own')
        end
        RefreshPlayers()
        for _, choice in modChoices do
            if onServer then
                choice.enabledBefore = choice.enabledBefore == nil and choice.enabled or choice.enabledBefore
                choice.enabled = choice.id == 'faf'
                choice.why = choice.id == 'faf' and choice.why or T("Our servers run FAF's own game files")
                choice.selected = choice.id == 'faf'
            else
                if choice.enabledBefore ~= nil then
                    choice.enabled = choice.enabledBefore
                end
                choice.selected = choice.id == chosenMod
            end
            choice:Paint(false)
        end
        local notes = {
            faf = T("Hosted on FAF: players on FAF's own client see it and can join."),
            server = T('Client-server: our server runs the game and shows each player what their army sees. ' ..
                "FAF's game list doesn't show it."),
            own = T('Client-server on this PC: players join it from our games list. Others need UDP port 27300 open ' ..
                'to this PC.'),
        }
        Theme.SetText(note, notes[where])
        modNoteRefresh()
    end
    ApplyWhere()

    -- The maps on this computer, by name, under the search.
    local right = function() return panel.Right() - Scale(at.edge) end
    local mapLeft = function() return panel.Left() + Scale(at.maps) end
    local frame, mapTitle, mapInfo, mapSearch = fixed.frame, fixed.mapTitle, fixed.mapInfo, fixed.mapSearch
    mapSearch.Width:Set(function() return mapSearch.Right() - mapSearch.Left() end)
    mapSearch.Top:Set(function() return frame.Bottom() + (low and -mapSearch.Height() or Scale(12)) end)
    -- Under the search: how many players, how big, in which order (remembered between dialogs).
    local mapPlayers = Prefs.GetFromCurrentProfile('scfa_host_map_players') or 0
    local mapSize = Prefs.GetFromCurrentProfile('scfa_host_map_size') or 0
    local mapSort = Prefs.GetFromCurrentProfile('scfa_host_map_sort') or 'name'
    local kPlayerChoices = { { T('Any players'), 0 }, { T('%d players', 2), 2 }, { T('%d players', 4), 4 },
        { T('%d players', 6), 6 }, { T('%d players', 8), 8 }, { T('%d+ players', 10), 10 } }
    local kSizeChoices = { { T('Any size'), 0 }, { T('%d km', 5), 5 }, { T('%d km', 10), 10 }, { T('%d km', 20), 20 },
        { T('%d km', 40), 40 }, { T('%d km', 81), 81 } }
    local kSortChoices = { { T('By name'), 'name' }, { T('By players'), 'players' }, { T('By size'), 'size' } }
    local function ChoiceText(choices, value)
        for _, choice in choices do
            if choice[2] == value then
                return choice[1]
            end
        end
        return choices[1][1]
    end
    local FillMaps -- below
    local mapList -- below
    local function Selector(choices, get, set, key, index)
        local button
        button = Theme.Button(panel, ChoiceText(choices, get()), function()
            local items = {}
            for _, choice in choices do
                table.insert(items, { choice[1], key = choice[2], color = choice[2] == get() and C.accent or C.text })
            end
            Widgets.Dropdown(button, items, function(item)
                set(item.key)
                Prefs.SetToCurrentProfile(key, item.key)
                button:SetLabel(item[1])
                mapList:ResetScroll()
                FillMaps()
            end, { width = 140 })
        end, 'secondary', { width = 106, icon = 'chevronDown', size = 12 })
        button.Left:Set(function() return mapLeft() + Scale((index - 1) * 112) end)
        button.Top:Set(function() return mapSearch.Bottom() + Scale(8) end)
        return button
    end

    local paths = {}
    for _, path in DiskFindFiles('/maps', '*_scenario.lua') do
        table.insert(paths, path)
    end
    table.sort(paths)
    local last = Prefs.GetFromCurrentProfile('scfa_host_map') or Prefs.GetFromCurrentProfile('LastScenario') or
        UIUtil.defaultScenario
    -- Each map's name, players and size from its scenario, read once per dialog (all of them: the filters need them).
    local names = {}
    local facts = {}
    local function Facts(path)
        if facts[path] == nil then
            local ok, scenario = pcall(import('/lua/ui/maputil.lua').LoadScenario, path)
            local fact = { players = 0, km = 0 }
            if ok and scenario then
                names[path] = scenario.name and LOC(scenario.name) or false
                if scenario.size then
                    fact.km = math.floor(math.max(scenario.size[1], scenario.size[2]) / 51.2 + 0.5)
                end
                local standard = scenario.Configurations and scenario.Configurations.standard
                if standard and standard.teams and standard.teams[1] then
                    fact.players = table.getn(standard.teams[1].armies or {})
                end
            else
                names[path] = false
            end
            facts[path] = fact
        end
        return facts[path]
    end
    local function NameOf(path)
        Facts(path)
        return names[path] or MapFolder(path) or path
    end
    local function ShowMap(item)
        if not item then
            return
        end
        shownSpots = Facts(item.path).players
        RefreshPlayers()
        frame:SetMap(item.folder)
        Theme.SetText(mapTitle, NameOf(item.path))
        local scenario = LocalScenario(item.folder)
        local info = item.folder
        if scenario and scenario.size then
            info = info .. T('  -  %d x %d km', math.floor(scenario.size[1] / 51.2 + 0.5),
                math.floor(scenario.size[2] / 51.2 + 0.5))
        end
        if scenario and scenario.Configurations and scenario.Configurations.standard and
            scenario.Configurations.standard.teams and scenario.Configurations.standard.teams[1] then
            info = info .. '  -  ' ..
                N(table.getn(scenario.Configurations.standard.teams[1].armies or {}), '%d player', '%d players')
        end
        Theme.SetText(mapInfo, info)
    end
    mapList = VirtualList(panel, {
        { Mark('Map'), 0.42, function(item) return NameOf(item.path) end },
        { Mark('Players'), 0.18, function(item) return Facts(item.path).players > 0 and tostring(Facts(item.path).players) or '' end,
            C.muted },
        { Mark('Size'), 0.14, function(item) return Facts(item.path).km > 0 and T('%d km', Facts(item.path).km) or '' end,
            C.muted },
        { Mark('Folder'), 0.26, function(item) return item.folder end, C.subtle },
    }, function(item, double)
        ShowMap(item)
    end, { sort = false }) -- it has a choice of its own for the order
    mapList.Left:Set(mapLeft)
    mapList.Right:Set(right)
    mapList.Top:Set(function() return mapSearch.Bottom() + Scale(8 + 34 + 10) end)
    mapList.Bottom:Set(function() return panel.Bottom() - Scale(low and at.bottom or 76) end)
    mapList.selectedKey = last
    FillMaps = function()
        local filter = string.lower(mapSearch.edit:GetText())
        local items = {}
        for _, path in paths do
            local folder = MapFolder(path)
            local fact = Facts(path)
            local players = mapPlayers == 0 or (mapPlayers >= 10 and fact.players >= 10) or fact.players == mapPlayers
            local size = mapSize == 0 or fact.km == mapSize
            if folder and players and size and (filter == '' or string.find(folder, filter, 1, true) or
                string.find(string.lower(names[path] or ''), filter, 1, true)) then
                table.insert(items, { key = path, path = path, folder = folder, name = string.lower(NameOf(path)),
                    players = fact.players, km = fact.km })
            end
        end
        table.sort(items, function(a, b)
            if mapSort == 'players' and a.players ~= b.players then
                return a.players > b.players
            elseif mapSort == 'size' and a.km ~= b.km then
                return a.km > b.km
            end
            return a.name < b.name
        end)
        mapList:SetItems(items)
    end
    cover.mapList = mapList -- for the test walk
    cover.FilterMaps = function(players, size, sort)
        mapPlayers, mapSize, mapSort = players, size, sort
        FillMaps()
    end
    Selector(kPlayerChoices, function() return mapPlayers end, function(v) mapPlayers = v end, 'scfa_host_map_players', 1)
    Selector(kSizeChoices, function() return mapSize end, function(v) mapSize = v end, 'scfa_host_map_size', 2)
    Selector(kSortChoices, function() return mapSort end, function(v) mapSort = v end, 'scfa_host_map_sort', 3)
    mapSearch:OnChange(function()
        mapList:ResetScroll()
        FillMaps()
    end)
    FillMaps()
    for _, item in mapList.items do
        if item.key == last then
            mapList:ScrollSetTop(nil, mapList:IndexOf(item.key) - 3)
            ShowMap(item)
        end
    end

    -- Why Create game didn't go: wrapped onto lines left of the buttons, or over them.
    local errorText = Theme.Paragraph(panel, 12, C.bad)
    errorText.Left:Set(function() return panel.Left() + Scale(at.edge) end)
    errorText.Right:Set(function() return low and panel.Left() + Scale(at.side) or panel.Right() - Scale(340) end)
    errorText.Top:Set(function() return panel.Bottom() - Scale(low and 88 or 62) end)

    local function Close()
        launcher.hostDialog = false
        cover:Destroy()
    end
    cover.Close = Close
    local cancel = Theme.Button(panel, T('Cancel'), Close, 'secondary', { width = 120 })
    LayoutHelpers.AtRightIn(cancel, panel, at.edge)
    if low then
        cancel.Right:Set(function() return panel.Left() + Scale(at.side) end)
    end
    LayoutHelpers.AtBottomIn(cancel, panel, at.bottom)
    local host = Theme.Button(panel, T('Create game'), function()
        local map = mapList:Selected()
        if not map then
            errorText:SetText(T('Pick a map.'))
            return
        end
        local request = {
            title = titleField.edit:GetText(),
            map = map.folder,
            mod = chosenMod,
            visibility = visibility,
            password = passwordField.edit:GetText(),
            ratingMin = tonumber(minField.edit:GetText()),
            ratingMax = tonumber(maxField.edit:GetText()),
            enforceRating = enforce.on,
        }
        if request.title == '' then
            errorText:SetText(T('The game needs a title.'))
            return
        end
        Prefs.SetToCurrentProfile('scfa_host_title', request.title)
        Prefs.SetToCurrentProfile('scfa_host_map', map.path)
        if where == 'own' then
            local spots = Facts(map.path).players
            if spots < kMinServerPlayers then
                errorText:SetText(T('Pick a map with %d or more start spots.', kMinServerPlayers))
                return
            end
            if not launcher:HostServerGame({ name = request.title, map = map.folder, scenario = map.path,
                seats = PlayersOn(spots), code = codeField.edit:GetText() }, errorText) then
                return
            end
            Close()
            launcher:Refresh()
            return
        end
        if where == 'server' then
            local spots = Facts(map.path).players
            if spots < kMinServerPlayers then
                errorText:SetText(T('Games on our servers are for %d or more players; pick a map with more start ' ..
                    'spots.', kMinServerPlayers))
                return
            end
            local players = PlayersOn(spots)
            local seats = {}
            for i = 2, spots do
                table.insert(seats, i <= players and 'human' or 'rush')
            end
            local ok, why = launcher:RequestServerGame({ map = map.folder, seats = seats })
            if not ok then
                errorText:SetText(tostring(why))
                return
            end
            LOG('LAUNCHER: asked our server for ' .. map.folder .. ' with ' .. players .. ' players and ' ..
                (spots - players) .. ' AI')
            Close()
            OpenWaitingBox(launcher, NameOf(map.path) .. '  -  ' .. N(players, '%d player', '%d players') ..
                (players < spots and (', ' .. T('%d AI', spots - players)) or ''))
            launcher:Refresh()
            return
        end
        local ok, why = launcher:HostRequest(request)
        if not ok then
            errorText:SetText(tostring(why))
            return
        end
        LOG('LAUNCHER: hosting ' .. request.map .. ' on ' .. request.mod)
        Close()
        launcher:Refresh()
    end, 'primary', { width = 170 })
    host.Right:Set(function() return cancel.Left() - Scale(12) end)
    LayoutHelpers.AtBottomIn(host, panel, at.bottom)
    cover.createButton = host -- for the test walk
    cover.PickMap = function(folder) -- for the test walk
        for _, item in mapList.items do
            if item.folder == folder then
                mapList.selectedKey = item.key
                mapList:ScrollSetTop(nil, mapList:IndexOf(item.key) - 3)
                ShowMap(item)
                return true
            end
        end
        return false
    end

    return cover
end

local function AskPassword(launcher, game)
    local function Join(dialog)
        local password = dialog.nodes.field.edit:GetText()
        dialog:Close()
        launcher:Join(game, password)
    end
    UI.Dialog(launcher.root, { width = 460, height = 210, children = {
        { 'title', text = T('Password'), size = 16, at = { left = 24, top = 20 } },
        { 'text', text = T('%s needs a password.', game.title), size = 13, color = C.muted,
            at = { left = 24, top = 54, right = 24 } },
        { 'field', id = 'field', width = 412, hint = T('Password'), icon = 'lock', maxChars = 40,
            at = { left = 24, top = 84 },
            focus = true, onEnter = Join },
        { 'button', id = 'cancel', label = T('Cancel'), width = 110, at = { right = 24, bottom = 20 },
            onClick = function(dialog)
                JoinObserve.Clear()
                dialog:Close()
            end },
        { 'button', label = T('Join'), kind = 'primary', width = 110, at = { leftOf = 'cancel', gap = 10, bottom = 20 },
            onClick = Join },
    } })
end

-- ---------------------------------------------------------------------------------------------------------------
-- The launcher.

local Launcher = {}
Launcher.__index = Launcher

--- A page owns its controls and keeps its selection between visits. A deep link, a test or the
--- mission list on Custom Games can also need a view before its tab has been selected.
function Launcher:PageView(name)
    local page = self.pages[name]
    if not page then return nil end
    local field = name == 'matchmaking' and 'matchView' or name .. 'View'
    local module = self.pendingPages[name]
    if module then
        self.pendingPages[name] = nil
        Theme.SetVisible(page, true)
        local ok, why = pcall(function()
            import('/scfa/modules/lua/ui/launcher/' .. module .. '.lua').Build(self, page)
        end)
        if not ok or not self[field] then
            WARN('LAUNCHER: the ' .. name .. ' page failed to build: ' .. tostring(why))
            self[field], self.pages[name] = nil, nil
            page:Destroy()
            return nil
        end
        Theme.SetVisible(page, false)
    end
    return self[field]
end

-- Front tabs first, then the less common destinations on their strips. One hidden page at
-- a time, using the same builder as a click. A click never waits for the queue.
local kPreloadOrder = { 'chat', 'replays', 'maps', 'mods', 'leaderboards', 'units', 'matchmaking', 'coop',
    'options', 'news', 'contacts', 'training', 'lan', 'tournaments', 'events', 'links', 'changelog' }

function Launcher:PreloadStep(delta)
    -- The menu over a lobby room builds a page only when it is opened: the host can start the game any moment.
    if self.hosted or self.preloadDone or self.gameListPoll or self.screen or self.hostDialog or self.resume or
        self.watching then
        return
    end
    self.preloadDelay = self.preloadDelay - delta
    if self.preloadDelay > 0 then return end

    local name = self.preloadHint
    self.preloadHint = nil
    if not (name and self.pendingPages[name]) then
        name = nil
        for _, key in kPreloadOrder do
            if self.pendingPages[key] then
                name = key
                break
            end
        end
    end
    if not name then
        self.preloadDone = true
        return
    end
    self.preloadDelay = 0.08
    self:PageView(name)
end

--- What the player asked for while the menu battle loaded, done now that it is over. A replay asked for on the
--- Replays page goes on there (built now if it was still waiting), so its map download and any failure show on it.
function Launcher:ResumeAfterBattle(kept)
    local method = self[kept.method]
    if not method then
        return
    end
    LOG('LAUNCHER: after the battle: ' .. kept.method)
    local view = kept.method == 'WatchReplay' and self:PageView('replays')
    if view and view.WatchPath then
        self:Replays()
        view:WatchPath(unpack(kept.args or {}))
        return
    end
    local ok, why = method(self, unpack(kept.args or {}))
    -- The page or dialog that asked went with the battle, so nothing else says why it doesn't go on.
    if ok == false and why then
        WARN('LAUNCHER: ' .. kept.method .. ' after the battle: ' .. tostring(why))
        if self.notify then
            self.notify:Add('update', T('Game not started'), tostring(why))
        end
    end
end

function Launcher:SetHomeEscape()
    local launcher = self
    import('/lua/ui/uimain.lua').SetEscapeHandler(function()
        -- The Esc that just closed Watch the battle (or the 3D view) doesn't also ask to exit.
        if launcher.unwatchedAt and GetSystemTimeSeconds() - launcher.unwatchedAt < 0.4 then
            return
        end
        launcher:Exit()
    end)
end

function Launcher:Refresh()
    if self.low ~= Theme.Low() and not self.resume then
        -- The window became low, or stopped being it: every page is laid out for the one or the other.
        self.low = Theme.Low()
        LOG('LAUNCHER: built again for a ' .. (self.low and 'low' or 'high') .. ' window')
        ForkThread(function()
            if current == self then
                CreateUI(self.buildFafMenu)
            end
        end)
        return
    end
    -- FAF's sign-in and connection, taken on every page: the front end is built again after a game, on the page it was
    -- on, and the top bar, the status bar and every page read them from here.
    if Online() then
        self.lastStatus = FafOnline_Status()
        if not self.hosted then self:TakePendingJoin() end
        self:FollowPartySearch()
        -- A search that waits for the lobby goes on from any page: the player may look at the queues meanwhile.
        if self.resume and self.resume.kind == 'search' then
            self:Resume(self.lastStatus)
        end
    end
    -- Only the page on screen: a page's refresh shows its own pieces, and a piece shown under a hidden page still
    -- draws over the one on screen.
    local ok, err = true, nil
    if self.page == 'online' then
        ok, err = pcall(RefreshOnline, self)
    end
    if not ok and not self.refreshFailed then
        self.refreshFailed = true
        WARN('LAUNCHER: the online page failed to update: ' .. tostring(err))
    end
    local pageView = self.activeView
    if pageView then
        local done, why = pcall(pageView.Refresh, pageView)
        if not done and not self.pageFailed then
            self.pageFailed = true
            WARN('LAUNCHER: the ' .. self.page .. ' page failed to update: ' .. tostring(why))
        end
    end
    if self.status then
        self.status:Update()
    end
    if self.topBar then
        self.topBar:Update(self.lastStatus)
    end
    if self.notify then
        self.notify:Poll()
    end
    if self.updates then
        self.updates:Poll()
    end
end

function Launcher:SelectGame(key)
    if self.online and self.online.grid then
        self.online.grid.selectedKey = key
        self.lastError = false
        self:Refresh()
    end
end

function Launcher:OpenHostDialog()
    if self.hostDialog then
        return
    end
    self.lastError = false
    local ok, err = pcall(OpenHostDialog, self)
    if not ok then
        WARN('LAUNCHER: the host dialog failed: ' .. tostring(err))
        if self.hostDialog then
            self.hostDialog:Destroy()
            self.hostDialog = false
        end
        Message(self.root, T('Create game'), T('The dialog failed to open: %s', tostring(err)))
    end
end

--- Hosts `request` on FAF. On another featured mod than the loaded one, the game goes to its files first and hosts it
--- there (RestartOn keeps the request for it).
function Launcher:HostRequest(request)
    local first = SearchFirst(FafOnline_Status()) -- FAF's lobby lets a player who searches host no game either
    if first then
        return false, first
    end
    if Battle.Leave('HostRequest', { request }) then
        return true
    end
    -- FAF's newer game files staged (updates.lua): they go into place first, without a restart, and the front end
    -- built on them hosts the request. Not possible now (a file in use): no game on the old files.
    if self.updates then
        local go, why = self.updates:BeforeMatch({ method = 'HostRequest', args = { request } })
        if not go then
            return false, why
        elseif go == 'later' then
            return true
        end
    end
    local status = FafOnline_Status()
    -- Another featured mod's files: the game goes to them first.
    if request.mod and request.mod ~= '' and request.mod ~= status.loadedMod then
        local action = { kind = 'host' }
        for key, value in request do
            action[key] = value
        end
        return self:RestartOn((request.mod and request.mod ~= '') and request.mod or status.loadedMod, action)
    end
    local ok, why = FafOnline_Host(request)
    if not ok then
        return false, T('FAF refused: %s', tostring(why))
    end
    return true
end

--- On my PC: the engine needs a free session. Keep the request while the battle ends and the dialog closes.
function Launcher:HostServerGame(request, errorText)
    if Battle.Leave('HostServerGame', { request }) then
        return true
    end
    local ok, why = FafOnline_HostServerGame(request)
    if not ok then
        local message = T('Could not start the server: %s', tostring(why))
        if errorText then
            errorText:SetText(message)
        else
            Message(self.root, T('Create game'), message)
        end
        return false
    end
    LOG('LAUNCHER: hosting ' .. request.map .. ' on this PC for ' .. request.seats .. ' players')
    return true
end

--- Asks our control service for a game the player hosts (FafOnline_RequestServerGame); the online page's footer
--- follows it, and once its lobby has the player's seat the launcher joins it.
function Launcher:RequestServerGame(request)
    -- A game version this build doesn't support: no server game it couldn't join (Join checks the files again).
    local blocked = self.updates and self.updates:VersionBlock()
    if blocked then
        return false, blocked
    end
    local ok, why = FafOnline_RequestServerGame(request)
    if not ok then
        return false, T('Our server refused: %s', tostring(why))
    end
    self.requestJoined = false
    self.requestEndShown = false
    return true
end

function Launcher:CancelServerRequest()
    local ok, why = FafOnline_CancelServerRequest()
    if not ok then
        self.lastError = T('Could not cancel: %s', tostring(why))
    end
    self:Refresh()
end

local kRequestStates = {
    sending = Mark('Asking our server for the game'),
    downloading = Mark('Our server is downloading the map'),
    queued = Mark('Waiting for a free game server'),
    starting = Mark('Our server is starting the game'),
    lobby = Mark('The game is ready on our server'),
    game = Mark('Your game on our server is running'),
}

-- Issue #802: what the game found out about reaching a server it hosts (FafOnline_HostedGame().reachCause); the
-- causes that leave players outside, drawn as a warning.
local kReachWarns = { carriernat = true, doublenat = true, notforwarded = true, notyet = true }
local kReachTexts = {
    direct = Mark('this PC has a public address: players should be able to join on UDP port %d'),
    forwarded = Mark('the router forwards UDP port %d (%s): players should be able to join'),
    carriernat = Mark("the router forwards UDP port %d, but your provider shares one outside address between customers: players can't join; host the game on our servers instead"),
    doublenat = Mark('the router forwards UDP port %d, but another router stands in front of it: forward the port there too, or host the game on our servers'),
    notforwarded = Mark("the router didn't open UDP port %d by itself: unless you forwarded it to this PC, players can't join"),
    notyet = Mark("the router hasn't answered yet: unless UDP port %d is forwarded to this PC, players can't join"),
    off = Mark('opening the port by the game is off (net_PortMapping 0): forward UDP port %d to this PC'),
}

--- The player's request for a game on our servers, for the footer: { text, color, active, cancelling }, or nil. Joins
--- its lobby once it has the player's seat (once per request); a finished one is shown for 8 s, then forgotten.
function Launcher:FollowServerRequest(status)
    if self.hosted or not rawget(_G, 'FafOnline_ServerRequest') then
        return nil
    end
    local request = FafOnline_ServerRequest()
    if not request then
        -- A game hosted on this PC (FafOnline_HostServerGame): its server loads, then the game joins it by itself.
        local hosted = rawget(_G, 'FafOnline_HostedGame') and FafOnline_HostedGame()
        if hosted and hosted.joining then
            -- Issue #802: whether other players can reach it (the router's forward, the STUN check), once known.
            local said = kReachTexts[hosted.reachCause or '']
            if said then
                return { text = T('Starting the game server on this PC') .. ': ' ..
                    T(said, hosted.reachPort or 0, hosted.reachProtocol or ''),
                    color = kReachWarns[hosted.reachCause] and C.warn or C.muted, active = true }
            end
            return { text = T('Starting the game server on this PC'), color = C.muted, active = true }
        end
        return nil
    end
    local over = request.state == 'ended' or request.state == 'refused' or request.state == 'cancelled' or
        request.state == 'failed'
    if over then
        self.requestEndShown = self.requestEndShown or GetSystemTimeSeconds()
        if GetSystemTimeSeconds() - self.requestEndShown > 8 then
            FafOnline_ForgetServerRequest()
            return nil
        end
        local text = T(({ ended = Mark('Your game on our server has ended.'), cancelled = Mark('Request cancelled.'),
            refused = Mark('Our server refused the game'), failed = Mark('The request failed') })[request.state])
        if request.message ~= '' and request.state ~= 'ended' and request.state ~= 'cancelled' then
            text = text .. ': ' .. request.message
        end
        return { text = text, color = (request.state == 'refused' or request.state == 'failed') and C.bad or C.muted }
    end
    if request.ready and not self.requestJoined and status.match ~= 'preparing' and status.match ~= 'running' then
        self.requestJoined = request.ref
        LOG('LAUNCHER: our server\'s game ' .. request.lobbyKey .. ' is ready; joining')
        self:Join({ source = 'server', uid = request.lobbyKey })
    end
    if status.serverGame and (status.match == 'preparing' or status.match == 'running') then
        return nil -- the match's own line says how it goes
    end
    local text = kRequestStates[request.state] and T(kRequestStates[request.state]) or
        T('Our server: %s', tostring(request.state))
    local action = 'cancel'
    if request.left and (request.state == 'lobby' or request.state == 'game') then
        -- The server took the player out of it when they left; it goes on (the AI plays on) until it ends.
        text = request.state == 'lobby' and T('You left the lobby of your game on our server') or
            T('You left your game on our server; it goes on without you')
        action = nil
    elseif request.joined and (request.state == 'lobby' or request.state == 'game') and request.lobbyKey ~= '' then
        -- Joined once (or found open from before): the player may go back in.
        text = request.state == 'lobby' and T('Your game on our server waits in its lobby') or
            T('Your game on our server is running')
        action = 'rejoin'
    elseif request.state == 'game' then
        action = nil -- a started game can't be cancelled; it ends in the game
    end
    if request.state == 'queued' and request.position > 0 then
        text = text .. ' ' .. (request.position == 1 and T('(1, next)') or T('(%d in line)', request.position))
    elseif request.state == 'downloading' and (request.downloadTotal or 0) > 0 then
        text = text .. string.format(' (%d%%)', math.floor(100 * (request.downloadDone or 0) / request.downloadTotal))
    end
    if request.cancelling then
        text = T('Cancelling the request')
    end
    return { text = text .. '.', color = C.accent, action = action, cancelling = request.cancelling,
        lobbyKey = request.lobbyKey }
end

--- Added in our engine implementation: a co-op mission (map folder `folder`) played alone and offline, on FAF's co-op
--- files (the game goes to them first), as the campaign plays one: FAF's campaign session with the difficulty
--- and faction the Co-op page chose (LobbyOpt_Difficulty, LastFaction), the empty Coop partner slots left out as a
--- co-op lobby leaves them, and the co-op lobby's other options at their defaults.
function Launcher:PlayCoopAlone(folder)
    local status = rawget(_G, 'FafOnline_Status') and FafOnline_Status() or {}
    if rawget(_G, 'FafOnline_Status') and status.loadedMod ~= 'coop' then
        return self:RestartOn('coop', { kind = 'coopsolo', map = folder, mod = 'coop' })
    end
    local ok, why = pcall(function()
        -- A copy of its own: the session writes into the scenario, and LocalScenario's is the launcher's cached one.
        local known = Widgets.LocalScenario(folder)
        if not known or not known.file then
            error('the map ' .. tostring(folder) .. ' isn\'t on this computer')
        end
        local scenario = import('/lua/ui/maputil.lua').LoadScenario(known.file)
        if not scenario then
            error('the map ' .. tostring(folder) .. ' can\'t be read')
        end
        local difficulty = tonumber(Prefs.GetFromCurrentProfile('LobbyOpt_Difficulty')) or 3
        local faction = tonumber(Prefs.GetFromCurrentProfile('LastFaction')) or 1
        local session = import('/lua/singleplayerlaunch.lua').SetupCampaignSession(scenario, difficulty, faction)
        local players = {}
        for _, player in session.teamInfo do
            local army = player.ArmyName or ''
            if player.Human or (not string.find(army, '^Coop%d') and not string.find(army, '^Player%d')) then
                table.insert(players, player)
            end
        end
        session.teamInfo = players
        local options = session.scenarioInfo.Options
        local lobbyOptions = import('/lua/ui/lobby/lobbyOptions.lua')
        for _, list in { lobbyOptions.globalOpts or {}, lobbyOptions.teamOptions or {} } do
            for _, option in list do
                local value = option.values and option.values[option.default or 1]
                -- A value's key may be false (AllowObservers, which the engine reads as a bool): no `and/or` here.
                if type(value) == 'table' then
                    value = value.key
                end
                if option.key and options[option.key] == nil and value ~= nil then
                    options[option.key] = value
                end
            end
        end
        session.scenarioMods = import('/lua/mods.lua').GetCampaignMods(scenario)
        LOG('LAUNCHER: co-op alone: ' .. tostring(folder) .. ', difficulty ' .. difficulty .. ', faction ' .. faction ..
            ', ' .. table.getn(players) .. ' armies')
        LaunchSinglePlayerSession(session)
    end)
    if not ok then
        WARN('LAUNCHER: co-op alone: ' .. tostring(why))
    end
    return ok, why
end

--- A FAF tutorial (trainingpage.lua): its scenario `technicalName` started offline on FAF's tutorials featured mod, as
--- the FAF client starts it (/map); on other game files the game goes to the tutorials' first.
function Launcher:StartTutorial(technicalName)
    local status = rawget(_G, 'FafOnline_Status') and FafOnline_Status() or {}
    if status.loadedMod ~= 'tutorials' then
        return self:RestartOn('tutorials', { kind = 'tutorial', map = technicalName, mod = 'tutorials' })
    end
    local ok, why = pcall(function()
        import('/lua/singleplayerlaunch.lua').StartCommandLineSession(technicalName, false)
    end)
    LOG('LAUNCHER: tutorial ' .. tostring(technicalName) .. ': ' .. tostring(ok) .. (ok and '' or (' ' .. tostring(why))))
    if not ok then
        return false, T("The tutorial didn't start: %s", tostring(why))
    end
    return true
end

--- FAF's staged game files into place without a restart (updates.lua ApplyGameFiles); the battle's pending action
--- after it ended for them (battle.lua Leave) comes here. False and why when what waited for them, `after`, is lost:
--- the files alone are tried again by themselves.
function Launcher:ApplyGameFiles(after)
    if self.updates then
        -- This runs after the battle ended for it: a Leave this launcher asked for while the battle's load flag still
        -- stood (before Battle.FrontEnd) is over too.
        self.updates.leavingBattle = false
        local version = import('/scfa/modules/lua/ui/launcher/updates.lua').StagedGameVersion()
        local ok, why = self.updates:ApplyGameFiles(after)
        if not ok and after then
            return false, T("FAF game version %s is downloaded but can't be installed yet (%s): close the other " ..
                "game or FAF's client, then try again.", tostring(version), tostring(why))
        end
        return ok
    end
    return false
end

--- Downloads an add-on featured mod's missing game files (FafGameFiles_InstallMod), tracks progress in
--- `self.modInstall`, clears the cached ModFiles entry when ready, and retries RestartOn with `installed = true`.
function Launcher:InstallModAndRestart(mod, action)
    if self.modInstall then
        if self.modInstall.mod == mod then
            self.modInstall.action = action
            return true
        end
        return false, T("Already downloading %s's game files.", ModName(self.modInstall.mod))
    end
    local key = 'mod-' .. mod
    local existing = rawget(_G, 'FafGameFiles_State') and FafGameFiles_State() or nil
    if not (existing and existing.state == 'working' and existing.key == key) then
        local started, why = FafGameFiles_InstallMod(mod)
        if not started then
            return false, T("Can't download %s's game files: %s", ModName(mod), tostring(why))
        end
    end
    self.modInstall = { mod = mod, action = action, message = T("Downloading %s's game files...", ModName(mod)) }
    local function ReportError(text)
        self.lastError = text
        if self.coopView then
            self.coopView.statusText = text
            self.coopView.statusColor = C.bad
        end
        if self.Refresh then
            self:Refresh()
        end
    end
    ForkThread(function()
        local state = FafGameFiles_State()
        while state and state.state == 'working' and state.key == key do
            if self.left or (current and current ~= self) then
                return
            end
            local pct = nil
            if state.total and state.total > 0 then
                pct = math.floor((state.received or 0) * 100 / state.total)
                if pct >= 100 and (state.received or 0) < state.total then
                    pct = 99
                end
                pct = math.min(100, pct)
            end
            local multi = (state.count or 0) > 1
            local index = math.max(1, state.index or 1)
            if multi and pct then
                self.modInstall.message = T("Downloading %s's game files (%d/%d)... %d %%", ModName(mod), index,
                    state.count, pct)
            elseif multi then
                self.modInstall.message = T("Downloading %s's game files (%d/%d)...", ModName(mod), index, state.count)
            elseif pct then
                self.modInstall.message = T("Downloading %s's game files... %d %%", ModName(mod), pct)
            else
                self.modInstall.message = T("Downloading %s's game files...", ModName(mod))
            end
            WaitSeconds(0.25)
            state = FafGameFiles_State()
        end
        local install = self.modInstall
        self.modInstall = nil
        if self.left or (current and current ~= self) then
            return
        end
        if not state or state.key ~= key or state.state ~= 'ready' then
            local why
            if state and state.key ~= key then
                why = T('another download took its place')
            else
                why = state and state.message and state.message ~= '' and tostring(state.message) or
                    T("no answer from FAF's content server")
            end
            ReportError(T("Can't download %s's game files: %s", ModName(mod), why))
            return
        end
        if GameCards.ForgetModFiles then
            GameCards.ForgetModFiles(mod)
        end
        local nowStatus = rawget(_G, 'FafOnline_Status') and FafOnline_Status() or {}
        if nowStatus.match == 'preparing' or nowStatus.match == 'running' then
            ReportError(T("%s's game files are installed; not switching, as a game started meanwhile.", ModName(mod)))
            return
        end
        -- The menu battle that still loads is nothing the player does.
        while Battle.Loading() and not Battle.InBattle() do
            WaitSeconds(0.25)
            if self.left or (current and current ~= self) then
                return
            end
        end
        -- It took a while: a lobby, changed options or a dialog the player opened meanwhile stays.
        if self.updates and not self.updates:SafeToRebuild() then
            ReportError(T("%s's game files are installed; not switching while you are doing something else. Choose it again to switch.",
                ModName(mod)))
            return
        end
        local ok, why = self:RestartOn(mod, install.action, true)
        if not ok and why then
            ReportError(tostring(why))
        end
    end)
    return true
end

--- Goes to the files of the featured mod `mod` and on with `action` there (Resume): in place where that is possible
--- (switchmod.lua), else with a new start of the game. False and why when it can't.
function Launcher:RestartOn(mod, action, installed)
    -- Asked first: the menu battle doesn't end for a change that can't be made. Matches play on FAF's usual files, so
    -- the way to those stays open during a search.
    local first = mod ~= 'faf' and SearchFirst(FafOnline_Status())
    if first then
        return false, first
    end
    if rawget(_G, 'FafOnline_FeaturedModFiles') then
        local files, missing = FafOnline_FeaturedModFiles(mod)
        if not files then
            local addon
            if GameCards.IsAddonMod then
                addon = GameCards.IsAddonMod(mod)
            else
                addon = mod ~= '' and mod ~= 'faf' and mod ~= 'fafbeta' and mod ~= 'fafdevelop'
            end
            if not installed and rawget(_G, 'FafGameFiles_InstallMod') and addon and GameCards.CanReachMod(mod) then
                local status = rawget(_G, 'FafOnline_Status') and FafOnline_Status() or {}
                if (status.loadedMod or '') ~= '' then
                    if status.signIn ~= 'signedin' then
                        return false, T("Can't switch to %s: sign in to FAF first so its game files can be downloaded.",
                            ModName(mod))
                    end
                    return self:InstallModAndRestart(mod, action)
                end
            end
            return false, T("Can't switch to %s: %s", ModName(mod), tostring(missing))
        end
    end
    if SwitchMod.Possible(mod) then
        if Battle.Leave('RestartOn', { mod, action }) then
            return true
        end
        -- With Cleanup: a thread that still waits (for the menu battle, the sim speed) must not take this launcher for
        -- the one on screen.
        local switched, refused = SwitchMod.Switch(mod, action, function()
            self.left = true -- what a thread of it was getting (a replay's map, a queue's maps) starts nothing now
            self:StopSounds()
            Cleanup()
        end)
        if switched then
            return true
        end
        LOG('LAUNCHER: not on the files of ' .. mod .. ' in place: ' .. tostring(refused))
        if Look.Platform() == 'android' then -- the app can't start itself again
            return false, T("Can't switch to %s: %s", ModName(mod), tostring(refused))
        end
    end
    if not rawget(_G, 'FafOnline_RestartOn') then
        return false, T("This build can't switch featured mod.")
    end
    -- In place a search goes on; a new start ends it, which is right only for the way to its match.
    first = action.kind ~= 'search' and SearchFirst(FafOnline_Status())
    if first then
        return false, first
    end
    local ok, why = FafOnline_RestartOn(mod, action)
    if not ok then
        return false, T("Can't switch to %s: %s", ModName(mod), tostring(why))
    end
    LOG('LAUNCHER: starting again on ' .. mod .. ' to ' .. tostring(action.kind))
    if rawget(_G, 'SavePreferences') then
        SavePreferences()
    end
    -- In the next frame: the dialog or page that asked still goes on and repaints its controls.
    ForkThread(function()
        self:StopSounds()
        self.root:Destroy()
        ExitApplication()
    end)
    return true
end

local function InParty()
    local party = rawget(_G, 'FafOnline_Party') and FafOnline_Party() or {}
    return table.getn(party.members or {}) > 1
end

--- FAF's matchmaker makes its matches on FAF's usual files, which its own client gets before any search: on those of
--- another featured mod a match found would end for everybody in it.
local function OnMatchFiles()
    local mod = rawget(_G, 'FafOnline_Status') and FafOnline_Status().loadedMod or ''
    return mod == '' or mod == 'faf'
end

--- Goes to the files that matches play on and searches in `queue` there (Resume). True when it does, false when it's on
--- them already, false and why when it can't.
function Launcher:LeaveForSearch(queue)
    if OnMatchFiles() then
        return false
    end
    -- A check or an update of the files it leaves refuses the change in place (as HostRequest).
    if queue and self.updates then
        local go, why = self.updates:BeforeMatch({ method = 'SearchQueue', args = { queue } })
        if not go then
            return false, why
        elseif go == 'later' then
            return true
        end
    end
    return self:RestartOn('faf', { kind = 'search', queue = queue, party = InParty(), mod = 'faf' })
end

--- A party's leader searches for everybody in it, so the search can start while this player's game is on other files.
--- It goes to the usual ones (LeaveForSearch); when it can't, the search ends here, not the match for the others.
function Launcher:FollowPartySearch()
    local state = rawget(_G, 'FafOnline_Queues') and FafOnline_Queues().state
    -- Once a match was found, only a change in place is quick enough.
    local searching = (state == 'searching' or (state == 'found' and SwitchMod.Possible('faf'))) and not OnMatchFiles()
    if searching == self.followed then
        return
    end
    if searching then
        -- Neither while a match still ends (these menus can stand before that) nor while the files are being checked:
        -- the next refresh asks again.
        local match = self.lastStatus.match
        if match == 'preparing' or match == 'running' or match == 'ending' or
            (rawget(_G, 'FafGameFiles_UpdateState') and FafGameFiles_UpdateState().state == 'working') then
            return
        end
        -- A waiting update of the files it leaves goes into place first; the menus built on it follow the search.
        if self.updates and self.updates.stagedGameVersion then
            local applied, note = self.updates:ApplyGameFiles()
            if applied and note ~= 'nothing staged' then
                self.followed = true
                return
            end
        end
    end
    self.followed = searching
    local going, why = false, nil
    if searching then
        going, why = self:LeaveForSearch()
    end
    if going or not why then
        return
    end
    WARN('LAUNCHER: the search stops, as the game is not on the files of its matches: ' .. tostring(why))
    self:ShowPage('matchmaking')
    local view = self:PageView('matchmaking')
    if view then
        view.notice = T('The search was stopped: %s', tostring(why))
        view:StopAll()
    end
end

--- On another featured mod's files (RestartOn): goes on at once with what needs no FAF lobby, so also for a player who
--- isn't signed in to FAF. A join or a new game online waits for the lobby (RefreshOnline).
function Launcher:ResumeWithoutLobby()
    local kind = self.resume and self.resume.kind
    if kind == 'campaign' or kind == 'coopsolo' or kind == 'tutorial' or kind == 'lan' then
        self:Resume({})
    end
end

--- On another featured mod's files (RestartOn): what the launcher was doing, once FAF's lobby answers. Given up after
--- 5 minutes (signing in again can take a while).
function Launcher:Resume(status)
    local resume = self.resume
    if not resume or self.resumeHeld then
        return
    end
    -- A restart only to put new FAF game files in place (updates.lua RestartForGameFiles) has nothing left to do.
    if resume.kind == 'gamefiles' then
        self.resume = false
        return
    end
    if GetSystemTimeSeconds() - self.resumeSince > 300 then
        self.resume = false
        self.lastError = resume.kind == 'join' and T('Gave up waiting for the FAF lobby to join the game.') or
            resume.kind == 'search' and T('Gave up waiting for the FAF lobby to search for a match.') or
            T('Gave up waiting for the FAF lobby to create the game.')
        return
    end
    -- A replay on its own game files (FafOnline_PlayReplayOn) needs no FAF lobby either.
    if resume.kind == 'watch' then
        self.resume = false
        self.resumed = 'watch'
        resumedThisStart = self.resumed
        local ok, why = self:WatchReplay(resume.path)
        if not ok then
            self.lastError = T('Could not play the replay on its own game files: %s', tostring(why))
            self:ReturnFromReplayFiles()
        end
        return
    end
    -- A co-op mission played alone needs no FAF lobby either: it starts once the launcher is up on co-op's files.
    if resume.kind == 'coopsolo' then
        self.resume = false
        self.resumed = 'coopsolo'
        resumedThisStart = self.resumed
        local ok, why = self:PlayCoopAlone(resume.map)
        if not ok then
            self.lastError = why
        end
        return
    end
    -- The game's own campaign or a skirmish, back on the usual files (LeaveMissionFiles).
    if resume.kind == 'campaign' then
        self.resume = false
        self.resumed = 'campaign'
        resumedThisStart = self.resumed
        self:ShowPage(resume.page or 'coop')
        self[resume.what](self, resume.map)
        return
    end
    -- A LAN game, hosted or joined on its own files (lanpage.lua).
    if resume.kind == 'lan' then
        self.resume = false
        self.resumed = 'lan'
        resumedThisStart = self.resumed
        self:ShowPage('lan')
        self.lanView:Play(resume)
        return
    end
    -- A tutorial needs no FAF lobby: it starts as soon as the launcher is up on the tutorial's files.
    if resume.kind == 'tutorial' then
        self.resume = false
        self.resumed = 'tutorial'
        resumedThisStart = self.resumed
        local ok, why = self:StartTutorial(resume.map)
        if not ok then
            self.lastError = why
        end
        return
    end
    if status.lobby ~= 'signedin' or status.match == 'preparing' or status.match == 'running' then
        return
    end
    -- The game's sim mods are in FAF's list (AskForMods), which comes some frames after the sign-in.
    if resume.kind == 'join' and PendingGameList(status) then
        return
    end
    -- And so do the matchmaker's queues.
    if resume.kind == 'search' and table.getn(FafOnline_Queues().queues or {}) == 0 then
        return
    end
    self.resume = false
    if resume.kind == 'host' then
        resume.kind = nil
        -- The featured mod's own files are checked first, as before a join, and can say a newer game version than the
        -- ones the host was checked on. HostRequest hosts it once the check is done.
        local ok, why = 'go', nil
        if self.updates then
            ok, why = self.updates:BeforeMatch({ method = 'HostRequest', args = { resume } })
        end
        if ok == 'go' then
            ok, why = FafOnline_Host(resume)
        end
        self.resumed = 'host ' .. tostring(ok)
        resumedThisStart = self.resumed
        if ok then
            LOG('LAUNCHER: hosting ' .. tostring(resume.map) .. ' on ' .. tostring(resume.mod) ..
                (ok == 'later' and ' once its game files are checked' or ' after the restart'))
        else
            self.lastError = T('Could not create the game on %s: %s', ModName(resume.mod), tostring(why))
        end
    elseif resume.kind == 'join' then
        self.resumed = 'join'
        resumedThisStart = self.resumed
        LOG('LAUNCHER: joining game ' .. tostring(resume.uid) .. ' after the restart')
        if resume.observe then
            JoinObserve.Request(resume.uid)
        end
        self:Join({ source = 'faf', uid = resume.uid, featuredMod = resume.mod }, resume.password)
    elseif resume.kind == 'search' then
        self.resumed = 'search'
        resumedThisStart = self.resumed
        self:ShowPage('matchmaking')
        local view = self:PageView('matchmaking')
        if resume.party and not InParty() then
            -- FAF's lobby takes a player who leaves it out of the party: no search alone instead.
            if view then
                view.notice = T("The game started again on FAF's usual files, which matches play on, and that ended " ..
                    'your party. Get together again, then search.')
                view:Refresh()
            end
        elseif resume.queue then
            self:SearchQueue(resume.queue)
        end
    end
end

--- On a replay's own game files: starts the game again on the files it was first started on, and quits this one.
function Launcher:ReturnFromReplayFiles()
    ForkThread(function()
        WaitSeconds(1)
        if current ~= self then
            return -- the front end was built again meanwhile; that launcher decides
        end
        local ok, why = FafOnline_ReturnFromReplayFiles()
        if not ok then
            WARN("LAUNCHER: can't go back to FAF's current game files: " .. tostring(why))
            self.lastError = T("Could not go back to FAF's current game files: %s", tostring(why))
            return
        end
        LOG("LAUNCHER: back to FAF's current game files after the replay")
        if rawget(_G, 'SavePreferences') then
            SavePreferences()
        end
        self:StopSounds()
        self.root:Destroy()
        ExitApplication()
    end)
end

--- Searches FAF's matchmaker queue `name` as its card does (matchpage.lua Toggle), for a search that waited for FAF's
--- game files (updates.lua BeforeMatch). Nothing without the matchmaking page built: the player searches there.
function Launcher:SearchQueue(name)
    local view = self:PageView('matchmaking')
    local isDestroyed = rawget(_G, 'IsDestroyed')
    if not view or not rawget(_G, 'FafOnline_Queues') or (isDestroyed and view.empty and isDestroyed(view.empty)) then
        LOG('LAUNCHER: the search of ' .. tostring(name) .. ' that waited for the game files is the player\'s again')
        return
    end
    for _, queue in (FafOnline_Queues().queues or {}) do
        if queue.name == name then
            if not queue.searching then
                view:Toggle(queue)
            end
            return
        end
    end
end

--- `modsAsked`: the player has answered about the sim mods this computer lacks (AskForMods).
function Launcher:Join(game, password, modsAsked)
    if Battle.Leave('Join', { game, password, modsAsked }) then
        return true
    end
    -- Issue #753: a wish to observe is for its own game only (a rejoin or a server game here joins as a player).
    if JoinObserve.Uid() ~= game.uid then
        JoinObserve.Clear()
    end
    local ok, why
    -- FAF's newer game files staged (updates.lua): into place first, without a restart, then the join (as HostRequest).
    if self.updates then
        local go, updateWhy = self.updates:BeforeMatch({ method = 'Join', args = { game, password, modsAsked } })
        if not go then
            self.lastError = updateWhy
            LOG('LAUNCHER: joining game ' .. tostring(game.uid) .. ' waits for the game files: ' .. tostring(updateWhy))
            self:Refresh()
            return
        elseif go == 'later' then
            return
        end
    end
    local status = FafOnline_Status()
    local mod = (game.featuredMod and game.featuredMod ~= '') and game.featuredMod or status.loadedMod
    if game.source ~= 'server' and mod and mod ~= '' and mod ~= status.loadedMod then
        ok, why = self:RestartOn(mod, { kind = 'join', uid = game.uid, password = password or '', mod = mod,
            observe = JoinObserve.Pending() or nil })
        if not ok then
            JoinObserve.Clear()
            self.lastError = why
            LOG('LAUNCHER: joining game ' .. tostring(game.uid) .. ' on ' .. mod .. ' refused: ' .. tostring(why))
            self:Refresh()
        end
        return
    end
    if game.source == 'server' then
        ok, why = FafOnline_JoinServer(game.uid)
    elseif not modsAsked and self:AskForMods(game, password) then
        return
    else
        ok, why = FafOnline_Join(game.uid, password)
    end
    if ok then
        self.lastError = false
        LOG('LAUNCHER: joining game ' .. game.uid .. (JoinObserve.Pending() and ' as an observer' or ''))
    else
        JoinObserve.Clear()
        self.lastError = T('Could not join: %s', tostring(why))
        LOG('LAUNCHER: joining game ' .. tostring(game.uid) .. ' refused: ' .. tostring(why))
    end
    self:Refresh()
end

--- `asObserver` (issue #753): into the lobby's observers (JoinGame).
function Launcher:JoinSelected(asObserver)
    local view = self.online
    if view and view.selected then
        self:JoinGame(view.selected, asObserver)
    end
end

--- Resolve the current listing before giving up a room and again after returning to the launcher.
function FindListedGame(uid, server)
    if server then
        for _, lobby in ipairs(FafOnline_ServerGames()) do
            if lobby.key == uid then return ServerGameItem(lobby) end
        end
    else
        for _, game in ipairs(FafOnline_Games()) do
            if game.uid == uid then
                game.source = 'faf'
                game.key = 'faf:' .. uid
                return game
            end
        end
    end
end

-- How long a switch chosen in a room waits for the room to close and the launcher to take it, in seconds.
local kPendingJoinSeconds = 60

--- A confirmed switch from our room or a Discord click (#561). Recheck the game and use the
--- list's normal Join for passwords, game files and featured mods.
function Launcher:TakePendingJoin()
    local status = self.lastStatus
    if self.takingJoin or not status or status.lobby ~= 'signedin' then
        return
    end
    -- Kept in the front end's data until taken: a launcher built again while the room closes finds it too.
    local ok, pending = pcall(GetFrontEndData, 'scfaHostedRoomJoin')
    local uid, server, source
    if ok and type(pending) == 'table' and pending.uid then
        if status.match == 'running' or status.match == 'ending' then return end
        SetFrontEndData('scfaHostedRoomJoin', false)
        -- A switch is taken seconds after its room closes. One kept through a lost FAF connection is dropped, so a
        -- later sign-in doesn't join an old game unasked.
        if pending.at and GetSystemTimeSeconds() - pending.at > kPendingJoinSeconds then
            LOG('LAUNCHER: a Join from the lobby for game ' .. pending.uid .. ' dropped: chosen too long ago')
            if self.notify then
                self.notify:Add('game', T('Could not join from lobby'), T('The game was chosen over a minute ago.'))
            end
            return
        end
        uid, server, source = pending.uid, pending.server, 'lobby'
    elseif rawget(_G, 'FafOnline_TakeDiscordJoin') then
        uid, source = FafOnline_TakeDiscordJoin(), 'Discord'
    end
    if not uid then
        return
    end
    self.takingJoin = true
    local found = FindListedGame(uid, server)
    local why = false
    if not found then
        why = T('The game is no longer open.')
    else
        why = WhyNotJoinable(found, status)
        if not why and status.match ~= 'idle' and status.match ~= 'failed' then
            why = T('You are in a game already.')
        end
    end
    if why then
        LOG('LAUNCHER: a Join from ' .. source .. ' for game ' .. uid .. ' refused: ' .. why)
        if self.notify then
            self.notify:Add(source == 'Discord' and 'discord' or 'game', T('Could not join from %s', source), why)
        end
    else
        LOG('LAUNCHER: joining game ' .. uid .. ' from ' .. source)
        self:JoinGame(found)
    end
    self.takingJoin = false
end

--- Joins a game of the list, asking for its password first; nothing for one that can't be joined now. `asObserver`
--- (issue #753): the room view moves the player to the lobby's observers once seated (joinobserve.lua).
function Launcher:JoinGame(game, asObserver)
    if WhyNotJoinable(game, self.lastStatus or FafOnline_Status(), asObserver) then
        return
    end
    if asObserver or GameCards.JoinAsObserver(game) then
        JoinObserve.Request(game.uid)
    elseif JoinObserve.Uid() ~= game.uid then
        JoinObserve.Clear() -- a join elsewhere; the hosted menu's own Observe joins this game again (TakePendingJoin)
    end
    if game.password then
        AskPassword(self, game)
    else
        self:Join(game, nil)
    end
end


--- Hides the launcher while one of FAF's screens is open over it; `back` shows it again.
function Launcher:OpenScreen(name, open, stopMusic)
    -- A screen's builder doesn't outlive the battle: the front end's launcher opens on this page, one click from it.
    if Battle.Leave('ShowPage', { self.page }) then
        return
    end
    local launcher = self
    if stopMusic then
        self:StopSounds()
    end
    self.body:Hide()
    import('/scfa/modules/lua/ui/uiscale.lua').SetMainMenuVisible(false)
    local host = Group(self.root, 'launcher screen ' .. name)
    LayoutHelpers.FillParent(host, self.root)
    host.Depth:Set(function() return launcher.root.Depth() + 100 end)
    self.screen = host
    self.screenName = name
    local function Back()
        if launcher.screen == host then
            launcher.screen = false
            launcher.screenName = false
            host:Destroy()
            launcher:ShowHome()
        end
    end
    local ok, err = pcall(open, host, Back)
    if not ok then
        WARN('LAUNCHER: ' .. name .. ' failed to open: ' .. tostring(err))
        Back()
        Message(self.root, T(name), T('%s failed to open: %s', T(name), tostring(err)))
        return false
    end
    LOG('LAUNCHER: opened ' .. name)
    return true
end

function Launcher:ShowHome()
    if self.root:IsHidden() then
        return
    end
    self.body:Show()
    for name, page in self.pages do
        Theme.SetVisible(page, name == self.page)
    end
    self:PlaceContent()
    -- Show on the body showed every piece a control keeps hidden (check marks, brackets): each paints itself again.
    Theme.RepaintAll()
    for _, list in { self.navItems or {}, self.utilityItems or {} } do
        for _, item in list do
            item:Paint(false)
        end
    end
    self:StartSounds()
    self:SetHomeEscape()
    import('/scfa/modules/lua/ui/uiscale.lua').SetMainMenuVisible(true)
    self:Refresh()
end

--- Back to the launcher from a screen opened by OpenScreen, whether or not that screen closed itself (a test, or
--- a screen whose own way back failed).
function Launcher:CloseScreen()
    if self.screen then
        local host = self.screen
        self.screen = false
        self.screenName = false
        host:Destroy()
        self:ShowHome()
    end
end

function Launcher:StartSounds()
    if not self.music and not HasCommandLineArg('/nomusic') then
        self.music = PlaySound(Sound({ Cue = 'Main_Menu', Bank = 'Music' }))
    end
    if self.movie and not self.ambient and not HasCommandLineArg('/nomovie') then
        self.ambient = PlaySound(Sound({ Cue = 'AMB_Menu_Loop', Bank = 'AmbientTest' }))
    end
end

function Launcher:StopSounds()
    if self.music then
        StopSound(self.music)
        self.music = false
    end
    if self.ambient then
        StopSound(self.ambient)
        self.ambient = false
    end
end

--- FAF's first-time prompt for the tutorial, as its main menu asks before campaign and skirmish (main.lua).
function Launcher:TutorialPrompt(callback)
    if Prefs.GetFromCurrentProfile('MenuTutorialPrompt') then
        callback()
        return
    end
    Prefs.SetToCurrentProfile('MenuTutorialPrompt', true)
    local launcher = self
    UIUtil.QuickDialog(GetFrame(0),
        '<LOC EXITDLG_0006>This appears to be your first time playing Supreme Commander: Forged Alliance. Would you like to play the tutorial before you begin?',
        '<LOC _Yes>', function() launcher:PlayTutorial() end,
        '<LOC _No>', callback,
        nil, nil, true, { worldCover = true, enterButton = 1, escapeButton = 2 })
end

--- The game's own campaign and a skirmish play on FAF's usual files: on those of its co-op missions or tutorials, where
--- a skirmish map has no start positions, the game goes to those first and on with `what`(map) there (Resume), on the
--- same page. True when it does; when it can't, `what` goes on as it is.
function Launcher:LeaveMissionFiles(what, map)
    local mod = rawget(_G, 'FafOnline_Status') and FafOnline_Status().loadedMod
    if mod ~= 'coop' and mod ~= 'tutorials' then
        return false
    end
    local ok, why = self:RestartOn('faf', { kind = 'campaign', what = what, map = map or '', page = self.page,
        mod = 'faf' })
    if not ok then
        LOG('LAUNCHER: ' .. what .. ': stays on the files of ' .. mod .. ': ' .. tostring(why))
    end
    return ok
end

--- The missions saved in battle (FAF's load dialog, in the updated look our window).
function Launcher:LoadMission()
    if Battle.Leave('LoadMission', {}) or self:LeaveMissionFiles('LoadMission') then
        return
    end
    self:OpenScreen(Mark('Campaign'), function(host, back)
        import('/lua/ui/dialogs/saveload.lua').CreateLoadDialog(host, back, 'CampaignSave')
    end)
end

--- The game's own tutorial, as its campaign screen starts it.
function Launcher:PlayTutorial()
    if Battle.Leave('PlayTutorial', {}) or self:LeaveMissionFiles('PlayTutorial') then
        return
    end
    local scenario = import('/lua/ui/maputil.lua').LoadScenario('/maps/X1CA_TUT/X1CA_TUT_scenario.lua')
    if not scenario then
        Message(self.root, T('Campaign'), T("The tutorial didn't start: %s", 'X1CA_TUT'))
        return
    end
    Prefs.SetToCurrentProfile('MenuTutorialPrompt', true)
    Prefs.SetToCurrentProfile('LoadingFaction', 1)
    self:StopSounds()
    self.root:Destroy()
    LaunchSinglePlayerSession(import('/lua/singleplayerlaunch.lua').SetupCampaignSession(scenario, 2, nil, nil, true))
end

--- The briefing (briefing.lua) of the operation on `map`, over the launcher.
function Launcher:Briefing(map)
    if Battle.Leave('Briefing', { map }) or self:LeaveMissionFiles('Briefing', map) then
        return
    end
    local launcher = self
    self:TutorialPrompt(function()
        local briefing = nil
        local opened = launcher:OpenScreen(Mark('Campaign'), function(host, back)
            briefing = import('/scfa/modules/lua/ui/launcher/briefing.lua').Build(host, map, back, function() end)
        end, true)
        if opened then
            import('/lua/ui/uimain.lua').SetEscapeHandler(function() briefing:Leave() end)
        end
    end)
end

--- One of the campaign's films (campaigns.lua Films) over the launcher.
function Launcher:PlayFilm(film)
    film = { film = film.film, cue = film.cue, voice = film.voice }
    -- The game's screen for a film waits for it to load, with nothing to leave it by.
    if HasCommandLineArg('/nomovie') or not DiskGetFileInfo('/movies/' .. film.film .. '.sfd') then
        Message(self.root, T('Campaign'), T("This film isn't on this computer, or films are turned off."))
        return
    end
    if Battle.Leave('PlayFilm', { film }) then
        return
    end
    self:OpenScreen(Mark('Campaign'), function(host, back)
        if film.film == 'timeline' then
            import('/lua/ui/campaign/selectcampaign.lua').ScfaTimeline(back)
        else
            import('/lua/ui/campaign/campaignmovies.lua').PlayCampaignMovie(film.film, host, back, film.cue, film.voice)
        end
    end, true)
end

--- Builds the front end again on the Campaign page: the way back from a briefing the game opened after an operation.
function ShowCampaign()
    lastShownPage = 'coop'
    import('/lua/ui/menus/main.lua').CreateUI()
end

--- The changelog's game preview of one unit card (changelog.lua): a sandbox skirmish on a small map (no fog, no
--- victory) where the unit as it is now stands beside a copy with the card's changed values put back, both shooting at
--- targets, their ranges drawn on the ground (/scfa/modules/lua/sim/unitpreview.lua). The game's own Exit, the
--- overlay's Back or Esc come back to the launcher, on the changelog.
local kPreviewMap = '/maps/SCMP_013/SCMP_013_scenario.lua' -- Winter Duel: 5 km, two armies, land in the middle
local kFactionOfLetter = { e = 1, a = 2, r = 3, s = 4 }

function Launcher:PreviewUnit(head, version)
    if Battle.Leave('PreviewUnit', { head, version }) then
        return
    end
    local ok, why = pcall(function()
        local id = string.lower(head.id or '')
        local scenario = import('/lua/ui/maputil.lua').LoadScenario(kPreviewMap)
        if not scenario then
            error('the map ' .. kPreviewMap .. ' is missing')
        end
        local changes = {}
        for _, stat in (head.stats or {}) do
            table.insert(changes, { label = stat.label, old = stat.old, new = stat.new, oldText = stat.oldText,
                newText = stat.newText })
        end
        scenario.Options = {
            FogOfWar = 'none', NoRushOption = 'Off', PrebuiltUnits = 'Off', Difficulty = 2, DoNotShareUnitCap = true,
            Timeouts = -1, GameSpeed = 'normal', UnitCap = '1000', Victory = 'sandbox', CheatsEnabled = 'true',
            CivilianAlliance = 'enemy', TeamShareOverflow = 'enabled', Share = 'ShareUntilDeath',
            ScfaPreview = { unit = id, name = head.name, version = version and tostring(version) or nil, changes = changes },
        }
        local GetDefaultPlayerOptions = import('/lua/ui/lobby/lobbycomm.lua').GetDefaultPlayerOptions
        local playerName = Prefs.GetFromCurrentProfile('Name') or 'Player'
        local player = GetDefaultPlayerOptions(playerName)
        player.PlayerName = playerName
        player.Human = true
        player.ArmyName = 'ARMY_1'
        player.Faction = kFactionOfLetter[string.sub(id, 2, 2)] or 1
        player.PlayerColor = 1
        player.ArmyColor = 1
        local targets = GetDefaultPlayerOptions('Targets')
        targets.PlayerName = 'Targets'
        targets.Human = false
        targets.Civilian = true
        targets.ArmyName = 'ARMY_2'
        targets.PlayerColor = 2
        targets.ArmyColor = 2
        LOG('LAUNCHER: previewing ' .. id .. ' with ' .. table.getn(changes) .. ' changed values')
        LaunchSinglePlayerSession({ playerName = playerName, createReplay = false, scenarioInfo = scenario,
            teamInfo = { player, targets }, scenarioMods = import('/lua/mods.lua').GetCampaignMods(scenario) })
    end)
    if not ok then
        WARN('LAUNCHER: the preview did not start: ' .. tostring(why))
        Message(self.root, T('Preview in game'), T('The preview did not start: %s', tostring(why)))
    end
end

function Launcher:Skirmish()
    if Battle.Leave('Skirmish', {}) or self:LeaveMissionFiles('Skirmish') then
        return
    end
    local launcher = self
    self:TutorialPrompt(function()
        launcher:OpenScreen('Skirmish', function(host, back)
            local playerName = Prefs.GetCurrentProfile().Name or 'Unknown'
            local lobby = import('/lua/ui/lobby/lobby.lua')
            lobby.CreateLobby('None', 0, playerName, nil, nil, host, back)
            lobby.HostGame(T("%s's Skirmish", playerName), Prefs.GetFromCurrentProfile('LastScenario') or
                UIUtil.defaultScenario, true)
        end, true)
    end)
end

--- The Campaign page (coop.lua). The game's own campaign screen stays for a build where the page failed to build.
function Launcher:Campaign()
    if self:PageView('coop') then
        self:ShowPage('coop')
    else
        self:CampaignScreen()
    end
end

function Launcher:CampaignScreen()
    if Battle.Leave('Campaign', {}) then
        return
    end
    local launcher = self
    self:TutorialPrompt(function()
        launcher:StopSounds()
        local ok, err = pcall(function()
            launcher.root:Destroy()
            current = false
            -- It builds its own screen and calls main.lua's CreateUI to come back, which is this launcher again.
            import('/lua/ui/campaign/selectcampaign.lua').CreateUI()
        end)
        if not ok then
            WARN('LAUNCHER: the campaign failed to open: ' .. tostring(err))
            import('/lua/ui/menus/main.lua').CreateUI()
        end
    end)
end

--- The LAN page (lanpage.lua): games on this network, hosting, an address. FAF's own LAN screen stays for a build
--- where the page failed to build.
function Launcher:Lan()
    if self:PageView('lan') then
        self:ShowPage('lan')
        return
    end
    self:OpenScreen('Multiplayer LAN', function(host, back)
        import('/lua/ui/lobby/gameselect.lua').CreateUI(host, back)
    end)
end

--- The Replays page (replays.lua): this computer's replays and FAF's replay vault. FAF's own replay screen is still
--- there for a build without the engine's replay library.
function Launcher:Replays()
    if self:PageView('replays') then
        self:ShowPage('replays')
        return
    end
    ConExecute('rep_PlayAnyVersion true')
    self:OpenScreen('Replays', function(host, back)
        import('/lua/ui/dialogs/replay.lua').CreateDialog(host, true, back)
    end)
end

--- Plays on FAF's main or test server from now on: the online service starts again on it, signed in with that server's
--- own saved sign-in when there is one (else the sign-in card asks). Refused while a game runs.
function Launcher:SetServer(name)
    local ok, why = FafOnline_SetServer(name)
    if not ok then
        Message(self.root, T('FAF server'), T('The server stays as it is: %s.', tostring(why)))
        return
    end
    LOG('LAUNCHER: playing on the FAF ' .. tostring(name) .. ' server')
    self.profileLogin = nil
    self:ShowPage('online')
end

--- Signs out of FAF (FafOnline_SignOut) and shows the Multiplayer page's sign-in. For another account, FAF's sign-out
--- page opens in the browser as well: the next sign-in then asks FAF for a name and password instead of approving the
--- account the browser remembers.
function Launcher:SignOut(anotherAccount)
    local ok, why = FafOnline_SignOut(anotherAccount)
    if not ok then
        Message(self.root, T('Sign out'), T('Still signed in: %s.', tostring(why)))
        return
    end
    LOG('LAUNCHER: signed out of FAF' .. (anotherAccount and ', the browser asked to sign out too' or ''))
    self.profileLogin = nil
    self.lastStatus = FafOnline_Status() -- the new service's, signed out
    self:ShowPage('online')
    if anotherAccount then
        Message(self.root, T('Use another FAF account'), T("Signed out. Your browser opens FAF's sign-out page: " ..
            "confirm it there, then press Sign in with FAF and sign in with the other account. If FAF's page still " ..
            'shows the old account, sign in from a private browser window.'))
    end
end

--- A FAF player's profile over the launcher (profile.lua): ratings, rating history, maps, previous names, clan.
function Launcher:ShowProfile(login)
    local ok, err = pcall(function()
        import('/scfa/modules/lua/ui/launcher/profile.lua').Open(self, login)
    end)
    if not ok then
        WARN('LAUNCHER: the profile of ' .. tostring(login) .. ' failed to open: ' .. tostring(err))
        Message(self.root, T('Player profile'), T('The profile failed to open: %s', tostring(err)))
    end
end

--- The account menu's items: the player's own FAF profile, the other FAF server, each game profile to switch to (the
--- one in use marked), FAF's profile manager, and signing out. Also the index of the profile in use.
function Launcher:ProfileMenuItems()
    local items = {}
    local status = self.lastStatus or {}
    if status.login and status.login ~= '' then
        table.insert(items, { T('My FAF profile'), key = 'faf', color = C.accent })
    end
    if rawget(_G, 'FafOnline_SetServer') then
        -- The other FAF server, with the account it keeps a sign-in for (a switch to it signs in at once).
        for _, server in FafServers() do
            if server.name ~= (status.server or 'main') then
                local account = server.account or ''
                local label = server.name == 'test' and T('Play on the FAF test server') or
                    T('Back to the FAF main server')
                if account ~= '' and account ~= '?' then
                    label = T('%s as %s', label, account)
                elseif account ~= '?' then
                    label = T('%s (sign in there)', label)
                end
                table.insert(items, { label, key = 'server:' .. server.name, color = C.warn })
            end
        end
    end
    local current = CurrentProfileIndex()
    for index, profile in Profiles() do
        table.insert(items, { index == current and T('Profile: %s', tostring(profile.Name)) or
            T('Switch to %s', tostring(profile.Name)), key = index,
            color = index == current and C.accent or C.text })
    end
    table.insert(items, { T('Manage profiles...'), key = 'manage', color = C.muted })
    -- Signing out (#596): "another account" also signs the browser out of FAF, else FAF's page approves the account
    -- the browser still remembers. Offered while a sign-in is under way too (a refresh, a browser approval left open),
    -- so a player stuck on the wrong account can leave it; FafOnline_SignOut forgets the sign-in in any state.
    if status.signIn and status.signIn ~= 'signedout' and rawget(_G, 'FafOnline_SignOut') then
        table.insert(items, { T('Use another FAF account'), key = 'switchAccount', color = C.text })
        table.insert(items, { T('Sign out of FAF'), key = 'signOut', color = C.warn })
    end
    return items, current
end

--- The account menu under `anchor` (ProfileMenuItems).
function Launcher:ProfileMenu(anchor)
    local status = self.lastStatus or {}
    local items, current = self:ProfileMenuItems()
    local launcher = self
    return Widgets.Dropdown(anchor, items, function(item)
        if item.key == 'faf' then
            launcher:ShowProfile(status.login)
        elseif item.key == 'signOut' or item.key == 'switchAccount' then
            launcher:SignOut(item.key == 'switchAccount')
        elseif type(item.key) == 'string' and string.sub(item.key, 1, 7) == 'server:' then
            launcher:SetServer(string.sub(item.key, 8))
        elseif item.key == 'manage' then
            launcher:OpenScreen('Profiles', function(host, back)
                import('/lua/ui/dialogs/profile.lua').CreateDialog(function()
                    ForkThread(back)
                end, host)
            end)
        elseif item.key ~= current then
            UseProfile(item.key)
            launcher:Refresh()
        end
    end, { width = 320 })
end

--- Those of a replay's sim mods (`uids`) that aren't installed; nil when that can't be said. One in the app's cache isn't:
--- the game has it only while a replay plays (Launcher:StartReplay).
local function MissingMods(uids)
    local ok, installed = pcall(function() return import('/lua/mods.lua').AllMods() end)
    if not ok or type(installed) ~= 'table' then
        return nil
    end
    local missing = {}
    for _, uid in uids do
        if not installed[uid] then
            table.insert(missing, uid)
        end
    end
    return missing
end

--- Watches a replay file (a FAF replay is decoded first), as FAF's replay screen launches one. False and why when the
--- game can't start it.
function Launcher:WatchReplay(path, onStatus)
    if Battle.Leave('WatchReplay', { path }) then
        return true
    end
    -- A replay of another FAF game version or featured mod plays on that version's own game files, as FAF's client
    -- plays it: they download (FafGameFiles_Prepare) and the game starts again on them (WatchOnOwnFiles).
    local wanted = rawget(_G, 'FafGameFiles_ReplayVersion') and FafGameFiles_ReplayVersion(path)
    local loaded = import('/scfa/modules/lua/ui/launcher/updates.lua').FafGameVersion()
    self.ownFilesTried = self.ownFilesTried or {}
    -- The replay's map first, from FAF's map vault when it isn't on this computer (as FAF's client does). While it is
    -- being downloaded or made, another Watch waits for it instead of starting the replay without it (issue #650).
    self.mapTried = self.mapTried or {}
    self.mapPending = self.mapPending or {}
    if self.mapPending[path] then
        if onStatus then
            pcall(onStatus, T("Still getting the replay's map; it starts once the map is here."))
        end
        return true
    end
    -- A failed generation must be retryable. Only a generator that can't start for this map at all (a version
    -- without a release we may run) lets the next Watch go on without the map, as the vault's does.
    if wanted and MapFetch.IsGenerated(wanted.map or '') and
        rawget(_G, 'FafLibrary_GenerateMap') and not self.mapTried[path] then
        if not ScfaLibrary_HasMap(wanted.map) then
            local ok, why = self:FetchReplayMap(path, wanted.map, onStatus)
            if not ok then
                self.mapTried[path] = true
            end
            return ok, why
        end
    elseif wanted and (wanted.map or '') ~= '' and (wanted.mapPath or '') ~= '' and not DiskGetFileInfo(wanted.mapPath) and
        not self.mapTried[path] and rawget(_G, 'FafLibrary_InstallMap') then
        self.mapTried[path] = true
        return self:FetchReplayMap(path, wanted.map, onStatus)
    end
    -- Its sim mods, the ones not on this computer, from FAF's mod vault (as FAF's client does).
    self.modsTried = self.modsTried or {}
    local missing = wanted and wanted.mods and MissingMods(wanted.mods) or {}
    if missing[1] and not self.modsTried[path] and rawget(_G, 'FafLibrary_InstallMod') then
        self.modsTried[path] = true
        return self:FetchReplayMods(path, missing, onStatus)
    end
    -- Only versions this engine carries the engine patches of, from the oldest on: an older replay can't play as
    -- recorded on any files, so it plays on the loaded ones as before.
    local okInfo, info = pcall(function() return GetEngineInfo() end)
    local oldest = okInfo and info and info.OldestGameVersion or 0
    if wanted and (wanted.version or 0) >= oldest and (wanted.version or 0) > 0 and loaded and
        rawget(_G, 'FafOnline_PlayReplayOn') and
        (wanted.version ~= loaded or wanted.mod ~= wanted.loadedMod) and not self.ownFilesTried[path] then
        local first = SearchFirst(FafOnline_Status()) -- it starts the game again
        if first then
            return false, first
        end
        return self:WatchOnOwnFiles(path, wanted, onStatus)
    end
    -- Else, or when its files couldn't be had: on the files loaded now, with the engine patches of the replay's
    -- version (rep_PlayAnyVersion, as /noversioncheck).
    ConExecute('rep_PlayAnyVersion true')
    local ok, playable = FafLibrary_PrepareReplay(path)
    if not ok then
        return false, playable
    end
    return self:StartReplay(playable, false, missing)
end

--- `missing` (optional): the uids of its sim mods that aren't installed. The game takes those it fetched into the app's
--- cache for as long as this replay plays.
function Launcher:StartReplay(playable, live, missing)
    LOG('LAUNCHER: watching ' .. tostring(playable))
    if LaunchReplaySession(playable) ~= true then
        return false, live and T('The live stream is unavailable or requires different game files.') or
            T("the game couldn't start this replay")
    end
    if missing and missing[1] and rawget(_G, 'FafLibrary_UseFetchedMods') then
        FafLibrary_UseFetchedMods(missing)
    end
    -- A live viewer address is single-use and cannot be reopened as a saved replay.
    SetFrontEndData('replay_filename', live and '' or playable)
    self:StopSounds()
    import('/scfa/modules/lua/ui/uiscale.lua').SetMainMenuVisible(false)
    Cleanup()
    import('/lua/ui/menus/menucommon.lua').MenuCleanup()
    return true
end

--- Leave the menu battle before opening a stream. After the menu rebuilds, find the game again by its FAF id.
function Launcher:WatchLiveReplay(uid)
    if self.hosted or Battle.Leave('WatchLiveReplay', { uid }) then return end
    if self.page ~= 'replays' then self:ShowPage('replays') end
    -- The Replays page may have failed to build, leaving the launcher on another page.
    local view = self.page == 'replays' and self.replaysView
    if not view then return end
    if view.tab ~= 'live' then view:SetTab('live') end
    view.liveList.selectedKey = uid
    view:Refresh()
    local item = view.selected
    if not item or view:LiveReason(item) or view.liveRequest then return end

    local request = {}
    view.liveRequest = request
    local function Active()
        return current == self and self.page == 'replays' and view.liveRequest == request
    end
    local function Status(text, bad)
        if not Active() then return end
        if bad then view:CancelLive() end
        view.liveMessage, view.liveError = text, bad
        view:ShowDetails()
    end
    -- Check the loaded game files before downloading a map or any sim mods. Connect checks
    -- again after those jobs, in case the game has closed in the meantime.
    local compatible, reason = FafOnline_LiveReplay(uid, true)
    if not compatible then return Status(reason, true) end
    local missing = {}
    local function Connect()
        if not Active() then return end
        local ok, why = FafOnline_LiveReplay(uid)
        if not ok then return Status(why, true) end
        request.streaming = true
        Status(T('Connecting to the live replay...'))
        ForkThread(function()
            while Active() do
                local ready, result = FafOnline_LiveReplay()
                if not ready then return Status(result, true) end
                if result ~= '' then
                    LOG('LAUNCHER: received the first live replay bytes for game ' .. uid)
                    local started, reason = self:StartReplay(result, true, missing)
                    if not started then Status(reason, true) end
                    return
                end
                WaitSeconds(0.2)
            end
        end)
    end
    local function GetMods()
        if not Active() then return end
        if item.mods and item.mods[1] then
            local uids = {}
            for _, mod in item.mods do
                table.insert(uids, mod.uid)
            end
            missing = MissingMods(uids)
            if not missing then
                return Status(T('Could not check which sim mods are installed.'), true)
            end
        end
        if missing[1] then
            local ok, why = self:FetchReplayMods(uid, missing, Status, Connect, Active)
            if not ok then Status(why, true) end
        else
            Connect()
        end
    end
    if item.map ~= '' and not Widgets.LocalScenario(item.map) then
        local ok, why = self:FetchReplayMap(uid, item.map, Status, GetMods, Active)
        if not ok then Status(why, true) end
    else
        GetMods()
    end
end

--- A replay's map from FAF (mapfetch.lua), installed where the game sees it at once; then Watch goes on. One that
--- doesn't come: it says so, and Watch again makes a generated one again, or tries the replay without a vault's.
function Launcher:FetchReplayMap(path, folder, onStatus, resumeLive, active)
    local function Say(text, bad)
        if onStatus then
            pcall(onStatus, text, bad)
        end
    end
    local id, why = MapFetch.Start(folder)
    if not id then
        return false, why
    end
    LOG('LAUNCHER: the replay ' .. tostring(path) .. ' needs the map ' .. folder .. '; getting it from FAF')
    self.mapPending = self.mapPending or {}
    self.mapPending[path] = true
    ForkThread(function()
        local here, failure = MapFetch.Finish(id, folder, Say)
        self.mapPending[path] = nil
        if self.left or active and not active() then return end
        if not here then
            WARN('LAUNCHER: ' .. failure)
            Say(resumeLive and T("Can't watch it yet: %s.", failure) or MapFetch.IsGenerated(folder) and
                T("Can't watch it yet: %s. Choose Watch to try again.", failure) or
                T("Can't watch it yet: %s. Watch again tries it without the map.", failure), true)
            return
        end
        LOG('LAUNCHER: installed the map ' .. folder .. ' for the replay')
        -- A live game goes on to its mods and the stream; a replay file is watched.
        if resumeLive then return resumeLive() end
        local ok, err = self:WatchReplay(path, onStatus)
        if not ok then
            Say(T("Can't watch it: %s", tostring(err)), true)
        end
    end)
    return true
end

--- One version of a mod from FAF's mod vault, by its uid, installed where the game sees it at once: true, else false
--- and why. For a thread, as it waits for the vault and the download. `active` (optional) says whether it is still
--- wanted: the download of one that isn't is stopped. `forGame`: only a replay needs it, so on Android it goes into the app's cache, where
--- the replay takes it from as it starts (Launcher:StartReplay), and the next one that needs it. `each` (optional) gets
--- the download's states.
function Launcher:FetchMod(uid, active, forGame, each)
    if forGame and rawget(_G, 'FafLibrary_HasFetchedMod') and FafLibrary_HasFetchedMod(uid) then
        return true
    end
    local id, why = FafLibrary_Api('/data/modVersion', { filter = 'uid=="' .. uid .. '"', ['page[size]'] = '1' })
    local state = id and MapFetch.Wait(id)
    if active and not active() then
        return false
    end
    local version = state and state.state == 'done' and state.data and state.data.data and state.data.data[1]
    local url = version and version.attributes and version.attributes.downloadUrl
    if not url then
        return false, why or (state and state.state == 'failed' and state.message) or T("not in FAF's mod vault")
    end
    local job, err = FafLibrary_InstallMod({ url = url, uid = uid, forGame = forGame })
    state = job and MapFetch.Wait(job, function(now)
        if active and not active() then
            FafLibrary_StopJob(job)
        elseif each then
            each(now)
        end
    end)
    if not state or state.state ~= 'done' then
        return false, err or (state and state.message)
    end
    return true
end

--- Before a join: FAF's lobby turns a player away who lacks one of the game's sim mods. Lists the ones this computer
--- lacks (the host decides how many, so in a list that scrolls, apart from the question) and, after a yes (a mod is code),
--- gets them among the player's mods and joins. False when none is missing.
function Launcher:AskForMods(game, password)
    local missing, names = {}, {}
    -- A game joined after a restart comes by its uid alone.
    for _, mod in GameCards.SimMods(game.mods and game or FindListedGame(game.uid) or game) do
        if mod.missing then
            -- FAF's server has no name for a mod that isn't in its vault.
            mod.name = mod.name == 'Unknown sim mod' and mod.uid or mod.name
            mod.key = mod.uid
            table.insert(missing, mod)
            table.insert(names, mod.name)
        end
    end
    local count = table.getn(missing)
    if count == 0 or not rawget(_G, 'FafLibrary_InstallMod') then
        return false
    end
    LOG('LAUNCHER: game ' .. tostring(game.uid) .. ' runs sim mods not on this computer: ' .. table.concat(names, ', '))
    local cover, dialog
    local observe = JoinObserve.Uid() == game.uid
    local function Open()
        return current == self and not IsDestroyed(cover)
    end
    local function Join()
        dialog:Close()
        if observe then
            JoinObserve.Request(game.uid) -- the wish may have run out while the mods came
        end
        self:Join(game, password, true)
    end
    local function Cancel()
        JoinObserve.Clear()
        dialog:Close()
    end
    local function Get()
        local text, list = dialog.nodes.text, dialog.nodes.mods
        dialog.nodes.get:SetEnabled(false)
        ForkThread(function()
            local failed = false
            for index, mod in missing do
                local function State(state, color)
                    mod.state, mod.color = state, color
                    list:Paint()
                end
                text:SetText(T('Getting the sim mods from FAF (%d of %d)...', index, count))
                State('...')
                local got, why = self:FetchMod(mod.uid, Open, false, function(state)
                    local percent = Open() and Downloads.Percent(state.received, state.total)
                    if percent then
                        State(percent .. ' %')
                    end
                end)
                pcall(import('/lua/mods.lua').ClearCache)
                if not Open() then
                    return
                elseif got then
                    State(T('installed'))
                else
                    failed = true
                    WARN('LAUNCHER: the sim mod ' .. mod.name .. ' of game ' .. tostring(game.uid) .. ': ' .. tostring(why))
                    State(tostring(why), C.warn)
                end
            end
            if not failed then
                LOG('LAUNCHER: installed the sim mods of game ' .. tostring(game.uid))
                return Join()
            end
            text:SetText(T("Not all of this game's sim mods could be had."), C.warn)
        end)
    end
    -- The list has room for six; more scroll.
    local height = 206 + math.min(count, 6) * Theme.RowHeight()
    cover, dialog = UI.Dialog(self.root, { width = 600, height = height, children = {
        { 'title', text = N(count, '%d sim mod missing', '%d sim mods missing'), at = { left = 24, top = 20 } },
        { 'paragraph', id = 'text', size = 13, color = C.muted, at = { left = 24, right = 24, top = 54 },
            text = T("This game's lobby turns players away who lack its sim mods. Get the missing ones from FAF? A mod " ..
                'is code that runs in your game.') },
        { 'list', id = 'mods', at = { left = 24, right = 24, below = 'text', gap = 8, bottom = 68 }, items = missing,
            opts = { sort = false }, columns = {
                { Mark('Sim mod'), 0.5, function(mod) return mod.name end },
                { Mark('Status'), 0.5, function(mod) return mod.state or T('not installed') end, C.muted },
            } },
        { 'button', id = 'get', label = T('Get them and join'), kind = 'primary', width = 200,
            at = { right = 24, bottom = 20 }, onClick = Get },
        { 'button', id = 'without', label = T('Join without them'), width = 180,
            at = { leftOf = 'get', gap = 10, bottom = 20 }, onClick = Join },
        { 'button', label = T('Cancel'), width = 110, at = { leftOf = 'without', gap = 10, bottom = 20 },
            onClick = Cancel },
    } })
    cover.Close = Cancel -- Esc
    return true
end

--- A replay's sim mods from FAF's mod vault (each version by uid), for this replay (FetchMod's forGame); then Watch goes
--- on. One the vault doesn't have: it says so, and Watch again plays without it.
function Launcher:FetchReplayMods(path, uids, onStatus, resumeLive, active)
    local function Say(text, bad)
        if onStatus then
            pcall(onStatus, text, bad)
        end
    end
    if not rawget(_G, 'FafLibrary_Api') then
        return false, T("the replay's sim mods aren't here, and FAF's mod vault can't be asked")
    end
    LOG('LAUNCHER: the replay ' .. tostring(path) .. ' needs ' .. table.getn(uids) .. ' sim mod(s): ' ..
        table.concat(uids, ', '))
    ForkThread(function()
        local failures = {}
        for index, uid in uids do
            if self.left or active and not active() then return end
            Say(T("Getting the replay's sim mods from FAF's mod vault (%d of %d)...", index, table.getn(uids)))
            local fetched, why = self:FetchMod(uid, active, true)
            if self.left or active and not active() then return end
            if not fetched then
                table.insert(failures, uid .. ' (' .. tostring(why) .. ')')
            end
        end
        if failures[1] then
            WARN('LAUNCHER: the replay\'s sim mods: ' .. table.concat(failures, ', '))
            if resumeLive then
                Say(N(table.getn(failures), "Can't watch it yet: %d sim mod didn't download: %s.",
                    "Can't watch it yet: %d sim mods didn't download: %s.", table.concat(failures, ', ')), true)
            else
                Say(N(table.getn(failures), "Can't watch it yet: %d sim mod didn't download: %s. Watch again tries it " ..
                    'without it.', "Can't watch it yet: %d sim mods didn't download: %s. Watch again tries it without " ..
                    'them.', table.concat(failures, ', ')), true)
            end
            return
        end
        LOG('LAUNCHER: installed the replay\'s sim mods')
        if resumeLive then return resumeLive() end
        local ok, err = self:WatchReplay(path, onStatus)
        if not ok then
            Say(T("Can't watch it: %s", tostring(err)), true)
        end
    end)
    return true
end

--- A replay on its own game files: FAF's files of its version download (or come from FAF's folders), then the game
--- starts again on them and plays it. `onStatus(text, bad)` hears how far it got. When the files can't be had, it
--- says why, and Watch again plays the replay on the files loaded now.
function Launcher:WatchOnOwnFiles(path, wanted, onStatus)
    local key = tostring(wanted.mod) .. ' ' .. tostring(wanted.version)
    local ok, playable = FafLibrary_PrepareReplay(path)
    if not ok then
        return false, playable
    end
    local modVersion = (wanted.modVersion or 0) > 0 and wanted.modVersion or nil
    LOG('LAUNCHER: the replay ' .. tostring(path) .. ' plays on ' .. key .. '\'s own game files (this game runs ' ..
        tostring(wanted.loadedMod) .. ' ' .. tostring(import('/scfa/modules/lua/ui/launcher/updates.lua')
        .FafGameVersion()) .. ')')
    local function Say(text, bad)
        if onStatus then
            pcall(onStatus, text, bad)
        end
    end
    local function SignIn()
        local ok, status = pcall(FafOnline_Status)
        return ok and status and status.signIn or 'signedout'
    end
    ForkThread(function()
        -- FAF lists its game files only to a signed-in player: a sign-in under way (the saved one, resumed at the
        -- start) is waited for, half a minute at most.
        local since = GetSystemTimeSeconds()
        while SignIn() == 'working' and GetSystemTimeSeconds() - since < 30 do
            Say(T('Signing in to FAF to get the game files of %s...', key))
            WaitSeconds(0.25)
        end
        if self.left then
            return
        end
        if SignIn() ~= 'signedin' then
            self.ownFilesTried[path] = true
            WARN('LAUNCHER: no game files of ' .. key .. ' for the replay: not signed in to FAF')
            Say(T('The replay was recorded on game version %s. Sign in to FAF on the Play page to get its game ' ..
                'files; Watch again plays it on the files loaded now, where it may not play as recorded.', key), true)
            return
        end
        if not FafGameFiles_Prepare(wanted.mod, wanted.version, modVersion) then
            Say(T('Game files are downloading already; try again once they are done.'), true)
            return
        end
        local state = FafGameFiles_State()
        while state.state == 'working' do
            local total = state.total or 0
            Say(T('Game version %s: %s', key, tostring(state.step)) .. (total > 0 and
                string.format(' (%d %%)', math.floor(100 * (state.received or 0) / total)) or ''))
            WaitSeconds(0.25)
            state = FafGameFiles_State()
        end
        if self.left then
            return -- the files stay for the next Watch
        end
        local why = state.message
        if state.state == 'ready' then
            local first = SearchFirst(FafOnline_Status()) -- one that began meanwhile: the files stay for the next Watch
            if first then
                Say(first, true)
                return
            end
            Say(T('Starting the game again on game version %s...', key))
            local started, failure = FafOnline_PlayReplayOn(state.result, playable)
            if started then
                if rawget(_G, 'SavePreferences') then
                    SavePreferences()
                end
                self:StopSounds()
                self.root:Destroy()
                ExitApplication()
                return
            end
            why = failure
        end
        WARN('LAUNCHER: no game files of ' .. key .. ' for the replay: ' .. tostring(why))
        self.ownFilesTried[path] = true
        Say(T("Couldn't get the game files of %s: %s. Watch again plays it on the files loaded now, where it may " ..
            'not play as recorded.', key, tostring(why)), true)
    end)
    return true
end

--- The Mods page (modspage.lua): installed mods and FAF's mod vault. FAF's own mod manager is still there for a build
--- without the engine's mod library.
function Launcher:Mods()
    if self:PageView('mods') then
        self:ShowPage('mods')
        return
    end
    self:OpenScreen('Mods', function(host, back)
        -- FAF's own main menu goes through /lua/ui/dialogs/modmanager.lua, which hands its callback to the mod
        -- manager as `availableMods`; the manager loops over that table (`for _, peerMods in mods.availableToAll`),
        -- and a function there is called as the loop's iterator, so the callback ran at once. Called here as the
        -- manager takes it: editable, no other players, no callback, so Save stores the choice itself
        -- (SetSelectedMods). Back here once its popup is gone, a tick later, as its Close destroys it after
        -- OnClosed.
        local dialog = import('/lua/ui/lobby/modsmanager.lua').CreateDialog(host, true, {}, nil)
        if dialog then
            local onDestroy = dialog.OnDestroy
            dialog.OnDestroy = function(self)
                if onDestroy then
                    onDestroy(self)
                end
                ForkThread(back)
            end
        end
    end)
end

--- The Options page (optionspage.lua); FAF's options dialog for a launcher built without it.
function Launcher:Options()
    if self:PageView('options') then
        self:ShowPage('options')
        return
    end
    local UiScale = import('/scfa/modules/lua/ui/uiscale.lua')
    self:OpenScreen('Options', function(host, back)
        UiScale.SetOptionsFromMainMenu(true)
        import('/lua/ui/dialogs/options.lua').CreateDialog(host, function()
            UiScale.SetOptionsFromMainMenu(false)
            back()
        end)
    end)
end

--- Whether the player is in the middle of something a rebuild of the UI would close: a screen (a lobby, Options),
--- a dialog (a profile, a report) or the exit question. The battle's load waits for it (battle.lua, HoldLoadEnd).
function Launcher:Busy()
    return (self.screen and true or false) or (self.modInstall and true or false) or
        self.exitDialog ~= nil and self.exitDialog ~= false or
        Widgets.OpenModals() > 0
end

--- Test (/launchermappreviewtest, also over the battle): game tiles (the games list's own) for maps not on this computer
--- show FAF's preview: one FAF has, one it hasn't, a generated map (none asked for), and one on this computer. `report`
--- logs a line. Runs in a thread.
function MapPreviewTest(current, report)
    local MapPreviews = import('/scfa/modules/lua/ui/launcher/mappreviews.lua')
    local board = Theme.Panel(current.root, C.page, C.line)
    board.Depth:Set(function() return current.root.Depth() + 500 end)
    LayoutHelpers.AtLeftTopIn(board, current.root, 40, 120)
    board.Width:Set(Scale(1000))
    board.Height:Set(Scale(380))
    local maps = { 'dualgap_adaptive.v0012', 'astro_crater_battles_4x4.v0004',
        'neroxis_map_generator_1.12.0_abcd', 'scmp_009' }
    local tiles = {}
    for i, map in maps do
        local tile = MakeTile(board, current)
        local column, line = math.mod(i - 1, 2), math.floor((i - 1) / 2)
        LayoutHelpers.AtLeftTopIn(tile, board, 10 + column * 490, 10 + line * 185)
        tile.Width:Set(Scale(480))
        tile.Height:Set(Scale(175))
        tile:Bind({ id = i, title = 'Preview test ' .. i, map = map, players = 1, maxPlayers = 8,
            source = 'faf', featuredMod = 'faf', host = 'test', teams = {} }, false, false)
        tiles[i] = tile
    end
    local function States()
        local parts = {}
        for i, tile in tiles do
            local frame = tile.frame
            table.insert(parts, maps[i] .. '=' .. (frame.shown and 'own' or (frame.remoteShown and 'faf') or
                (frame.remoteWaiting and 'loading' or 'icon')) .. (frame.loading and '+bar' or ''))
        end
        return table.concat(parts, ', ')
    end
    report('map previews: asked: ' .. States() .. ', pending ' .. MapPreviews.Pending())
    for i = 1, 20 do
        if MapPreviews.Pending() == 0 then
            break
        end
        WaitSeconds(1)
    end
    WaitSeconds(1)
    report('map previews: in: ' .. States() .. ', pending ' .. MapPreviews.Pending())
    WaitSeconds(2)
    board:Destroy()
end

--- A unit in 3D (the Units page): the launcher fades away as for Watch the battle and the battle's camera holds on a
--- unit of blueprint `bp` there (battle.lua Capture), circling it; drag turns it, the wheel zooms, a click or Esc comes
--- back. False when no battle runs.
function Launcher:WatchUnit(bp, name)
    local Battle = import('/scfa/modules/lua/ui/launcher/battle.lua')
    if not self.battle or self.watching or not Battle.Capture(bp, name) then
        return false
    end
    self:WatchBattle(true, name)
    return true
end

--- In the 3D view: a click at screen point x, y follows the unit drawn there (battle.lua PickAt).
function Launcher:PickBattleUnit(x, y)
    return import('/scfa/modules/lua/ui/launcher/battle.lua').PickAt(x, y)
end

--- Over the battle: the launcher fades to almost nothing so the battle shows; a click anywhere or Esc brings it back.
--- With `unit` (a unit's name, WatchUnit), the camera holds on that unit and the mouse turns and zooms it.
function Launcher:WatchBattle(on, unit)
    if on == nil then
        on = not self.watching
    end
    if (self.watching and true or false) == on or not self.body then
        return
    end
    self.watching = on
    self.watchingUnit = on and unit or nil -- for a launcher built again while watching (battle.lua RebuildLauncher)
    -- Watched: the battle drawn in full; behind the launcher again: backdrop mode (battle.lua Backdrop).
    import('/scfa/modules/lua/ui/launcher/battle.lua').Backdrop(not on)
    local body, root = self.body, self.root
    -- Faded, not hidden: a Show would show the pieces each page keeps hidden; the layer below takes the clicks.
    Anim.Run(body, 0.3, function(t)
        body:SetAlpha(on and (1 - t) or t, true)
    end, function()
        body:SetAlpha(on and 0 or 1, true)
    end)
    if on then
        -- A layer that takes the click that brings the launcher back (the world under it takes none).
        local back = Theme.Rect(root, '00000000')
        LayoutHelpers.FillParent(back, root)
        Theme.SizeFromEdges(back)
        back.Depth:Set(function() return root.Depth() + 400 end)
        local Battle = import('/scfa/modules/lua/ui/launcher/battle.lua')
        local press = false -- where a press began, while the button is down (a drag turns the camera round the unit)
        back.HandleEvent = function(control, event)
            if unit and event.Type == 'WheelRotation' then
                Battle.Zoom(event.WheelRotation)
                return true
            elseif unit and event.Type == 'ButtonPress' then
                press = { x = event.MouseX, y = event.MouseY, lastX = event.MouseX, lastY = event.MouseY, moved = 0 }
                return true
            elseif unit and event.Type == 'MouseMotion' and press then
                local dx, dy = event.MouseX - press.lastX, event.MouseY - press.lastY
                press.lastX, press.lastY = event.MouseX, event.MouseY
                press.moved = press.moved + math.abs(dx) + math.abs(dy)
                Battle.Turn(dx, dy)
                return true
            elseif unit and event.Type == 'ButtonRelease' and press then
                local click = press.moved < 6
                press = false
                -- A click on a unit follows that one; a click elsewhere does nothing (Back or Esc comes back).
                if click then
                    self:PickBattleUnit(event.MouseX, event.MouseY)
                end
                return true
            elseif event.Type == 'ButtonPress' or event.Type == 'KeyDown' then
                -- Every key comes here, Esc too: the layer has the keyboard (below), so no key binding runs, the
                -- escape handler's included, and the same press can't also ask to exit.
                self:WatchBattle(false)
                return true
            end
            return false
        end
        -- The keyboard: a text field the player typed in before (a search box) kept it, and took the Esc that
        -- should come back (with the keyboard on a control, the game runs none of its key bindings). Held keys
        -- don't reach the world either (MAUI_KeyIsDown answers no while a control blocks them).
        Theme.ReleaseTextFields()
        back:AcquireKeyboardFocus(true)
        local how
        if Theme.Touch() then -- a finger moved sideways is a mouse's drag there, up and down the wheel
            how = unit and T('Tap a unit to follow it  -  drag sideways to turn, up or down to zoom  -  Back to ' ..
                'come back') or T('Watching the battle  -  tap to come back')
        else
            how = unit and T('Click a unit to follow it  -  drag to turn  -  wheel to zoom  -  Esc or Back to come ' ..
                'back') or T('Watching the battle  -  click or press Esc to come back')
        end
        local hint = Theme.Text(back, how, 13, C.muted)
        LayoutHelpers.AtHorizontalCenterIn(hint, back)
        LayoutHelpers.AtBottomIn(hint, back, 28)
        if unit then
            -- The unit's name, and what the camera is on: a live one, one brought in, or why there is none.
            local title = Theme.Text(back, unit, 22, C.text, true)
            LayoutHelpers.AtHorizontalCenterIn(title, back)
            title.Bottom:Set(function() return hint.Top() - Scale(30) end)
            local status = Theme.Text(back, '', 13, C.accent)
            LayoutHelpers.AtHorizontalCenterIn(status, back)
            status.Top:Set(function() return title.Bottom() + Scale(4) end)
            -- A dark band under the words, so they read over bright ground and water.
            local band = Theme.Rect(back, 'a0000000')
            band.Left:Set(back.Left)
            band.Right:Set(back.Right)
            band.Top:Set(function() return title.Top() - Scale(18) end)
            band.Bottom:Set(back.Bottom)
            Theme.SizeFromEdges(band)
            band:DisableHitTest()
            band.Depth:Set(function() return back.Depth() + 1 end)
            for _, text in { title, status, hint } do
                local control = text
                control.Depth:Set(function() return back.Depth() + 2 end)
            end
            -- Back to the Units page.
            local backButton = Theme.Button(back, T('Back'), function() self:WatchBattle(false) end, 'secondary',
                { width = 110 })
            LayoutHelpers.AtRightIn(backButton, back, 28)
            backButton.Top:Set(function() return title.Top() end)
            backButton.Depth:Set(function() return back.Depth() + 3 end)
            back.OnFrame = function(control, delta)
                Battle.FollowFrame(delta)
                local shown = Battle.Captured()
                if shown and shown.name and title:GetText() ~= shown.name then
                    title:SetText(shown.name)
                end
                local text = T('Looking for one in the battle...')
                if shown and shown.id and shown.how == 'brought' then
                    text = T('None was on the map: one was brought in near the base of its faction')
                elseif shown and shown.id and shown.how == 'picked' then
                    text = T('Following the unit you clicked')
                elseif shown and shown.id then
                    text = T('Following one in the battle')
                elseif shown and shown.none then
                    text = T('None in the battle: %s', shown.none)
                end
                if status:GetText() ~= text then
                    status:SetText(text)
                end
            end
            back:SetNeedsFrameUpdate(true)
            self.watchStatus = status
        end
        self.watchLayer = back
        if self.dim then
            self.dim:SetSolidColor('00000000')
        end
        if self.blur then
            self.blur:Hide()
        end
        import('/lua/ui/uimain.lua').SetEscapeHandler(function() self:WatchBattle(false) end)
    else
        if self.watchLayer then
            self.watchLayer:AbandonKeyboardFocus()
            self.watchLayer:Destroy()
            self.watchLayer = nil
            self.watchStatus = nil
        end
        import('/scfa/modules/lua/ui/launcher/battle.lua').Release()
        if self.dim then
            self.dim:SetSolidColor(C.battleDim)
        end
        if self.blur then
            self.blur:Show()
        end
        self.unwatchedAt = GetSystemTimeSeconds()
        self:SetHomeEscape()
    end
    LOG('LAUNCHER: watching the battle ' .. tostring(on))
end

function Launcher:Exit()
    if self.exitDialog then
        return
    end
    local launcher = self
    self.exitDialog = UIUtil.QuickDialog(GetFrame(0), '<LOC EXITDLG_0003>Are you sure you\'d like to exit?',
        '<LOC _Yes>', function()
            launcher:StopSounds()
            launcher.root:Destroy()
            -- FAF's graceful quit: a game running (the battle behind the launcher) ends first, then the application.
            import('/lua/ui/dialogs/eschandler.lua').SafeQuit()
        end,
        '<LOC _No>', function() launcher.exitDialog = false end,
        nil, nil, true, { worldCover = true, enterButton = 1, escapeButton = 2 })
end

--- Play's strip on Play's pages (custom games, LAN), the content under it; the full height under the bar elsewhere.
function Launcher:PlaceContent()
    local bar, content = self.topBar, self.content
    if not bar or not self.playStrip or not content then
        return
    end
    local shown = nil
    for _, entry in { { self.playStrip, kPlayPages }, { self.vaultStrip, kVaultPages }, { self.rankStrip, kRankPages },
        { self.chatStrip, kChatPages }, { self.newsStrip, kNewsPages } } do
        local strip, pages = entry[1], entry[2]
        if strip then
            local mine = pages[self.page or ''] and true or false
            Theme.SetVisible(strip, mine)
            if mine then
                strip.tabs:Set(self.page, {})
                shown = strip
            end
        end
    end
    if kVaultPages[self.page or ''] then
        self.lastVaultPage = self.page
    end
    if kRankPages[self.page or ''] then
        self.lastRankPage = self.page
    end
    if kChatPages[self.page or ''] then
        self.lastChatPage = self.page
    end
    if kNewsPages[self.page or ''] then
        self.lastNewsPage = self.page
    end
    local metrics = Metrics()
    if shown then
        content.Top:Set(function() return shown.Bottom() + Scale(metrics.underStrip) end)
    else
        content.Top:Set(function() return bar.Bottom() + Scale(metrics.underBar) end)
    end
end

function Launcher:ShowPage(name)
    local view
    if name ~= 'online' then
        view = self:PageView(name)
        if not view then
            if self.activeView then return end
            name = 'online'
        end
    end
    if self.page == 'replays' and name ~= 'replays' and self.replaysView then
        self.replaysView:CancelLive()
    end
    -- The LAN page listens for games only while it shows.
    if self.page == 'lan' and name ~= 'lan' and self.lanView then
        self.lanView:Stop()
    end
    local previous = self.page
    -- Let the selected page draw and finish its slide before preparing any other controls.
    self.preloadDelay, self.preloadHint, self.gameListPoll = 0.25, nil, nil
    if name ~= 'online' and name ~= 'coop' then self.openGames = nil end
    self.page, self.activeView = name, view
    if not self.hosted then
        lastShownPage = name
        Battle.KeepPage(name) -- the launcher built over the battle's load and over the battle opens on it too
    end
    for pageName, page in self.pages do
        Theme.SetVisible(page, pageName == name)
    end
    self:PlaceContent()
    if previous and previous ~= name and self.pages[name] and self.content then
        local from, to = 0, 0
        for index, pageName in kPageOrder do
            if pageName == previous then
                from = index
            end
            if pageName == name then
                to = index
            end
        end
        Anim.PageIn(self.pages[name], self.content, to >= from and 28 or -28)
    end
    -- The Show showed every piece the page keeps hidden (brackets of disabled buttons, tips, the hover card).
    Theme.RepaintAll()
    for _, list in { self.navItems or {}, self.utilityItems or {} } do
        for _, item in list do
            item:Paint(false)
        end
    end
    self:Refresh()
end

-- ---------------------------------------------------------------------------------------------------------------
-- The bar along the top: the game's name, one tab per part of the launcher (always there, in the same places), and
-- the player's account with Exit at its right. Play's own modes are a strip under it on Play's pages.

local kTabWidth = 38 -- a tab as its icon alone

local function TopTab(launcher, bar, iconName, label, action, pages)
    local item = Group(bar)
    LayoutHelpers.SetHeight(item, Metrics().bar)
    item.Top:Set(bar.Top)
    -- What the mouse and the choice light: no block behind the tab, a light of the look (Theme.TabLight), the
    -- chosen tab's the stronger one. Both fade in and out.
    local hoverLight = Theme.TabLight(item, false)
    local chosenLight = Theme.TabLight(item, true)
    local icon = Theme.Icon(item, iconName, 18, C.muted)
    LayoutHelpers.AtLeftIn(icon, item, 14)
    LayoutHelpers.AtVerticalCenterIn(icon, item)
    local text = Theme.Text(item, T(label), 14, C.muted, true)
    text.Left:Set(function() return icon.Right() + Scale(8) end)
    LayoutHelpers.AtVerticalCenterIn(text, item)
    -- Where the bar's light tube lies under this tab (BuildTopBar's bar.Mark): under the icon and text (the icon alone
    -- when compact), the same overhang each side.
    item.MarkLeft = function() return icon.Left() - Scale(6) end
    item.MarkRight = function() return (item.compact and icon.Right() or text.Right()) + Scale(6) end
    -- The quiet line the mouse lights there on a tab not chosen.
    local hoverLine = Theme.Lightable(Theme.Underline(item, true))
    hoverLine.Left:Set(item.MarkLeft)
    hoverLine.Right:Set(item.MarkRight)
    hoverLine.Bottom:Set(item.Bottom)
    hoverLine.Width:Set(function() return hoverLine.Right() - hoverLine.Left() end)
    --- Compact: the icon only (its name in a tip on hover), for a bar too narrow for every name.
    item.SetCompact = function(self, compact)
        self.compact = compact and true or false
        LayoutHelpers.AtLeftIn(icon, self, self.compact and 10 or 14)
        if self.compact then
            self.Width:Set(function() return Scale(kTabWidth) end) -- margins and the icon: placed from either edge
        else
            self.Width:Set(function() return self:FullWidth() end)
        end
        self:Paint(false)
    end
    --- The width with its name shown: icon, gap, name and the margins.
    item.FullWidth = function(self)
        return text.Width() + Scale(14 + 18 + 8 + 14)
    end
    item.label = label
    item.Chosen = function(self)
        return pages and pages[launcher.page or ''] or false
    end
    --- `ease`: the mouse came or went, so the lights fade; a tab chosen fades its light in too, once it was painted.
    item.Paint = function(self, over, ease)
        local chosen = self:Chosen() and true or false
        over = over and not chosen
        chosenLight:Light(chosen, self.wasChosen == nil)
        self.wasChosen = chosen
        hoverLight:Light(over, not ease)
        hoverLine:Light(over, not ease)
        Theme.SetVisible(text, not self.compact)
        local color = chosen and (Look.Metal() and Theme.ChosenText() or C.accent) or (over and C.text or C.muted)
        Theme.SetColor(text, color)
        icon:SetIcon(iconName, color)
        if bar.Mark then
            bar:Mark()
        end
    end
    Theme.HitArea(item, function(self, event)
        if event.Type == 'MouseEnter' then
            Theme.HoverSound()
            item:Paint(true, true)
            if not launcher.preloadDone and not item:Chosen() then
                for _, key in kPreloadOrder do
                    if pages[key] and launcher.pendingPages[key] then
                        launcher.preloadHint = key
                        break
                    end
                end
            end
            if item.compact and launcher.topTip then
                launcher.topTip:Say(T(label), C.text, item)
            end
        elseif event.Type == 'MouseExit' then
            item:Paint(false, true)
            if launcher.topTip then
                launcher.topTip:Quiet()
            end
        elseif event.Type == 'ButtonPress' and event.Modifiers.Left then
            Theme.ClickSound()
            action()
            return true
        end
        return false
    end)
    Theme.Paintable(item)
    item:SetCompact(false)
    return item
end

local function BuildTopBar(launcher, body)
    local low, metrics = Theme.Low(), Metrics()
    local bar = Theme.Rect(body, C.bar)
    bar.Left:Set(body.Left)
    bar.Right:Set(body.Right)
    bar.Top:Set(body.Top)
    bar.Height:Set(Scale(metrics.bar))
    bar.Width:Set(function() return bar.Right() - bar.Left() end)
    bar:DisableHitTest()
    local line = Theme.Rect(body, C.line)
    line.Left:Set(bar.Left)
    line.Right:Set(bar.Right)
    line.Top:Set(bar.Bottom)
    line.Height:Set(1)
    line.Width:Set(function() return line.Right() - line.Left() end)
    line:DisableHitTest()

    -- The game's name: the emblem, "Forged Alliance" in the title font, what this is under it. In a low window, whose
    -- tabs are icons, the part of the launcher on screen instead (bar.Update), in the room the longest name takes.
    local brand = Theme.Emblem(bar, low and 28 or 36, C.accent)
    LayoutHelpers.AtLeftIn(brand, bar, low and 16 or 24)
    LayoutHelpers.AtVerticalCenterIn(brand, bar)
    -- In a low window it measures the longest page name the bar shows there.
    local longestName = 'Forged Alliance'
    if low then
        longestName = ''
        for _, label in { 'Play', 'Chat', 'Leaderboards', 'Replays', 'Vault', 'Units', 'Notifications', 'News',
            'Changelog', 'Settings' } do
            if table.getn(Lang.Characters(T(label))) > table.getn(Lang.Characters(longestName)) then
                longestName = T(label)
            end
        end
    end
    local name = Theme.Title(bar, longestName, low and 14 or 13, C.text)
    name.Left:Set(function() return brand.Right() + Scale(low and 8 or 12) end)
    local TabsStart
    if low then
        LayoutHelpers.AtVerticalCenterIn(name, bar)
        local longest = LayoutHelpers.InvScaleNumber(name.Width())
        TabsStart = function() return name.Left() + Scale(longest + 10) end
    else
        name.Top:Set(function() return bar.Top() + Scale(16) end)
        local version = import('/scfa/modules/lua/ui/launcher/updates.lua').FafGameVersionText()
        local subtitle = Theme.Text(bar, T('Reconstructed Engine  -  %s', version or '?'), 11, C.subtle)
        subtitle.Left:Set(name.Left)
        subtitle.Top:Set(function() return name.Bottom() + Scale(4) end)
        TabsStart = function() return math.max(subtitle.Right(), name.Right()) + Scale(28) end
        if launcher.MakeDock then Theme.SetVisible(subtitle, false) end
    end
    if launcher.MakeDock then
        -- Over a lobby its bar stands where the name is, as wide as the tabs and the account, as icons, leave it.
        Theme.SetVisible(name, false)
        local dock = launcher.MakeDock(bar, low)
        dock.Left:Set(function() return brand.Right() + Scale(low and 8 or 12) end)
        dock.Width:Set(function() return math.max(Scale(170), math.min(Scale(360), bar.Width() - Scale(640))) end)
        LayoutHelpers.AtVerticalCenterIn(dock, bar)
        TabsStart = function() return dock.Right() + Scale(low and 6 or 16) end
    end

    local entries = {
        { 'play', Mark('Play'), function() launcher:ShowPage('online') end, kPlayPages },
        { 'chat', Mark('Chat'), function()
            launcher:ShowPage(launcher.lastChatPage == 'contacts' and launcher.pages.contacts and 'contacts' or 'chat')
        end, kChatPages },
        { 'leaderboard', Mark('Leaderboards'), function()
            launcher:ShowPage(launcher.lastRankPage == 'tournaments' and launcher.pages.tournaments and 'tournaments' or
                'leaderboards')
        end, kRankPages },
        { 'replays', Mark('Replays'), function() launcher:Replays() end, { replays = true } },
        { 'folder', Mark('Vault'), function()
            if launcher.lastVaultPage == 'mods' or not (launcher.pages and launcher.pages.maps) then
                launcher:Mods()
            else
                launcher:ShowPage('maps')
            end
        end, kVaultPages },
        { 'units', Mark('Units'), function() launcher:ShowPage('units') end, { units = true } },
        -- Utilities: icons by the account, their names in a tip.
        -- Over the battle: the launcher fades out to watch it, and comes back on a click or Esc.
        launcher.battle and { 'eye', Mark('Watch the battle'), function() launcher:WatchBattle() end, {}, true } or false,
        { 'bell', Mark('Notifications'), function() launcher.notify:OpenList() end, {}, true },
        { 'news', Mark('News'), function()
            local last = launcher.lastNewsPage
            launcher:ShowPage(last and launcher.pages[last] and last or (launcher.pages.news and 'news' or 'links'))
        end, kNewsPages, true },
        { 'changelog', Mark('Changelog'), function() launcher:ShowPage('changelog') end, { changelog = true }, true },
        -- A bug report with the logs and the last crashes (on Android the dialog also shares the logs).
        rawget(_G, 'FafLibrary_SendBugReport') and { 'bug', Mark('Report a bug'), function()
            import('/scfa/modules/lua/ui/launcher/bugreport.lua').Open(launcher)
        end, {}, true } or false,
        { 'settings', Mark('Settings'), function() launcher:Options() end, { options = true }, true },
    }
    launcher.navItems = {}
    launcher.utilityItems = {}
    local before = nil
    for _, entry in entries do
        if entry and (entry[1] ~= 'chat' or rawget(_G, 'FafChat_Status')) and
            (entry[1] ~= 'leaderboard' or rawget(_G, 'FafLibrary_Api')) and
            true then
            local item = TopTab(launcher, bar, entry[1], entry[2], entry[3], entry[4])
            if entry[5] then
                item:SetCompact(true)
                table.insert(launcher.utilityItems, item)
            else
                local after = before
                item.Left:Set(function() return after and after.Right() or TabsStart() end)
                table.insert(launcher.navItems, item)
                before = item
            end
        end
    end

    -- One light tube for the bar: under the chosen tab, sliding there from the tab chosen before.
    local mark = Theme.Underline(bar)
    mark.Bottom:Set(bar.Bottom)
    mark.Left:Set(bar.Left)
    mark.Right:Set(bar.Left)
    mark.Width:Set(function() return mark.Right() - mark.Left() end)
    bar.Mark = function(self)
        local to = nil
        for _, list in { launcher.navItems, launcher.utilityItems } do
            for _, item in list do
                if item:Chosen() then
                    to = item
                end
            end
        end
        Theme.SetVisible(mark, to ~= nil)
        if to == self.markOn then
            return
        end
        local from = self.markOn
        self.markOn = to
        if not to then
            return
        end
        local function Rest()
            mark.Left:Set(to.MarkLeft)
            mark.Right:Set(to.MarkRight)
        end
        if from then
            local fromLeft, fromRight = mark.Left(), mark.Right()
            Anim.Run(mark, 0.24, function(t)
                mark.Left:Set(math.floor(fromLeft + (to.MarkLeft() - fromLeft) * t))
                mark.Right:Set(math.floor(fromRight + (to.MarkRight() - fromRight) * t))
            end, Rest, { ease = Anim.Ease.inOut })
        else
            Rest()
        end
    end
    bar:Mark()

    -- The account at the right: avatar, name and where the FAF connection stands; a click opens the account menu.
    -- Exit has the power icon: with log-out's door it was taken for signing out (#596), which is in the account menu.
    local exit = Theme.Button(bar, '', function() launcher:Exit() end, 'ghost',
        { icon = launcher.hosted and 'arrowLeft' or 'power', width = 40 })
    exit.onHover = function(over)
        if not launcher.topTip then return end
        if over then
            launcher.topTip:Say(launcher.hosted and T('Back to the lobby') or T('Exit the game'), C.text, exit)
        else
            launcher.topTip:Quiet()
        end
    end
    exit.Right:Set(function() return bar.Right() - Scale(16) end)
    LayoutHelpers.AtVerticalCenterIn(exit, bar)
    local account = Group(bar)
    LayoutHelpers.SetHeight(account, 44)
    account.Right:Set(function() return exit.Left() - Scale(low and 8 or 14) end)
    LayoutHelpers.AtVerticalCenterIn(account, bar)
    local avatar = Theme.Avatar(account, '', 32)
    avatar.Right:Set(account.Right)
    LayoutHelpers.AtVerticalCenterIn(avatar, account)
    -- The chevron says the name opens a menu: profiles, the FAF profile, another account and Sign out.
    local menuMark = Theme.Icon(account, 'chevronDown', 14, C.muted)
    menuMark.Right:Set(function() return avatar.Left() - Scale(8) end)
    LayoutHelpers.AtVerticalCenterIn(menuMark, account)
    local who = Theme.Text(account, '', 14, C.text, true)
    who.Right:Set(function() return menuMark.Left() - Scale(6) end)
    LayoutHelpers.AtTopIn(who, account, 4)
    local note = Theme.Text(account, '', 11, C.muted)
    note.Right:Set(who.Right)
    LayoutHelpers.AtTopIn(note, account, 24)
    -- Where the account starts: at its name, which grows with the login, or without it (bar.Update) at the chevron.
    local function AccountLeft(named)
        return named and math.min(who.Left(), note.Left()) or menuMark.Left()
    end
    local function PlaceAccount(named)
        Theme.SetVisible(who, named)
        Theme.SetVisible(note, named)
        account.Width:Set(function() return account.Right() - AccountLeft(named) + Scale(6) end)
    end
    PlaceAccount(true)
    -- The utilities right of the tabs, left of the account.
    local utilities = launcher.utilityItems
    for _, item in utilities do
        if item.label == 'Notifications' and launcher.notify then
            launcher.notify:AttachBell(item)
        end
    end
    for i = table.getn(utilities), 1, -1 do
        local item = utilities[i]
        local after = utilities[i + 1]
        item.Right:Set(function() return after and after.Left() or account.Left() - Scale(6) end)
        item.Left:Set(function() return item.Right() - item.Width() end)
    end
    -- What downloads, left of the utilities: hidden while nothing does, and then the tabs have its room.
    local downloads = Downloads.Create(launcher, bar)
    downloads.Right:Set(function()
        return (utilities[1] and utilities[1].Left() or account.Left()) - Scale(low and 8 or 16)
    end)
    -- The tabs' end when they are icons.
    local function IconsEnd()
        local items = launcher.navItems or {}
        return items[1] and items[1].Left() + table.getn(items) * Scale(kTabWidth) or 0
    end
    -- As wide as the room right of the tabs as icons allows, up to 236 units; with less than 120 the icon and its bar
    -- alone (downloads.lua compact), its words in the tip.
    downloads.Width:Set(function()
        local room = downloads.Right() - IconsEnd() - Scale(16)
        return room >= Scale(120) and math.min(Scale(236), room) or Scale(30)
    end)
    downloads.Left:Set(function() return downloads.Right() - downloads.Width() end)
    downloads.onVisibility = function() bar.Update(bar, launcher.lastStatus) end
    launcher.downloads = downloads
    local function TabsEnd()
        if not downloads:IsHidden() then
            return downloads.Left() - Scale(8)
        end
        return utilities[1] and utilities[1].Left() or account.Left()
    end
    -- It opens a menu, so it answers the mouse as a button does.
    local accountLight = Theme.Wash(account, nil, nil, 'button')
    Theme.HitArea(account, function(self, event)
        if event.Type == 'MouseEnter' then
            accountLight:Light(true)
            menuMark:SetIcon('chevronDown', C.text)
        elseif event.Type == 'MouseExit' then
            accountLight:Light(false)
            menuMark:SetIcon('chevronDown', C.muted)
        elseif event.Type == 'ButtonPress' and event.Modifiers.Left then
            Theme.ClickSound()
            launcher:ProfileMenu(avatar)
            return true
        end
        return false
    end)
    bar.Update = function(self, status)
        downloads.inBar = true
        downloads:Update()
        downloads.inBar = false
        local signedIn = status and status.signIn == 'signedin'
        avatar:SetLogin(signedIn and status.login or '')
        Theme.SetText(who, signedIn and status.login or T('Not signed in'))
        local lobby = status and (({ off = Mark('not connected'), connecting = Mark('connecting'),
            signedin = Mark('connected'), failed = Mark('lobby failed') })[status.lobby] or status.lobby) or ''
        local server = status and status.server == 'test' and T('FAF test server') or 'FAF'
        Theme.SetText(note, signedIn and (server .. ' ' .. T(lobby)) or T('Sign in on Play'))
        Theme.SetColor(note, status and status.lobby == 'failed' and C.bad or C.muted)
        -- The account's name when the tabs and the utilities, as icons all of them, leave it the room.
        local icons = table.getn(utilities) * Scale(kTabWidth) + (downloads:IsHidden() and 0 or Scale(30 + 16))
        local named = IconsEnd() + Scale(16) + icons <= AccountLeft(true) - Scale(12)
        if named ~= self.named then
            self.named = named
            PlaceAccount(named)
        end
        if low then
            for _, list in { launcher.navItems, utilities } do
                for _, item in list do
                    if item:Chosen() then
                        Theme.SetText(name, Theme.Spaced(T(item.label)))
                    end
                end
            end
        end
        -- Every tab's name when they fit between the game's name and the account (whose width follows the login),
        -- else icons only.
        local items = launcher.navItems or {}
        if items[1] and not low then
            local need = 0
            for _, item in items do
                need = need + item:FullWidth()
            end
            local room = TabsEnd() - Scale(24) - items[1].Left()
            local compact = need > room
            launcher.topFit = { need = need, room = room, ends = TabsEnd(), first = items[1].Left(),
                who = account.Left() }
            if compact ~= launcher.compactTabs then
                launcher.compactTabs = compact
                for _, item in items do
                    item:SetCompact(compact)
                end
                LOG('LAUNCHER: top bar tabs ' .. (compact and 'as icons' or 'with their names') .. ' (' ..
                    math.floor(need) .. ' of ' .. math.floor(room) .. ' px)')
            end
        end
    end
    if low then
        launcher.compactTabs = true
        for _, item in launcher.navItems do
            item:SetCompact(true)
        end
    end
    launcher.topTip = Theme.Tip(bar, 140)
    bar.Update(bar, nil)

    --- A strip under the bar with the pages of one of its tabs: entries and onPick as Widgets.Tabs'.
    local function Strip(entries, onPick)
        local strip = Group(body)
        strip.Left:Set(function() return body.Left() + Scale(metrics.sides) end)
        strip.Right:Set(function() return body.Right() - Scale(metrics.sides) end)
        strip.Top:Set(function() return bar.Bottom() + Scale(metrics.overStrip) end)
        LayoutHelpers.SetHeight(strip, metrics.strip)
        strip.Width:Set(function() return strip.Right() - strip.Left() end)
        strip.tabs = Widgets.Tabs(strip, entries, onPick)
        strip.tabs.onHover = function(key)
            if launcher.pendingPages[key] then launcher.preloadHint = key end
        end
        strip.tabs.Left:Set(strip.Left)
        strip.tabs.Top:Set(strip.Top)
        strip.tabs.Right:Set(strip.Right)
        if low then
            local line = Theme.Rect(strip, C.line)
            line.Left:Set(strip.Left)
            line.Right:Set(strip.Right)
            line.Top:Set(strip.Bottom)
            line.Height:Set(1)
            line.Width:Set(function() return line.Right() - line.Left() end)
            line:DisableHitTest()
        end
        Theme.SetVisible(strip, false) -- Launcher:PlaceContent shows the one of the page on screen
        return strip
    end

    -- Play's modes: custom games (FAF's and our servers'), skirmish, campaign, LAN.
    launcher.playStrip = Strip({
        { 'online', T('Custom games') }, { 'matchmaking', T('Matchmaking') }, { 'coop', T('Campaign') },
        { 'training', T('Training') }, { 'skirmish', T('Skirmish') }, { 'lan', T('LAN') },
    }, function(key)
        if key == 'matchmaking' or key == 'training' then
            launcher:ShowPage(key)
        elseif key == 'coop' then
            launcher:Campaign()
        elseif key == 'skirmish' then
            launcher:Skirmish()
        elseif key == 'lan' then
            launcher:Lan()
        else
            launcher:ShowPage('online')
        end
    end)

    -- The vault's parts: maps and mods.
    local vaultEntries = {}
    if rawget(_G, 'FafLibrary_InstallMap') then -- the maps page needs the engine's map installs
        table.insert(vaultEntries, { 'maps', T('Maps') })
    end
    table.insert(vaultEntries, { 'mods', T('Mods') })
    launcher.vaultStrip = Strip(vaultEntries, function(key)
        if key == 'maps' then
            launcher:ShowPage('maps')
        else
            launcher:Mods()
        end
    end)

    local function ShowPicked(key)
        launcher:ShowPage(key)
    end
    -- Rankings: the ladders and FAF's tournaments.
    launcher.rankStrip = Strip({ { 'leaderboards', T('Leaderboards') }, { 'tournaments', T('Tournaments') } },
        ShowPicked)

    -- News, FAF's events and its sites.
    local newsEntries = {}
    if rawget(_G, 'FafLibrary_News') then
        table.insert(newsEntries, { 'news', T('News') })
    end
    if rawget(_G, 'FafLibrary_Events') then
        table.insert(newsEntries, { 'events', T('Events') })
    end
    table.insert(newsEntries, { 'links', T('Links') })
    launcher.newsStrip = Strip(newsEntries, ShowPicked)

    -- Chat and contacts (friends, foes, players online).
    local chatEntries = { { 'chat', T('Chat') } }
    if rawget(_G, 'FafOnline_Contacts') then
        table.insert(chatEntries, { 'contacts', T('Contacts') })
    end
    launcher.chatStrip = Strip(chatEntries, ShowPicked)
    return bar
end

-- ---------------------------------------------------------------------------------------------------------------
-- The rail on the left: where everything starts.

local function NavItem(launcher, rail, iconName, label, action, page)
    local item = Group(rail)
    local back = Theme.Fill(item, C.clear)
    back.Depth:Set(function() return item.Depth() end)
    local bar = Theme.Rect(item, C.accent)
    bar.Left:Set(item.Left)
    bar.Top:Set(item.Top)
    bar.Bottom:Set(item.Bottom)
    bar.Width:Set(Scale(3))
    bar.Height:Set(function() return bar.Bottom() - bar.Top() end)
    bar:DisableHitTest()
    local icon = Theme.Icon(item, iconName, 18, C.muted)
    LayoutHelpers.AtLeftIn(icon, item, 22)
    LayoutHelpers.AtVerticalCenterIn(icon, item)
    local text = Theme.Text(item, Theme.Upper(T(label)), 12, C.muted, true)
    text.Left:Set(function() return icon.Right() + Scale(14) end)
    LayoutHelpers.AtVerticalCenterIn(text, item)
    item.Paint = function(self, over)
        local chosen = page ~= nil and launcher.page == page
        back:SetSolidColor(chosen and Theme.WithAlpha(C.accent, 0.12) or (over and C.hover or C.clear))
        Theme.SetVisible(bar, chosen)
        local color = chosen and C.accent or (over and C.text or C.muted)
        Theme.SetColor(text, color)
        icon:SetIcon(iconName, color)
    end
    Theme.HitArea(item, function(self, event)
        if event.Type == 'MouseEnter' then
            Theme.HoverSound()
            item:Paint(true)
        elseif event.Type == 'MouseExit' then
            item:Paint(false)
        elseif event.Type == 'ButtonPress' and event.Modifiers.Left then
            Theme.ClickSound()
            action()
            return true
        end
        return false
    end)
    return item
end

local function BuildRail(launcher, body)
    local rail = Theme.Rect(body, C.rail)
    rail.Left:Set(body.Left)
    rail.Top:Set(body.Top)
    rail.Bottom:Set(function() return body.Bottom() - Scale(Metrics().status) end)
    rail.Width:Set(Scale(kRailWidth))
    rail.Height:Set(function() return rail.Bottom() - rail.Top() end)
    rail:DisableHitTest()
    local edge = Theme.Rect(body, C.line)
    edge.Left:Set(rail.Right)
    edge.Top:Set(rail.Top)
    edge.Bottom:Set(rail.Bottom)
    edge.Width:Set(1)
    edge.Height:Set(function() return edge.Bottom() - edge.Top() end)
    edge:DisableHitTest()

    -- The emblem, and the game's name under it: "Supreme Commander:" over "Forged Alliance" in the title font, then
    -- what this is and the game version.
    local brand = Theme.Emblem(rail, 52, C.accent)
    LayoutHelpers.AtLeftTopIn(brand, rail, 24, 20)
    local nameTop = Theme.Text(rail, 'Supreme Commander:', 12, C.muted)
    nameTop.Left:Set(function() return rail.Left() + Scale(24) end)
    nameTop.Top:Set(function() return brand.Bottom() + Scale(8) end)
    local name = Theme.Title(rail, 'Forged Alliance', 14, C.text)
    name.Left:Set(nameTop.Left)
    name.Top:Set(function() return nameTop.Bottom() + Scale(2) end)
    local version = import('/scfa/modules/lua/ui/launcher/updates.lua').FafGameVersionText()
    local subtitle = Theme.Text(rail, T('Reconstructed Engine'), 12, C.accent)
    subtitle.Left:Set(nameTop.Left)
    subtitle.Top:Set(function() return name.Bottom() + Scale(4) end)
    local versionText = Theme.Text(rail, T('Game version %s', version or '?'), 11, C.subtle)
    versionText.Left:Set(nameTop.Left)
    versionText.Top:Set(function() return subtitle.Bottom() + Scale(2) end)

    local entries = {
        Mark('Online'),
        { 'play', Mark('Multiplayer'), function() launcher:ShowPage('online') end, 'online' },
        { 'chat', Mark('Chat'), function() launcher:ShowPage('chat') end, 'chat' },
        Mark('Offline'),
        { 'flag', Mark('Skirmish'), function() launcher:Skirmish() end },
        { 'book', Mark('Campaign'), function() launcher:Campaign() end },
        { 'users', Mark('LAN'), function() launcher:Lan() end, 'lan' },
        Mark('Library'),
        { 'replays', Mark('Replays'), function() launcher:Replays() end, 'replays' },
        { 'mods', Mark('Mods'), function() launcher:Mods() end, 'mods' },
        Mark('Game'),
        { 'settings', Mark('Options'), function() launcher:Options() end, 'options' },
        { 'changelog', Mark('Changelog'), function() launcher:ShowPage('changelog') end, 'changelog' },
        { 'power', Mark('Exit'), function() launcher:Exit() end },
    }
    -- How the rail fits the window's height (unscaled): the full rail, tighter steps, no name under the emblem, no
    -- captions. tops[level][i] is entry i's top.
    local levels = {
        { top = 178, caption = 28, item = 38, name = true, captions = true },
        { top = 178, caption = 22, item = 31, name = true, captions = true },
        { top = 84, caption = 22, item = 30, name = false, captions = true },
        { top = 84, caption = 6, item = 30, name = false, captions = false },
    }
    local tops = {}
    for level, spec in levels do
        tops[level] = {}
        local top = spec.top
        for i, entry in entries do
            tops[level][i] = top
            top = top + (type(entry) == 'string' and spec.caption or spec.item)
        end
        spec.need = top + 8
    end
    local function Level()
        local height = LayoutHelpers.InvScaleNumber(rail.Height())
        for level, spec in levels do
            if height >= spec.need then
                return level
            end
        end
        return table.getn(levels)
    end
    local captions = {}
    launcher.navItems = {}
    for i, entry in entries do
        local index = i
        if type(entry) == 'string' then
            local caption = Theme.Caption(rail, T(entry))
            caption.Left:Set(function() return rail.Left() + Scale(24) end)
            caption.Top:Set(function() return rail.Top() + Scale(tops[Level()][index] + 8) end)
            table.insert(captions, caption)
        else
            local item = NavItem(launcher, rail, entry[1], entry[2], entry[3], entry[4])
            item.Left:Set(rail.Left)
            item.Top:Set(function() return rail.Top() + Scale(tops[Level()][index]) end)
            item.Height:Set(function() return Scale(levels[Level()].item) end)
            item.Right:Set(rail.Right)
            item.Width:Set(function() return item.Right() - item.Left() end)
            table.insert(launcher.navItems, item)
        end
    end
    -- Visibility follows the level; painted again after a Show on an ancestor and on every refresh.
    rail.Paint = function(self)
        local spec = levels[Level()]
        for _, text in { nameTop, name, subtitle, versionText } do
            Theme.SetVisible(text, spec.name)
        end
        for _, caption in captions do
            Theme.SetVisible(caption, spec.captions)
        end
    end
    Theme.Paintable(rail)
    rail:Paint()
    return rail
end

local kServiceStateText = { live = Mark('connected'), connecting = Mark('connecting'), failed = Mark('failed'),
    off = Mark('off') }

--- Our servers for the status bar, from FafOnline_Status: the text and the dot's colour, or nil before sign-in (no
--- control service followed). The best state among the services counts; once connected, how many game hosts are up.
local function OurServersSummary(s)
    local list = s and s.serviceList or {}
    if table.getn(list) == 0 then
        return nil
    end
    local rank = { failed = 0, off = 1, connecting = 2, live = 3 }
    local state = 'failed'
    for _, service in list do
        if (rank[service.state] or 0) > rank[state] then
            state = service.state
        end
    end
    if state == 'live' then
        local hosts, up = s.serverHosts or 0, s.serverHostsReachable or 0
        if up == 0 then
            return hosts == 0 and T('Our servers connected - no game host') or
                T('Our servers connected - no game host up'), C.warn
        elseif up == hosts then
            return N(hosts, 'Our servers connected - %d game host', 'Our servers connected - %d game hosts'), C.good
        end
        return T('Our servers connected - %d of %d game hosts up', up, hosts), C.good
    elseif state == 'failed' then
        return T('Our servers failed'), C.bad
    end
    return T('Our servers connecting'), C.warn
end

--- The list a click on our servers opens: each control service with its state, then its game hosts.
local function OurServersList(s)
    local items = {}
    for _, service in (s and s.serviceList) or {} do
        local line = string.gsub(service.address or '', '^https?://', '') .. '  -  ' ..
            (kServiceStateText[service.state] and T(kServiceStateText[service.state]) or service.state or '')
        if service.state ~= 'live' and (service.message or '') ~= '' then
            line = line .. ': ' .. service.message
        end
        table.insert(items, { line, key = 'service', color = service.state == 'live' and C.text or C.muted })
        local hosts = service.hosts or {}
        if service.state == 'live' and table.getn(hosts) == 0 then
            table.insert(items, { '      ' .. T('no game host listed'), key = 'none', color = C.subtle })
        end
        for _, host in hosts do
            local games = N(host.lobbies or 0, '%d game running', '%d games running')
            local where = host.name .. (((host.region or '') ~= '') and (' (' .. host.region .. ')') or '')
            local how = host.reachable and (host.playerHosting and T('up, %s', games) or
                T('up, %s, organised games only', games)) or T('not reachable')
            table.insert(items, { '      ' .. where .. '  -  ' .. how, key = 'host',
                color = host.reachable and C.good or C.bad })
        end
    end
    return items
end

--- The line along the bottom: what this game is, and whether FAF and our servers are reached.
local function BuildStatusBar(launcher, body)
    local bar = Theme.Rect(body, C.bar)
    bar.Left:Set(body.Left)
    bar.Right:Set(body.Right)
    bar.Bottom:Set(body.Bottom)
    bar.Height:Set(Scale(Metrics().status))
    bar.Width:Set(function() return bar.Right() - bar.Left() end)
    bar:DisableHitTest()
    local line = Theme.Rect(body, C.line)
    line.Left:Set(bar.Left)
    line.Right:Set(bar.Right)
    line.Top:Set(bar.Top)
    line.Height:Set(1)
    line.Width:Set(function() return line.Right() - line.Left() end)
    line:DisableHitTest()
    -- "Reconstructed engine by Draiget & Contributors | <engine version> - fa/<FAF game version>" (the FAF part only
    -- when FAF's files say their version)
    local function FooterText()
        local okInfo, info = pcall(function() return GetEngineInfo() end)
        local engine = okInfo and type(info) == 'table' and info.Version or nil
        local fafVersion = import('/scfa/modules/lua/ui/launcher/updates.lua').FafGameVersionText()
        local text = T('Reconstructed engine by Draiget & Contributors')
        if engine and engine ~= '' then
            text = text .. ' | ' .. engine
        end
        if fafVersion then
            text = text .. ' - fa/' .. fafVersion
        end
        return text
    end
    local left = Theme.Text(bar, FooterText(), 11, C.subtle)
    LayoutHelpers.AtLeftIn(left, bar, 16)
    LayoutHelpers.AtVerticalCenterIn(left, bar)
    local function Indicator(after)
        local text = Theme.Text(bar, '', 11, C.muted)
        LayoutHelpers.AtVerticalCenterIn(text, bar)
        if after then
            text.Right:Set(function() return after.Left() - Scale(18) end)
        else
            text.Right:Set(function() return bar.Right() - Scale(16) end)
        end
        local dot = Theme.Dot(bar, 8, C.subtle)
        dot.Right:Set(function() return text.Left() - Scale(6) end)
        LayoutHelpers.AtVerticalCenterIn(dot, bar)
        return { text = text, dot = dot }
    end
    local servers = Indicator(nil)
    local faf = Indicator(servers.dot)
    local status = {}
    -- Our servers: shown once signed in (FafOnline_Status' serviceList), each control service with the game hosts it
    -- told of; a click lists them.
    do
        local area = Group(bar)
        area.Left:Set(function() return servers.dot.Left() - Scale(8) end)
        area.Right:Set(function() return servers.text.Right() + Scale(6) end)
        area.Top:Set(bar.Top)
        area.Bottom:Set(bar.Bottom)
        Theme.SizeFromEdges(area)
        status.OpenOurServers = function(self)
            local s = launcher.lastStatus
            local items = OurServersList(s)
            if table.getn(items) == 0 then
                return nil
            end
            return Widgets.Dropdown(area, items, function() end, { width = 560 })
        end
        Theme.HitArea(area, function(control, event)
            if event.Type == 'MouseEnter' then
                Theme.SetColor(servers.text, C.text)
            elseif event.Type == 'MouseExit' then
                Theme.SetColor(servers.text, C.muted)
            elseif event.Type == 'ButtonPress' and event.Modifiers.Left then
                Theme.ClickSound()
                status:OpenOurServers()
                return true
            end
            return false
        end)
    end
    -- The FAF status picks the FAF server: a click lists the main and the test server (FafOnline_SetServer).
    if rawget(_G, 'FafOnline_Server') then
        faf.arrow = Theme.Icon(bar, 'chevronUp', 12, C.subtle)
        faf.arrow.Right:Set(function() return servers.dot.Left() - Scale(18) end)
        LayoutHelpers.AtVerticalCenterIn(faf.arrow, bar)
        faf.text.Right:Set(function() return faf.arrow.Left() - Scale(5) end)
        local area = Group(bar)
        area.Left:Set(function() return faf.dot.Left() - Scale(8) end)
        area.Right:Set(function() return faf.arrow.Right() + Scale(6) end)
        area.Top:Set(bar.Top)
        area.Bottom:Set(bar.Bottom)
        Theme.SizeFromEdges(area)
        status.serverArea = area
        status.OpenServers = function(self)
            local current = (launcher.lastStatus and launcher.lastStatus.server) or FafOnline_Server().name
            local items = {}
            -- Each server with the account it keeps a sign-in for: a switch to one that keeps one signs in at once.
            for _, server in FafServers() do
                local chosen = server.name == current
                local serverName = server.name == 'main' and T('FAF main server') or T('FAF test server (testing only)')
                table.insert(items, { (chosen and T('Playing on %s', serverName) or T('Switch to %s', serverName)) ..
                    '  -  ' .. KeptSignIn(server.account), key = server.name, color = chosen and C.accent or C.text })
            end
            return Widgets.Dropdown(area, items, function(item)
                if item.key ~= current then
                    launcher:SetServer(item.key)
                end
            end, { width = 460 })
        end
        Theme.HitArea(area, function(control, event)
            if event.Type == 'MouseEnter' then
                Theme.SetColor(faf.text, C.text)
                faf.arrow:SetIcon('chevronUp', C.accent)
            elseif event.Type == 'MouseExit' then
                Theme.SetColor(faf.text, C.muted)
                faf.arrow:SetIcon('chevronUp', C.subtle)
            elseif event.Type == 'ButtonPress' and event.Modifiers.Left then
                Theme.ClickSound()
                status:OpenServers()
                return true
            end
            return false
        end)
    end
    status.Update = function(self)
        local s = Online() and launcher.lastStatus or nil
        Theme.SetText(left, FooterText()) -- (the FAF version follows the game files FAF loaded)
        if not s then
            Theme.SetText(faf.text, Online() and 'FAF' or T('FAF: not in this build'))
            faf.dot:SetDotColor(C.subtle)
            Theme.SetText(servers.text, '')
            Theme.SetVisible(servers.dot, false)
            return
        end
        local fafState = s.signIn ~= 'signedin' and T('signed out') or T(({ off = Mark('offline'),
            connecting = Mark('connecting'), signedin = Mark('connected'), failed = Mark('failed') })[s.lobby] or s.lobby)
        Theme.SetText(faf.text, (s.server == 'test' and T('FAF test server') or 'FAF') .. ' ' .. fafState)
        faf.dot:SetDotColor(s.lobby == 'signedin' and C.good or (s.lobby == 'failed' and C.bad or
            (s.lobby == 'connecting' and C.warn or C.subtle)))
        local text, color = OurServersSummary(s)
        Theme.SetVisible(servers.dot, text ~= nil)
        Theme.SetText(servers.text, text or '')
        if color then
            servers.dot:SetDotColor(color)
        end
    end
    return status
end

local function Build(launcher)
    local root = launcher.root or UIUtil.CreateScreenGroup(GetFrame(0), 'Launcher ScreenGroup')
    launcher.root = root
    root.OnDestroy = function()
        if launcher.lanView then launcher.lanView:Stop() end
        launcher:StopSounds()
    end

    launcher.battle = not launcher.hosted and Battle.InBattle()
    Theme.SetGlass(launcher.battle)
    if launcher.battle then
        -- The battle shows through, darkened enough for text set straight on a page (lists, captions, the thin
        -- lines between rows) to read, by the look's dark layer (look.lua battleDim); Watch the battle clears it.
        -- In Modern the world is blurred under it too, as the mockup's ground is (with the remastered look's glass,
        -- backdrop.lua); Metal's holo window blurs its own.
        launcher.blur = nil
        if Look.Modern() then
            local blur = Group(root, 'launcher world blur')
            LayoutHelpers.FillParent(blur, root)
            blur:DisableHitTest()
            import('/scfa/modules/lua/ui/remaster/backdrop.lua').Add(blur, function(w, h)
                return { { 0, 0, w, h, 0 } }
            end)
            launcher.blur = blur
        end
        launcher.dim = Theme.Fill(root, C.battleDim)
        -- The world under it takes no mouse: no hover marks, no selection boxes behind the pages.
        launcher.dim:EnableHitTest()
        launcher.dim.HandleEvent = function(self, event)
            return true
        end
    else
        Theme.Fill(root, C.page)
    end
    -- The menu movie when no battle comes: the launcher built while a battle loads looks as the one before it and the
    -- one over the battle starts from it (an opaque page that fades to the battle, battle.lua).
    if not launcher.hosted and not launcher.battle and not Battle.BuildingOverLoad() and not Battle.MayStart() and
        Prefs.GetOption('mainmenu_bgmovie') then
        local movie = Movie(root)
        movie:Set('/movies/main_menu.sfd')
        LayoutHelpers.AtCenterIn(movie, root)
        movie:Loop(true)
        movie:Play()
        -- The film is 1824 by 1024. It covers the window, also one wider than that, as a phone's is.
        movie.Width:Set(function() return math.max(1824 * root.Height() / 1024, root.Width()) end)
        movie.Height:Set(function() return 1024 * movie.Width() / 1824 end)
        movie:DisableHitTest()
        launcher.movie = movie
        -- The game's own space behind the panels, dimmed so the panels read.
        local dim = Theme.Fill(root, 'b8060b10')
        dim.Depth:Set(function() return movie.Depth() + 1 end)
    end

    local body = Group(root, 'launcher body')
    LayoutHelpers.FillParent(body, root)
    body.Depth:Set(function() return root.Depth() + 10 end)
    launcher.body = body
    -- Metal: the launcher is one window of the remastered interface, its glass and light tube a little inside the
    -- screen's edges (remaster/frame.lua 'holo'), the bars and pages inside it.
    if Look.Metal() and Frame.Has('holo', 'uef') then
        local margin = Theme.Low() and 4 or 14
        body.Left:Set(function() return root.Left() + Scale(margin) end)
        body.Top:Set(function() return root.Top() + Scale(margin) end)
        body.Right:Set(function() return root.Right() - Scale(margin) end)
        body.Bottom:Set(function() return root.Bottom() - Scale(margin) end)
        Theme.SizeFromEdges(body)
        launcher.window = Frame.Attach(body, 'holo', 'uef', -1)
    end

    -- Motion (anim.lua): one frame update for every tween.
    Anim.Attach(root)
    launcher.notify = import('/scfa/modules/lua/ui/launcher/notify.lua').Create(launcher)
    -- A newer release of this engine, as a notice with its notes (updates.lua).
    if not launcher.hosted then
        launcher.updates = import('/scfa/modules/lua/ui/launcher/updates.lua').Create(launcher)
    end
    local bar = BuildTopBar(launcher, body)
    launcher.topBar = bar
    launcher.status = BuildStatusBar(launcher, body)
    if not launcher.hosted then
        import('/scfa/modules/lua/ui/launcher/bugreport.lua').OfferCrash(launcher)
    end

    -- The pages, the full width under the bar (under Play's strip on Play's pages: Launcher:PlaceContent).
    local metrics = Metrics()
    local content = Group(body, 'launcher content')
    content.Left:Set(function() return body.Left() + Scale(metrics.sides) end)
    content.Right:Set(function() return body.Right() - Scale(metrics.sides) end)
    content.Top:Set(function() return bar.Bottom() + Scale(metrics.underBar) end)
    launcher.content = content
    content.Bottom:Set(function() return body.Bottom() - Scale(metrics.status + metrics.overStatus) end)

    local onlinePage = Group(content, 'launcher online')
    LayoutHelpers.FillParent(onlinePage, content)
    onlinePage.Width:Set(function() return onlinePage.Right() - onlinePage.Left() end)
    onlinePage.Height:Set(function() return onlinePage.Bottom() - onlinePage.Top() end)
    launcher.pages = { online = onlinePage }
    BuildOnlinePage(launcher, onlinePage)

    -- Register lightweight roots first so the initial screen can draw before the other pages.
    launcher.pendingPages = {}
    local function Register(name, module, capability)
        if capability and not rawget(_G, capability) then return end
        local page = Group(content, 'launcher ' .. name)
        LayoutHelpers.FillParent(page, content)
        page.Width:Set(function() return page.Right() - page.Left() end)
        page.Height:Set(function() return page.Bottom() - page.Top() end)
        launcher.pages[name] = page
        launcher.pendingPages[name] = module
        Theme.SetVisible(page, false)
    end
    Register('replays', 'replays', 'FafLibrary_LocalReplays')
    Register('options', 'optionspage')
    Register('changelog', 'changelog')
    Register('matchmaking', 'matchpage', 'FafOnline_Queues')
    Register('maps', 'mapspage', 'FafLibrary_InstallMap')
    Register('news', 'newspage', 'FafLibrary_News')
    Register('events', 'eventspage', 'FafLibrary_Events')
    Register('links', 'linkspage')
    Register('units', 'unitspage')
    Register('leaderboards', 'leaderboards', 'FafLibrary_Api')
    Register('contacts', 'contactspage', 'FafOnline_Contacts')
    Register('training', 'trainingpage', 'FafLibrary_Api')
    Register('tournaments', 'tournamentspage', 'FafLibrary_Api')
    Register('coop', 'coop')
    Register('chat', 'chatpage', 'FafChat_Status')
    Register('lan', 'lanpage')
    Register('mods', 'modspage', 'FafLibrary_InstallMod')

    -- Updates the page while the launcher shows.
    local ticker = Group(body, 'launcher ticker')
    LayoutHelpers.AtLeftTopIn(ticker, body, 0, 0)
    LayoutHelpers.SetDimensions(ticker, 1, 1)
    ticker:DisableHitTest()
    ticker.elapsed = kRefreshSeconds
    ticker:SetNeedsFrameUpdate(true)
    ticker.OnFrame = function(self, delta)
        self.elapsed = self.elapsed + delta
        if launcher.screen then return end
        if self.elapsed >= kRefreshSeconds or (launcher.gameListPoll and launcher.gameListPoll()) then
            self.elapsed = 0
            launcher:Refresh()
        elseif not launcher.preloadDone and not body:IsHidden() and not Battle.BuildingOverLoad() and
            Anim.Running() == 0 then
            launcher:PreloadStep(delta)
        end
    end

    -- A game the engine gave up because its map didn't load (WldSessionControl.cpp) ends here: say why.
    local failedMap = GetFrontEndData('scfa_failed_map')
    if failedMap then
        SetFrontEndData('scfa_failed_map', false)
        launcher.notify:Add('map', T('Map not loaded'),
            T('%s: files missing or damaged', (string.gsub(failedMap, '^/maps/([^/]+)/.*$', '%1'))))
    end
end

--- Reuse the launcher's pages, navigation and refresh loop without starting another front end.
--- The room owns this root and the online session. Only a confirmed switch can replace it. `dock(bar, low)` makes the
--- lobby's own bar for the top bar.
function OpenHostedMenu(root, back, switch, dock)
    local menu = setmetatable({ root = root, hosted = true, page = 'online', low = Theme.Low(), MakeDock = dock }, Launcher)
    local function Stay()
        local reason = T('Leave the lobby before starting another session or changing accounts.')
        Message(root, T('In a lobby'), reason)
        return false, reason
    end
    menu.Exit = back
    menu.OpenScreen, menu.Skirmish, menu.CampaignScreen = Stay, Stay, Stay
    menu.OpenHostDialog, menu.HostRequest, menu.Join = Stay, Stay, Stay
    menu.StartTutorial, menu.WatchReplay, menu.PreviewUnit = Stay, Stay, Stay
    menu.SetServer, menu.SignOut = Stay, Stay
    -- A co-op mission alone, and a restart on another featured mod, end the room too.
    menu.PlayCoopAlone, menu.RestartOn = Stay, Stay
    menu.Briefing, menu.PlayFilm, menu.PlayTutorial, menu.LoadMission = Stay, Stay, Stay, Stay
    function menu:ProfileMenu()
        self:ShowProfile(self.lastStatus.login)
    end
    function menu:JoinGame(game, asObserver)
        if (game.source ~= 'server' and game.uid == self.lastStatus.matchGame) or
            (game.source == 'server' and game.seated and self.lastStatus.serverGame) then
            back() -- the room's own game in the list
        elseif not WhyNotJoinable(game, self.lastStatus, asObserver) then
            -- The join itself comes after this room is left (TakePendingJoin); the wish waits for it (issue #753).
            if asObserver or GameCards.JoinAsObserver(game) then
                JoinObserve.Request(game.uid)
            end
            switch(game)
        end
    end
    Build(menu)
    menu:ShowPage('online')
    return menu
end
local battleLanguageTested = false -- /battlelanguagetest ran in this Lua state

--- Builds the launcher. `buildFafMenu` builds FAF's own main menu (the hook passes it); the launcher no longer opens
--- it, and main.lua falls back to it only when the launcher fails to load.
function CreateUI(buildFafMenu)
    if Battle.InBattle() then
        -- Over the battle's game UI: the skin's fonts and colours, without the layout pass SetCurrentSkin ends with.
        -- That pass lays out the hidden HUD again through every UI mod's SetLayout hook, and a mod that expects its
        -- own HUD controls stopped the launcher there, leaving the battle on screen with no launcher (issue #565).
        -- False, as uiutil.lua starts it: nil is an undeclared global to FAF's strict globals.
        local changeLayout = UIUtil.changeLayoutFunction
        UIUtil.changeLayoutFunction = false
        local ok, why = pcall(UIUtil.SetCurrentSkin, 'uef')
        UIUtil.changeLayoutFunction = changeLayout
        if not ok then
            WARN('LAUNCHER: the skin over the battle: ' .. tostring(why))
        end
    else
        UIUtil.SetCurrentSkin('uef')
    end
    import('/lua/ui/game/gamemain.lua').supressExitDialog = false
    -- No profile yet: one made at once (FAF's main menu asked for a name first), named after the FAF login later.
    EnsureProfile()
    import('/scfa/modules/lua/ui/windowedmenu.lua').ApplyIfInMenu()
    Cleanup()
    local launcher = setmetatable({ buildFafMenu = buildFafMenu, page = 'online', low = Theme.Low() }, Launcher)
    current = launcher
    -- Built again for the battle (over its load, then over the game): what was on screen comes back as it was, with
    -- no page or rows coming in.
    local overLoad = Battle.BuildingOverLoad()
    local rebuilt = overLoad or Battle.InBattle()
    if rebuilt then
        Anim.Quiet(0.8)
    end
    if rawget(_G, 'FafOnline_TakeResume') then
        launcher.resume = FafOnline_TakeResume() or SwitchMod.TakeAction() or false
        launcher.resumeSince = GetSystemTimeSeconds()
        -- After a change of files in place the player is signed in already, and a page asks for it while it is built:
        -- it goes on once these menus stand.
        launcher.resumeHeld = launcher.resume and true or false
    end
    local shared = import('/scfa/modules/lua/ui/launcher/profilefile.lua').TakeShared()
    Build(launcher)
    -- Back on the page shown before the front end was built again (Options after a UI scale change).
    local openOn = (lastShownPage and launcher.pages[lastShownPage]) and lastShownPage or nil
    if not openOn and rebuilt then
        local kept = Battle.KeptPage()
        openOn = (kept and launcher.pages[kept]) and kept or nil
    end
    launcher:ShowPage(openOn or 'online')
    import('/scfa/modules/lua/ui/launcher/profilefile.lua').TurnOnShared(launcher, shared)
    -- This PC's sim speed (issue #779), measured in the background when it has no fresh measurement: first launch,
    -- a new build or CPU, or 30 days on. A while after the menu shows, so start-up and sign-in go first.
    if not rebuilt then
        ForkThread(function()
            WaitSeconds(15)
            if current == launcher and not Battle.InBattle() then
                import('/scfa/modules/lua/ui/lobby/simspeed.lua').MaybeStart()
            end
        end)
    end
    if launcher.resume then
        ForkThread(function()
            WaitSeconds(0.5)
            if current == launcher then
                launcher.resumeHeld = false
                launcher:ResumeWithoutLobby()
            end
        end)
    end
    -- On a replay's own game files (FafOnline_PlayReplayOn): the replay plays at once (a resume of kind 'watch',
    -- no FAF lobby needed); shown again once it is over, the launcher takes the game back to FAF's current files.
    -- The front end is also built again while the replay loads; the engine says when it is really over
    -- (FafOnline_ReplayFilesDone).
    if rawget(_G, 'FafOnline_ReturnInit') and FafOnline_ReturnInit() then
        if launcher.resume and launcher.resume.kind == 'watch' then
            ForkThread(function()
                WaitSeconds(0.5)
                if current == launcher then
                    launcher.resumeHeld = false
                    launcher:Resume({})
                end
            end)
        elseif rawget(_G, 'FafOnline_ReplayFilesDone') and FafOnline_ReplayFilesDone() then
            launcher:ReturnFromReplayFiles()
        end
    elseif GetCommandLineArg('/scfa_watch_test', 1) then
        -- /scfa_watch_test <replay>: the Replays page's Watch on that file, its status lines in the log.
        local file = GetCommandLineArg('/scfa_watch_test', 1)[1]
        ForkThread(function()
            WaitSeconds(2)
            local info = rawget(_G, 'FafGameFiles_ReplayVersion') and FafGameFiles_ReplayVersion(file)
            if info then
                LOG('LAUNCHER TEST: watch: the replay says ' .. tostring(info.mod) .. ' ' .. tostring(info.version) ..
                    ', map ' .. tostring(info.map) .. ', sim mods ' .. table.concat(info.mods or {}, ', '))
            end
            local ok, why = launcher:WatchReplay(file, function(text, bad)
                LOG('LAUNCHER TEST: watch: ' .. tostring(text) .. (bad and ' (bad)' or ''))
            end)
            LOG('LAUNCHER TEST: watch ' .. tostring(file) .. ': ' .. tostring(ok) .. ' ' .. tostring(why))
        end)
    end
    -- The preview walk's way back: the launcher is here again; which page it opened on, then the walk ends.
    if Prefs.GetFromCurrentProfile('scfa_preview_test') then
        Prefs.SetToCurrentProfile('scfa_preview_test', nil)
        ForkThread(function()
            WaitSeconds(3)
            LOG('LAUNCHER TEST: preview: back on the launcher, page ' .. tostring(launcher.page))
            WaitSeconds(2)
            ExitApplication()
        end)
    end
    launcher:ShowHome()
    LOG('LAUNCHER: shown' .. (launcher.battle and ' over the battle' or (overLoad and ' over the loading battle' or '')) ..
        ', page ' .. tostring(launcher.page))
    if overLoad then
        -- Esc while the battle loads: the launcher's Exit, not the game's menu.
        import('/lua/ui/uimain.lua').SetEscapeHandler(function() launcher:Exit() end)
        -- /menubattletest: the exit question opens over the load and stays until the load has waited for it 5 s.
        if GetCommandLineArg('/menubattletest', 0) then
            ForkThread(function()
                WaitSeconds(0.5)
                LOG('BATTLE TEST: over the load, page ' .. tostring(launcher.page) .. ', loading ' ..
                    tostring(Battle.Loading()) .. ', world loading ' .. tostring(WorldIsLoading()))
                launcher:Exit()
                LOG('BATTLE TEST: the exit question is open over the load, busy ' .. tostring(launcher:Busy()))
                local waited = 0
                while not Battle.HeldAt() and waited < 90 do
                    WaitSeconds(0.5)
                    waited = waited + 0.5
                end
                WaitSeconds(5)
                LOG('BATTLE TEST: closing the exit question, the load waited ' ..
                    string.format('%.1f s', Battle.HeldAt() and (GetSystemTimeSeconds() - Battle.HeldAt()) or -1))
                if launcher.exitDialog then
                    launcher.exitDialog:Destroy()
                    launcher.exitDialog = false
                end
            end)
        end
        return
    end
    if launcher.battle then
        -- Esc over the battle: the launcher's Exit, not the game's menu.
        import('/lua/ui/uimain.lua').SetEscapeHandler(function() launcher:Exit() end)
        -- /battlelanguagetest <language>: Options > Interface's Language over the battle (issue #729), picked and
        -- applied, then the first one back; the launcher is built again in it (once per Lua state, so not again by the
        -- rebuilt launcher). Each step logs __language, a title as the strings give it now and the restart mark.
        local battleLanguage = GetCommandLineArg('/battlelanguagetest', 1)
        if battleLanguage and battleLanguage[1] and not battleLanguageTested then
            battleLanguageTested = true
            ForkThread(function()
                WaitSeconds(3)
                local logic = import('/lua/options/optionsLogic.lua')
                local item = logic.FindOptionItem('selectedlanguage')
                local first = rawget(_G, '__language')
                local function State(what)
                    LOG('BATTLE TEST: language ' .. what .. ': __language ' .. tostring(rawget(_G, '__language')) ..
                        ', title "' .. LOC('<LOC OPTIONS_0006>Language') .. '", restart ' ..
                        tostring(item and item.restart) .. ', in battle ' .. tostring(Battle.InBattle()))
                end
                State('before')
                for _, code in { battleLanguage[1], first } do
                    Current():ShowPage('options')
                    WaitSeconds(1)
                    local options = Current() and Current().optionsView
                    if not (item and options) then
                        LOG('BATTLE TEST: language: no Options page')
                        break
                    end
                    options:Set(item, code)
                    options:Apply()
                    WaitSeconds(4)
                    State('applied ' .. code .. ', page ' .. tostring(Current() and Current().page))
                end
                LOG('BATTLE TEST: language done')
            end)
        end
        -- /menubattletest: the battle runs a while under the launcher, then Skirmish ends it and opens the lobby.
        if GetCommandLineArg('/menubattletest', 0) then
            ForkThread(function()
                WaitSeconds(1)
                LOG('BATTLE TEST: the opening, page ' .. tostring(launcher.page) .. ', game time ' ..
                    string.format('%.1f', GetGameTimeSeconds()))
                WaitSeconds(4)
                LOG('BATTLE TEST: the battle shows, page ' .. tostring(launcher.page) .. ', shots ' .. Battle.Cuts() ..
                    ', focus army ' .. tostring(GetFocusArmy()) .. ', ' .. Battle.Describe())
                -- The opening shot full screen, as Watch the battle shows it.
                launcher:WatchBattle(true)
                WaitSeconds(1.5)
                LOG('BATTLE TEST: the opening full screen, ' .. Battle.Describe())
                WaitSeconds(1.5)
                launcher:WatchBattle(false)
                WaitSeconds(17)
                LOG('BATTLE TEST: over the battle, page ' .. tostring(launcher.page) .. ', in battle ' ..
                    tostring(Battle.InBattle()) .. ', camera cuts ' .. Battle.Cuts())
                WaitSeconds(tonumber((GetCommandLineArg('/menubattletest', 1) or {})[1]) or 15)
                LOG('BATTLE TEST: later, camera cuts ' .. Battle.Cuts())
                launcher:WatchBattle(true)
                WaitSeconds(2)
                LOG('BATTLE TEST: watching, launcher alpha ' .. string.format('%.2f', launcher.body:GetAlpha()) ..
                    ', ' .. Battle.Describe())
                WaitSeconds(2)
                launcher:WatchBattle(false)
                WaitSeconds(1)
                -- /menubattle3d: the Units page over the battle: units in 3D, the camera held on a live one or one
                -- brought in (a land unit, then a ship), turned and zoomed as a drag and the wheel do.
                if GetCommandLineArg('/menubattle3d', 0) then
                    launcher:ShowPage('units')
                    local units = launcher.unitsView
                    for i = 1, 30 do
                        units:Refresh()
                        if units.units then
                            break
                        end
                        WaitSeconds(1)
                    end
                    local function Show(bp, mark)
                        local chosen = nil
                        for _, unit in (units.units or {}) do
                            if unit.id == bp then
                                chosen = unit
                            end
                        end
                        units.chosen = chosen
                        units:Paint()
                        LOG('BATTLE TEST: 3d ' .. mark .. ' card ' .. tostring(chosen and chosen.name) ..
                            ', button shown ' .. tostring(not units.view3d:IsHidden()))
                        local ok = chosen and launcher:WatchUnit(chosen.id, chosen.name)
                        for i = 1, 40 do
                            local shown = Battle.Captured()
                            if not shown or shown.id or shown.none then
                                break
                            end
                            WaitSeconds(0.25)
                        end
                        WaitSeconds(3)
                        local shown = Battle.Captured()
                        local unit = shown and shown.id and GetUnitById(shown.id)
                        local at = unit and unit:GetPosition()
                        local camera = GetCamera('WorldCamera')
                        local focus = camera and camera:GetFocusPosition()
                        LOG('BATTLE TEST: 3d ' .. mark .. ' watching ' .. tostring(ok) .. ', ' ..
                            tostring(shown and shown.how) .. ' unit ' .. tostring(shown and shown.id) .. ' ' ..
                            tostring(unit and unit:GetBlueprint().BlueprintId) .. ', none ' ..
                            tostring(shown and shown.none) .. ', unit at ' ..
                            (at and string.format('%.0f, %.0f, %.0f', at[1], at[2], at[3]) or '?') .. ', camera on ' ..
                            (focus and string.format('%.0f, %.0f, %.0f', focus[1], focus[2], focus[3]) or '?') ..
                            ' zoom ' .. (camera and string.format('%.0f', camera:GetZoom()) or '?') .. ', status "' ..
                            tostring(launcher.watchStatus and launcher.watchStatus:GetText()) .. '"')
                        local function Angles()
                            local saved = camera and camera:SaveSettings() or {}
                            local text = {}
                            -- Where the unit is drawn: the game's world view projects it (the view's middle is the
                            -- camera's aim).
                            local live = shown and shown.id and GetUnitById(shown.id)
                            local view = import('/lua/ui/game/worldview.lua').viewLeft
                            if live and view then
                                -- Where the game draws it (between the sim's last two positions).
                                local point = view:Project(shown.drawn or live:GetPosition())
                                table.insert(text, string.format('drawn at %.0f, %.0f of %d x %d', point[1], point[2],
                                    view.Width(), view.Height()))
                            end
                            for key, value in saved do
                                if type(value) == 'number' then
                                    table.insert(text, key .. ' ' .. string.format('%.2f', value))
                                end
                            end
                            table.sort(text)
                            return table.concat(text, ' ')
                        end
                        LOG('BATTLE TEST: 3d ' .. mark .. ' camera before the turn: ' .. Angles() .. ', asked heading ' ..
                            string.format('%.2f', shown and shown.heading or -1) .. ' pitch ' ..
                            string.format('%.2f', shown and shown.pitch or -1))
                        Battle.Turn(-220, -60)
                        Battle.Zoom(-2)
                        WaitSeconds(2)
                        LOG('BATTLE TEST: 3d ' .. mark .. ' camera after the turn: ' .. Angles() .. ', asked heading ' ..
                            string.format('%.2f', shown and shown.heading or -1) .. ' pitch ' ..
                            string.format('%.2f', shown and shown.pitch or -1))
                        focus = camera and camera:GetFocusPosition()
                        LOG('BATTLE TEST: 3d ' .. mark .. ' turned and zoomed out, zoom ' ..
                            (camera and string.format('%.0f', camera:GetZoom()) or '?') .. ', camera on ' ..
                            (focus and string.format('%.0f, %.0f, %.0f', focus[1], focus[2], focus[3]) or '?') ..
                            ', shots meanwhile ' .. Battle.Cuts())
                        -- Smoothness: where the unit is drawn, frame by frame for 3 s (a camera that jumps with the
                        -- sim's ticks moves it far on some frames and not at all on others).
                        local view = import('/lua/ui/game/worldview.lua').viewLeft
                        local frames, biggest, total, off = 0, 0, 0, 0
                        local lastPoint = nil
                        local anchorUnit = shown and shown.id and GetUnitById(shown.id)
                        -- A fixed point next to the unit, taken again every half second: how the view itself moves.
                        local anchor = anchorUnit and anchorUnit:GetPosition()
                        local anchorAt = GetSystemTimeSeconds()
                        local started = GetSystemTimeSeconds()
                        while GetSystemTimeSeconds() - started < 3 do
                            WaitFrames(1)
                            local live = shown and shown.id and GetUnitById(shown.id)
                            if live and view and anchor and GetSystemTimeSeconds() - anchorAt > 0.5 then
                                anchor = shown.drawn or live:GetPosition()
                                anchorAt = GetSystemTimeSeconds()
                                lastPoint = nil
                            end
                            if live and view and anchor then
                                local point = view:Project(anchor)
                                if lastPoint then
                                    local sx, sy = point[1] - lastPoint[1], point[2] - lastPoint[2]
                                    local step = math.sqrt(sx * sx + sy * sy)
                                    biggest = math.max(biggest, step)
                                    total = total + step
                                    frames = frames + 1
                                end
                                local drawn = view:Project(shown.drawn or live:GetPosition())
                                if math.abs(drawn[1] - view.Width() / 2) > view.Width() / 4 or
                                    math.abs(drawn[2] - view.Height() / 2) > view.Height() / 4 then
                                    off = off + 1
                                end
                                lastPoint = point
                            end
                        end
                        LOG(string.format('BATTLE TEST: 3d %s smoothness: %d frames, the view moved %.1f px a ' ..
                            'frame on average, %.1f at most; the unit outside the middle half on %d; selected %d',
                            mark, frames, frames > 0 and total / frames or -1, biggest, off,
                            table.getn(GetSelectedUnits() or {})))
                        -- A click on another unit on screen: the camera follows that one. A click far off the
                        -- screen first, to learn the units around (Battle.LastNear), then one on a unit.
                        if mark == 'land' and view then
                            local followed = shown and shown.id
                            Battle.Zoom(-6) -- out, so other units are on screen
                            WaitSeconds(2)
                            launcher:PickBattleUnit(-5000, -5000)
                            WaitSeconds(1)
                            local other = nil
                            for _, id in Battle.LastNear() do
                                local candidate = GetUnitById(id)
                                if candidate and id ~= followed and not candidate:IsDead() and not other then
                                    local point = view:Project(candidate:GetPosition())
                                    if point[1] > 50 and point[2] > 50 and point[1] < view.Width() - 50 and
                                        point[2] < view.Height() - 50 then
                                        other = candidate
                                    end
                                end
                            end
                            local picked = false
                            if other then
                                local point = view:Project(other:GetPosition())
                                picked = launcher:PickBattleUnit(point[1] + view.Left(), point[2] + view.Top())
                            end
                            WaitSeconds(2)
                            local now = Battle.Captured()
                            LOG('BATTLE TEST: 3d ' .. mark .. ' clicked another unit ' ..
                                tostring(other and other:GetEntityId()) .. ' of ' .. table.getn(Battle.LastNear()) ..
                                ' around: asked ' .. tostring(picked) .. ', following ' .. tostring(now and now.id) ..
                                ' (' .. tostring(now and now.how) .. '), title "' .. tostring(now and now.name) ..
                                '", selected ' .. table.getn(GetSelectedUnits() or {}))
                        end
                        -- Back with Esc as a key press goes: the layer's key event, then the escape handler.
                        local broughtId = shown and shown.how == 'brought' and shown.id
                        if launcher.watchLayer then
                            launcher.watchLayer:HandleEvent({ Type = 'KeyDown', KeyCode = UIUtil.VK_ESCAPE,
                                Modifiers = {} })
                        end
                        import('/lua/ui/uimain.lua').EscapeHandler()
                        WaitSeconds(1.5)
                        local left = broughtId and GetUnitById(broughtId)
                        LOG('BATTLE TEST: 3d ' .. mark .. ' back, captured ' .. tostring(Battle.Captured() and true) ..
                            ', page ' .. tostring(launcher.page) .. ', watching ' .. tostring(launcher.watching) ..
                            ', exit question ' .. tostring(launcher.exitDialog and true or false) ..
                            ', brought unit ' .. tostring(broughtId and (left and not left:IsDead() and 'still there'
                            or 'gone') or 'none') .. ', selected ' .. table.getn(GetSelectedUnits() or {}))
                        if launcher.exitDialog then
                            launcher.exitDialog:Destroy()
                            launcher.exitDialog = false
                        end
                    end
                    for _, case in { { 'uel0303', 'land' }, { 'ues0302', 'ship' }, { 'uea0101', 'air' },
                        { 'ueb0103', 'navalfactory' } } do
                        Show(case[1], case[2])
                    end
                end
                -- /launchermappreviewtest over the battle: game tiles of maps not on this computer.
                if GetCommandLineArg('/launchermappreviewtest', 0) then
                    launcher:ShowPage('online')
                    WaitSeconds(1)
                    MapPreviewTest(launcher, function(text) LOG('BATTLE TEST: ' .. text) end)
                end
                -- Closing the window over the battle: the launcher's exit question, not FAF's quit with Restart Session.
                import('/lua/ui/dialogs/eschandler.lua').HandleEsc(true)
                WaitSeconds(1)
                LOG('BATTLE TEST: closing the window asks the launcher exit question: ' ..
                    tostring(launcher.exitDialog and true or false))
                WaitSeconds(1)
                if launcher.exitDialog then
                    launcher.exitDialog:Destroy()
                    launcher.exitDialog = false
                end
                WaitSeconds(1)
                Prefs.SetToCurrentProfile('MenuTutorialPrompt', true) -- FAF's first-time question stays away
                launcher:Skirmish()
            end)
        end
        return
    end
    Battle.FrontEnd() -- no battle loads now (one that ended before it showed counts as failed)
    local kept = Battle.TakePending()
    if kept then
        ForkThread(function()
            WaitSeconds(0.2)
            if current == launcher then
                launcher:ResumeAfterBattle(kept)
            end
            if GetCommandLineArg('/menubattletest', 0) then
                WaitSeconds(6)
                LOG('BATTLE TEST: back in the front end, in battle ' .. tostring(Battle.InBattle()) .. ', screen ' ..
                    tostring(launcher.screenName))
                WaitSeconds(3)
                ExitApplication()
            end
        end)
    elseif Battle.MayStart() then
        local status = rawget(_G, 'FafOnline_Status') and FafOnline_Status() or {}
        if (status.match or 'idle') == 'idle' and not launcher.resume then
            ForkThread(function()
                WaitSeconds(0.2)
                if GetCommandLineArg('/menubattletest', 0) and current == launcher then
                    launcher:ShowPage('leaderboards')
                    LOG('BATTLE TEST: the front end shows leaderboards; the battle starts')
                end
                -- This PC's sim speed (issue #779) goes first when it has no fresh measurement: the battle is a sim
                -- too, and only one runs at a time. After start-up's first seconds, so loading and sign-in go first.
                local SimSpeed = import('/scfa/modules/lua/ui/lobby/simspeed.lua')
                local state = SimSpeed.State()
                if state and state.stale and not state.running then
                    WaitSeconds(8)
                    if current == launcher and not launcher.screen and SimSpeed.MaybeStart() then
                        LOG('MENU BATTLE: after this PC\'s sim-speed measurement')
                        SimSpeed.Wait()
                    end
                end
                if current == launcher and not launcher.screen and Battle.MayStart() then
                    Battle.Start()
                end
            end)
        end
    end
    -- /launcherlooktour <seconds>: shows every page one after another, each for that long, and logs each (a test
    -- hook: the look's screenshots are taken from the log).
    local tour = GetCommandLineArg('/launcherlooktour', 1)
    if tour and not rawget(_G, 'ScfaLookTourStarted') then
        rawset(_G, 'ScfaLookTourStarted', true) -- once: the menus built again start no second tour
        ForkThread(function()
            local each = tonumber(tour[1]) or 6
            WaitSeconds(each)
            for _, page in kPageOrder do
                if current ~= launcher then
                    return
                end
                local ok = pcall(function() launcher:ShowPage(page) end)
                LOG('LAUNCHER LOOK TOUR: ' .. page .. ' (' .. Look.Name() .. (ok and '' or ', failed') .. ')')
                WaitSeconds(each)
            end
            local entry = 'missing'
            for _, item in (import('/lua/options/options.lua').options.ui or {}).items or {} do
                if item.key == 'scfa_launcher_look' then
                    entry = 'in Interface, default ' .. tostring(item.default)
                end
            end
            LOG('LAUNCHER LOOK TOUR: option scfa_launcher_look ' .. entry)
            -- /launcherlookswitch <look>: then the look chosen as in the options (the entry's own set), the menus built
            -- again in it
            local switch = GetCommandLineArg('/launcherlookswitch', 1)
            if switch and switch[1] then
                for _, item in (import('/lua/options/options.lua').options.ui or {}).items or {} do
                    if item.key == 'scfa_launcher_look' then
                        item.set(item.key, switch[1], false)
                    end
                end
                WaitSeconds(each)
                local now = Current()
                if now then
                    pcall(function() now:ShowPage('online') end)
                end
                LOG('LAUNCHER LOOK TOUR: switched (' .. Look.Name() .. ', launcher built again ' ..
                    tostring(now ~= launcher) .. ')')
                WaitSeconds(each)
            end
            LOG('LAUNCHER LOOK TOUR: done')
        end)
    end
end

--- The launcher on screen now, or false.
function Current()
    return current
end

-- A join test (SCFA_ONLINE_AUTOTEST=join:<seconds>, called by the engine every 2 s until a match starts): picks the
-- first game the online page lists as joinable and presses Join, as a player does. Once per Lua state.
local testJoinDone = false
local testJoinSeen = false
local testFriendDone = false
-- SCFA_ONLINE_AUTOTEST=server:<map>:<seconds>[:game] or pc:<map>:<seconds>[:game] (a test hook; OnlineLauncher.cpp
-- calls this every 2 s until a match starts): Create game, the place (place 'server': Client-Server, AI seats; 'own':
-- On my PC, open seats), <map>, Create, as a player does. The launcher joins the lobby itself.
local testServerAsked = false
local testServerRejoined = false
function TestServerHost(map, place)
    place = place or 'server'
    if not current or current.page ~= 'online' then
        return
    end
    if testServerAsked then
        -- An open game of the player's own from before: the footer offers Rejoin; pressed as a player would.
        local view = current.online
        if not testServerRejoined and view and view.footerAction == 'rejoin' and view.footerJoin then
            testServerRejoined = true
            LOG('LAUNCHER TEST: pressing Rejoin for ' .. tostring(view.footerRejoin))
            view.footerJoin.onClick(view.footerJoin)
        end
        return
    end
    if not current.hostDialog then
        current:OpenHostDialog()
        LOG('LAUNCHER TEST: host dialog ' .. (current.hostDialog and 'open' or 'did not open'))
        return -- the next call picks, so the dialog can be seen first
    end
    local cover = current.hostDialog
    local choice
    for _, entry in cover.whereChoices or {} do
        if entry.value == place then
            choice = entry
        end
    end
    if not choice then
        LOG('LAUNCHER TEST: no ' .. place .. ' choice in the dialog (no control service live?)')
        return
    end
    if not cover.testFilled then
        choice.onPick(choice)
        cover.SetPlayers(kMinServerPlayers)
        if not cover.PickMap(map) then
            LOG('LAUNCHER TEST: no map ' .. tostring(map) .. ' in the dialog')
            testServerAsked = true
            return
        end
        cover.testFilled = true
        LOG('LAUNCHER TEST: server dialog filled') -- the next call presses Create, so the dialog can be seen filled
        return
    end
    testServerAsked = true
    LOG('LAUNCHER TEST: Create game (' .. place .. '), ' .. map .. ', ' .. kMinServerPlayers .. ' players')
    cover.createButton.onClick(cover.createButton)
end

-- SCFA_ONLINE_AUTOTEST=...:then-preview (a test hook): the changelog's unit preview, a single-player session, as
-- /launcherpreviewtest starts it; its overlay walks on by itself and comes back to the launcher.
function TestPreviewNow()
    if not current then
        return
    end
    Prefs.SetToCurrentProfile('scfa_preview_test', true)
    current:PreviewUnit({ id = 'uel0303', name = 'Titan', stats = {
        { label = 'Range', old = 30, new = 24, oldText = '30', newText = '24' },
    } }, 'test')
end

-- A test hook: the Co-op page's Play alone for map folder `folder`, from the open launcher. Added in our engine
-- implementation.
function TestPlayCoopAlone(folder)
    if not current then
        return false, 'no launcher open'
    end
    return current:PlayCoopAlone(folder)
end

function TestJoin()
    if testJoinDone or not current or current.page ~= 'online' or not current.online or not current.online.grid then
        return
    end
    -- /launcherfriend <id>: that FAF player into the friends first (the lobby screen then marks them).
    local friendTest = GetCommandLineArg('/launcherfriend', 1)
    if friendTest and friendTest[1] and not testFriendDone and FafOnline_Status().lobby == 'signedin' then
        testFriendDone = true
        local ok, why = FafOnline_SetFriend(friendTest[1], true)
        LOG('LAUNCHER TEST: friend ' .. friendTest[1] .. ' added: ' .. tostring(ok) .. ' ' .. tostring(why))
    end
    local view = current.online
    for _, item in view.grid.items do
        if not item.color then
            -- Listed for 14 s first, so the list can be seen (and photographed) as a player sees it; selected after
            -- 2 s, so its details show too.
            if not testJoinSeen then
                testJoinSeen = GetSystemTimeSeconds()
                LOG('LAUNCHER TEST: listed ' .. item.title .. ' (' .. item.uid .. ')')
                return
            elseif GetSystemTimeSeconds() - testJoinSeen < 14 then
                if GetSystemTimeSeconds() - testJoinSeen >= 2 then
                    current:SelectGame(item.key)
                    -- The hover card as the mouse over the first tile shows it, for the screenshot.
                    if view.hover and view.grid.cells[1] and view.grid.cells[1].item then
                        view.hover:Want(view.grid.cells[1].item, view.grid.cells[1])
                    end
                end
                return
            end
            testJoinDone = true
            if view.hover then
                view.hover:Want(nil)
            end
            current:SelectGame(item.key)
            LOG('LAUNCHER TEST: joining ' .. item.title .. ' (' .. item.uid .. ') hosted by ' .. item.host)
            current:JoinSelected()
            return
        end
    end
end

-- A test walk (SCFA_ONLINE_AUTOTEST=screens, started by the engine): every screen the launcher opens, opened and
-- closed again, each step logged, then FAF's menu and back, then quit. Once per Lua state.
local testWalkStarted = false
function TestWalk()
    if testWalkStarted or not current then
        return
    end
    testWalkStarted = true
    ForkThread(function()
        local function Step(text)
            LOG('LAUNCHER TEST: ' .. text)
        end
        local function Wait(seconds)
            WaitSeconds(seconds)
        end
        Prefs.SetToCurrentProfile('MenuTutorialPrompt', true)
        -- /launcherfonttest: string widths (advances) of the launcher's fonts, regular against bold, for the squeezed
        -- bold capitals.
        if GetCommandLineArg('/launcherfonttest', 0) then
          for _, mode in { 1, 0 } do
            ConExecute('ren_MsdfAdvances ' .. mode)
            Step('font: ren_MsdfAdvances ' .. mode)
            for _, size in { 10, 13, 15 } do
                for _, face in { 'Arial', 'Arial Bold', 'Arial Black' } do
                    local probe = UIUtil.CreateText(current.root, 'RANK', size, face)
                    local widths = {}
                    for _, text in { 'RANK', 'REVIEWS', 'IIII', 'WWWW' } do
                        table.insert(widths, text .. '=' .. tostring(probe:GetStringAdvance(text)))
                    end
                    Step('font: ' .. face .. ' ' .. size .. ': ' .. table.concat(widths, ' ') .. ' height ' ..
                        tostring(probe.Height()))
                    probe:Destroy()
                end
            end
          end
          ConExecute('ren_MsdfAdvances 1')
        end
        -- /launcherreplaysearch <login>: the Replays page's vault search for a player (issue #634) as the page sends it:
        -- the whole name, part of it, then with filters; each search's time, games and message logged. Then the walk
        -- ends.
        local replaySearch = GetCommandLineArg('/launcherreplaysearch', 1)
        if replaySearch and replaySearch[1] and current and current:PageView('replays') then
            local login = replaySearch[1]
            -- FAF's lobby sign-in rebuilds the launcher's pages: the walk starts once it is in, and takes the page's
            -- view again before each search.
            for i = 1, 90 do
                local status = rawget(_G, 'FafOnline_Status') and FafOnline_Status()
                if status and status.lobby == 'signedin' then
                    break
                end
                Wait(1)
            end
            Wait(3)
            local replays = nil
            local function View()
                if not replays or replays ~= current.replaysView or IsDestroyed(replays.player) then
                    current:ShowPage('replays')
                    Wait(2)
                    replays = current.replaysView
                    replays:SetTab('vault')
                end
                return replays
            end
            View()
            local function Settle()
                for i = 1, 240 do
                    if not replays.searchJob then
                        return
                    end
                    Wait(0.5)
                end
            end
            -- 'auto': a player of the newest games' (the longest login on the vault's first page).
            if login == 'auto' then
                Settle()
                replays:ClearFilters()
                replays.player.edit:SetText('')
                replays:SearchVault(1)
                Settle()
                login = nil
                for _, game in replays.vaultItems do
                    for _, player in game.players or {} do
                        if player.name and (not login or string.len(player.name) > string.len(login)) then
                            login = player.name
                        end
                    end
                end
                Step('replay search: player ' .. tostring(login) .. ' from the first page (' ..
                    table.getn(replays.vaultItems) .. ' games, ' .. replays.status .. ')')
                login = login or 'Tagada'
            end
            local function Search(label, setup)
                View()
                Settle()
                replays:ClearFilters()
                replays.player.edit:SetText('')
                replays.search.edit:SetText('')
                replays.rated:SetOn(false)
                setup(replays)
                replays:PaintFilters()
                local began = GetSystemTimeSeconds()
                replays:SearchVault(1)
                Settle()
                local players = {}
                for _, player in (replays.vaultItems[1] and replays.vaultItems[1].players) or {} do
                    table.insert(players, player.name)
                end
                local first = replays.vaultItems[1] or {}
                local second = replays.vaultItems[2] or {}
                Step(string.format('replay search %s: %.1f s, %d games on the page, %d in all, %s; first: %s "%s" on ' ..
                    '%s, %s, %s, %d s (next %d s), reviews %.1f [%s]',
                    label, GetSystemTimeSeconds() - began, table.getn(replays.vaultItems), replays.vaultTotal,
                    replays.status ~= '' and replays.status or 'no message', tostring(first.when), tostring(first.title),
                    tostring(first.mapName), tostring(first.featuredMod), tostring(first.validity), first.seconds or 0,
                    second.seconds or 0, first.reviewScore or 0, table.concat(players, ', ')))
            end
            -- Each filter on its own (the last year, as the page asks by default), against the same year unfiltered:
            -- a filter that works gives fewer games than that, and its first row shows what it asked for.
            local function Set(field, text)
                return function(view)
                    view.fields[field].edit:SetText(text)
                end
            end
            local function Pick(key, value)
                return function(view)
                    view.filters[key] = value
                end
            end
            local cases = {
                { 'the last year, no filter', function() end },
                { 'whole name', function(view) view.player.edit:SetText(login) end },
                { 'part of the name', function(view)
                    view.player.edit:SetText(string.sub(login, 1, math.max(3, string.len(login) - 2)))
                    view.exact:SetOn(false)
                end },
                { 'whole name, any time', function(view)
                    view.player.edit:SetText(login)
                    view.filters.days = 0
                end },
                { 'no player has it', function(view)
                    view.player.edit:SetText('zzqx' .. login .. 'qxzz')
                    view.exact:SetOn(false)
                end },
                { 'map seton', function(view) view.search.edit:SetText('seton') end },
                { 'rated only', function(view) view.rated:SetOn(true) end },
                { 'leaderboard 1v1', Pick('leaderboard', 'ladder_1v1') },
                { 'leaderboard 2v2', Pick('leaderboard', 'tmm_2v2') },
                { 'mod coop', Pick('mod', 'coop') },
                { 'mod nomads', Pick('mod', 'nomads') },
                { 'faction cybran', Pick('faction', 'CYBRAN') },
                { 'victory supremacy', Pick('victory', 'DOMINATION') },
                { 'map 9 to 12', Pick('slots', '9-12') },
                { 'map 2 players', Pick('slots', '2-2') },
                { 'reviews 4+', Pick('review', 4) },
                { 'last week', Pick('days', 7) },
                { 'title rush', Set('title', 'rush') },
                { 'host part', Set('host', string.sub(login, 2, 6)) },
                { 'map author part', Set('mapAuthor', 'jip') },
                { 'rating 1500 to 2000', function(view)
                    view.fields.minRating.edit:SetText('1500')
                    view.fields.maxRating.edit:SetText('2000')
                end },
                { 'minutes 10 to 20', function(view)
                    view.fields.minMinutes.edit:SetText('10')
                    view.fields.maxMinutes.edit:SetText('20')
                end },
                { 'ranked maps', function(view) view.rankedMap:SetOn(true) end },
                { 'order oldest', Pick('sort', 'startTime') },
                { 'order longest', Pick('sort', '-replayTicks') },
                { 'order shortest', Pick('sort', 'replayTicks') },
                { 'order best reviewed', Pick('sort', '-reviewsSummary.averageScore') },
                { 'order title', Pick('sort', 'name') },
                { 'game id, old', Set('id', '1000000') },
                { 'everything at once', function(view)
                    view.search.edit:SetText('seton')
                    view.filters.leaderboard = 'tmm_2v2'
                    view.filters.faction = 'UEF'
                    view.filters.victory = 'DEMORALIZATION'
                    view.fields.minMinutes.edit:SetText('5')
                    view.fields.minRating.edit:SetText('500')
                    view.rated:SetOn(true)
                end },
            }
            for _, case in cases do
                Search(case[1], case[2])
            end
            -- The query the page sent before #634: the login matched anywhere in it, over every game's players.
            Settle()
            local began = GetSystemTimeSeconds()
            local old = FafLibrary_Api('/data/game', { filter = 'playerStats.player.login=="*' .. login .. '*"',
                sort = '-startTime', ['page[size]'] = '30', ['page[number]'] = '1',
                include = 'mapVersion,mapVersion.map,featuredMod,playerStats.player,playerStats.ratingChanges,reviewsSummary' })
            local answer = nil
            for i = 1, 240 do
                answer = old and FafLibrary_Job(old)
                if not answer or answer.state ~= 'working' then
                    break
                end
                Wait(0.5)
            end
            Step(string.format('replay search before the fix (login anywhere): %.1f s, %s %s',
                GetSystemTimeSeconds() - began, tostring(answer and answer.state), tostring(answer and answer.message)))
            View()
            Step('replay search: mods ' .. tostring(replays.featuredMods and table.getn(replays.featuredMods)))
            replays.showFilters = true
            replays:Refresh()
            Wait(3)
            for name, control in { filterArea = replays.filterArea, sort = replays.pickers.sort,
                                   clear = replays.clearFilters, list = replays.vaultList,
                                   searchButton = replays.searchButton, maxMinutes = replays.fields.maxMinutes,
                                   victory = replays.pickers.victory, slots = replays.pickers.slots } do
                Step(string.format('replay search layout %s: left %d right %d top %d bottom %d', name,
                    control.Left(), control.Right(), control.Top(), control.Bottom()))
            end
            Step('replay search layout: page right ' .. replays.details.Right())
            Step('replay search: done')
            return
        end
        -- /launcherpresettest: Options > Video's Visual preset on the real page (issue #553): Original puts its keys on
        -- the entries, a change by hand shows Custom, Enhanced puts the engine's defaults back; nothing is applied, the
        -- page is reverted. Each step logs the pending values. Then the walk ends.
        if GetCommandLineArg('/launcherpresettest', 0) and current and current:PageView('options') then
            current:ShowPage('options')
            Wait(2)
            local options = current.optionsView
            options.tab = 'video'
            options:Refresh()
            local logic = import('/lua/options/optionsLogic.lua')
            local function Pending()
                local parts = {}
                for _, key in { 'scfa_visual_preset', 'water_sim', 'ambient_occlusion', 'water_reflections',
                                'texture_anisotropy', 'shadow_filtering', 'modern_lighting', 'hdr', 'sky_sim',
                                'fidelity', 'shadow_quality', 'cloud_shadows' } do
                    table.insert(parts, key .. '=' .. tostring(options.pending[key]))
                end
                return table.concat(parts, ' ')
            end
            local preset = logic.FindOptionItem('scfa_visual_preset')
            local waterSim = logic.FindOptionItem('water_sim')
            Step('preset: listed ' .. tostring(preset ~= nil) .. ', saved ' .. Pending())
            Step('preset: cloud shadows listed ' .. tostring(logic.FindOptionItem('cloud_shadows') ~= nil))
            if preset and waterSim then
                options:Set(preset, 'original')
                Step('preset: original picked, pending ' .. Pending())
                options:Set(waterSim, 1)
                Step('preset: water_sim set by hand, pending ' .. Pending())
                options:Set(preset, 'enhanced')
                Step('preset: enhanced picked, pending ' .. Pending())
                options:Set(preset, 'balanced')
                Step('preset: balanced picked, pending ' .. Pending())
                -- High: every addition on, FAF's fidelity and shadow quality at their top, the Lua rows (hdr, sky_sim)
                -- with it; one of those changed by hand shows Custom; each level also sets FAF's quality rows (fidelity, shadows)
                local fidelity = logic.FindOptionItem('fidelity')
                options:Set(preset, 'high')
                Step('preset: high picked, pending ' .. Pending())
                if fidelity then
                    options:Set(fidelity, 1)
                    Step('preset: fidelity set by hand, pending ' .. Pending())
                end
                options:Set(preset, 'balanced')
                Step('preset: balanced again, pending ' .. Pending())
                options:Revert()
                Step('preset: reverted, pending ' .. Pending())
            end
            Step('preset: done')
            return
        end
        -- /launcherlanguagetest <language>: Options > Interface's Language on the real page (issue #729): the language
        -- picked and applied, then the first one back, each without a restart asked. The front end is built again in
        -- the new language and its launcher opens on Options, so the page is taken again after each. Each step logs
        -- __language, a title as the strings give it now, the restart mark and the saved choice.
        local languageTest = GetCommandLineArg('/launcherlanguagetest', 1)
        if languageTest and languageTest[1] and current and current:PageView('options') then
            current:ShowPage('options')
            Wait(2)
            local logic = import('/lua/options/optionsLogic.lua')
            local item = logic.FindOptionItem('selectedlanguage')
            local first = rawget(_G, '__language')
            local function State(what)
                Step('language: ' .. what .. ' at ' .. string.format('%.1f', GetSystemTimeSeconds()) .. ' s: __language '
                    .. tostring(rawget(_G, '__language')) .. ', title "'
                    .. LOC('<LOC OPTIONS_0006>Language') .. '", restart ' .. tostring(item and item.restart)
                    .. ', saved ' .. tostring(GetPreference('options_overrides.language')))
                local help = import('/scfa/modules/lua/ui/launcher/optionhelp.lua')
                for _, key in { 'selectedlanguage', 'graphics_api', 'graphics_adapter', 'secondary_adapter' } do
                    Step('language: ' .. what .. ': help ' .. key .. ': ' .. tostring(help.Translated(key) or help.Help(key)))
                end
            end
            State('before')
            if item then
                for _, code in { languageTest[1], first } do
                    local launcher = Current()
                    local options = launcher and launcher.optionsView
                    if not options then
                        Step('language: no Options page after the rebuild')
                        break
                    end
                    options:Set(item, code)
                    options:Apply()
                    Wait(3)
                    State('applied ' .. code .. ', page ' .. tostring(Current() and Current().page))
                    -- A voice through the voice engines the switch made again (the lobby's cue).
                    local played, why = pcall(PlayVoice, Sound({ Bank = 'XGG', Cue = 'XGG_Computer__04716' }), false)
                    Step('language: voice after ' .. code .. ': ' .. (played and 'played' or tostring(why)))
                    Wait(2)
                end
                -- A choice saved during a match (its options ask for a restart there and call no set), then the menus
                -- built again as after the match: they take it up. Then the first one back the same way.
                local Prefs = import('/lua/user/prefs.lua')
                for _, code in { languageTest[1], first } do
                    local saved = Prefs.GetFromCurrentProfile('options') or {}
                    saved.selectedlanguage = code
                    Prefs.SetToCurrentProfile('options', saved)
                    EngineStartFrontEndUI()
                    Wait(3)
                    State('saved in a match ' .. code .. ', menus built')
                end
            end
            Step('language: done')
            return
        end
        -- /launcherrestarttest <api>: Options > Video's Graphics API set to <api> and applied, and the restart dialog's
        -- first button pressed: the game starts again by itself (issue #729). The new start, which has the same
        -- switches, finds the option already set, logs the renderer it runs and quits.
        local restartTest = GetCommandLineArg('/launcherrestarttest', 1)
        if restartTest and restartTest[1] and current and current:PageView('options') then
            local logic = import('/lua/options/optionsLogic.lua')
            local item = logic.FindOptionItem('graphics_api')
            local now = logic.GetCurrent().graphics_api
            if now == restartTest[1] then
                Step('restart: started again with graphics_api ' .. tostring(now) .. ', renderer '
                    .. tostring(rawget(_G, 'GetRenderFeatures') and GetRenderFeatures().api))
                ExitApplication()
                return
            end
            current:ShowPage('options')
            Wait(2)
            local dialogs = {}
            local baseQuickDialog = UIUtil.QuickDialog
            UIUtil.QuickDialog = function(parent, text, label1, button1, ...)
                table.insert(dialogs, { text = text, label = label1, button = button1 })
                return baseQuickDialog(parent, text, label1, button1, unpack(arg))
            end
            current.optionsView:Set(item, restartTest[1])
            current.optionsView:Apply()
            Wait(1)
            UIUtil.QuickDialog = baseQuickDialog
            local dialog = dialogs[1]
            Step('restart: dialog ' .. tostring(dialog and dialog.text) .. ' [' .. tostring(dialog and dialog.label) .. ']')
            if dialog and dialog.button then
                dialog.button()
                Step('restart: pressed')
            end
            return
        end
        -- /launcherphonesharetest <seconds>: Options > Share to phone (phonepage.lua) on the real page: sharing started
        -- with its button, its state and QR code logged, then every 10 s while it shares for <seconds> (a phone may
        -- take the files meanwhile, docs/playing/PHONE_SHARE.md), stopped with its button. Then the game quits.
        local phoneShareTest = GetCommandLineArg('/launcherphonesharetest', 1)
        if phoneShareTest and phoneShareTest[1] and current and current:PageView('options') then
            -- FAF's lobby sign-in rebuilds the launcher's pages: the page is taken once it is in.
            for i = 1, 90 do
                local status = rawget(_G, 'FafOnline_Status') and FafOnline_Status()
                if status and status.lobby == 'signedin' then
                    break
                end
                Wait(1)
            end
            Wait(3)
            current:ShowPage('options')
            Wait(2)
            local options = current.optionsView
            local phone = options.phoneView
            if not phone then
                Step('phone share: this build has no Share to phone tab')
                ExitApplication()
                return
            end
            -- The launcher made anew over the menu battle destroys this page: the walk then starts again in the new Lua
            -- state, and a share already started (it lives in the engine) goes on without a second start.
            options.tab = 'phone'
            if not pcall(function() options:Refresh() end) then
                return
            end
            if not ScfaPhoneShare_State().running then
                phone:Toggle()
            end
            Wait(2)
            local function Log()
                local state = ScfaPhoneShare_State()
                Step(string.format('phone share: running %s, port %s, %s files, %.0f bytes, announcing %s, ' ..
                    'addresses [%s], phone %s, sent %.0f bytes, %s files whole%s', tostring(state.running),
                    tostring(state.port), tostring(state.files), state.total, tostring(state.announcing),
                    table.concat(state.addresses, ' '), state.phone ~= '' and state.phone or 'none', state.sent,
                    tostring(state.filesSent), phone.problem and ('; problem: ' .. phone.problem) or ''))
            end
            Log()
            Step('phone share: QR code of ' .. tostring(phone.qrText) .. ' in ' .. table.getn(phone.modules) .. ' runs')
            local seconds = tonumber(phoneShareTest[1]) or 0
            while seconds > 0 and ScfaPhoneShare_State().running do
                Wait(math.min(10, seconds))
                seconds = seconds - 10
                Log()
            end
            if ScfaPhoneShare_State().running then
                phone:Update()
                phone:Toggle()
            end
            Step('phone share: stopped, running ' .. tostring(ScfaPhoneShare_State().running))
            ExitApplication()
            return
        end
        -- /launcherservercardtest: the first listed lobby of our control services (FafOnline_ServerGames(), waited for
        -- up to 20 s), else a made-up one as it gives them (its host asks 165 KB/s down of each player, one of two
        -- seats taken), made into the games list's item and drawn in the list's own details panel; its lines are
        -- logged. Then the walk ends.
        if GetCommandLineArg('/launcherservercardtest', 0) then
            local lobby = nil
            for i = 1, 20 do
                for _, candidate in (rawget(_G, 'FafOnline_ServerGames') and FafOnline_ServerGames() or {}) do
                    if not lobby and ServerGameItem(candidate) then
                        lobby = candidate
                    end
                end
                if lobby then
                    break
                end
                Wait(1)
            end
            Step('server card: ' .. (lobby and ('lobby ' .. lobby.key .. ' from ' .. tostring(lobby.service) ..
                ', minConnectionKBps ' .. tostring(lobby.minConnectionKBps)) or 'no lobby of ours listed; a made-up one'))
            lobby = lobby or { key = 'test-host/l1', host = 'test-host', name = 'Server card test',
                state = 'lobby', kind = 'tournament', origin = 'organised', tournament = '', map = 'scmp_009',
                service = '', humans = 1, humanSeats = 2, aiSeats = 0, openSeats = 1, minConnectionKBps = 165,
                seated = false, stale = false, joinable = true, why = '' }
            local item = ServerGameItem(lobby)
            local board = DetailsPanel(current.root, current)
            board.Depth:Set(function() return current.root.Depth() + 500 end)
            LayoutHelpers.AtLeftTopIn(board, current.root, 40, 120)
            board.Width:Set(Scale(440))
            board.Height:Set(Scale(640))
            board:ShowGame(item, { match = 'idle', lobby = 'signedin' })
            for _, line in board:RosterLines() do
                Step('server card: ' .. line[1] .. ' | ' .. line[2])
            end
            Wait(5)
            Step('server card: done')
            return
        end
        -- /launcherpreviewtest: the changelog's game preview of a made-up Titan card (four values the preview puts
        -- back, a cost, one changed again since). The game's overlay walks on by itself and comes back here.
        if GetCommandLineArg('/launcherpreviewtest', 0) then
            current:ShowPage('changelog')
            Wait(3)
            Step('preview: starting from ' .. tostring(current.page))
            Prefs.SetToCurrentProfile('scfa_preview_test', true)
            current:PreviewUnit({ id = 'uel0303', name = 'Titan', stats = {
                { label = 'Range', old = 30, new = 24, oldText = '30', newText = '24' },
                { label = 'Damage', old = 30, new = 45, oldText = '30', newText = '45' },
                { label = 'Speed', old = 3, new = 3.8, oldText = '3', newText = '3.8' },
                { label = 'Health', old = 2000, new = 2400, oldText = '2000', newText = '2400' },
                { label = 'Mass cost', old = 400, new = 480, oldText = '400', newText = '480' },
                { label = 'Rate of fire', old = 1, new = 2, oldText = '1', newText = '2' },
            } }, 'test')
            return
        end
        local watchAtStart = GetCommandLineArg('/launcherreplaywatch', 0)
        local installTest = GetCommandLineArg('/launchermodinstall', 0)
        Step('home')
        Wait(4)
        -- /launcherreplaytest <file>: a replay of a game version this engine doesn't model is refused with the
        -- switch off and starts with it on (rep_PlayAnyVersion, which the launcher's Replays turns on).
        local replayTest = GetCommandLineArg('/launcherreplaytest', 1)
        if replayTest and replayTest[1] then
            ConExecute('rep_PlayAnyVersion false')
            Step('replay with the switch off: ' .. tostring(LaunchReplaySession(replayTest[1])))
            Wait(1)
            ConExecute('rep_PlayAnyVersion true')
            Step('replay with the switch on: ' .. tostring(LaunchReplaySession(replayTest[1])))
            Wait(6)
            Step('done')
            ExitApplication()
            return
        end
        -- /launchermodtest <mod> <map>: Create game on another featured mod than the loaded one. The game starts
        -- again on that mod's files (with this switch too); the new start hosts the game by itself and quits.
        local modTest = GetCommandLineArg('/launchermodtest', 2)
        if modTest and modTest[2] and Online() then
            -- The restarted game took up the host by itself (the match may already have replaced the launcher).
            local resumed = resumedThisStart
            local status = FafOnline_Status()
            for i = 1, 120 do
                status = FafOnline_Status()
                resumed = resumedThisStart
                if resumed or (status.lobby == 'signedin' and current and not current.resume) then
                    break
                end
                Wait(0.5)
            end
            if resumed then
                Step('after the restart: loaded ' .. status.loadedMod .. ', resumed ' .. resumed)
                for i = 1, 30 do
                    if FafOnline_Status().match ~= 'idle' then
                        break
                    end
                    Wait(0.5)
                end
                Step('match ' .. FafOnline_Status().match .. ' on ' .. FafOnline_Status().loadedMod)
                Wait(3)
                ExitApplication()
                return
            end
            current:ShowPage('online')
            Step('create game on ' .. modTest[1] .. ' from ' .. status.loadedMod)
            local ok, why = current:HostRequest({ title = 'mod switch test', map = modTest[2], mod = modTest[1],
                visibility = 'public', password = '' })
            Step('create game answered ' .. tostring(ok) .. ' ' .. tostring(why))
            Wait(5)
            if not current then
                return -- the files changed in place: the walk of the menus built on them goes on and ends the game
            end
            ExitApplication()
            return
        end
        -- /launchersignintest: Sign in with FAF on the online page; the engine hands the page to the browser, Copy link
        -- puts its address on the clipboard. The test run points the sign-in at a local stand-in (SCFA_ONLINE_OAUTH).
        local signInTest = GetCommandLineArg('/launchersignintest', 0)
        if signInTest and Online() then
            current:ShowPage('online')
            local view = current.online
            view.signButton.onClick(view.signButton)
            local status = FafOnline_Status()
            for i = 1, 40 do
                status = FafOnline_Status()
                if status.code ~= '' and status.pageOpen ~= '' and status.pageOpen ~= 'opening' then
                    break
                end
                Wait(0.5)
            end
            Step('sign-in code ' .. status.code .. ', page ' .. status.pageOpen)
            Wait(2)
            Step('sign-in panel shown')
            Wait(3)
            view.copyLink.onClick(view.copyLink)
            Step('copy link pressed')
            Wait(1)
            Step('sign-in panel after copy')
            Wait(2)
            view.openPage.onClick(view.openPage)
            Wait(3)
            Step('page again: ' .. FafOnline_Status().pageOpen)
            FafOnline_CancelSignIn()
            Step('done')
            ExitApplication()
            return
        end
        -- /launchersignouttest (#596): sign in, the account menu's items, Use another FAF account, sign in again,
        -- Sign out of FAF, sign in again. The test run points the sign-in at a stand-in (SCFA_ONLINE_OAUTH) that
        -- approves the account its "browser" is signed in to, and forgets it when the browser opens the sign-out page.
        if GetCommandLineArg('/launchersignouttest', 0) and Online() then
            local function SignInAndWait(what)
                current:ShowPage('online')
                local view = current.online
                view.signButton.onClick(view.signButton)
                local status = FafOnline_Status()
                for i = 1, 60 do
                    status = FafOnline_Status()
                    if status.signIn == 'signedin' and (status.login or '') ~= '' then
                        break
                    end
                    Wait(0.5)
                end
                Wait(2) -- the launcher's refresh: the game profile follows the FAF login
                local profile = Profiles()[CurrentProfileIndex()]
                Step(what .. ': ' .. tostring(status.signIn) .. ' as ' .. tostring(status.login) .. ', game profile ' ..
                    tostring(profile and profile.Name))
            end
            local function MenuItems()
                current:Refresh()
                local labels = {}
                for _, item in current:ProfileMenuItems() do
                    table.insert(labels, item[1])
                end
                Step('account menu: ' .. table.concat(labels, ' | '))
            end
            SignInAndWait('first sign-in')
            MenuItems()
            current:SignOut(true)
            local status = FafOnline_Status()
            Step('after Use another FAF account: ' .. tostring(status.signIn) .. ', login "' ..
                tostring(status.login) .. '", page ' .. tostring(current.page))
            MenuItems()
            Wait(3) -- the browser's visit to the sign-out page
            SignInAndWait('second sign-in')
            current:SignOut(false)
            Step('after Sign out of FAF: ' .. tostring(FafOnline_Status().signIn))
            Wait(2)
            SignInAndWait('third sign-in')
            Step('done')
            ExitApplication()
            return
        end
        if Online() and FafOnline_Status().signIn == 'signedin' then
            for i = 1, 20 do
                if FafOnline_Status().lobby == 'signedin' then
                    break
                end
                Wait(1)
            end
            Step('online page, FAF lobby ' .. FafOnline_Status().lobby .. ', ' ..
                table.getn(FafOnline_Games()) .. ' games listed')
            Wait(8)
            Step('online list shown')
            -- /launcherpartytest owner|member <other login>: two clients of one lobby: the owner invites the other
            -- (by the id the lobby's player list gives), the member accepts, both see a party of two (the member's
            -- Search off), the owner removes the member, both see it gone. /launcherpartyonly ends the walk there.
            local partyTest = GetCommandLineArg('/launcherpartytest', 2)
            if partyTest and current:PageView('matchmaking') and rawget(_G, 'FafOnline_Party') then
                current:ShowPage('matchmaking')
                local role, other = partyTest[1], partyTest[2]
                local function Party()
                    current:Refresh()
                    return FafOnline_Party()
                end
                local function Until(seconds, test)
                    for i = 1, seconds do
                        if test(Party()) then
                            return true
                        end
                        Wait(1)
                    end
                    return false
                end
                if role == 'owner' then
                    local otherPlayer = nil
                    Until(90, function()
                        otherPlayer = FafOnline_Player(other)
                        return otherPlayer ~= nil and otherPlayer.id ~= nil
                    end)
                    local otherId = otherPlayer and otherPlayer.id or ''
                    local ok, why = FafOnline_PartyInvite(otherId)
                    Step('party: invited ' .. other .. ' (' .. tostring(otherId) .. '): ' .. tostring(ok) .. ' ' .. tostring(why))
                    local formed = Until(90, function(p) return table.getn(p.members or {}) >= 2 end)
                    local p = Party()
                    local names = {}
                    for _, member in p.members do
                        table.insert(names, member.login .. '[' .. table.concat(member.factions, '') .. ']')
                    end
                    Step('party: formed ' .. tostring(formed) .. ', members ' .. table.concat(names, ', ') .. ', owner ' ..
                        p.owner .. ', mine ' .. tostring(p.mine))
                    Wait(8)
                    ok, why = FafOnline_PartyKick(otherId)
                    local gone = Until(30, function(q) return table.getn(q.members or {}) == 0 end)
                    Step('party: removed ' .. other .. ': ' .. tostring(ok) .. ' ' .. tostring(why) .. ', party gone ' ..
                        tostring(gone))
                else
                    local got = Until(120, function(p) return p.invites ~= nil and p.invites[1] ~= nil end)
                    local p = Party()
                    Wait(2)
                    local notice = current.notify and current.notify.notices[1]
                    Step('party: invite seen ' .. tostring(got) .. ' from ' .. tostring(p.invites[1] and p.invites[1].login) ..
                        ', notice "' .. tostring(notice and notice.title) .. ': ' .. tostring(notice and notice.text) ..
                        '", hint "' .. tostring(current.matchView.partyHint:GetText()) .. '"')
                    Wait(4)
                    current.matchView:AnswerInvite(true)
                    local joined = Until(30, function(q) return table.getn(q.members or {}) >= 2 end)
                    p = Party()
                    local card = current.matchView.cards[1]
                    Step('party: joined ' .. tostring(joined) .. ', ' .. table.getn(p.members) .. ' members, owner ' ..
                        p.owner .. ', mine ' .. tostring(p.mine) .. ', search enabled ' ..
                        tostring(card and card.button.enabled) .. ', banner "' ..
                        tostring(current.matchView.bannerText:GetText()) .. '"')
                    local removed = Until(60, function(q) return table.getn(q.members or {}) == 0 end)
                    p = Party()
                    Step('party: after removal ' .. tostring(removed) .. ', note "' .. tostring(p.note) .. '"')
                end
                Wait(3)
                if GetCommandLineArg('/launcherpartyonly', 0) then
                    Step('done')
                    ExitApplication()
                    return
                end
            end
            -- /launchercontactstest <id>: the Contacts page: player <id> (offline) made a friend, named through FAF's
            -- API, made a foe, then taken off again, the players online listed.
            local contactsTest = GetCommandLineArg('/launchercontactstest', 1)
            if contactsTest and contactsTest[1] and current:PageView('contacts') then
                local contacts = current.contactsView
                local id = contactsTest[1]
                current:ShowPage('contacts')
                for i = 1, 30 do
                    if FafOnline_Status().lobby == 'signedin' then
                        break
                    end
                    Wait(1)
                end
                Wait(2)
                local function Line(what)
                    current:Refresh()
                    local list = FafOnline_Contacts()
                    local friends, foes = {}, {}
                    for _, item in list.friends do
                        table.insert(friends, (item.login or contacts.names[item.id] or ('#' .. item.id)) ..
                            (item.online and ' online' or ' offline'))
                    end
                    for _, item in list.foes do
                        table.insert(foes, item.login or contacts.names[item.id] or ('#' .. item.id))
                    end
                    local players, total = FafOnline_Players('', 10)
                    Step('contacts: ' .. what .. ': friends [' .. table.concat(friends, ', ') .. '], foes [' ..
                        table.concat(foes, ', ') .. '], ' .. tostring(total) .. ' online, page ' .. tostring(current.page) ..
                        ', strip ' .. tostring(current.chatStrip and not current.chatStrip:IsHidden()))
                end
                Line('start')
                contacts.chosen = { id = id }
                contacts:Toggle('friend')
                for i = 1, 6 do
                    current:Refresh()
                    Wait(1)
                end
                Line('after Add friend')
                contacts:Toggle('foe')
                Wait(2)
                Line('after Add foe')
                contacts.tab = 'foes'
                contacts:Paint()
                Wait(2)
                contacts:Toggle('foe')
                Wait(2)
                Line('after Remove foe')
                contacts.tab = 'players'
                contacts:Paint()
                Wait(2)
                Step('contacts: players tab ' .. table.getn(contacts.list.items or {}) .. ' rows, chosen ' ..
                    tostring(contacts.chosen and contacts.chosen.id))
                contacts.tab = 'friends'
                Wait(1)
            end
            -- /launchertrainingtest: the Training page: FAF's tutorials, one chosen, what Start would do (not pressed:
            -- starting one ends the walk).
            if GetCommandLineArg('/launchertrainingtest', 0) and current:PageView('training') then
                local training = current.trainingView
                current:ShowPage('training')
                for i = 1, 20 do
                    current:Refresh()
                    if training.tutorials or training.failure then
                        break
                    end
                    Wait(1)
                end
                Wait(3)
                current:Refresh()
                local lines = {}
                for _, item in (training.tutorials or {}) do
                    local plan, why = training:Plan(item)
                    table.insert(lines, item.title .. ' (' .. item.category .. ') ' .. tostring(plan or why))
                end
                Step('training: ' .. table.getn(training.tutorials or {}) .. ' tutorials: ' .. table.concat(lines, '; ') ..
                    ', chosen ' .. tostring(training.chosen and training.chosen.title) .. ', ' ..
                    table.getn(training.document.blocks or {}) .. ' blocks' ..
                    (training.failure and (', failure ' .. training.failure) or ''))
                Wait(1)
            end
            -- /launchertourneytest: the Tournaments page: FAF's tournaments by state, one chosen.
            if GetCommandLineArg('/launchertourneytest', 0) and current:PageView('tournaments') then
                local tourneys = current.tournamentsView
                current:ShowPage('tournaments')
                for i = 1, 20 do
                    current:Refresh()
                    if tourneys.tournaments or tourneys.failure then
                        break
                    end
                    Wait(1)
                end
                Wait(2)
                current:Refresh()
                local states = {}
                for _, item in (tourneys.tournaments or {}) do
                    table.insert(states, item.name .. '=' .. item.state)
                end
                Step('tourneys: ' .. table.getn(tourneys.tournaments or {}) .. ' read: ' .. table.concat(states, ', ') ..
                    ', chosen ' .. tostring(tourneys.chosen and tourneys.chosen.name) .. ', strip ' ..
                    tostring(current.rankStrip and not current.rankStrip:IsHidden()) ..
                    (tourneys.failure and (', failure ' .. tourneys.failure) or ''))
                tourneys.tab = 'signup'
                tourneys:Paint()
                Wait(2)
                Step('tourneys: sign-up open ' .. table.getn(tourneys:Shown()) .. ', chosen ' ..
                    tostring(tourneys.chosen and tourneys.chosen.name) .. ', sign-up page ' ..
                    tostring(tourneys.chosen and tourneys.chosen.signup))
                tourneys.tab = 'all'
                tourneys:Paint()
                Wait(1)
            end
            -- /launchernewstest: the News page: FAF's posts, a category, a post read, the next page.
            if GetCommandLineArg('/launchernewstest', 0) and current:PageView('news') then
                local news = current.newsView
                current:ShowPage('news')
                local function Settle(seconds)
                    for i = 1, seconds do
                        current:Refresh()
                        if not next(news.jobs) and not next(news.thumbJobs) then
                            break
                        end
                        Wait(1)
                    end
                    Wait(1)
                    current:Refresh()
                end
                Settle(20)
                local post = news.chosen
                local all = news:Feed('all')
                Step('news: ' .. table.getn(all.posts or {}) .. ' posts, page ' .. all.pageNumber .. ', more ' ..
                    tostring(all.more) .. ', first ' .. tostring(post and post.title) .. ' [' ..
                    tostring(post and table.concat(post.categories, ', ')) .. '], ' .. table.getn(news.document.blocks or {}) ..
                    ' blocks, picture ' .. tostring(post and post.large) .. (news.failure and (', failure ' .. news.failure) or ''))
                Wait(2)
                -- Each tab loads its own categories: its posts, its count, the post read, and Load more below the cards
                -- or the note (never over the note).
                for _, tab in { 'tournament', 'updates', 'community' } do
                    news:PickTab(tab)
                    Settle(20)
                    local feed = news:Feed(tab)
                    local first = feed.posts and feed.posts[1]
                    local more = news.moreButton
                    Step('news: tab ' .. tab .. ': ' .. table.getn(feed.posts or {}) .. ' posts, more ' ..
                        tostring(feed.more) .. ', count ' .. tostring(news.categories and news.categories[tab] and
                        news.categories[tab].count) .. ', first ' .. tostring(first and first.title) .. ' (' ..
                        tostring(first and string.sub(first.date or '', 1, 10)) .. '), reading ' ..
                        tostring(news.chosen and news.chosen.title) .. ', note "' .. tostring(news.noteText) ..
                        '", load more ' .. tostring(not more:IsHidden()) .. ' at ' .. more.Top() .. ' (note ends ' ..
                        news.note.Bottom() .. ')' .. (news.failure and (', failure ' .. news.failure) or ''))
                    Wait(2)
                end
                news:PickTab('updates')
                news:Load()
                Settle(20)
                local updates = news:Feed('updates')
                Step('news: updates after Load more: ' .. table.getn(updates.posts or {}) .. ' posts, page ' ..
                    updates.pageNumber .. ', more ' .. tostring(updates.more))
                news:PickTab('all')
                news:Load()
                Settle(20)
                Step('news: after Load more: ' .. table.getn(all.posts or {}) .. ' posts, page ' .. all.pageNumber ..
                    ', more ' .. tostring(all.more))
                Wait(1)
            end
            -- /launchermappreviewtest: game tiles (the games list's own) for maps not on this computer show FAF's
            -- preview: one FAF has, one it hasn't, a generated map (none asked for), and one on this computer.
            if GetCommandLineArg('/launchermappreviewtest', 0) then
                MapPreviewTest(current, Step)
            end
            -- /launcherlinkstest: the Links page under News: its cards, their hosts, the strip (no link is opened).
            if GetCommandLineArg('/launcherlinkstest', 0) and current:PageView('links') then
                local links = current.linksView
                current:ShowPage('links')
                Wait(2)
                local hosts = {}
                for _, card in links.cards do
                    table.insert(hosts, card.link[1] .. '=' .. import('/scfa/modules/lua/ui/launcher/linkspage.lua').Host(card.link[5]))
                end
                local first = links.cards[1]
                Step('links: ' .. table.getn(links.cards) .. ' cards (' .. table.concat(hosts, ', ') .. '), strip ' ..
                    tostring(current.newsStrip and not current.newsStrip:IsHidden()) .. ', first at ' ..
                    tostring(first and (first.Left() .. ',' .. first.Top() .. ' ' .. first.Width() .. 'x' .. first.Height())))
                Wait(1)
            end
            -- /launcherreporttest <id>: the report dialog on that player: the checks, a report sent, the history.
            if GetCommandLineArg('/launcherreporttest', 1) then
                local Report = import('/scfa/modules/lua/ui/launcher/report.lua')
                local target = GetCommandLineArg('/launcherreporttest', 1)[1]
                local report = Report.Open(current, { id = target, login = 'user' .. target })
                Wait(1)
                report.text.edit:SetText('short')
                report:Paint()
                local early = report.status:GetText()
                report.text.edit:SetText('Left the game in the first minute and told the team in chat to give up.')
                report.game.edit:SetText('11171272')
                report:Paint()
                local noTime = report.status:GetText()
                report.time.edit:SetText('05:30')
                report:Paint()
                Step('report: checks: "' .. tostring(early) .. '" / "' .. tostring(noTime) .. '", send enabled ' ..
                    tostring(report.send.enabled))
                report:Send()
                for i = 1, 20 do
                    if not report.jobs.send then
                        break
                    end
                    Wait(1)
                end
                Wait(1)
                Step('report: after Send: "' .. tostring(report.status:GetText()) .. '", sent ' .. tostring(report.sent))
                report.tab = 'history'
                report:LoadHistory()
                report:Paint()
                for i = 1, 20 do
                    if not report.jobs.history then
                        break
                    end
                    Wait(1)
                end
                Wait(2)
                local first = report.history and report.history[1]
                Step('report: history: ' .. tostring(report.history and table.getn(report.history)) .. ' reports, ' ..
                    'first ' .. tostring(first and (first.who .. ' ' .. first.status .. ' game ' .. tostring(first.game))) ..
                    ', note "' .. tostring(report.historyNote:GetText()) .. '"')
                Wait(2)
                report:Close()
            end
            -- /launcherupdatetest <version>: the release list read, that version taken as the running one (a test
            -- build has none of its own), the releases compared, "What's new" open.
            if GetCommandLineArg('/launcherupdatetest', 1) and current.updates then
                local updates = current.updates
                updates.testVersion = GetCommandLineArg('/launcherupdatetest', 1)[1]
                updates.releases = nil
                updates:Check()
                for i = 1, 20 do
                    current:Refresh()
                    if updates.releases or updates.failure then
                        break
                    end
                    Wait(1)
                end
                local newer = {}
                for _, release in (updates.newer or {}) do
                    table.insert(newer, release.tag_name)
                end
                updates:Open()
                Wait(2)
                Step('update: running ' .. updates:Running() .. ', ' .. tostring(updates.releases and
                    table.getn(updates.releases)) .. ' releases, newer: ' .. table.concat(newer, ', ') .. ', blocks ' ..
                    tostring(updates.shownBlocks) .. (updates.failure and (', failure ' .. updates.failure) or ''))
                Wait(2)
                updates:Close()
            end
            -- /launchereventstest: the Events page: the sources read, the three views, a day, an event, a suggestion
            -- composed (not opened).
            if GetCommandLineArg('/launchereventstest', 0) and current:PageView('events') then
                local events = current.eventsView
                current:ShowPage('events')
                for i = 1, 20 do
                    current:Refresh()
                    if not next(events.jobs) then
                        break
                    end
                    Wait(1)
                end
                Wait(1)
                local counts = {}
                for key, list in events.sources do
                    table.insert(counts, key .. ' ' .. table.getn(list))
                end
                table.sort(counts)
                local first = events.shown and events.shown[1]
                Step('events: sources ' .. table.concat(counts, ', ') .. '; coming up ' .. table.getn(events.shown or {}) ..
                    ', first ' .. tostring(first and (first.entry.title .. ' day ' .. first.day .. ' ' ..
                    tostring(first.clock))) .. (events.failure and (', failure ' .. events.failure) or ''))
                if first then
                    events.chosen = first
                    events.day = first.day
                    events:Paint()
                end
                Wait(2)
                events.mode = 'week'
                events:Paint()
                Wait(1)
                local from, to = events:Range()
                Step('events: week ' .. from .. '-' .. to .. ', ' .. table.getn(events.shown) .. ' shown, range "' ..
                    tostring(events.range:GetText()) .. '"')
                Wait(2)
                events.mode = 'month'
                events.chosen = nil
                events:Paint()
                Wait(1)
                local chips = 0
                for _, cell in events.cells do
                    for _, chip in cell.chips do
                        chips = chips + ((chip.occurrence and not chip:IsHidden()) and 1 or 0)
                    end
                end
                Step('events: month "' .. tostring(events.range:GetText()) .. '", ' .. table.getn(events.shown) ..
                    ' shown, ' .. chips .. ' chips')
                Wait(2)
                local EventsPage = import('/scfa/modules/lua/ui/launcher/eventspage.lua')
                local form = EventsPage.Suggest(current, events)
                form.dryRun = true
                form.title.edit:SetText('Test cup')
                form.day.edit:SetText('2026-12-12')
                form.time.edit:SetText('25:00')
                form:Paint()
                local bad = form.status:GetText()
                form.time.edit:SetText('18:30')
                form.endTime.edit:SetText('21:00')
                form.host.edit:SetText('Test clan')
                form.repeats = 'weekly'
                form:Paint()
                Wait(1)
                form:Send()
                Step('events: suggestion: bad time "' .. tostring(bad) .. '", entry ' .. tostring(form.json) ..
                    ', address ' .. tostring(form.issueUrl and string.sub(form.issueUrl, 1, 70)))
                Wait(2)
                form:Close()
            end
            -- /launcheranimtest: motion: a page switch fades and slides the new page in (mid-way alpha below 1, its
            -- left edge off its place), and everything ends at rest (alpha 1, edge back, no tween left); a dialog the
            -- same; with Reduce motion on, the switch lands at once.
            if GetCommandLineArg('/launcheranimtest', 0) and current.pages.links and current.pages.news then
                current:ShowPage('news')
                WaitSeconds(0.6)
                current:ShowPage('links')
                local page = current.pages.links
                WaitSeconds(0.06)
                local midAlpha, midOffset, running = page:GetAlpha(), page.Left() - current.content.Left(), Anim.Running()
                local strip = current.newsStrip and current.newsStrip.tabs
                local midSlider = strip and strip.slider.Left()
                WaitSeconds(0.6)
                local linksTab = nil
                for _, tab in (strip and strip.items or {}) do
                    if tab.key == 'links' then
                        linksTab = tab
                    end
                end
                Step('anim: tab underline mid-way at ' .. tostring(midSlider) .. ', at rest ' ..
                    tostring(strip and strip.slider.Left()) .. ' under the Links tab at ' ..
                    tostring(linksTab and linksTab.Left()))
                Step('anim: page mid-way alpha ' .. string.format('%.2f', midAlpha) .. ' offset ' .. midOffset ..
                    ' tweens ' .. running .. '; at rest alpha ' .. string.format('%.2f', page:GetAlpha()) ..
                    ' offset ' .. (page.Left() - current.content.Left()) .. ' tweens ' .. Anim.Running())
                local cover = Widgets.Modal(current.root, 500, 300)
                WaitSeconds(0.05)
                local dialogMid = cover:GetAlpha()
                WaitSeconds(0.5)
                Step('anim: dialog mid-way alpha ' .. string.format('%.2f', dialogMid) .. ', at rest ' ..
                    string.format('%.2f', cover:GetAlpha()) .. ', tweens ' .. Anim.Running())
                cover:Destroy()
                local Prefs = import('/lua/user/prefs.lua')
                Prefs.SetOption('scfa_reduce_motion', true)
                current:ShowPage('news')
                WaitSeconds(0.03)
                Step('anim: reduce motion: alpha at once ' .. string.format('%.2f', current.pages.news:GetAlpha()) ..
                    ', offset ' .. (current.pages.news.Left() - current.content.Left()) .. ', tweens ' .. Anim.Running())
                Prefs.SetOption('scfa_reduce_motion', false)
            end
            -- /launcherunitstest: the Units page: the blueprints read, a faction's units, a filter, a unit's card.
            if GetCommandLineArg('/launcherunitstest', 0) and current:PageView('units') then
                local units = current.unitsView
                current:ShowPage('units')
                for i = 1, 60 do
                    current:Refresh()
                    if units.units or units.failure then
                        break
                    end
                    Wait(1)
                end
                Wait(2)
                current:Refresh()
                local counts = {}
                for faction, count in (units.counts or {}) do
                    table.insert(counts, faction .. ' ' .. count)
                end
                table.sort(counts)
                Step('units: ' .. tostring(units.units and table.getn(units.units)) .. ' read (' .. table.concat(counts, ', ') ..
                    '), ' .. units.faction .. ' shows ' .. table.getn(units.shown or {}) .. (units.failure and (', failure ' ..
                    units.failure) or ''))
                -- The UEF T1 land units, then the Percival (uel0303, T3) by its id.
                units.tech = 'T1'
                units.kind = 'LAND'
                units:Filter()
                Wait(1)
                local names = {}
                for _, unit in (units.shown or {}) do
                    table.insert(names, unit.name)
                end
                Step('units: UEF T1 land: ' .. table.concat(names, ', '))
                units.tech = 'all'
                units.kind = 'all'
                units.search.edit:SetText('uel0303')
                units:Filter()
                Wait(2)
                local unit = units.chosen
                local facts = unit and units:Facts(unit)
                Step('units: uel0303: ' .. tostring(unit and unit.name) .. ' / ' .. tostring(unit and unit.role) .. ', ' ..
                    (facts and table.concat(facts.values, ' | ') or 'no facts') .. ', weapons ' ..
                    tostring(facts and table.getn(facts.weapons)) .. ', icon ' .. tostring(unit and unit.icon) .. ', back ' ..
                    tostring(unit and unit.back))
                Wait(2)
                units.search.edit:SetText('')
                units.faction = 'SERAPHIM'
                units:Filter()
                Wait(2)
                local acu = units.chosen
                local acuFacts = acu and units:Facts(acu)
                local acuWeapons = {}
                for _, weapon in (acuFacts and acuFacts.weapons or {}) do
                    table.insert(acuWeapons, weapon.name .. ' ' .. weapon.dps)
                end
                Step('units: Seraphim shows ' .. table.getn(units.shown or {}) .. ', first ' .. tostring(acu and acu.id) ..
                    ' damage/s ' .. tostring(acuFacts and acuFacts.values[8]) .. ' (' .. table.concat(acuWeapons, '; ') .. ')')
                Wait(1)
            end
            -- /launcherboardstest: the Leaderboards page: the 1v1 ranking, the signed-in player's place and the jump to
            -- it, another ladder, a search by name.
            if GetCommandLineArg('/launcherboardstest', 0) and current:PageView('leaderboards') then
                local boards = current.leaderboardsView
                current:ShowPage('leaderboards')
                local function Settle(seconds)
                    for i = 1, seconds do
                        current:Refresh()
                        if not next(boards.jobs) then
                            break
                        end
                        Wait(1)
                    end
                    current:Refresh()
                end
                Settle(15)
                local mine = boards.mine[boards.board .. ':active']
                Step('boards: ' .. boards.board .. ' ' .. table.getn(boards.rows or {}) .. ' rows of ' ..
                    tostring(boards.total) .. ', page ' .. boards.pageNumber .. ' of ' .. tostring(boards.pages) ..
                    ', first ' .. tostring(boards.rows and boards.rows[1] and (boards.rows[1].login .. ' ' ..
                    boards.rows[1].rating)) .. ', mine ' .. tostring(mine and mine.state) .. ' rank ' ..
                    tostring(mine and mine.row and mine.row.rank) .. (boards.failure and (', failure ' .. boards.failure) or '') ..
                    ', compact tabs ' .. tostring(current.compactTabs))
                Wait(2)
                boards:FindMe()
                Settle(15)
                Step('boards: after Show me: page ' .. boards.pageNumber .. ', chosen ' ..
                    tostring(boards.chosen and boards.chosen.login) .. ' rank ' .. tostring(boards.chosen and boards.chosen.rank))
                Wait(2)
                boards:Choose('tmm_2v2')
                Settle(15)
                Step('boards: 2v2 ' .. table.getn(boards.rows or {}) .. ' rows, total ' .. tostring(boards.total))
                boards.search.edit:SetText('dost')
                boards.pageNumber = 1
                boards:Load()
                Settle(15)
                Step('boards: search dost: ' .. table.getn(boards.rows or {}) .. ' rows, first ' ..
                    tostring(boards.rows and boards.rows[1] and boards.rows[1].login) .. ', rank shown ' ..
                    tostring(boards.rows and boards.rows[1] and boards.rows[1].rank))
                boards.search.edit:SetText('')
                Wait(2)
            end
            -- /launchermapstest: the Maps page: this computer's maps, the vault's first page, a map downloaded and removed.
            if GetCommandLineArg('/launchermapstest', 0) and current:PageView('maps') then
                local maps = current.mapsView
                current:ShowPage('maps')
                Wait(2)
                Step('maps: ' .. table.getn(maps:Items()) .. ' on this computer')
                maps.tab = 'vault'
                maps:Search()
                for i = 1, 15 do
                    current:Refresh()
                    if not maps.jobs.search then
                        break
                    end
                    Wait(1)
                end
                maps.chosen = maps.vault[1]
                Wait(3)
                Step('maps: vault ' .. table.getn(maps.vault) .. ' maps, page ' .. maps.vaultPage .. ' of ' ..
                    tostring(maps.vaultPages) .. ', first ' .. tostring(maps.chosen and maps.chosen.name) ..
                    (maps.failure and (', failure ' .. maps.failure) or ''))
                if maps.chosen then
                    maps:Act()
                    for i = 1, 20 do
                        current:Refresh()
                        if not maps.jobs.install then
                            break
                        end
                        Wait(1)
                    end
                    Wait(2)
                    local file = '/maps/' .. maps.chosen.folder .. '/' .. maps.chosen.folder .. '_scenario.lua'
                    local loaded, why = pcall(import('/lua/ui/maputil.lua').LoadScenario, file)
                    Step('maps: after Download: ' .. tostring(maps.statusText) .. ', installed ' ..
                        tostring(maps:Installed(maps.chosen)) .. ', file seen ' .. tostring(DiskGetFileInfo(file) and true) ..
                        ', load ' .. tostring(loaded) .. ' ' .. tostring(loaded and type(why) or why))                    maps:Act()
                    Wait(2)
                    Step('maps: after Remove: ' .. tostring(maps.statusText) .. ', installed ' ..
                        tostring(maps:Installed(maps.chosen)))
                end
            end
            -- /launchercooptest: the Campaign page: FAF's missions, the first one's fastest completions.
            if GetCommandLineArg('/launchercooptest', 0) and current.pages.coop then
                -- Custom games names a co-op game's mission without a visit to the Co-op page.
                current:ShowPage('online')
                Wait(3)
                Step('games: x1ca_coop_001.v0030 is ' .. GameCards.MapName('x1ca_coop_001.v0030'))
                current:ShowPage('coop')
                for i = 1, 15 do
                    local coop = current.coopView
                    if coop.missions and coop.chosen and coop.results[coop.chosen.id] then
                        break
                    end
                    Wait(1)
                end
                Wait(2)
                local coop = current.coopView
                Step('co-op: ' .. table.getn(coop.missions or {}) .. ' missions, first ' ..
                    tostring(coop.chosen and coop.chosen.name) .. ' (' .. tostring(coop.chosen and coop.chosen.folder) ..
                    '), ' .. table.getn(coop.chosen and coop.results[coop.chosen.id] or {}) .. ' completions' ..
                    (coop.failure and (', failure ' .. coop.failure) or ''))
                Wait(2)
                -- Hosting a mission whose map isn't here: the map comes first, then the host; a map with no download
                -- says why. Only the stand-in API's missions, and the host is recorded here, not sent.
                local hostNow, hosted = coop.HostNow, {}
                coop.HostNow = function(self, mission)
                    table.insert(hosted, mission.folder)
                end
                local function HostAndWait(mission)
                    local seen, said = {}, {}
                    coop:Choose(mission)
                    coop:Host()
                    for i = 1, 40 do
                        local text = tostring(coop.statusText)
                        if not seen[text] then
                            seen[text] = true
                            table.insert(said, text)
                        end
                        if not coop.mapFetch then
                            break
                        end
                        Wait(0.25)
                    end
                    return table.concat(said, ' / ')
                end
                local fetched = {}
                for _, mission in coop.missions or {} do
                    if string.find(mission.folder, '^standin_coop_') then
                        local had = Widgets.LocalScenario(mission.folder) and true or false
                        local before = table.getn(hosted)
                        local said = HostAndWait(mission)
                        local here = Widgets.LocalScenario(mission.folder) and true or false
                        Step('co-op: host ' .. mission.name .. ' (' .. mission.folder .. '): map here before ' ..
                            tostring(had) .. ', after ' .. tostring(here) .. ', hosted ' ..
                            tostring(table.getn(hosted) > before) .. ', said: ' .. said)
                        if here and not had then
                            table.insert(fetched, mission)
                        end
                    end
                end
                for _, mission in fetched do
                    local before = table.getn(hosted)
                    coop:Choose(mission)
                    coop:Host()
                    Step('co-op: host ' .. mission.name .. ' again: downloading ' .. tostring(coop.mapFetch ~= nil) ..
                        ', hosted at once ' .. tostring(table.getn(hosted) > before))
                    if rawget(_G, 'FafLibrary_RemoveMap') then
                        FafLibrary_RemoveMap(mission.folder)
                        Widgets.ForgetScenario(mission.folder)
                    end
                end
                coop.HostNow = hostNow
                -- The open games: in the order the titles say, the card under the mouse, one chosen, its mission again.
                local function Order()
                    local titles = {}
                    for _, item in coop.games.shown do
                        table.insert(titles, item.title)
                    end
                    return table.concat(titles, ' | ')
                end
                local function Mouse(control, kind)
                    return control:HandleEvent({ Type = kind, Modifiers = { Left = true } })
                end
                Step('co-op: sorted at start by ' .. tostring(coop.games.sort.column) .. ', down ' ..
                    tostring(coop.games.sort.down) .. ': ' .. Order())
                coop.games.sort.column, coop.games.sort.down = nil, false
                coop.games:Paint()
                Step('co-op: games ' .. table.getn(coop.games.items) .. ', own order: ' .. Order())
                -- A title clicked where the mouse would find it, three times: up, down, the list's own order.
                for _, column in { 'Title', 'Mods' } do
                    local area = coop.games.header.areas[column]
                    local x, y = (area.Left() + area.Right()) / 2, (area.Top() + area.Bottom()) / 2
                    for pass = 1, 3 do
                        Mouse(area, 'ButtonPress')
                        Step('co-op: click ' .. pass .. ' on ' .. column .. ' (hit ' .. tostring(area:HitTest(x, y)) ..
                            '): ' .. tostring(coop.games.sort.column) .. ' ' .. tostring(coop.games.sort.down) .. ': ' ..
                            Order())
                    end
                end
                for _, column in { 'Mission', 'Title', 'Players', 'Avg. rating', 'Host', 'Lifetime', 'Access', 'Mods' } do
                    for pass = 1, 2 do
                        coop.games.sort:Click(column)
                        coop.games:Paint()
                        Step('co-op: by ' .. column .. (pass == 1 and ' up: ' or ' down: ') .. Order())
                    end
                    coop.games.sort:Click(column)
                    coop.games:Paint()
                end
                Step('co-op: own order again: ' .. Order())
                coop.games.sort:Click('Title')
                coop.games:Paint()
                local row = coop.games.rows[1]
                for _, each in coop.games.rows do -- the one with the most mods, as its card has the most on it
                    if each.item and row.item and each.item.simMods > row.item.simMods then
                        row = each
                    end
                end
                if row.item then
                    for _, item in coop.games.shown do
                        local mods = {}
                        for _, mod in GameCards.SimMods(item) do
                            table.insert(mods, mod.name .. (mod.missing and ' (missing)' or ''))
                        end
                        Step('co-op: ' .. item.title .. ': ' .. GameCards.MapName(item.map) .. ', ' .. GameCards.Seats(item) .. '/' ..
                            item.maxPlayers .. ', avg ' .. tostring(item.average) .. ', host ' .. item.host .. ', open ' ..
                            GameCards.OpenFor(item) .. ', mods ' .. table.concat(mods, ', '))
                    end
                    Mouse(row, 'MouseEnter')
                    Wait(1)
                    Step('co-op: card shown ' .. tostring(not coop.hover:IsHidden()) .. ' for ' .. row.item.title)
                    Wait(3)
                    Mouse(row, 'MouseExit')
                    Step('co-op: card hidden ' .. tostring(coop.hover:IsHidden()))
                    -- A mod this computer has, known by its uid.
                    for uid, mod in import('/lua/mods.lua').AllMods() do
                        local known = GameCards.SimMods({ mods = { { uid = uid, name = mod.name },
                            { uid = uid .. '-other', name = 'Other' } } })
                        Step('co-op: mods ' .. known[1].name .. ' missing ' .. tostring(known[1].missing) .. ', ' ..
                            known[2].name .. ' missing ' .. tostring(known[2].missing))
                        break
                    end
                    -- The stand-in lobby changes a game for each of these two: a player comes in, then it closes.
                    local function CardTeam()
                        for _, game in coop.games.items do
                            if game.title == 'Blockade, all welcome' then
                                return GameCards.Seats(game)
                            end
                        end
                        return 'gone'
                    end
                    for _, each in coop.games.rows do
                        if each.item and each.item.title == 'Blockade, all welcome' then
                            Mouse(each, 'ButtonPress')
                            Mouse(each, 'MouseEnter')
                        end
                    end
                    Wait(1)
                    Step('co-op: before: players ' .. CardTeam() .. ', card hidden ' .. tostring(coop.hover:IsHidden()))
                    local content = coop.hover.content
                    FafOnline_SetFriend('501', true)
                    Wait(2)
                    Step('co-op: a player came in: players ' .. CardTeam() .. ', card rebuilt ' ..
                        tostring(coop.hover.content ~= content) .. ', hidden ' .. tostring(coop.hover:IsHidden()))
                    FafOnline_SetFriend('502', true)
                    Wait(2)
                    Step('co-op: it closed: players ' .. CardTeam() .. ', card for it ' ..
                        tostring(coop.hover.want and coop.hover.want.title) .. ', game ' ..
                        tostring(coop.game and coop.game.title) .. ', tab ' .. coop.tab)
                    Wait(1)
                    Mouse(coop.games.hoverRow or row, 'MouseExit')
                    for _, each in coop.games.rows do -- again: the list is one shorter now
                        if each.item and table.getn(each.item.mods) > 2 then
                            row = each
                        end
                    end
                    Mouse(row, 'ButtonPress')
                    Wait(1)
                    Step('co-op: tab ' .. coop.tab .. ', game ' .. tostring(coop.game and coop.game.title) .. ', mission ' ..
                        tostring(coop.chosen and coop.chosen.name) .. ', panels ' .. tostring(coop.missionPanel:IsHidden()) ..
                        ' ' .. tostring(coop.gamePanel:IsHidden()))
                    coop.gamePanel.roster.top = 99
                    coop.gamePanel.roster:Paint()
                    local top, fit, total = coop.gamePanel.roster:Scrolled()
                    Step('co-op: roster scrolled: ' .. fit .. ' of ' .. total .. ' lines, from ' .. top)
                    Wait(3)
                    coop.tab = 'mission'
                    coop:Paint()
                    Step('co-op: back to the mission, panels ' .. tostring(coop.missionPanel:IsHidden()) .. ' ' ..
                        tostring(coop.gamePanel:IsHidden()))
                    Wait(1)
                    for _, item in coop.games.shown do
                        if item.password then
                            local before = Widgets.OpenModals()
                            current:JoinGame(item)
                            Step('co-op: join ' .. item.title .. ': ' .. (Widgets.OpenModals() - before) ..
                                ' password prompt, match ' .. tostring(FafOnline_Status().match))
                        end
                    end
                    current:ShowPage('online')
                    Wait(1)
                    -- The sort the next start opens with.
                    coop.games.sort.column, coop.games.sort.down = 'Host', false
                    coop.games.sort:Click('Host')
                    local grid = current.online.grid
                    grid:SetMode('list')
                    grid.sort.column, grid.sort.down = nil, false
                    for pass = 1, 2 do
                        grid.sort:Click('Title')
                        current:Refresh()
                        local titles = {}
                        for _, item in grid.items do
                            table.insert(titles, item.title)
                        end
                        Step('games list: by Title ' .. (pass == 1 and 'up: ' or 'down: ') .. table.concat(titles, ' | '))
                    end
                    Wait(2)
                    local function Tile(mode)
                        grid:SetMode(mode)
                        current:Refresh()
                        for _, cell in grid.cells do
                            if cell.item and cell.item.title == 'nine mods, no noobs' then
                                current.online.hover:Want(cell.item, cell)
                                Wait(1.5)
                                Step('games ' .. mode .. ': card hidden ' .. tostring(current.online.hover:IsHidden()))
                                Wait(2)
                                current.online.hover:Want(nil)
                            end
                        end
                    end
                    Tile('list')
                    Tile('grid')
                    grid:SetMode('list')
                    Step('games list: shown')
                    grid.sort:Click('Title')
                    grid:SetMode('grid')
                    current:Refresh()
                    Wait(1)
                    current:ShowPage('replays')
                    Wait(3)
                    local replays = current.replaysView
                    for _, column in { 'Date', 'Map', 'Title' } do
                        local began = GetSystemTimeSeconds()
                        replays.localList.sort:Click(column)
                        replays.localList:Paint()
                        Step(string.format('replays: %d by %s in %.2f s, first %s', table.getn(replays.localList.shown), column,
                            GetSystemTimeSeconds() - began, tostring(replays.localList.shown[1] and
                            replays.localList.shown[1].when)))
                    end
                    for i = 1, 40 do
                        if not replays.readingAll then
                            break
                        end
                        Wait(0.5)
                    end
                    Step('replays: all read ' .. tostring(not replays.readingAll) .. ', first ' ..
                        replays:Title(replays.localList.shown[1]) .. ', last ' ..
                        replays:Title(replays.localList.shown[table.getn(replays.localList.shown)]))
                    replays.localList.sort:Click('Title')
                    replays.localList.sort:Click('Title')
                    -- Every list of every page built, by every column, up and down.
                    local lists, sorts, bad = 0, 0, 0
                    for list in Widgets.Lists() do
                        local alive, hidden = pcall(list.IsHidden, list)
                        if alive and list.sortable and list ~= replays.localList then
                            lists = lists + 1
                            local kept, keptDown = list.sort.column, list.sort.down
                            for _, column in list.columns do
                                for pass = 1, 2 do
                                    list.sort.column, list.sort.down = column[1], pass == 2
                                    local fine, why = pcall(list.Arrange, list, true)
                                    sorts = sorts + 1
                                    if not fine or table.getn(list.shown) ~= table.getn(list.items) then
                                        bad = bad + 1
                                        Step('sort: ' .. column[1] .. ' failed: ' .. tostring(why))
                                    end
                                end
                            end
                            list.sort.column, list.sort.down = kept, keptDown
                            list:Arrange(true)
                        end
                    end
                    Step('sort: ' .. lists .. ' lists, ' .. sorts .. ' sorts, ' .. bad .. ' failed')
                end
            end
            -- /launchercoopjoin: a double-click on a co-op game's row. On other game files the game starts again on
            -- co-op's and joins there.
            if GetCommandLineArg('/launchercoopjoin', 0) and current:PageView('coop') and not resumedThisStart then
                current:ShowPage('coop')
                Wait(4)
                for _, row in current.coopView.games.rows do
                    if row.item and row.item.title == 'a map FAF has no mission for' then
                        Step('co-op: double-click on ' .. row.item.title)
                        row:HandleEvent({ Type = 'ButtonDClick', Modifiers = { Left = true } })
                        return
                    end
                end
            end
            -- /launchermatchtest: the Matchmaking page: the queues FAF's lobby lists, a search started and stopped.
            if GetCommandLineArg('/launchermatchtest', 0) and current:PageView('matchmaking') then
                current:ShowPage('matchmaking')
                Wait(3)
                local queues = FafOnline_Queues().queues or {}
                local names = {}
                for _, queue in queues do
                    table.insert(names, queue.name .. ' ' .. queue.players .. '/' .. queue.popIn .. 's')
                end
                Step('matchmaking: ' .. table.getn(queues) .. ' queues: ' .. table.concat(names, ', '))
                local first = current.matchView.queues and current.matchView.queues[1]
                if first then
                    current.matchView:Toggle(first)
                    Wait(3)
                    current.matchView:Refresh()
                    Step('matchmaking: after Search, state ' .. FafOnline_Queues().state)
                    Wait(2)
                    current.matchView:StopAll()
                    Wait(3)
                    Step('matchmaking: after Stop, state ' .. FafOnline_Queues().state)
                end
            end
            -- /launcheruploadtest: a map and a mod of the vault's own folders uploaded to FAF's vault (both
            -- downloaded from the stand-in first, taken off again at the end).
            if GetCommandLineArg('/launcheruploadtest', 0) and current:PageView('maps') and rawget(_G, 'FafLibrary_Upload') then
                local Upload = import('/scfa/modules/lua/ui/launcher/upload.lua')
                local function Job(id)
                    for i = 1, 30 do
                        local state = FafLibrary_Job(id)
                        if not state or state.state ~= 'working' then
                            return state
                        end
                        Wait(1)
                    end
                end
                local function Up(subject)
                    local dialog = Upload.Open(current, subject)
                    Wait(1)
                    dialog:Upload()
                    for i = 1, 30 do
                        Wait(1)
                        if not dialog.job then
                            break
                        end
                    end
                    Step('upload: ' .. subject.kind .. ' ' .. subject.folder .. ': ' .. tostring(dialog.statusText))
                    Wait(2)
                    dialog:Close()
                end
                for i = 1, 30 do
                    if FafOnline_Status().lobby == 'signedin' then
                        break
                    end
                    Wait(1)
                end
                local map = Job(FafLibrary_InstallMap({ url = 'http://127.0.0.1:18460/thumbs/standin_crossing.zip' }))
                Step('upload: map downloaded: ' .. tostring(map and map.state) .. ' ' .. tostring(map and map.message))
                current:ShowPage('maps')
                Up({ kind = 'map', folder = 'standin_crossing', name = 'Stand-in Crossing' })
                local mod = Job(FafLibrary_InstallMod({ url = 'http://127.0.0.1:18460/thumbs/mods/test_economy.zip',
                    uid = 'A1B2C3D4-0000-0000-0000-000000000001' }))
                Step('upload: mod installed: ' .. tostring(mod and mod.state) .. ' ' .. tostring(mod and mod.message))
                Up({ kind = 'mod', folder = mod and mod.message ~= '' and mod.message or 'test_economy', name = 'Test Economy' })
                Up({ kind = 'map', folder = 'no_such_map', name = 'nothing' })
                FafLibrary_RemoveMap('standin_crossing')
                if rawget(_G, 'FafLibrary_RemoveMod') then
                    FafLibrary_RemoveMod(mod and mod.message ~= '' and mod.message or 'test_economy')
                end
                Wait(1)
            end
            -- /launcherreviewstest: a vault map's reviews: read, the player's own written, changed and taken off.
            if GetCommandLineArg('/launcherreviewstest', 0) and current:PageView('maps') then
                local maps = current.mapsView
                current:ShowPage('maps')
                maps.tab = 'vault'
                maps:Search()
                for i = 1, 15 do
                    current:Refresh()
                    if not maps.jobs.search then
                        break
                    end
                    Wait(1)
                end
                maps.chosen = maps.vault[1]
                current:Refresh()
                Wait(1)
                local Reviews = import('/scfa/modules/lua/ui/launcher/reviews.lua')
                local reviews = Reviews.Open(current, { kind = 'map', id = maps.chosen.id, name = maps.chosen.name })
                local function Settle()
                    for i = 1, 15 do
                        Wait(1)
                        if not next(reviews.jobs) then
                            break
                        end
                    end
                    Wait(1)
                end
                local function Line(what)
                    local list = {}
                    for _, review in (reviews.reviews or {}) do
                        table.insert(list, review.login .. ' ' .. review.score .. ' "' .. review.text .. '"')
                    end
                    Step('reviews: ' .. what .. ': ' .. table.getn(reviews.reviews or {}) .. ' [' .. table.concat(list, '; ') ..
                        '], latest ' .. tostring(reviews.latest) .. ', mine ' .. tostring(reviews.mine and reviews.mine.id) ..
                        ', status ' .. tostring(reviews.statusText) .. (reviews.failure and (', failure ' .. reviews.failure) or ''))
                end
                Settle()
                Line('opened')
                reviews.score = 4
                reviews.text.edit:SetText('Good map for the walk')
                reviews:Save()
                Settle()
                Line('after Save')
                reviews.score = 2
                reviews.text.edit:SetText('Changed my mind')
                reviews:Save()
                Settle()
                Line('after Update')
                reviews:Delete()
                Settle()
                Line('after Delete')
                reviews:Close()
                Wait(1)
            end
            -- /launchernotifytest: notifications away from the chat: a line naming the player, a private message
            -- (each a toast and a notice), the bell's list, a notice's click opening its conversation.
            if GetCommandLineArg('/launchernotifytest', 0) and current:PageView('chat') and current.notify then
                current:ShowPage('chat')
                current.chatView:Start()
                for i = 1, 20 do
                    if FafChat_Status().state == 'joined' and table.getn(FafChat_Status().channels) > 0 then
                        break
                    end
                    Wait(1)
                end
                Wait(2)
                current:ShowPage('units')
                Wait(2)
                FafChat_Say('#aeolus', 'ping from the walk')
                Wait(3)
                FafChat_Say('Nadir', 'psst')
                Wait(3)
                current:Refresh()
                local titles = {}
                for _, notice in current.notify.notices do
                    table.insert(titles, notice.kind .. ': ' .. notice.title .. ' / ' .. notice.text)
                end
                Step('notify: ' .. table.getn(current.notify.notices) .. ' notices, ' .. current.notify.unseen ..
                    ' unseen, ' .. table.getn(current.notify.toasts) .. ' toasts: ' .. table.concat(titles, '; '))
                Wait(1)
                current.notify:OpenList()
                Wait(2)
                local fit = current.topFit or {}
                Step('notify: list open, unseen ' .. current.notify.unseen .. ', top bar need ' .. tostring(fit.need) ..
                    ' room ' .. tostring(fit.room) .. ' ends ' .. tostring(fit.ends) .. ' first ' .. tostring(fit.first) ..
                    ' who ' .. tostring(fit.who))
                if current.notify.list and current.notify.list.Close then
                    current.notify.list.Close()
                end
                current.notify:Act(current.notify.notices[1])
                Wait(2)
                Step('notify: after the newest notice: page ' .. tostring(current.page) .. ', channel ' ..
                    tostring(current.chatView.channel) .. ', channels ' .. table.concat(FafChat_Status().channels, ', '))
                Wait(1)
            end
            -- /launcherchattest: the Chat page: the chat started, a line said, a second channel joined.
            if GetCommandLineArg('/launcherchattest', 0) and current:PageView('chat') then
                current:ShowPage('chat')
                Wait(2)
                Step('chat: intro shown, chat ' .. FafChat_Status().state)
                current.chatView:Start()
                for i = 1, 20 do
                    if FafChat_Status().state == 'joined' and table.getn(FafChat_Status().channels) > 0 then
                        break
                    end
                    Wait(1)
                end
                Wait(2)
                local chat = current.chatView
                local status = FafChat_Status()
                Step('chat: ' .. status.state .. ' as ' .. tostring(status.nick) .. ' in ' ..
                    table.concat(status.channels, ', ') .. ', ' .. table.getn(chat.lines[chat.channel or ''] or {}) ..
                    ' lines in ' .. tostring(chat.channel) .. ', ' .. table.getn(chat.userList.items or {}) .. ' people')
                chat.input.edit:SetText('hello from the walk')
                chat:Send(chat.input.edit:GetText())
                Wait(3)
                local lines = chat.lines[chat.channel] or {}
                local last = lines[table.getn(lines)] or {}
                Step('chat: said a line; the last line now: ' .. tostring(last.from) .. ': ' .. tostring(last.text))
                FafChat_Join('#walk')
                Wait(3)
                Step('chat: channels ' .. table.concat(FafChat_Status().channels, ', '))
                Wait(2)
            end
            -- /launcherservertest: FAF's test server, then the main one again; the service starts again on each.
            if GetCommandLineArg('/launcherservertest', 0) then
                current:SetServer('test')
                Wait(4)
                local onTest = FafOnline_Status()
                Step('server test: on ' .. tostring(onTest.server) .. ' (' .. tostring(onTest.serverTitle) .. '), sign-in ' ..
                    tostring(onTest.signIn))
                if current.status and current.status.OpenServers then
                    local menu = current.status:OpenServers()
                    Step('server test: server menu open')
                    Wait(2)
                    menu.Close()
                end
                Wait(1)
                current:SetServer('main')
                Wait(4)
                local onMain = FafOnline_Status()
                Step('server test: back on ' .. tostring(onMain.server) .. ', sign-in ' .. tostring(onMain.signIn))
            end
            -- /launcherprofiletest [login]: that player's profile (else the signed-in one's), each of its tabs.
            local profileArg = GetCommandLineArg('/launcherprofiletest', 1)
            local profileLogin = (profileArg and profileArg[1] and string.sub(profileArg[1], 1, 1) ~= '/' and profileArg[1]) or
                FafOnline_Status().login
            if GetCommandLineArg('/launcherprofiletest', 0) and profileLogin ~= '' then
                current:ShowProfile(profileLogin)
                local profile = import('/scfa/modules/lua/ui/launcher/profile.lua').Current()
                for i = 1, 15 do
                    if profile and profile.boards then
                        break
                    end
                    Wait(1)
                end
                -- The map rows whose picture is still on its way (a loading bar) and those showing one.
                local function MapFrames()
                    local loading, pictures = 0, 0
                    for _, row in (profile.pages.maps and profile.pages.maps.rows or {}) do
                        if not row:IsHidden() then
                            if row.frame.loading then
                                loading = loading + 1
                            end
                            if row.thumbPath or row.frame.shown then
                                pictures = pictures + 1
                            end
                        end
                    end
                    return loading .. ' loading, ' .. pictures .. ' with a picture'
                end
                for _, tab in { 'overview', 'history', 'maps', 'stats', 'names', 'clan' } do
                    if profile then
                        profile:ShowTab(tab)
                        if tab == 'maps' then
                            Wait(1)
                            Step('profile maps while the pictures come: ' .. MapFrames())
                        end
                        for i = 1, 10 do
                            local busy = false
                            for _ in profile.jobs do
                                busy = true
                            end
                            if not busy then
                                break
                            end
                            Wait(1)
                        end
                        -- The chart zoomed to games 101-250 with the mouse on game 180, as a wheel and a hover do.
                        local chart = tab == 'history' and profile.pages.history.chart
                        if chart and table.getn(chart.points) >= 250 then
                            chart:ShowRange(101, 250)
                            chart:ShowOver(180)
                            Step('profile chart: games ' .. chart.first .. '-' .. chart.last .. ', over ' ..
                                tostring(chart.overIndex))
                        end
                        local errors = {}
                        for key, why in profile.errors do
                            table.insert(errors, key .. ': ' .. tostring(why))
                        end
                        Step('profile tab ' .. tab .. ': player ' .. tostring(profile.player and profile.player.id) ..
                            ', ' .. table.getn(profile.boards or {}) .. ' leaderboards, ' ..
                            table.getn(profile.maps or {}) .. ' maps, ' .. table.getn(profile.names or {}) ..
                            ' names, clan ' .. tostring(profile.clan and profile.clan.tag) ..
                            (tab == 'stats' and (', stats: ' .. (profile.events and (table.getsize(profile.events) .. ' events, ' ..
                                profile.pages.stats.boxes[1].value:GetText() .. ', factions ' ..
                                profile.pages.stats.factions[1].value:GetText()) or 'none')) or '') ..
                            (table.getn(errors) > 0 and (', errors ' .. table.concat(errors, '; ')) or ''))
                        if tab == 'maps' then
                            for i = 1, 12 do
                                if not string.find(MapFrames(), '^0 loading') then
                                    Wait(1)
                                end
                            end
                            Step('profile maps once they came: ' .. MapFrames())
                        end
                        Wait(2)
                    end
                end
                if profile then
                    profile:Close()
                end
                Step('profile closed')
            end
            current:OpenHostDialog()
            Wait(2)
            Step(current.hostDialog and 'host dialog open' or 'host dialog did not open')
            if current.hostDialog then
                local panel = current.hostDialog.panel
                local frame = GetFrame(0)
                Step(string.format('host dialog at %d,%d size %dx%d in a %dx%d frame', panel.Left(), panel.Top(),
                    panel.Width(), panel.Height(), frame.Width(), frame.Height()))
                -- Each featured mod: pickable or why not; then FAF Develop picked, when it can be.
                for _, choice in current.hostDialog.modChoices or {} do
                    Step('featured mod ' .. choice.id .. ': ' .. (choice.enabled and 'can be picked' or
                        ('greyed, ' .. tostring(choice.why))))
                    if choice.id == 'fafdevelop' and choice.enabled then
                        choice.onPick(choice)
                    end
                end
                Wait(1)
                Step('featured mod picked')
                local dialog = current.hostDialog
                Step('map list: ' .. table.getn(dialog.mapList.items) .. ' maps shown')
                dialog.FilterMaps(8, 0, 'size')
                local items = dialog.mapList.items
                local first, last = items[1], items[table.getn(items)]
                Step('map list, 8 players by size: ' .. table.getn(items) .. ' maps, first ' ..
                    tostring(first and first.folder) .. ' (' .. tostring(first and first.km) .. ' km), last ' ..
                    tostring(last and last.folder) .. ' (' .. tostring(last and last.km) .. ' km)')
                Wait(1)
                dialog.FilterMaps(0, 0, 'name')
                -- The mouse over a greyed one: its reason in a tip by it.
                for _, choice in current.hostDialog.modChoices or {} do
                    if not choice.enabled and choice.onDisabledHover then
                        choice.onDisabledHover(true)
                        Wait(1)
                        Step('tip for ' .. choice.id)
                        Wait(2)
                        choice.onDisabledHover(false)
                        break
                    end
                end
            end
            Wait(3)
            if current.hostDialog then
                current.hostDialog:Destroy()
                current.hostDialog = false
                current:SetHomeEscape()
            end
        end
        -- The Replays page: this computer's replays, the first one's details, then the vault's first page.
        if current and current:PageView('replays') then
            current:ShowPage('replays')
            Wait(2)
            local replays = current.replaysView
            Step('replays page: ' .. table.getn(replays.localItems or {}) .. ' on this computer')
            -- Every control of the page has its edges (a layout cycle shows as a control whose edges fail).
            for name, control in replays do
                if type(control) == 'table' and control.Left and control.Right and control.Top then
                    local fine = pcall(function() return control.Left() + control.Right() + control.Top() end)
                    if not fine then
                        Step('replays page: the edges of ' .. tostring(name) .. ' fail')
                    end
                end
            end
            -- The first FAF replay (its teams, and its ratings and results from the vault by its game id).
            local first = replays.localList.items[1]
            for _, item in replays.localList.items do
                if string.find(string.lower(item.file), '%.fafreplay$') then
                    first = item
                    break
                end
            end
            if first then
                replays.localList.selectedKey = first.key
                replays.selected = first
                replays:ShowDetails()
                local info = replays:Info(first)
                Step('first replay: ' .. tostring(first.file) .. ', map ' .. tostring(info and info.map) .. ', ' ..
                    math.floor(table.getn(info and info.roster or {}) / 2) .. ' players')
                for i = 1, 20 do
                    if not replays.lookupJob then
                        break
                    end
                    Wait(0.5)
                end
                replays:ShowDetails()
                Step('local replay details: ' .. replays:TeamsText(first) .. ', game time ' ..
                    tostring(replays:GameLength(first.path)))
                Wait(1)
            end
            Wait(2)
            replays:SetTab('vault')
            for i = 1, 30 do
                if not replays.searchJob then
                    break
                end
                Wait(0.5)
            end
            Step('replay vault: ' .. table.getn(replays.vaultItems) .. ' games, page ' .. replays.vaultPage .. ' of ' ..
                replays.vaultPages .. (replays.status ~= '' and (', ' .. replays.status) or ''))
            if replays.vaultItems[1] then
                replays.vaultList.selectedKey = replays.vaultItems[1].key
                replays.selected = replays.vaultItems[1]
                replays:ShowDetails()
                Step('vault game details shown')
            end
            Wait(2)
            -- /launcherreplaywatch: Watch on the vault's first game: it downloads, then the replay starts.
            local watchTest = GetCommandLineArg('/launcherreplaywatch', 0)
            Step('watch test: ' .. tostring(watchTest) .. ' (at the start ' .. tostring(watchAtStart) .. '), first game ' ..
                tostring(replays.vaultItems[1]))
            watchTest = watchTest or watchAtStart
            if watchTest and replays.vaultItems[1] then
                local game = replays.vaultItems[1]
                replays.vaultList.selectedKey = game.key
                replays.selected = game
                replays:Watch()
                Step('watch pressed on ' .. game.title .. ': ' .. replays.status)
                for i = 1, 40 do
                    if not replays.downloadJob then
                        break
                    end
                    Wait(0.5)
                end
                Step('after the download: ' .. replays.status)
                return -- the replay runs; the run's time limit ends it
            end
            current:ShowPage('online')
        end
        -- The Mods page: installed mods, the vault's first page; with /launchermodinstall, the vault's first mod
        -- installed, turned on and off, and removed again.
        if current and current:PageView('mods') then
            current:ShowPage('mods')
            Wait(2)
            local mods = current.modsView
            local function Count()
                local n = 0
                for _ in mods:Installed() do
                    n = n + 1
                end
                return n
            end
            Step('mods page: ' .. Count() .. ' installed')
            mods:SetTab('vault')
            for i = 1, 30 do
                if not mods.searchJob then
                    break
                end
                Wait(0.5)
            end
            Step('mod vault: ' .. table.getn(mods.vaultItems) .. ' mods, page ' .. mods.vaultPage .. ' of ' ..
                mods.vaultPages .. (mods.status ~= '' and (', ' .. mods.status) or ''))
            local first = mods.vaultItems[1]
            if installTest and first then
                mods.vaultList.selectedKey = first.key
                mods.selected = first
                mods:Act()
                for i = 1, 40 do
                    if not mods.installJob then
                        break
                    end
                    Wait(0.5)
                end
                Wait(1)
                Step('after the install: ' .. mods.status .. ', installed ' .. Count() .. ', ' .. first.uid ..
                    (mods:Installed()[first.uid] and ' is in the game\'s mod list' or ' is NOT in the game\'s mod list'))
                mods:Act()
                Step('turned on: ' .. tostring(mods:IsOn(first.uid)))
                Wait(2)
                mods:Act()
                Step('turned off: ' .. tostring(not mods:IsOn(first.uid)))
                mods:SetTab('local')
                mods.selected = mods:Installed()[first.uid]
                mods:Remove()
                Wait(1)
                Step('after removing: ' .. mods.status .. ', installed ' .. Count() .. ', ' ..
                    (mods:Installed()[first.uid] and 'still listed' or 'gone from the list'))
            end
            Wait(2)
            current:ShowPage('online')
        end
        -- The Options page: each tab's rows; a slider changed, applied and set back.
        if current and current:PageView('options') then
            current:ShowPage('options')
            Wait(2)
            local options = current.optionsView
            local counts = {}
            for _, key in options.sections do
                options.tab = key
                options:Refresh()
                table.insert(counts, key .. ' ' .. table.getn(options.entries))
            end
            Step('options page: ' .. table.concat(counts, ', '))
            -- The options with no help text of FAF's (for the launcher's own texts).
            local tooltips = import('/lua/ui/help/tooltips.lua').Tooltips
            local missing = {}
            for _, key in options.sections do
                for _, item in options.data[key].items do
                    local info = tooltips['options_' .. tostring(item.key)]
                    if item.type ~= 'header' and not (info and info.description and info.description ~= '') and
                        not item.tip then
                        table.insert(missing, key .. '/' .. tostring(item.key))
                    end
                end
            end
            Step('options without help: ' .. table.getn(missing) .. ' ' .. table.concat(missing, ' '))
            -- The launcher's own help texts in the game's language (optionhelp.lua): which have none in it.
            local own = import('/scfa/modules/lua/ui/launcher/optionhelp.lua')
            local untranslated = {}
            for _, key in own.Keys() do
                if own.Language() ~= 'us' and not own.Translated(key) then
                    table.insert(untranslated, key)
                end
            end
            Step('option help in ' .. own.Language() .. ': ' .. table.getn(own.Keys()) .. ' texts, ' ..
                table.getn(untranslated) .. ' untranslated ' .. table.concat(untranslated, ' '))
            -- Every option's help as the page shows it: still English (the same as FAF's English text) in this language?
            if own.Language() ~= 'us' then
                local english = {}
                for _, key in options.sections do
                    for _, item in options.data[key].items do
                        if item.type ~= 'header' and not own.Translated(item.key) then
                            local info = tooltips['options_' .. tostring(item.key)]
                            local source = (info and info.description) or item.tip
                            if source then
                                local plain = string.gsub(source, '^<LOC [^>]*>', '')
                                if LOC(source) == plain then
                                    table.insert(english, tostring(item.key))
                                end
                            end
                        end
                    end
                end
                Step('options still in English in ' .. own.Language() .. ': ' .. table.getn(english) .. ' ' ..
                    table.concat(english, ' '))
            end
            options.tab = 'video'
            options:Refresh()
            Step('options video tab shown')
            Wait(4)
            -- Its end, where the engine's own options are.
            options.top = math.max(1, table.getn(options.entries) - 5)
            options:Refresh()
            Step('options video tab end shown')
            Wait(4)
            options.tab = 'gameplay'
            options:Refresh()
            Wait(1)
            Step('options gameplay tab shown')
            Wait(1)
            options.tab = 'sound'
            options:Refresh()
            local slider = nil
            for _, entry in options.entries do
                if entry.item and entry.item.type == 'slider' and not slider then
                    slider = entry.item
                end
            end
            if slider then
                local before = options.current[slider.key]
                local custom = slider.custom
                local after = before == custom.min and custom.max or custom.min
                options:Set(slider, after)
                Step('options: ' .. slider.key .. ' ' .. tostring(before) .. ' -> ' .. tostring(after) .. ', ' ..
                    options:Changed() .. ' change pending')
                Wait(2)
                options:Apply()
                local saved = import('/lua/options/optionsLogic.lua').GetCurrent()[slider.key]
                Step('options applied: ' .. slider.key .. ' saved as ' .. tostring(saved))
                options:Set(slider, before)
                options:Apply()
                Step('options set back: ' .. slider.key .. ' ' ..
                    tostring(import('/lua/options/optionsLogic.lua').GetCurrent()[slider.key]))
            end
            options.tab = 'profile'
            options:Refresh()
            Step('options profile tab: ' .. table.getn(options.entries) .. ' rows')
            Wait(2)
            -- Key bindings: FAF's presets, a key pressed for an action, the player's own preset saved, used and
            -- deleted; the profile's bindings as they were at the end.
            local keys = options.keysView
            if keys then
                local KeyMapper = import('/lua/keymap/keymapper.lua')
                local Prefs = import('/lua/user/prefs.lua')
                local before = { name = Prefs.GetFromCurrentProfile('UserKeyMapName'),
                    map = Prefs.GetFromCurrentProfile('UserKeyMap'), debug = Prefs.GetFromCurrentProfile('UserDebugKeyMap') }
                options.tab = 'keys'
                options:Refresh()
                Wait(1)
                local bound = 0
                for _, row in keys.rows do
                    if row.binding then
                        bound = bound + 1
                    end
                end
                Step('keys tab: ' .. table.getn(keys.rows) .. ' actions, ' .. bound .. ' with a key')
                Wait(2)
                keys:UsePreset('hotbuildKeyMap.lua', 'Hotbuild')
                local hotbuild = 0
                for _, row in keys.rows do
                    if row.binding then
                        hotbuild = hotbuild + 1
                    end
                end
                Step('keys: hotbuild preset, ' .. hotbuild .. ' with a key, preset ' .. tostring(KeyMapper.GetDefaultKeyMapName()))
                -- An action outside the orders (their Shift twins follow them), pressed as Ctrl+F9.
                local entry = nil
                for _, row in keys.rows do
                    if row.category ~= 'orders' and not entry then
                        entry = row
                    end
                end
                local f9 = nil
                for code, name in KeyMapper.GetKeyCodeLookup() do
                    if name == 'F9' then
                        f9 = code
                    end
                end
                if entry and f9 then
                    keys.selected = entry
                    keys:AskKey(entry)
                    keys.TakeKey(f9, { Ctrl = true })
                    Step('keys: waiting for a key for ' .. entry.action)
                    Wait(2)
                    keys.keyDialog.Close()
                    keys:Assign(entry, 'Ctrl-F9')
                    Step('keys: ' .. entry.action .. ' on ' .. tostring(KeyMapper.GetCurrentKeyBinding(entry.action)))
                    keys:SavePreset('walk test')
                    keys:UsePreset('defaultKeyMap.lua', 'GPG default')
                    local afterDefault = KeyMapper.GetCurrentKeyBinding(entry.action)
                    keys:LoadPreset('walk test')
                    Step('keys: own preset saved, GPG default gave ' .. tostring(afterDefault) .. ', the preset again gave ' ..
                        tostring(KeyMapper.GetCurrentKeyBinding(entry.action)) .. ', base ' ..
                        tostring(KeyMapper.GetDefaultKeyMapName()))
                    Wait(2)
                    keys:DeletePreset('walk test')
                    Step('keys: own presets left: ' .. table.getsize(Prefs.GetFromCurrentProfile('scfa_key_presets') or {}))
                end
                Prefs.SetToCurrentProfile('UserKeyMapName', before.name)
                Prefs.SetToCurrentProfile('UserKeyMap', before.map)
                Prefs.SetToCurrentProfile('UserDebugKeyMap', before.debug)
            end
            current:ShowPage('online')
        end
        -- The LAN page: listening for games. /launcherlantest host|join: one client hosts a LAN game, the other finds
        -- it in its list and joins it.
        if current and current:PageView('lan') then
            current:ShowPage('lan')
            Wait(3)
            local lan = current.lanView
            Step('lan page: listening ' .. tostring(lan.discovery and true or false) .. ', ' ..
                table.getn(lan:Shown()) .. ' games')
            local lanTest = GetCommandLineArg('/launcherlantest', 1)
            -- hostport: on the fixed port 16010, for joinaddr, which types the address into Connect by address.
            if lanTest and (lanTest[1] == 'host' or lanTest[1] == 'hostport') then
                lan.name.edit:SetText('lanhost')
                local dialog = lan:OpenHost()
                dialog.gameName.edit:SetText('LAN test game')
                dialog.gameName:Refresh()
                if lanTest[1] == 'hostport' and dialog.anyPort then
                    dialog.anyPort:SetOn(false)
                    dialog.port.edit:SetText('16010')
                    dialog.port:Refresh()
                end
                Step('lan: host dialog open')
                Wait(2)
                lan:Host(dialog)
                Wait(3)
                Step('lan: hosting, screen ' .. tostring(current.screenName))
                for i = 1, 60 do
                    local counted, players = pcall(import('/lua/ui/lobby/lobby.lua').GetPlayerCount)
                    players = counted and players or 0
                    if players >= 2 then
                        Step('lan: host sees ' .. players .. ' players in the lobby')
                        break
                    end
                    Wait(1)
                end
                Wait(6)
                import('/lua/ui/lobby/lobby.lua').ReturnToMenu(false)
                Wait(3)
                Step('lan: host left the lobby, page ' .. tostring(current.page) .. ', screen ' ..
                    tostring(current.screenName))
            elseif lanTest and (lanTest[1] == 'join' or lanTest[1] == 'joinaddr') then
                lan.name.edit:SetText('lanjoin')
                local game = nil
                for i = 1, 60 do
                    game = lan:Shown()[1]
                    if game then
                        break
                    end
                    Wait(1)
                end
                Step('lan: found ' .. (game and (tostring(game.GameName) .. ' at ' .. tostring(game.Address)) or 'nothing'))
                if game and lanTest[1] == 'joinaddr' then
                    -- Connect by address, typed as a player does: the host's address and its port.
                    local address = lanTest[2] or string.gsub(tostring(game.Address), ':%d+$', '') -- the host's
                    local dialog = lan:OpenConnect()
                    dialog.address.edit:SetText(address)
                    dialog.address:Refresh()
                    dialog.port.edit:SetText('16010')
                    dialog.port:Refresh()
                    Step('lan: connect by address ' .. address .. ' port 16010')
                    Wait(3)
                    lan:Connect(dialog)
                elseif game then
                    Wait(2)
                    lan:Join(game, false)
                end
                if game then
                    for i = 1, 30 do
                        local counted, players = pcall(import('/lua/ui/lobby/lobby.lua').GetPlayerCount)
                        players = counted and players or 0
                        if players >= 2 then
                            Step('lan: joined, ' .. players .. ' players in the lobby')
                            break
                        end
                        Wait(1)
                    end
                    -- The host leaves a few seconds later; our lobby says so.
                    local lobbyView = nil
                    for i = 1, 40 do
                        lobbyView = import('/scfa/modules/lua/ui/room/roomview.lua').Current()
                        if lobbyView and lobbyView.closedText then
                            break
                        end
                        Wait(1)
                    end
                    Step('lan: after the host left, screen ' .. tostring(current.screenName) .. ', our lobby says: ' ..
                        tostring(lobbyView and lobbyView.closedText))
                    Wait(2)
                    if lobbyView and lobbyView.closedLeave then
                        lobbyView.closedLeave()
                    end
                    Wait(3)
                    Step('lan: after its button, page ' .. tostring(current.page) .. ', screen ' ..
                        tostring(current.screenName))
                end
            end
            current:ShowPage('online')
        end
        for _, screen in { 'Skirmish' } do
            local launcher = current
            if not launcher then
                Step('the launcher is gone before ' .. screen)
                return
            end
            local open = ({ Skirmish = launcher.Skirmish, ['Multiplayer LAN'] = launcher.Lan,
                Replays = launcher.Replays, Mods = launcher.Mods, Options = launcher.Options })[screen]
            open(launcher)
            Wait(4)
            if screen == 'Skirmish' then
                -- scfa-re's lobby screen: what its clicks call, each checked against FAF's lobby state.
                local made, steps = pcall(import('/scfa/modules/lua/ui/room/roomview.lua').TestSteps, Step)
                for _, testStep in (made and steps or {}) do
                    local done, why = pcall(testStep)
                    if not done then
                        Step('lobby: step failed: ' .. tostring(why))
                    end
                    Wait(1.5)
                end
                Step('lobby: end state on screen')
                Wait(8)
            end
            Step(screen .. (launcher.screenName == screen and ' open' or ' did not open'))
            if screen == 'Skirmish' then
                -- FAF's own way out of the skirmish lobby (lobby.lua ReturnToMenu, as its Exit button).
                import('/lua/ui/lobby/lobby.lua').ReturnToMenu(false)
            elseif screen == 'Multiplayer LAN' then
                -- Its Back button, which gameselect.lua also binds to Escape.
                import('/lua/ui/uimain.lua').EscapeHandler()
            else
                launcher:CloseScreen()
            end
            Wait(3)
            Step(screen .. (launcher.screen and ' still open' or ' closed, back on the launcher') .. ', open dropdowns ' ..
                Widgets.OpenDropdowns())
            launcher:CloseScreen()
        end
        -- The Changelog page: FAF's patch notes, the newest first.
        if current and current:PageView('changelog') then
            current:ShowPage('changelog')
            Wait(2)
            local changelog = current.changelogView
            Step('changelog: ' .. table.getn(changelog.items) .. ' versions, showing ' ..
                tostring(changelog.shown and changelog.shown.key) .. ', ' .. table.getn(changelog.document.lines) ..
                ' lines')
            -- The notes' scrollbar: a press on its track three quarters down moves the text there (the drag that
            -- follows ends with the button, which is up).
            local document = changelog.document
            local mark = document.mark
            local first, shown, total = document:Scrolled()
            if mark and mark.hit and total > shown then
                local track = mark.track
                local y = track.Top() + math.floor(track.Height() * 0.75)
                local before, thumbBefore = document.top, mark.thumb.Top()
                -- The press without the engine's drag (it follows the real pointer at once), then the drag's moves.
                mark.hit:HandleEvent({ Type = 'ButtonPress', MouseX = track.Left(), MouseY = y,
                    Modifiers = { Left = true }, KeyCode = 1, NoDrag = true })
                local after, thumbAfter = document.top, mark.thumb.Top()
                mark:DragTo(track.Top() + math.floor(track.Height() * 0.25))
                local dragged = document.top
                mark:DragTo(track.Bottom() + 100)
                Step(string.format('changelog scrollbar: a press at 75%% of the track moved the text from line %d to %d ' ..
                    'of %d (shown %d), the thumb from %d to %d (track %d-%d); dragged to 25%%: line %d, past the end: ' ..
                    'line %d (track height %d, thumb %d, grip %d)', before, after, total, shown, thumbBefore, thumbAfter,
                    track.Top(), track.Bottom(), dragged, document.top, track.Height(), mark.size or -1,
                    mark.offset or -1))
                document:ResetScroll()
                document:Paint()
            else
                Step('changelog scrollbar: nothing to scroll (' .. total .. ' lines, ' .. shown .. ' shown)')
            end
            -- The newest version whose notes name units: their icons under the notes.
            for _, item in changelog.items do
                changelog:Show(item)
                local icons, ids = 0, {}
                for _, line in changelog.document.lines do
                    for _, unit in (line.units or {}) do
                        icons = icons + 1
                        if table.getn(ids) < 8 then
                            table.insert(ids, unit.id .. ' ' .. unit.name)
                        end
                    end
                end
                if icons > 0 then
                    -- No line only repeats the name of the one icon right under it.
                    local doubled = 0
                    for index, line in changelog.document.lines do
                        local next = changelog.document.lines[index + 1]
                        if next and next.units and table.getn(next.units) == 1 and line.text and
                            string.lower(string.gsub(line.text, '[%s:]+$', '')) == string.lower(next.units[1].name) then
                            doubled = doubled + 1
                        end
                    end
                    Step('changelog: name lines doubled by their icon: ' .. doubled)
                    -- Scrolled to the line with the most icons, a few lines above it.
                    local best, most = 1, 0
                    for index, line in changelog.document.lines do
                        if table.getn(line.units or {}) > most then
                            best, most = index, table.getn(line.units)
                        end
                    end
                    changelog.document.top = math.max(1, best - 4)
                    changelog.document:Paint()
                    Step('changelog: version ' .. item.key .. ' shows ' .. icons .. ' unit icons: ' .. table.concat(ids, ', '))
                    break
                end
            end
            Wait(3)
            -- The newest version with a unit card with two stats or more, scrolled to it.
            for _, item in changelog.items do
                changelog:Show(item)
                local found, cards, stats = nil, 0, 0
                for index, line in changelog.document.lines do
                    if line.head then
                        cards = cards + 1
                        if not found and table.getn(line.head.stats or {}) >= 2 then
                            found = index
                        end
                    elseif line.stat then
                        stats = stats + 1
                    end
                end
                if found then
                    local head = changelog.document.lines[found].head
                    local parts = {}
                    for _, stat in head.stats do
                        table.insert(parts, stat.label .. ' ' .. stat.old .. ' > ' .. stat.new)
                    end
                    changelog.document.top = math.max(1, found - 1)
                    changelog.document:Paint()
                    Step('changelog: version ' .. item.key .. ' has ' .. cards .. ' unit cards, ' .. stats ..
                        ' stat rows; card ' .. head.name .. ' (' .. head.kind .. '): ' .. table.concat(parts, ', '))
                    break
                end
            end
            Wait(3)
            current:ShowPage('online')
        end
        Wait(1)
        Step('done')
        ExitApplication()
    end)
end
