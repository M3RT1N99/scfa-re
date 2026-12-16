-- The launcher's Co-op page (Play > Co-op): FAF's co-op missions (/data/coopMission, grouped by /data/coopScenario's
-- campaigns), the chosen one's picture, story and fastest completions (/data/coopResult), Host this mission (a FAF
-- game on the coop featured mod with the mission's map), and the co-op games open now to join: who is in each and
-- which sim mods it runs, in a table, on the card under the mouse and in the details of the one chosen.

local LayoutHelpers = import('/lua/maui/layouthelpers.lua')
local Group = import('/lua/maui/group.lua').Group
local Bitmap = import('/lua/maui/bitmap.lua').Bitmap
local Theme = import('/scfa/modules/lua/ui/launcher/theme.lua')
local Widgets = import('/scfa/modules/lua/ui/launcher/widgets.lua')
local GameCards = import('/scfa/modules/lua/ui/launcher/gamecards.lua')
local C = Theme.Colors
local Scale = Theme.Scale

local kFactionNames = { uef = 'UEF', aeon = 'Aeon', cybran = 'Cybran', seraphim = 'Seraphim', nomads = 'Nomads' }

-- FAF's API answers (JSON:API): resources by type and id, relationships followed through `included`.
local function Store(doc)
    local store = {}
    local function Add(resource)
        if type(resource) == 'table' and resource.type and resource.id then
            store[resource.type .. ':' .. resource.id] = resource
        end
    end
    for _, resource in (doc and doc.data or {}) do
        Add(resource)
    end
    for _, resource in (doc and doc.included or {}) do
        Add(resource)
    end
    return store
end

local function Rel(store, resource, name)
    local link = resource and resource.relationships and resource.relationships[name]
    local data = link and link.data
    if type(data) ~= 'table' then
        return nil
    end
    if data.type then
        return store[data.type .. ':' .. data.id] or { id = data.id, type = data.type }
    end
    local list = {}
    for _, item in data do
        table.insert(list, store[item.type .. ':' .. item.id] or { id = item.id, type = item.type })
    end
    return list
end

local function Attr(resource, name)
    return resource and resource.attributes and resource.attributes[name]
end

--- Seconds from a number (or FAF's "PT12M34S" / "12:34:56").
local function Seconds(value)
    local seconds = tonumber(value)
    if not seconds and type(value) == 'string' then
        local _, _, h, m, s = string.find(value, '^(%d+):(%d+):(%d+)')
        if h then
            seconds = tonumber(h) * 3600 + tonumber(m) * 60 + tonumber(s)
        else
            local _, _, hh = string.find(value, '(%d+)H')
            local _, _, mm = string.find(value, '(%d+)M')
            local _, _, ss = string.find(value, '([%d%.]+)S')
            seconds = (tonumber(hh) or 0) * 3600 + (tonumber(mm) or 0) * 60 + math.floor(tonumber(ss) or 0)
        end
    end
    return math.floor(seconds or 0)
end

--- "12:34" or "1:02:03" from seconds.
local function Duration(seconds)
    if seconds >= 3600 then
        return string.format('%d:%02d:%02d', math.floor(seconds / 3600), math.mod(math.floor(seconds / 60), 60),
            math.mod(seconds, 60))
    end
    return string.format('%d:%02d', math.floor(seconds / 60), math.mod(seconds, 60))
end

--- Plain text from FAF's descriptions (some carry HTML tags).
local function Plain(text)
    text = string.gsub(tostring(text or ''), '<br%s*/?>', ' ')
    text = string.gsub(text, '<[^>]->', '')
    text = string.gsub(text, '&amp;', '&')
    return (string.gsub(text, '%s+', ' '))
end

function Build(launcher, page)
    local view = { missions = nil, results = {}, jobs = {}, thumbJobs = {}, tab = 'mission' }
    launcher.coopView = view
    local low = Theme.Low()

    local body = Group(page)
    body.Left:Set(page.Left)
    body.Right:Set(page.Right)
    body.Top:Set(page.Top) -- no page title of its own: the strip of tabs above says Co-op
    body.Bottom:Set(page.Bottom)
    Theme.SizeFromEdges(body)

    -- On the right the chosen mission, or the chosen game; on the left the missions over the games open now. A low
    -- window has room for one of the lists: the tabs, over them there, turn both sides.
    local side = Group(body)
    side.Right:Set(body.Right)
    side.Top:Set(body.Top)
    side.Bottom:Set(body.Bottom)
    side.Width:Set(low and Scale(340) or function()
        local room = LayoutHelpers.InvScaleNumber(body.Width())
        return Scale(room >= 1300 and 380 or (room >= 900 and 320 or 270))
    end)
    side.Left:Set(function() return side.Right() - side.Width() end)
    side.Height:Set(function() return side.Bottom() - side.Top() end)
    local listArea = Group(body)
    listArea.Left:Set(body.Left)
    listArea.Top:Set(body.Top)
    listArea.Bottom:Set(body.Bottom)
    listArea.Right:Set(function() return side.Left() - Scale(low and 12 or 24) end)
    Theme.SizeFromEdges(listArea)
    view.tabs = Widgets.Tabs(low and listArea or side, low and { { 'mission', 'Missions' }, { 'game', 'Open games' } } or
        { { 'mission', 'Mission' }, { 'game', 'Game' } }, function(key)
        view.tab = key
        view:Paint()
    end)

    -- The missions.
    local missionColumns = {
        { 'Mission', low and 0.56 or 0.46, function(item) return item.name end },
        { 'Campaign', low and 0.44 or 0.36, function(item) return item.campaign end, C.muted },
        { 'Faction', 0.18, function(item) return item.faction end, C.subtle },
    }
    if low then
        table.remove(missionColumns, 3) -- the details say it
    end
    view.list = Widgets.VirtualList(listArea, missionColumns, function(item, double)
        view.tab = 'mission'
        view:Choose(item)
        if double then
            view:Host()
        end
    end, { sort = 'coop_missions' })
    view.list.Left:Set(listArea.Left)
    view.list.Right:Set(listArea.Right)
    if low then
        view.list.Top:Set(function() return view.tabs.Bottom() + Scale(4) end)
        view.list.Bottom:Set(function() return listArea.Bottom() - Scale(20) end)
    else
        view.list.Top:Set(listArea.Top)
        view.list.Bottom:Set(function() return listArea.Top() + math.floor(listArea.Height() * 0.46) end)
    end
    Theme.SizeFromEdges(view.list)
    view.listNote = Theme.Paragraph(listArea, 13, C.subtle)
    view.listNote.Left:Set(listArea.Left)
    view.listNote.Right:Set(listArea.Right)
    view.listNote.Top:Set(function() return view.list.Top() + Scale(40) end)
    view.loader = Theme.Loader(listArea)
    LayoutHelpers.AtHorizontalCenterIn(view.loader, listArea)
    view.loader.Top:Set(function() return view.list.Top() + math.floor(view.list.Height() / 2) end)

    -- The games open now.
    local gamesCaption = Theme.Caption(listArea, 'Co-op games open now', C.accent)
    gamesCaption.Left:Set(listArea.Left)
    gamesCaption.Top:Set(function() return view.list.Bottom() + Scale(18) end)
    view.gamesCount = Theme.Text(listArea, '', 11, C.subtle)
    view.gamesCount.Left:Set(function() return gamesCaption.Right() + Scale(10) end)
    LayoutHelpers.AtVerticalCenterIn(view.gamesCount, gamesCaption)
    local gameColumns = {
        { 'Mission', low and 0.34 or 0.20, function(item) return GameCards.MapName(item.map) end, least = 100 },
        { 'Title', low and 0.28 or 0.18, function(item) return item.title end, C.muted, least = 110 },
        { 'Players', low and 0.15 or 0.08, function(item) return string.format('%d / %d', item.seats, item.maxPlayers) end,
            C.text, sort = function(item) return item.seats end },
        { 'Avg. rating', 0.10, function(item) return item.average and tostring(item.average) or '-' end, C.gold,
            sort = function(item) return item.average end },
        { 'Host', 0.11, function(item) return item.host end, C.muted, least = 70 },
        { 'Lifetime', 0.07, function(item) return GameCards.OpenFor(item) end, C.subtle,
            sort = function(item) return item.openSeconds end },
        { 'Access', low and 0.23 or 0.08, function(item)
            if item.password then
                return { 'Password', C.bad }
            elseif item.visibility == 'friends' then
                return { 'Friends', C.good }
            end
            return nil
        end, kind = 'badge' },
        { 'Mods', 0.18, function(item)
            local count = table.getn(item.mods or {})
            return count > 1 and (count .. ': ' .. item.modsText) or item.modsText
        end, C.warn, sort = function(item) return item.modsText end, least = 80 },
    }
    if low then -- the rest is in the details
        table.remove(gameColumns, 8)
        for _ = 1, 3 do
            table.remove(gameColumns, 4)
        end
    end
    view.games = Widgets.VirtualList(listArea, gameColumns, function(item, double)
        view.gameKey = item.key
        view.tab = 'game'
        launcher.lastError = false
        local mission = GameCards.MissionOf(item.map)
        if mission then
            view:Choose(mission)
        else
            view:Paint()
        end
        if double then
            launcher:JoinGame(item)
        end
    end, {
        sort = 'coop_games',
        onHover = not low and function(item, row) -- the details beside the list show it
            view.hover:Want(item, row)
        end or nil,
    })
    view.games.Left:Set(listArea.Left)
    view.games.Right:Set(listArea.Right)
    view.games.Top:Set(low and view.list.Top or function() return gamesCaption.Bottom() + Scale(8) end)
    view.games.Bottom:Set(low and view.list.Bottom or function() return listArea.Bottom() - Scale(26) end)
    Theme.SizeFromEdges(view.games)
    view.gamesNote = Theme.Text(listArea, '', 13, C.subtle)
    view.gamesNote.Left:Set(function() return listArea.Left() + Scale(10) end)
    view.gamesNote.Top:Set(function() return view.games.Top() + Scale(36) end)
    view.status = Theme.Cell(listArea, 12, C.muted)
    view.status.Left:Set(listArea.Left)
    view.status.Right:Set(listArea.Right)
    view.status.Bottom:Set(function() return listArea.Bottom() - Scale(2) end)
    view.hover = GameCards.HoverCard(body, launcher)

    -- The chosen mission and the chosen game, a tab each.
    if low then
        view.tabs.Left:Set(listArea.Left)
        view.tabs.Right:Set(listArea.Right)
        view.tabs.Top:Set(listArea.Top)
    else
        view.tabs.Left:Set(side.Left)
        view.tabs.Right:Set(side.Right)
        view.tabs.Top:Set(function() return side.Top() - Scale(12) end)
    end
    view.gamePanel = GameCards.DetailsPanel(side, launcher, {
        hint = 'Pick an open game to see its players.',
        joinHint = Theme.Clicks('Or double-click it in the list.'),
        onJoin = function()
            if view.game then
                launcher:JoinGame(view.game)
            end
        end,
    })
    local detail = Theme.Panel(side, C.panel, C.line)
    Theme.Brackets(detail, C.accent)
    view.missionPanel = detail
    for _, loopPanel in { view.gamePanel, detail } do
        local panel = loopPanel
        panel.Left:Set(side.Left)
        panel.Right:Set(side.Right)
        panel.Top:Set(low and side.Top or function() return view.tabs.Bottom() + Scale(4) end)
        panel.Bottom:Set(side.Bottom)
        Theme.SizeFromEdges(panel)
    end
    Theme.SetVisible(view.gamePanel, false)

    local function Inside(control, gap)
        control.Left:Set(function() return detail.Left() + Scale(gap or 20) end)
        control.Right:Set(function() return detail.Right() - Scale(gap or 20) end)
    end
    -- The picture is square (FAF's mission thumbnails are): smaller on a short screen. In a low window the name, the
    -- facts and Host stand beside it, the story and the completions under it.
    view.picture = Theme.Panel(detail, 'ff08121a', C.line)
    view.picture.Width:Set(low and Scale(82) or function() return math.min(Scale(170), math.floor(detail.Height() * 0.22)) end)
    view.picture.Height:Set(view.picture.Width)
    view.picture.Left:Set(function()
        return detail.Left() + (low and Scale(14) or math.floor((detail.Width() - view.picture.Width()) / 2))
    end)
    LayoutHelpers.AtTopIn(view.picture, detail, low and 14 or 20)
    view.pictureMap = Bitmap(view.picture)
    view.pictureMap:DisableHitTest()
    LayoutHelpers.FillParentFixedBorder(view.pictureMap, view.picture, 1)
    view.pictureMap.Depth:Set(function() return view.picture.Depth() + 2 end)
    view.placeholder = Theme.Icon(view.picture, 'maps', 40, C.subtle, 1.5)
    LayoutHelpers.AtCenterIn(view.placeholder, view.picture)
    view.name = Theme.Cell(detail, low and 15 or 18, C.text, true)
    view.facts = Theme.Cell(detail, 12, C.muted)
    view.facts.Top:Set(function() return view.name.Bottom() + Scale(low and 2 or 4) end)
    view.story = Theme.Paragraph(detail, 13, C.muted)
    Inside(view.story, low and 14 or 20)
    view.hostButton = Theme.Button(detail, 'Host this mission', function() view:Host() end, 'primary',
        { icon = 'plus', height = low and 36 or 40 })
    view.hostButton.Width:Set(function() return view.hostButton.Right() - view.hostButton.Left() end)
    if low then
        for _, control in { view.name, view.facts, view.hostButton } do
            control.Left:Set(function() return view.picture.Right() + Scale(12) end)
            control.Right:Set(function() return detail.Right() - Scale(14) end)
        end
        view.name.Top:Set(view.picture.Top)
        view.hostButton.Bottom:Set(view.picture.Bottom)
        view.story.Top:Set(function() return view.picture.Bottom() + Scale(8) end)
    else
        Inside(view.name)
        view.name.Top:Set(function() return view.picture.Bottom() + Scale(14) end)
        Inside(view.facts)
        view.story.Top:Set(function() return view.facts.Bottom() + Scale(10) end)
        Inside(view.hostButton)
        LayoutHelpers.AtBottomIn(view.hostButton, detail, 18)
    end
    --- Where the story and the completions end: over Host, in a low window at the panel's foot.
    local function Foot()
        return low and detail.Bottom() - Scale(2) or view.hostButton.Top()
    end

    -- The fastest completions under the story, in what room it leaves.
    view.timesCaption = Theme.Caption(detail, 'Fastest completions', C.accent)
    view.timesCaption.Left:Set(view.story.Left)
    view.timesCaption.Top:Set(function() return view.story.Bottom() + Scale(low and 8 or 16) end)
    view.times = Widgets.VirtualList(detail, {
        { 'Time', 0.22, function(item) return item.time end, C.gold, sort = function(item) return item.seconds end },
        { 'Players', 0.50, function(item) return item.players end },
        { 'Secondary', 0.28, function(item) return item.secondary end, C.muted },
    }, function(item) end, low and { rowHeight = 24 } or nil)
    Inside(view.times, low and 14 or 20)
    view.times.Top:Set(function() return view.timesCaption.Bottom() + Scale(low and 0 or 6) end)
    view.times.Bottom:Set(function() return Foot() - Scale(12) end)
    Theme.SizeFromEdges(view.times)

    ----------------------------------------------------------------------------------------------------------------

    local function Ask(key, path, query, done)
        if not rawget(_G, 'FafLibrary_Api') then
            view.failure = 'This build has no FAF API access.'
            return
        end
        local id, why = FafLibrary_Api(path, query)
        if not id then
            view.failure = tostring(why)
            return
        end
        view.jobs[key] = { id = id, done = done }
    end

    function view:Load()
        self.loading = true
        Ask('missions', '/data/coopScenario', { include = 'maps', sort = 'order', ['page[size]'] = '1000' }, function(doc)
            local store = Store(doc)
            local missions = {}
            for _, scenario in (doc.data or {}) do
                local faction = kFactionNames[string.lower(tostring(Attr(scenario, 'faction') or ''))] or ''
                for _, mission in (Rel(store, scenario, 'maps') or {}) do
                    if mission.attributes then
                        table.insert(missions, {
                            key = mission.id, id = mission.id, name = Attr(mission, 'name') or '?',
                            campaign = Attr(scenario, 'name') or '', faction = faction,
                            scenarioOrder = Attr(scenario, 'order') or 0, order = Attr(mission, 'order') or 0,
                            story = Plain(Attr(mission, 'description')),
                            folder = Attr(mission, 'mapFolderName') or Attr(mission, 'folderName') or '',
                            thumbnail = Attr(mission, 'thumbnailUrlLarge') or Attr(mission, 'thumbnailUrlSmall'),
                            version = Attr(mission, 'version'),
                        })
                    end
                end
            end
            table.sort(missions, function(a, b)
                if a.scenarioOrder ~= b.scenarioOrder then
                    return a.scenarioOrder < b.scenarioOrder
                end
                return a.order < b.order
            end)
            view.missions = missions
            GameCards.SetMissions(missions)
            if not view.chosen and missions[1] then
                view:Choose(missions[1])
            end
        end)
    end

    function view:Choose(mission)
        self.chosen = mission
        self.list.selectedKey = mission.key
        if not self.results[mission.id] and not self.jobs['results' .. mission.id] then
            local id = mission.id
            Ask('results' .. id, '/data/coopResult', { filter = 'mission==' .. id, sort = 'duration',
                ['page[size]'] = '20', include = 'game.playerStats.player' }, function(doc)
                local store = Store(doc)
                local rows = {}
                for index, result in (doc.data or {}) do
                    local names = {}
                    local game = Rel(store, result, 'game')
                    for _, stats in (game and Rel(store, game, 'playerStats') or {}) do
                        local player = Rel(store, stats, 'player')
                        if player and Attr(player, 'login') then
                            table.insert(names, Attr(player, 'login'))
                        end
                    end
                    local seconds = Seconds(Attr(result, 'duration'))
                    table.insert(rows, { key = result.id, time = Duration(seconds), seconds = seconds,
                        players = table.getn(names) > 0 and table.concat(names, ', ') or
                            (tostring(Attr(result, 'playerCount') or '?') .. ' players'),
                        secondary = Attr(result, 'secondaryObjectives') and 'all' or '' })
                end
                view.results[id] = rows
            end)
        end
        self:Paint()
    end

    function view:Host()
        local mission = self.chosen
        if not mission or mission.folder == '' then
            return
        end
        local ok, why = launcher:HostRequest({ title = mission.name, map = mission.folder, mod = 'coop',
            visibility = 'public' })
        self.statusText = ok and ('Hosting ' .. mission.name .. '...') or tostring(why)
        self.statusColor = ok and C.accent or C.bad
        LOG('LAUNCHER: co-op: host ' .. mission.name .. ' (' .. mission.folder .. '): ' .. tostring(ok) ..
            (ok and '' or (', ' .. tostring(why))))
        self:Paint()
    end

    function view:Poll()
        for key, job in self.jobs do
            local state = FafLibrary_Job(job.id)
            if not state or state.state ~= 'working' then
                self.jobs[key] = nil
                if state and state.state == 'done' then
                    local ok, err = pcall(job.done, state.data or {})
                    if not ok then
                        WARN('LAUNCHER: co-op: reading ' .. key .. ' failed: ' .. tostring(err))
                    end
                else
                    self.failure = (state and state.message ~= '' and state.message) or 'FAF\'s API didn\'t answer.'
                end
                self.loading = false
                break -- a finished job may start another; the next refresh takes the rest
            end
        end
    end

    function view:Paint()
        local mission = self.chosen
        Theme.SetVisible(self.loader, self.missions == nil and not self.failure)
        local note = ''
        if self.failure and not self.missions then
            note = 'The missions didn\'t load: ' .. self.failure
        elseif self.missions and table.getn(self.missions) == 0 then
            note = 'FAF lists no co-op missions.'
        end
        self.listNote:SetText(note, self.failure and C.bad or C.subtle)
        if self.missions and self.list.items ~= self.missions then
            self.list:SetItems(self.missions)
        end
        self.list:Paint()
        if low then
            Theme.SetVisible(self.list, self.tab == 'mission')
            Theme.SetVisible(self.listNote, self.tab == 'mission')
            Theme.SetVisible(self.loader, self.tab == 'mission' and self.missions == nil and not self.failure)
            Theme.SetVisible(self.games, self.tab == 'game')
            Theme.SetVisible(self.gamesNote, self.tab == 'game')
            Theme.SetVisible(gamesCaption, false)
            Theme.SetVisible(self.gamesCount, false)
        end
        Theme.SetVisible(self.missionPanel, self.tab == 'mission')
        Theme.SetVisible(self.gamePanel, self.tab == 'game')
        Theme.SetText(self.name, mission and mission.name or '')
        Theme.SetText(self.facts, mission and ((mission.campaign ~= '' and mission.campaign or 'Co-op') ..
            (mission.faction ~= '' and ('  -  ' .. mission.faction) or '') .. (mission.version and ('  -  v' ..
            mission.version) or '')) or '')
        -- The story takes the lines that leave the completions a few rows; on a short screen the completions go, then
        -- the story.
        local room = Foot() - self.story.Top()
        local showTimes = room >= Scale(130 + 2 * 17)
        local lines = math.max(0, math.floor((room - Scale(showTimes and 130 or 12)) / Scale(17)))
        Theme.SetVisible(self.timesCaption, showTimes)
        Theme.SetVisible(self.times, showTimes)
        if self.storyFor ~= mission or self.storyLines ~= lines then
            self.storyFor = mission
            self.storyLines = lines
            self.story.maxLines = lines
            self.story:SetText(mission and lines > 0 and mission.story or '', C.muted)
        end
        -- The mission's picture from FAF's content server: downloaded once, readable after the download is mounted.
        local picture = nil
        if mission and mission.thumbnail and rawget(_G, 'FafLibrary_Thumbnail') then
            local path, job = FafLibrary_Thumbnail(mission.thumbnail)
            picture = path
            if not path and job and job > 0 and not self.thumbJobs[job] then
                self.thumbJobs[job] = true
            elseif not path and job == 0 then
                self.mountWanted = true
            end
        end
        for job in self.thumbJobs do
            local state = FafLibrary_Job(job)
            if not state or state.state ~= 'working' then
                self.thumbJobs[job] = nil
                self.mountWanted = true
            end
        end
        if self.mountWanted and not next(self.thumbJobs) then
            self.mountWanted = false
            FafLibrary_MountThumbnails()
        end
        if picture and self.shownPicture ~= picture then
            self.shownPicture = picture
            self.pictureMap:SetTexture(picture)
        end
        Theme.SetVisible(self.pictureMap, picture ~= nil)
        Theme.SetVisible(self.placeholder, picture == nil)
        local results = mission and self.results[mission.id]
        self.times:SetItems(results or {})
        -- The co-op games FAF's lobby lists as open now: the ones to join first, then the newest.
        local status = launcher.lastStatus or {}
        local games, players = {}, 0
        self.game = nil
        for _, game in (rawget(_G, 'FafOnline_Games') and FafOnline_Games() or {}) do
            if game.featuredMod == 'coop' and game.state == 'open' then
                game.source = 'faf'
                game.key = 'faf:' .. game.uid
                game.color = GameCards.WhyNotJoinable(game, status) and C.muted or nil
                local _, average = GameCards.TeamFigures(game)
                game.average = average
                game.modsText = GameCards.SimModsText(game)
                game.seats = GameCards.Seats(game)
                players = players + game.seats
                if game.key == self.gameKey then
                    self.game = game
                end
                table.insert(games, game)
            end
        end
        table.sort(games, function(a, b)
            if (a.color == nil) ~= (b.color == nil) then
                return a.color == nil
            elseif a.openSeconds ~= b.openSeconds then
                return a.openSeconds ~= nil and (b.openSeconds == nil or a.openSeconds < b.openSeconds)
            end
            return a.uid < b.uid
        end)
        self.games.selectedKey = self.game and self.gameKey or false
        self.games:SetItems(games)
        self.hover:Follow(games)
        local count = table.getn(games)
        self.tabs:Set(self.tab, low and { mission = self.missions and table.getn(self.missions), game = count } or {})
        Theme.SetText(self.gamesCount, count == 0 and '' or string.format('%d %s, %d %s  -  %s', count,
            count == 1 and 'game' or 'games', players, players == 1 and 'player' or 'players',
            Theme.Clicks('double-click to join')))
        Theme.SetText(self.gamesNote, count > 0 and '' or (status.lobby == 'signedin' and
            'No open co-op game right now. Host a mission.' or 'Connect to FAF on Custom games to see the open games.'))
        if self.tab == 'game' then
            self.gamePanel:ShowGame(self.game, status, self.gameKey and 'That game has started or closed.' or nil)
        end
        self.hostButton:SetEnabled(mission ~= nil and status.lobby == 'signedin')
        -- What is going on: a game starting, why a join or a host didn't go.
        local line, color = self.statusText or '', self.statusColor or C.muted
        if status.match == 'preparing' or status.match == 'running' then
            line, color = status.matchMessage ~= '' and status.matchMessage or 'Starting the game', C.accent
        elseif status.match == 'failed' and (status.matchMessage or '') ~= '' then
            line, color = status.matchMessage, C.bad
        elseif launcher.lastError then
            line, color = launcher.lastError, C.bad
        elseif status.lobby ~= 'signedin' and count > 0 then
            line, color = 'The connection to FAF broke off: this list is from before.', C.bad
        end
        Theme.SetText(self.status, line)
        Theme.SetColor(self.status, color)
        Theme.SetText(self.timesCaption, string.upper('Fastest completions') ..
            (results and ('  -  ' .. table.getn(results)) or ''))
    end

    --- Reads the missions, once, whichever page asks first.
    function view:WantMissions()
        if not self.missions and not self.loading and not self.failure then
            self:Load()
        end
        if not self.missions then
            self:Poll()
        end
    end

    function view:Refresh()
        self:WantMissions()
        self:Poll()
        self:Paint()
    end

    return view
end
