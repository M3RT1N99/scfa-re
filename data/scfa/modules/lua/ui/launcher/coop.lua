-- The launcher's Campaign page (Play > Campaign), for playing alone and with others: every campaign with its missions
-- (campaigns.lua: FAF's /data/coopScenario, the game's own operations, the films and the tutorial) and what the player
-- has won; the chosen mission's picture, story, briefing and best times (/data/coopResult), Host this mission (a FAF game
-- on the coop featured mod with the mission's map) or Play alone; and the co-op games open now to join: who is in each
-- and which sim mods it runs, in a table, on the card under the mouse and in the details of the one chosen.
-- A wide window has three columns (the missions; the chosen one over the open games; how to play it over its best
-- times), a narrower one two, and a low one, as a phone's, one list at a time.

local LayoutHelpers = import('/lua/maui/layouthelpers.lua')
local Group = import('/lua/maui/group.lua').Group
local Bitmap = import('/lua/maui/bitmap.lua').Bitmap
local UIUtil = import('/lua/ui/uiutil.lua')
local Theme = import('/scfa/modules/lua/ui/launcher/theme.lua')
local Lang = import('/scfa/modules/lua/ui/launcher/lang.lua')
local T = Lang.T
local N = Lang.N
local Mark = Lang.Mark
local Widgets = import('/scfa/modules/lua/ui/launcher/widgets.lua')
local GameCards = import('/scfa/modules/lua/ui/launcher/gamecards.lua')
local Campaigns = import('/scfa/modules/lua/ui/launcher/campaigns.lua')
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

--- The mission's planet as a hologram, `px` pixels square, in its faction's light: the globe in lines of light, its
--- lands a faint wash placed by the mission's name, an orbit and the landing zone. A texture path, or nil when this
--- build can't draw SVG. Added in our engine implementation.
local holograms = {}
function PlanetHologram(mission, px)
    if not rawget(_G, 'ScfaUi_Svg') or not mission or px < 16 then
        return nil
    end
    local skin = string.lower(mission.faction or '')
    local id = (mission.folder or mission.name or '') .. '|' .. skin .. '|' .. px
    if holograms[id] ~= nil then
        return holograms[id] or nil
    end
    local palette = import('/scfa/modules/lua/ui/remaster/vector.lua').Palette(skin)
    local glow, core = '#' .. palette.glow, '#' .. palette.core
    local name = mission.name or ''
    local seed = 17
    for i = 1, string.len(name) do
        seed = math.mod(seed * 31 + string.byte(name, i), 9973)
    end
    local function Next()
        seed = math.mod(seed * 1103 + 4271, 9973)
        return seed / 9973
    end
    local function F(value)
        return string.format('%.1f', value)
    end
    local c, r = px / 2, px * 0.3
    local C2 = F(c) .. '" cy="' .. F(c)
    local tilt = 'rotate(-18 ' .. F(c) .. ' ' .. F(c) .. ')'
    local s = {
        '<svg xmlns="http://www.w3.org/2000/svg" width="' .. px .. '" height="' .. px .. '">',
        '<clipPath id="globe"><circle cx="' .. C2 .. '" r="' .. F(r) .. '"/></clipPath>',
        '<circle cx="' .. C2 .. '" r="' .. F(r * 1.08) .. '" fill="' .. glow .. '" opacity="0.2" style="filter: blur(' ..
            F(px * 0.03) .. ')"/>',
        -- the orbit: all of it under the globe, which hides the far side; the near half again over it, below
        '<ellipse cx="' .. C2 .. '" rx="' .. F(r * 1.45) .. '" ry="' .. F(r * 0.32) .. '" transform="' .. tilt ..
            '" fill="none" stroke="' .. glow .. '" stroke-dasharray="2 6" opacity="0.6"/>',
        '<circle cx="' .. C2 .. '" r="' .. F(r) .. '" fill="#020507" opacity="0.85"/>',
        '<g clip-path="url(#globe)"><circle cx="' .. F(c - r * 0.25) .. '" cy="' .. F(c - r * 0.3) .. '" r="' ..
            F(r * 0.75) .. '" fill="' .. glow .. '" opacity="0.14" style="filter: blur(' .. F(r * 0.3) .. ')"/>',
        '<g transform="' .. tilt .. '" fill="none" stroke="' .. glow .. '" stroke-width="1" opacity="0.55">',
    }
    -- the parallels, then the meridians
    for k = -3, 3 do
        local dy = k * r / 4
        local rx = r * math.sqrt(1 - (dy / r) * (dy / r))
        table.insert(s, '<ellipse cx="' .. F(c) .. '" cy="' .. F(c + dy) .. '" rx="' .. F(rx) .. '" ry="' ..
            F(rx * 0.18) .. '"/>')
    end
    for k = 0, 5 do
        table.insert(s, '<ellipse cx="' .. C2 .. '" rx="' .. F(math.max(0.5, r * math.abs(math.cos(k * math.pi / 6)))) ..
            '" ry="' .. F(r) .. '"/>')
    end
    table.insert(s, '</g><g fill="' .. glow .. '" opacity="0.22">')
    -- the lands: four washes the mission's name places
    for _ = 1, 4 do
        local x, y = c + (Next() - 0.5) * 1.3 * r, c + (Next() - 0.5) * 1.3 * r
        table.insert(s, '<ellipse cx="' .. F(x) .. '" cy="' .. F(y) .. '" rx="' .. F((0.25 + Next() * 0.3) * r) ..
            '" ry="' .. F((0.12 + Next() * 0.18) * r) .. '" transform="rotate(' .. F(Next() * 80 - 40) .. ' ' .. F(x) ..
            ' ' .. F(y) .. ')"/>')
    end
    table.insert(s, '</g></g>')
    table.insert(s, '<circle cx="' .. C2 .. '" r="' .. F(r) .. '" fill="none" stroke="' .. core ..
        '" stroke-width="1.4" opacity="0.8"/>')
    table.insert(s, '<path d="M' .. F(c - r * 1.45) .. ' ' .. F(c) .. ' A' .. F(r * 1.45) .. ' ' .. F(r * 0.32) ..
        ' 0 0 0 ' .. F(c + r * 1.45) .. ' ' .. F(c) .. '" transform="' .. tilt .. '" fill="none" stroke="' .. glow ..
        '" stroke-dasharray="2 6" opacity="0.6"/>')
    -- the landing zone, on the lit side
    local lx, ly = c + r * (0.1 + Next() * 0.35), c + r * (Next() * 0.5 - 0.2)
    local mark = math.max(3, px * 0.04)
    table.insert(s, '<circle cx="' .. F(lx) .. '" cy="' .. F(ly) .. '" r="' .. F(mark) .. '" fill="none" stroke="' ..
        core .. '" stroke-width="1.6"/><circle cx="' .. F(lx) .. '" cy="' .. F(ly) .. '" r="' .. F(mark * 0.35) ..
        '" fill="' .. core .. '"/></svg>')
    local texture = ScfaUi_Svg(px, px, { table.concat(s, '') })
    holograms[id] = texture or false
    return texture
end

--- A mission's map from FAF's content server: the mission's own download, else the map vault's by folder name
--- (FAF's vault lists no co-op maps, so that is only for a mission without one). Installed where the game sees it
--- at once; then the mission is hosted. The page's refresh shows how far it got.
function FetchMap(view, mission, after)
    local verb = after and 'start' or 'host'
    local function Say(text, bad)
        view.statusText = text
        view.statusColor = bad and C.bad or C.accent
    end
    if not rawget(_G, 'FafLibrary_InstallMap') or not rawget(_G, 'FafLibrary_Job') then
        Say(after and T("Can't start %s: its map %s isn't on this computer, and this build can't download maps.",
            mission.name, mission.folder) or T("Can't host %s: its map %s isn't on this computer, and this build " ..
            "can't download maps.", mission.name, mission.folder), true)
        return
    end
    local function Wait(id, downloading)
        local state = FafLibrary_Job(id)
        while state and state.state == 'working' do
            if downloading and state.total and state.total > 0 then
                Say(T('Downloading the map of %s... %d %%', mission.name,
                    math.floor((state.received or 0) * 100 / state.total)))
            end
            WaitSeconds(0.25)
            state = FafLibrary_Job(id)
        end
        return state
    end
    view.mapFetch = mission
    Say(T('Downloading the map of %s...', mission.name))
    LOG('LAUNCHER: co-op: ' .. mission.name .. ' needs the map ' .. mission.folder .. '; downloading it')
    ForkThread(function()
        local url, failure = mission.mapUrl, nil
        if (url or '') == '' then
            local id, why = nil, T('this build has no FAF API access')
            if rawget(_G, 'FafLibrary_Api') then
                id, why = FafLibrary_Api('/data/mapVersion',
                    { filter = 'folderName=="' .. mission.folder .. '"', ['page[size]'] = '1' })
            end
            if not id then
                failure = T("FAF's map vault can't be asked: %s", tostring(why))
            else
                local state = Wait(id, false)
                local found = state and state.state == 'done' and state.data and state.data.data
                local version = type(found) == 'table' and found[1]
                url = version and version.attributes and version.attributes.downloadUrl
                if not (state and state.state == 'done') then
                    failure = T("FAF's map vault didn't answer: %s", tostring(state and state.message or T('no answer')))
                elseif not url then
                    failure = T('FAF has no download of the map %s', mission.folder)
                end
            end
        end
        if not failure then
            -- Among the player's maps, not in the app's cache (no forGame): they picked the mission, and it can be
            -- played again without a network.
            local install, err = FafLibrary_InstallMap({ url = url, name = mission.folder })
            local state = install and Wait(install, true)
            if not install or not state or state.state ~= 'done' then
                local why = err or (state and state.message)
                failure = T("the map %s didn't download: %s", mission.folder,
                    (why and why ~= '') and tostring(why) or T("no answer from FAF's content server"))
            end
        end
        Widgets.ForgetScenario(mission.folder)
        if not failure and not Widgets.LocalScenario(mission.folder) then
            failure = T("the map %s downloaded, but the game can't read it", mission.folder)
        end
        view.mapFetch = nil
        local launcher = import('/scfa/modules/lua/ui/launcher/launcher.lua').Current()
        if not launcher or launcher.coopView ~= view then
            return -- the menus were built anew meanwhile, as on another featured mod's files: the map stays
        end
        if failure then
            WARN('LAUNCHER: co-op: ' .. failure)
            Say(after and T("Can't start %s: %s.", mission.name, failure) or T("Can't host %s: %s.", mission.name, failure),
                true)
            return
        end
        LOG('LAUNCHER: co-op: installed the map ' .. mission.folder)
        -- A game joined or started while the map came: the map stays, the mission isn't hosted over it.
        local status = rawget(_G, 'FafOnline_Status') and FafOnline_Status() or {}
        if status.match == 'preparing' or status.match == 'running' then
            Say(after and T('The map of %s is installed; not started, as a game started meanwhile.', mission.name) or
                T('The map of %s is installed; not hosted, as a game started meanwhile.', mission.name), true)
            return
        end
        if after then
            after(mission)
        else
            view:HostNow(mission)
        end
    end)
end

--- Stands Play alone and Host side by side at the bottom of `detail`, whose bottom edge Host is on already: each as wide
--- as its label asks, the rest shared evenly while Host keeps the room its inner frame takes. Labels too long for that on
--- a small screen, as the Russian ones, put Play alone over Host, both the whole width.
function PlaceActions(detail, alone, host)
    local function Content(button) return button.icon.Width() + Scale(8) + button.text.Width() end
    local function Spare() return detail.Width() - Scale(48) - Content(alone) - Content(host) end
    -- At least 8 units beside Play alone's label and 18 beside Host's.
    local function SideBySide() return Spare() >= Scale(52) end
    local function Left() return detail.Left() + Scale(20) end
    local function Right() return detail.Right() - Scale(20) end
    alone.Left:Set(Left)
    alone.Right:Set(function()
        return SideBySide() and Left() + Content(alone) +
            math.max(Scale(16), math.min(math.floor(Spare() / 2), Spare() - Scale(40))) or Right()
    end)
    alone.Top:Set(function() return SideBySide() and host.Top() or host.Top() - Scale(8) - alone.Height() end)
    alone.stacked = function() return not SideBySide() end
    host.Left:Set(function() return SideBySide() and alone.Right() + Scale(8) or Left() end)
    host.Right:Set(Right)
end

--- The campaigns and their missions as rows: a heading folds its campaign, a mission shows its picture (or its number),
--- what the player has won there and how many games of it are open. `opts`: rowHeight, OnPick(item, double),
--- OnFold(group), Note(item) (text, colour), Live(item) (open games), Picture(item) (a texture or nil).
local function MissionList(parent, opts)
    local list = Group(parent, 'campaign missions')
    list.rows, list.items = {}, {}
    list.selectedKey = false
    local rowHeight = opts.rowHeight
    local body = Group(list)
    body.Left:Set(list.Left)
    body.Right:Set(function() return list.Right() - Scale(10) end)
    body.Top:Set(list.Top)
    body.Bottom:Set(list.Bottom)
    Theme.SizeFromEdges(body)
    body:SetClip(true)
    local content = Widgets.ScrollContent(body)
    local small = rowHeight < 46

    local function PaintRow(row)
        local item = row.item
        local group = item and item.kind == 'group'
        local chosen = item and not group and item.key == list.selectedKey
        Theme.SetVisible(row.plate, item ~= nil and not group)
        Theme.SetVisible(row.sign, group or false)
        if not item then
            for _, text in { row.title, row.note, row.head, row.count, row.live, row.number } do
                Theme.SetText(text, '')
            end
            Theme.SetVisible(row.frame, false)
            Theme.SetVisible(row.mark, false)
            row.picture:ShowPath(nil)
            return
        end
        Theme.SetText(row.head, group and item.group.name or '')
        Theme.SetColor(row.head, (row.over or item.open) and C.accent or C.text)
        Theme.SetText(row.count, group and not item.group.films and T('%d of %d', item.won, item.count) or '')
        Theme.SetColor(row.count, (item.won or 0) > 0 and C.good or C.subtle)
        if group then
            row.sign:SetIcon(item.open and 'chevronDown' or 'chevronRight', (row.over or item.open) and C.accent or C.muted)
        else
            row.plate:SetColors(chosen and C.selected or (row.over and Theme.HoverOn(C.field) or C.field),
                chosen and C.accent or C.line)
        end
        local mission = item.kind == 'mission'
        Theme.SetText(row.title, group and '' or (mission and (item.number .. '. ' .. item.name) or item.name))
        Theme.SetColor(row.title, item.locked and C.subtle or C.text)
        local note, color = '', C.subtle
        if not group then
            note, color = opts.Note(item)
        end
        Theme.SetText(row.note, note)
        Theme.SetColor(row.note, color or C.subtle)
        local live = mission and opts.Live(item) or 0
        Theme.SetText(row.live, live > 0 and tostring(live) or '')
        local picture = mission and opts.Picture(item) or nil
        row.picture:ShowPath(picture)
        Theme.SetVisible(row.frame, not group)
        Theme.SetText(row.number, mission and not picture and tostring(item.number) or '')
        Theme.SetVisible(row.mark, not group and not mission)
        if not group and not mission then
            row.mark:SetIcon(item.locked and 'lock' or (item.kind == 'tutorial' and 'star' or item.kind == 'load' and 'folder' or 'play'),
                item.locked and C.subtle or C.accent)
        end
    end

    local function MakeRow(index)
        local row = Group(content)
        row.Left:Set(content.Left)
        row.Right:Set(content.Right)
        row.Top:Set(function() return content.Top() + (index - 1) * Scale(rowHeight) end)
        LayoutHelpers.SetHeight(row, rowHeight)
        row.Width:Set(function() return row.Right() - row.Left() end)
        row.plate = Theme.Panel(row, C.field, C.line, 'row')
        row.plate.Left:Set(row.Left)
        row.plate.Right:Set(row.Right)
        row.plate.Top:Set(row.Top)
        row.plate.Bottom:Set(function() return row.Bottom() - Scale(4) end)
        Theme.SizeFromEdges(row.plate)
        local face = Group(row) -- the row without the gap under it
        face:DisableHitTest()
        LayoutHelpers.FillParent(face, row.plate)
        local function Over() return row.Depth() + 3 end
        local side = rowHeight - 14
        row.frame = Theme.Panel(face, C.field, C.line, 'box')
        LayoutHelpers.SetDimensions(row.frame, side, side)
        LayoutHelpers.AtLeftIn(row.frame, face, 5)
        LayoutHelpers.AtVerticalCenterIn(row.frame, face)
        row.frame.Depth:Set(function() return row.Depth() + 2 end)
        row.picture = Widgets.Thumbnail(row.frame, side - 2, function() return row.frame.Left() + 1 end)
        row.number = Theme.Text(row.frame, '', 15, C.accent, true)
        LayoutHelpers.AtCenterIn(row.number, row.frame)
        row.number.Depth:Set(Over)
        row.mark = Theme.Icon(row.frame, 'play', 16, C.accent)
        LayoutHelpers.AtCenterIn(row.mark, row.frame)
        row.mark.Depth:Set(Over)
        row.live = Theme.Text(face, '', 12, C.accent, true)
        LayoutHelpers.AtRightIn(row.live, face, 10)
        LayoutHelpers.AtVerticalCenterIn(row.live, face)
        row.live.Depth:Set(Over)
        row.title = Theme.Cell(face, small and 12 or 13, C.text, true)
        row.note = Theme.Cell(face, 11, C.subtle)
        for text, down in { [row.title] = small and 4 or 6, [row.note] = small and 20 or 24 } do
            text.Left:Set(function() return row.frame.Right() + Scale(8) end)
            text.Right:Set(function() return row.live.Left() - Scale(6) end)
            LayoutHelpers.AtTopIn(text, face, down)
            text.Depth:Set(Over)
        end
        row.sign = Theme.Icon(face, 'chevronRight', 14, C.muted)
        LayoutHelpers.AtLeftIn(row.sign, face, 2)
        LayoutHelpers.AtVerticalCenterIn(row.sign, face)
        row.sign.Depth:Set(Over)
        row.count = Theme.Text(face, '', 12, C.subtle)
        LayoutHelpers.AtRightIn(row.count, face, 6)
        LayoutHelpers.AtVerticalCenterIn(row.count, face)
        row.count.Depth:Set(Over)
        row.head = Theme.Cell(face, 13, C.text, true)
        row.head.Left:Set(function() return row.sign.Right() + Scale(8) end)
        row.head.Right:Set(function() return row.count.Left() - Scale(8) end)
        LayoutHelpers.AtVerticalCenterIn(row.head, face)
        row.head.Depth:Set(Over)
        Theme.HitArea(row, function(self, event)
            if event.Type == 'WheelRotation' then
                list:ScrollWheel(event)
                return true
            elseif event.Type == 'MouseEnter' or event.Type == 'MouseExit' then
                row.over = event.Type == 'MouseEnter'
                PaintRow(row)
            elseif row.item and (event.Type == 'ButtonPress' or event.Type == 'ButtonDClick') and event.Modifiers.Left then
                if row.item.kind == 'group' then
                    opts.OnFold(row.item.group)
                else
                    opts.OnPick(row.item, event.Type == 'ButtonDClick')
                end
                return true
            end
            return false
        end)
        return row
    end

    local function Exact()
        return math.max(1, body.Height() / math.max(1, Scale(rowHeight)))
    end
    local scroller = Widgets.RowScroller(list, content, {
        exactShown = Exact,
        total = function() return table.getn(list.items) end,
        pitch = function() return Scale(rowHeight) end,
        paint = function(fromScroller) list:Paint(fromScroller) end,
    })
    function list:Paint(fromScroller)
        local wanted = math.ceil(Exact()) + 1
        for i = table.getn(self.rows), wanted + 1, -1 do
            table.remove(self.rows):Destroy()
        end
        for i = table.getn(self.rows) + 1, wanted do
            table.insert(self.rows, MakeRow(i))
        end
        scroller:SyncPaint(fromScroller)
        for i, row in self.rows do
            row.item = self.items[self.top + i - 1]
            PaintRow(row)
        end
        if self.mark then
            self.mark:Update()
        end
    end
    function list:SetItems(items)
        self.items = items
        self:Paint()
        Theme.SetVisible(self.none, table.getn(items) == 0)
    end
    --- Scrolls so that the item with `key` is in view.
    function list:Bring(key)
        for i, item in self.items do
            if item.key == key then
                local first, shown = self:Scrolled()
                if i < first then
                    scroller:Jump(i)
                elseif i + 1 > first + shown then
                    scroller:Jump(i + 1 - shown)
                end
                return
            end
        end
    end
    function list:Scrolled() return scroller:Scrolled() end
    function list:ScrollWheel(event) scroller:Wheel(event, 1.6) end
    function list:ScrollToFloat(first) scroller:Jump(first) end
    list.mark = Widgets.ScrollMark(body, list, list)
    Theme.WheelArea(body, function(_, _, event) list:ScrollWheel(event) end)
    list.none = Theme.Text(body, T('No mission matches.'), 13, C.subtle)
    LayoutHelpers.AtLeftTopIn(list.none, body, 10, 8)
    Theme.SetVisible(list.none, false)
    return list
end

local kDifficultyNames = { Mark('Easy'), Mark('Medium'), Mark('Hard') }

function Build(launcher, page)
    local view = { missions = nil, results = {}, jobs = {}, thumbJobs = {}, tab = 'mission', open = {}, own = {},
        liveGames = {}, allObjectives = false }
    launcher.coopView = view
    local low = Theme.Low()
    local Prefs = import('/lua/user/prefs.lua')

    local body = Group(page)
    body.Left:Set(page.Left)
    body.Right:Set(page.Right)
    body.Top:Set(page.Top) -- no page title of its own: the strip of tabs above says Campaign
    body.Bottom:Set(page.Bottom)
    Theme.SizeFromEdges(body)

    -- The columns: everything below asks Wide() for its place, so a window made wider or narrower moves it.
    local function Room()
        return LayoutHelpers.InvScaleNumber(body.Width())
    end
    local function Wide()
        return not low and Room() >= 1180
    end
    local side = Group(body)
    side.Right:Set(body.Right)
    side.Top:Set(body.Top)
    side.Bottom:Set(body.Bottom)
    side.Width:Set(low and Scale(340) or function()
        local room = Room()
        return Scale(Wide() and math.min(400, math.floor(room * 0.25)) or (room >= 900 and 330 or 270))
    end)
    side.Left:Set(function() return side.Right() - side.Width() end)
    side.Height:Set(function() return side.Bottom() - side.Top() end)
    local listArea = Group(body)
    listArea.Left:Set(body.Left)
    listArea.Top:Set(body.Top)
    listArea.Bottom:Set(body.Bottom)
    listArea.Right:Set(function()
        if Wide() then
            return body.Left() + Scale(math.min(360, math.floor(Room() * 0.24)))
        end
        return side.Left() - Scale(low and 12 or 24)
    end)
    Theme.SizeFromEdges(listArea)
    -- Where the open games stand, and in a wide window the chosen mission over them.
    local middle = Group(body)
    middle.Left:Set(function() return Wide() and listArea.Right() + Scale(20) or listArea.Left() end)
    middle.Right:Set(function() return Wide() and side.Left() - Scale(20) or listArea.Right() end)
    middle.Top:Set(body.Top)
    middle.Bottom:Set(body.Bottom)
    middle:DisableHitTest()
    Theme.SizeFromEdges(middle)

    view.tabs = Widgets.Tabs(low and listArea or side, low and { { 'mission', T('Missions') }, { 'game', T('Open games') } } or
        { { 'mission', T('Mission') }, { 'game', T('Game') } }, function(key)
        view.tab = key
        view:Paint()
    end)

    ----------------------------------------------------------------------------------------------------------------
    -- The campaigns.

    view.list = MissionList(listArea, {
        rowHeight = low and 40 or 48,
        OnFold = function(group)
            view.open[group.key] = not view.open[group.key]
            Prefs.SetToCurrentProfile('scfa_campaign_open', view.open)
            view:Paint()
        end,
        OnPick = function(item, double)
            view.tab = 'mission'
            view:Choose(item)
            if double then
                view:Start()
            end
        end,
        Note = function(item) return view:NoteOf(item) end,
        Live = function(item) return view.liveGames[item] or 0 end,
        Picture = function(item) return view:PictureOf(item) end,
    })
    if not low then
        view.search = Theme.TextField(listArea, 300, T('Search missions'), 'search')
        view.search.Left:Set(listArea.Left)
        view.search.Right:Set(function() return listArea.Right() - Scale(10) end)
        view.search.Width:Set(function() return view.search.Right() - view.search.Left() end)
        view.search.Top:Set(listArea.Top)
        view.search:OnChange(function() view:Paint() end)
    end
    view.list.Left:Set(listArea.Left)
    view.list.Right:Set(listArea.Right)
    view.list.Top:Set(function() return (low and view.tabs.Bottom() or view.search.Bottom()) + Scale(low and 4 or 10) end)
    view.list.Bottom:Set(function()
        return (low or Wide()) and listArea.Bottom() - Scale(low and 20 or 0) or
            listArea.Top() + math.floor(listArea.Height() * 0.5)
    end)
    Theme.SizeFromEdges(view.list)
    view.loader = Theme.Loader(listArea)
    view.loader.Right:Set(function() return view.list.Right() - Scale(16) end)
    view.loader.Top:Set(function() return view.list.Bottom() - Scale(30) end)

    ----------------------------------------------------------------------------------------------------------------
    -- The games open now.

    local gamesCaption = Theme.Caption(middle, T('Co-op games open now'), C.accent)
    gamesCaption.Left:Set(middle.Left)
    view.gamesCount = Theme.Text(middle, '', 11, C.subtle)
    view.gamesCount.Left:Set(function() return gamesCaption.Right() + Scale(10) end)
    LayoutHelpers.AtVerticalCenterIn(view.gamesCount, gamesCaption)
    local gameColumns = {
        { Mark('Mission'), low and 0.34 or 0.20, function(item) return GameCards.MapName(item.map) end, least = 100 },
        { Mark('Title'), low and 0.28 or 0.18, function(item) return item.title end, C.muted, least = 110 },
        { Mark('Players'), low and 0.15 or 0.08, function(item) return string.format('%d / %d', item.seats, item.maxPlayers) end,
            C.text, sort = function(item) return item.seats end },
        { Mark('Avg. rating'), 0.10, function(item) return item.average and tostring(item.average) or '-' end, C.gold,
            sort = function(item) return item.average end },
        { Mark('Host'), 0.11, function(item) return item.host end, C.muted, least = 70 },
        { Mark('Lifetime'), 0.07, function(item) return GameCards.OpenFor(item) end, C.subtle,
            sort = function(item) return item.openSeconds end },
        { Mark('Access'), low and 0.23 or 0.08, function(item)
            if item.password then
                return { T('Password'), C.bad }
            elseif item.visibility == 'friends' then
                return { T('Friends'), C.good }
            end
            return nil
        end, kind = 'badge' },
        { Mark('Mods'), 0.18, function(item)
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
    view.games = Widgets.VirtualList(middle, gameColumns, function(item, double)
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
    view.games.Left:Set(middle.Left)
    view.games.Right:Set(middle.Right)
    view.games.Top:Set(low and view.list.Top or function() return gamesCaption.Bottom() + Scale(8) end)
    Theme.SizeFromEdges(view.games)
    view.gamesNote = Theme.Text(middle, '', 13, C.subtle)
    view.gamesNote.Left:Set(function() return middle.Left() + Scale(10) end)
    view.gamesNote.Top:Set(function() return view.games.Top() + Scale(36) end)
    view.status = Theme.Paragraph(middle, 12, C.muted)
    view.status.maxLines = low and 3 or 2
    view.status.Left:Set(middle.Left)
    view.status.Right:Set(middle.Right)
    view.status.Bottom:Set(function() return middle.Bottom() - Scale(2) end)
    view.status.Top:Set(function() return view.status.Bottom() - view.status.Height() end)
    view.list.Bottom:Set(function()
        return low and (view.status.Top() - Scale(4)) or
            (Wide() and listArea.Bottom() or listArea.Top() + math.floor(listArea.Height() * 0.5))
    end)
    view.games.Bottom:Set(low and view.list.Bottom or function() return view.status.Top() - Scale(6) end)
    view.hover = GameCards.HoverCard(body, launcher)

    ----------------------------------------------------------------------------------------------------------------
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
        hint = T('Pick an open game to see its players.'),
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
    -- A film or the tutorial has one button and no choices: in a wide window the panel is as high as it needs.
    local filmShown = import('/lua/lazyvar.lua').Create(false)
    detail.Bottom:Set(function()
        return filmShown() and Wide() and detail.Top() + Scale(18 + 40 + 18) or side.Bottom()
    end)

    -- The mission's card: a panel of its own over the open games in a wide window, else the top of the details.
    local card = Theme.Panel(body, C.panel, C.line)
    view.card = card
    card.Left:Set(function() return Wide() and middle.Left() or detail.Left() end)
    card.Right:Set(function() return Wide() and middle.Right() or detail.Right() end)
    card.Top:Set(function() return Wide() and middle.Top() or detail.Top() end)
    card.Bottom:Set(function()
        return Wide() and middle.Top() + math.min(Scale(330), math.floor(middle.Height() * 0.5)) or detail.Bottom()
    end)
    Theme.SizeFromEdges(card)
    card.Depth:Set(function() return detail.Depth() + 2 end)
    gamesCaption.Top:Set(function()
        return Wide() and card.Bottom() + Scale(16) or view.list.Bottom() + Scale(16)
    end)
    local edge = low and 14 or 20
    local function Inside(control)
        control.Left:Set(function() return detail.Left() + Scale(edge) end)
        control.Right:Set(function() return detail.Right() - Scale(edge) end)
    end
    local kChips = 50 -- the wide card's row of facts, and the gap over it
    -- The picture is square (FAF's mission thumbnails are): smaller on a short screen. In a low window the name, the
    -- facts and Host stand beside it, the story and the completions under it.
    view.picture = Theme.Panel(card, C.field, C.line)
    view.picture.Width:Set(low and Scale(82) or function()
        if Wide() then
            return card.Height() - Scale(18 * 2 + kChips + 12)
        end
        -- What the name and the facts under it and the choices leave of a short window.
        local room = view.play.Top() - detail.Top() - Scale(18 + 14 + 4 + 12) - view.name.Height() - view.facts.Height()
        return math.max(Scale(48), math.min(Scale(170), math.floor(detail.Height() * 0.22), room))
    end)
    view.picture.Height:Set(view.picture.Width)
    view.picture.Left:Set(function()
        return card.Left() + ((low and Scale(14)) or (Wide() and Scale(18)) or
            math.floor((card.Width() - view.picture.Width()) / 2))
    end)
    view.picture.Top:Set(function() return card.Top() + Scale(low and 14 or 18) end)
    view.pictureMap = Bitmap(view.picture)
    view.pictureMap:DisableHitTest()
    LayoutHelpers.FillParentFixedBorder(view.pictureMap, view.picture, 1)
    view.pictureMap.Depth:Set(function() return view.picture.Depth() + 2 end)
    view.placeholder = Theme.Icon(view.picture, 'maps', 40, C.subtle, 1.5)
    -- Added in our engine implementation: where FAF has no picture, the mission's planet as a hologram.
    view.hologram = Bitmap(view.picture)
    view.hologram:DisableHitTest()
    LayoutHelpers.FillParentFixedBorder(view.hologram, view.picture, 1)
    view.hologram.Depth:Set(function() return view.picture.Depth() + 2 end)
    LayoutHelpers.AtCenterIn(view.placeholder, view.picture)
    view.name = Theme.Cell(card, low and 15 or 18, C.text, true)
    view.facts = Theme.Cell(card, 12, C.muted)
    view.facts.Top:Set(function() return view.name.Bottom() + Scale(low and 2 or 4) end)
    view.story = Theme.Paragraph(card, 13, C.muted)
    view.hostButton = Theme.Button(detail, T('Host this mission'), function() view:Host() end, 'primary',
        { icon = 'users', height = low and 36 or 40 })
    view.hostButton.Width:Set(function() return view.hostButton.Right() - view.hostButton.Left() end)
    -- Added in our engine implementation: the mission alone and offline (Launcher:PlayCoopAlone), beside Host.
    view.aloneButton = Theme.Button(detail, T('Play alone'), function() view:Start() end, 'secondary',
        { icon = 'user', height = low and 34 or 40 })
    view.aloneButton.Width:Set(function() return view.aloneButton.Right() - view.aloneButton.Left() end)
    view.filmButton = Theme.Button(detail, T('Play the film'), function() view:Start() end, 'primary',
        { icon = 'play', height = low and 34 or 40 })
    Inside(view.filmButton)
    view.filmButton.Width:Set(function() return view.filmButton.Right() - view.filmButton.Left() end)
    LayoutHelpers.AtBottomIn(view.filmButton, detail, low and 10 or 18)
    -- The game's own film, story and start of an operation (/lua/ui/campaign/operationbriefing.lua).
    view.briefingButton = Theme.Button(card, T('Briefing'), function() view:Briefing() end, 'secondary',
        { icon = 'play', height = 34 })
    local besidePicture = function() return view.picture.Right() + Scale(low and 12 or 20) end
    for _, loopControl in { view.name, view.facts, view.story } do
        local control = loopControl
        local story = control == view.story
        control.Left:Set(function()
            return ((low and not story) or Wide()) and besidePicture() or card.Left() + Scale(edge)
        end)
        control.Right:Set(function() return card.Right() - Scale(edge) end)
    end
    view.name.Top:Set(function()
        return (low or Wide()) and view.picture.Top() or view.picture.Bottom() + Scale(14)
    end)
    view.story.Top:Set(function() return (low and view.picture.Bottom() or view.facts.Bottom()) + Scale(low and 8 or 10) end)
    if low then
        view.hostButton.Left:Set(besidePicture)
        view.hostButton.Right:Set(function() return detail.Right() - Scale(edge) end)
        view.hostButton.Bottom:Set(view.picture.Bottom)
        local function Half() return math.floor((detail.Width() - Scale(edge * 2 + 8)) / 2) end
        view.aloneButton.Left:Set(function() return detail.Left() + Scale(edge) end)
        view.aloneButton.Right:Set(function()
            return view.briefingButton:IsHidden() and detail.Right() - Scale(edge) or view.aloneButton.Left() + Half()
        end)
        LayoutHelpers.AtBottomIn(view.aloneButton, detail, 10)
        view.briefingButton.Left:Set(function() return detail.Right() - Scale(edge) - Half() end)
        view.briefingButton.Width:Set(Half)
        view.briefingButton.Top:Set(view.aloneButton.Top)
    else
        PlaceActions(detail, view.aloneButton, view.hostButton)
        view.hostButton.Top:Set(function()
            return Wide() and view.play.Bottom() + Scale(12) + (view.aloneButton.stacked() and
                view.aloneButton.Height() + Scale(8) or 0) or detail.Bottom() - Scale(18) - view.hostButton.Height()
        end)
        -- In a wide window at the end of the card's facts, else across the picture's foot.
        view.briefingButton.Width:Set(function()
            return Wide() and math.max(Scale(130), math.floor((card.Width() - Scale(36 + 24)) / 4)) or
                view.picture.Width() - 2
        end)
        view.briefingButton.Height:Set(function() return Scale(Wide() and 48 or 30) end)
        view.briefingButton.Left:Set(function()
            return Wide() and card.Right() - Scale(18) - view.briefingButton.Width() or view.picture.Left() + 1
        end)
        view.briefingButton.Top:Set(function()
            return Wide() and view.picture.Bottom() + Scale(12) or
                view.picture.Bottom() - 1 - view.briefingButton.Height()
        end)
    end
    view.briefingButton.Depth:Set(function() return card.Depth() + 20 end)

    -- The wide card's facts under the picture: the side it is played as, and the player's own best times there.
    view.chips = {}
    if not low then
        for i, entry in { { 'shield', Mark('Your side') }, { 'user', Mark('Best alone') }, { 'users', Mark('Best with others') } } do
            local index = i
            local chip = Theme.Panel(card, C.field, C.line, 'row')
            chip.Width:Set(function()
                return math.floor((view.briefingButton.Left() - card.Left() - Scale(18 + 3 * 8)) / 3)
            end)
            chip.Left:Set(function() return card.Left() + Scale(18) + (index - 1) * (chip.Width() + Scale(8)) end)
            chip.Top:Set(function() return view.picture.Bottom() + Scale(12) end)
            chip.Height:Set(Scale(48))
            local icon = Theme.Icon(chip, entry[1], 18, C.accent)
            LayoutHelpers.AtLeftIn(icon, chip, 12)
            LayoutHelpers.AtVerticalCenterIn(icon, chip)
            local label = Theme.Cell(chip, 11, C.subtle)
            chip.value = Theme.Cell(chip, 13, C.text, true)
            for text, down in { [label] = 7, [chip.value] = 24 } do
                text.Left:Set(function() return icon.Right() + Scale(10) end)
                text.Right:Set(function() return chip.Right() - Scale(8) end)
                LayoutHelpers.AtTopIn(text, chip, down)
            end
            label:SetText(T(entry[2]))
            view.chips[i] = chip
        end
    end

    ----------------------------------------------------------------------------------------------------------------
    -- How the mission is played: the faction FAF's lobby starts you as (its LastFaction pref, which the lobby reads),
    -- each in its own faction's light; the difficulty (the co-op lobby's Difficulty option, keys 1 to 3, which the lobby
    -- starts from the LobbyOpt_Difficulty pref); in a wide window who can join; and how many players the fastest
    -- completions are shown for.

    local Palette = import('/scfa/modules/lua/ui/remaster/vector.lua').Palette
    local kPlayFactions = {
        { key = 'uef', name = 'UEF', index = 1 }, { key = 'aeon', name = 'Aeon', index = 2 },
        { key = 'cybran', name = 'Cybran', index = 3 },
    }
    local kPlayerCounts = { { label = T('Any'), count = 0 }, { label = '1', count = 1 }, { label = '2', count = 2 },
        { label = '3', count = 3 }, { label = '4', count = 4 }, { icon = 'star' } }
    view.playersShown = 0
    view.visibility = Prefs.GetFromCurrentProfile('scfa_campaign_visibility') == 'friends' and 'friends' or 'public'
    view.play = Group(detail)
    Inside(view.play)
    view.play.Width:Set(function() return view.play.Right() - view.play.Left() end)
    view.play.Height:Set(function() return Scale(Wide() and 178 or 116) end)
    view.play.Top:Set(function()
        return Wide() and detail.Top() + Scale(18) or
            (view.aloneButton.Top() < view.hostButton.Top() and view.aloneButton.Top() or view.hostButton.Top()) -
            Scale(14) - view.play.Height()
    end)
    view.play.Bottom:Set(function() return view.play.Top() + view.play.Height() end)
    --- A choice button of `count` in a row under `top()`: a panel, its label (or icon) centred, clicks to `onClick`.
    local function Choice(parent, index, count, top, height, entry, onClick)
        local button = Theme.Panel(parent, C.field, C.line)
        button.Left:Set(function()
            return view.play.Left() + math.floor((index - 1) * (view.play.Width() + Scale(8)) / count)
        end)
        button.Width:Set(function() return math.floor((view.play.Width() + Scale(8)) / count) - Scale(8) end)
        button.Top:Set(top)
        button.Height:Set(Scale(height))
        button.text = Theme.Text(button, entry.label or '', 13, C.text, true)
        LayoutHelpers.AtCenterIn(button.text, button)
        if entry.icon then
            button.sign = Theme.Icon(button, entry.icon, 15, C.muted)
            LayoutHelpers.AtCenterIn(button.sign, button)
        end
        Theme.HitArea(button, function(self, event)
            if event.Type == 'ButtonPress' then
                onClick()
                return true
            elseif event.Type == 'MouseEnter' or event.Type == 'MouseExit' then
                button.over = event.Type == 'MouseEnter'
                view:PaintPlay()
            end
            return false
        end)
        return button
    end
    local function Under(caption)
        return function() return caption.Bottom() + Scale(6) end
    end
    local function PlayCaption(text, down)
        local caption = Theme.Caption(view.play, text, C.accent)
        caption.Left:Set(view.play.Left)
        caption.Top:Set(function() return view.play.Top() + Scale(down) end)
        return caption
    end
    local factionCaption = PlayCaption(T('Your faction'), 0)
    local difficultyCaption = PlayCaption(T('Difficulty'), 63)
    local joinCaption = PlayCaption(T('Who can join'), 120)
    view.factionButtons = {}
    for i, faction in kPlayFactions do
        local chosen = faction
        local button = Choice(view.play, i, table.getn(kPlayFactions), Under(factionCaption), 36, { label = faction.name },
            function()
                Prefs.SetToCurrentProfile('LastFaction', chosen.index)
                view:PaintPlay()
            end)
        button.faction = faction
        local drawn = import('/scfa/modules/lua/ui/remaster/signs.lua').Badge(faction.key, Scale(20))
        local icon = drawn or UIUtil.UIFile('/faction_icon-sm/' .. faction.key .. '_ico.dds')
        if icon and (drawn or DiskGetFileInfo(icon)) then
            button.icon = Bitmap(button, icon)
            button.icon:DisableHitTest()
            LayoutHelpers.SetDimensions(button.icon, 20, 20)
            Theme.CenterPair(button, button.icon, button.text, 6)
        end
        table.insert(view.factionButtons, button)
    end
    view.difficultyButtons = {}
    for i, name in kDifficultyNames do
        local key = i
        local button = Choice(view.play, i, table.getn(kDifficultyNames), Under(difficultyCaption), 28, { label = T(name) },
            function()
                Prefs.SetToCurrentProfile('LobbyOpt_Difficulty', key)
                view:PaintPlay()
            end)
        button.key = key
        table.insert(view.difficultyButtons, button)
    end
    view.joinButtons = {}
    for i, entry in { { 'public', T('Everyone') }, { 'friends', T('Friends') } } do
        local key = entry[1]
        local button = Choice(view.play, i, 2, Under(joinCaption), 28, { label = entry[2] }, function()
            view.visibility = key
            Prefs.SetToCurrentProfile('scfa_campaign_visibility', key)
            view:PaintPlay()
        end)
        button.key = key
        table.insert(view.joinButtons, button)
    end

    --- Where the story ends in a narrow window, and the completions.
    local function Foot()
        if Wide() then
            return detail.Bottom() - Scale(6)
        end
        return low and view.aloneButton.Top() - Scale(2) or view.play.Top() - Scale(4)
    end
    -- The fastest completions: under the story in what room it leaves, in a wide window under the buttons that start it.
    view.timesCaption = Theme.Caption(detail, T('Fastest completions'), C.accent)
    view.timesCaption.Left:Set(function() return detail.Left() + Scale(edge) end)
    view.timesCaption.Top:Set(function()
        return Wide() and view.hostButton.Bottom() + Scale(20) or view.story.Bottom() + Scale(low and 8 or 14)
    end)
    view.countButtons = {}
    if not low then
        for i, entry in kPlayerCounts do
            local count = entry.count
            local button = Choice(detail, i, table.getn(kPlayerCounts), Under(view.timesCaption), 26, entry, function()
                if count then
                    view.playersShown = count
                else
                    view.allObjectives = not view.allObjectives
                end
                view:Paint()
            end)
            button.count = count
            table.insert(view.countButtons, button)
        end
        view.starTip = Theme.Tip(detail, 220)
    end
    view.times = Widgets.VirtualList(detail, {
        { Mark('Time'), 0.22, function(item) return item.time end, C.gold, sort = function(item) return item.seconds end },
        { Mark('Players'), 0.50, function(item) return item.players end },
        { Mark('Secondary'), 0.28, function(item) return item.secondary end, C.muted },
    }, function(item, double)
        if double then
            view:WatchRun(item)
        end
    end, low and { rowHeight = 24 } or nil)
    Inside(view.times)
    view.times.Top:Set(function()
        return view.timesCaption.Bottom() + Scale(low and 0 or 6 + 26 + 8)
    end)
    view.times.Bottom:Set(function() return Foot() - Scale(low and 4 or 10) end)
    Theme.SizeFromEdges(view.times)

    --- The choices' colours: the chosen one lit in its light, the others dim.
    function view:PaintPlay()
        local current = Prefs.GetFromCurrentProfile('LastFaction') or 1
        for _, button in self.factionButtons do
            local palette = Palette(button.faction.key)
            local lit = current == button.faction.index
            local glow, core, dim = 'ff' .. palette.glow, 'ff' .. palette.core, 'ff' .. palette.dim
            button:SetColors(Theme.WithAlpha(glow, lit and 0.26 or (button.over and 0.12 or 0.04)),
                lit and core or (button.over and glow or dim))
            Theme.SetColor(button.text, lit and 'ffffffff' or ('ff' .. palette.soft))
        end
        local function Light(button, lit)
            local rest = button.over and Theme.HoverOn(C.field) or C.field
            button:SetColors(lit and Theme.WithAlpha(C.accent, 0.22) or rest,
                lit and C.accent or (button.over and C.lineStrong or C.line))
            Theme.SetColor(button.text, lit and C.text or C.muted)
            if button.sign then
                button.sign:SetIcon('star', lit and C.gold or C.muted)
            end
        end
        -- The co-op lobby's own default is Hard (3).
        local difficulty = Prefs.GetFromCurrentProfile('LobbyOpt_Difficulty') or 3
        for _, button in self.difficultyButtons do
            Light(button, difficulty == button.key)
        end
        for _, button in self.joinButtons do
            Light(button, self.visibility == button.key)
        end
        for _, button in self.countButtons do
            if button.count then
                Light(button, self.playersShown == button.count)
            else
                Light(button, self.allObjectives)
                if button.over and not self.starTip.said then
                    self.starTip.said = true
                    self.starTip:Say(T('Only runs that completed every objective.'), C.text, button)
                elseif not button.over and self.starTip.said then
                    self.starTip.said = false
                    self.starTip:Quiet()
                end
            end
        end
    end
    view:PaintPlay()
    Theme.SetVisible(view.play, not low)

    ----------------------------------------------------------------------------------------------------------------

    local function Ask(key, path, query, done, quiet)
        if not rawget(_G, 'FafLibrary_Api') then
            view.failure = T('This build has no FAF API access.')
            return
        end
        local id, why = FafLibrary_Api(path, query)
        if not id then
            view.failure = view.failure or (not quiet and tostring(why) or nil)
            return
        end
        view.jobs[key] = { id = id, done = done, quiet = quiet }
    end

    --- The groups of the list, from what is known now (campaigns.lua): FAF's missions come in later than the game's own.
    function view:Arrange()
        local ok, operations = pcall(Campaigns.Operations)
        if not ok then
            WARN('LAUNCHER: campaign: the game\'s own operations: ' .. tostring(operations))
            operations = {}
        end
        local chosen = self.chosen
        self.groups = Campaigns.Groups(self.missions, operations, Campaigns.Films(operations))
        if not next(self.open) then
            self.open = Prefs.GetFromCurrentProfile('scfa_campaign_open') or {}
        end
        -- The chosen one again, by its operation when FAF's mission took its place.
        local wanted = chosen and (chosen.operation and Campaigns.MapKey(chosen.operation.key) or chosen.key) or
            Prefs.GetFromCurrentProfile('scfa_campaign_mission')
        local first, same = nil, nil
        for _, group in self.groups do
            for _, item in group.items do
                if item.kind == 'mission' then
                    first = first or item
                end
                if wanted and (item.key == wanted or item.operation and Campaigns.MapKey(item.operation.key) == wanted) then
                    same = same or item
                end
            end
        end
        self.chosen = nil
        self.wanted = same or first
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
                            mapUrl = Attr(mission, 'downloadUrl'),
                            thumbnail = Attr(mission, 'thumbnailUrlLarge') or Attr(mission, 'thumbnailUrlSmall'),
                            small = Attr(mission, 'thumbnailUrlSmall') or Attr(mission, 'thumbnailUrlLarge'),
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
            view:Arrange()
        end)
    end

    --- The signed-in player's own results, for what they have won and their best times. Without an answer the page only
    --- lacks those.
    function view:LoadOwn(login)
        self.ownFor = login
        self.own = {}
        Ask('own', '/data/coopResult', { filter = 'game.playerStats.player.login=="' .. login .. '"', sort = 'duration',
            ['page[size]'] = '500', include = 'mission' }, function(doc)
            local results = {}
            for _, result in (doc.data or {}) do
                local mission = Rel({}, result, 'mission')
                if mission then
                    table.insert(results, { mission = mission.id, seconds = Seconds(Attr(result, 'duration')),
                        count = tonumber(Attr(result, 'playerCount') or '') or 1 })
                end
            end
            view.own = Campaigns.Best(results)
        end, true)
    end

    function view:Choose(mission)
        if self.chosen ~= mission then
            self.chosen = mission
            Prefs.SetToCurrentProfile('scfa_campaign_mission', mission.key)
        end
        self.list.selectedKey = mission.key
        if mission.id and not self.results[mission.id] and not self.jobs['results' .. mission.id] then
            local id = mission.id
            Ask('results' .. id, '/data/coopResult', { filter = 'mission==' .. id, sort = 'duration',
                ['page[size]'] = '100', include = 'game.playerStats.player' }, function(doc)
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
                        game = game and game.id,
                        count = tonumber(Attr(result, 'playerCount') or '') or table.getn(names),
                        players = table.getn(names) > 0 and table.concat(names, ', ') or
                            T('%s players', tostring(Attr(result, 'playerCount') or '?')),
                        all = Attr(result, 'secondaryObjectives') and true or false,
                        secondary = Attr(result, 'secondaryObjectives') and T('all') or '' })
                end
                view.results[id] = rows
            end)
        end
        self:Paint()
    end

    --- Hosts the chosen mission. A map that isn't on this computer is downloaded first, and the mission is hosted once
    --- it is in.
    function view:Host()
        local mission = self.chosen
        if not mission or (mission.folder or '') == '' then
            return
        end
        -- An older error would stand in the status line over this host's own progress or error.
        launcher.lastError = false
        if self.mapFetch then
            self.statusText = T('Still getting the map of %s; it is hosted once the map is here.', self.mapFetch.name)
            self.statusColor = C.accent
        elseif Widgets.LocalScenario(mission.folder) then
            self:HostNow(mission)
        else
            FetchMap(self, mission)
        end
        self:Paint()
    end

    --- The chosen mission alone and offline; a map that isn't on this computer is downloaded first.
    function view:PlayAlone()
        local mission = self.chosen
        if not mission or mission.folder == '' then
            return
        end
        launcher.lastError = false
        local function Start(chosen)
            local ok, why = launcher:PlayCoopAlone(chosen.folder)
            self.statusText = ok and T('Starting %s...', chosen.name) or tostring(why)
            self.statusColor = ok and C.accent or C.bad
        end
        if self.mapFetch then
            self.statusText = T('Still getting the map of %s.', self.mapFetch.name)
            self.statusColor = C.accent
        elseif Widgets.LocalScenario(mission.folder) then
            Start(mission)
        else
            FetchMap(self, mission, Start)
        end
        self:Paint()
    end

    --- The button beside Host, and a double click in the list: the film, the tutorial, or the mission alone (from its
    --- briefing when only the game's own operation is there).
    function view:Start()
        local item = self.chosen
        if not item or launcher.hosted or item.locked then
            return
        end
        if item.kind == 'film' then
            launcher:PlayFilm(item)
        elseif item.kind == 'load' then
            launcher:LoadMission()
        elseif item.kind == 'tutorial' then
            launcher:PlayTutorial()
        elseif (item.folder or '') ~= '' then
            self:PlayAlone()
        else
            self:Briefing()
        end
    end

    function view:Briefing()
        local operation = self.chosen and self.chosen.operation
        if operation and Campaigns.IsOpen(operation) and not launcher.hosted then
            launcher:Briefing(operation.map)
        end
    end

    function view:HostNow(mission)
        local ok, why = launcher:HostRequest({ title = mission.name, map = mission.folder, mod = 'coop',
            visibility = self.visibility or 'public' })
        self.statusText = ok and T('Hosting %s...', mission.name) or tostring(why)
        self.statusColor = ok and C.accent or C.bad
        LOG('LAUNCHER: co-op: host ' .. mission.name .. ' (' .. mission.folder .. '): ' .. tostring(ok) ..
            (ok and '' or (', ' .. tostring(why))))
    end

    --- The replay of a completion: downloaded, then watched from the Replays page, which shows how that goes.
    function view:WatchRun(run)
        if not run.game or self.runJob or launcher.hosted or not rawget(_G, 'FafLibrary_DownloadReplay') then
            return
        end
        self.runJob = FafLibrary_DownloadReplay(run.game, self.chosen and self.chosen.name or '')
        self.statusText, self.statusColor = T('Downloading the replay...'), C.accent
        self:Paint()
    end

    function view:Poll()
        local job = self.runJob and FafLibrary_Job(self.runJob)
        if self.runJob and (not job or job.state ~= 'working') then
            self.runJob = nil
            if job and job.state == 'done' and launcher:PageView('replays') then
                self.statusText = nil
                launcher:ShowPage('replays')
                launcher.replaysView:WatchPath(job.path)
            else
                self.statusText = T('The download failed: %s', tostring(job and job.message or T('no answer')))
                self.statusColor = C.bad
            end
        end
        for key, job in self.jobs do
            local state = FafLibrary_Job(job.id)
            if not state or state.state ~= 'working' then
                self.jobs[key] = nil
                if state and state.state == 'done' then
                    local ok, err = pcall(job.done, state.data or {})
                    if not ok then
                        WARN('LAUNCHER: co-op: reading ' .. key .. ' failed: ' .. tostring(err))
                    end
                elseif job.quiet then
                    LOG('LAUNCHER: co-op: no answer for ' .. key .. ': ' .. tostring(state and state.message))
                else
                    self.failure = (state and state.message ~= '' and state.message) or T("FAF's API didn't answer.")
                end
                if key == 'missions' then
                    self.loading = false
                end
                break -- a finished job may start another; the next refresh takes the rest
            end
        end
    end

    --- What the player has done in a mission, for its row.
    function view:NoteOf(item)
        if item.kind == 'tutorial' then
            return T('About 15 minutes')
        elseif item.kind == 'load' then
            return T('Saved games')
        elseif item.kind == 'film' then
            return item.locked and T('Finish the campaign first') or T('Film')
        end
        local best = item.id and self.own[item.id]
        if best then
            local words = {}
            if best.alone then table.insert(words, T('alone %s', Duration(best.alone))) end
            if best.others then table.insert(words, T('with others %s', Duration(best.others))) end
            return table.concat(words, ', '), C.good
        elseif item.operation and item.operation.won then
            return T('Won: %s', T(kDifficultyNames[item.operation.won] or kDifficultyNames[1])), C.good
        end
        return item.locked and T('Win the mission before it first') or T('Not won yet')
    end

    --- A mission's picture from FAF's content server (nil until it is here): downloaded once, readable after the
    --- download is mounted.
    function view:PictureOf(mission, large)
        local url = large and mission.thumbnail or mission.small
        if not url or not rawget(_G, 'FafLibrary_Thumbnail') then
            return nil
        end
        local path, job = FafLibrary_Thumbnail(url)
        if not path and job and job > 0 and not self.thumbJobs[job] then
            self.thumbJobs[job] = true
        elseif not path and job == 0 then
            self.mountWanted = true
        end
        return path
    end

    function view:Paint()
        local mission = self.chosen
        if not self.groups then
            return
        end
        local film = mission ~= nil and mission.kind ~= 'mission'
        local wide = Wide()
        local onMission = self.tab == 'mission'
        local status = launcher.lastStatus or {}

        -- The co-op games FAF's lobby lists as open now: the ones to join first, then the newest.
        local games, players = {}, 0
        self.game = nil
        self.liveGames = {}
        for _, game in (rawget(_G, 'FafOnline_Games') and GameCards.OpenGames(launcher) or {}) do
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
                local of = GameCards.MissionOf(game.map)
                if of then
                    self.liveGames[of] = (self.liveGames[of] or 0) + 1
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

        Theme.SetVisible(self.loader, self.loading == true and self.missions == nil and (not low or onMission))
        self.list:SetItems(Campaigns.Rows(self.groups, self.open, self.search and self.search.edit:GetText() or '', self.own))
        if low then
            Theme.SetVisible(self.list, onMission)
            Theme.SetVisible(self.games, self.tab == 'game')
            Theme.SetVisible(self.gamesNote, self.tab == 'game')
            Theme.SetVisible(gamesCaption, false)
            Theme.SetVisible(self.gamesCount, false)
        end
        Theme.SetVisible(self.missionPanel, onMission)
        Theme.SetVisible(self.gamePanel, self.tab == 'game')
        Theme.SetVisible(self.card, wide or onMission)
        self.card:SetColors(wide and C.panel or C.clear, wide and C.line or C.clear)
        Theme.SetText(self.name, mission and mission.name or '')
        local facts = {}
        if mission and film then
            table.insert(facts, mission.group.name)
        elseif mission then
            table.insert(facts, T('%s, mission %d of %d', mission.group.name, mission.number, table.getn(mission.group.items)))
            if (mission.faction or '') ~= '' and not wide then
                table.insert(facts, mission.faction)
            end
            if mission.version then
                table.insert(facts, 'v' .. mission.version)
            end
        end
        Theme.SetText(self.facts, table.concat(facts, '  -  '))

        -- The buttons that start it.
        local operation = mission and mission.operation
        local playable = mission and not film and (mission.folder or '') ~= ''
        Theme.SetVisible(self.play, not low and onMission and not film)
        Theme.SetVisible(joinCaption, wide and onMission and not film)
        for _, button in self.joinButtons do
            Theme.SetVisible(button, wide and onMission and not film)
        end
        Theme.SetVisible(self.hostButton, onMission and not film)
        Theme.SetVisible(self.aloneButton, onMission and mission ~= nil and not film)
        Theme.SetVisible(self.briefingButton, (wide or onMission) and operation ~= nil)
        if film ~= filmShown() then
            filmShown:Set(film and true or false)
        end
        Theme.SetVisible(self.filmButton, onMission and film)
        self.filmButton:SetLabel(film and (mission.kind == 'tutorial' and T('Start the tutorial') or
            mission.kind == 'load' and T('Choose a saved mission')) or T('Play the film'))
        self.filmButton:SetEnabled(not launcher.hosted and film and not mission.locked and true or false)
        self.hostButton:SetEnabled(not launcher.hosted and playable and status.lobby == 'signedin' and true or false)
        self.aloneButton:SetEnabled(not launcher.hosted and mission ~= nil and not mission.locked)
        -- An operation opens for a side once that side has won the one before it; FAF's mission of it is always open.
        local open = operation ~= nil and Campaigns.IsOpen(operation)
        self.briefingButton:SetIconName(open and 'play' or 'lock')
        self.briefingButton:SetEnabled(not launcher.hosted and open)
        for i, chip in self.chips do
            Theme.SetVisible(chip, wide and mission ~= nil and not film)
        end
        if self.chips[1] and mission and not film then
            local best = mission.id and self.own[mission.id] or {}
            Theme.SetText(self.chips[1].value, (mission.faction or '') ~= '' and mission.faction or T('By the mission'))
            local alone = best.alone and Duration(best.alone) or
                (operation and operation.won and T('Won: %s', T(kDifficultyNames[operation.won] or kDifficultyNames[1])))
            Theme.SetText(self.chips[2].value, alone or T('Not won yet'))
            Theme.SetText(self.chips[3].value, best.others and Duration(best.others) or T('Not won yet'))
        end

        -- The story takes the lines that leave the completions a few rows; on a short screen the completions go, then
        -- the story.
        local showTimes, lines
        if wide then
            lines = math.floor((self.picture.Bottom() - self.story.Top()) / Scale(17))
            showTimes = not film and Foot() - self.times.Top() >= Scale(60)
        else
            local room = Foot() - self.story.Top()
            local under = low and 90 or 150
            showTimes = not film and room >= Scale(under + 2 * 17)
            lines = math.floor((room - Scale(showTimes and under or 12)) / Scale(17))
        end
        lines = math.max(0, lines)
        showTimes = showTimes and onMission
        Theme.SetVisible(self.timesCaption, showTimes)
        Theme.SetVisible(self.times, showTimes)
        for _, button in self.countButtons do
            Theme.SetVisible(button, showTimes)
        end
        local storyWidth = self.story.Width()
        if self.storyFor ~= mission or self.storyLines ~= lines or self.storyWidth ~= storyWidth then
            self.storyFor, self.storyLines, self.storyWidth = mission, lines, storyWidth
            self.story.maxLines = lines
            self.story:SetText(mission and lines > 0 and mission.story or '', C.muted)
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
        local picture = mission and not film and self:PictureOf(mission, true) or nil
        if picture and self.shownPicture ~= picture then
            self.shownPicture = picture
            self.pictureMap:SetTexture(picture)
        end
        local hologram = nil
        if not picture and mission then
            hologram = PlanetHologram(mission, math.floor(self.picture.Width()) - 2)
            if hologram and self.shownHologram ~= hologram then
                self.shownHologram = hologram
                self.hologram:SetTexture(hologram)
            end
        end
        local shown = wide or onMission
        Theme.SetVisible(self.pictureMap, shown and picture ~= nil)
        Theme.SetVisible(self.hologram, shown and hologram ~= nil)
        Theme.SetVisible(self.placeholder, shown and picture == nil and hologram == nil)

        -- Only the completions asked for (kept until the results or the filters change).
        local results = mission and mission.id and self.results[mission.id]
        if results and (self.playersShown > 0 or self.allObjectives) then
            local filter = self.playersShown .. (self.allObjectives and '*' or '')
            if self.filteredFrom ~= results or self.filteredFor ~= filter then
                self.filteredFrom, self.filteredFor = results, filter
                self.filtered = {}
                for _, row in results do
                    if (self.playersShown == 0 or row.count == self.playersShown) and (row.all or not self.allObjectives) then
                        table.insert(self.filtered, row)
                    end
                end
            end
            results = self.filtered
        end
        self:PaintPlay()
        self.times:SetItems(results or {})

        self.games.selectedKey = self.game and self.gameKey or false
        self.games:SetItems(games)
        self.hover:Follow(games)
        local count = table.getn(games)
        self.tabs:Set(self.tab, low and { mission = self.missions and table.getn(self.missions), game = count } or {})
        Theme.SetText(self.gamesCount, count == 0 and '' or (N(count, '%d game', '%d games') .. ', ' ..
            N(players, '%d player', '%d players') .. '  -  ' .. Theme.Clicks('double-click to join')))
        Theme.SetText(self.gamesNote, count > 0 and '' or (status.lobby == 'signedin' and
            T('No open co-op game right now. Host a mission.') or T('Connect to FAF on Custom games to see the open games.')))
        if self.tab == 'game' then
            self.gamePanel:ShowGame(self.game, status, self.gameKey and T('That game has started or closed.') or nil)
        end
        -- What is going on: a game starting, why a join or a host didn't go, why FAF's missions aren't in the list.
        local line, color = self.statusText or '', self.statusColor or C.muted
        if launcher.hosted then
            line, color = T('You stay connected to the lobby. Switching games requires confirmation.'), C.accent
        elseif status.match == 'preparing' or status.match == 'running' then
            line, color = status.matchMessage ~= '' and status.matchMessage or T('Starting the game'), C.accent
        elseif launcher.modInstall then
            line, color = launcher.modInstall.message, C.accent
        elseif status.match == 'failed' and (status.matchMessage or '') ~= '' then
            line, color = status.matchMessage, C.bad
        elseif launcher.lastError then
            line, color = launcher.lastError, C.bad
        elseif line == '' and self.failure and not self.missions then
            line, color = T("FAF's missions didn't load: %s", self.failure), C.bad
        elseif status.lobby ~= 'signedin' and count > 0 then
            line, color = T('The connection to FAF broke off: this list is from before.'), C.bad
        end
        local statusWidth = self.status.Width()
        if self.statusShown ~= line or self.statusShownColor ~= color or self.statusWidth ~= statusWidth then
            self.statusShown, self.statusShownColor, self.statusWidth = line, color, statusWidth
            self.status:SetText(line, color)
        end
        Theme.SetText(self.timesCaption, Theme.Upper(self.playersShown > 0 and
            N(self.playersShown, 'Fastest completions, %d player', 'Fastest completions, %d players') or
            T('Fastest completions')) .. (results and ('  -  ' .. table.getn(results)) or ''))
    end

    --- Reads the missions, once, whichever page asks first.
    function view:WantMissions()
        if not self.groups then
            self:Arrange()
        end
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
        local status = launcher.lastStatus or {}
        if status.lobby == 'signedin' and (status.login or '') ~= '' and self.missions and self.ownFor ~= status.login then
            self:LoadOwn(status.login)
        end
        -- Custom Games needs only the names. Fetch scores and paint the first mission on this page.
        if not self.chosen and self.wanted then
            self.open[self.wanted.group.key] = true
            self:Choose(self.wanted)
            self.list:Bring(self.chosen.key)
        else
            self:Paint()
        end
    end

    return view
end
