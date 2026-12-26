-- scfa-re's lobby screen, in the in-game launcher's style (launcher/theme.lua): the players and their slots, the map
-- with its start positions, the game options, observers, chat, ready and launch.
--
-- It is a view over FAF's lobby, never a second lobby: FAF's lobby.lua keeps the game state, the network and the
-- host's authority, and its own screen stays built underneath. Every change made here goes through what FAF's own
-- controls run (their OnClick and OnCheck handlers, DoSlotBehavior, SetGameOption, the map dialog's steps), and every
-- permission is read from FAF's own controls (enabled or not), so both screens always agree. The hook appended to
-- FAF's lobby.lua (/scfa/lua/ui/lobby/lobby.lua) hands over ScfaLobbyApi and creates this after CreateUI; if
-- building it fails, FAF's screen is what shows. "Classic view" switches to FAF's screen and back.

local UIUtil = import('/lua/ui/uiutil.lua')
local LayoutHelpers = import('/lua/maui/layouthelpers.lua')
local Bitmap = import('/lua/maui/bitmap.lua').Bitmap
local Group = import('/lua/maui/group.lua').Group
local Prefs = import('/lua/user/prefs.lua')
local MapUtil = import('/lua/ui/maputil.lua')
local Theme = import('/scfa/modules/lua/ui/launcher/theme.lua')
local Anim = import('/scfa/modules/lua/ui/launcher/anim.lua')
local Widgets = import('/scfa/modules/lua/ui/launcher/widgets.lua')
local Avatars = import('/scfa/modules/lua/ui/launcher/avatars.lua')
local UI = import('/scfa/modules/lua/ui/core/ui.lua')
local Remaster = import('/scfa/modules/lua/ui/remaster/remaster.lua')
local Frame = import('/scfa/modules/lua/ui/remaster/frame.lua')
local Glass = import('/scfa/modules/lua/ui/remaster/glass.lua')
local Alerts = import('/scfa/modules/lua/ui/room/roomalerts.lua')
local C = Theme.Colors

-- The network panel's key and what it holds (#587), in the tip over the lobby's network line.
local kNetworkPanelTip = 'Ctrl+Shift+F11 (or a click here) opens the network panel: this game\'s links, their ping ' ..
    'and loss, and the network log. Click a player there to reconnect them. Copy diagnostics at its top copies it ' ..
    'all for a bug report.'

-- The player's FAF friends (FafOnline_Social), read again at most every 2 s (each slot asks on each paint).
local socialCache = nil
local socialAt = 0
local function Social()
    if not rawget(_G, 'FafOnline_Social') then
        return { friends = {}, foes = {} }
    end
    if not socialCache or GetSystemTimeSeconds() - socialAt > 2 then
        socialCache = FafOnline_Social()
        socialAt = GetSystemTimeSeconds()
    end
    return socialCache
end

local function IsFriend(id)
    return id ~= nil and Social().friends[tostring(id)] == true
end

--- Whether the menu of a player's slot can add them to the friends or remove them (a FAF id, signed in).
local function CanFriend(api, player)
    return player and player.Human and player.OwnerID ~= api.LocalPlayerID() and
        rawget(_G, 'FafOnline_SetFriend') ~= nil and string.find(tostring(player.OwnerID), '^%d+$') ~= nil
end

--- A player's own name colour (aarrggbb), when the engine has proven one for them in this lobby.
local function NameStyle(id)
    local style = id ~= nil and rawget(_G, 'ScfaNet_PeerStyle') and ScfaNet_PeerStyle(tostring(id)) or nil
    return style and ('ff' .. style) or nil
end
local Scale = Theme.Scale

local kRefreshSeconds = 0.3
-- Give a slow peer one ICE check interval before another click can restart the attempt.
local kReconnectCooldownSeconds = 15
-- How often the FAF game behind the lobby is looked up again (FafOnline_Games builds the whole list).
local kMatchGameSeconds = 3

-- FAF's featured mods by their names in FAF's lists.
local kFeaturedModNames = { faf = 'FAF', fafbeta = 'FAF Beta', fafdevelop = 'FAF Develop', nomads = 'Nomads',
    ladder1v1 = 'Ladder', coop = 'Co-op' }

local loggedMatchMiss = false

--- The FAF game this lobby is, while the launcher's match runs it: FafOnline_Games' entry for the status's
--- matchGame (the lobby only has a title its host typed in FAF's title dialog), or nil.
local function MatchGame()
    local status = rawget(_G, 'FafOnline_Status')
    local games = rawget(_G, 'FafOnline_Games')
    -- The engine's functions are of type cfunction in this Lua, not function.
    if not status or not games then
        if not loggedMatchMiss then
            loggedMatchMiss = true
            LOG('scfa-re lobby: no online functions here (FafOnline_Status ' .. type(status) .. ', FafOnline_Games ' ..
                type(games) .. ')')
        end
        return nil
    end
    local ok, state = pcall(status)
    if not ok or type(state) ~= 'table' or state.match ~= 'running' or not state.matchGame or state.matchGame == '' then
        if not loggedMatchMiss then
            loggedMatchMiss = true
            LOG('scfa-re lobby: no FAF game behind this lobby (match ' .. tostring(ok and type(state) == 'table' and
                state.match) .. ', game ' .. tostring(ok and type(state) == 'table' and state.matchGame) .. ')')
        end
        return nil
    end
    local okGames, list = pcall(games)
    if not okGames or type(list) ~= 'table' then
        return nil
    end
    for _, game in list do
        if tostring(game.uid) == state.matchGame then
            return game
        end
    end
    if not loggedMatchMiss then
        loggedMatchMiss = true
        LOG('scfa-re lobby: FAF game ' .. state.matchGame .. ' is not in the list of ' .. table.getn(list) .. ' games')
    end
    return nil
end

--- Whether our lobby screen shows: on, unless the player turned it off (options key scfa_lobby = false). An
--- organiser's read-only lobby on a game server keeps FAF's locked screen.
function Wanted()
    if rawget(_G, 'ServerLobbyControl') == 'organiser' then
        return false
    end
    return Prefs.GetOption('scfa_lobby') ~= false
end

local current = false

--- The lobby screen on screen now, or false.
function Current()
    return current
end

local function PlayerColor(index)
    local colors = import('/lua/gamecolors.lua').GameColors.PlayerColors
    return colors[index] or C.subtle
end

--- A faction's sign (signs.lua). A mod's faction has only pictures, sharp at the rows' 24 units: FAF's 64 px ones (its
--- autolobby's faction_icon-lg/<key>_med.dds), else the 60 px LargeIcon; FAF's small ones are 18 px and blur when
--- stretched.
--- Random is drawn (a question mark), as no large picture of it exists.
local function FactionIcon(key)
    local fallback = UIUtil.UIFile('/faction_icon-sm/random_ico.dds')
    if key == 'random' then
        return Theme.IconTexture('circleHelp', 24, C.muted, 2) or fallback
    end
    local drawn = import('/scfa/modules/lua/ui/remaster/signs.lua').Badge(key, Scale(24))
    if drawn then
        return drawn
    end
    for _, faction in import('/lua/factions.lua').Factions do
        if faction.Key == key then
            local medium = '/textures/ui/common/faction_icon-lg/' .. key .. '_med.dds'
            if DiskGetFileInfo(medium) then
                return medium
            end
            return UIUtil.UIFile(faction.LargeIcon or faction.SmallIcon)
        end
    end
    return fallback
end

local function FactionName(key)
    if key == 'random' then
        return 'Random'
    end
    for _, faction in import('/lua/factions.lua').Factions do
        if faction.Key == key then
            return LOC(faction.DisplayName)
        end
    end
    return key or ''
end

local function Enabled(control)
    return control ~= nil and not control:IsHidden() and not control:IsDisabled()
end

local function Strip(text)
    return LOC(text or '')
end

--- An option value's key: its `key` field (which may be false, as Allow Observers' No), else the value itself.
local function ValueKey(value)
    if type(value) == 'table' and value.key ~= nil then
        return value.key
    end
    return value
end

--- An option value's text as FAF's lobby shows it: some are a format with the value's key in it ("%s").
local function ValueText(text, key)
    text = LOC(text or '')
    if string.find(text, '%%s') then
        return string.format(text, tostring(key))
    end
    return text
end

-- ---------------------------------------------------------------------------------------------------------------
-- The players: one row a slot.

-- The player table's columns, from a row's right edge in layout units: where each one's right side is and its width.
-- Three sets by the width the table has: "wide" has everything, "narrow" makes the boxes and the sim speed smaller,
-- "compact" leaves out the sim speed and the link and shows the faction by its picture only.
local kLayouts = {
    -- The redesign's order: colour, faction, team, then the machine's (CPU) and the link's columns.
    wide = {
        first = 'color',
        menu = { right = 6, width = 28 },
        ready = { right = 38, width = 40 },
        ping = { right = 82, width = 54 },
        link = { right = 140, width = 58 },
        cpu = { right = 204, width = 74 },
        team = { right = 284, width = 90 },
        faction = { right = 380, width = 136 },
        color = { right = 522, width = 56 }, -- room for its heading
    },
    -- The same in a game with other players, with each player's rating and games before the name (`at`: where their
    -- numbers end, from the row's left).
    wideRated = {
        first = 'color',
        nameLeft = 186,
        rating = { at = 122 },
        games = { at = 172 },
        menu = { right = 6, width = 28 },
        ready = { right = 38, width = 40 },
        ping = { right = 82, width = 54 },
        link = { right = 140, width = 58 },
        cpu = { right = 204, width = 74 },
        team = { right = 284, width = 90 },
        faction = { right = 380, width = 136 },
        color = { right = 522, width = 56 }, -- room for its heading
    },
    narrow = {
        menu = { right = 6, width = 28 },
        ready = { right = 38, width = 36 },
        ping = { right = 78, width = 48 },
        link = { right = 130, width = 48 },
        cpu = { right = 184, width = 58 },
        color = { right = 248, width = 44 },
        faction = { right = 298, width = 104 },
        team = { right = 408, width = 76 },
    },
    compact = {
        menu = { right = 6, width = 28 },
        ready = { right = 36, width = 34 },
        ping = { right = 74, width = 44 },
        color = { right = 122, width = 46 }, -- room for its heading
        faction = { right = 172, width = 54 },
        team = { right = 230, width = 78 },
    },
    -- The same in a skirmish, which has no ready box and no ping (their columns share the menu's place, hidden).
    compactSkirmish = {
        menu = { right = 6, width = 28 },
        ready = { right = 6, width = 28 },
        ping = { right = 6, width = 28 },
        color = { right = 40, width = 50 },
        faction = { right = 98, width = 58 },
        team = { right = 166, width = 90 },
    },
    -- A low window's two, with columns a finger hits. In a game with others the rating, the ping and the tag stand
    -- under the name; a skirmish has none of them and no ready box (which shares the menu's place, hidden).
    phone = {
        finger = true,
        under = true,
        nameLeft = 52,
        menu = { right = 2, width = 36 },
        ready = { right = 38, width = 36 },
        color = { right = 74, width = 36 },
        faction = { right = 112, width = 52 },
        team = { right = 168, width = 80 },
    },
    phoneSkirmish = {
        finger = true,
        nameLeft = 28,
        menu = { right = 2, width = 36 },
        ready = { right = 2, width = 36 },
        color = { right = 38, width = 36 },
        faction = { right = 76, width = 52 },
        team = { right = 132, width = 80 },
    },
}
-- A roomy skirmish this many units wide or wider takes the three columns (Build); under the map's picture its column
-- keeps this many units for the name and its lines, spawn, Change map and the mods.
local kColumnsWidth = 1500
local kColumnsUnderMap = 400
-- Where a name starts: after the slot number and the flag's place.
local kNameLeft = 68
-- How far below a row's middle the line under a name stands.
local kUnderName = 9

-- What stands over and under the players' rows in a high window (kRoomy with the glass), the least height a row and the
-- band of panels under the rows are worth showing at, and the width under which the map's card has no room.
local kOverRows, kUnderRows = 128, 104
local kLeastRow, kLeastBand, kLeastWidth = 26, 140, 1180
local kFingerRow = 34

local function LeastRow()
    return Theme.Touch() and kFingerRow or kLeastRow
end

--- How a high window of `width` x `height` units shows `slots` players: the rows' height, and whether the panels under
--- them have no room there and take turns under tabs beside them instead.
function RoomFor(width, height, slots)
    slots = math.max(2, slots)
    local room = height - kOverRows - kUnderRows - 13
    local row = math.min(44, math.floor((height - 152) * 0.6 / slots), math.floor((room - 190) / slots) - 3)
    row = math.max(LeastRow(), row)
    return row, width < kLeastWidth or room - slots * (row + 3) < kLeastBand
end

--- The layout for a table this many units wide.
local function LayoutFor(units, withOthers)
    if withOthers and units >= 916 then
        return 'wideRated' -- narrower, the columns of numbers before the names leave no room for a name
    elseif units >= 780 then
        return 'wide'
    elseif units >= 640 then
        return 'narrow'
    end
    return 'compact'
end

local function Column(layout, name)
    return kLayouts[layout][name]
end

local function ColumnRight(row, name, layout)
    local column = Column(layout, name)
    return function() return row.Right() - Scale(column.right) end
end

local function ColumnLeft(row, name, layout)
    local column = Column(layout, name)
    return function() return row.Right() - Scale(column.right + column.width) end
end

--- A control centred on a column.
local function CenterOnColumn(control, row, name, layout)
    local column = Column(layout, name)
    control.Left:Set(function()
        return row.Right() - Scale(column.right + math.floor(column.width / 2)) - math.floor(control.Width() / 2)
    end)
end

--- A player's flag as FAF's lobby shows it (its country code as the file name), or nil when FAF knows no country
--- (FAF's world picture, a question mark, says no more than an empty place).
local function CountryFlag(country)
    if country and country ~= '' and country ~= 'world' then
        return UIUtil.UIFile('/countries/' .. string.lower(country) .. '.dds') -- FAF ships them lower case
    end
    return nil
end

--- A sim-speed prediction's colour (simspeed.lua Severity).
local function SimSpeedColor(severity)
    return severity == 'good' and C.good or severity == 'warn' and C.warn or severity == 'bad' and C.bad or C.muted
end

local function PingColor(ping)
    if ping < 120 then
        return C.text
    elseif ping < 250 then
        return C.warn
    end
    return C.bad
end

--- A box in a row that opens a picker (team, faction): a field with a chevron while the player may change it, plain
--- text when not. :Paint(text, can, over), and .icon for a picture before the text.
local function SelectBox(row, name, layout, withIcon)
    local box = Theme.Panel(row, C.field, C.line)
    box.Left:Set(ColumnLeft(row, name, layout))
    box.Right:Set(ColumnRight(row, name, layout))
    box.Width:Set(function() return box.Right() - box.Left() end)
    LayoutHelpers.SetHeight(box, kLayouts[layout].finger and 30 or 24)
    LayoutHelpers.AtVerticalCenterIn(box, row)
    local slim = kLayouts[layout][name].width < 80 -- the least room that still shows a whole team's name
    local textLeft = slim and 6 or 10
    if withIcon then
        box.icon = Bitmap(box)
        box.icon:DisableHitTest()
        LayoutHelpers.SetDimensions(box.icon, 18, 18)
        LayoutHelpers.AtLeftIn(box.icon, box, 7)
        LayoutHelpers.AtVerticalCenterIn(box.icon, box)
        textLeft = 31
    end
    box.chevron = Theme.Icon(box, 'chevronDown', 14, C.muted, 2)
    LayoutHelpers.AtRightIn(box.chevron, box, slim and 3 or 7)
    LayoutHelpers.AtVerticalCenterIn(box.chevron, box)
    box.label = Theme.Cell(box, 13, C.text)
    box.label.Left:Set(function() return box.Left() + Scale(textLeft) end)
    box.label.Right:Set(function() return box.chevron.Left() - Scale(slim and 2 or 4) end)
    LayoutHelpers.AtVerticalCenterIn(box.label, box)
    box.Paint = function(self, text, can, over)
        Theme.SetText(self.label, text)
        Theme.SetColor(self.label, can and C.text or C.muted)
        Theme.SetVisible(self.chevron, can and true or false)
        if can then
            self:SetColors(C.field, over and C.accent or C.line)
        else
            self:SetColors(C.clear, C.clear)
        end
    end
    return box
end

local function MakeSlotRow(view, parent, slot, layout)
    local row = Theme.Panel(parent, C.panel, C.line)
    row.slot = slot
    row.layout = layout
    local finger, under = kLayouts[layout].finger, kLayouts[layout].under
    row.nameLeft = kLayouts[layout].nameLeft or kNameLeft
    local number = Theme.Text(row, tostring(slot), 13, C.subtle)
    LayoutHelpers.AtLeftIn(number, row, finger and 8 or 12)
    LayoutHelpers.AtVerticalCenterIn(number, row)
    local flag = Bitmap(row)
    LayoutHelpers.SetDimensions(flag, 20, 14)
    LayoutHelpers.AtLeftIn(flag, row, finger and 26 or 40)
    LayoutHelpers.AtVerticalCenterIn(flag, row)

    -- Name, then the rating in grey and a tag (host, AI) right after it, all left of the team box.
    local team = SelectBox(row, 'team', layout, false)
    row.firstLeft = ColumnLeft(row, kLayouts[layout].first or 'team', layout)
    local name = Theme.Cell(row, 14, C.text, true)
    name.Left:Set(function() return row.Left() + Scale(row.nameLeft) end)
    name.Right:Set(function() return row.firstLeft() - Scale(12) end)
    LayoutHelpers.AtVerticalCenterIn(name, row)
    local ratingAt = kLayouts[layout].rating
    local rating = Theme.Text(row, '', under and 11 or 12, ratingAt and C.text or C.subtle, ratingAt and true or false)
    LayoutHelpers.AtVerticalCenterIn(rating, row, under and kUnderName or 1)
    local games = nil
    if ratingAt then
        -- Columns of their own, right-aligned before the name (the redesign's), so the ratings line up.
        rating.Right:Set(function() return row.Left() + Scale(ratingAt.at) end)
        games = Theme.Text(row, '', 12, C.subtle)
        games.Right:Set(function() return row.Left() + Scale(kLayouts[layout].games.at) end)
        LayoutHelpers.AtVerticalCenterIn(games, row, 1)
    end
    local badge = Theme.Tag(row, 'Host', C.gold)
    badge.Left:Set(function()
        return ratingAt and (math.min(name.Left() + (row.nameAdvance or 0), name.Right()) + Scale(8)) or
            (rating.Right() + Scale(8))
    end)
    LayoutHelpers.AtVerticalCenterIn(badge, row, under and kUnderName or 0)
    -- A friend: this mark where the name starts (the name moves right by it), and the name in green.
    local friend = Theme.Icon(row, 'userCheck', 16, C.good)
    LayoutHelpers.AtLeftIn(friend, row, row.nameLeft)
    LayoutHelpers.AtVerticalCenterIn(friend, row)

    local faction = SelectBox(row, 'faction', layout, true)
    local swatch = Theme.Panel(row, C.subtle, C.lineStrong)
    LayoutHelpers.SetDimensions(swatch, finger and 24 or 18, finger and 24 or 18)
    CenterOnColumn(swatch, row, 'color', layout)
    LayoutHelpers.AtVerticalCenterIn(swatch, row)

    -- The picture FAF gave the player (avatars.lua), before the name where the table has room for it.
    local avatar = nil
    if layout ~= 'compact' then
        avatar = Bitmap(row)
        avatar:DisableHitTest()
        LayoutHelpers.SetDimensions(avatar, Avatars.Width, Avatars.Height)
        LayoutHelpers.AtVerticalCenterIn(avatar, row)
        avatar.Left:Set(function() return row.Left() + Scale(row.nameLeft) end)
        Theme.SetVisible(avatar, false)
        row.AvatarCame = function() view:PaintSlot(row) end
    end

    local parts = { number = number, flag = flag, name = name, rating = rating, badge = badge, team = team,
        faction = faction, swatch = swatch, friend = friend, games = games, avatar = avatar }

    -- Sim speed (issue #779): a bar of the share of reference games that stay at +0 or above (full: all of them) and the
    -- speed after it, or the range it can drop through; the tip says the rest, and a click on your own measures again.
    if Column(layout, 'cpu') then
        local cpu = Group(row)
        cpu:DisableHitTest()
        Theme.HitArea(cpu, function(self, event)
            if event.Type == 'MouseEnter' then
                row.overPart = 'cpu'
                view:SimSpeedTip(row, cpu)
            elseif event.Type == 'MouseExit' then
                row.overPart = nil
                if view.simTip then
                    view.simTip:Quiet()
                end
            elseif event.Type == 'ButtonPress' and event.Modifiers.Left and row.player and view.api.MeasureSimSpeed and
                row.player.OwnerID == view.api.LocalPlayerID() then
                Theme.ClickSound()
                view.api.MeasureSimSpeed()
                return true
            end
            return false
        end)
        cpu.Left:Set(ColumnLeft(row, 'cpu', layout))
        cpu.Right:Set(ColumnRight(row, 'cpu', layout))
        cpu.Top:Set(row.Top)
        cpu.Bottom:Set(row.Bottom)
        cpu.Width:Set(function() return cpu.Right() - cpu.Left() end)
        cpu.Height:Set(function() return cpu.Bottom() - cpu.Top() end)
        local cpuText = Theme.Text(cpu, '', 12, C.text, true)
        cpuText.Right:Set(cpu.Right)
        LayoutHelpers.AtVerticalCenterIn(cpuText, cpu)
        local cpuTrack = Theme.Rect(cpu, C.line)
        cpuTrack.Left:Set(cpu.Left)
        -- The bar ends before the text, which can be a range such as "-1..+0".
        cpuTrack.Right:Set(function() return math.max(cpu.Left() + Scale(8), cpuText.Left() - Scale(6)) end)
        cpuTrack.Height:Set(Scale(5))
        cpuTrack.Width:Set(function() return cpuTrack.Right() - cpuTrack.Left() end)
        LayoutHelpers.AtVerticalCenterIn(cpuTrack, cpu)
        local cpuFill = Theme.Rect(cpu, C.good)
        cpuFill.Left:Set(cpu.Left)
        cpuFill.Top:Set(cpuTrack.Top)
        cpuFill.Height:Set(Scale(5))
        cpuFill.Depth:Set(function() return cpuTrack.Depth() + 1 end)
        parts.cpu, parts.cpuText, parts.cpuTrack, parts.cpuFill = cpu, cpuText, cpuTrack, cpuFill
    end
    if Column(layout, 'link') then
        parts.link = Theme.Text(row, '', 13, C.muted)
        parts.link.Left:Set(ColumnLeft(row, 'link', layout))
        LayoutHelpers.AtVerticalCenterIn(parts.link, row)
    end
    parts.ping = Theme.Text(row, '', finger and 11 or 13, C.text)
    if finger then
        parts.ping.Left:Set(name.Left)
    else
        parts.ping.Right:Set(ColumnRight(row, 'ping', layout))
    end
    LayoutHelpers.AtVerticalCenterIn(parts.ping, row, under and kUnderName or 0)

    -- Ready: a box, ticked when the player is ready; the player's own box changes it, as FAF's does.
    local ready = Theme.Panel(row, C.clear, C.lineStrong)
    LayoutHelpers.SetDimensions(ready, finger and 24 or 20, finger and 24 or 20)
    CenterOnColumn(ready, row, 'ready', layout)
    LayoutHelpers.AtVerticalCenterIn(ready, row)
    ready.check = Theme.Tick(ready, 20, 14, C.good, 2.6)
    parts.ready = ready

    local menu = Theme.Button(row, '', function()
        if not view:IsOutdated(row) then
            view:OpenSlotMenu(slot, row)
        end
    end, 'ghost', { icon = 'chevronDown', width = Column(layout, 'menu').width, height = finger and 34 or 28 })
    menu.Right:Set(ColumnRight(row, 'menu', layout))
    LayoutHelpers.AtVerticalCenterIn(menu, row)
    menu.onHover = function(over) row.overPart = over and 'menu' or nil end
    parts.menu = menu

    local mark = Theme.Rect(row, C.accent)
    mark.Left:Set(row.Left)
    mark.Top:Set(row.Top)
    mark.Bottom:Set(row.Bottom)
    mark.Width:Set(Scale(3))
    mark.Height:Set(function() return mark.Bottom() - mark.Top() end)
    parts.mark = mark

    -- Clicks: the team, faction and colour pickers and the ready box where FAF's control for them is enabled; a
    -- right click on a native link offers Reconnect. Other right clicks open the slot's menu. A press on an outdated row
    -- does nothing: it was meant for the player whom the row still shows.
    local function Clickable(control, key, onPress)
        Theme.HitArea(control, function(self, event)
            if event.Type == 'MouseEnter' then
                row.overPart = key
                view:PaintHover(row)
            elseif event.Type == 'MouseExit' then
                row.overPart = nil
                view:PaintHover(row)
            elseif event.Type == 'ButtonPress' and view:IsOutdated(row) then
                return true
            elseif event.Type == 'ButtonPress' and event.Modifiers.Left and row.can and row.can[key] then
                Theme.ClickSound()
                onPress()
                return true
            elseif event.Type == 'ButtonPress' and event.Modifiers.Right then
                view:OpenSlotMenu(slot, row)
                return true
            end
            return false
        end).Depth:Set(function() return row.Depth() + 20 end)
    end
    Clickable(team, 'team', function() view:OpenPicker('team', slot, team) end)
    Clickable(faction, 'faction', function() view:OpenPicker('faction', slot, faction) end)
    Clickable(swatch, 'color', function() view:OpenPicker('color', slot, swatch) end)
    Clickable(ready, 'ready', function() view.api.ToggleReady() end)
    local rowArea = Theme.HitArea(row, function(self, event)
        if event.Type == 'MouseEnter' then
            row.over = true
            view:PaintHover(row)
        elseif event.Type == 'MouseExit' then
            row.over = false
            view:PaintHover(row)
        elseif event.Type == 'ButtonPress' and view:IsOutdated(row) then
            return true
        elseif event.Type == 'ButtonPress' and (event.Modifiers.Right or (event.Modifiers.Left and not row.player)) then
            Theme.ClickSound()
            if event.Modifiers.Right and parts.link and event.MouseX >= parts.link.Left()
                and event.MouseX < parts.link.Left() + Scale(Column(layout, 'link').width) and view:OpenLinkMenu(row) then
                return true
            end
            view:OpenSlotMenu(slot, row)
            return true
        end
        return false
    end)
    rowArea.Depth:Set(function() return row.Depth() + 2 end)
    Widgets.FlagTip(flag, rowArea)
    menu.Depth:Set(function() return row.Depth() + 25 end)

    row.parts = parts
    return row
end

local function TeamLabel(team)
    if not team or team <= 1 then
        return 'None'
    end
    return 'Team ' .. (team - 1)
end

local LobbyView = {}
LobbyView.__index = LobbyView

--- A player's link as the game's own links (ScfaNet_Links) or the lobby (FAF's peer status) know it: text, colour.
function LobbyView:LinkOf(player)
    local links = self.links
    if links and links.peers then
        for _, link in links.peers do
            if link.id == tostring(player.OwnerID) or (link.login ~= '' and link.login == player.PlayerName) then
                if link.connected then
                    if link.path == 'relayed' then
                        return 'relay', C.warn, link
                    end
                    return 'direct', C.good, link
                end
                local state = string.lower(link.state or '')
                if state == 'failed' or state == 'closed' then
                    return 'failed', C.bad, link
                end
                return 'linking', C.muted, link
            end
        end
    end
    local peer = self.api.Peer and self.api.Peer(player.OwnerID)
    if peer and peer.status == 'Established' then
        return 'linked', C.muted, nil
    end
    return 'linking', C.muted, nil
end

--- A player's round trip in ms: FAF's lobby ping, or the game's own link's where FAF has none yet.
function LobbyView:PingOf(player, link)
    local ping = self.api.Ping(player.OwnerID)
    if (not ping or ping <= 0) and link and link.rtt and link.rtt >= 0 then
        return math.floor(link.rtt + 0.5)
    end
    return ping
end

--- The rating, the ping and the tag under a name (the phone's layout), those that show one after the other; a name
--- with nothing under it stands in the row's middle.
local function PlaceUnderName(row)
    local p = row.parts
    local shown = {}
    for _, key in { 'rating', 'ping', 'badge' } do
        if p[key].wantShown then
            table.insert(shown, key)
        end
    end
    local now = table.concat(shown, ' ')
    if row.underName == now then
        return
    end
    row.underName = now
    for i, key in shown do
        local before = i > 1 and p[shown[i - 1]]
        p[key].Left:Set(before and function() return before.Right() + Scale(8) end or p.name.Left)
    end
    LayoutHelpers.AtVerticalCenterIn(p.name, row, now ~= '' and 1 - kUnderName or 0)
end

function LobbyView:PaintSlot(row)
    local api = self.api
    local info = api.GameInfo()
    local slot = row.slot
    local player = info.PlayerOptions[slot]
    local fafSlot = api.GUI().slots and api.GUI().slots[slot]
    local p = row.parts
    local closed = info.ClosedSlots[slot]
    local human = player and player.Human
    -- The host owns its AIs too: only a human slot is "mine".
    local mine = human and player.OwnerID == api.LocalPlayerID()
    local withOthers = not api.IsSinglePlayer()
    local flag = human and CountryFlag(player.Country) or nil
    row.player = player
    row.can = {
        color = player and fafSlot and Enabled(fafSlot.color),
        faction = player and fafSlot and Enabled(fafSlot.faction),
        team = player and fafSlot and Enabled(fafSlot.team),
        ready = mine and withOthers and fafSlot and Enabled(fafSlot.ready),
    }
    Theme.SetVisible(p.mark, mine and true or false)
    Theme.SetVisible(p.flag, flag ~= nil)
    Theme.SetVisible(p.team, player ~= nil)
    Theme.SetVisible(p.faction, player ~= nil)
    Theme.SetVisible(p.swatch, player ~= nil)
    local keys = api.SlotMenu(slot)
    Theme.SetVisible(p.menu, (keys ~= nil and table.getn(keys) > 0) or CanFriend(api, player)
        or (api.CanSetResourceBonus and api.CanSetResourceBonus(slot)) and true or false)
    -- The player's income bonus (lobby.lua, player handicap), after the name.
    local bonus = api.ResourceBonus and api.ResourceBonus(player) or 0
    local bonusText = bonus > 0 and ('  +' .. bonus .. '%') or ''
    -- A friend's name moves right for the mark before it; any other row's name sits at its place.
    local isFriend = human and not mine and IsFriend(player.OwnerID)
    local shift = isFriend and 22 or 0
    local picture = nil
    if p.avatar then
        local url = human and Avatars.Of(player.PlayerName) or nil
        picture = url and Avatars.Get(url, row) or nil
        if picture then
            -- only where the name stays whole beside it (the rating and the tag after the name as last painted)
            local clan = player.PlayerClan
            local words = ((clan and clan ~= '') and ('[' .. clan .. '] ') or '') .. (player.PlayerName or '') .. bonusText
            local room = row.firstLeft() - Scale(12) - (row.reserve or 0) - row.Left() - Scale(row.nameLeft + shift)
            if p.name:GetStringAdvance(words) + Scale(Avatars.Width + 6) > room then
                picture = nil
            end
        end
        if picture and row.avatarFile ~= picture then
            row.avatarFile = picture
            p.avatar:SetTexture(picture)
            LayoutHelpers.SetDimensions(p.avatar, Avatars.Width, Avatars.Height)
        end
        if picture and row.avatarShift ~= shift then
            row.avatarShift = shift
            local at = shift
            p.avatar.Left:Set(function() return row.Left() + Scale(row.nameLeft + at) end)
        end
        Theme.SetVisible(p.avatar, picture ~= nil)
        shift = shift + (picture and Avatars.Width + 6 or 0)
    end
    if row.nameShift ~= shift then
        row.nameShift = shift
        p.name.Left:Set(function() return row.Left() + Scale(row.nameLeft + shift) end)
    end
    Theme.SetVisible(p.friend, isFriend and true or false)

    -- Rating, link, ping and ready count for a game with other players only.
    local rated = human and withOthers
    local under = kLayouts[row.layout].under
    Theme.SetVisible(p.rating, rated and true or false)
    Theme.SetVisible(p.ping, (human and withOthers and not (under and mine)) and true or false)
    if p.link then
        Theme.SetVisible(p.link, (human and withOthers) and true or false)
    end
    Theme.SetVisible(p.ready, (human and withOthers) and true or false)
    Theme.SetVisible(p.ready.check, (human and withOthers and player.Ready) and true or false)
    p.ready:SetColors(C.clear, (human and player.Ready) and C.good or
        ((row.can.ready and row.overPart == 'ready') and C.accent or C.lineStrong))

    if p.cpu then
        local entry, measuring = nil, false
        if human and api.SimSpeed then
            entry, measuring = api.SimSpeed(slot)
        end
        local shown = (human and api.SimSpeed ~= nil) and true or false
        Theme.SetVisible(p.cpu, shown)
        Theme.SetVisible(p.cpuText, shown)
        local bar = false
        if shown then
            local SimSpeed = import('/scfa/modules/lua/ui/lobby/simspeed.lua')
            local color = SimSpeedColor(measuring and 'muted' or SimSpeed.Severity(entry))
            Theme.SetText(p.cpuText, SimSpeed.Short(entry, measuring))
            -- A game with carried players (lobby.lua): a carried PC's speed doesn't count for the game's, so the word
            -- stands in its place. The tip says who carries whom.
            if api.CarryPart and api.CarryPart(slot) == 'carried' then
                Theme.SetText(p.cpuText, 'carried')
                color = C.accent
            end
            -- A long range ("-10..+0") in the narrow layout takes the whole column, without the bar.
            bar = p.cpuText.Width() + Scale(14) <= p.cpu.Width()
            Theme.SetColor(p.cpuText, color)
            p.cpuFill:SetSolidColor(color)
            local share = math.max(0.04, SimSpeed.HeldShare(entry))
            if row.cpuShare ~= share then
                row.cpuShare = share
                p.cpuFill.Width:Set(function() return math.floor(p.cpuTrack.Width() * share) end)
            end
            if self.simTip and self.simTipRow == row and self.simTip.saying then
                self:SimSpeedTip(row, p.cpu)
            end
        end
        Theme.SetVisible(p.cpuTrack, bar)
        Theme.SetVisible(p.cpuFill, bar and entry and entry.known and not measuring or false)
    end

    local label
    if player then
        p.swatch:SetColors(PlayerColor(player.PlayerColor),
            (row.can.color and row.overPart == 'color') and C.text or (row.can.color and C.lineStrong or C.clear))
        local factions = fafSlot and fafSlot.AvailableFactions or {}
        local key = factions[player.Faction] or 'random'
        if row.factionKey ~= key then
            row.factionKey = key
            p.faction.icon:SetTexture(FactionIcon(key))
            LayoutHelpers.SetDimensions(p.faction.icon, 18, 18)
        end
        -- The picture alone where the column has no room for the name.
        p.faction:Paint(Column(row.layout, 'faction').width < 100 and '' or FactionName(key), row.can.faction,
            row.overPart == 'faction')
        p.team:Paint(TeamLabel(player.Team), row.can.team, row.overPart == 'team')
        if flag and row.flagFile ~= flag then
            row.flagFile = flag
            p.flag:SetTexture(flag)
            p.flag.country = player.Country
            LayoutHelpers.SetDimensions(p.flag, 20, 14)
        end
        label = player.PlayerName or ''
        if player.PlayerClan and player.PlayerClan ~= '' then
            label = '[' .. player.PlayerClan .. '] ' .. label
        end
        label = label .. bonusText
        -- The player's own proven colour first, then the local player's accent, then a friend's green.
        local friend = human and not mine and IsFriend(player.OwnerID)
        Theme.SetColor(p.name, (human and NameStyle(player.OwnerID)) or (mine and C.accent) or
            (friend and C.good) or C.text)
        Theme.SetText(p.rating, rated and tostring(math.floor(player.PL or 0)) or '')
        if p.games then
            Theme.SetText(p.games, (rated and type(player.NG) == 'number') and tostring(math.floor(player.NG)) or '')
        end
        local seat = self.restoreView and self.restoreView.seats and self.restoreView.seats[slot]
        local otherSeat = human and seat and seat.human and seat.name ~= player.PlayerName
        if otherSeat then
            -- A restored game: an open seat's army goes to whoever sits there; any other saved seat is its player's.
            Theme.SetVisible(p.badge, true)
            p.badge:SetTag(seat.open and ('Plays ' .. seat.name .. "'s army") or (seat.name .. "'s seat"),
                seat.open and C.accent or C.bad)
        elseif not human then
            Theme.SetVisible(p.badge, true)
            p.badge:SetTag('AI', C.violet)
        elseif withOthers and player.OwnerID == api.HostID() then
            Theme.SetVisible(p.badge, true)
            p.badge:SetTag('Host', C.gold)
        else
            Theme.SetVisible(p.badge, false)
        end
        if human and withOthers then
            if mine then
                Theme.SetText(p.ping, '-')
                Theme.SetColor(p.ping, C.subtle)
                if p.link then
                    Theme.SetText(p.link, 'you')
                    Theme.SetColor(p.link, C.subtle)
                end
            else
                local text, color, link = self:LinkOf(player)
                if p.link then
                    Theme.SetText(p.link, text)
                    Theme.SetColor(p.link, color)
                end
                local ping = self:PingOf(player, link)
                Theme.SetText(p.ping, ping and (ping .. ' ms') or '...')
                Theme.SetColor(p.ping, ping and PingColor(ping) or C.subtle)
            end
        end
    else
        label = closed and (info.SpawnMex and info.SpawnMex[slot] and 'Closed - spawn mex' or 'Closed') or 'Open slot'
        Theme.SetColor(p.name, closed and C.bad or C.subtle)
        local seat = self.restoreView and self.restoreView.seats and self.restoreView.seats[slot]
        if seat and seat.human and not closed then
            -- A restored game: a seat kept for the player who was in it at the save, or the army of one who dropped.
            label = seat.open and (seat.name .. "'s army: anyone may take it, else it stays idle") or
                ('Kept for ' .. seat.name)
            Theme.SetColor(p.name, seat.open and C.gold or C.warn)
        end
        Theme.SetText(p.rating, '')
        if p.games then
            Theme.SetText(p.games, '')
        end
        Theme.SetVisible(p.badge, false)
    end
    local lit = row.over or self.mapHoverSlot == slot
    local rest = mine and C.selected or C.panel
    row:SetColors(lit and Theme.HoverOn(rest) or rest, lit and C.lineStrong or C.line)
    if under then
        Theme.SetText(p.name, label)
        PlaceUnderName(row)
        return
    end
    -- The rating and the tag follow the name's own width; the name is cut only where they would reach the team box.
    local reserve = 0
    local ratingColumn = kLayouts[row.layout].rating
    if not ratingColumn and p.rating.shown and p.rating.shown ~= '' then
        reserve = reserve + Scale(8) + p.rating:GetStringAdvance(p.rating.shown)
    end
    if not p.badge:IsHidden() then
        local tag = Scale(8) + p.badge.Width()
        if not ratingColumn and
            p.name.Left() + p.name:GetStringAdvance(label) > row.firstLeft() - Scale(12) - reserve - tag then
            Theme.SetVisible(p.badge, false) -- a narrow table: the whole name rather than the tag
        else
            reserve = reserve + tag
        end
    end
    if row.label ~= label or row.reserve ~= reserve then
        row.label = label
        row.reserve = reserve
        Theme.SetText(p.name, label)
        local advance = p.name:GetStringAdvance(label)
        row.nameAdvance = advance
        p.name.Right:Set(function() return row.firstLeft() - Scale(12) - reserve end)
        if not ratingColumn then
            p.rating.Left:Set(function() return math.min(p.name.Left() + advance, p.name.Right()) + Scale(8) end)
        end
    end
end

--- The player seats Fill with AI fills: empty and not closed, in seat order (`info` is FAF's gameInfo). None until
--- FAF's first slot update for the map: before it, the seats past the map's start spots aren't closed yet.
function OpenSeats(info, numSlots)
    local seats = {}
    if not info.firstUpdateAvailableSlotsDone then
        return seats
    end
    for slot = 1, numSlots do
        if not info.PlayerOptions[slot] and not info.ClosedSlots[slot] then
            table.insert(seats, slot)
        end
    end
    return seats
end

local function OpenAiFillMenu(api, anchor)
    local items = {}
    for _, ai in import('/lua/ui/lobby/aitypes.lua').GetAItypes() do
        table.insert(items, { Strip(ai.name), key = ai.key })
    end
    if table.getn(items) == 0 then return end
    Widgets.Dropdown(anchor, items, function(item)
        if not api.IsHost() or (api.Restore and api.Restore.Active()) then return end
        -- Recheck seats at selection time: someone may have joined while the menu was open.
        for _, slot in OpenSeats(api.GameInfo(), api.NumSlots()) do
            api.SlotAction(slot, item.key, item[1])
        end
    end, { width = 260, maxRows = 16 })
end

local function NativePeer(view, player)
    local api, links = view.api, view.links
    if not player or not player.Human or player.OwnerID == api.LocalPlayerID() or api.IsSinglePlayer()
        or not links or not rawget(_G, 'ScfaNet_ReconnectPeer') then
        return nil
    end
    -- Neither a server session nor the external adapter has a native player link to restart.
    if links.mode ~= 'peer' or links.links ~= 'native' then return nil end
    local _, _, peer = view:LinkOf(player)
    return peer
end

--- Request a reconnect for the displayed peer. Only the side that started the link can offer again.
function LobbyView:OpenLinkMenu(row)
    local link = NativePeer(self, row.player)
    if not link then return false end

    local slot, owner, peerId = row.slot, row.player.OwnerID, link.id
    Widgets.Dropdown(row.parts.link, { { 'Reconnect' } }, function()
        -- Recheck the seat and the native peer. Both can change while the menu is open.
        local current = self.api.GameInfo().PlayerOptions[slot]
        local peer = NativePeer(self, current)
        if not peer or current.OwnerID ~= owner or peer.id ~= peerId then
            self:AddChat(nil, 'That player link is no longer available.', C.warn)
            return
        end
        local now = GetSystemTimeSeconds()
        self.reconnectAfter = self.reconnectAfter or {}
        local remaining = (self.reconnectAfter[peerId] or 0) - now
        if remaining > 0 then
            local wait = string.format('Wait %d s before retrying %s.', math.ceil(remaining), current.PlayerName)
            self:AddChat(nil, wait, C.warn)
            return
        end
        if not ScfaNet_ReconnectPeer(peerId) then
            self:AddChat(nil, 'That player link is no longer available.', C.warn)
            return
        end
        self.reconnectAfter[peerId] = now + kReconnectCooldownSeconds
        -- The binding confirms a local request, not a new offer. An answerer that is already disconnected
        -- keeps waiting; one still negotiating drops the attempt and waits too.
        local status = peer.state == 'disconnected' and (current.PlayerName .. ' is disconnected.') or
            ('Reconnect requested for ' .. current.PlayerName .. '.')
        self:AddChat(nil, status .. ' If we started the link, we retry now. Otherwise we wait for their next offer.')
    end, { width = 144 })
    return true
end

--- The slot's menu, as FAF's name control offers it (GetSlotMenuTables), run through DoSlotBehavior.
function LobbyView:OpenSlotMenu(slot, anchor)
    local keys, strings = self.api.SlotMenu(slot)
    local items = {}
    for i, key in keys or {} do
        local text = Strip(strings[i])
        local color = C.text
        if key == 'remove_to_kik' then
            color = C.bad
        end
        -- FAF's screen lists the income bonuses in the menu itself; here one line opens them.
        if string.sub(key, 1, 10) ~= 'scfa_bonus' then
            table.insert(items, { text, key = key, color = color })
        end
    end
    if self.api.CanSetResourceBonus and self.api.CanSetResourceBonus(slot) then
        table.insert(items, { 'Income bonus...', key = 'scfa_income', color = C.text })
    end
    -- Ours after FAF's: the player into the FAF friends, or out of them.
    local player = self.api.GameInfo().PlayerOptions[slot]
    local friendId = CanFriend(self.api, player) and tostring(player.OwnerID) or nil
    if friendId then
        table.insert(items, { IsFriend(friendId) and 'Remove from friends' or 'Add to friends', key = 'scfa_friend',
            color = C.good })
    end
    if table.getn(items) == 0 then
        return
    end
    local api = self.api
    local view = self
    self.slotMenu = Widgets.Dropdown(anchor, items, function(item)
        if item.key == 'scfa_friend' then
            local ok, why = FafOnline_SetFriend(friendId, not IsFriend(friendId))
            if not ok then
                view:AddChat(nil, 'Friends: ' .. tostring(why))
            end
            socialCache = nil
            view:Refresh()
            return
        end
        if item.key == 'scfa_income' then
            local choices = {}
            local bonusKeys, bonusStrings = api.ResourceBonusChoices(slot)
            for i, key in bonusKeys do
                table.insert(choices, { bonusStrings[i], key = key, color = C.text })
            end
            view.slotMenu = Widgets.Dropdown(anchor, choices, function(choice)
                api.SlotAction(slot, choice.key, choice[1], player or false)
            end, { width = 200 })
            return
        end
        api.SlotAction(slot, item.key, item[1], player or false)
    end, { width = 260, maxRows = 16 })
end

--- Colour, faction or team for a slot, through FAF's own control for it. FAF's controls know the seat alone, so a pick
--- counts only while the player whom the list was opened for has it.
function LobbyView:OpenPicker(kind, slot, anchor)
    local api = self.api
    local fafSlot = api.GUI().slots[slot]
    local items = {}
    local player = api.GameInfo().PlayerOptions[slot]
    local function Pick(control)
        return function(item)
            local now = api.GameInfo().PlayerOptions[slot]
            local person = now and player and now.Human and player.Human
            if not now or now ~= player and not (person and now.OwnerID == player.OwnerID) then
                self:AddChat(nil, 'Seat ' .. slot .. ' changed hands meanwhile. Nothing was changed.')
                return
            end
            control:SetItem(item.key)
            control.OnClick(control, item.key, '')
        end
    end
    if kind == 'color' then
        local colors = import('/lua/gamecolors.lua').GameColors.PlayerColors
        for index, color in colors do
            local free = api.IsColorFree(index, slot)
            table.insert(items, { free and ('Colour ' .. index) or ('Colour ' .. index .. ' (taken)'), key = index,
                swatch = color, color = free and C.text or C.subtle })
        end
        self.slotMenu = Widgets.Dropdown(anchor, items, Pick(fafSlot.color), { width = 200, maxRows = 12 })
    elseif kind == 'faction' then
        for index, key in fafSlot.AvailableFactions or {} do
            table.insert(items, { FactionName(key), key = index, icon = FactionIcon(key) })
        end
        self.slotMenu = Widgets.Dropdown(anchor, items, Pick(fafSlot.faction), { width = 200 })
    elseif kind == 'team' then
        table.insert(items, { 'No team', key = 1 })
        for team = 1, 8 do
            table.insert(items, { 'Team ' .. team, key = team + 1 })
        end
        self.slotMenu = Widgets.Dropdown(anchor, items, Pick(fafSlot.team), { width = 160 })
    end
end

-- ---------------------------------------------------------------------------------------------------------------
-- The map: FAF's own map control, so its start positions take clicks as on FAF's screen.

--- With the redesign's glass on (LobbyView.glass, a faction's key), its card drawn around `panel` instead of the
--- panel's own fill and edges. Added in our engine implementation.
function LobbyView:GlassCard(panel)
    if not self.glass then
        return
    end
    local frame = Frame.Attach(panel, 'card', self.glass, 0)
    if frame then
        panel:SetColors('00000000', '00000000')
        self.glassFrames = self.glassFrames or {}
        table.insert(self.glassFrames, frame)
    end
end

--- With the glass on, `button` (Theme.Button) drawn as the redesign's glass button, red for a way out, its own fill
--- and edge clear; lit while the mouse is over it; `label` in place of the plain look's capitals (a primary button's).
--- Added in our engine implementation.
function LobbyView:GlassButton(button, red, size, label)
    if not self.glass then
        return
    end
    local base = red and 'hbtn_red' or 'hbtn'
    local frame = Frame.Attach(button, base, self.glass, 0)
    if not frame then
        return
    end
    -- under the mouse the lit frame fades in over the resting one, in place of the plain look's wash
    local lit = Group(button)
    LayoutHelpers.FillParent(lit, button)
    Theme.SizeFromEdges(lit)
    lit.Depth:Set(function() return button.Depth() end)
    if Frame.Attach(lit, base .. '_over', self.glass, 0) then
        button:SetLight(Theme.Lightable(lit))
    else
        lit:Destroy()
        button:SetLight(nil)
    end
    local setColors = button.SetColors
    button.SetColors = function(control, fill, line)
        setColors(control, '00000000', '00000000')
    end
    -- the glass has its own corners: the plain look's brackets go (Paint shows them only while they are listed)
    for _, bracket in button.brackets or {} do
        Theme.SetVisible(bracket, false)
    end
    button.brackets = nil
    button:SetColors(button.fill, button.line)
    button:OnGlass()
    if button.text then
        button.text:SetFont(Glass.TitleFont, size or 18)
        if label then
            button.text:SetText(label)
        end
    end
    self.glassFrames = self.glassFrames or {}
    table.insert(self.glassFrames, frame)
end

function LobbyView:BuildMap(parent)
    local view, api = self, self.api
    local card = Theme.Panel(parent, C.panel, C.line)
    Theme.Brackets(card, C.accent)
    self.mapCard = card
    -- The picture's place: under the card's caption, or in a low window (whose tab says Map) in its corner.
    local inset, top = 16, 36
    if self.low then
        inset, top = 10, 10
    elseif self.tight then
        inset, top = 14, 14
    else
        local caption = Theme.Caption(card, 'Map', C.accent)
        LayoutHelpers.AtLeftTopIn(caption, card, 16, 14)
    end
    local size = self.mapSize
    -- The three columns' map: the picture across the card, the name and its lines under it (stacked).
    local stacked = self.columns
    -- About how many characters of the description fit on a line beside the picture (11 px text).
    self.descriptionChars = math.max(self.tight and 14 or 28, math.floor((LayoutHelpers.InvScaleNumber(parent.Width()) -
        (stacked and 0 or size) - 48) / 6.2))
    local ResourceMapPreview = import('/lua/ui/controls/resmappreview.lua').ResourceMapPreview
    local frame = Theme.Panel(card, C.field, C.line)
    LayoutHelpers.SetDimensions(frame, size + 2, size + 2)
    if stacked then
        LayoutHelpers.AtHorizontalCenterIn(frame, card)
        LayoutHelpers.AtTopIn(frame, card, top)
    else
        LayoutHelpers.AtLeftTopIn(frame, card, inset, top)
    end
    local preview = ResourceMapPreview(frame, size, 3, 5)
    LayoutHelpers.AtLeftTopIn(preview, frame, 1, 1)
    preview.Depth:Set(function() return frame.Depth() + 1 end)
    self.preview = preview
    -- In the picture's place while the map isn't here: how far it is, or why it doesn't come.
    self.mapNote = Theme.Paragraph(frame, 13, C.muted)
    self.mapNote.centered = true
    self.mapNote.Left:Set(function() return frame.Left() + Scale(16) end)
    self.mapNote.Right:Set(function() return frame.Right() - Scale(16) end)
    self.mapNote.Top:Set(function()
        return frame.Top() + math.floor((frame.Height() - self.mapNote.Height()) / 2)
    end)
    self.mapNote.Depth:Set(function() return preview.Depth() + 5 end)
    local left = stacked and function() return card.Left() + Scale(inset) end or
        function() return frame.Right() + Scale(inset) end
    local right = function() return card.Right() - Scale(inset) end
    local function Line(size, color, bold, below, gap)
        local cell = Theme.Cell(card, size, color, bold)
        cell.Left:Set(left)
        cell.Right:Set(right)
        cell.Top:Set(function() return below.Bottom() + Scale(gap) end)
        return cell
    end
    self.mapName = Theme.Cell(card, 16, C.text, true)
    self.mapName.Left:Set(left)
    self.mapName.Right:Set(right)
    if stacked then
        self.mapName.Top:Set(function() return frame.Bottom() + Scale(12) end)
    else
        self.mapName.Top:Set(frame.Top)
    end
    self.mapSizeText = Line(12, C.muted, false, self.mapName, 6)
    -- For a map that didn't come, where the lines about it would be.
    self.mapAgain = Theme.Button(card, 'Try again', function() api.FetchMapAgain() end, 'secondary', { width = 110 })
    self.mapAgain.Left:Set(left)
    self.mapAgain.Top:Set(function() return self.mapSizeText.Bottom() + Scale(12) end)
    self.mapPlayers = Line(12, C.muted, false, self.mapSizeText, 2)
    self.mapVersion = Line(12, C.subtle, false, self.mapPlayers, 2)
    self.mapDescription = {}
    local above = self.mapVersion
    -- As many lines of it as the host's button leaves room for on a low window's small card.
    for i = 1, self.low and math.max(0, math.min(3, math.floor((size - (self.api.IsHost() and 38 or 0) - 83) / 14))) or 3 do
        local line = Line(11, C.subtle, false, above, i == 1 and 8 or 1)
        self.mapDescription[i] = line
        above = line
    end
    self.changeMap = Theme.Button(card, 'Change map', function()
        view:OpenMapPicker()
    end, 'secondary', { icon = 'maps', width = 150 })
    self.changeMap.Left:Set(left)
    if self.tight then
        self.changeMap.Left:Set(function() return card.Left() + Scale(inset) end)
        self.changeMap.Width:Set(function() return card.Width() - 2 * Scale(inset) end)
    end
    if stacked or self.tight then
        -- under the spawn chips, which come after the description
        self.changeMap.Top:Set(function() return view.spawnChips.Bottom() + Scale(12) end)
    else
        self.changeMap.Bottom:Set(frame.Bottom)
    end
    if self.low then
        self.changeMap.Width:Set(function() return right() - left() end)
    end
    -- Where everyone starts, as the mockup's skirmish shows it over Change map: four of FAF's spawn settings (the
    -- others stay in All options, and with one of them set no chip is marked). The host's, on a roomy card. Beside the
    -- large picture of a tall window (a tablet's) the column is too narrow for all four in a row beside the label: it
    -- goes above them, and the chips that would pass the card's edge go on a row below, growing up from Change map.
    if not self.low then
        self.spawnChips = Widgets.Chips(card, { { 'fixed', 'Fixed' }, { 'random', 'Random' },
            { 'balanced_flex', 'Balanced' }, { 'balanced', 'Optimal' } }, function(key)
            api.SetOption('TeamSpawn', key)
        end, nil, right)
        self.spawnLabel = Theme.Text(card, 'Spawn', 12, C.muted, true)
        if self.tight then
            left = function() return card.Left() + Scale(inset) end -- a row of their own, under the picture
        end
        self.spawnLabel.Left:Set(left)
        local function Beside()
            return self.spawnLabel.Right() + Scale(10) + self.spawnChips:RowWidth() <= right()
        end
        self.spawnChips.Left:Set(function() return Beside() and self.spawnLabel.Right() + Scale(10) or left() end)
        if stacked or self.tight then
            -- under the description or the picture, with the label over them when they don't fit beside it
            local over = stacked and above or frame
            self.spawnChips.Top:Set(function()
                return over.Bottom() + Scale(14) + (Beside() and 0 or (self.spawnLabel.Height() + Scale(6)))
            end)
            self.spawnChips.Bottom:Set(function() return self.spawnChips.Top() + self.spawnChips.Height() end)
        else
            self.spawnChips.Bottom:Set(function() return self.changeMap.Top() - Scale(10) end)
            self.spawnChips.Top:Set(function() return self.spawnChips.Bottom() - self.spawnChips.Height() end)
        end
        -- Beside the first row, or over the chips.
        self.spawnLabel.Top:Set(function()
            if not Beside() then
                return self.spawnChips.Top() - Scale(6) - self.spawnLabel.Height()
            end
            local first = self.spawnChips.items[1]
            return first.Top() + math.floor((first.Height() - self.spawnLabel.Height()) / 2)
        end)
        if not stacked then
            -- The chips grow up from Change map, on more rows the narrower the card is: the description keeps to the
            -- lines that end above them. A guest has neither, and its description goes down to the picture's end.
            self.descriptionRoom = function()
                local limit = frame.Bottom()
                if api.IsHost() and not self.tight then
                    limit = math.min(self.spawnChips.Top(), self.spawnLabel.Top()) - Scale(8)
                end
                local count = 0
                for i, line in self.mapDescription do
                    if line.Bottom() <= limit then
                        count = i
                    end
                end
                return count
            end
        end
    end
    local last = (stacked or self.tight and self.api.IsHost()) and self.changeMap or frame
    card.Height:Set(function() return last.Bottom() - card.Top() + Scale(inset) end)
end

--- A description cut into at most `count` lines of about `width` characters.
local function DescriptionLines(text, width, count)
    local lines = {}
    if count < 1 then
        return lines
    end
    local current = ''
    local more = false
    for word in string.gfind(text or '', '%S+') do
        if table.getn(lines) >= count then
            more = true
            break
        end
        if string.len(current) + string.len(word) + 1 > width and current ~= '' then
            table.insert(lines, current)
            current = word
        else
            current = current == '' and word or (current .. ' ' .. word)
        end
    end
    if table.getn(lines) < count and current ~= '' then
        table.insert(lines, current)
    elseif current ~= '' then
        more = true
    end
    if more then
        lines[count] = lines[count] .. '...'
    end
    return lines
end

--- The sim-speed tip over a slot's column (simspeed.lua Describe), the whole game's after a player's.
function LobbyView:SimSpeedTip(row, anchor)
    local api = self.api
    if not api.SimSpeed or not row.player or not row.player.Human then
        return
    end
    local SimSpeed = import('/scfa/modules/lua/ui/lobby/simspeed.lua')
    local entry, measuring, all = api.SimSpeed(row.slot)
    local click = row.player.OwnerID == api.LocalPlayerID() and not measuring and
        'Click to measure this PC again (20 to 60 seconds, in the background).' or nil
    -- With carried players: the player's part in the game first.
    local part = api.CarryNote and api.CarryNote(row.slot) or nil
    local text = SimSpeed.Tip(entry, all, measuring, part and click and (part .. '\n\n' .. click) or part or click)
    self.simTip = self.simTip or Theme.Tip(self.root, 380)
    self.simTipRow = row
    self.simTip:Say(text, C.text, anchor)
end

--- The slot whose start position is under the mouse (nil for none): its row lights as under the mouse.
function LobbyView:MapHover(slot)
    local before = self.mapHoverSlot
    if before == slot then
        return
    end
    self.mapHoverSlot = slot
    for _, index in { before, slot } do
        local row = index and self.rows and self.rows[index]
        if row then
            self:PaintHover(row)
        end
    end
end

--- FAF's start positions tell FAF's own (hidden) slot rows of the mouse; ours are told too.
function LobbyView:LightRowsFromMap()
    local view = self
    for slot, marker in self.preview.startPositions or {} do
        local index = slot
        local fafRollover = marker.OnRollover
        marker.OnRollover = function(control, state)
            if state == 'enter' then
                view:MapHover(index)
            elseif state == 'exit' and view.mapHoverSlot == index then
                view:MapHover(nil)
            end
            if fafRollover then
                pcall(fafRollover, control, state)
            end
        end
    end
end

function LobbyView:RefreshMap()
    local api = self.api
    local info = api.GameInfo()
    local file = info.GameOptions.ScenarioFile
    -- Read again once a map that wasn't here is.
    local there = file and DiskGetFileInfo(file) and true or false
    if file and (file ~= self.scenarioFile or there ~= self.scenarioThere) then
        self.scenarioFile, self.scenarioThere = file, there
        local ok, scenario = pcall(MapUtil.LoadScenario, file)
        self.scenario = ok and scenario or false
        if self.scenario then
            Theme.SetText(self.mapName, LOC(self.scenario.name or file))
            local armies = MapUtil.GetArmies(self.scenario) or {}
            local width = self.scenario.size and math.floor(self.scenario.size[1] / 51.2 + 0.5) or 0
            local height = self.scenario.size and math.floor(self.scenario.size[2] / 51.2 + 0.5) or 0
            Theme.SetText(self.mapSizeText, string.format('%d x %d km', width, height))
            Theme.SetText(self.mapPlayers, string.format('%d start positions', table.getn(armies)))
            Theme.SetText(self.mapVersion, self.scenario.map_version and ('Map version ' .. self.scenario.map_version) or '')
        else
            self.pictured = nil
            self.preview:Clear()
            Theme.SetText(self.mapSizeText, file)
            Theme.SetText(self.mapPlayers, '')
            Theme.SetText(self.mapVersion, '')
            for _, cell in self.mapDescription do
                Theme.SetText(cell, '')
            end
        end
    end
    if self.scenario then
        -- cut again when the room for it changes (the chips' rows follow the card's width)
        local room = self.descriptionRoom and self.descriptionRoom() or table.getn(self.mapDescription)
        if self.describedMap ~= self.scenario or self.describedRoom ~= room then
            self.describedMap = self.scenario
            self.describedRoom = room
            local lines = DescriptionLines(LOC(self.scenario.description or ''), self.descriptionChars, room)
            for i, cell in self.mapDescription do
                Theme.SetText(cell, lines[i] or '')
            end
        end
    else
        self.describedMap = nil
    end
    local note, coming = nil, false
    if file and not self.scenario then
        if api.MapFetch then
            note, coming = api.MapFetch()
        end
        Theme.SetText(self.mapName, coming and 'Getting the map' or 'Map not on this computer')
    end
    Theme.SetVisible(self.mapAgain, note and not coming)
    -- A line made while another side is open would draw over it: the note waits for this one.
    if self.mapNote.text ~= (note or '') and not self.preview:IsHidden() then
        self.mapNote:SetText(note or '')
    end
    -- A map hidden under the mouse sends no exit: its row isn't left lit.
    if self.mapHoverSlot and self.preview:IsHidden() then
        self:MapHover(nil)
    end
    -- FAF's picture shows every mark it makes, so a hidden one (another side is open) gets them when it shows again.
    if self.scenario and not self.preview:IsHidden() then
        if self.pictured ~= self.scenario then
            self.pictured = self.scenario
            self:MapHover(nil)
            self.preview:SetScenario(self.scenario, true)
            pcall(api.ConfigureMapListeners, self.preview, self.scenario)
            self:LightRowsFromMap()
        end
        pcall(api.ShowMapPositions, self.preview, self.scenario)
    end
    local host = api.IsHost()
    Theme.SetVisible(self.changeMap, host)
    self.changeMap:SetEnabled(host and Enabled(api.GUI().gameoptionsButton))
    if self.spawnChips then
        Theme.SetVisible(self.spawnChips, host)
        -- On the shortest card the version, then the chips' label, give way to the lines and chips around them.
        local tight = host and not self.columns and not self.tight
        local versionFits = not tight or self.mapVersion.Bottom() + Scale(4) <= self.spawnChips.Top()
        Theme.SetVisible(self.mapVersion, versionFits)
        local last = versionFits and self.mapVersion:GetText() ~= '' and self.mapVersion or self.mapPlayers
        Theme.SetVisible(self.spawnLabel, host and (not tight or last.Bottom() <= self.spawnLabel.Top()))
        local spawn = api.GameInfo().GameOptions.TeamSpawn
        if self.spawnChips.chosen ~= spawn then
            self.spawnChips:Set(spawn)
        end
    end
end

--- Maps on this computer by name; the pick goes through what FAF's map dialog does for the host.
--- A skirmish's maps in the band where a game with others has its chat (the mockup's skirmish): a search, then each
--- map with its size and players; a click plays it. Size and players are read for the rows on screen only.
function LobbyView:BuildMapList(panel)
    local api = self.api
    local view = self
    local caption = Theme.Caption(panel, 'Maps', C.accent)
    LayoutHelpers.AtLeftTopIn(caption, panel, 14, 10)
    -- while a picked map is read: its row is marked at once and these dots run by the caption
    local loader = Theme.Loader(panel, C.accent, true)
    loader.Left:Set(function() return caption.Right() + Scale(10) end)
    loader.Top:Set(function() return caption.Top() + math.floor((caption.Height() - loader.Height()) / 2) end)
    Theme.SetVisible(loader, false)
    loader:SetNeedsFrameUpdate(false)
    local search = Theme.TextField(panel, 300, 'Search maps', 'search', 40)
    search.Left:Set(function() return panel.Left() + Scale(10) end)
    search.Top:Set(function() return caption.Bottom() + Scale(10) end)
    local facts = {}
    local function Facts(path)
        if facts[path] == nil then
            local _, _, folder = string.find(path, '^/maps/([^/]+)/')
            local scenario = folder and Widgets.LocalScenario(folder)
            if scenario then
                local armies = MapUtil.GetArmies(scenario) or {}
                facts[path] = { name = scenario.name and LOC(scenario.name) or folder,
                    km = scenario.size and math.floor(scenario.size[1] / 51.2 + 0.5) or 0, players = table.getn(armies) }
            else
                facts[path] = { name = folder or path, km = 0, players = 0 }
            end
        end
        return facts[path]
    end
    local list = Widgets.VirtualList(panel, {
        { 'Map', 0.64, function(item) return Facts(item.path).name end, least = 110 },
        { 'Size', 0.18, function(item)
            local km = Facts(item.path).km
            return km > 0 and (km .. ' km') or ''
        end, C.muted, least = 56 },
        { 'Players', 0.18, function(item)
            local players = Facts(item.path).players
            return players > 0 and tostring(players) or ''
        end, C.muted },
    }, function(item)
        view:PickListedMap(item)
    end, { sort = false })
    -- Players and size: chips as the mockup's skirmish shows them; a filter reads every map's facts, a few a frame
    local filters = { players = 'any', size = 'any' }
    local Fill
    local function FilterRow(labelText, entries, field, above)
        local label = Theme.Text(panel, labelText, 12, C.muted, true)
        local chips = Widgets.Chips(panel, entries, function(key)
            filters[field] = key
            list:ResetScroll()
            Fill()
        end)
        chips:Set('any')
        chips.Left:Set(function() return panel.Left() + Scale(78) end)
        chips.Top:Set(function() return above.Bottom() + Scale(8) end)
        label.Left:Set(function() return panel.Left() + Scale(14) end)
        label.Top:Set(function() return chips.Top() + math.floor((chips.Height() - label.Height()) / 2) end)
        return chips
    end
    local playerChips = FilterRow('Players', { { 'any', 'Any' }, { 2, '2' }, { 4, '4' }, { 6, '6' }, { 8, '8+' } },
        'players', search)
    local sizeChips = FilterRow('Size', { { 'any', 'Any' }, { 5, '5' }, { 10, '10' }, { 20, '20' }, { 40, '40' },
        { 80, '80' } }, 'size', playerChips)
    -- The list is under the filters where it has three rows there. In a lower panel (a tablet, a window of 1280x720) it
    -- is beside them, from the panel's top, unless that leaves the maps' names too little width.
    local function FiltersRight()
        return math.max(playerChips.Left() + playerChips.Width(), sizeChips.Left() + sizeChips.Width())
    end
    local function Beside()
        local rows = list.header.Height() + Scale(4 + 3 * Theme.RowHeight())
        return sizeChips.Bottom() + Scale(8) + rows > panel.Bottom() - Scale(8) and
            panel.Right() - FiltersRight() >= Scale(160)
    end
    search.Right:Set(function() return Beside() and FiltersRight() or panel.Right() - Scale(10) end)
    search.Width:Set(function() return search.Right() - search.Left() end)
    list.Left:Set(function() return Beside() and FiltersRight() + Scale(10) or panel.Left() + Scale(6) end)
    list.Right:Set(function() return panel.Right() - Scale(6) end)
    list.Top:Set(function() return Beside() and panel.Top() + Scale(10) or sizeChips.Bottom() + Scale(8) end)
    self.mapChips = { players = playerChips, size = sizeChips }
    list.Bottom:Set(function() return panel.Bottom() - Scale(8) end)
    --- A row clicked: that map, unless it is the one the game has. FAF's lobby reads the map on this thread, so the
    --- row and the dots show the pick first, and the map is set two frames later.
    function view:PickListedMap(item)
        if self.mapPending or string.lower(api.GameInfo().GameOptions.ScenarioFile or '') == item.key then
            return
        end
        self.mapPending = item.key
        list.selectedKey = item.key
        list:Paint()
        Theme.SetVisible(loader, true)
        loader:SetNeedsFrameUpdate(true)
        ForkThread(function()
            WaitFrames(2)
            api.SetMap(item.path)
            view.mapPending = nil
            if not IsDestroyed(loader) then
                Theme.SetVisible(loader, false)
                loader:SetNeedsFrameUpdate(false)
            end
        end)
    end
    local paths = {}
    for _, path in DiskFindFiles('/maps', '*_scenario.lua') do
        table.insert(paths, path)
    end
    table.sort(paths, function(a, b) return string.lower(a) < string.lower(b) end)
    -- 2 is two players, 4 three or four, 6 five or six, 8 seven and more (a one-player map shows under Any only); a
    -- size is that size, 80 is 80 km and more
    local function Fits(fact)
        local players, km = filters.players, filters.size
        local fewest = players == 2 and 2 or (players ~= 'any' and players - 1)
        if players ~= 'any' and not (fact.players >= fewest and (players == 8 or fact.players <= players)) then
            return false
        end
        if km ~= 'any' and not (fact.km == km or (km == 80 and fact.km >= 80)) then
            return false
        end
        return true
    end
    local reading = nil
    local function ReadFacts()
        -- every map's facts, two a frame (a map takes 1.3 ms on average to read, some 6 ms), so a filter can sort
        -- them out without stopping the frame; dots meanwhile, and the list filled again every 30 maps
        if reading then
            return
        end
        reading = ForkThread(function()
            Theme.SetVisible(loader, true)
            loader:SetNeedsFrameUpdate(true)
            local count = 0
            for _, path in paths do
                if facts[path] == nil then
                    Facts(path)
                    count = count + 1
                    if math.mod(count, 2) == 0 then
                        WaitFrames(1)
                        if IsDestroyed(panel) then
                            return
                        end
                    end
                    if math.mod(count, 30) == 0 then
                        Fill()
                    end
                end
            end
            if not IsDestroyed(loader) and not view.mapPending then
                Theme.SetVisible(loader, false)
                loader:SetNeedsFrameUpdate(false)
            end
            Fill()
        end)
    end
    Fill = function()
        local filter = string.lower(search.edit:GetText())
        local filtered = filters.players ~= 'any' or filters.size ~= 'any'
        if filtered then
            ReadFacts()
        end
        local items = {}
        for _, path in paths do
            if (filter == '' or string.find(string.lower(path), filter, 1, true) or
                (facts[path] and string.find(string.lower(facts[path].name), filter, 1, true))) and
                (not filtered or (facts[path] and Fits(facts[path]))) then
                table.insert(items, { key = string.lower(path), path = path })
            end
        end
        list:SetItems(items)
    end
    search:OnChange(function()
        list:ResetScroll()
        Fill()
    end)
    Fill()
    self.mapList = list
    --- The map the game has now is the one marked, and shown in the list (Refresh).
    function view:MarkMapList()
        if self.mapPending then
            return -- the picked row stays marked until the map is set
        end
        local current = string.lower(self.api.GameInfo().GameOptions.ScenarioFile or '')
        if self.mapList.selectedKey ~= current then
            self.mapList.selectedKey = current
            local index = self.mapList:IndexOf(current)
            if index then
                self.mapList:ScrollSetTop(nil, index - 3)
            end
            self.mapList:Paint()
        end
    end
    self:MarkMapList()
    return list
end

function LobbyView:OpenMapPicker()
    local api = self.api
    local view = self
    local frameWidth, frameHeight = Widgets.FrameUnits()
    local cover = Widgets.Modal(self.root, math.min(760, frameWidth - 24), math.max(420, math.min(560, frameHeight - 24)))
    local panel = cover.panel
    -- A low window's lines go to the list.
    local low = Theme.Low()
    local top, foot = low and 50 or 64, low and 14 or 20
    local head = Theme.Title(panel, 'Change map', 18)
    LayoutHelpers.AtLeftTopIn(head, panel, 24, low and 14 or 20)
    local frame = Theme.Panel(panel, C.field, C.line)
    LayoutHelpers.SetDimensions(frame, 180, 180)
    LayoutHelpers.AtLeftTopIn(frame, panel, 24, top)
    Widgets.MapPicture(frame)
    local title = Theme.Cell(panel, 15, C.text, true)
    title.Left:Set(function() return frame.Left() end)
    title.Right:Set(function() return frame.Right() end)
    title.Top:Set(function() return frame.Bottom() + Scale(10) end)
    local info = Theme.Cell(panel, 12, C.muted)
    info.Left:Set(title.Left)
    info.Right:Set(title.Right)
    info.Top:Set(function() return title.Bottom() + Scale(4) end)
    local search = Theme.TextField(panel, 300, 'Search maps', 'search', 40)
    search.Left:Set(function() return panel.Left() + Scale(228) end)
    search.Right:Set(function() return panel.Right() - Scale(24) end)
    search.Width:Set(function() return search.Right() - search.Left() end)
    LayoutHelpers.AtTopIn(search, panel, top)
    local names = {}
    local function NameOf(path)
        if names[path] == nil then
            local ok, scenario = pcall(MapUtil.LoadScenario, path)
            names[path] = ok and scenario and scenario.name and LOC(scenario.name) or false
        end
        return names[path] or path
    end
    local function Folder(path)
        local _, _, folder = string.find(path or '', '^/maps/([^/]+)/')
        return folder and string.lower(folder) or path
    end
    local paths = {}
    for _, path in DiskFindFiles('/maps', '*_scenario.lua') do
        table.insert(paths, path)
    end
    table.sort(paths)
    local chosen = false
    local function Show(item)
        chosen = item
        frame:SetMap(Folder(item.path))
        Theme.SetText(title, NameOf(item.path))
        local scenario = Widgets.LocalScenario(Folder(item.path))
        if scenario and scenario.size then
            local armies = MapUtil.GetArmies(scenario) or {}
            Theme.SetText(info, string.format('%d x %d km  -  %d players', math.floor(scenario.size[1] / 51.2 + 0.5),
                math.floor(scenario.size[2] / 51.2 + 0.5), table.getn(armies)))
        else
            Theme.SetText(info, Folder(item.path))
        end
    end
    local list = Widgets.VirtualList(panel, {
        { 'Map', 0.64, function(item) return NameOf(item.path) end },
        { 'Folder', 0.36, function(item) return Folder(item.path) end, C.subtle },
    }, function(item, double)
        Show(item)
        if double then
            api.SetMap(item.path)
            cover:Destroy()
        end
    end)
    list.Left:Set(search.Left)
    list.Right:Set(search.Right)
    list.Top:Set(function() return search.Bottom() + Scale(10) end)
    list.Bottom:Set(function() return panel.Bottom() - Scale(foot + 50) end)
    local currentFile = string.lower(api.GameInfo().GameOptions.ScenarioFile or '')
    local function Fill()
        local filter = string.lower(search.edit:GetText())
        local items = {}
        for _, path in paths do
            if filter == '' or string.find(string.lower(path), filter, 1, true) or
                string.find(string.lower(names[path] or ''), filter, 1, true) then
                table.insert(items, { key = string.lower(path), path = path })
            end
        end
        list:SetItems(items)
    end
    search:OnChange(function()
        list:ResetScroll()
        Fill()
    end)
    list.selectedKey = currentFile
    Fill()
    for _, item in list.items do
        if item.key == currentFile then
            list:ScrollSetTop(nil, list:IndexOf(item.key) - 3)
            Show(item)
        end
    end
    local cancel = Theme.Button(panel, 'Cancel', function() cover:Destroy() end, 'secondary', { width = 120 })
    LayoutHelpers.AtRightIn(cancel, panel, 24)
    LayoutHelpers.AtBottomIn(cancel, panel, foot)
    local pick = Theme.Button(panel, 'Use this map', function()
        local item = list:Selected() or chosen
        if item then
            api.SetMap(item.path)
        end
        cover:Destroy()
    end, 'primary', { width = 170 })
    pick.Right:Set(function() return cancel.Left() - Scale(12) end)
    LayoutHelpers.AtBottomIn(pick, panel, foot)
end

-- ---------------------------------------------------------------------------------------------------------------
-- Multiplayer saves (issue #576): the host picks a save to continue; the newest first.

function LobbyView:OpenSaves()
    local restore = self.api and self.api.Restore
    if not restore then
        return
    end
    local saves = {}
    for _, save in restore.List() or {} do
        table.insert(saves, 1, save)
    end
    local rest = 150 + (restore.Active() and 46 or 0) -- all but the saves' rows
    local shown = math.min(table.getn(saves), 7, math.floor((Widgets.DialogHeight(1000) - rest) / 46))
    local cover = Widgets.Modal(self.root, 640, rest + math.max(shown, 1) * 46)
    local panel = cover.panel
    local title = Theme.Title(panel, 'Continue a saved game', 18, C.text)
    LayoutHelpers.AtLeftTopIn(title, panel, 24, 20)
    local note = Theme.Text(panel, 'Every player of the save takes their seat again; the game goes on where it was saved.',
        12, C.muted)
    LayoutHelpers.AtLeftIn(note, panel, 24)
    note.Top:Set(function() return title.Bottom() + Scale(6) end)
    local above = note
    local view = self
    self.saveButtons = {}
    if shown == 0 then
        local none = Theme.Text(panel, 'No multiplayer saves yet.', 14, C.text)
        LayoutHelpers.AtLeftIn(none, panel, 24)
        none.Top:Set(function() return note.Bottom() + Scale(16) end)
        above = none
    end
    for i = 1, shown do
        local save = saves[i]
        local names = {}
        for _, player in save.players or {} do
            table.insert(names, player.name)
        end
        local label = string.format('%s  -  %d:%02d  -  %s', tostring(save.map), math.floor((save.gameSeconds or 0) / 60),
            math.mod(math.floor(save.gameSeconds or 0), 60), table.concat(names, ', '))
        if not save.sameBuild then
            label = label .. '  (another version)'
        end
        local button = Theme.Button(panel, label, function()
            local ok, why = restore.Start(save.path)
            if not ok then
                view:AddChat(nil, "The save can't be restored: " .. tostring(why))
            end
            cover:Destroy()
        end, 'secondary', { width = 592, height = 38 })
        button:SetEnabled(save.sameBuild and true or false)
        button.saveLabel = label
        table.insert(self.saveButtons, button)
        LayoutHelpers.AtLeftIn(button, panel, 24)
        local prev = above
        button.Top:Set(function() return prev.Bottom() + Scale(10) end)
        above = button
    end
    if restore.Active() then
        local fresh = Theme.Button(panel, 'Back to a new game', function()
            restore.Stop()
            cover:Destroy()
        end, 'ghost', { width = 220 })
        LayoutHelpers.AtLeftIn(fresh, panel, 24)
        LayoutHelpers.AtBottomIn(fresh, panel, 20)
    end
    local cancel = Theme.Button(panel, 'Cancel', function() cover:Destroy() end, 'secondary', { width = 120 })
    LayoutHelpers.AtRightIn(cancel, panel, 24)
    LayoutHelpers.AtBottomIn(cancel, panel, 20)
end

-- ---------------------------------------------------------------------------------------------------------------
-- The game options: FAF's option definitions and the lobby's values; the host changes them with SetGameOption.

function LobbyView:OptionRows()
    local api = self.api
    local info = api.GameInfo()
    local options = import('/lua/ui/lobby/lobbyoptions.lua')
    local rows = {}
    local changed = 0
    local function Add(definitions)
        for _, option in definitions or {} do
            if not (option.mponly and api.IsSinglePlayer()) and option.values and table.getn(option.values) > 1 then
                local currentValue = info.GameOptions[option.key]
                local text = ''
                local isDefault = false
                for index, value in option.values do
                    local key = ValueKey(value)
                    if key == currentValue or tostring(key) == tostring(currentValue) then
                        text = ValueText(value.text or option.value_text, key)
                        isDefault = index == option.default
                    end
                end
                if not isDefault then
                    changed = changed + 1
                end
                if not (self.onlyChanged and isDefault) then
                    table.insert(rows, { key = option.key, label = Strip(option.label), value = text, option = option,
                        color = isDefault and C.muted or C.accent })
                end
            end
        end
    end
    Add(options.globalOpts)
    Add(options.teamOptions)
    Add(options.AIOpts)
    if self.scenario and self.scenario.options then
        Add(self.scenario.options)
    end
    return rows, changed
end

function LobbyView:OpenOption(item, anchor)
    local api = self.api
    if not api.IsHost() then
        return
    end
    local items = {}
    for _, value in item.option.values do
        table.insert(items, { ValueText(value.text or item.option.value_text, ValueKey(value)), key = ValueKey(value) })
    end
    Widgets.Dropdown(anchor, items, function(picked)
        api.SetOption(item.key, picked.key)
    end, { width = 300, maxRows = 12 })
end

-- ---------------------------------------------------------------------------------------------------------------
-- Chat: FAF's chat lines as they arrive (the hook passes AddChatText on), and a field that sends through FAF's.

function LobbyView:AddChat(name, text, color)
    table.insert(self.chat, { name = name, text = text, color = color })
    if table.getn(self.chat) > 200 then
        table.remove(self.chat, 1)
    end
    if name and self.sides and self.side ~= 'chat' then
        self.unread = self.unread + 1
    end
    self:PaintChat()
end

local kChatTop = 30 -- the first chat line, under the panel's caption
local kChatLine = 18
local kChatIndent = 12 -- where a message goes on that is longer than a line
local kChatMaxRows = 200 -- as many as the chat keeps

--- The top of chat line `i`.
function LobbyView:ChatRowTop(i, unshifted)
    if unshifted then
        local parent = self.chatHistory or self.chatPanel
        local base = self.chatHistory and 0 or Scale(self.sides and 8 or kChatTop)
        return parent.Top() + base + (i - 1) * Scale(kChatLine)
    end
    local parent = self.chatContent or self.chatHistory or self.chatPanel
    local base = (self.chatContent or self.chatHistory) and 0 or Scale(self.sides and 8 or kChatTop)
    return parent.Top() + base + (i - 1) * Scale(kChatLine)
end

--- How many chat lines fit above the input field now (fewer when a bigger map adds player rows, more in a taller
--- window).
function LobbyView:ChatFit()
    local fit = 0
    while fit < kChatMaxRows and self:ChatRowTop(fit + 1, true) + Scale(kChatLine) <= self.chatField.Top() do
        fit = fit + 1
    end
    return fit
end

--- Chat line `i`'s two cells, made the first time the panel has room for it: the panel's height isn't known yet
--- when the view is built, so rows made then from it could be a single one (#520).
function LobbyView:ChatRow(i)
    local row = self.chatRows[i]
    if row then
        return row
    end
    local chat = self.chatContent or self.chatHistory or self.chatPanel
    local nameCell = Theme.Text(chat, '', 12, C.accent, true)
    LayoutHelpers.AtLeftIn(nameCell, self.chatPanel, 14)
    nameCell.Top:Set(function() return self:ChatRowTop(i) end)
    local textCell = Theme.Cell(chat, 12, C.text)
    textCell.Left:Set(function() return nameCell.Right() + Scale(8) end)
    textCell.Right:Set(function() return self.chatPanel.Right() - Scale(14) end)
    textCell.Top:Set(nameCell.Top)
    if self.chatPanel:IsHidden() then
        -- A new control draws although its page is hidden (classic view): it shows with the page (Theme.SetVisible).
        nameCell:Hide()
        textCell:Hide()
    end
    row = { name = nameCell, text = textCell }
    self.chatRows[i] = row
    return row
end

--- The chat in lines as the panel shows them: a message too long for one goes on under itself.
function LobbyView:ChatLines()
    local WrapText = import('/lua/maui/text.lua').WrapText
    local cells = self:ChatRow(1)
    local width = self.chatPanel.Width() - Scale(28)
    local function Advance(piece)
        return cells.text:GetStringAdvance(piece)
    end
    local lines = {}
    for _, message in self.chat do
        if message.wrappedTo ~= width then
            message.wrappedTo = width
            local name = message.name and cells.name:GetStringAdvance(message.name .. ':') + Scale(8) or 0
            message.lines = WrapText(message.text or '', function(line)
                return width - (line == 1 and name or Scale(kChatIndent))
            end, Advance)
        end
        for i, text in message.lines do
            table.insert(lines, { message = message, first = i == 1, text = text })
        end
    end
    return lines
end

function LobbyView:PaintChat(fromScroller)
    local lines = self:ChatLines()
    local count = table.getn(lines)
    -- The lines above the input field.
    local fit = self:ChatFit()
    self.chatFit = fit
    local externalChange = self.paintedChatBack ~= nil and self.chatBack ~= self.paintedChatBack
    -- Scrolled back (chatBack lines from the newest), the same lines stay on screen when new ones come.
    if self.chatBack > 0 then
        self.chatBack = self.chatBack + count - self.chatCount
    end
    self.chatBack = math.max(0, math.min(self.chatBack, math.max(0, count - fit)))
    self.chatCount = count
    if not fromScroller and self.chatScroller then
        local maxBack = math.max(0, count - fit)
        local prevMaxBack = self.chatScroller:Max()
        self.chatScroller:SetMax(maxBack, true)
        if self.paintedChatBack == nil or externalChange or
            (self.chatBack == 0 and math.abs(self.chatScroller:Target() - self.chatScroller:Current()) <= 0.004) then
            self.chatScroller:Sync(maxBack - self.chatBack)
        elseif self.chatBack == 0 and maxBack > prevMaxBack and
            math.abs(self.chatScroller:Target() - prevMaxBack) <= 0.004 then
            self.chatScroller:ScrollTo(maxBack)
        end
    end
    self.paintedChatBack = self.chatBack
    local baseBack = math.floor(self.chatBack)
    local fracBack = self.chatBack - baseBack
    local shift = fracBack > 0 and 1 or 0
    local shiftPx = math.floor((shift - fracBack) * Scale(kChatLine) + 0.5)
    self.chatScrollShift = shiftPx
    if self.chatContent and self.chatHistory then
        self.chatContent:SetShift(shiftPx)
    end
    local needed = self.chatHistory and (fit + shift) or fit
    for i = 1, needed do
        self:ChatRow(i)
    end
    for i, loopRow in self.chatRows do
        -- Lua 5.0 keeps one loop variable for every pass: the closure below needs its own copy.
        local row = loopRow
        local inside = i <= needed
        local line = inside and lines[count - baseBack - fit + i - shift] or nil
        local named = line ~= nil and line.first and line.message.name ~= nil
        Theme.SetVisible(row.text, inside)
        Theme.SetVisible(row.name, named)
        if line then
            Theme.SetText(row.name, named and (line.message.name .. ':') or '')
            Theme.SetColor(row.name, line.message.color or C.accent)
            Theme.SetText(row.text, line.text)
            Theme.SetColor(row.text, line.message.name and C.text or C.muted)
            row.text.Left:Set(function()
                return named and row.name.Right() + Scale(8) or row.name.Left() + Scale(line.first and 0 or kChatIndent)
            end)
        else
            Theme.SetText(row.text, '')
        end
    end
end

-- ---------------------------------------------------------------------------------------------------------------
-- A low or a tight window: the map, the options and the chat (a skirmish: the maps) take turns beside the players.

--- Shows one of them ('map', 'options', 'chat').
function LobbyView:ShowSide(key)
    self.side = key
    self:MapHover(nil) -- the mouse is on a tab, not on the map
    for name, side in self.sides do
        Theme.SetVisible(side, name == key)
    end
    self:PaintTabs()
end

--- The tabs with the options changed from FAF's defaults and the messages that came since the chat was last open.
function LobbyView:PaintTabs()
    if self.side == 'chat' then
        self.unread = 0
    end
    self.tabs:Set(self.side, { options = self.changedOptions > 0 and self.changedOptions or nil,
        chat = self.unread > 0 and self.unread or nil })
end

-- ---------------------------------------------------------------------------------------------------------------
-- Building and refreshing.

-- Where the screen's parts are, in units. A low window has margins as wide as a phone's camera hole, and its header in
-- one line; its foot leaves the engine's build line (DrawLobbyBuildLabel) free.
local kRoomy = { sides = 28, titleSize = 22, title = 16, subtitle = 46, tags = 22, buttons = 16, line = 70, columns = 14,
    foot = 24, observers = 12 }
local kLow = { sides = 36, titleSize = 16, title = 4, subtitle = 25, tags = 6, buttons = 5, line = 44, columns = 6,
    foot = 18, observers = 6 }

--- The window's size in units, as text: another one than the screen was built for lays it out again (Refresh).
function WindowKey()
    local width, height = Widgets.FrameUnits()
    return math.floor(width) .. ' x ' .. math.floor(height)
end

--- Whether the panels take turns under tabs in this window with these seats (RoomFor).
function LobbyView:WantsTabs()
    local width, height = Widgets.FrameUnits()
    local _, tabs = RoomFor(width, height, self.api.NumSlots())
    return tabs
end

--- Whether the screen has to be laid out again: the window has another size and kept it since the last look, or the map
--- has more or fewer seats than this layout is for. Not under a page, a dialog, a list or the main menu, which would
--- close, nor while a phone's keyboard makes the window lower.
function LobbyView:LayoutIsOld()
    for _, page in { self.browser, self.optionsPage, self.modsPage } do
        if page and not IsDestroyed(page) then
            return false
        end
    end
    if Widgets.OpenOver(self.root) then
        return false
    end
    if self.low ~= Theme.Low() then
        return true
    end
    local key = WindowKey()
    local settled = key == self.seenWindow
    self.seenWindow = key
    if key ~= self.builtFor then
        if self.low and Theme.Touch() then
            return false
        end
        return settled
    end
    return not self.low and self:WantsTabs() ~= self.tight
end

function LobbyView:Build()
    local api = self.api
    local view = self
    local low = Theme.Low()
    self.low = low
    local tight = not low and self:WantsTabs()
    self.tight = tight
    local tabbed = low or tight
    self.builtFor = WindowKey()
    local at = low and kLow or kRoomy
    local fafGui = api.GUI()
    local root = Group(fafGui, 'scfa-re lobby')
    LayoutHelpers.FillParent(root, fafGui)
    root.Width:Set(function() return root.Right() - root.Left() end)
    root.Height:Set(function() return root.Bottom() - root.Top() end)
    -- Over everything FAF's screen has; its later popups go over this, also over a screen that is laid out again.
    self.depth = self.depth or GetFrame(0):GetTopmostDepth() + 1
    root.Depth:Set(self.depth)
    self.root = root
    Anim.Attach(root)
    -- Takes every click over FAF's screen underneath.
    local back = Theme.Rect(root, C.page)
    LayoutHelpers.FillParent(back, root)
    Theme.SizeFromEdges(back)
    back.HandleEvent = function(self, event)
        return true
    end
    -- The redesign's glass (the remastered interface, Options > Interface) in a roomy window: the notched window
    -- around the screen here, a glass card on each panel (GlassCard). The faction is the player's skin. Not in the
    -- Modern look (the Android app), whose panels stay plain.
    local skin = UIUtil.GetCurrentSkinName and UIUtil.GetCurrentSkinName() or 'uef'
    local modern = import('/scfa/modules/lua/ui/launcher/look.lua').Modern()
    self.glass = not low and not modern and Remaster.Enabled() and rawget(_G, 'ScfaUi_Svg') and
        Frame.Has('holo', skin) and skin or nil
    if self.glass then
        local shell = Group(root)
        shell:DisableHitTest()
        shell.Left:Set(function() return root.Left() + Scale(8) end)
        shell.Right:Set(function() return root.Right() - Scale(8) end)
        shell.Top:Set(function() return root.Top() + Scale(4) end)
        shell.Bottom:Set(function() return root.Bottom() - Scale(22) end) -- over the build's line
        Theme.SizeFromEdges(shell)
        self.shellFrame = Frame.Attach(shell, 'holo', skin, 0)
        -- the footer's buttons inside the window's lower edge
        at = { sides = kRoomy.sides, titleSize = kRoomy.titleSize, title = kRoomy.title, subtitle = kRoomy.subtitle,
            tags = kRoomy.tags, buttons = kRoomy.buttons, line = kRoomy.line, columns = kRoomy.columns, foot = 46,
            observers = kRoomy.observers }
    end

    -- Header: the game's name, what it is, its tags, and the ways out.
    self.title = Theme.Text(root, '', at.titleSize, C.text, true)
    LayoutHelpers.AtLeftTopIn(self.title, root, at.sides, at.title)
    self.subtitle = Theme.Text(root, '', 12, C.muted)
    LayoutHelpers.AtLeftTopIn(self.subtitle, root, at.sides, at.subtitle)
    if self.glass then
        self.title:SetFont(Glass.TitleFont, 30)
        LayoutHelpers.AtHorizontalCenterIn(self.title, root)
        LayoutHelpers.AtHorizontalCenterIn(self.subtitle, root)
        self.title.Top:Set(function() return root.Top() + Scale(10) end)
        self.subtitle.Top:Set(function() return view.title.Bottom() + Scale(4) end)
    end
    if tabbed then
        LayoutHelpers.AtLeftIn(self.title, root, at.sides)
        LayoutHelpers.AtLeftIn(self.subtitle, root, at.sides)
        -- Both end before the buttons, however long a host's title is.
        for _, loopText in { self.title, self.subtitle } do
            local text = loopText
            Theme.Clip(text)
            text.Width:Set(function() return math.min(math.ceil(text.TextAdvance()) + 1, view.headerEnd() - text.Left()) end)
        end
    end
    self.headerTags = {}
    for i = 1, 7 do
        local tag = Theme.Tag(root, '', C.muted)
        LayoutHelpers.AtTopIn(tag, root, at.tags)
        if i == 1 then
            tag.Left:Set(function() return view.title.Right() + Scale(18) end)
        else
            local before = self.headerTags[i - 1]
            tag.Left:Set(function() return before.Right() + Scale(8) end)
        end
        self.headerTags[i] = tag
    end
    local leave = Theme.Button(root, 'Leave', function()
        local exit = api.GUI().exitButton
        if exit then
            exit.OnClick(exit)
        end
    end, 'danger', { icon = 'logout', width = low and 100 or 150, height = not low and 44 or nil })
    self.leave = leave
    if low then
        LayoutHelpers.AtRightTopIn(leave, root, at.sides, at.buttons)
    else
        LayoutHelpers.AtLeftIn(leave, root, at.sides)
        leave.Bottom:Set(function() return root.Bottom() - Scale(at.foot) end)
    end
    local classic = Theme.Button(root, 'Classic view', function()
        view:SetClassic(true)
    end, 'ghost', { icon = 'eye', width = 150 })
    classic.Right:Set(function()
        return low and (leave.Left() - Scale(10)) or (root.Right() - Scale(at.sides))
    end)
    LayoutHelpers.AtTopIn(classic, root, at.buttons)
    Theme.SetVisible(classic, not tabbed) -- FAF's screen needs 768 units
    -- FAF's presets (the host's saved lobby set-ups), for a host of a game with other players.
    self.presets = Theme.Button(root, 'Presets', function()
        api.OpenPresets()
    end, 'ghost', { icon = 'list', width = 120 })
    self.presets.Right:Set(function() return classic.Left() - Scale(10) end)
    LayoutHelpers.AtTopIn(self.presets, root, at.buttons)
    -- The host is known when FAF builds its screen (Hosting, or the link to the host made), and never changes.
    local hostsGame = api.IsHost()
    local withPresets = hostsGame and not api.IsSinglePlayer()
    self.withPresets = withPresets and not tabbed
    Theme.SetVisible(self.presets, self.withPresets)
    -- Multiplayer saves (issue #576): the host can continue a saved game; the engine's lobby hook does the rest.
    local restore = api.Restore
    local withRestore = withPresets and restore and true or false
    self.loadSave = Theme.Button(root, 'Load save', function()
        view:OpenSaves()
    end, 'ghost', { icon = 'upload', width = 130 })
    self.loadSave.Right:Set(function() return view.presets.Left() - Scale(10) end)
    LayoutHelpers.AtTopIn(self.loadSave, root, at.buttons)
    Theme.SetVisible(self.loadSave, withRestore and not tabbed)
    local firstButton = withRestore and self.loadSave or (withPresets and self.presets or classic)
    if tabbed then
        firstButton = low and leave or nil
        -- What is seldom needed, behind one button.
        local items = {}
        if withPresets then
            table.insert(items, { 'Presets', button = self.presets })
        end
        if withRestore then
            table.insert(items, { 'Load save', button = self.loadSave })
        end
        if tight and LayoutHelpers.InvScaleNumber(root.Height()) >= 768 then
            table.insert(items, { 'Classic view', button = classic })
        end
        if items[1] then
            local more = Theme.Button(root, 'More', function(button)
                Widgets.Dropdown(button, items, function(item) item.button.onClick(item.button) end, { width = 180 })
            end, 'ghost', { icon = 'chevronDown', width = 90 })
            more.Right:Set(function() return low and (leave.Left() - Scale(10)) or (root.Right() - Scale(at.sides)) end)
            LayoutHelpers.AtTopIn(more, root, at.buttons)
            firstButton = more
        end
    end
    if hostsGame then
        local nextButton = firstButton
        self.fillAI = Theme.Button(root, 'Fill with AI', function()
            OpenAiFillMenu(api, view.fillAI)
        end, 'ghost', { width = 120 })
        self.fillAI.Right:Set(function()
            return nextButton and (nextButton.Left() - Scale(10)) or (root.Right() - Scale(at.sides))
        end)
        LayoutHelpers.AtTopIn(self.fillAI, root, at.buttons)
        firstButton = self.fillAI
    end
    -- Both sides of a FAF lobby, and of a lobby on our server, have the live game list. Presets and AI controls
    -- stay host-only.
    local status = not api.IsSinglePlayer() and rawget(_G, 'FafOnline_Status') and FafOnline_Status()
    if status and status.match == 'running' and rawget(_G, 'FafOnline_Games')
        and (status.serverGame or (status.matchGame and status.matchGame ~= '')) then
        local nextButton = firstButton
        local browse = Theme.Button(root, 'Main menu', function()
            import('/scfa/modules/lua/ui/room/hostbrowser.lua').Open(view)
        end, 'primary', { width = 146 })
        browse.Right:Set(function()
            return nextButton and (nextButton.Left() - Scale(10)) or (root.Right() - Scale(at.sides))
        end)
        LayoutHelpers.AtTopIn(browse, root, 16)
        firstButton = browse
        Theme.Clip(self.title)
        self.title.Width:Set(function()
            return math.max(1, math.min(view.title:GetStringAdvance(view.title.shown or '') + Scale(3),
                browse.Left() - view.title.Left() - Scale(12)))
        end)
    end
    -- Test switch: /loadsavepress presses Load save 5 s after the screen is built, then the newest save in the list,
    -- each through its button's own click handler, as a host would.
    if withRestore and HasCommandLineArg('/loadsavepress') then
        ForkThread(function()
            WaitSeconds(5)
            if view.root and not IsDestroyed(view.root) then
                LOG('LOBBY SCREEN: test: pressing Load save')
                view.loadSave.onClick(view.loadSave)
                WaitSeconds(2)
                local first = view.saveButtons and view.saveButtons[1]
                if first then
                    LOG('LOBBY SCREEN: test: choosing ' .. tostring(first.saveLabel))
                    first.onClick(first)
                else
                    LOG('LOBBY SCREEN: test: no save to choose')
                end
            end
        end)
    end
    self.headerEnd = function()
        return firstButton and (firstButton.Left() - Scale(12)) or (root.Right() - Scale(at.sides))
    end

    local line = Theme.Rect(root, C.line)
    line.Left:Set(function() return root.Left() + Scale(at.sides) end)
    line.Right:Set(function() return root.Right() - Scale(at.sides) end)
    line.Top:Set(function() return root.Top() + Scale(at.line) end)
    line.Height:Set(1)
    line.Width:Set(function() return line.Right() - line.Left() end)
    line:DisableHitTest()
    Theme.SetVisible(line, not self.glass)

    -- Columns: players and chat on the left, map, mods, options and observers on the right. In a low window the chat
    -- is on the right too, and the right column's parts take turns under tabs (ShowSide).
    local _, frameHeight = Widgets.FrameUnits()
    local leftCol = Group(root)
    leftCol.Left:Set(function() return root.Left() + Scale(at.sides) end)
    leftCol.Right:Set(function() return root.Left() + math.floor(root.Width() * (tabbed and 0.58 or 0.63)) end)
    leftCol.Top:Set(function() return line.Bottom() + Scale(at.columns) end)
    -- in a tight window the rows go down to Leave, which stands under them
    leftCol.Bottom:Set(function() return root.Bottom() - Scale(at.foot + (tight and 58 or 0)) end)
    leftCol.Width:Set(function() return leftCol.Right() - leftCol.Left() end)
    leftCol.Height:Set(function() return leftCol.Bottom() - leftCol.Top() end)
    local rightCol = Group(root)
    rightCol.Left:Set(function() return leftCol.Right() + Scale(20) end)
    rightCol.Right:Set(function() return root.Right() - Scale(at.sides) end)
    rightCol.Top:Set(leftCol.Top)
    rightCol.Bottom:Set(function() return root.Bottom() - Scale(at.foot) end)
    rightCol.Width:Set(function() return rightCol.Right() - rightCol.Left() end)
    rightCol.Height:Set(function() return rightCol.Bottom() - rightCol.Top() end)
    -- A skirmish in a wide, roomy window: the mockup's three columns. The maps on the left, the map large in the
    -- middle with the mods under it, the players on the right with the options under them.
    local columns = not tabbed and api.IsSinglePlayer() and LayoutHelpers.InvScaleNumber(root.Width()) >= kColumnsWidth
    self.columns = columns
    local mapsRight = function() return root.Left() + math.floor(root.Width() * 0.25) end
    if columns then
        leftCol.Left:Set(function() return root.Left() + math.floor(root.Width() * 0.60) end)
        leftCol.Right:Set(function() return root.Right() - Scale(at.sides) end)
        rightCol.Left:Set(function() return mapsRight() + Scale(14) end)
        rightCol.Right:Set(function() return leftCol.Left() - Scale(14) end)
    end

    -- Players: a heading with the teams' figures, the column names, then one row a start position.
    local playersCaption = Theme.Caption(leftCol, 'Players', C.accent)
    LayoutHelpers.AtLeftTopIn(playersCaption, leftCol, 0, 0)
    -- On the heading's line: the teams' figures, and at its end the network the game runs on.
    self.networkIcon = Theme.Icon(leftCol, 'activity', 14, C.muted, 2)
    self.networkNote = Theme.Text(leftCol, '', 11, C.muted)
    self.networkNote.Right:Set(leftCol.Right)
    LayoutHelpers.AtTopIn(self.networkNote, leftCol, 0)
    self.networkIcon.Right:Set(function() return view.networkNote.Left() - Scale(6) end)
    self.networkIcon.Top:Set(function() return view.networkNote.Top() - Scale(1) end)
    -- The network panel from here (#587): its key is in the tip, a click opens it. Not for a game on this computer
    -- alone, which has no links to show.
    self.networkTip = Theme.Tip(root, 340)
    self.networkHit = Theme.HitArea(self.networkNote, function(control, event)
        if view.api.IsSinglePlayer() then
            return false
        elseif event.Type == 'MouseEnter' then
            view.networkTip:Say(kNetworkPanelTip, C.text, view.networkNote)
        elseif event.Type == 'MouseExit' then
            view.networkTip:Quiet()
        elseif event.Type == 'ButtonPress' and event.Modifiers.Left then
            Theme.ClickSound()
            ConExecute('net_ShowPanel true')
            return true
        end
        return false
    end)
    self.teamsNote = Theme.Cell(leftCol, 11, C.muted)
    self.teamsNote.Left:Set(function() return playersCaption.Right() + Scale(16) end)
    self.teamsNote.Right:Set(function() return view.networkIcon.Left() - Scale(16) end)
    LayoutHelpers.AtTopIn(self.teamsNote, leftCol, 0)
    -- The table's columns by the width it has (kLayouts).
    self.layout = LayoutFor(LayoutHelpers.InvScaleNumber(leftCol.Width()), not api.IsSinglePlayer())
    if self.layout == 'compact' and api.IsSinglePlayer() then
        self.layout = 'compactSkirmish'
    end
    if low then
        self.layout = api.IsSinglePlayer() and 'phoneSkirmish' or 'phone'
    end
    local layout = self.layout
    -- Compact layouts put ratings beside names. Give them the same control in the players heading.
    if not api.IsSinglePlayer() and (low or not Column(layout, 'rating')) then
        self.ratingHeader = Theme.Caption(leftCol, 'Rating')
        LayoutHelpers.RightOf(self.ratingHeader, playersCaption, 10)
        api.BindRatingHeader(self.ratingHeader, 'RATING')
        self.teamsNote.Left:Set(function() return view.ratingHeader.Right() + Scale(12) end)
    end
    local heads = Group(leftCol)
    heads:DisableHitTest()
    heads.Left:Set(leftCol.Left)
    heads.Right:Set(leftCol.Right)
    heads.Top:Set(function() return playersCaption.Bottom() + Scale(low and 0 or 10) end)
    heads.Height:Set(Scale(low and 0 or 14))
    heads.Width:Set(function() return heads.Right() - heads.Left() end)
    local function Head(text, column, align)
        if low or not Column(layout, column) then
            return -- a low window's lines belong to the players
        end
        local caption = Theme.Caption(heads, text)
        LayoutHelpers.AtTopIn(caption, heads, 0)
        if align == 'centre' then
            CenterOnColumn(caption, heads, column, layout)
        elseif align == 'left' then
            caption.Left:Set(ColumnLeft(heads, column, layout))
        else
            caption.Right:Set(ColumnRight(heads, column, layout))
        end
    end
    if not low then
        local numberHead = Theme.Caption(heads, '#')
        LayoutHelpers.AtLeftTopIn(numberHead, heads, 12, 0)
        local rated = Column(layout, 'rating')
        local playerHead = Theme.Caption(heads, 'Player')
        LayoutHelpers.AtLeftTopIn(playerHead, heads, rated and kLayouts[layout].nameLeft or 40, 0)
        if rated then
            for _, pair in { { 'Rating', 'rating' }, { 'Games', 'games' } } do
                local head = Theme.Caption(pair[2] == 'rating' and leftCol or heads, pair[1])
                if pair[2] == 'rating' then
                    view.ratingHeader = head
                    api.BindRatingHeader(head, 'RATING')
                end
                local at = Column(layout, pair[2]).at
                head.Right:Set(function() return heads.Left() + Scale(at) end)
                LayoutHelpers.AtTopIn(head, heads, 0)
            end
        end
    end
    local withOthers = not api.IsSinglePlayer()
    Head('Team', 'team', 'left')
    Head('Faction', 'faction', Column(layout, 'faction').width < 90 and 'centre' or 'left')
    Head('Colour', 'color', 'centre')
    -- The speed the game runs at, or the range it can drop through (simspeed.lua); a narrow column's heading is shorter.
    local cpuColumn = Column(layout, 'cpu')
    Head((cpuColumn and cpuColumn.width < 70) and 'Speed' or 'Sim speed', 'cpu', 'left')
    if withOthers then
        Head('Link', 'link', 'left')
        Head('Ping', 'ping')
        Head('Ready', 'ready', 'centre')
    end
    self.frameHeight = frameHeight
    -- The rows' bottom edge as a layout value: BuildRows sets it, and what sits under the rows follows.
    self.rowsEnd = Group(leftCol)
    self.rowsEnd:DisableHitTest()
    self.rowsEnd.Left:Set(leftCol.Left)
    self.rowsEnd.Width:Set(1)
    self.rowsEnd.Height:Set(1)
    local area = Group(leftCol)
    area.Left:Set(leftCol.Left)
    area.Right:Set(leftCol.Right)
    area.Top:Set(function() return heads.Bottom() + Scale(6) end)
    if tabbed then
        area.Bottom:Set(function() return leftCol.Bottom() - Scale(20) end) -- the observers' line
    else
        area.Bottom:Set(self.rowsEnd.Top)
    end
    Theme.SizeFromEdges(area)
    self.rowsArea = area
    self.rows = {}
    if tabbed then
        area:SetClip(true)
        local rowsContent = Widgets.ScrollContent(area)
        self.rowsContent = rowsContent
        -- More players than the window has room for: a finger, the wheel and the bar move through them.
        local slots = { top = 1 }
        local function SlotsMax()
            return math.max(0, table.getn(view.rows) - (view.slotsShown or 1))
        end
        local slotsScroller = Anim.SmoothScroll(slots, function(offset)
            slots.top = 1 + offset
            view:PlaceRows()
        end, { epsilon = 0.004 })
        rowsContent:StopOnDestroy(slotsScroller)
        function slots:Scrolled()
            return self.top, view.slotsShown, table.getn(view.rows)
        end
        function slots:ScrollToFloat(first)
            slotsScroller:SetMax(SlotsMax(), true)
            slotsScroller:Jump((first or 1) - 1)
        end
        function slots:ScrollWheel(event)
            local notches = Theme.WheelNotches(event)
            slotsScroller:SetMax(SlotsMax(), true)
            slotsScroller:ScrollBy(notches * 1.5)
        end
        function slots:Paint()
            view:PlaceRows()
        end
        function slots:Reset()
            slotsScroller:Sync(0)
            self.top = 1
        end
        self.slots = slots
        slots.mark = Widgets.ScrollMark(area, slots)
        Theme.WheelArea(area, function(_, _, event) slots:ScrollWheel(event) end)
    end
    self:BuildRows()

    -- Observers, in a line under the players (a low or tight window; a roomy one has them in the middle panel, below).
    local observersCaption = nil
    if tabbed then
        observersCaption = Theme.Caption(leftCol, 'Observers')
        observersCaption.Left:Set(function() return leftCol.Left() + Scale(2) end)
        observersCaption.Top:Set(function()
            if tight and view.slotsShown < table.getn(view.rows) then
                return area.Bottom() + Scale(4) -- the rows scroll, and a part of one shows down to there
            end
            return view.rowsEnd.Top() + Scale(at.observers)
        end)
        self.observerText = Theme.Cell(leftCol, 12, C.muted)
        self.observerText.Left:Set(function() return observersCaption.Right() + Scale(12) end)
        self.observerText.Right:Set(leftCol.Right)
        self.observerText.Top:Set(function() return observersCaption.Top() - Scale(2) end)
    end

    -- The right column's bottom: ready and launch (the players' column in the three columns, at the screen's right).
    local actions = Group(rightCol)
    actions.Left:Set(columns and leftCol.Left or rightCol.Left)
    actions.Right:Set(columns and leftCol.Right or rightCol.Right)
    actions.Bottom:Set(rightCol.Bottom)
    actions.Height:Set(Scale(44))
    actions.Width:Set(function() return actions.Right() - actions.Left() end)
    self.actions = actions
    -- Its dots show at once; the launch (FAF's checks, then the game's load) starts two frames later.
    self.launch = Theme.Button(actions, 'Launch game', function()
        view.launch:SetBusy(true)
        ForkThread(function()
            WaitFrames(2)
            api.Launch()
            if not IsDestroyed(view.launch) then
                view.launch:SetBusy(false) -- still here: FAF's checks held it back
            end
        end)
    end, 'primary', { height = 44, width = 200 })
    LayoutHelpers.AtRightIn(self.launch, actions, 0)
    LayoutHelpers.AtBottomIn(self.launch, actions, 0)
    -- Why Launch is greyed, over it while the mouse is (only for a reason of ours: Refresh sets launchWhy).
    self.launchTip = Theme.Tip(self.root, 320)
    self.launch.onDisabledHover = function(over)
        if over and view.launchWhy then
            view.launchTip:Say(view.launchWhy, C.warn, view.launch)
        else
            view.launchTip:Quiet()
        end
    end
    self.ready = Theme.Button(actions, 'Ready', function()
        api.ToggleReady()
    end, 'secondary', { height = 44, width = 140, icon = not tabbed and 'check' or nil })
    self.ready.Right:Set(function() return view.launch.Left() - Scale(10) end)
    LayoutHelpers.AtBottomIn(self.ready, actions, 0)
    -- three buttons share a tight window's narrow column
    local actionSize = tight and withOthers and (LayoutHelpers.InvScaleNumber(root.Width()) < 1000 and 12 or 14) or 18
    self:GlassButton(self.launch, false, actionSize, 'Launch Game')
    self:GlassButton(self.ready, false, actionSize)
    self:GlassButton(leave, true)
    self.observe = Theme.Button(actions, 'Observe', function()
        local button = api.GUI().becomeObserver
        if button then
            button.OnClick(button)
        end
    end, 'secondary', { height = 44, width = 130, icon = not tabbed and 'eye' or nil })
    self:PlaceObserve(true)
    LayoutHelpers.AtBottomIn(self.observe, actions, 0)
    self:GlassButton(self.observe, false, actionSize)
    -- Who the game waits for, over the buttons.
    self.waiting = Theme.Cell(low and rightCol or root, 12, C.muted)
    if low then
        self.waiting.Left:Set(rightCol.Left)
        self.waiting.Right:Set(rightCol.Right)
        self.waiting.Bottom:Set(function() return actions.Top() - Scale(8) end)
    else
        self.waiting.Left:Set(function() return leave.Right() + Scale(24) end)
        self.waiting.Right:Set(function() return rightCol.Left() - Scale(16) end)
        self.waiting.Top:Set(function()
            return actions.Top() + math.floor((actions.Height() - view.waiting.Height()) / 2)
        end)
    end
    -- A roomy window's band under the players and the map: the chat, observers and mods, the options.
    local function BandTop()
        return math.max(view.rowsEnd.Top(), view.mapCard and view.mapCard.Bottom() or 0) + Scale(16)
    end
    local function BandBottom()
        return actions.Top() - Scale(14)
    end
    self.chatRight = function() return root.Left() + math.floor(root.Width() * 0.42) end

    -- What the map, the options and the chat stand in: the columns, or in a low or tight window a side each under the
    -- tabs. A tight skirmish has its maps there in place of the chat.
    local mapSide, optionsSide, chatSide = rightCol, rightCol, leftCol
    local mapsTab = tight and not withOthers
    if tabbed then
        self.tabs = Widgets.Tabs(rightCol, { { 'map', 'Map' }, mapsTab and { 'maps', 'Maps' } or { 'options', 'Options' },
            mapsTab and { 'options', 'Options' } or { 'chat', 'Chat' } },
            function(key) view:ShowSide(key) end)
        LayoutHelpers.AtLeftTopIn(self.tabs, rightCol, 0, 0)
        self.tabs.Right:Set(rightCol.Right)
        local under = low and withOthers and self.waiting or actions
        local function Side()
            local side = Group(rightCol)
            side.Left:Set(rightCol.Left)
            side.Right:Set(rightCol.Right)
            side.Top:Set(function() return view.tabs.Bottom() + Scale(8) end)
            side.Bottom:Set(function() return under.Top() - Scale(low and 8 or 14) end)
            Theme.SizeFromEdges(side)
            return side
        end
        mapSide, optionsSide, chatSide = Side(), Side(), Side()
        self.sides = { map = mapSide, options = optionsSide, [mapsTab and 'maps' or 'chat'] = chatSide }
    end

    -- Chat under the observers.
    local chat = Theme.Panel(chatSide, C.panel, C.line)
    chat.Left:Set(chatSide.Left)
    if tabbed then
        chat.Right:Set(chatSide.Right)
        chat.Bottom:Set(chatSide.Bottom)
        chat.Top:Set(chatSide.Top)
    else
        chat.Right:Set(view.chatRight)
        chat.Bottom:Set(BandBottom)
        chat.Top:Set(BandTop)
        local chatCaption = Theme.Caption(chat, 'Chat')
        LayoutHelpers.AtLeftTopIn(chatCaption, chat, 14, 10)
    end
    chat.Width:Set(function() return chat.Right() - chat.Left() end)
    chat.Height:Set(function() return chat.Bottom() - chat.Top() end)
    local field = Theme.TextField(chat, 300, Theme.Touch() and 'Say something' or 'Say something (Enter to send)', nil, 300)
    field.Left:Set(function() return chat.Left() + Scale(10) end)
    field.Right:Set(function() return chat.Right() - Scale(10) end)
    field.Width:Set(function() return field.Right() - field.Left() end)
    field.Top:Set(function() return chat.Bottom() - Scale(44) end)
    field.edit.OnEnterPressed = function(self, text)
        if text ~= '' then
            api.Chat(text)
            self:SetText('')
        end
        return true
    end
    self.chatField = field
    self.chatPanel = chat
    self:GlassCard(chat)
    self.chatRows = {} -- made as the panel has room for them (ChatRow)
    self.chatFit = 0
    self.chatBack = 0
    self.chatCount = 0
    -- Older lines than the panel has room for: a finger and the wheel go back to them.
    local history = Group(chat)
    history.Left:Set(chat.Left)
    history.Right:Set(chat.Right)
    history.Top:Set(function() return chat.Top() + Scale(tabbed and 8 or kChatTop) end)
    history.Bottom:Set(field.Top)
    Theme.SizeFromEdges(history)
    history:SetClip(true)
    self.chatHistory = history
    self.chatContent = Widgets.ScrollContent(history)
    self.chatScroller = Anim.SmoothScroll(history, function(pos)
        local maxBack = math.max(0, view.chatCount - view.chatFit)
        view.chatBack = math.max(0, math.min(maxBack, maxBack - pos))
        view:PaintChat(true)
    end, { speed = 18, epsilon = 0.004 })
    self.chatContent:StopOnDestroy(self.chatScroller)
    function history:Scrolled()
        local shown = math.min(view.chatFit, view.chatCount)
        return view.chatCount - view.chatBack - shown + 1, shown, view.chatCount
    end
    Widgets.FollowFinger(history, history, function(first)
        local maxBack = math.max(0, view.chatCount - view.chatFit)
        view.chatScroller:SetMax(maxBack, true)
        view.chatScroller:Jump(first - 1)
    end, true)
    Theme.WheelArea(history, function(up, notches)
        local maxBack = math.max(0, view.chatCount - view.chatFit)
        view.chatScroller:SetMax(maxBack, true)
        view.chatScroller:ScrollBy(notches * 2.5)
    end)
    -- A skirmish in a roomy window has nobody to chat with: its band holds the maps instead (the mockup's skirmish).
    if not low and not withOthers then
        local maps = Theme.Panel(tabbed and chatSide or root, C.panel, C.line)
        if columns then
            maps.Left:Set(function() return root.Left() + Scale(at.sides) end)
            maps.Right:Set(mapsRight)
            maps.Top:Set(leftCol.Top)
            maps.Bottom:Set(BandBottom)
        else
            maps.Left:Set(chat.Left)
            maps.Right:Set(chat.Right)
            maps.Top:Set(chat.Top)
            maps.Bottom:Set(chat.Bottom)
        end
        Theme.SizeFromEdges(maps)
        self:GlassCard(maps)
        Theme.SetVisible(chat, false)
        self.mapsPanel = maps
        self:BuildMapList(maps)
    end

    -- Right: map, mods and restrictions, options.
    local modsHeight = tabbed and 70 or 64
    if low then
        self.mapSize = math.max(60, math.min(math.floor(LayoutHelpers.InvScaleNumber(mapSide.Width()) * 0.44),
            math.floor(LayoutHelpers.InvScaleNumber(mapSide.Height())) - modsHeight - 8 - 22))
    elseif tight then
        -- its name and lines beside it, spawn and Change map under it, then the mods
        local under = api.IsHost() and 152 or 30
        self.mapSize = math.max(96, math.min(400, math.floor(LayoutHelpers.InvScaleNumber(mapSide.Width())) - 178,
            math.floor(LayoutHelpers.InvScaleNumber(mapSide.Height())) - modsHeight - 8 - under))
    elseif columns then
        -- as wide as the column, leaving its height room for the name, the lines, spawn, Change map and the mods
        local high = math.floor(LayoutHelpers.InvScaleNumber(BandBottom() - rightCol.Top()))
        self.mapSize = math.max(220, math.min(math.floor(LayoutHelpers.InvScaleNumber(rightCol.Width())) - 34,
            high - kColumnsUnderMap))
    else
        local rowsHigh = math.floor(LayoutHelpers.InvScaleNumber(self.rowsEnd.Top() - rightCol.Top()))
        self.mapSize = math.max(220, math.min(400, rowsHigh - 52,
            math.floor(LayoutHelpers.InvScaleNumber(rightCol.Width()) * 0.55)))
    end
    self:BuildMap(mapSide)
    self:GlassCard(self.mapCard)
    if not tabbed then
        chat.Top:Set(BandTop) -- again, now that the map card it waits for is there
    end
    self.mapCard.Left:Set(mapSide.Left)
    self.mapCard.Right:Set(mapSide.Right)
    self.mapCard.Top:Set(mapSide.Top)
    self.mapCard.Width:Set(function() return self.mapCard.Right() - self.mapCard.Left() end)

    -- Mods and unit restrictions: what the game runs with, each with its button in the card's header.
    local mods = Theme.Panel(tabbed and mapSide or root, C.panel, C.line)
    if tabbed then
        mods.Left:Set(mapSide.Left)
        mods.Right:Set(mapSide.Right)
        mods.Top:Set(function() return view.mapCard.Bottom() + Scale(8) end)
        mods.Height:Set(Scale(modsHeight))
    elseif columns then
        mods.Left:Set(rightCol.Left)
        mods.Right:Set(rightCol.Right)
        mods.Top:Set(function() return view.mapCard.Bottom() + Scale(12) end)
        mods.Bottom:Set(BandBottom)
        mods.Height:Set(function() return mods.Bottom() - mods.Top() end)
    else
        mods.Left:Set(function() return view.chatRight() + Scale(14) end)
        mods.Right:Set(leftCol.Right)
        mods.Top:Set(BandTop)
        mods.Bottom:Set(BandBottom)
        mods.Height:Set(function() return mods.Bottom() - mods.Top() end)
    end
    mods.Width:Set(function() return mods.Right() - mods.Left() end)
    self:GlassCard(mods)
    local modsCaption = Theme.Caption(mods, 'Mods', C.accent)
    if tabbed then
        LayoutHelpers.AtLeftTopIn(modsCaption, mods, 14, 16)
    else
        observersCaption = Theme.Caption(mods, 'Observers', C.accent)
        LayoutHelpers.AtLeftTopIn(observersCaption, mods, 14, 12)
        self.observerText = Theme.Cell(mods, 12, C.text)
        self.observerText.Right:Set(function() return mods.Right() - Scale(14) end)
        modsCaption.Left:Set(function() return mods.Left() + Scale(14) end)
        if not withOthers then
            -- a skirmish has nobody watching: the mods at the top
            Theme.SetVisible(observersCaption, false)
            Theme.SetVisible(self.observerText, false)
            LayoutHelpers.AtTopIn(modsCaption, mods, 12)
        end
    end
    self.modsButton = Theme.Button(mods, 'Manage', function()
        import('/scfa/modules/lua/ui/room/roompages.lua').OpenMods(view)
    end, 'secondary', { icon = 'mods', height = tabbed and 32 or 26, width = tabbed and 98 or 110, size = 12 })
    self.restrictButton = Theme.Button(mods, 'Restrictions', function()
        api.OpenRestrictions()
    end, 'secondary', { icon = 'lock', height = tabbed and 32 or 26, width = tabbed and 122 or 130, size = 12 })
    if tabbed then
        LayoutHelpers.AtRightTopIn(self.modsButton, mods, 10, 8)
        self.restrictButton.Right:Set(function() return view.modsButton.Left() - Scale(8) end)
        LayoutHelpers.AtTopIn(self.restrictButton, mods, 8)
    else
        -- the panel's two buttons at its foot, as the mockup's
        LayoutHelpers.AtRightIn(self.modsButton, mods, 12)
        self.modsButton.Bottom:Set(function() return mods.Bottom() - Scale(12) end)
        self.restrictButton.Right:Set(function() return view.modsButton.Left() - Scale(8) end)
        self.restrictButton.Bottom:Set(self.modsButton.Bottom)
        -- on a tablet the panel is narrower than the two buttons
        local wide = self.restrictButton.Width()
        self.restrictButton.Width:Set(function()
            return math.min(wide, view.restrictButton.Right() - mods.Left() - Scale(12))
        end)
    end
    -- The sim mods' names, and the restrictions' count: one line in a low or tight window, two lines in a roomy one.
    self.restrictText = Theme.Text(mods, '', 11, C.muted)
    self.modsText = Theme.Cell(mods, 12, C.text)
    if tabbed then
        self.modsText.Left:Set(function() return mods.Left() + Scale(14) end)
        self.restrictText.Right:Set(function() return mods.Right() - Scale(14) end)
        LayoutHelpers.AtTopIn(self.restrictText, mods, modsHeight - 24)
        self.modsText.Right:Set(function() return view.restrictText.Left() - Scale(16) end)
        LayoutHelpers.AtTopIn(self.modsText, mods, modsHeight - 26)
    else
        -- The band this panel stands in is short with many seats or a large interface scale, and its lines must keep
        -- clear of the two buttons at its foot. 0: the mockup's spacing. 1: closer lines, the restrictions' count
        -- beside the Mods heading. 2: each heading beside its text and no count. 3: the mods' line alone. 4: the
        -- buttons alone. Refresh hides what a step leaves out.
        local function Squeeze()
            local room = view.modsButton.Top() - mods.Top() - Scale(8)
            local lines = modsCaption.Height() + view.modsText.Height()
            local roomy, close = 12 + 8 + 10, 12 + 6
            if withOthers then
                lines = lines + observersCaption.Height() + view.observerText.Height()
                roomy, close = roomy + 8 + 22, close + 6 + 12
            end
            if room >= lines + view.restrictText.Height() + Scale(roomy) then
                return 0
            end
            local beside = modsCaption.Width() + view.restrictText.Width() + Scale(14 + 12 + 14)
            if room >= lines + Scale(close) and mods.Width() >= beside then
                return 1
            end
            if withOthers and room >= view.observerText.Height() + view.modsText.Height() + Scale(18) then
                return 2
            end
            return room >= view.modsText.Height() + Scale(10) and (withOthers and 3 or 2) or 4
        end
        self.modsSqueeze = Squeeze
        self.modsLines = { observersCaption, self.observerText, modsCaption, self.modsText }
        local kSectionGap = { [0] = 22, [1] = 12, [2] = 10 }
        local function Beside(caption, text)
            text.Left:Set(function()
                return Squeeze() >= 2 and caption.Right() + Scale(10) or mods.Left() + Scale(14)
            end)
            text.Top:Set(function()
                local squeeze = Squeeze()
                if squeeze >= 2 then
                    return caption.Top() - Scale(2)
                end
                return caption.Bottom() + Scale(squeeze == 1 and 6 or 8)
            end)
        end
        Beside(observersCaption, self.observerText)
        if withOthers then
            modsCaption.Top:Set(function()
                local gap = kSectionGap[Squeeze()]
                return gap and view.observerText.Bottom() + Scale(gap) or mods.Top() + Scale(12)
            end)
        end
        Beside(modsCaption, self.modsText)
        self.modsText.Right:Set(function() return mods.Right() - Scale(14) end)
        self.restrictText.Left:Set(function()
            if Squeeze() == 0 then
                return mods.Left() + Scale(14)
            end
            return mods.Right() - Scale(14) - view.restrictText.Width()
        end)
        self.restrictText.Top:Set(function()
            if Squeeze() == 0 then
                return view.modsText.Bottom() + Scale(10)
            end
            return modsCaption.Top() - Scale(1)
        end)
    end

    -- Options: a heading with "only changed" (on by default, scfa_lobby_only_changed) and FAF's full dialog.
    local optionsPanel = nil
    if not tabbed then
        optionsPanel = Theme.Panel(rightCol, C.panel, C.line)
        if columns then
            -- under the players
            optionsPanel.Left:Set(leftCol.Left)
            optionsPanel.Right:Set(leftCol.Right)
            optionsPanel.Top:Set(function() return view.rowsEnd.Top() + Scale(16) end)
        else
            optionsPanel.Left:Set(rightCol.Left)
            optionsPanel.Right:Set(rightCol.Right)
            optionsPanel.Top:Set(BandTop)
        end
        optionsPanel.Bottom:Set(BandBottom)
        Theme.SizeFromEdges(optionsPanel)
        optionsPanel.Depth:Set(rightCol.Depth) -- under the options' own controls, which are the column's
        self:GlassCard(optionsPanel)
    end
    local optionsCaption = Theme.Caption(optionsSide, 'Game options', C.accent)
    if tabbed then
        optionsCaption.Left:Set(optionsSide.Left)
        optionsCaption.Top:Set(function() return optionsSide.Top() + Scale(11) end)
        Theme.SetVisible(optionsCaption, false) -- the tab says it
    else
        optionsCaption.Left:Set(function() return optionsPanel.Left() + Scale(14) end)
        optionsCaption.Top:Set(function() return optionsPanel.Top() + Scale(16) end)
    end
    self.optionsNote = Theme.Text(optionsSide, '', 11, C.subtle)
    self.optionsNote.Left:Set(function() return optionsCaption.Right() + Scale(12) end)
    self.optionsNote.Top:Set(optionsCaption.Top)
    -- On a narrow column the count gives its place to the checkbox and the button.
    self.showOptionsNote = not tabbed and LayoutHelpers.InvScaleNumber(rightCol.Width()) >= 440
    self.changedOptions = 0
    -- Every option on a page of its own (lobbypages.lua); the host changes them there, others read them.
    self.advanced = Theme.Button(optionsSide, 'All options', function()
        import('/scfa/modules/lua/ui/room/roompages.lua').OpenOptions(view)
    end, 'ghost', { icon = 'settings', height = tabbed and 32 or 26, width = 130, size = 12 })
    self.advanced.Right:Set(function() return tabbed and optionsSide.Right() or (optionsPanel.Right() - Scale(10)) end)
    self.advanced.Top:Set(function() return optionsCaption.Top() - Scale(tabbed and 10 or 7) end)
    -- On unless the player turned it off here (a key of its own: FAF's LobbyHideDefaultOptions is often 'false' from
    -- FAF's own lobby), and written to disk at once, so a game that doesn't end normally keeps the choice too.
    self.onlyChanged = Prefs.GetFromCurrentProfile('scfa_lobby_only_changed') ~= false
    local onlyChanged = Theme.Checkbox(optionsSide, 'Only changed', function(box)
        view.onlyChanged = box.on
        Prefs.SetToCurrentProfile('scfa_lobby_only_changed', box.on and true or false)
        if rawget(_G, 'SavePreferences') then
            SavePreferences()
        end
        view.options:ResetScroll()
        view:Refresh()
    end)
    onlyChanged:SetOn(self.onlyChanged)
    self.onlyChangedBox = onlyChanged
    -- Left of All options, which every player has (the host changes options there, the others read them).
    if tabbed then
        onlyChanged.Left:Set(optionsSide.Left)
    else
        onlyChanged.Left:Set(function()
            return view.advanced.Left() - Scale(12) - onlyChanged.Width()
        end)
    end
    onlyChanged.Top:Set(function() return optionsCaption.Top() - Scale(11) end)
    self.options = Widgets.VirtualList(optionsSide, {
        { 'Option', 0.56, function(item) return item.label end, C.text },
        { 'Value', 0.44, function(item) return item.value end },
    }, function(item, double, row)
        view:OpenOption(item, row or view.options)
    end, { sort = false }) -- the options in their groups
    self.options.Left:Set(function() return tabbed and optionsSide.Left() or (optionsPanel.Left() + Scale(6)) end)
    self.options.Right:Set(function() return tabbed and optionsSide.Right() or (optionsPanel.Right() - Scale(6)) end)
    if tabbed then
        self.options.Top:Set(function() return view.advanced.Bottom() + Scale(6) end)
        self.options.Bottom:Set(optionsSide.Bottom)
        self.unread = self.unread or 0
        self:ShowSide(self.sides[self.side or 'map'] and self.side or 'map')
    else
        self.options.Top:Set(function() return optionsCaption.Bottom() + Scale(8) end)
        self.options.Bottom:Set(function() return optionsPanel.Bottom() - Scale(8) end)
    end

    -- FAF's screen with a way back here, while classic view is on.
    local backButton = Theme.Button(fafGui, 'scfa-re lobby', function()
        view:SetClassic(false)
    end, 'primary', { icon = 'arrowLeft', width = 170 })
    LayoutHelpers.AtLeftTopIn(backButton, fafGui, 12, 12)
    backButton.Depth:Set(function() return root.Depth() + 1 end)
    self.backButton = backButton
    Theme.SetVisible(backButton, false)

    local ticker = Group(root)
    ticker:DisableHitTest()
    LayoutHelpers.SetDimensions(ticker, 1, 1)
    LayoutHelpers.AtLeftTopIn(ticker, root, 0, 0)
    -- The first frame paints again: a host's lobby moves slots and adds AIs after this screen is built (FAF CreateUI).
    ticker.elapsed = kRefreshSeconds
    ticker:SetNeedsFrameUpdate(true)
    ticker.OnFrame = function(self, delta)
        self.elapsed = self.elapsed + delta
        if self.elapsed >= kRefreshSeconds or view:SeatsChanged() then
            self.elapsed = 0
            view:Refresh()
            if view.browser and not IsDestroyed(view.browser) then
                view.browser.RefreshGames()
            end
        end
    end
end

--- Observe beside Ready, or in Ready's place while that is hidden (a skirmish, or this player observes). The buttons
--- narrow together where the column is too short for them, so none covers the chat.
function LobbyView:PlaceObserve(besideReady)
    if self.observeBesideReady == besideReady then
        return
    end
    self.observeBesideReady = besideReady
    local neighbour = besideReady and self.ready or self.launch
    self.observe.Right:Set(function() return neighbour.Left() - Scale(10) end)
    local actions = self.actions
    local observeWidth = self.glass and 160 or 130 -- the glass's title face is wider than the plain one
    local wanted = besideReady and (340 + observeWidth) or (200 + observeWidth) -- the shown buttons' widths together
    local gaps = besideReady and 20 or 10
    local function Narrowed(width)
        return function()
            return math.floor(math.min(Scale(width), (actions.Width() - Scale(gaps)) * width / wanted))
        end
    end
    self.launch.Width:Set(Narrowed(200))
    self.ready.Width:Set(Narrowed(140))
    self.observe.Width:Set(Narrowed(observeWidth))
end

--- One row a start position of the map: made again when a new map has another number of them.
function LobbyView:BuildRows()
    for _, row in self.rows do
        row:Destroy()
    end
    self.rows = {}
    self.placedSlots = nil
    local slots = math.max(2, self.api.NumSlots())
    self.builtSlots = self.api.NumSlots()
    local area = self.rowsArea
    local shown, rowHeight = slots, nil
    if self.low or self.tight then
        -- At least a finger's height in a low window; those there is no room for then are scrolled to.
        local room = LayoutHelpers.InvScaleNumber(area.Height()) + 3
        shown = math.max(1, math.min(slots, math.floor(room / (self.low and 37 or LeastRow() + 3))))
        rowHeight = math.min(44, math.floor(room / shown) - 3)
    else
        rowHeight = RoomFor(kLeastWidth, self.frameHeight, slots)
    end
    self.slotsShown = shown
    self.rowPitch = rowHeight + 3
    local besideBar = shown < slots and 10 or 0
    local parent = self.rowsContent or area
    for slot = 1, slots do
        local row = MakeSlotRow(self, parent, slot, self.layout)
        row.Left:Set(parent.Left)
        row.Right:Set(function() return parent.Right() - Scale(besideBar) end)
        row.Height:Set(Scale(rowHeight))
        row.Width:Set(function() return row.Right() - row.Left() end)
        if self.rowsContent then
            local offset = (slot - 1) * self.rowPitch
            row.Top:Set(function() return parent.Top() + Scale(offset) end)
        end
        self.rows[slot] = row
    end
    if self.slots then
        self.slots:Reset()
    end
    self.rowsEnd.Top:Set(function()
        return area.Top() + shown * Scale(rowHeight + 3) - Scale(3)
    end)
    self:PlaceRows()
end

-- The rating order as one string, to tell whether it changed (the game's table.concat takes strings only).
local function OrderKey(order)
    local key = ''
    for _, slot in order or {} do
        key = key .. tostring(slot) .. ' '
    end
    return key
end

-- A join must not change the target of a right-click. Scrolling also places rows, so use the same order there
-- until the pointer leaves and any slot menu has closed. The next refresh takes the latest ratings.
function LobbyView:RowOrder()
    if self.placedSlots then
        if self.slotMenu then
            if not IsDestroyed(self.slotMenu) then return self.placedSlots end
            self.slotMenu = nil
        end
        for _, row in self.rows do
            if row.over or row.overPart then return self.placedSlots end
        end
    end
    return self.api.RatedSlotOrder and self.api.RatedSlotOrder()
end

function LobbyView:RefreshRows()
    if self.ratingHeader then self.api.PaintRatingHeader(self.ratingHeader, 'RATING') end
    if self.api.NumSlots() ~= self.builtSlots then
        self:BuildRows()
        Theme.RepaintAll()
    else
        -- Rows move only when the rating order changes; this runs every refresh, so an unchanged order is left alone.
        local order = self:RowOrder()
        if OrderKey(order) ~= self.placedOrder then
            self:PlaceRows()
        end
    end
    for _, row in self.rows do
        self:PaintSlot(row)
    end
end

--- Whether another player, or none, has the row's seat since the row was painted.
function LobbyView:IsOutdated(row)
    return self.api.GameInfo().PlayerOptions[row.slot] ~= row.player
end

--- Whether a seat changed hands since the rows were painted. The ticker asks on every frame and then refreshes the whole
--- list at once: a player moves out of one row and into another, so no row may be painted alone.
function LobbyView:SeatsChanged()
    if self.classic or not self.rows then
        return false -- FAF's own screen shows: no refresh paints the rows then
    end
    local seats = self.api.GameInfo().PlayerOptions
    if not seats or not seats.pairs then
        return false -- launching: FAF flattened the game info, and no refresh paints the rows either
    end
    for _, row in self.rows do
        if self:IsOutdated(row) then
            return true
        end
    end
    return false
end

--- Paints a row whose look the mouse changed. An outdated one waits for the next frame's refresh.
function LobbyView:PaintHover(row)
    if not self:IsOutdated(row) then
        self:PaintSlot(row)
    end
end

--- Place rows in display order, retaining the actual seat on each row.
function LobbyView:PlaceRows()
    local area, pitch = self.rowsArea, self.rowPitch
    local scalePitch = Scale(pitch)
    local order = self:RowOrder()
    -- A map with more start spots changes the seat count before the next refresh builds rows for it: until then the
    -- rows keep their slot order.
    if order and table.getn(order) ~= table.getn(self.rows) then
        order = nil
    end
    self.placedSlots = order
    self.placedOrder = OrderKey(order)
    local first = self.slots and self.slots.top or 1
    if self.slots and self.rowsContent then
        local areaH = area.Height()
        self.rowsContent:SetShift(math.floor((first - 1) * scalePitch + 0.5))
        for position = 1, table.getn(self.rows) do
            local slot = order and order[position] or position
            local row = self.rows[slot]
            -- BuildRows anchors each row at its slot. Only a rating change needs a new anchor.
            if (row.ratedPosition or slot) ~= position then
                local offset = (position - 1) * pitch
                row.Top:Set(function() return self.rowsContent.Top() + Scale(offset) end)
                row.ratedPosition = position
            end
            local topPx = math.floor((position - first) * scalePitch + 0.5)
            Theme.SetVisible(row, topPx + row.Height() > 0 and topPx < areaH)
        end
        self.slots.mark:Update()
        return
    end
    for position = 1, table.getn(self.rows) do
        local row = self.rows[order and order[position] or position]
        local at = position - first
        local topPx = math.floor(at * scalePitch + 0.5)
        row.Top:Set(function() return area.Top() + topPx end)
        Theme.SetVisible(row, at >= 0 and at < self.slotsShown)
    end
end

function LobbyView:SetClassic(classic)
    if classic and self.browser then self.browser.Back() end
    self.classic = classic
    Prefs.SetToCurrentProfile('scfa_lobby_classic', classic)
    Theme.SetVisible(self.root, not classic)
    Theme.SetVisible(self.backButton, classic)
    if not classic then
        Theme.RepaintAll()
        self:Refresh()
    end
end

--- The network the game runs on, on the players' heading line: this computer for a skirmish; for a game with others
--- P2P with how many links are direct and relayed (the game's own links), or FAF's own count of linked peers when
--- an ICE adapter makes the links. A link that changes to relayed, to linked or to failed is told in the chat.
function LobbyView:RefreshNetwork(info)
    local api = self.api
    if api.IsSinglePlayer() then
        Theme.SetText(self.networkNote, 'This computer')
        Theme.SetColor(self.networkNote, C.muted)
        return
    end
    local direct, relayed, linked, linking, failed = 0, 0, 0, 0, 0
    self.linkStates = self.linkStates or {}
    for _, player in info.PlayerOptions:pairs() do
        if player.Human and player.OwnerID ~= api.LocalPlayerID() then
            local text = self:LinkOf(player)
            if text == 'direct' then
                direct = direct + 1
            elseif text == 'linked' then
                linked = linked + 1 -- an ICE adapter's link: whether it is relayed isn't known here
            elseif text == 'relay' then
                relayed = relayed + 1
            elseif text == 'failed' then
                failed = failed + 1
            else
                linking = linking + 1
            end
            local before = self.linkStates[player.OwnerID]
            if before ~= text then
                self.linkStates[player.OwnerID] = text
                if text == 'relay' then
                    self:AddChat(nil, player.PlayerName .. ' is linked through a relay (no direct path was found)')
                elseif text == 'direct' and before == 'relay' then
                    self:AddChat(nil, player.PlayerName .. ' is linked directly now')
                elseif text == 'failed' then
                    self:AddChat(nil, 'The link to ' .. player.PlayerName .. ' failed. Ctrl+Shift+F11 opens the ' ..
                        'network panel: click the player there for Reconnect or Relay only')
                end
            end
        end
    end
    local text
    if rawget(_G, 'ServerLobbySession') then
        -- A game on our server: every link goes through it (the engine's channel), none between the players.
        text = 'Our server  -  ' .. (direct + relayed + linked + linking + failed == 0 and 'waiting for players' or
            (direct + relayed + linked) .. ' of ' .. (direct + relayed + linked + linking + failed) .. ' connected')
        Theme.SetText(self.networkNote, text)
        Theme.SetColor(self.networkNote, C.muted)
        return
    end
    if direct + relayed + linked + linking + failed == 0 then
        text = 'P2P  -  waiting for players'
    else
        local parts = {}
        if direct > 0 then
            table.insert(parts, direct .. ' direct')
        end
        if relayed > 0 then
            table.insert(parts, relayed .. ' relayed')
        end
        if linked > 0 then
            table.insert(parts, linked .. ' linked')
        end
        if linking > 0 then
            table.insert(parts, linking .. ' linking')
        end
        if failed > 0 then
            table.insert(parts, failed .. ' failed')
        end
        text = 'P2P  -  ' .. table.concat(parts, ', ')
    end
    Theme.SetText(self.networkNote, text)
    Theme.SetColor(self.networkNote, failed > 0 and C.bad or (relayed > 0 and C.warn or C.muted))
end

function LobbyView:Refresh()
    -- Who joined and left since the last look (roomalerts.lua): also under FAF's own screen and under the main menu.
    if Alerts.Poll then
        local alerted, alertError = pcall(Alerts.Poll, self)
        if not alerted and not self.alertErrorLogged then
            self.alertErrorLogged = true
            WARN('scfa-re lobby: alerts: ' .. tostring(alertError))
        end
    end
    if self.classic then
        -- FAF's own screen shows; a join from the launcher's Observe still moves to the observers (issue #753).
        local api = self.api
        pcall(function()
            local fafGui = api.GUI()
            self:TakeObserveWish(api, api.LocalSlot() ~= nil, fafGui and fafGui.becomeObserver)
        end)
        return
    end
    if self:LayoutIsOld() then
        self.low = Theme.Low()
        self.builtFor = WindowKey()
        LOG('scfa-re lobby: laid out again for a window of ' .. self.builtFor .. ' units')
        ForkThread(function()
            if current == self then
                Create(self.api, self)
            end
        end)
        return
    end
    local ok, err = pcall(function()
        -- The chat's room changes with the window and the map's player rows: as many lines as fit now.
        if self:ChatFit() ~= self.chatFit then
            self:PaintChat()
        end
        local api = self.api
        local info = api.GameInfo()
        if not info or not info.PlayerOptions or not info.PlayerOptions.pairs then
            return -- launching: FAF flattened the game info
        end
        -- A restored game's save, seats and status (restore.lua View), for the subtitle and the slots below.
        local restoreApi = api.Restore
        local gotView, restoreView = false, nil
        if restoreApi and restoreApi.View then
            gotView, restoreView = pcall(restoreApi.View)
        end
        self.restoreView = gotView and restoreView or false
        -- The title: the host's own from FAF's title dialog, else the FAF game's that the launcher hosted or joined
        -- (FAF's lobby has no other; the engine names a FAF-hosted game GPGNetGame), else the lobby's name.
        if not self.matchChecked or GetSystemTimeSeconds() - self.matchChecked >= kMatchGameSeconds then
            self.matchChecked = GetSystemTimeSeconds()
            self.match = MatchGame() or false
        end
        local match = self.match
        local gameName = api.GameName()
        if gameName == 'GPGNetGame' or gameName == 'ServerGame' then
            gameName = '' -- the engine's names for a FAF-hosted game and a game on our server
        end
        if gameName == '' and rawget(_G, 'ServerLobbySession') then
            gameName = 'Game on our server'
        end
        Theme.SetText(self.title, info.GameOptions.Title or (match and match.title) or
            (gameName ~= '' and gameName) or 'Game lobby')

        -- Players, readiness and each team's rating.
        local players, humans, readyCount = 0, 0, 0
        local notReady = {}
        local teams = {}
        local teamOrder = {}
        local hostName = ''
        for _, player in info.PlayerOptions:pairs() do
            players = players + 1
            if player.Human then
                humans = humans + 1
                if player.Ready then
                    readyCount = readyCount + 1
                else
                    table.insert(notReady, player.PlayerName)
                end
                if player.OwnerID == api.HostID() then
                    hostName = player.PlayerName
                end
            end
            local team = player.Team or 1
            if team > 1 then
                if not teams[team] then
                    teams[team] = { total = 0, count = 0, rated = 0 }
                    table.insert(teamOrder, team)
                end
                teams[team].count = teams[team].count + 1
                if player.Human and player.PL then
                    teams[team].total = teams[team].total + player.PL
                    teams[team].rated = teams[team].rated + 1
                end
            end
        end
        table.sort(teamOrder)
        local kind = api.IsSinglePlayer() and 'Skirmish' or (api.IsHost() and 'You host this game' or
            ('Hosted by ' .. (hostName ~= '' and hostName or 'the host')))
        Theme.SetText(self.subtitle, kind .. '  -  ' .. players .. ' of ' .. api.NumSlots() .. ' slots taken' ..
            (api.IsSinglePlayer() and '' or ('  -  ' .. readyCount .. ' of ' .. humans .. ' ready')))
        Theme.SetColor(self.subtitle, C.muted)
        -- A restored game (issues #576, #580): the save, then what the launch waits for, in place of the counts.
        local restoring = self.restoreView
        if restoring then
            local map = tostring(restoring.map or '?')
            map = string.gsub(string.gsub(map, '^.*/', ''), '%.scmap$', '')
            local seconds = math.floor(restoring.seconds or 0)
            local line = string.format('Restoring a saved game on %s, saved at %d:%02d  -  %s', map,
                math.floor(seconds / 60), math.mod(seconds, 60), tostring(restoring.status))
            Theme.SetText(self.subtitle, line)
            Theme.SetColor(self.subtitle, restoring.good and C.good or C.warn)
            if line ~= self.restoreLine then
                self.restoreLine = line
                LOG('LOBBY SCREEN: ' .. line)
            end
        end
        -- Each team's size and, with other players, its players' average rating (AIs have none).
        local parts = {}
        for _, team in teamOrder do
            local figures = teams[team]
            local text = string.format('Team %d: %d %s', team - 1, figures.count, figures.count == 1 and 'player' or 'players')
            if not api.IsSinglePlayer() and figures.rated > 0 then
                text = text .. string.format(', avg %d', math.floor(figures.total / figures.rated + 0.5))
            end
            table.insert(parts, text)
        end
        Theme.SetText(self.teamsNote, table.getn(parts) > 0 and table.concat(parts, '   ') or
            'No teams chosen: everyone for themselves')

        -- Header tags: the game's rules at a glance.
        local tags = {}
        if match and match.featuredMod and match.featuredMod ~= '' then
            table.insert(tags, { kFeaturedModNames[match.featuredMod] or match.featuredMod, C.accent })
        end
        if match and (match.ratingMin or match.ratingMax) then
            table.insert(tags, { 'Rating ' .. (match.ratingMin and math.floor(match.ratingMin) or 'any') .. ' - ' ..
                (match.ratingMax and math.floor(match.ratingMax) or 'any'), C.gold })
        end
        if match and match.password then
            table.insert(tags, { 'Password', C.muted })
        elseif match and match.visibility == 'friends' then
            table.insert(tags, { 'Friends only', C.muted })
        end
        -- Only the host's own choice: whether FAF rates the game is decided by its server afterwards.
        if not api.IsSinglePlayer() and (info.GameOptions.Unranked == 'Yes' or info.GameOptions.Unranked == true
            or info.GameOptions.ScfaPlayerHandicap == 'On') then
            table.insert(tags, { 'Unrated', C.bad })
        end
        local quality = info.GameOptions.Quality
        if quality and quality > 0 and not api.IsSinglePlayer() then
            table.insert(tags, { string.format('Quality %d%%', math.floor(quality + 0.5)),
                quality >= 70 and C.good or (quality >= 50 and C.warn or C.bad) })
        end
        local gameMods = api.GameMods()
        if table.getn(gameMods) > 0 then
            table.insert(tags, { table.getn(gameMods) == 1 and '1 sim mod' or (table.getn(gameMods) .. ' sim mods'), C.warn })
        end
        if info.GameOptions.RestrictedCategories and table.getn(info.GameOptions.RestrictedCategories) > 0 then
            table.insert(tags, { 'Restrictions', C.violet })
        end
        -- As many as fit between the title and the header's buttons.
        local headerEnd = self.headerEnd()
        local fits = true
        for i, tag in self.headerTags do
            if tags[i] and fits then
                tag:SetTag(tags[i][1], tags[i][2])
                fits = tag.Right() <= headerEnd
            end
            Theme.SetVisible(tag, (tags[i] ~= nil and fits) and true or false)
        end
        Theme.SetVisible(self.presets, self.withPresets)
        if self.fillAI then
            local open = table.getn(OpenSeats(info, api.NumSlots())) > 0
            -- A restored game reserves empty seats for the saved players.
            self.fillAI:SetEnabled(open and not (api.Restore and api.Restore.Active()))
        end

        self.links = rawget(_G, 'ScfaNet_Links') and ScfaNet_Links() or nil
        self:RefreshNetwork(info)

        self:RefreshRows()
        self:RefreshMap()

        -- Mods and restrictions.
        local names = {}
        for _, mod in gameMods do
            table.insert(names, mod.name or mod.uid or '?')
        end
        Theme.SetText(self.modsText, table.getn(names) > 0 and table.concat(names, ', ') or 'No sim mods')
        Theme.SetColor(self.modsText, table.getn(names) > 0 and C.text or C.muted)
        local restricted = info.GameOptions.RestrictedCategories and table.getn(info.GameOptions.RestrictedCategories) or 0
        Theme.SetText(self.restrictText, restricted > 0 and (restricted == 1 and '1 unit restriction' or
            (restricted .. ' unit restrictions')) or 'No unit restrictions')
        if self.modsSqueeze then
            local squeeze = self.modsSqueeze()
            local watched = squeeze < 3 and not api.IsSinglePlayer()
            Theme.SetVisible(self.restrictText, squeeze < 2)
            for i, line in self.modsLines do
                Theme.SetVisible(line, i > 2 and squeeze < 4 or i <= 2 and watched)
            end
        end
        local fafGui = api.GUI()
        -- FAF's options button (the host's map dialog, a client's mod manager) says when these may open; a client's
        -- restrictions follow FAF's read-only Unit Manager button, which skirmish doesn't have.
        local host = api.IsHost()
        self.modsButton:SetEnabled(Enabled(fafGui.gameoptionsButton))
        self.modsButton:SetLabel(host and 'Manage' or 'View')
        self.restrictButton:SetEnabled(host and Enabled(fafGui.gameoptionsButton) or
            (not host and Enabled(fafGui.restrictedUnitsOrPresetsBtn)))
        -- Everyone reads every option there; only the host's page changes them.
        Theme.SetVisible(self.advanced, true)
        self.advanced:SetEnabled(true)

        local rows, changed = self:OptionRows()
        self.options:SetItems(rows)
        Theme.SetText(self.optionsNote, changed .. ' changed' .. (api.IsHost() and '' or ' by the host'))
        Theme.SetVisible(self.optionsNote, self.showOptionsNote and
            self.optionsNote.Right() + Scale(8) <= self.onlyChangedBox.Left())
        self.changedOptions = changed
        if self.sides then
            self:PaintTabs()
        end

        local observerNames = {}
        for _, observer in info.Observers:pairs() do
            table.insert(observerNames, observer.PlayerName)
        end
        Theme.SetText(self.observerText, table.getn(observerNames) > 0 and table.concat(observerNames, ', ') or 'Nobody watches')
        if self.MarkMapList then
            self:MarkMapList() -- a skirmish's map list marks the map now chosen
        end

        -- A game on our server is players against players: Launch waits for a second player, however many AIs there
        -- are (the server refuses the launch too, and a lobby whose time runs out short of players ends with no game).
        local shortOfPlayers = rawget(_G, 'ServerLobbySession') and humans < kServerMinPlayers
        local waiting = ''
        if not api.IsSinglePlayer() then
            waiting = readyCount .. ' of ' .. humans .. ' ready'
            if shortOfPlayers then
                waiting = waiting .. '  -  waiting for another player: games on our server are for ' ..
                    kServerMinPlayers .. ' or more players'
            elseif table.getn(notReady) > 0 then
                waiting = waiting .. '  -  waiting for ' .. table.concat(notReady, ', ')
            elseif api.IsHost() then
                waiting = waiting .. '  -  everyone is ready'
            else
                waiting = waiting .. '  -  the host launches'
            end
        end
        Theme.SetText(self.waiting, waiting)

        local launchButton = fafGui.launchGameButton
        Theme.SetVisible(self.launch, api.IsHost())
        local missing = kServerMinPlayers - humans
        self.launchWhy = shortOfPlayers and (missing .. ' more real player' .. (missing == 1 and ' is' or 's are') ..
            ' required to launch: games on our server are players against players, and AIs don\'t count.') or nil
        if (self.launchWhy or false) ~= (self.launchWhySaid or false) then
            self.launchWhySaid = self.launchWhy or false
            LOG('scfa-re lobby: Launch ' ..
                (self.launchWhy and ('greyed: ' .. self.launchWhy) or 'no longer held for players'))
        end
        self.launch:SetEnabled(Enabled(launchButton) and not shortOfPlayers)
        local mySlot = api.LocalSlot()
        local mine = mySlot and info.PlayerOptions[mySlot]
        -- A skirmish has no ready button, and neither does an observer.
        local withReady = mine ~= nil and not api.IsSinglePlayer()
        Theme.SetVisible(self.ready, withReady)
        if mine then
            -- While the map comes, the lobby hook holds the player's Ready.
            self.ready:SetLabel((mine.Ready or (api.ReadyHeld and api.ReadyHeld())) and 'Not ready' or 'Ready')
        end
        -- Skirmish too: watching AIs play is allowed there (FAF's lobby always allows observers in a skirmish).
        self:PlaceObserve(withReady)
        self.observe:SetEnabled(Enabled(fafGui.becomeObserver))
        self.observe:SetLabel(mine and 'Observe' or 'Take a slot')
        self:TakeObserveWish(api, mine ~= nil, fafGui.becomeObserver)
    end)
    if not ok and not self.failed then
        self.failed = true
        WARN('scfa-re lobby: the screen failed to update, FAF\'s screen shows instead: ' .. tostring(err))
        self:SetClassic(true)
    end
end

--- Issue #753: a join from the launcher's Observe (joinobserve.lua). FAF's lobby seats every joiner as a player, and
--- as an observer only when no slot is free; once seated, FAF's own Become observer asks the host to move it, once.
--- That button swaps an observer back into a slot, so it is pressed only while this player holds a slot.
function LobbyView:TakeObserveWish(api, seated, becomeObserver)
    local ok, JoinObserve = pcall(import, '/scfa/modules/lua/ui/launcher/joinobserve.lua')
    if not ok or not JoinObserve.Pending() then
        return
    end
    if api.IsHost() or api.IsSinglePlayer() then
        JoinObserve.Clear() -- a room of one's own: the wish was for another game
        return
    end
    if api.IsLocalObserver and api.IsLocalObserver() then
        JoinObserve.Clear()
        LOG('scfa-re lobby: joined as an observer (no free slot, or already moved)')
        return
    end
    if seated and Enabled(becomeObserver) then
        JoinObserve.Clear()
        LOG('scfa-re lobby: moving to the observers, as asked in the launcher')
        becomeObserver.OnClick(becomeObserver)
    end
end

--- Human players a game on our server needs before its host may launch (AIs don't count).
kServerMinPlayers = 2

--- Builds the screen over FAF's lobby; `api` is the hook's ScfaLobbyApi. `before` (optional) is the screen it takes
--- over from in the same lobby, with its chat.
function Create(api, before)
    -- Laid out again: the chat, the message being typed with the keyboard on it, and what was already told stay.
    local field = before and before.chatField
    field = field and not IsDestroyed(field) and field or nil
    local typed = field and field.edit:GetText() or ''
    local typing = field and field.edit:GetCurrentFocusControl() == field.edit
    if current and current.root then
        current.root:Destroy()
        current.backButton:Destroy()
    end
    current = false
    before = before or {}
    local view = setmetatable({ api = api, chat = before.chat or {}, side = typing and 'chat' or before.side,
        depth = before.depth, unread = before.unread, linkStates = before.linkStates, alertState = before.alertState,
        launchWhySaid = before.launchWhySaid, restoreLine = before.restoreLine }, LobbyView)
    if field then
        Anim.Quiet(0.5) -- what was on screen already does not come in a second time
    end
    view:Build()
    if typed ~= '' then
        view.chatField.edit:SetText(typed)
    end
    if typing then
        view.chatField.edit:AcquireFocus()
    end
    current = view
    view:SetClassic(Prefs.GetFromCurrentProfile('scfa_lobby_classic') and true or false)
    LOG('scfa-re lobby: shown')
    return view
end

--- FAF's lobby lost its game (text: the host left, the connection failed, a kick): said over this screen in its
--- own look; its button leaves the lobby with `leave` (FAF's ReturnToMenu). False when FAF's screen shows instead.
function OnClosed(text, leave, dialog)
    local view = current
    if not view or not view.root or view.classic or view.root:IsHidden() then
        return false
    end
    LOG('scfa-re lobby: closed: ' .. tostring(text))
    local cover
    local function Leave()
        view.closedText = nil
        view.closedLeave = nil
        cover:Destroy()
        leave()
    end
    cover = UI.Dialog(view.root, { width = 540, height = 210, children = {
        { 'title', text = 'Lobby closed', at = { left = 26, top = 22 } },
        { 'paragraph', text = text, size = 14, style = 'muted', at = { left = 26, right = 26, top = 64 } },
        { 'button', label = 'Back to the launcher', kind = 'primary', width = 220, icon = 'arrowLeft',
            at = { right = 26, bottom = 22 }, onClick = Leave },
    } })
    cover.Close = Leave
    view.closedText = text
    view.closedLeave = Leave -- tests press it with this
    -- FAF pushed its disconnect popup above the menu. Unwind the Escape handlers in that order.
    if dialog then dialog:Close() end
    if view.browser then view.browser.Back() end
    return true
end

--- The launcher's screen test (launcher.lua TestWalk, in a skirmish lobby): the calls this screen's clicks make, as
--- steps the walk runs one by one with a pause after each (Lua 5.0 can't wait inside a pcall), each followed by what
--- FAF's lobby state says; the last leaves a slot menu open for the screenshot.
function TestSteps(step)
    local view = current
    if not view then
        return { function() step('lobby: no scfa-re lobby screen') end }
    end
    local api = view.api
    local function Info()
        return api.GameInfo()
    end
    return {
        function()
            -- The network line (#587): its tip names the panel's key, a click opens the panel (it stays open on the
            -- end state's screen).
            local hit = view.networkHit
            hit.HandleEvent(hit, { Type = 'MouseEnter', Modifiers = {} })
            step('lobby: network line "' .. tostring(view.networkNote:GetText()) .. '", tip shown ' ..
                tostring(view.networkTip.saying))
            hit.HandleEvent(hit, { Type = 'MouseExit', Modifiers = {} })
            local opened = hit.HandleEvent(hit, { Type = 'ButtonPress', Modifiers = { Left = true } })
            step('lobby: network line click taken ' .. tostring(opened))
        end,
        function()
            local keys, strings = api.SlotMenu(2)
            step('lobby: slot 2 menu ' .. table.concat(keys or {}, ','))
            for i, key in keys or {} do
                if key ~= 'close' and key ~= 'occupy' and key ~= 'open' and key ~= 'close_spawn_mex' and
                    not string.find(key, '^move') then
                    api.SlotAction(2, key, LOC(strings[i]))
                    step('lobby: asked for ' .. key .. ' in slot 2')
                    break
                end
            end
        end,
        function()
            local ai = Info().PlayerOptions[2]
            step('lobby: slot 2 now ' .. (ai and (tostring(ai.PlayerName) .. ', human ' .. tostring(ai.Human)) or 'empty'))
            local fafSlot = api.GUI().slots[1]
            fafSlot.faction:SetItem(2)
            fafSlot.faction.OnClick(fafSlot.faction, 2)
            fafSlot.team:SetItem(3)
            fafSlot.team.OnClick(fafSlot.team, 3, '')
        end,
        function()
            local player = Info().PlayerOptions[1]
            step('lobby: slot 1 faction ' .. tostring(player.Faction) .. ', team ' .. tostring(player.Team))
            if Info().PlayerOptions[2] then
                local aiSlot = api.GUI().slots[2]
                aiSlot.color:SetItem(5)
                aiSlot.color.OnClick(aiSlot.color, 5)
            end
        end,
        function()
            local ai = Info().PlayerOptions[2]
            step('lobby: slot 2 colour ' .. tostring(ai and ai.PlayerColor))
            for _, option in import('/lua/ui/lobby/lobbyoptions.lua').globalOpts do
                if option.key == 'UnitCap' and option.values[2] then
                    view.askedUnitCap = option.values[2].key or option.values[2]
                    api.SetOption('UnitCap', view.askedUnitCap)
                end
            end
        end,
        function()
            step('lobby: unit cap ' .. tostring(Info().GameOptions.UnitCap) .. ' (asked ' .. tostring(view.askedUnitCap) .. ')')
            api.SetMap('/maps/scmp_007/scmp_007_scenario.lua')
        end,
        function()
            step('lobby: map ' .. tostring(Info().GameOptions.ScenarioFile))
            local saved = view.onlyChanged
            view.onlyChanged = false
            local all = view:OptionRows()
            view.onlyChanged = true
            local shown, changed = view:OptionRows()
            view.onlyChanged = saved
            step(string.format('lobby: options %d, only changed shows %d (counted %d changed), only changed on: %s',
                table.getn(all), table.getn(shown), changed, tostring(saved)))
            -- Unticked as a click does: saved to the preferences file at once (the run checks the file after).
            local box = view.onlyChangedBox
            box:SetOn(false)
            box.onToggle(box)
            step('lobby: only changed unticked, preference ' .. tostring(Prefs.GetFromCurrentProfile('scfa_lobby_only_changed')))
            step('lobby: slot 1 cpu ' .. tostring(api.Cpu(Info().PlayerOptions[1].PlayerName)) .. ', country ' ..
                tostring(Info().PlayerOptions[1].Country) .. ', columns ' .. tostring(view.layout) .. ', links ' .. tostring(view.links and view.links.mode) ..
                ', mods ' .. table.getn(api.GameMods()))
        end,
        function()
            -- A start position under the mouse lights its slot's row; leaving it puts the row back.
            view:RefreshMap()
            local marker = view.preview.startPositions and view.preview.startPositions[2]
            if not marker then
                step('lobby: map hover: no start position 2')
                return
            end
            local overlay = marker.markerOverlay
            overlay.OnRolloverEvent(overlay, 'enter')
            local lit = view.mapHoverSlot
            overlay.OnRolloverEvent(overlay, 'exit')
            local left = view.mapHoverSlot
            -- The map hidden while the mouse is on it (another side opened): no exit comes, the row isn't left lit.
            overlay.OnRolloverEvent(overlay, 'enter')
            view.preview:Hide()
            view:RefreshMap()
            local hidden = view.mapHoverSlot
            view.preview:Show()
            view:RefreshMap()
            step('lobby: map start position 2 under the mouse lights row ' .. tostring(lit) .. ', after leaving ' ..
                tostring(left) .. ', after another side opened ' .. tostring(hidden))
        end,
        function()
            view.observe.onClick(view.observe)
        end,
        function()
            view:Refresh()
            step('lobby: Observe pressed, hidden ' .. tostring(view.observe:IsHidden()) .. ', my slot ' ..
                tostring(api.LocalSlot()) .. ', watching: ' .. tostring(view.observerText:GetText()))
            view.observe.onClick(view.observe)
            -- An observer's press lists the open seats (lobby.lua): the first one is picked, as a click on it would.
            local list = api.GUI().scfaSeatList
            if list and list.seats[1] then
                if list.menu and list.menu.Close then list.menu.Close() end
                list.Pick(list.seats[1])
            end
        end,
        function()
            step('lobby: Take a slot pressed, my slot ' .. tostring(api.LocalSlot()))
        end,
        function()
            -- The game options page: every option, then one picked through it (the second fog-of-war value).
            local pages = import('/scfa/modules/lua/ui/room/roompages.lua')
            local page = pages.OpenOptions(view)
            local fog = nil
            for _, item in page.items do
                if item.key == 'FogOfWar' then
                    fog = item
                end
            end
            step('lobby: options page ' .. table.getn(page.items) .. ' options, ' .. tostring(page.changed) .. ' changed')
            if fog and fog.option.values[2] then
                view.askedFog = ValueKey(fog.option.values[2])
                api.SetOption('FogOfWar', view.askedFog)
            end
        end,
        function()
            local page = view.optionsPage
            page:Refresh()
            step('lobby: options page fog ' .. tostring(Info().GameOptions.FogOfWar) .. ' (asked ' ..
                tostring(view.askedFog) .. '), changed now ' .. tostring(page.changed))
        end,
        function()
            view.optionsPage:Destroy()
            local mods = import('/scfa/modules/lua/ui/room/roompages.lua').OpenMods(view)
            step('lobby: mods page ' .. mods.counts.game .. ' game mods (' .. mods.counts.gameOn .. ' on), ' ..
                mods.counts.ui .. ' interface mods (' .. mods.counts.uiOn .. ' on)')
        end,
        function()
            view.modsPage.kind = 'ui'
            view.modsPage:Refresh()
            step('lobby: mods page interface tab ' .. table.getn(view.modsPage.items) .. ' rows')
        end,
        function()
            -- A game mod turned on and applied through FAF's lobby, then off again.
            local page = view.modsPage
            page.kind = 'game'
            page:Refresh()
            local first = page.items[1]
            view.testMod = first and first.uid
            if first and not first.why then
                page.chosen[first.uid] = true
                page:Apply()
            else
                page:Destroy()
            end
        end,
        function()
            local names = {}
            for _, mod in api.GameMods() do
                table.insert(names, tostring(mod.name))
            end
            step('lobby: game mods after Apply: ' .. table.getn(names) .. ' (' .. table.concat(names, ', ') .. ')')
            local page = import('/scfa/modules/lua/ui/room/roompages.lua').OpenMods(view)
            if view.testMod then
                page.chosen[view.testMod] = nil
            end
            page:Apply()
        end,
        function()
            step('lobby: game mods after turning it off: ' .. table.getn(api.GameMods()))
            view:Refresh()
            view:OpenSlotMenu(3, view.rows[3])
            step('lobby: slot 3 menu open')
        end,
    }
end

--- A chat line FAF's lobby added (the hook's AddChatText), for this screen too.
function OnChat(text, name, color)
    if current then
        current:AddChat(name, text, color)
    end
end
