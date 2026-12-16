-- The launcher's Units page: every unit of the game, by faction, as the build bar shows them (icon on its land, air or
-- sea background, tech level), filtered by tech level and kind and searchable by name or id. The chosen unit's card:
-- its icon, name and role, health, shield, vision, speed, costs, build time and total damage per second, its weapons
-- (damage, damage per second, range) and its abilities. The blueprints and the numbers come from FAF's own unit
-- analyzer (/lua/ui/lobby/unitsanalyzer.lua, which FAF's lobby uses for unit restrictions), read once in the
-- background the first time the page shows.

local LayoutHelpers = import('/lua/maui/layouthelpers.lua')
local Group = import('/lua/maui/group.lua').Group
local Bitmap = import('/lua/maui/bitmap.lua').Bitmap
local UIUtil = import('/lua/ui/uiutil.lua')
local Theme = import('/scfa/modules/lua/ui/launcher/theme.lua')
local Widgets = import('/scfa/modules/lua/ui/launcher/widgets.lua')
local C = Theme.Colors
local Scale = Theme.Scale

local kTile = 92        -- a tile's width
local kTileHeight = 112 -- icon frame and name
local kGap = 10
local kFactions = {
    { 'UEF', 'UEF' }, { 'AEON', 'Aeon' }, { 'CYBRAN', 'Cybran' }, { 'SERAPHIM', 'Seraphim' }, { 'NOMADS', 'Nomads' },
}
local kTechs = {
    { 'all', 'All' }, { 'T1', 'Tech 1' }, { 'T2', 'Tech 2' }, { 'T3', 'Tech 3' }, { 'T4', 'Experimental' },
    { 'command', 'Command' },
}
local kTypes = { { 'all', 'All' }, { 'LAND', 'Land' }, { 'AIR', 'Air' }, { 'NAVAL', 'Naval' }, { 'BASE', 'Structures' } }
local kTechOrder = { command = 0, T1 = 1, T2 = 2, T3 = 3, T4 = 4 }
local kTypeOrder = { LAND = 1, AIR = 2, NAVAL = 3, BASE = 4 }
local kTechNames = { T1 = 'Tech 1', T2 = 'Tech 2', T3 = 'Tech 3', T4 = 'Experimental', command = 'Command' }
local kTypeNames = { LAND = 'Land', AIR = 'Air', NAVAL = 'Naval', BASE = 'Structure' }

local function Number(value)
    if not value then
        return '-'
    end
    local text = tostring(math.floor(value + 0.5))
    -- Thousands apart: 12 500.
    local count = 1
    while count > 0 do
        text, count = string.gsub(text, '^(-?%d+)(%d%d%d)', '%1 %2')
    end
    return text
end

--- The game's build-bar picture of a unit: its icon and the background of its kind (land, air, sea, amphibious).
local function Pictures(bp, analyzer)
    local icon = analyzer.GetImagePath(bp, bp.Faction or '')
    local back = nil
    local kind = bp.General and bp.General.Icon
    if kind then
        local path = UIUtil.UIFile('/icons/units/' .. kind .. '_up.dds')
        if path and DiskGetFileInfo(path) then
            back = path
        end
    end
    return icon, back
end

local function UnitOf(bp, analyzer)
    local tech = bp.Tech
    if tech == '' then
        tech = 'command'
    end
    local kind = bp.Type == 'HOVER' and 'LAND' or bp.Type
    local proper = bp.General and bp.General.UnitName and LOC(bp.General.UnitName) or ''
    local role = LOC(bp.Description or (bp.Interface and bp.Interface.HelpText) or '') or ''
    local icon, back = Pictures(bp, analyzer)
    return {
        key = bp.ID, id = bp.ID, bp = bp, faction = bp.Faction, tech = tech, kind = kind,
        name = proper ~= '' and proper or role, role = proper ~= '' and role or '', icon = icon, back = back,
        search = string.lower(bp.ID .. ' ' .. proper .. ' ' .. role),
    }
end

function Build(launcher, page)
    local view = { faction = 'UEF', tech = 'all', kind = 'all', top = 0, tiles = {}, units = nil, progress = 0 }
    launcher.unitsView = view

    local factionEntries = {}
    for _, faction in kFactions do
        table.insert(factionEntries, { faction[1], faction[2] })
    end
    view.tabs = Widgets.Tabs(page, factionEntries, function(key)
        view.faction = key
        view.top = 0
        view.chosen = nil
        view:Filter()
    end)
    local top = Widgets.Heading(page, 'Units', view.tabs)
    local low = Theme.Low()

    view.search = Theme.TextField(page, low and 160 or 260, low and 'Find a unit' or 'Find a unit by name or id', 'search', 40)
    LayoutHelpers.AtLeftIn(view.search, page, 0)
    view.search.Top:Set(top)
    view.search:OnChange(function()
        view.top = 0
        view:Filter()
    end)
    -- Tech and kind beside the search: two rows of choices, in a low window two buttons that open them.
    local function ChoiceRow(entries, field, left, top)
        local row = {}
        local before = nil
        for _, entry in entries do
            local key = entry[1]
            -- About 8 units a letter at 13 px, and room around it.
            local choice = Theme.Choice(page, entry[2], math.max(56, string.len(entry[2]) * 8 + 28), function()
                view[field] = key
                view.top = 0
                view:Filter()
            end)
            choice.key = key
            choice.field = field
            local after = before
            choice.Left:Set(function() return after and (after.Right() + Scale(6)) or left() end)
            choice.Top:Set(top)
            table.insert(row, choice)
            before = choice
        end
        return row
    end
    local function ChoiceButton(entries, field, all, before)
        local named = { { 'all', all } }
        for i = 2, table.getn(entries) do
            named[i] = entries[i]
        end
        local button = Widgets.Picker(page, named, 121, function(key)
            view[field] = key
            view.top = 0
            view:Filter()
        end)
        button.field = field
        button.Left:Set(function() return before.Right() + Scale(8) end)
        button.Top:Set(view.search.Top)
        return button
    end
    view.techChoices, view.kindChoices, view.pickers = {}, {}, {}
    if low then
        view.pickers[1] = ChoiceButton(kTechs, 'tech', 'All techs', view.search)
        view.pickers[2] = ChoiceButton(kTypes, 'kind', 'All kinds', view.pickers[1])
    else
        view.techChoices = ChoiceRow(kTechs, 'tech', function() return view.search.Right() + Scale(20) end,
            function() return view.search.Top() end)
        view.kindChoices = ChoiceRow(kTypes, 'kind', function() return view.search.Right() + Scale(20) end,
            function() return view.techChoices[1].Bottom() + Scale(8) end)
    end

    -- The tiles on the left, the chosen unit on the right.
    local area, detail = Widgets.ListAndDetails(page, top, low and view.search or view.kindChoices[1], low and 380 or 480)
    view.area = area
    view.note = Theme.Paragraph(area, 14, C.subtle)
    view.note.Left:Set(area.Left)
    view.note.Right:Set(function() return area.Left() + math.min(area.Width(), Scale(600)) end)
    view.note.Top:Set(function() return area.Top() + Scale(8) end)
    view.loader = Theme.Loader(area)
    LayoutHelpers.AtCenterIn(view.loader, area)
    local tiles = Widgets.CardList(area, view)

    -- The card: picture, name, role and what it is; the numbers; weapons; abilities. Closer in a low window.
    local x = low and 14 or 24
    view.frame = Theme.Panel(detail, 'ff08121a', C.line)
    LayoutHelpers.SetDimensions(view.frame, low and 56 or 84, low and 56 or 84)
    LayoutHelpers.AtLeftTopIn(view.frame, detail, x, low and 12 or 22)
    view.back = Bitmap(view.frame)
    view.back:DisableHitTest()
    LayoutHelpers.FillParentFixedBorder(view.back, view.frame, 1)
    view.back.Depth:Set(function() return view.frame.Depth() + 1 end)
    view.icon = Bitmap(view.frame)
    view.icon:DisableHitTest()
    LayoutHelpers.FillParentFixedBorder(view.icon, view.frame, 1)
    view.icon.Depth:Set(function() return view.frame.Depth() + 2 end)
    view.name = low and Theme.Cell(detail, 16, C.text, true) or Theme.Text(detail, '', 20, C.text, true)
    view.name.Left:Set(function() return view.frame.Right() + Scale(low and 12 or 16) end)
    view.name.Top:Set(function() return view.frame.Top() + Scale(low and 0 or 4) end)
    view.role = Theme.Cell(detail, low and 12 or 13, C.muted)
    view.role.Left:Set(view.name.Left)
    view.role.Right:Set(function() return detail.Right() - Scale(x) end)
    view.role.Top:Set(function() return view.name.Bottom() + Scale(low and 2 or 4) end)
    view.what = Theme.Cell(detail, 12, C.subtle)
    view.what.Left:Set(view.name.Left)
    view.what.Right:Set(view.role.Right)
    view.what.Top:Set(function() return view.role.Bottom() + Scale(low and 2 or 6) end)
    if low then
        view.name.Right:Set(view.role.Right)
    end
    -- Over the background battle: the unit in 3D, live in the battle with the camera on it (launcher:WatchUnit).
    view.view3d = Theme.Button(detail, low and '3D' or 'View in 3D', function()
        local unit = view.chosen
        if unit and not launcher:WatchUnit(unit.id, unit.name) then
            LOG('LAUNCHER: units: no battle to show ' .. unit.id .. ' in')
        end
    end, 'secondary', { icon = 'units', height = low and 34 or 30 })
    view.view3d.Right:Set(function() return detail.Right() - Scale(x) end)
    view.view3d.Top:Set(view.frame.Top)
    -- The role and kind lines end before the button (a launcher over the battle; it is built again without one).
    if launcher.battle then
        view.role.Right:Set(function() return view.view3d.Left() - Scale(12) end)
    end

    view.stats = {}
    local labels = { 'Health', 'Shield', 'Vision', 'Speed', 'Mass', 'Energy', 'Build time', 'Damage / s' }
    local colors = { C.good, C.accent, C.text, C.text, C.gold, C.warn, C.text, C.bad }
    for i, label in labels do
        local column = math.mod(i - 1, 4)
        local line = math.floor((i - 1) / 4)
        local key = Theme.Text(detail, string.upper(label), 10, C.subtle, true)
        key.Left:Set(function()
            return detail.Left() + Scale(x) + math.floor((detail.Width() - Scale(2 * x)) * column / 4)
        end)
        key.Top:Set(function() return view.frame.Bottom() + Scale(low and 8 + line * 34 or 20 + line * 46) end)
        local value = Theme.Text(detail, '', low and 14 or 16, colors[i] or C.text, true)
        value.Left:Set(key.Left)
        value.Top:Set(function() return key.Bottom() + Scale(low and 1 or 4) end)
        view.stats[i] = value
    end
    local lastValue = view.stats[8]

    view.abilities = Theme.Paragraph(detail, 12, C.muted)
    view.abilities.Left:Set(function() return detail.Left() + Scale(x) end)
    view.abilities.Right:Set(function() return detail.Right() - Scale(x) end)
    view.abilities.Top:Set(function() return lastValue.Bottom() + Scale(low and 5 or 16) end)
    local over = view.abilities -- what the weapons stand under: their caption, which a low window has no room for
    if low then
        view.abilities.maxLines = 1
    else
        over = Theme.Caption(detail, 'Weapons', C.accent)
        over.Left:Set(view.abilities.Left)
        over.Top:Set(function() return view.abilities.Bottom() + Scale(14) end)
    end
    view.weapons = Widgets.VirtualList(detail, {
        { 'Weapon', 0.46, function(item) return item.name end },
        { 'Damage', 0.18, function(item) return item.damage end, C.muted },
        { 'Per s', 0.18, function(item) return item.dps end, C.bad },
        { 'Range', 0.18, function(item) return item.range end, C.muted },
    }, function(item) end, low and { sort = false, rowHeight = 24 } or nil)
    view.weapons.Left:Set(view.abilities.Left)
    view.weapons.Right:Set(view.abilities.Right)
    view.weapons.Top:Set(function() return over.Bottom() + Scale(low and 2 or 8) end)
    view.weapons.Bottom:Set(function() return detail.Bottom() - Scale(low and 22 or 40) end)
    view.footnote = Theme.Text(detail, "* not in damage per second: an upgrade's weapon, overcharge or a defence",
        low and 10 or 11, C.subtle)
    view.footnote.Left:Set(view.abilities.Left)
    view.footnote.Bottom:Set(function() return detail.Bottom() - Scale(low and 6 or 16) end)
    Theme.SizeFromEdges(view.weapons)
    view.noWeapons = Theme.Text(detail, 'No weapons.', 12, C.subtle)
    view.noWeapons.Left:Set(view.abilities.Left)
    view.noWeapons.Top:Set(function() return over.Bottom() + Scale(36) end)

    local function Tile(index)
        local tile = view.tiles[index]
        if tile then
            return tile
        end
        tile = Theme.Panel(area, 'ff0d1c27', C.line)
        LayoutHelpers.SetDimensions(tile, kTile, kTileHeight)
        tile.frame = Group(tile)
        LayoutHelpers.SetDimensions(tile.frame, 64, 64)
        LayoutHelpers.AtHorizontalCenterIn(tile.frame, tile)
        LayoutHelpers.AtTopIn(tile.frame, tile, 10)
        tile.back = Bitmap(tile.frame)
        tile.back:DisableHitTest()
        LayoutHelpers.FillParent(tile.back, tile.frame)
        tile.back.Depth:Set(function() return tile.Depth() + 2 end)
        tile.icon = Bitmap(tile.frame)
        tile.icon:DisableHitTest()
        LayoutHelpers.FillParent(tile.icon, tile.frame)
        tile.icon.Depth:Set(function() return tile.Depth() + 3 end)
        tile.tech = Theme.Text(tile, '', 10, C.text, true)
        LayoutHelpers.AtLeftTopIn(tile.tech, tile, 6, 4)
        tile.tech.Depth:Set(function() return tile.Depth() + 4 end)
        tile.name = Theme.Cell(tile, 11, C.muted)
        tile.name.Left:Set(function() return tile.Left() + Scale(6) end)
        tile.name.Right:Set(function() return tile.Right() - Scale(6) end)
        tile.name.Top:Set(function() return tile.frame.Bottom() + Scale(8) end)
        Theme.HitArea(tile, function(self, event)
            if not tile.unit then
                return false
            end
            if event.Type == 'MouseEnter' then
                tile.over = true
                view:Paint()
            elseif event.Type == 'MouseExit' then
                tile.over = false
                view:Paint()
            elseif event.Type == 'ButtonPress' and event.Modifiers.Left then
                Theme.ClickSound()
                view.chosen = tile.unit
                view:Paint()
                return true
            elseif event.Type == 'WheelRotation' then
                view.top = math.max(0, view.top + (event.WheelRotation > 0 and -1 or 1))
                view:Paint()
                return true
            end
            return false
        end)
        view.tiles[index] = tile
        return tile
    end

    ----------------------------------------------------------------------------------------------------------------

    --- Reads every unit's blueprint through FAF's analyzer, in the background with its progress.
    function view:Load()
        self.loading = true
        local ok, why = pcall(function()
            local analyzer = import('/lua/ui/lobby/unitsanalyzer.lua')
            local notifier = import('/lua/ui/lobby/tasknotifier.lua').Create()
            notifier.OnProgressCallback = function(task)
                view.progress = notifier.totalProgress or 0
            end
            notifier.OnCompleteCallback = function()
                local done, err = pcall(function() view:Loaded(analyzer) end)
                if not done then
                    view.failure = tostring(err)
                    WARN('LAUNCHER: units: ' .. tostring(err))
                end
            end
            analyzer.FetchBlueprints({}, false, notifier)
        end)
        if not ok then
            self.failure = tostring(why)
            WARN('LAUNCHER: units: the blueprints did not load: ' .. tostring(why))
        end
    end

    function view:Loaded(analyzer)
        local all = analyzer.GetBlueprintsList().All or {}
        local units = {}
        local counts = {}
        for id, bp in all do
            if bp.Type ~= 'UPGRADE' and bp.Faction and bp.Faction ~= 'UNKNOWN' and kTechOrder[bp.Tech == '' and 'command' or bp.Tech] then
                local unit = UnitOf(bp, analyzer)
                table.insert(units, unit)
                counts[unit.faction] = (counts[unit.faction] or 0) + 1
            end
        end
        table.sort(units, function(a, b)
            local ta, tb = kTechOrder[a.tech] or 9, kTechOrder[b.tech] or 9
            if ta ~= tb then
                return ta < tb
            end
            local ka, kb = kTypeOrder[a.kind] or 9, kTypeOrder[b.kind] or 9
            if ka ~= kb then
                return ka < kb
            end
            return a.id < b.id
        end)
        self.analyzer = analyzer
        self.units = units
        self.counts = counts
        self.loading = false
        LOG('LAUNCHER: units: ' .. table.getn(units) .. ' units read')
        self:Filter()
    end

    function view:Filter()
        if not self.units then
            return
        end
        local text = string.lower(self.search.edit:GetText() or '')
        local shown = {}
        for _, unit in self.units do
            if unit.faction == self.faction and (self.tech == 'all' or unit.tech == self.tech) and
                (self.kind == 'all' or unit.kind == self.kind) and (text == '' or string.find(unit.search, text, 1, true)) then
                table.insert(shown, unit)
            end
        end
        self.shown = shown
        -- The chosen unit stays while the filter still shows it.
        local still = false
        for _, unit in shown do
            still = still or unit == self.chosen
        end
        if not still then
            self.chosen = shown[1]
        end
        self:Paint()
    end

    --- The chosen unit's numbers and weapons, read once per unit.
    function view:Facts(unit)
        if unit.facts then
            return unit.facts
        end
        local bp = unit.bp
        local analyzer = self.analyzer
        local eco = analyzer.GetEconomyStats(bp)
        local weapons = {}
        local okWeapons, list = pcall(analyzer.GetWeaponsStats, bp)
        -- The total counts the weapons the unit fires as built. Not counted, and marked "*": an upgrade's weapon (an
        -- ACU's missiles), overcharge (an ability paid with energy, not steady fire) and defensive weapons.
        local total = { DPS = 0 }
        local uncounted = false
        if okWeapons then
            for i, weapon in list do
                local upgrade = weapon.EnabledByEnhancement ~= nil and weapon.EnabledByEnhancement ~= ''
                local overcharge = weapon.OverChargeWeapon or string.find(string.lower(weapon.Label or ''), 'overcharge')
                local category = weapon.Category or weapon.WeaponCategory
                local counted = not upgrade and not overcharge and category ~= 'Defense' and category ~= 'Death' and
                    category ~= 'Teleport'
                uncounted = uncounted or not counted
                table.insert(weapons, {
                    key = tostring(i),
                    name = (counted and '' or '* ') .. LOC(weapon.DisplayName or '?') ..
                        ((weapon.Count or 1) > 1 and ('  x' .. weapon.Count) or ''),
                    damage = Number(weapon.Damage), dps = weapon.DPS and weapon.DPS >= 0 and Number(weapon.DPS) or '-',
                    range = Number(weapon.Range),
                })
                if counted and weapon.DPS and weapon.DPS > 0 then
                    total.DPS = total.DPS + weapon.DPS
                end
            end
        end
        local speed = bp.Air and bp.Air.MaxAirspeed and bp.Air.MaxAirspeed > 0 and bp.Air.MaxAirspeed or
            (bp.Physics and bp.Physics.MaxSpeed)
        local abilities = {}
        for _, ability in (bp.Display and bp.Display.Abilities or {}) do
            table.insert(abilities, LOC(ability))
        end
        unit.facts = {
            values = {
                Number(bp.Defense and bp.Defense.MaxHealth),
                Number(bp.Defense and bp.Defense.Shield and bp.Defense.Shield.ShieldMaxHealth),
                Number(bp.Intel and bp.Intel.VisionRadius),
                speed and speed > 0 and string.format('%.1f', speed) or '-',
                Number(eco.BuildCostMass), Number(eco.BuildCostEnergy), Number(eco.BuildTime),
                total.DPS and total.DPS > 0 and Number(total.DPS) or '-',
            },
            weapons = weapons,
            uncounted = uncounted,
            abilities = table.concat(abilities, '  -  '),
        }
        return unit.facts
    end

    function view:Paint()
        local counts = {}
        for faction, count in (self.counts or {}) do
            counts[faction] = count
        end
        self.tabs:Set(self.faction, counts)
        -- Nomads only when a mod brings them.
        for _, tab in self.tabs.items do
            if tab.key == 'NOMADS' then
                Theme.SetVisible(tab, (counts.NOMADS or 0) > 0)
            end
        end
        for _, list in { self.techChoices, self.kindChoices } do
            for _, choice in list do
                choice.selected = choice.key == self[choice.field]
                choice:Paint(false)
            end
        end
        for _, picker in self.pickers do
            picker:SetPicked(self[picker.field])
        end
        Theme.SetVisible(self.loader, self.units == nil and not self.failure)
        local note = ''
        if self.failure then
            note = 'The units didn\'t load: ' .. self.failure
        elseif not self.units then
            note = 'Reading the units\' blueprints...  ' .. math.floor((self.progress or 0) * 100) .. '%'
        elseif self.shown and table.getn(self.shown) == 0 then
            note = 'No unit matches.'
        end
        self.note:SetText(note, self.failure and C.bad or C.subtle)

        -- The tiles, a row at a time from `top`.
        local shown = self.shown or {}
        local first, places, Place = tiles:Fit(table.getn(shown), kTile, kTileHeight, kGap)
        for i = 1, places do
            local tile = Tile(i)
            local unit = shown[first + i]
            tile.unit = unit
            Theme.SetVisible(tile, unit ~= nil)
            if unit then
                Place(tile, i)
                if tile.shownIcon ~= unit.icon then
                    tile.shownIcon = unit.icon
                    tile.icon:SetTexture(unit.icon)
                end
                if unit.back and tile.shownBack ~= unit.back then
                    tile.shownBack = unit.back
                    tile.back:SetTexture(unit.back)
                end
                Theme.SetVisible(tile.back, unit.back ~= nil)
                Theme.SetText(tile.tech, unit.tech == 'command' and 'ACU' or unit.tech)
                Theme.SetText(tile.name, unit.name)
                local chosen = self.chosen == unit
                Theme.SetColor(tile.name, chosen and C.accent or (tile.over and C.text or C.muted))
                tile:SetColors(chosen and 'ff123145' or (tile.over and C.raised or 'ff0d1c27'),
                    chosen and C.accent or (tile.over and C.lineStrong or C.line))
            end
        end
        for i = places + 1, table.getn(self.tiles) do
            Theme.SetVisible(self.tiles[i], false)
        end

        -- The card.
        local unit = self.chosen
        Theme.SetVisible(self.frame, unit ~= nil)
        if unit then
            if self.shownIcon ~= unit.icon then
                self.shownIcon = unit.icon
                self.icon:SetTexture(unit.icon)
            end
            if unit.back and self.shownBack ~= unit.back then
                self.shownBack = unit.back
                self.back:SetTexture(unit.back)
            end
            Theme.SetVisible(self.back, unit.back ~= nil)
        end
        Theme.SetText(self.name, unit and unit.name or '')
        Theme.SetText(self.role, unit and unit.role or '')
        Theme.SetText(self.what, unit and ((kTechNames[unit.tech] or unit.tech) .. '  -  ' .. (kTypeNames[unit.kind] or
            unit.kind) .. '  -  ' .. string.upper(unit.id)) or '')
        local facts = unit and self:Facts(unit)
        for i, value in self.stats do
            Theme.SetText(value, facts and facts.values[i] or '')
        end
        if self.abilitiesFor ~= unit then
            self.abilitiesFor = unit
            self.abilities:SetText(facts and facts.abilities or '', C.muted)
        end
        local weapons = facts and facts.weapons or {}
        if self.weapons.items ~= weapons then
            self.weapons.top = 1
            self.weapons:SetItems(weapons)
        end
        Theme.SetVisible(self.noWeapons, unit ~= nil and table.getn(weapons) == 0)
        Theme.SetVisible(self.view3d, unit ~= nil and launcher.battle and
            import('/scfa/modules/lua/ui/launcher/battle.lua').InBattle() and true or false)
        Theme.SetVisible(self.footnote, facts ~= nil and facts.uncounted)
    end

    function view:Refresh()
        if not self.units and not self.loading and not self.failure then
            self:Load()
        end
        self:Paint()
    end

    return view
end
