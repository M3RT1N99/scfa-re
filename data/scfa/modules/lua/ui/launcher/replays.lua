-- The launcher's Replays page: replays on this computer (the game's own, FAF's client's, the launcher's downloads)
-- and FAF's replay vault, in the launcher's look. A list, a search, the selected replay's details with its players by
-- team, and Watch (a vault replay downloads first). The engine reads the files and talks to FAF
-- (moho/app/LauncherLibrary.cpp: FafLibrary_*); searches and downloads run on its threads and are asked after on each
-- refresh.

local LayoutHelpers = import('/lua/maui/layouthelpers.lua')
local Group = import('/lua/maui/group.lua').Group
local Theme = import('/scfa/modules/lua/ui/launcher/theme.lua')
local Widgets = import('/scfa/modules/lua/ui/launcher/widgets.lua')
local Prefs = import('/lua/user/prefs.lua')
local C = Theme.Colors
local Scale = Theme.Scale

local kPageSize = 30

-- The vault's pickers (FAF's Java and Rust clients' filters): key, button title, width, choices {key, label}; the
-- first choice is the default. The mods' list is FAF's own once it arrives (view:LoadFeaturedMods).
local kDefaultDays = 365 -- as FAF's Java client: a search without a period reads every game there is, slowly
local kPeriods = {
    { kDefaultDays, 'Last year' }, { 7, 'Last week' }, { 30, 'Last month' }, { 91, 'Last 3 months' },
    { 182, 'Last 6 months' }, { 0, 'Any time' } }
local kPickerRowBreak = 5 -- the first five pickers on one row, the rest with Ranked maps and Clear on the next
local kPickers = {
    { key = 'mod', title = 'Mod', width = 170, choices = {
        { '', 'Any' }, { 'faf', 'FAF' }, { 'ladder1v1', 'Ladder 1v1' }, { 'coop', 'Co-op' },
        { 'nomads', 'Nomads' }, { 'fafbeta', 'FAF Beta' }, { 'fafdevelop', 'FAF Develop' } } },
    { key = 'leaderboard', title = 'Leaderboard', width = 230, choices = {
        { '', 'Any' }, { 'global', 'Global' }, { 'ladder_1v1', '1v1' }, { 'tmm_2v2', '2v2' },
        { 'tmm_4v4_share_until_death', '4v4' }, { 'tmm_4v4_full_share', '4v4 full share' } } },
    { key = 'faction', title = 'Faction', width = 150, choices = {
        { '', 'Any' }, { 'UEF', 'UEF' }, { 'AEON', 'Aeon' }, { 'CYBRAN', 'Cybran' }, { 'SERAPHIM', 'Seraphim' },
        { 'NOMAD', 'Nomads' } } },
    { key = 'victory', title = 'Victory', width = 190, choices = {
        { '', 'Any' }, { 'DEMORALIZATION', 'Assassination' }, { 'DOMINATION', 'Supremacy' },
        { 'ERADICATION', 'Annihilation' }, { 'SANDBOX', 'Sandbox' } } },
    { key = 'slots', title = 'Map', width = 170, choices = {
        { '', 'Any size' }, { '2-2', '2 players' }, { '3-4', '3 to 4' }, { '5-8', '5 to 8' }, { '9-12', '9 to 12' },
        { '13-', '13 or more' } } },
    { key = 'review', title = 'Reviews', width = 160, choices = {
        { 0, 'Any' }, { 2, '2+ stars' }, { 3, '3+ stars' }, { 4, '4+ stars' }, { 4.5, '4.5+ stars' } } },
    { key = 'days', title = 'Period', width = 190, choices = kPeriods },
    { key = 'sort', title = 'Order', width = 200, choices = {
        { '-startTime', 'Newest' }, { 'startTime', 'Oldest' }, { '-replayTicks', 'Longest' },
        { 'replayTicks', 'Shortest' }, { '-reviewsSummary.averageScore', 'Best reviewed' }, { 'name', 'Title' } } },
}

local function Available()
    return rawget(_G, 'FafLibrary_LocalReplays') ~= nil
end

local function LocalTime(when)
    if not when or when == 0 or when == '' or not rawget(_G, 'FafLibrary_LocalTime') then
        return ''
    end
    return FafLibrary_LocalTime(when)
end

local function Length(seconds)
    seconds = math.floor(seconds or 0)
    if seconds <= 0 then
        return ''
    end
    local hours = math.floor(seconds / 3600)
    local minutes = math.floor(math.mod(seconds, 3600) / 60)
    if hours > 0 then
        return string.format('%d:%02d:%02d', hours, minutes, math.mod(seconds, 60))
    end
    return string.format('%d:%02d', minutes, math.mod(seconds, 60))
end

local function Contains(text, filter)
    return text and string.find(string.lower(text), filter, 1, true) ~= nil
end

local kSourceNames = { game = 'This game', faf = 'FAF client', downloads = 'Downloaded' }

--- Players grouped by team, in team order: {team, won, avg, players = {name, rating, rated, change, changed, won}}.
--- Team 1 (or none) is "no team": everyone for themselves.
local function Teams(players)
    local byTeam, order = {}, {}
    for _, player in players or {} do
        local key = player.team or 0
        if not byTeam[key] then
            byTeam[key] = { team = key, won = false, players = {}, total = 0, rated = 0 }
            table.insert(order, key)
        end
        local team = byTeam[key]
        local won = player.result == 'VICTORY'
        team.won = team.won or won
        table.insert(team.players, { name = player.name or '', rating = player.rating or 0, rated = player.rated,
            change = (player.ratingAfter or 0) - (player.rating or 0), changed = player.changed, won = won })
        if player.rated then
            team.total = team.total + player.rating
            team.rated = team.rated + 1
        end
    end
    table.sort(order)
    local teams = {}
    for _, key in order do
        local team = byTeam[key]
        team.avg = team.rated > 0 and math.floor(team.total / team.rated + 0.5) or nil
        table.insert(teams, team)
    end
    return teams
end

--- A head's teams ({["2"] = {logins}}) as players for Teams.
local function HeadPlayers(info)
    local players = {}
    for _, player in info and info.players or {} do
        table.insert(players, { name = player.name, team = player.team })
    end
    return players
end

--- One line for a list: "a, b (won) vs c, d".
local function TeamsText(teams)
    local parts = {}
    for _, team in teams do
        local names = {}
        for _, player in team.players do
            table.insert(names, player.name)
        end
        table.insert(parts, table.concat(names, ', ') .. (team.won and ' (won)' or ''))
    end
    return table.concat(parts, '  vs  ')
end

local function AverageRating(players)
    local total, count = 0, 0
    for _, player in players or {} do
        if player.rated then
            total = total + player.rating
            count = count + 1
        end
    end
    return count > 0 and math.floor(total / count + 0.5) or nil
end

--- The page. Returns its view; view:Refresh() runs while the page shows.
function Build(launcher, page)
    local view = { tab = 'local', infos = {}, vaultItems = {}, vaultPage = 1, vaultPages = 0, vaultTotal = 0,
        status = '', statusColor = C.subtle }
    launcher.replaysView = view

    view.tabs = Widgets.Tabs(page, { { 'local', 'On this computer' }, { 'vault', 'FAF vault' } }, function(key)
        view:SetTab(key)
    end)
    local top = Widgets.Heading(page, 'Replays', view.tabs)
    local low = Theme.Low()

    -- The toolbar: the search (local: title, map, player or file; vault: the map), the vault's player field (a whole
    -- name, or part of one with Exact name off), rated games only and the filters, then Search (vault) or Rescan
    -- (local). In a low window, where it stands over the list alone, the two checkboxes are among the filters.
    view.search = Theme.TextField(page, 300, 'Search title, map or player', 'search', 60)
    LayoutHelpers.AtLeftIn(view.search, page, 0)
    view.search.Top:Set(top)
    view.search:OnChange(function()
        if view.tab == 'local' then
            view.localList.top = 1
            view:Refresh()
        end
    end)
    view.player = Theme.TextField(page, low and 130 or 220, 'Player', 'user', 40)
    view.player.Left:Set(function() return view.search.Right() + Scale(low and 8 or 12) end)
    view.player.Top:Set(view.search.Top)
    -- The vault's other filters, under the toolbar while Filters is open: FAF's Java client's and the Rust client's
    -- (each one a clause FAF's API answers). Text fields search on Enter; a pick searches at once. In a low window
    -- they take the place of the list and the details.
    view.filterArea = Group(page)
    view.filterArea.Left:Set(page.Left)
    view.filterArea.Right:Set(page.Right)
    view.filterArea.Top:Set(function() return view.search.Bottom() + Scale(10) end)
    if low then
        view.filterArea.Height:Set(function() return page.Bottom() - view.filterArea.Top() end)
    else
        view.filterArea.Height:Set(Scale(122)) -- three rows: the fields, then the pickers in two
    end
    view.filterArea.Width:Set(function() return view.filterArea.Right() - view.filterArea.Left() end)
    view.exact = Theme.Checkbox(low and view.filterArea or page, 'Exact name', function()
        view:FiltersChanged()
    end)
    view.rated = Theme.Checkbox(low and view.filterArea or page, 'Rated only', function()
        view:FiltersChanged()
    end)
    if not low then
        view.exact.Left:Set(function() return view.player.Right() + Scale(14) end)
        view.exact.Top:Set(view.search.Top)
        view.rated.Left:Set(function() return view.exact.Right() + Scale(18) end)
        view.rated.Top:Set(view.search.Top)
    end
    view.filterButton = Theme.Button(page, 'Filters', function()
        view.showFilters = not view.showFilters
        view:Refresh()
    end, 'ghost', { icon = 'chevronDown', width = low and 100 or 130, caps = false })
    local beforeFilters = low and view.player or view.rated
    view.filterButton.Left:Set(function() return beforeFilters.Right() + Scale(low and 8 or 18) end)
    view.filterButton.Top:Set(view.search.Top)
    local function Search()
        if low and view.showFilters then
            view.showFilters = false -- they make room for what is found
            view:Refresh()
        end
        view:SearchVault(1)
    end
    view.searchButton = Theme.Button(page, low and '' or 'Search', Search, 'secondary',
        { icon = 'search', width = low and 34 or 120 })
    view.searchButton.Left:Set(function() return view.filterButton.Right() + Scale(low and 8 or 12) end)
    view.searchButton.Top:Set(view.search.Top)
    view.rescan = Theme.Button(page, 'Rescan', function()
        view:ScanLocal()
        view:Refresh()
    end, 'ghost', { icon = 'refresh', width = 120 })
    view.rescan.Left:Set(function() return view.search.Right() + Scale(12) end)
    view.rescan.Top:Set(view.search.Top)

    view.fields = {}
    local fieldRow = {
        { 'title', 'Game title', 180 }, { 'host', 'Host', 140 }, { 'mapAuthor', 'Map author', 140 },
        { 'id', 'Game id', 110 }, { 'minRating', 'Rating from', 106 }, { 'maxRating', 'to', 70 },
        { 'minMinutes', 'Minutes from', 116 }, { 'maxMinutes', 'to', 70 },
    }
    local previous = nil
    local flow = {} -- a low window's: all of them, in as many rows as they need
    for _, entry in fieldRow do
        local field = Theme.TextField(view.filterArea, entry[3], entry[2], nil, entry[1] == 'id' and 12 or 40)
        local after = previous
        if after then
            field.Left:Set(function() return after.Right() + Scale(10) end)
        else
            field.Left:Set(view.filterArea.Left)
        end
        field.Top:Set(view.filterArea.Top)
        view.fields[entry[1]] = field
        previous = field
        table.insert(flow, field)
    end
    view.rankedMap = Theme.Checkbox(view.filterArea, 'Ranked maps', function()
        view:FiltersChanged()
    end)
    for _, box in { view.exact, view.rated, view.rankedMap } do
        table.insert(flow, box)
    end
    -- Ranked maps and Clear end the pickers' second row (placed after the pickers below).
    view.clearFilters = Theme.Button(view.filterArea, 'Clear', function()
        view:ClearFilters()
        view:FiltersChanged()
    end, 'ghost', { icon = 'close', width = 100, caps = false })
    local enterFields = { view.search, view.player }
    for _, entry in fieldRow do
        table.insert(enterFields, view.fields[entry[1]])
    end
    view.fieldRow = fieldRow
    for _, field in enterFields do
        local this = field
        this.edit.OnEnterPressed = function()
            if view.tab == 'vault' then
                view:SearchVault(1)
            end
            return true
        end
    end
    -- The pickers: each a button that opens its list; the button says what is picked. Two rows (kPickerRowBreak).
    view.pickers = {}
    previous = nil
    for index, entry in kPickers do
        local picker = entry
        local button
        button = Theme.Button(view.filterArea, picker.title, function()
            local items = {}
            for _, choice in view:Choices(picker) do
                table.insert(items, { choice[2], key = choice[1],
                    color = choice[1] == view.filters[picker.key] and C.accent or C.text })
            end
            Widgets.Dropdown(button, items, function(item)
                view.filters[picker.key] = item.key
                view:FiltersChanged()
            end, { width = math.max(picker.width, 170), maxRows = 14 })
        end, 'secondary', { width = picker.width, icon = 'chevronDown', size = 12, caps = false })
        local after = previous
        local row = index > kPickerRowBreak and 88 or 44
        if after and index ~= kPickerRowBreak + 1 then
            button.Left:Set(function() return after.Right() + Scale(10) end)
        else
            button.Left:Set(view.filterArea.Left)
        end
        button.Top:Set(function() return view.filterArea.Top() + Scale(row) end)
        view.pickers[picker.key] = button
        previous = button
        table.insert(flow, button)
    end
    if low then
        Widgets.Flow(view.filterArea, flow, 10, 42)
        view.clearFilters.Left:Set(view.filterArea.Left)
        view.clearFilters.Bottom:Set(view.filterArea.Bottom)
        view.showFound = Theme.Button(view.filterArea, 'Show the games', Search, 'primary', { icon = 'search', width = 190 })
        view.showFound.Right:Set(view.filterArea.Right)
        view.showFound.Bottom:Set(view.filterArea.Bottom)
    else
        local lastPicker = previous
        view.rankedMap.Left:Set(function() return lastPicker.Right() + Scale(18) end)
        view.rankedMap.Top:Set(lastPicker.Top)
        view.clearFilters.Left:Set(function() return view.rankedMap.Right() + Scale(18) end)
        view.clearFilters.Top:Set(lastPicker.Top)
    end

    -- The list on the left, the details on the right.
    local listArea, details = Widgets.ListAndDetails(page, top, view.search, low and 360 or 400,
        { under = 16, between = 20, foot = low and 36 or 34 })
    view.details = details
    -- Under the toolbar, or under the filters while they show (set again when that changes).
    function view:PlaceList()
        local under = (self.tab == 'vault' and self.showFilters) and self.filterArea or self.search
        if not low and self.listUnder ~= under then
            self.listUnder = under
            details.Top:Set(function() return under.Bottom() + Scale(16) end)
            listArea.Top:Set(details.Top)
        end
    end
    --- What the search looks for, said in it; a low window has room for little beside the vault's player field.
    function view:PlaceSearch()
        if low then
            local vault = self.tab == 'vault'
            self.search:SetHint(vault and 'Map' or 'Title, map or player')
            LayoutHelpers.SetWidth(self.search, vault and 150 or 230)
        end
    end
    view:PlaceSearch()

    local function Pick(item, double)
        view.selected = item
        view:ShowDetails()
        if double then
            view:Watch()
        end
    end
    -- In a low window the lists are narrower: the rest is in the details.
    local localColumns = {
        { 'Title', low and 0.40 or 0.24, function(item) return view:Title(item) end,
            sort = function(item) return view:Known(item) and view:Title(item) or item.file end },
        { 'Map', low and 0.32 or 0.19, function(item) return view:MapText(item) end, C.muted,
            sort = function(item) return view:Known(item) and view:MapText(item) or '' end },
        { 'Teams', 0.36, function(item) return view:TeamsText(item) end, C.muted, sort = false },
        { 'Date', low and 0.28 or 0.21, function(item) return item.when end, C.subtle },
    }
    local vaultColumns = {
        { 'Title', low and 0.34 or 0.17, function(item) return item.title end },
        { 'Rating', low and 0.18 or 0.09, function(item)
            -- FAF's verdict on the game: rated (VALID) or why not, as the kit's badge.
            if not item.validity or item.validity == '' then
                return nil
            end
            return item.validity == 'VALID' and { 'Rated', C.good } or { 'Unrated', C.bad }
        end, kind = 'badge' },
        { 'Map', low and 0.26 or 0.13, function(item) return item.mapName end, C.muted },
        { 'Teams', 0.29, function(item) return TeamsText(Teams(item.players)) end, C.muted },
        { 'Avg', 0.08, function(item) return tostring(AverageRating(item.players) or '') end, C.gold },
        { 'Length', 0.09, function(item) return Length(item.seconds) end, C.muted },
        -- The day only: the details show the time.
        { 'Date', low and 0.22 or 0.15, function(item) return string.sub(item.when or '', 1, 10) end, C.subtle },
    }
    if low then
        table.remove(localColumns, 3)
        for _ = 1, 3 do
            table.remove(vaultColumns, 4)
        end
    end
    view.localList = Widgets.VirtualList(listArea, localColumns, Pick, { sort = 'replays' })
    LayoutHelpers.FillParent(view.localList, listArea)
    view.vaultList = Widgets.VirtualList(listArea, vaultColumns, Pick,
        { sort = false }) -- read page by page: a page sorted by itself would read as the whole vault
    LayoutHelpers.FillParent(view.vaultList, listArea)
    view.empty = Theme.Text(listArea, '', 14, C.subtle)
    LayoutHelpers.AtCenterIn(view.empty, listArea)
    view.loader = Theme.Loader(listArea)
    LayoutHelpers.AtHorizontalCenterIn(view.loader, listArea)
    view.loader.Bottom:Set(function() return view.empty.Top() - Scale(14) end)

    -- Under the list: what is going on, and the vault's pages.
    view.footer = Theme.Cell(page, 12, C.subtle)
    view.footer.Left:Set(page.Left)
    view.footer.Right:Set(function() return listArea.Right() - Scale(low and 172 or 240) end)
    view.footer.Bottom:Set(function() return page.Bottom() - Scale(6) end)
    view.next = Theme.Button(page, '', function()
        view:SearchVault(view.vaultPage + 1)
    end, 'ghost', { icon = 'chevronRight', width = 34, height = low and 32 or 26 })
    view.next.Right:Set(listArea.Right)
    view.next.Bottom:Set(page.Bottom)
    view.pageText = Theme.Text(page, '', 12, C.muted)
    view.pageText.Right:Set(function() return view.next.Left() - Scale(8) end)
    LayoutHelpers.AtVerticalCenterIn(view.pageText, view.next)
    view.previous = Theme.Button(page, '', function()
        view:SearchVault(view.vaultPage - 1)
    end, 'ghost', { icon = 'arrowLeft', width = 34, height = low and 32 or 26 })
    view.previous.Right:Set(function() return view.pageText.Left() - Scale(8) end)
    view.previous.Bottom:Set(page.Bottom)

    -- The details: map, title, what kind of game, the players by team, Watch and Download.
    local edge = low and 14 or 18
    local frame = Theme.Panel(details, C.field, C.line)
    LayoutHelpers.AtLeftTopIn(frame, details, edge, edge)
    frame.Width:Set(Scale(low and 70 or 120))
    frame.Height:Set(Scale(low and 70 or 120))
    Widgets.MapPicture(frame)
    view.mapFrame = frame
    local textLeft = function() return frame.Right() + Scale(low and 12 or 14) end
    local textRight = function() return details.Right() - Scale(edge) end
    view.detailTitle = Theme.Paragraph(details, low and 14 or 15, C.text)
    view.detailTitle.Left:Set(textLeft)
    view.detailTitle.Right:Set(textRight)
    view.detailTitle.Top:Set(frame.Top)
    view.detailLines = Theme.Paragraph(details, 12, C.muted)
    view.detailLines.Left:Set(textLeft)
    view.detailLines.Right:Set(textRight)
    view.detailLines.Top:Set(function() return view.detailTitle.Bottom() + Scale(low and 2 or 6) end)
    if low then
        view.detailTitle.maxLines = 1
        view.detailLines.maxLines = 4
    end
    -- The teams: a heading per team (winner, average rating), then each player with the rating before the game and
    -- what the game changed it by. Rows made as needed and kept.
    local teamArea = Group(details)
    teamArea:DisableHitTest()
    teamArea.Left:Set(function() return details.Left() + Scale(edge) end)
    teamArea.Right:Set(textRight)
    teamArea.Top:Set(function() return math.max(frame.Bottom(), view.detailLines.Bottom()) + Scale(low and 8 or 18) end)
    teamArea.Width:Set(function() return teamArea.Right() - teamArea.Left() end)
    teamArea.Height:Set(Scale(10))
    view.teamRows = {}
    local function TeamRow(index)
        local row = view.teamRows[index]
        if row then
            return row
        end
        row = {}
        local place = Group(teamArea) -- where the row's pieces hang: the area's width, or a column of it (PlaceRow)
        place:DisableHitTest()
        place.Left:Set(teamArea.Left)
        place.Right:Set(teamArea.Right)
        place.Top:Set(function() return teamArea.Top() + Scale((index - 1) * 22) end)
        place.Width:Set(function() return place.Right() - place.Left() end)
        place.Height:Set(Scale(22))
        row.place = place
        local top = place.Top
        local size = low and 12 or 13
        row.name = Theme.Cell(teamArea, size, C.text)
        row.name.Left:Set(function() return place.Left() + Scale(row.indent or 0) end)
        row.name.Right:Set(function() return place.Right() - Scale(low and 0 or 120) end)
        row.name.Top:Set(top)
        -- A player: flag, clan and name; the name opens the player's profile.
        row.player = Widgets.PlayerTag(teamArea, size, function(login)
            launcher:ShowProfile(login)
        end)
        row.player.Left:Set(function() return place.Left() + Scale(low and 0 or 12) end)
        row.player.Top:Set(function() return top() - Scale(3) end)
        row.tag = Theme.Text(teamArea, '', 11, C.gold, true)
        row.tag.Left:Set(function() return place.Left() + Scale(row.tagLeft or 70) end)
        row.tag.Top:Set(function() return top() + Scale(2) end)
        row.value = Theme.Text(teamArea, '', size, C.gold)
        row.value.Right:Set(function() return place.Right() - Scale(low and 30 or 48) end)
        row.value.Top:Set(top)
        row.change = Theme.Text(teamArea, '', 12, C.good)
        row.change.Right:Set(place.Right)
        row.change.Top:Set(function() return top() + Scale(1) end)
        if low then
            row.player.name:SetClipToWidth(true)
            row.player.name.Right:Set(function() return place.Right() - Scale(62) end)
        end
        view.teamRows[index] = row
        return row
    end
    --- Where a low window has the rows: in two columns, `rows` to each, and the note under both (column nil); closer
    --- when they would run into the buttons.
    local function PlaceRow(row, column, line, rows)
        local at = (column or 0) .. ':' .. line .. ':' .. rows
        if row.at == at then
            return
        end
        row.at = at
        local function Wide()
            return math.floor((teamArea.Width() - Scale(14)) / 2)
        end
        row.place.Left:Set(function() return column == 2 and teamArea.Right() - Wide() or teamArea.Left() end)
        row.place.Right:Set(function() return column == 1 and teamArea.Left() + Wide() or teamArea.Right() end)
        row.place.Top:Set(function()
            local room = view.watch.Top() - Scale(8) - teamArea.Top()
            return teamArea.Top() + line * math.min(Scale(18), math.floor(room / rows))
        end)
    end
    function view:ShowTeams(teams, note)
        local index = 0
        local ffa = table.getn(teams) == 1
        -- A low window's two columns: a team in each, or the lines of more or fewer teams in halves.
        local column, line, half, rows = 1, 0, 0, 1
        if low then
            local pair = table.getn(teams) == 2
            for _, team in teams do
                local lines = 1 + table.getn(team.players)
                half = pair and math.max(half, lines) or half + lines / 2
            end
            half = math.ceil(half)
            rows = math.max(1, half + (note and 1 or 0))
        end
        local function Line(name, nameColor, tag, value, valueColor, change, changeColor, indent, player)
            index = index + 1
            local row = TeamRow(index)
            if low then
                PlaceRow(row, column, line, rows)
                row.value.Right:Set(function() return row.place.Right() - Scale(player and 30 or 0) end)
                line = line + 1
                if column == 1 and line >= half then
                    column, line = 2, 0
                end
            end
            row.indent = indent
            row.name.Left:Set(function() return row.place.Left() + Scale(indent or 0) end)
            Theme.SetText(row.name, player and '' or name)
            Theme.SetColor(row.name, nameColor)
            Theme.SetVisible(row.player, player ~= nil)
            if player then
                -- A low window's columns have no room for the flag and the clan.
                row.player:Set({ login = player.name, color = nameColor, country = low and '' or nil, clan = low and '' or nil })
            end
            Theme.SetText(row.tag, tag or '')
            local advance = name ~= '' and row.name:GetStringAdvance(name) or 0
            row.tag.Left:Set(function() return row.name.Left() + math.min(row.name.Width(), advance) + Scale(10) end)
            if player then
                row.tag.Left:Set(function() return row.player.Right() + Scale(10) end)
            end
            Theme.SetText(row.value, value or '')
            Theme.SetColor(row.value, valueColor or C.gold)
            Theme.SetText(row.change, change or '')
            Theme.SetColor(row.change, changeColor or C.good)
        end
        for i, team in teams do
            local heading = (ffa or team.team <= 1) and 'NO TEAM' or ('TEAM ' .. (team.team - 1))
            if i == 2 and table.getn(teams) == 2 then
                column, line = 2, 0
            end
            Line(heading, C.accent, team.won and 'WINNER' or nil, team.avg and ('avg ' .. team.avg) or nil, C.subtle)
            for _, player in team.players do
                local change, color = nil, nil
                if player.changed then
                    change = (player.change >= 0 and '+' or '') .. player.change
                    color = player.change >= 0 and C.good or C.bad
                end
                local winner = (ffa and player.won) and 'WINNER' or nil
                Line(player.name, C.text, not low and winner or nil,
                    low and winner or player.rated and tostring(player.rating) or nil, C.gold, change, color, 12, player)
            end
            if i < table.getn(teams) and not low then
                Line('', C.text)
            end
        end
        if note then
            column, line = nil, half
            Line(note, C.subtle)
        end
        if index == 0 then
            Line('No players listed.', C.subtle)
        end
        for i = index + 1, table.getn(self.teamRows) do
            local row = self.teamRows[i]
            Theme.SetVisible(row.player, false)
            Theme.SetText(row.name, '')
            Theme.SetText(row.tag, '')
            Theme.SetText(row.value, '')
            Theme.SetText(row.change, '')
        end
    end
    view.watch = Theme.Button(details, 'Watch', function()
        view:Watch()
    end, 'primary', { icon = 'play', height = low and 34 or 38 })
    view.watch.Left:Set(function() return low and details.Right() - Scale(edge + 160) or details.Left() + Scale(18) end)
    view.watch.Right:Set(textRight)
    view.watch.Width:Set(function() return view.watch.Right() - view.watch.Left() end)
    view.watch.Bottom:Set(function() return details.Bottom() - Scale(edge) end)
    view.download = Theme.Button(details, 'Download', function()
        view:Download(false)
    end, 'secondary', { icon = 'download', height = low and 34 or 32 })
    view.download.Left:Set(teamArea.Left)
    view.download.Width:Set(function() return view.download.Right() - view.download.Left() end)
    if low then -- beside Watch
        view.download.Right:Set(function() return teamArea.Left() + Scale(160) end)
        view.download.Bottom:Set(view.watch.Bottom)
    else
        view.download.Right:Set(view.watch.Right)
        view.download.Bottom:Set(function() return view.watch.Top() - Scale(10) end)
    end
    view.detailNote = Theme.Paragraph(details, 12, C.muted)
    view.detailNote.Left:Set(view.watch.Left)
    view.detailNote.Right:Set(view.watch.Right)
    view.detailNote.Top:Set(function() return view.download.Top() - Scale(40) end)

    -- -------------------------------------------------------------------------------------------------------------

    --- What a local replay's head says, read once per file.
    function view:Info(item)
        if self.infos[item.path] == nil then
            local info = FafLibrary_ReplayInfo(item.path)
            self.infos[item.path] = info or false
        end
        return self.infos[item.path]
    end

    --- Whether a replay's own facts are read. Sorting by them needs every replay's: the rest are read a few a frame
    --- (a thousand take over a second), and the list is put in order again at the end.
    function view:Known(item)
        if self.infos[item.path] == nil and not self.readingAll then
            self.readingAll = true
            local items = self.localItems or {}
            ForkThread(function()
                for index, replay in items do
                    if self.infos[replay.path] == nil then
                        self:Info(replay)
                        if math.mod(index, 8) == 0 then
                            WaitFrames(1)
                        end
                    end
                    if IsDestroyed(self.localList) then
                        return
                    end
                end
                self.readingAll = false
                self.localList:Arrange(true)
                self.localList:Paint()
                LOG('LAUNCHER: read ' .. table.getn(items) .. ' replays to sort them')
            end)
        end
        return self.infos[item.path] ~= nil
    end

    function view:Title(item)
        local info = self:Info(item)
        if info and info.title and info.title ~= '' then
            return info.title
        end
        return item.file
    end

    function view:MapText(item)
        local info = self:Info(item)
        return info and Widgets.MapTitle(info.map) or ''
    end

    function view:TeamsText(item)
        local info = self:Info(item)
        if not info then
            return ''
        end
        local found = info.uid and self.lookups and self.lookups[info.uid]
        return TeamsText(Teams(found and found.players or HeadPlayers(info)))
    end

    --- A FAF replay's game in the vault (ratings, results), asked once per game while signed in.
    function view:LookUp(uid)
        self.lookups = self.lookups or {}
        if not uid or uid == '' or self.lookups[uid] ~= nil or self.lookupJob then
            return
        end
        if not (rawget(_G, 'FafOnline_Status') and FafOnline_Status().signIn == 'signedin') then
            return
        end
        self.lookups[uid] = false
        self.lookupJob = FafLibrary_SearchReplays({ id = uid, pageSize = 1 })
        self.lookupFor = uid
    end

    --- A replay file's game time, read once per file (the whole file: only for the selected one).
    function view:GameLength(path)
        self.lengths = self.lengths or {}
        if self.lengths[path] == nil then
            self.lengths[path] = rawget(_G, 'FafLibrary_ReplayLength') and FafLibrary_ReplayLength(path) or false
        end
        return self.lengths[path]
    end

    function view:ScanLocal()
        local items = {}
        if Available() then
            for _, replay in FafLibrary_LocalReplays() do
                replay.key = replay.path
                replay.when = LocalTime(replay.time)
                table.insert(items, replay)
            end
        end
        table.sort(items, function(a, b) return a.time > b.time end)
        self.localItems = items
        LOG('LAUNCHER: ' .. table.getn(items) .. ' replays on this computer')
    end

    function view:SetTab(key)
        self.tab = key
        self.selected = nil
        self:PlaceSearch()
        if key == 'vault' then
            self:LoadFeaturedMods()
        end
        if key == 'vault' and not self.vaultSearched then
            self:SearchVault(1)
        end
        self:Refresh()
    end

    -- The vault's filters ------------------------------------------------------------------------------------------

    --- Every picker at its first choice, the filter fields empty, Exact name on.
    function view:ClearFilters()
        self.filters = {}
        for _, picker in kPickers do
            self.filters[picker.key] = picker.choices[1][1]
        end
        for _, entry in self.fieldRow do
            self.fields[entry[1]].edit:SetText('')
        end
        self.rankedMap:SetOn(false)
        self.exact:SetOn(true)
        self:PaintFilters()
    end

    --- The filters as they were last searched (the profile keeps them).
    function view:LoadFilters()
        self:ClearFilters()
        local saved = Prefs.GetFromCurrentProfile('scfa_replay_search')
        if type(saved) ~= 'table' then
            return
        end
        for _, picker in kPickers do
            for _, choice in self:Choices(picker) do
                if saved[picker.key] == choice[1] then
                    self.filters[picker.key] = choice[1]
                end
            end
        end
        if type(saved.mod) == 'string' then
            self.filters.mod = saved.mod -- one of FAF's own list, which arrives later
        end
        for _, entry in self.fieldRow do
            if type(saved[entry[1]]) == 'string' then
                self.fields[entry[1]].edit:SetText(saved[entry[1]])
            end
        end
        if type(saved.player) == 'string' then
            self.player.edit:SetText(saved.player)
        end
        self.exact:SetOn(saved.exact ~= false)
        self.rated:SetOn(saved.rated == true)
        self.rankedMap:SetOn(saved.rankedMap == true)
        self:PaintFilters()
    end

    function view:SaveFilters()
        local saved = { player = self.player.edit:GetText(), exact = self.exact.on,
            rated = self.rated.on, rankedMap = self.rankedMap.on }
        for _, picker in kPickers do
            saved[picker.key] = self.filters[picker.key]
        end
        for _, entry in self.fieldRow do
            saved[entry[1]] = self.fields[entry[1]].edit:GetText()
        end
        Prefs.SetToCurrentProfile('scfa_replay_search', saved)
    end

    --- A picker's choices: the mods' from FAF once they arrived.
    function view:Choices(picker)
        if picker.key == 'mod' and self.featuredMods then
            return self.featuredMods
        end
        return picker.choices
    end

    --- Each picker says what it has; Filters says how many filters are on besides the defaults.
    function view:PaintFilters()
        local count = 0
        for _, picker in kPickers do
            local label = tostring(self.filters[picker.key])
            for _, choice in self:Choices(picker) do
                if choice[1] == self.filters[picker.key] then
                    label = choice[2]
                end
            end
            self.pickers[picker.key]:SetLabel(picker.title .. ': ' .. label)
            if self.filters[picker.key] ~= picker.choices[1][1] then
                count = count + 1
            end
        end
        for _, entry in self.fieldRow do
            if self.fields[entry[1]].edit:GetText() ~= '' then
                count = count + 1
            end
            self.fields[entry[1]]:Refresh()
        end
        if self.rankedMap.on then
            count = count + 1
        end
        if low then -- these two stand among them
            count = count + (self.rated.on and 1 or 0) + (self.exact.on and 0 or 1)
        end
        self.filterButton:SetLabel(count > 0 and ('Filters (' .. count .. ')') or 'Filters')
    end

    --- A pick or a tick: searched again at once in the vault.
    function view:FiltersChanged()
        self:PaintFilters()
        if self.tab == 'vault' then
            self:SearchVault(1)
        end
    end

    --- FAF's featured mods for the Mod picker, asked once (the Java client's list is FAF's too).
    function view:LoadFeaturedMods()
        if self.modsJob or self.featuredMods or not rawget(_G, 'FafLibrary_Api') then
            return
        end
        self.modsJob = FafLibrary_Api('/data/featuredMod', { filter = 'visible==true', sort = 'order',
            ['fields[featuredMod]'] = 'technicalName,displayName', ['page[size]'] = '100' }) or false
    end

    --- A number typed in a filter field; nil when it holds none.
    local function Number(field)
        return tonumber((string.gsub(field.edit:GetText(), '^%s*(.-)%s*$', '%1')))
    end

    --- What the vault is asked: the toolbar and the filters.
    function view:Query(number)
        local f = self.filters
        local query = { map = self.search.edit:GetText(), player = self.player.edit:GetText(),
            exact = self.exact.on and true or false, rated = self.rated.on and true or false,
            rankedMap = self.rankedMap.on and true or false, page = number, pageSize = kPageSize,
            title = self.fields.title.edit:GetText(), host = self.fields.host.edit:GetText(),
            mapAuthor = self.fields.mapAuthor.edit:GetText(), id = self.fields.id.edit:GetText(),
            minRating = Number(self.fields.minRating), maxRating = Number(self.fields.maxRating),
            minMinutes = Number(self.fields.minMinutes), maxMinutes = Number(self.fields.maxMinutes),
            mod = f.mod, leaderboard = f.leaderboard, faction = f.faction, victory = f.victory,
            minReview = f.review, days = f.days, sort = f.sort }
        if f.slots and f.slots ~= '' then
            local _, _, low, high = string.find(f.slots, '^(%d*)-(%d*)$')
            query.mapMinPlayers = tonumber(low or '')
            query.mapMaxPlayers = tonumber(high or '')
        end
        return query
    end

    function view:SearchVault(number)
        if number < 1 or (self.vaultPages > 0 and number > self.vaultPages) then
            return
        end
        if self.searchJob then
            self.searchAgain = number -- a pick while a search runs: searched once that one is in
            return
        end
        if not Available() then
            return
        end
        self.searchAgain = nil
        self.vaultSearched = true
        self:SaveFilters()
        self.searchJob = FafLibrary_SearchReplays(self:Query(number))
        self.searchPage = number
        self.status, self.statusColor = 'Searching FAF\'s replay vault...', C.accent
        self:Refresh()
    end

    --- The selected vault replay into the launcher's replay folder; `andWatch`: watch it once it's there.
    function view:Download(andWatch)
        local item = self.selected
        if not item or self.tab ~= 'vault' or self.downloadJob then
            return
        end
        self.downloadJob = FafLibrary_DownloadReplay(item.id, item.title)
        self.downloadFor = item.id
        self.watchAfter = andWatch
        self.status, self.statusColor = 'Downloading the replay of ' .. item.title .. '...', C.accent
        self:Refresh()
    end

    function view:Watch()
        local item = self.selected
        if not item then
            return
        end
        if self.tab == 'vault' then
            local path = self.downloaded and self.downloaded[item.id]
            if not path then
                self:Download(true)
                return
            end
            item = { path = path }
        end
        local ok, why = launcher:WatchReplay(item.path, function(text, bad)
            -- How far the replay's own game files got (Launcher:WatchOnOwnFiles).
            self.status, self.statusColor = text, bad and C.bad or C.subtle
            self:Refresh()
        end)
        if not ok then
            self.status, self.statusColor = 'Can\'t watch it: ' .. tostring(why), C.bad
            self:Refresh()
        end
    end

    --- The answers of the searches and downloads under way.
    function view:Poll()
        if self.lookupJob then
            local job = FafLibrary_Job(self.lookupJob)
            if not job or job.state ~= 'working' then
                self.lookupJob = nil
                local found = job and job.state == 'done' and job.items and job.items[1]
                self.lookups[self.lookupFor] = found or false
                LOG('LAUNCHER: replay ' .. tostring(self.lookupFor) .. (found and ' found in the vault' or
                    ' not found in the vault'))
            end
        end
        if self.searchJob then
            local job = FafLibrary_Job(self.searchJob)
            if not job or job.state ~= 'working' then
                self.searchJob = nil
                if job and job.state == 'done' then
                    for _, item in job.items do
                        item.key = item.id
                        item.when = LocalTime(item.startTime)
                        item.color = (not item.available) and C.subtle or nil
                    end
                    self.vaultItems = job.items
                    self.vaultPage = self.searchPage
                    self.vaultPages = job.totalPages or 0
                    self.vaultTotal = job.totalRecords or 0
                    self.vaultList.top = 1
                    -- A name typed in part: whose games these are.
                    self.status, self.statusColor = job.message or '', C.subtle
                    LOG('LAUNCHER: replay vault page ' .. self.vaultPage .. ' of ' .. self.vaultPages .. ', ' ..
                        table.getn(job.items) .. ' games' .. ((job.message or '') ~= '' and (': ' .. job.message) or ''))
                else
                    self.status = 'The search failed: ' .. tostring(job and job.message or 'no answer')
                    self.statusColor = C.bad
                    WARN('LAUNCHER: ' .. self.status)
                end
                if self.searchAgain then
                    self:SearchVault(self.searchAgain)
                end
            end
        end
        if self.modsJob then
            local job = FafLibrary_Job(self.modsJob)
            if not job or job.state ~= 'working' then
                self.modsJob = nil
                local mods = { { '', 'Any' } }
                for _, mod in (job and job.state == 'done' and job.data and job.data.data) or {} do
                    local attributes = mod.attributes or {}
                    if attributes.technicalName and attributes.technicalName ~= '' then
                        table.insert(mods, { attributes.technicalName, attributes.displayName or attributes.technicalName })
                    end
                end
                -- None (signed out, no answer): the built-in list, and asked again on the next search.
                self.featuredMods = table.getn(mods) > 1 and mods or nil
                self:PaintFilters()
            end
        end
        if self.downloadJob then
            local job = FafLibrary_Job(self.downloadJob)
            if job and job.state == 'working' then
                if job.total > 0 then
                    self.status = string.format('Downloading the replay... %d%%', math.floor(job.received * 100 / job.total))
                end
            else
                self.downloadJob = nil
                if job and job.state == 'done' then
                    self.downloaded = self.downloaded or {}
                    self.downloaded[self.downloadFor] = job.path
                    self.localItems = nil -- the local list shows it too
                    self.status, self.statusColor = 'Downloaded: ' .. job.path, C.good
                    LOG('LAUNCHER: replay downloaded to ' .. job.path)
                    if self.watchAfter and self.selected and self.selected.id == self.downloadFor then
                        self:Watch()
                    end
                else
                    self.status = 'The download failed: ' .. tostring(job and job.message or 'no answer')
                    self.statusColor = C.bad
                    WARN('LAUNCHER: ' .. self.status)
                end
            end
        end
    end

    local function TeamName(team)
        if not team or team <= 1 then
            return 'No team'
        end
        return 'Team ' .. (team - 1)
    end

    function view:ShowDetails()
        local item = self.selected
        Theme.SetVisible(self.details, self:Listed())
        if not self:Listed() then
            return
        end
        if not item then
            self.mapFrame:SetMap(nil)
            self.detailTitle:SetText('Pick a replay to see its players.', C.subtle)
            self.detailLines:SetText('')
            self:ShowTeams({}, '')
            self.detailNote:SetText('')
            self.watch:SetEnabled(false)
            Theme.SetVisible(self.download, false)
            return
        end
        local lines = {}
        local players = {}
        local teamNote = nil
        local map, title
        -- Game time (the replay's beats) against the time on the wall clock from start to end; a game that ran slower
        -- than real time (a slow machine, pauses) shows a longer wall time.
        local function Times(game, wall)
            local parts = {}
            if game and game > 0 then
                table.insert(parts, 'Game time ' .. Length(game))
            end
            if wall and wall > 0 then
                table.insert(parts, 'real time ' .. Length(wall))
            end
            if table.getn(parts) > 0 then
                table.insert(lines, table.concat(parts, '  -  '))
            end
        end
        if self.tab == 'local' then
            local info = self:Info(item)
            title = self:Title(item)
            if info then
                map = info.map
                table.insert(lines, Widgets.MapTitle(info.map))
                if info.featuredMod and info.featuredMod ~= '' then
                    table.insert(lines, 'Featured mod: ' .. info.featuredMod)
                end
                table.insert(lines, LocalTime(info.launchedAt ~= 0 and info.launchedAt or item.time))
                local wall = (info.gameEnd and info.launchedAt and info.gameEnd > info.launchedAt) and
                    (info.gameEnd - info.launchedAt) or nil
                Times(self:GameLength(item.path), wall)
                if table.getn(info.mods or {}) > 0 then
                    table.insert(lines, 'Mods: ' .. table.concat(info.mods, ', '))
                end
                players = HeadPlayers(info)
                if info.kind == 'faf' and info.uid and info.uid ~= '' then
                    self:LookUp(info.uid)
                    local found = self.lookups and self.lookups[info.uid]
                    if found then
                        players = found.players
                    elseif self.lookupJob and self.lookupFor == info.uid then
                        teamNote = 'Asking FAF for ratings and results...'
                    elseif found == false then
                        teamNote = 'FAF has no ratings for this game, or you aren\'t signed in.'
                    end
                end
            else
                table.insert(lines, 'Its head can\'t be read.')
            end
            table.insert(lines, (kSourceNames[item.source] or item.source) .. ' - ' .. item.file)
        else
            title = item.title
            map = item.map
            table.insert(lines, item.mapName)
            table.insert(lines, 'Featured mod: ' .. item.featuredMod .. (item.validity == 'VALID' and ', rated' or ''))
            table.insert(lines, item.when)
            Times(item.seconds, item.wallSeconds)
            if item.reviews > 0 then
                table.insert(lines, string.format('Reviews: %.1f of 5 (%d)', item.reviewScore, item.reviews))
            end
            players = item.players
        end
        self.mapFrame:SetMap(map)
        self.detailTitle:SetText(title or '', C.text)
        self.detailLines:SetText(table.concat(lines, low and '  -  ' or '\n'), C.muted)

        local note = ''
        local canWatch = true
        if self.tab == 'vault' then
            Theme.SetVisible(self.download, true)
            local have = self.downloaded and self.downloaded[item.id]
            self.download:SetEnabled(item.available and not have and not self.downloadJob)
            if not item.available then
                canWatch = false
                note = 'FAF has no replay of this game.'
            elseif have then
                note = 'Downloaded to ' .. have
            end
        else
            Theme.SetVisible(self.download, false)
        end
        self.watch:SetEnabled(canWatch and not self.downloadJob)
        -- A low window has both notes under the players.
        self:ShowTeams(Teams(players), teamNote or low and note ~= '' and note or nil)
        self.detailNote:SetText(low and '' or note, C.muted)
    end

    --- Whether the list and the details show: a low window's open filters take their place.
    function view:Listed()
        return not (low and self.tab == 'vault' and self.showFilters)
    end

    function view:Refresh()
        self:Poll()
        local vault = self.tab == 'vault'
        self.tabs:Set(self.tab, { ['local'] = self.localItems and table.getn(self.localItems) or nil,
            vault = vault and self.vaultTotal > 0 and self.vaultTotal or nil })
        Theme.SetVisible(self.player, vault)
        Theme.SetVisible(self.exact, vault)
        Theme.SetVisible(self.rated, vault)
        Theme.SetVisible(self.filterButton, vault)
        Theme.SetVisible(self.filterArea, vault and self.showFilters)
        Theme.SetVisible(self.searchButton, vault)
        self:PlaceList()
        if vault and self.showFilters then
            self:LoadFeaturedMods()
            for _, entry in self.fieldRow do
                self.fields[entry[1]]:Refresh() -- their hints show again otherwise, after the filters were hidden
            end
        end
        local listed = self:Listed()
        Theme.SetVisible(self.rescan, not vault)
        Theme.SetVisible(self.localList, not vault)
        Theme.SetVisible(self.vaultList, vault and listed)
        Theme.SetVisible(self.previous, vault and listed)
        Theme.SetVisible(self.next, vault and listed)
        Theme.SetVisible(self.pageText, vault and listed)
        Theme.SetVisible(self.footer, listed)
        if self.showFound then
            self.showFound:SetLabel(self.vaultTotal > 0 and ('Show ' .. self.vaultTotal .. ' games') or 'Show the games')
        end
        self.search:Refresh()
        if vault then
            self.player:Refresh() -- its hint shows again otherwise, over the local tab
        end

        local empty = ''
        local loading = false
        if not Available() then
            empty = 'This build of the game has no replay library.'
        elseif vault then
            if self.searchJob and table.getn(self.vaultItems) == 0 then
                empty, loading = 'Searching FAF\'s replay vault...', true
            elseif table.getn(self.vaultItems) == 0 and self.vaultSearched and not self.searchJob then
                empty = 'No game matches.'
                for _, choice in kPeriods do
                    if self.filters.days ~= 0 and choice[1] == self.filters.days then
                        empty = 'No game of the ' .. string.lower(choice[2]) .. ' matches (Filters: Period).'
                    end
                end
            end
            self.vaultList:SetItems(self.vaultItems)
            Theme.SetText(self.pageText, self.vaultPages > 0 and
                string.format('Page %d of %d', self.vaultPage, self.vaultPages) or '')
            self.previous:SetEnabled(self.vaultPage > 1 and not self.searchJob)
            self.next:SetEnabled(self.vaultPage < self.vaultPages and not self.searchJob)
        else
            if not self.localItems then
                self:ScanLocal()
            end
            local filter = string.lower(self.search.edit:GetText())
            local shown = self.localItems
            if filter ~= '' then
                -- File names always; titles, maps and players once read (rows read theirs as they come on screen).
                shown = {}
                for _, item in self.localItems do
                    local info = self.infos[item.path]
                    local match = Contains(item.file, filter)
                    if not match and info then
                        match = Contains(info.title, filter) or Contains(info.map, filter) or
                            Contains(Widgets.MapTitle(info.map), filter)
                        for _, player in info.players or {} do
                            match = match or Contains(player.name, filter)
                        end
                    end
                    if match then
                        table.insert(shown, item)
                    end
                end
            end
            if table.getn(shown) == 0 then
                empty = filter ~= '' and 'No replay matches the search.' or 'No replays on this computer yet.'
            end
            self.localList:SetItems(shown)
        end
        Theme.SetText(self.empty, listed and empty or '')
        Theme.SetVisible(self.loader, loading and listed)
        Theme.SetText(self.footer, self.status ~= '' and self.status or Theme.Clicks(vault and
            (low and 'Double-click a game to watch it.' or 'Double-click a game to download and watch its replay.') or
            'Double-click a replay to watch it.'))
        Theme.SetColor(self.footer, self.statusColor)
        self:ShowDetails()
    end

    view:LoadFilters()
    return view
end
