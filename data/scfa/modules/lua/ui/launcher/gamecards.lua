-- A game of FAF's lobby (or of our servers) as the launcher shows it: what its fields say, its tags, the details panel
-- and the card under the mouse. Shared by Custom games (launcher.lua) and Co-op (coop.lua).

local UIUtil = import('/lua/ui/uiutil.lua')
local LayoutHelpers = import('/lua/maui/layouthelpers.lua')
local Bitmap = import('/lua/maui/bitmap.lua').Bitmap
local Group = import('/lua/maui/group.lua').Group
local Theme = import('/scfa/modules/lua/ui/launcher/theme.lua')
local Lang = import('/scfa/modules/lua/ui/launcher/lang.lua')
local T = Lang.T
local N = Lang.N
local Mark = Lang.Mark
local Widgets = import('/scfa/modules/lua/ui/launcher/widgets.lua')
local C = Theme.Colors
local Scale = Theme.Scale
local LocalScenario = Widgets.LocalScenario
local MapTitle = Widgets.MapTitle
local MapPicture = Widgets.MapPicture

-- The featured mods a host can pick, as the Rust client offers them (FAForeverRustClient, HostGameModal.tsx).
FeaturedMods = {
    { id = 'faf', name = 'FAF', short = 'FAF', text = 'Standard game balance' },
    { id = 'fafbeta', name = 'FAF Beta', short = 'Beta', text = 'Upcoming balance changes' },
    { id = 'fafdevelop', name = 'FAF Develop', short = 'Develop', text = 'Bleeding-edge development' },
    { id = 'nomads', name = 'Nomads', short = 'Nomads', text = 'Adds the 5th Nomads faction' },
}

-- Featured mods with their own page, not picked in Create game.
local kOtherMods = { coop = Mark('Co-op'), tutorials = Mark('Tutorials') }

-- Reuse only the server snapshot. The list's order, selection, joinability and non-FAF
-- lobbies are local to each refresh. Older engines always return a fresh list.
function OpenGames(launcher)
    local cache = launcher.openGames
    local games, revision = FafOnline_Games('open', cache and cache.revision)
    local now = GetSystemTimeSeconds()
    if games then
        launcher.openGames = revision and { games = games, revision = revision, at = now }
        return games
    end
    if not cache then return {} end
    local elapsed = math.max(0, math.floor(now - cache.at))
    if elapsed > 0 then
        cache.at = cache.at + elapsed
        for _, game in cache.games do
            if game.openSeconds then game.openSeconds = game.openSeconds + elapsed end
        end
    end
    return cache.games
end

function ModName(id)
    for _, mod in FeaturedMods do
        if mod.id == id then
            return mod.name
        end
    end
    return kOtherMods[id] and T(kOtherMods[id]) or id or ''
end

-- Whether the game can play on a featured mod: the one loaded, or one whose game files are on this computer (the game
-- goes to them first). Kept 10 s per mod, as the list asks for every game on each refresh.
local modFilesCache = {}
function ModFiles(id, status)
    if id == '' or id == status.loadedMod then
        return true
    end
    if not rawget(_G, 'FafOnline_FeaturedModFiles') then
        return false, T("this build can't switch featured mod")
    end
    local cached = modFilesCache[id]
    if not cached or GetSystemTimeSeconds() - cached.at > 10 then
        local ready, why = FafOnline_FeaturedModFiles(id)
        cached = { ready = ready, why = why, at = GetSystemTimeSeconds() }
        modFilesCache[id] = cached
    end
    return cached.ready, cached.why
end

function ForgetModFiles(id)
    if id then
        modFilesCache[id] = nil
    else
        modFilesCache = {}
    end
end

function IsAddonMod(id)
    return type(id) == 'string' and string.find(id, '^[a-z0-9_]+$') ~= nil and
        id ~= 'faf' and id ~= 'fafbeta' and id ~= 'fafdevelop'
end

--- Whether the game can get to the files of `id`: in place (switchmod.lua), or by a new start, which the Android app
--- can't do.
function CanReachMod(id)
    return import('/scfa/modules/lua/ui/launcher/switchmod.lua').Possible(id) or
        import('/scfa/modules/lua/ui/launcher/look.lua').Platform() ~= 'android'
end

--- Whether the missing files of `id` are worth a download now (Launcher:InstallModAndRestart).
function CanInstallMod(id, status)
    if not rawget(_G, 'FafGameFiles_InstallMod') or not IsAddonMod(id) or not CanReachMod(id) then
        return false
    end
    return status ~= nil and (status.loadedMod or '') ~= '' and status.loadedMod ~= id and status.signIn == 'signedin'
end

function ModShort(id)
    for _, mod in FeaturedMods do
        if mod.id == id then
            return mod.short
        end
    end
    return kOtherMods[id] and T(kOtherMods[id]) or id or ''
end

function RatingText(game)
    if not game.ratingMin and not game.ratingMax then
        return nil
    end
    local low = game.ratingMin and tostring(math.floor(game.ratingMin)) or 'any'
    local high = game.ratingMax and tostring(math.floor(game.ratingMax)) or 'any'
    return low .. ' - ' .. high
end

--- Team "1" is FA's "no team" (free for all); "2" is the lobby's Team 1; FAF puts observers in "-1".
function IsObservers(team)
    return (tonumber(team) or 0) < 0
end

--- The seats taken: FAF's player count has the observers in it too.
function Seats(game)
    local seats = game.players
    for _, team in game.teams or {} do
        if IsObservers(team.team) then
            seats = seats - table.getn(team.players)
        end
    end
    return math.max(0, seats)
end

function TeamName(team)
    local number = tonumber(team) or 0
    if number < 0 then
        return T('Observers')
    end
    if number <= 1 then
        return T('No team')
    end
    return T('Team %d', number - 1)
end

--- Each team's players with ratings, their sums and the game's average (nil without ratings). Observers come last and
--- have no part in a rating.
function TeamFigures(game)
    local teams = {}
    local sum, count = 0, 0
    for _, team in game.teams or {} do
        local entry = { team = team.team, players = team.players, total = 0, rated = 0 }
        for _, player in team.players do
            if player.rating and not IsObservers(team.team) then
                entry.total = entry.total + player.rating
                entry.rated = entry.rated + 1
                sum = sum + player.rating
                count = count + 1
            end
        end
        table.insert(teams, entry)
    end
    table.sort(teams, function(a, b)
        if IsObservers(a.team) ~= IsObservers(b.team) then
            return IsObservers(b.team)
        end
        return (tonumber(a.team) or 0) < (tonumber(b.team) or 0)
    end)
    return teams, count > 0 and math.floor(sum / count + 0.5) or nil
end

--- A map's folder without its version ("x1ca_coop_001.v0030"), lower case.
local function MapBase(map)
    return (string.gsub(string.lower(map or ''), '%.v%d+$', ''))
end

-- FAF's co-op missions by map folder (MapBase), once the Co-op page read them.
local missions = {}
function SetMissions(list)
    missions = {}
    for _, mission in list do
        if mission.folder ~= '' then
            missions[MapBase(mission.folder)] = mission
        end
    end
end

--- The co-op mission a game's map is, or nil.
function MissionOf(map)
    return missions[MapBase(map)]
end

--- A game's map by name: its co-op mission's, else the map's on this computer, else its folder.
function MapName(map)
    local mission = MissionOf(map)
    return mission and mission.name or MapTitle(map)
end

--- The game's sim mods by name, in order: { {name, uid, missing}, ... }; missing: not on this computer.
function SimMods(game)
    local list = {}
    local ok, installed = pcall(function() return import('/lua/mods.lua').AllMods() end)
    for _, mod in game.mods or {} do
        local name = (mod.name and mod.name ~= '') and mod.name or mod.uid
        table.insert(list, { name = name, uid = mod.uid, icon = ok and Widgets.ModIcon(installed[mod.uid]) or nil,
            missing = ok and installed[mod.uid] == nil })
    end
    table.sort(list, function(a, b) return string.lower(a.name) < string.lower(b.name) end)
    return list
end

--- "Mod A, Mod B", '' for none.
function SimModsText(game)
    local names = {}
    for _, mod in SimMods(game) do
        table.insert(names, mod.name)
    end
    return table.concat(names, ', ')
end

--- "45 s", "12 min", "2 h 05" for how long a lobby has been open; '' when FAF didn't say.
function OpenFor(game)
    local seconds = game.openSeconds
    if not seconds then
        return ''
    elseif seconds < 60 then
        return T('%d s', math.floor(seconds))
    elseif seconds < 3600 then
        return T('%d min', math.floor(seconds / 60))
    end
    return T('%d h %02d', math.floor(seconds / 3600), math.mod(math.floor(seconds / 60), 60))
end

--- Whether Join enters this game as an observer, as Observe does: an open FAF lobby, not co-op, whose player seats
--- are all taken (FAF's lobby seats a joiner as an observer when no slot is free).
function JoinAsObserver(game)
    return game.source == 'faf' and game.state == 'open' and game.featuredMod ~= 'coop'
        and (game.maxPlayers or 0) > 0 and Seats(game) >= game.maxPlayers
end

--- What has to happen first while a search for a match runs, or nil when none does: FAF's lobby lets a player who
--- searches join no game, and a new start of this one would end the search and the party.
function SearchFirst(status)
    if status.matchmaking == 'searching' or status.matchmaking == 'found' then
        return T('Stop the search for a match first, on the Matchmaking page.')
    end
    return nil
end

--- Why this build can't play a game right now, or nil. `asObserver`: the Observe button's join. A full co-op game
--- takes no one, as co-op needs a player slot; a game on our servers has no FAF lobby room to observe from.
function WhyNotJoinable(game, status, asObserver)
    if asObserver and game.source == 'server' then
        return T('Joining as an observer is for FAF lobby games.')
    end
    if game.source == 'server' then
        if game.joinable then
            return nil
        end
        return game.why ~= '' and game.why or T("This game can't be joined from here.")
    end
    if game.state ~= 'open' then
        return T('The game has started.')
    end
    local first = SearchFirst(status)
    if first then
        return first
    end
    if status.loadedMod == '' then
        return T("This game was not started on FAF's game files (/init init_faf.lua).")
    end
    if game.featuredMod ~= '' and game.featuredMod ~= status.loadedMod then
        local ready, why = ModFiles(game.featuredMod, status)
        if not ready and not CanInstallMod(game.featuredMod, status) then
            return T('It runs %s: %s.', ModName(game.featuredMod), tostring(why))
        end
    end
    if game.featuredMod == 'coop' and not asObserver and Seats(game) >= game.maxPlayers and game.maxPlayers > 0 then
        return T('The game is full.')
    end
    return nil
end

-- ---------------------------------------------------------------------------------------------------------------
-- Pieces.

function StatBlock(parent, caption)
    local block = Group(parent)
    block:DisableHitTest()
    block.value = Theme.Text(block, '', 17, C.text, true)
    LayoutHelpers.AtLeftTopIn(block.value, block, 0, 0)
    block.caption = Theme.Caption(block, caption)
    LayoutHelpers.AtLeftTopIn(block.caption, block, 0, 21)
    LayoutHelpers.SetDimensions(block, 84, 34)
    return block
end

--- Tags that sit in a row, each after the last, inside the row's Left and Right; :SetTags({ {text, color}, ... }).
--- A tag that doesn't fit first steps its text down (10 to 8 points); if it still doesn't, it and the ones after it
--- are left out, and a "+N" tag at the end says how many.
function TagRow(parent, count)
    local row = Group(parent)
    row:DisableHitTest()
    LayoutHelpers.SetHeight(row, 18)
    row.tags = {}
    for i = 1, count do
        local tag = Theme.Tag(row, '', C.muted)
        LayoutHelpers.AtTopIn(tag, row, 0)
        if i == 1 then
            tag.Left:Set(row.Left)
        else
            local before = row.tags[i - 1]
            tag.Left:Set(function() return before.Right() + Scale(6) end)
        end
        row.tags[i] = tag
    end
    row.more = Theme.Tag(row, '', C.muted)
    LayoutHelpers.AtTopIn(row.more, row, 0)
    row.more.Left:Set(row.Left)
    row.SetTags = function(self, tags)
        local total = table.getn(tags)
        local gap = Scale(6)
        local right = self.Right()
        local x = self.Left()
        local shown = 0
        for i, tag in self.tags do
            local want = tags[i]
            local fits = false
            if want and shown == i - 1 then
                -- Room for this tag; when more come after it, also for the "+N" tag that would name them.
                local reserve = i < total and (Scale(36) + gap) or 0
                tag:SetTag(want[1], want[2], right - x - reserve)
                fits = x + tag.Width() + reserve <= right or (i == total and x + tag.Width() <= right)
            end
            Theme.SetVisible(tag, fits)
            if fits then
                shown = i
                x = x + tag.Width() + gap
            end
        end
        local left = total - shown
        Theme.SetVisible(self.more, left > 0)
        if left > 0 then
            self.more:SetTag('+' .. left, C.muted)
            local after = self.tags[shown]
            self.more.Left:Set(after and function() return after.Right() + gap end or self.Left)
        end
    end
    return row
end

--- How a game runs: on our server (client-server) or between the players (P2P, every FAF game).
function NetworkKind(game)
    if game.source == 'server' then
        return 'SERVER', 'server', C.accent, T('Server game')
    end
    return 'P2P', 'p2p', C.subtle, T('P2P game')
end

function GameTags(game, status)
    local tags = {}
    if game.source ~= 'server' and game.featuredMod ~= '' and game.featuredMod ~= 'faf' then
        table.insert(tags, { ModShort(game.featuredMod), C.violet })
    end
    if game.state ~= 'open' then
        table.insert(tags, { T('Started'), C.subtle })
    end
    local range = RatingText(game)
    if range then
        table.insert(tags, { range, game.enforceRating and C.warn or C.muted })
    end
    if game.simMods and game.simMods > 0 then
        table.insert(tags, { N(game.simMods, '%d sim mod', '%d sim mods'), C.warn })
    end
    if game.password then
        table.insert(tags, { T('Password'), C.bad })
    end
    if game.visibility == 'friends' then
        table.insert(tags, { T('Friends'), C.good })
    end
    return tags
end

-- ---------------------------------------------------------------------------------------------------------------
-- The selected game: its map, its teams with their share of the rating, and Join.

--- opts.onJoin: what Join does (default: the game chosen on Custom games); opts.hint: what it says with no game;
--- opts.joinHint: the other way to join.
function DetailsPanel(parent, launcher, opts)
    opts = opts or {}
    -- In a low window the title takes the caption's place, and the map is a small picture beside its line and the bar:
    -- the players get the room.
    local low = Theme.Low()
    local edge = low and 12 or 18
    local panel = Theme.Panel(parent, C.panel, C.line)
    Theme.Brackets(panel, C.accent)
    if not low then
        local caption = Theme.Caption(panel, T('Game details'), C.accent)
        LayoutHelpers.AtLeftTopIn(caption, panel, 18, 16)
    end
    local sourceTag = Theme.Tag(panel, 'FAF', C.subtle)
    LayoutHelpers.AtRightTopIn(sourceTag, panel, edge, low and 11 or 13)

    local content = Group(panel)
    LayoutHelpers.AtLeftTopIn(content, panel, edge, low and 11 or 40)
    content.Right:Set(function() return panel.Right() - Scale(edge) end)
    content.Bottom:Set(function() return panel.Bottom() - Scale(low and 70 or 96) end)
    content:DisableHitTest()

    local title = Theme.Cell(content, low and 15 or 18, C.text, true)
    title.Left:Set(content.Left)
    title.Right:Set(low and function() return sourceTag.Left() - Scale(8) end or content.Right)
    LayoutHelpers.AtTopIn(title, content, 0)
    local meta = Theme.Cell(content, 12, C.muted)
    meta.Left:Set(content.Left)
    meta.Right:Set(content.Right)
    LayoutHelpers.AtTopIn(meta, content, low and 21 or 26)

    local frame = Theme.Panel(content, C.field, C.line)
    frame.Left:Set(content.Left)
    LayoutHelpers.AtTopIn(frame, content, low and 42 or 50)
    if low then
        LayoutHelpers.SetDimensions(frame, 50, 50)
    else
        frame.Right:Set(content.Right)
        -- A short panel keeps its room for the players and the mods.
        frame.Height:Set(function()
            local share = math.floor((content.Bottom() - content.Top()) * 0.25)
            return math.max(0, math.min(frame.Width(), Scale(150), share))
        end)
        frame.Width:Set(function() return frame.Right() - frame.Left() end)
    end
    MapPicture(frame)
    local mapLine = Theme.Cell(content, 12, C.muted)
    mapLine.Left:Set(low and function() return frame.Right() + Scale(10) end or content.Left)
    mapLine.Right:Set(content.Right)
    mapLine.Top:Set(low and function() return frame.Top() + Scale(3) end or function() return frame.Bottom() + Scale(6) end)

    -- The share of the rating each team brings, as one bar.
    local balanceCaption = Theme.Caption(content, T('Share of team rating'))
    balanceCaption.Left:Set(content.Left)
    balanceCaption.Top:Set(function() return mapLine.Bottom() + Scale(14) end)
    local teamCount = Theme.Text(content, '', 11, C.subtle)
    teamCount.Right:Set(content.Right)
    teamCount.Top:Set(balanceCaption.Top)
    local bar = Group(content)
    bar:DisableHitTest()
    bar.Left:Set(mapLine.Left)
    bar.Right:Set(content.Right)
    bar.Top:Set(low and function() return frame.Bottom() - bar.Height() end or
        function() return balanceCaption.Bottom() + Scale(6) end)
    bar.Height:Set(Scale(20))
    bar.Width:Set(function() return bar.Right() - bar.Left() end)
    local segments = {}
    for i = 1, 8 do
        local segment = Theme.Rect(bar, C.clear)
        segment:DisableHitTest()
        segment.Top:Set(bar.Top)
        segment.Bottom:Set(bar.Bottom)
        segment.Height:Set(function() return segment.Bottom() - segment.Top() end)
        segment.label = Theme.Text(bar, '', 11, C.page, true)
        LayoutHelpers.AtVerticalCenterIn(segment.label, segment)
        segment.label.Depth:Set(function() return segment.Depth() + 1 end)
        segments[i] = segment
    end

    -- The players, team by team, in rows of one height.
    local roster = Group(content)
    roster:DisableHitTest()
    roster.Left:Set(content.Left)
    roster.Right:Set(content.Right)
    -- Under the bar when it shows, else straight under the map's line; in a low window both are beside the map.
    local function PlaceRoster()
        roster.Top:Set(function()
            if low then
                return frame.Bottom() + Scale(8)
            end
            return (panel.barShown and bar.Bottom() or mapLine.Bottom()) + Scale(14)
        end)
    end
    PlaceRoster()
    roster.Bottom:Set(content.Bottom)
    local rosterRows = {}
    local rosterLines = {}
    --- The lines the panel shows now, each `{ left, right }`, for the launcher's tests (/launcherservercardtest).
    panel.RosterLines = function(self)
        local out = {}
        for _, line in rosterLines do
            table.insert(out, { tostring(line[1]), tostring(line[2]) })
        end
        return out
    end
    roster:SetClip(true)
    local rosterContent = Widgets.ScrollContent(roster)
    local function RosterFit()
        return math.max(0, math.floor(roster.Height() / Scale(22)))
    end
    local function RosterExactFit()
        return math.max(1, roster.Height() / Scale(22))
    end
    local rowScroller = Widgets.RowScroller(roster, rosterContent, {
        exactShown = RosterExactFit,
        total = function() return table.getn(rosterLines) end,
        pitch = function() return Scale(22) end,
        paint = function(fromScroller) roster:Paint(fromScroller) end,
        wheelStep = 2.0,
    })
    function roster:Scrolled()
        return rowScroller:Scrolled()
    end
    function roster:ScrollToFloat(first)
        rowScroller:Jump(first)
    end
    function roster:ScrollWheel(event)
        rowScroller:Wheel(event)
    end
    Theme.WheelArea(roster, function(_, _, event)
        roster:ScrollWheel(event)
    end)

    local empty = Theme.Text(panel, opts.hint or T('Pick a game to see its players.'), 13, C.subtle)
    LayoutHelpers.AtCenterIn(empty, panel)

    local join = Theme.Button(panel, T('Join game'), function()
        if opts.onJoin then
            opts.onJoin()
        else
            launcher:JoinSelected()
        end
    end, 'primary', { height = low and 36 or 44 })
    join.Left:Set(function() return panel.Left() + Scale(edge) end)
    join.Width:Set(function() return join.Right() - join.Left() end)
    LayoutHelpers.AtBottomIn(join, panel, low and 26 or 40)
    -- Issue #753: into the lobby as an observer, a full one too (custom games only; co-op passes its own onJoin).
    local observe = nil
    if not opts.onJoin then
        observe = Theme.Button(panel, T('Observe'), function()
            launcher:JoinSelected(true)
        end, 'secondary', { height = low and 36 or 44, width = low and 104 or 124, icon = not low and 'eye' or nil })
        observe.Right:Set(function() return panel.Right() - Scale(edge) end)
        LayoutHelpers.AtBottomIn(observe, panel, low and 26 or 40)
        join.Right:Set(function() return observe.Left() - Scale(8) end)
    else
        join.Right:Set(function() return panel.Right() - Scale(edge) end)
    end
    panel.observe = observe
    local note = Theme.Cell(panel, 12, C.subtle)
    note.Left:Set(join.Left)
    note.Right:Set(join.Right)
    LayoutHelpers.AtBottomIn(note, panel, low and 7 or 16)
    panel.join = join

    local function RosterRow(i)
        local row = rosterRows[i]
        if not row then
            row = Group(rosterContent)
            row:DisableHitTest()
            row.Left:Set(rosterContent.Left)
            row.Right:Set(function() return rosterContent.Right() - Scale(10) end) -- the scroll bar's
            row.Top:Set(function() return rosterContent.Top() + (i - 1) * Scale(22) end)
            row.Height:Set(Scale(22))
            row.Width:Set(function() return row.Right() - row.Left() end)
            row.left = Theme.Cell(row, 13, C.text)
            row.thumbnail = Widgets.Thumbnail(row, 18, row.Left)
            row.left.Left:Set(row.Left)
            row.afterIcon = function() return row.thumbnail.Right() + Scale(4) end
            row.left.Right:Set(function() return row.Right() - Scale(70) end)
            LayoutHelpers.AtVerticalCenterIn(row.left, row)
            row.right = Theme.Text(row, '', 12, C.muted)
            row.right.Right:Set(row.Right)
            LayoutHelpers.AtVerticalCenterIn(row.right, row)
            -- A player's line: the kit's player tag (flag, [clan], name) in place of the plain text.
            row.player = Widgets.PlayerTag(row, 13, function(login) launcher:ShowProfile(login) end)
            row.player.Left:Set(row.Left)
            row.player.roomRight = function() return row.Right() - Scale(70) end -- the rating's place
            LayoutHelpers.AtVerticalCenterIn(row.player, row)
            rosterRows[i] = row
        end
        return row
    end

    --- Not Show: that is the control's own, which SetVisible calls.
    panel.ShowGame = function(self, game, status, gone)
        local hasGame = game ~= nil
        Theme.SetVisible(content, hasGame)
        Theme.SetVisible(sourceTag, hasGame)
        Theme.SetVisible(empty, not hasGame)
        if not hasGame then
            join:SetEnabled(false)
            if observe then
                observe:SetEnabled(false)
            end
            -- `gone`: why the game that was chosen isn't there any more.
            Theme.SetText(empty, gone or opts.hint or T('Pick a game to see its players.'))
            Theme.SetText(note, Theme.Clicks('Double-click a game to join it directly.'))
            Theme.SetColor(note, C.subtle)
            return
        end
        local _, _, kindColor, kindName = NetworkKind(game)
        sourceTag:SetTag(kindName, kindColor)
        Theme.SetText(title, game.title)
        local metaText
        if game.source == 'server' then
            metaText = game.state == 'open' and T('Waiting for players on %s', game.host or '') or
                T('In game on %s', game.host or '')
        else
            metaText = T('%s - hosted by %s', ModName(game.featuredMod), game.host or '')
            if RatingText(game) then
                metaText = T('%s - rating %s', metaText, RatingText(game))
            end
        end
        Theme.SetText(meta, metaText)
        frame:SetMap(game.map)
        local scenario = LocalScenario(game.map)
        local mapText = MapName(game.map)
        if scenario and scenario.size then
            mapText = mapText .. T('  -  %d x %d km', math.floor(scenario.size[1] / 51.2 + 0.5),
                math.floor(scenario.size[2] / 51.2 + 0.5))
        elseif not scenario then
            mapText = mapText .. '  -  ' .. T('not on this computer')
        end
        Theme.SetText(mapLine, mapText)

        local teams = TeamFigures(game)
        local rated = {}
        local total = 0
        for _, team in teams do
            if team.total > 0 and (tonumber(team.team) or 0) > 1 then
                table.insert(rated, team)
                total = total + team.total
            end
        end
        local showBar = table.getn(rated) >= 2
        if panel.barShown ~= showBar then
            panel.barShown = showBar
            PlaceRoster()
        end
        Theme.SetVisible(balanceCaption, showBar and not low)
        Theme.SetVisible(teamCount, showBar and not low)
        Theme.SetVisible(bar, showBar)
        if showBar then
            Theme.SetText(teamCount, N(table.getn(rated), '%d team', '%d teams'))
            local x = 0
            local width = bar.Width()
            for i, loopSegment in segments do
                -- Lua 5.0 keeps one loop variable for every pass: the closures below need their own copy.
                local segment = loopSegment
                local team = rated[i]
                Theme.SetVisible(segment, team ~= nil)
                Theme.SetVisible(segment.label, team ~= nil)
                if team then
                    local share = team.total / total
                    local from, to = x, (i == table.getn(rated)) and width or math.floor(x + width * share)
                    segment.Left:Set(function() return bar.Left() + from end)
                    segment.Right:Set(function() return bar.Left() + to - (team ~= rated[table.getn(rated)] and Scale(2) or 0) end)
                    segment.Width:Set(function() return segment.Right() - segment.Left() end)
                    local color = Theme.TeamColors[math.mod((tonumber(team.team) or 2) - 2, 8) + 1]
                    segment:SetSolidColor(color)
                    Theme.SetText(segment.label, string.format('%d%%', math.floor(share * 100 + 0.5)))
                    segment.label.Left:Set(function() return segment.Left() + Scale(6) end)
                    x = to
                end
            end
        end

        -- Rows: a header per team, then its players; open seats at the end.
        local lines = {}
        if game.source == 'server' then
            table.insert(lines, { T('Seats taken'), T('%d of %d', game.players, game.maxPlayers), C.text })
            -- The download each player needs (the server's MatchRules.MinConnectionKBps), so a player can tell
            -- before joining whether their connection will keep up.
            if (game.minConnectionKBps or 0) > 0 then
                table.insert(lines, { T('Connection needed'),
                    T('%.1f Mbit/s down', game.minConnectionKBps * 8 / 1000), C.text })
            end
            table.insert(lines, { T('Server'), game.host or '', C.muted })
        else
            for _, team in teams do
                local number = tonumber(team.team) or 0
                local color = number > 1 and Theme.TeamColors[math.mod(number - 2, 8) + 1] or C.muted
                local average = team.rated > 0 and math.floor(team.total / team.rated + 0.5) or nil
                table.insert(lines, { Theme.Upper(TeamName(team.team)),
                    average and T('avg %d  total %d', average, math.floor(team.total + 0.5)) or '', color, true })
                for _, player in team.players do
                    table.insert(lines, { player.login .. (player.clan and player.clan ~= '' and (' [' .. player.clan .. ']') or ''),
                        player.rating and tostring(math.floor(player.rating + 0.5)) or '', C.text,
                        player = { login = player.login, clan = player.clan or '', country = player.country } })
                end
            end
            local open = math.max(0, game.maxPlayers - Seats(game))
            if open > 0 then
                table.insert(lines, { N(open, '%d open slot', '%d open slots'), '', C.subtle })
            end
            local mods = SimMods(game)
            if table.getn(mods) > 0 then
                table.insert(lines, { Theme.Upper(T('Sim mods')), tostring(table.getn(mods)), C.warn, true })
                for _, mod in mods do
                    table.insert(lines, { mod.name, mod.missing and T('not installed') or '', mod.missing and C.warn or C.text,
                        icon = mod.icon })
                end
            end
        end
        if self.rosterKey ~= game.key then
            self.rosterKey = game.key
            roster.top = 1
            roster.paintedTop = nil
        end
        rosterLines = lines
        roster:Paint()

        local why = WhyNotJoinable(game, status)
        local busy = status.match == 'preparing' or (status.match == 'running' and not launcher.hosted)
        join:SetEnabled(why == nil and not busy)
        local whyNotObserve = observe and WhyNotJoinable(game, status, true)
        if observe then
            observe:SetEnabled(whyNotObserve == nil and not busy)
        end
        -- A full game still takes an observer: the note says so in place of "full".
        local hint = observe and not why and not busy and JoinAsObserver(game) and T('Full: Join as an observer.')
        Theme.SetText(note, hint or why or (busy and T('A game is starting.') or
            (opts.joinHint and Theme.Clicks(opts.joinHint) or Theme.Clicks('Or double-click its card.'))))
        Theme.SetColor(note, why and C.warn or C.subtle)
    end

    function roster:Paint(fromScroller)
        rowScroller:SyncPaint(fromScroller)
        local slotCount = math.max(1, RosterFit() + 2)
        for i = 1, math.max(slotCount, table.getn(rosterRows)) do
            local line = rosterLines[self.top + i - 1]
            if i <= slotCount then
                local row = RosterRow(i)
                Theme.SetVisible(row, line ~= nil)
                if line then
                    -- The name gives way to what's on the right ("not installed").
                    if row.rightText ~= line[2] then
                        row.rightText = line[2]
                        local this = row
                        row.left.Right:Set(function()
                            return this.Right() - math.max(Scale(70), this.right.Width() + Scale(8))
                        end)
                    end
                    if row.thumbnail.path ~= line.icon then
                        row.left.Left:Set(line.icon and row.afterIcon or row.Left)
                    end
                    row.thumbnail:ShowPath(line.icon)
                    Theme.SetText(row.left, line.player and '' or line[1])
                    Theme.SetColor(row.left, line[3])
                    if line.player then
                        row.player:Set(line.player)
                    end
                    Theme.SetVisible(row.player, line.player ~= nil)
                    Theme.SetText(row.right, line[2])
                    Theme.SetColor(row.right, line[4] and line[3] or C.muted)
                end
            elseif rosterRows[i] then
                Theme.SetVisible(rosterRows[i], false)
            end
        end
        self.mark:Update()
    end
    roster.mark = Widgets.ScrollMark(roster, roster)
    panel.roster = roster -- for the test walk
    return panel
end

-- ---------------------------------------------------------------------------------------------------------------
-- The game under the mouse, after a short pause: the share of the rating each team brings and the teams side by side,
-- each player with flag and rating, the open slots and the sim mods by name (FAF games; our servers' lobbies have no
-- rated roster here).

local kHoverDelay = 0.35
local kHoverRow = 22
local kHoverMods = 16 -- mods named on the card; the rest are counted

--- A country's flag as FAF ships them (/countries/<code>.dds, lower case), or nil.
local function FlagFile(country)
    if country and country ~= '' then
        local path = UIUtil.UIFile('/countries/' .. string.lower(country) .. '.dds')
        if DiskGetFileInfo(path) then
            return path
        end
    end
    return nil
end

local function TeamColor(team)
    local number = tonumber(team) or 0
    return number > 1 and Theme.TeamColors[math.mod(number - 2, 8) + 1] or C.muted
end

function HoverCard(parent, launcher)
    -- Opaque: what is under it (another game's row) would read through its text.
    local card = Theme.Panel(parent, C.panel, C.lineStrong)
    card.Depth:Set(function() return parent.Depth() + 200 end)
    Theme.Brackets(card, C.accent)
    LayoutHelpers.SetDimensions(card, 10, 10)
    LayoutHelpers.AtLeftTopIn(card, parent, 0, 0)
    card:DisableHitTest(true)
    Theme.SetVisible(card, false)
    -- A Show on the page shows every child, this card too: hidden again unless it shows a game now.
    card.Paint = function(self)
        if not (self.shown and self.content) then
            Theme.SetVisible(self, false)
        end
    end
    Theme.Paintable(card)

    -- The pause before it shows, counted on a control of its own (a hidden one gets no frames).
    local ticker = Group(parent)
    ticker:DisableHitTest()
    LayoutHelpers.SetDimensions(ticker, 1, 1)
    LayoutHelpers.AtLeftTopIn(ticker, parent, 0, 0)
    ticker:SetNeedsFrameUpdate(true)
    ticker.OnFrame = function(self, delta)
        if card.want and not card.shown and GetSystemTimeSeconds() - card.since >= kHoverDelay then
            card.shown = true
            local ok, err = pcall(card.Build, card, card.want, card.anchor)
            if not ok then
                WARN('LAUNCHER: the game card failed: ' .. tostring(err))
                Theme.SetVisible(card, false)
            end
        end
    end

    --- The game the mouse is over now (nil: none), and its tile.
    card.Want = function(self, item, cell)
        if item and self.want and self.want.key == item.key then
            return
        end
        self.want = item
        self.anchor = cell
        self.since = GetSystemTimeSeconds()
        self.shown = false
        Theme.SetVisible(self, false)
    end

    -- What the card shows of a game, to see when it changed.
    local function Facts(game)
        local facts = { game.title, game.state, tostring(game.map), tostring(game.players), tostring(game.maxPlayers),
            tostring(game.password), tostring(game.visibility), SimModsText(game) }
        for _, team in game.teams or {} do
            table.insert(facts, 'team ' .. team.team)
            for _, player in team.players do
                table.insert(facts, player.login .. ' ' .. tostring(player.rating))
            end
        end
        return table.concat(facts, '|')
    end

    --- The games listed now: a card that shows one of them follows it (a player came in), and goes with it.
    card.Follow = function(self, games)
        if not self.want then
            return
        end
        for _, game in games do
            if game.key == self.want.key then
                local changed = Facts(game) ~= Facts(self.want)
                self.want = game
                if self.shown and changed then
                    self.shown = false -- the ticker builds it again
                end
                return
            end
        end
        self:Want(nil)
    end

    card.Build = function(self, game, cell)
        if self.content then
            self.content:Destroy()
            self.content = false
        end
        local mods = SimMods(game)
        local empty = table.getn(game.teams or {}) == 0 and table.getn(mods) == 0
        if game.source == 'server' or empty or not cell then
            return
        end
        local content = Group(self)
        content:DisableHitTest()
        self.content = content
        local width = math.min(math.min(math.max(cell.Width(), Scale(560)), Scale(720)), parent.Width())
        local pad = Scale(16)
        local inner = width - 2 * pad
        content.Left:Set(function() return self.Left() + pad end)
        content.Top:Set(function() return self.Top() + pad end)
        content.Width:Set(inner)
        content.Height:Set(10)
        local y = 0
        local function At(control, x, top)
            control.Left:Set(function() return content.Left() + x end)
            control.Top:Set(function() return content.Top() + top end)
        end

        local title = Theme.Cell(content, 16, C.text, true)
        At(title, 0, 0)
        title.Right:Set(function() return content.Left() + inner end)
        title:SetText(game.title or '')
        local facts = Theme.Cell(content, 12, C.muted)
        At(facts, 0, Scale(22))
        facts.Right:Set(function() return content.Left() + inner end)
        local lobbyAge = OpenFor(game)
        facts:SetText(MapName(game.map) .. '  -  ' .. T('hosted by %s', game.host or '') ..
            ((game.state == 'open' and lobbyAge ~= '') and ('  -  ' .. T('open for %s', lobbyAge)) or ''))
        y = Scale(46)
        if game.password or game.visibility == 'friends' then
            local tags = {}
            if game.password then
                table.insert(tags, { T('Password'), C.bad })
            end
            if game.visibility == 'friends' then
                table.insert(tags, { T('Friends'), C.good })
            end
            local row = TagRow(content, 2)
            At(row, 0, y)
            row.Right:Set(function() return content.Left() + inner end)
            row:SetTags(tags)
            y = y + Scale(26)
        end

        -- The bar: each team's share of the rating, when two or more teams have ratings.
        local teams = TeamFigures(game)
        local rated, total = {}, 0
        for _, team in teams do
            if (tonumber(team.team) or 0) > 1 and team.total > 0 then
                table.insert(rated, team)
                total = total + team.total
            end
        end
        if table.getn(rated) >= 2 then
            local x = 0
            for i, team in rated do
                local share = team.total / total
                local segmentWidth = (i == table.getn(rated)) and (inner - x) or math.floor(inner * share)
                local segment = Theme.Rect(content, TeamColor(team.team))
                At(segment, x, y)
                segment.Width:Set(math.max(1, segmentWidth - (i < table.getn(rated) and Scale(2) or 0)))
                segment.Height:Set(Scale(18))
                local label = Theme.Text(content, string.format('%d%%', math.floor(share * 100 + 0.5)), 11, C.page, true)
                label.Left:Set(function() return segment.Left() + Scale(6) end)
                LayoutHelpers.AtVerticalCenterIn(label, segment)
                label.Depth:Set(function() return segment.Depth() + 1 end)
                x = x + segmentWidth
            end
            y = y + Scale(26)
        end

        -- The teams side by side, two to a band; with two teams "VS" between them.
        local gap = Scale(36)
        local columnWidth = math.floor((inner - gap) / 2)
        local function TeamColumn(team, x, top)
            local color = TeamColor(team.team)
            local head = Theme.Caption(content, TeamName(team.team), color)
            At(head, x, top)
            local figures = Theme.Text(content, '', 11, C.subtle)
            if team.rated > 0 then
                figures:SetText(T('Avg %d  -  Total %d', math.floor(team.total / team.rated + 0.5),
                    math.floor(team.total + 0.5)))
            end
            figures.Right:Set(function() return content.Left() + x + columnWidth end)
            figures.Top:Set(function() return content.Top() + top end)
            local line = Theme.Rect(content, C.line)
            At(line, x, top + Scale(16))
            line.Width:Set(columnWidth)
            line.Height:Set(1)
            local rowTop = top + Scale(22)
            for _, player in team.players do
                -- The closures below keep this row's place; rowTop itself moves on (Lua keeps the variable).
                local thisTop = rowTop
                local flagFile = FlagFile(player.country)
                if flagFile then
                    local flag = Bitmap(content, flagFile)
                    flag:DisableHitTest()
                    LayoutHelpers.SetDimensions(flag, 20, 14)
                    At(flag, x, rowTop + Scale(4))
                end
                local name = Theme.Text(content, player.login .. ((player.clan and player.clan ~= '') and
                    (' [' .. player.clan .. ']') or ''), 13, C.text)
                At(name, x + Scale(28), rowTop + Scale(2))
                if player.login == game.host then
                    local star = Theme.Icon(content, 'star', 13, C.gold, 2)
                    star.Left:Set(function() return name.Right() + Scale(6) end)
                    star.Top:Set(function() return name.Top() + Scale(2) end)
                end
                local rating = Theme.Text(content, player.rating and tostring(math.floor(player.rating + 0.5)) or '', 13,
                    C.muted)
                rating.Right:Set(function() return content.Left() + x + columnWidth end)
                rating.Top:Set(function() return content.Top() + thisTop + Scale(2) end)
                rowTop = rowTop + Scale(kHoverRow)
            end
            return rowTop
        end
        local i = 1
        while teams[i] do
            local left, right = teams[i], teams[i + 1]
            local bottom = TeamColumn(left, 0, y)
            if right then
                bottom = math.max(bottom, TeamColumn(right, columnWidth + gap, y))
                if table.getn(teams) == 2 and not IsObservers(right.team) then
                    local versus = Theme.Text(content, T('VS'), 13, C.subtle, true)
                    versus.Left:Set(function()
                        return content.Left() + columnWidth + math.floor((gap - versus.Width()) / 2)
                    end)
                    local bandTop = y
                    versus.Top:Set(function() return content.Top() + bandTop + Scale(40) end)
                end
            end
            y = bottom + Scale(12)
            i = i + 2
        end

        local open = math.max(0, (game.maxPlayers or 0) - Seats(game))
        if open > 0 then
            local note = Theme.Text(content, N(open, '%d open slot', '%d open slots'), 12, C.subtle)
            At(note, 0, y)
            y = y + Scale(20)
        end

        -- The sim mods, two to a line; one this computer doesn't have in the warning colour.
        if table.getn(mods) > 0 then
            y = y + Scale(8)
            local missing = 0
            for _, mod in mods do
                if mod.missing then
                    missing = missing + 1
                end
            end
            local head = Theme.Caption(content, N(table.getn(mods), '%d sim mod', '%d sim mods'), C.warn)
            At(head, 0, y)
            if missing > 0 then
                local note = Theme.Text(content, T('%d not on this computer', missing), 11, C.warn)
                note.Right:Set(function() return content.Left() + inner end)
                note.Top:Set(head.Top)
            end
            local line = Theme.Rect(content, C.line)
            At(line, 0, y + Scale(16))
            line.Width:Set(inner)
            line.Height:Set(1)
            y = y + Scale(22)
            local named = math.min(table.getn(mods), kHoverMods)
            for index = 1, named do
                local mod = mods[index]
                local left = math.mod(index, 2) == 1 and 0 or (columnWidth + gap)
                local name = Theme.Cell(content, 13, mod.missing and C.warn or C.text)
                if mod.icon then
                    local icon = Bitmap(content, mod.icon)
                    icon:DisableHitTest()
                    LayoutHelpers.SetDimensions(icon, 16, 16)
                    At(icon, left, y)
                end
                At(name, left + (mod.icon and Scale(20) or 0), y)
                name.Right:Set(function() return content.Left() + left + columnWidth end)
                name:SetText(mod.name)
                if math.mod(index, 2) == 0 or index == named then
                    y = y + Scale(20)
                end
            end
            if table.getn(mods) > named then
                local more = Theme.Text(content, T('+ %d more', table.getn(mods) - named), 12, C.subtle)
                At(more, 0, y)
                y = y + Scale(20)
            end
        end

        -- Under the tile when it fits, else over it; never past the list's sides.
        local height = y + 2 * pad
        self.Width:Set(width)
        self.Height:Set(height)
        local left = math.max(parent.Left(), math.min(cell.Left(), parent.Right() - width))
        local top = cell.Bottom() + Scale(8)
        if top + height > parent.Bottom() then
            top = math.max(parent.Top(), cell.Top() - Scale(8) - height)
        end
        self.Left:Set(left)
        self.Top:Set(top)
        self:DisableHitTest(true)
        Theme.SetVisible(self, true)
    end
    return card
end
