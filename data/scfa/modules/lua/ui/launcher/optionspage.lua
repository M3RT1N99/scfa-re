-- The launcher's Options page: FAF's options (/lua/options/options.lua, with the engine's own merged in by
-- scfa's hook), drawn in the launcher's look. A tab per section and a search over all of them; toggles as
-- dropdowns of their states, sliders with their value. Changes wait for Apply, which goes through FAF's options logic
-- (optionsLogic.SetCurrent), so an option that needs a restart or a check ("keep these settings?") asks as in FAF's own
-- screen. A Profile tab switches profiles (each profile has its own options).

local UIUtil = import('/lua/ui/uiutil.lua')
local LayoutHelpers = import('/lua/maui/layouthelpers.lua')
local Group = import('/lua/maui/group.lua').Group
local Theme = import('/scfa/modules/lua/ui/launcher/theme.lua')
local Anim = import('/scfa/modules/lua/ui/launcher/anim.lua')
local Widgets = import('/scfa/modules/lua/ui/launcher/widgets.lua')
local C = Theme.Colors
local Scale = Theme.Scale

-- An option's line, in units: a title and a line of help under it on the left, its control on the right. In a low
-- window (Theme.Low) the lines are closer and an option is half a line, and a header's line is only its text's.
local kRoomy = { line = 58, header = 58, heading = 26, title = 6, titleSize = 14, about = 28, left = 12, right = 16,
    controls = 420, button = 10, choice = 300, use = 160, track = 25, trackWidth = 226, trackRight = 90, grip = 12,
    value = 18, valueSize = 14 }
local kLow = { line = 40, header = 26, heading = 6, title = 3, titleSize = 13, about = 19, left = 8, right = 12,
    controls = 174, button = 3, choice = 150, use = 130, track = 18, trackWidth = 112, trackRight = 56, grip = 16,
    value = 11, valueSize = 13 }

local function Logic()
    return import('/lua/options/optionsLogic.lua')
end

local function CopyTable(source)
    local copy = {}
    for key, value in source or {} do
        copy[key] = value
    end
    return copy
end

local function Text(value)
    return LOC(value or '')
end

--- An option's help in the player's language: FAF's tooltip (options_<key>, translated by the game's own LOC), else
--- its tip, else the launcher's own text for options FAF has none for (optionhelp.lua, per language).
local function Help(item)
    -- The launcher's own translation of the engine's options (FAF's are translated by FAF, through LOC below).
    local helpOk, own = pcall(import, '/scfa/modules/lua/ui/launcher/optionhelp.lua')
    local translated = helpOk and own.Translated(item.key)
    if translated then
        return Text(translated) -- LOC fills in the key names ({i ...}) some of FAF's texts have
    end
    local ok, tooltips = pcall(import, '/lua/ui/help/tooltips.lua')
    local info = ok and tooltips and tooltips.Tooltips and tooltips.Tooltips['options_' .. tostring(item.key)]
    if info and info.description and info.description ~= '' then
        return Text(info.description)
    end
    if item.tip then
        return Text(item.tip)
    end
    return helpOk and own.Help(item.key) or ''
end

--- `text` cut to fit `control`'s width (or `width` pixels), whole characters (UTF-8) and "..." when cut: the row's one
--- line of help; the whole text shows under the list while the mouse is on the row.
local function FitLine(control, text, width)
    width = width or control.Right() - control.Left()
    if width <= 0 or control:GetStringAdvance(text) <= width then
        return text
    end
    -- The byte where each character starts (a UTF-8 continuation byte is 0x80-0xBF).
    local starts = {}
    for i = 1, string.len(text) do
        local byte = string.byte(text, i)
        if byte < 128 or byte >= 192 then
            table.insert(starts, i)
        end
    end
    local low, high = 1, table.getn(starts)
    while low < high do
        local middle = math.floor((low + high + 1) / 2)
        if control:GetStringAdvance(string.sub(text, 1, starts[middle] - 1) .. '...') <= width then
            low = middle
        else
            high = middle - 1
        end
    end
    local cut = string.sub(text, 1, starts[low] - 1)
    cut = string.gsub(cut, '[%s,;:]+$', '')
    return cut .. '...'
end

--- A slider's step. FAF's options give 0 for a slider without steps (the mouse wheel's speed, 1 to 100): whole numbers
--- when it spans 10 or more, else hundredths.
local function SliderStep(item)
    local custom = item.custom or {}
    local inc = tonumber(custom.inc) or 1
    if inc <= 0 then
        inc = ((custom.max or 1) - (custom.min or 0)) >= 10 and 1 or 0.01
    end
    return inc
end

--- A slider's value as text: whole numbers unless its step is a fraction.
local function SliderText(item, value)
    local inc = SliderStep(item)
    if inc < 1 then
        return string.format('%.2f', value or 0)
    end
    return tostring(math.floor((value or 0) + 0.5))
end

--- A toggle's state text for `value`.
local function StateText(item, value)
    for _, state in item.custom and item.custom.states or {} do
        if state.key == value then
            return Text(state.text)
        end
    end
    return tostring(value)
end

-- Keep the shared options table intact for the classic dialog. Reuse the actual option
-- objects so the existing scale callbacks, saved values and previews still apply.
function LauncherSections(data)
    if not data.ui then return data end
    local groups = {
        { 'Menu and lobby size', 'menu_scale', 'menu_text_scale' },
        { 'Network diagnostics', 'scfa_menu_ice_debug' },
        { 'Hosting', 'scfa_lobby_rotate_invitations' },
        { 'Notifications', 'scfa_menu_toasts', 'scfa_menu_desktop', 'scfa_menu_match_sound',
            'scfa_menu_message_notices', 'scfa_menu_party_notices', 'scfa_menu_friend_notices' },
        { 'Appearance and sound', 'scfa_reduce_motion', 'scfa_menu_battle', 'scfa_menu_battle_sound' },
        { 'Discord', 'scfa_discord_status', 'scfa_discord_join' },
        { 'Steam', 'scfa_steam_status', 'scfa_steam_overlay' },
        { 'Updates', 'scfa_auto_update' },
    }
    local byKey = {}
    for _, item in data.ui.items do
        if item.key then byKey[item.key] = item end
    end
    local menu = { title = 'Menu Settings', items = {} }
    local moved = {}
    for _, group in groups do
        local heading = group[1]
        for i = 2, table.getn(group) do
            local item = byKey[group[i]]
            if item then
                if heading then
                    table.insert(menu.items, { type = 'header', title = heading })
                    heading = nil
                end
                table.insert(menu.items, item)
                moved[item.key] = true
            end
        end
    end
    if table.getn(menu.items) == 0 then return data end
    local sections = CopyTable(data)
    sections.menu = menu
    sections.ui = CopyTable(data.ui)
    sections.ui.items = {}
    for _, item in data.ui.items do
        if not moved[item.key] then table.insert(sections.ui.items, item) end
    end
    return sections
end

-- The page is built again (a profile switch, a new text size) while open; it comes back on the same tab.
local lastTab

function Build(launcher, page)
    local view = { tab = nil, rows = {}, top = 1, entries = {}, lines = {} }
    launcher.optionsView = view
    local low = Theme.Low()
    local size = low and kLow or kRoomy

    view.sections = {}
    local tabs = {}
    local ok, data = pcall(Logic().GetOptionsData)
    view.data = LauncherSections(ok and data or {})
    local ordered = import('/lua/options/options.lua').optionsOrder or {}
    for _, key in ordered do
        if view.data[key] then
            table.insert(tabs, { key, Text(view.data[key].title) })
            table.insert(view.sections, key)
            if key == 'ui' and view.data.menu then
                table.insert(tabs, { 'menu', view.data.menu.title })
                table.insert(view.sections, 'menu')
            end
        end
    end
    table.insert(tabs, { 'keys', 'Key bindings' })
    local PhonePage = import('/scfa/modules/lua/ui/launcher/phonepage.lua')
    local sharing = PhonePage.Available()
    if sharing then
        table.insert(tabs, { 'phone', 'Share to phone' })
    end
    table.insert(tabs, { 'profile', 'Profile' })
    -- The tab last shown, while it still exists (Menu Settings is there only when its options are).
    local known = lastTab == 'keys' or lastTab == 'profile' or (lastTab == 'phone' and sharing) or
        (lastTab and view.data[lastTab] ~= nil)
    view.tab = known and lastTab or view.sections[1] or 'profile'
    view.tabs = Widgets.Tabs(page, tabs, function(key)
        lastTab = key
        view.tab = key
        view.top = 1
        view.search.edit:SetText('')
        view:Refresh()
    end)
    local top, title = Widgets.Heading(page, 'Options', view.tabs)
    -- A host with its own title over the page (the in-game dialog with Updated UI visuals) drops the page's heading.
    if launcher.ownTitle and title then
        title:Destroy()
        title = nil
        view.tabs.Left:Set(page.Left)
    end
    -- Keep every tab reachable with a large text scale or a narrow window. Give the
    -- tabs the title's space first, then reduce only their font if still necessary.
    local function FitTabs()
        local width = page.Width()
        if view.tabWidth == width then return end
        view.tabWidth = width
        local items = view.tabs.items
        local last = items[table.getn(items)]
        view.tabs.Left:Set(page.Left)
        for size = 13, 8, -1 do
            for _, tab in items do
                tab.label:SetFont(Theme.Fonts.bold, size)
            end
            if last.Right() <= page.Right() then break end
        end
        if title then
            local room = last.Right() + title.Width() + Scale(40) <= page.Right()
            Theme.SetVisible(title, room)
            if room then
                view.tabs.Left:Set(function() return title.Right() + Scale(40) end)
            end
        end
    end

    view.search = Theme.TextField(page, low and 200 or 320, 'Search all options', 'search', 60)
    LayoutHelpers.AtLeftIn(view.search, page, 0)
    view.search.Top:Set(top)
    view.search:OnChange(function()
        view.top = 1
        view:Refresh()
    end)

    -- Apply, Revert and Defaults at the top right; what changed beside them.
    view.apply = Theme.Button(page, 'Apply', function() view:Apply() end, 'primary', { width = 140, icon = 'check' })
    view.apply.Right:Set(page.Right)
    view.apply.Top:Set(view.search.Top)
    view.revert = Theme.Button(page, 'Revert', function() view:Revert() end, 'secondary', { width = low and 90 or 120 })
    view.revert.Right:Set(function() return view.apply.Left() - Scale(10) end)
    view.revert.Top:Set(view.search.Top)
    view.defaults = Theme.Button(page, 'Defaults', function() view:Defaults() end, 'ghost', { width = low and 90 or 120 })
    view.defaults.Right:Set(function() return view.revert.Left() - Scale(10) end)
    view.defaults.Top:Set(view.search.Top)
    view.changes = Theme.Text(page, '', 12, C.accent)
    view.changes.Right:Set(function() return view.defaults.Left() - Scale(16) end)
    LayoutHelpers.AtVerticalCenterIn(view.changes, view.apply)

    -- The rows, and the help of the one under the mouse below them; in a low window the rows take that room too, and
    -- the help shows beside its row.
    local panel = Theme.Panel(page, C.panel, C.line)
    Theme.Brackets(panel, C.accent)
    panel.Left:Set(page.Left)
    panel.Right:Set(page.Right)
    panel.Top:Set(function() return view.search.Bottom() + Scale(low and 8 or 16) end)
    panel.Bottom:Set(function() return page.Bottom() - Scale(low and 0 or 70) end)
    view.panel = panel
    local area = Group(panel)
    area.Left:Set(function() return panel.Left() + Scale(low and 8 or 24) end)
    area.Right:Set(function() return panel.Right() - Scale(low and 4 or 20) end)
    area.Top:Set(function() return panel.Top() + Scale(low and 4 or 10) end)
    area.Bottom:Set(function() return panel.Bottom() - Scale(low and 4 or 10) end)
    area.Width:Set(function() return area.Right() - area.Left() end)
    area.Height:Set(function() return area.Bottom() - area.Top() end)
    view.area = area
    view.mark = Widgets.ScrollMark(area, view)
    Theme.WheelArea(area, function(up)
        local step = up and -3 or 3
        view.top = math.max(1, math.min(view.top + step, math.max(1, table.getn(view.lines) - view:Shown() + 1)))
        view:Paint()
    end)
    view.help = Theme.Paragraph(page, 13, C.muted)
    view.help.Left:Set(page.Left)
    view.help.Right:Set(page.Right)
    view.help.Top:Set(function() return panel.Bottom() + Scale(12) end)
    local tip = low and Theme.Tip(page, 380) or nil
    local taps = low and Theme.Touch()
    --- The whole help of the option in `row`; nil: none any more (under the rows the last one stays to be read).
    local function ShowHelp(row)
        local item = row and row.entry and row.entry.item
        if not tip then
            if item then
                view.help:SetText(Help(item), C.muted)
            end
        elseif item and Help(item) ~= '' then
            tip.row, tip.item = row, item
            tip:Say(Text(item.title) .. ': ' .. Help(item), C.text, row.back) -- the row may have cut the title
        else
            tip:Quiet()
        end
    end

    -- The Key bindings tab (keyspage.lua): its own list and presets where the options' rows are.
    local keysBuilt, keysWhy = pcall(function()
        import('/scfa/modules/lua/ui/launcher/keyspage.lua').Build(launcher, page, view)
    end)
    if not keysBuilt then
        WARN('LAUNCHER: the key bindings tab failed to build: ' .. tostring(keysWhy))
    end
    -- The Share to phone tab (phonepage.lua), on builds that share.
    if sharing then
        local phoneBuilt, phoneWhy = pcall(function() PhonePage.Build(launcher, page, view) end)
        if not phoneBuilt then
            WARN('LAUNCHER: the share to phone tab failed to build: ' .. tostring(phoneWhy))
        end
    end

    -- -------------------------------------------------------------------------------------------------------------

    -- In a game with Updated UI visuals on (Options > Interface), a wide options window shows two columns, as the
    -- remastered design's does.
    local wide = not low and SessionIsActive() and import('/scfa/modules/lua/ui/remaster/remaster.lua').Enabled()

    --- The entries in lines of `height` units: a header has one to itself, and in a low window that is wide enough (or a
    --- wide one in a game with the updated visuals) the options stand two to a line.
    local function Lines(entries)
        local columns = ((low and area.Width() >= Scale(680)) or (wide and area.Width() >= Scale(1400))) and 2 or 1
        local lines = {}
        local open = nil -- the line that has room for another option
        for _, entry in entries do
            if entry.kind == 'header' then
                table.insert(lines, { entry, columns = 1, height = size.header })
                open = nil
            elseif open then
                table.insert(open, entry)
                open = nil
            else
                local line = { entry, columns = columns, height = size.line }
                table.insert(lines, line)
                open = columns > 1 and line or nil
            end
        end
        return lines
    end

    --- How many lines the list shows at its end, which is where it stops.
    function view:Shown()
        local room = self.area.Bottom() - self.area.Top()
        local shown = 0
        for i = table.getn(self.lines), 1, -1 do
            room = room - Scale(self.lines[i].height)
            if room < 0 then
                break
            end
            shown = shown + 1
        end
        return math.max(1, shown)
    end

    --- The entries on screen from the first line on, each with its place: its column of `columns`, and how many units
    --- `down` the list its line is.
    local function OnScreen()
        local cells = {}
        local room = view.area.Bottom() - view.area.Top()
        local down = 0
        for i = view.top, table.getn(view.lines) do
            local line = view.lines[i]
            room = room - Scale(line.height)
            if room < 0 and i > view.top then
                break
            end
            for column, entry in ipairs(line) do
                table.insert(cells, { entry = entry, column = column, columns = line.columns, down = down })
            end
            down = down + line.height
        end
        return cells
    end

    function view:Scrolled()
        return self.top, self:Shown(), table.getn(self.lines)
    end

    --- The values as they are saved, and the ones being edited.
    function view:Load()
        local ok, current = pcall(Logic().GetCurrent)
        self.current = ok and CopyTable(current) or {}
        self.pending = CopyTable(self.current)
        pcall(Logic().Repopulate) -- lists that depend on the machine (displays, resolutions)
        for _, section in self.data do
            for _, item in section.items do
                if item.init then
                    pcall(item.init)
                end
                -- What FAF's logic calls to show a value it set (a verify undo, a restart cancel) on the control.
                local this = item
                this.control = this.control or true
                this.change = function(control, value)
                    view.pending[this.key] = value
                    view:Paint()
                end
            end
        end
    end

    function view:Changed()
        local count = 0
        for key, value in self.pending do
            if self.current[key] ~= value then
                count = count + 1
            end
        end
        return count
    end

    function view:Set(item, value)
        ShowHelp(nil)
        self.pending[item.key] = value
        if item.update then
            pcall(item.update, nil, value) -- a live preview (volumes)
        end
        self:Paint()
    end

    function view:Apply()
        local logic = Logic()
        logic.SetSummonRestartDialogCallback(function(proceed, cancel)
            UIUtil.QuickDialog(GetFrame(0), 'Some of these changes take effect only after the game starts again.',
                'Quit the game now', proceed, 'Keep playing', cancel, nil, nil, true,
                { worldCover = true, enterButton = 1, escapeButton = 2 })
        end)
        logic.SetSummonVerifyDialogCallback(function(undo)
            local answered = false
            local dialog = UIUtil.QuickDialog(GetFrame(0), 'Keep these display settings? They go back in 15 seconds.',
                'Keep', function() answered = true end, 'Go back', function()
                    answered = true
                    undo()
                    view:Load()
                    view:Paint()
                end, nil, nil, true, { worldCover = true, enterButton = 1, escapeButton = 2 })
            ForkThread(function()
                WaitSeconds(15)
                if not answered then
                    answered = true
                    if dialog then
                        pcall(dialog.Destroy, dialog)
                    end
                    undo()
                    view:Load()
                    view:Paint()
                end
            end)
        end)
        local changed = self:Changed()
        local done, why = pcall(logic.SetCurrent, CopyTable(self.pending))
        if not done then
            WARN('LAUNCHER: options failed to apply: ' .. tostring(why))
        end
        LOG('LAUNCHER: options applied (' .. changed .. ' changed)')
        self:Load()
        self:Paint()
    end

    function view:Revert()
        for _, section in self.data do
            for _, item in section.items do
                if item.cancel and self.pending[item.key] ~= self.current[item.key] then
                    pcall(item.cancel)
                end
            end
        end
        self.pending = CopyTable(self.current)
        self:Paint()
    end

    --- The tab's options back to their defaults (waiting for Apply).
    function view:Defaults()
        local section = self.data[self.tab]
        for _, item in section and section.items or {} do
            if item.type ~= 'header' and item.default ~= nil then
                self:Set(item, item.default)
            end
        end
    end

    --- The rows: the tab's items, or every item whose title matches the search (with its tab's name).
    function view:Entries()
        local entries = {}
        local filter = string.lower(self.search.edit:GetText())
        if self.tab == 'profile' and filter == '' then
            local profiles = GetPreference('profile.profiles') or {}
            local current = GetPreference('profile.current')
            table.insert(entries, { kind = 'header', title = 'Profiles: each has its own options' })
            for index, profile in profiles do
                table.insert(entries, { kind = 'profile', index = index, title = tostring(profile.Name),
                    current = index == current })
            end
            table.insert(entries, { kind = 'manage', title = 'Create, rename or delete profiles' })
            return entries
        end
        if filter ~= '' then
            for _, key in self.sections do
                local section = self.data[key]
                local header = nil
                for _, item in section.items do
                    if item.type ~= 'header' and string.find(string.lower(Text(item.title)), filter, 1, true) then
                        if not header then
                            header = { kind = 'header', title = Text(section.title) }
                            table.insert(entries, header)
                        end
                        table.insert(entries, { kind = 'item', item = item })
                    end
                end
            end
            return entries
        end
        local section = self.data[self.tab]
        for _, item in section and section.items or {} do
            table.insert(entries, item.type == 'header' and { kind = 'header', title = Text(item.title) } or
                { kind = 'item', item = item })
        end
        return entries
    end

    --- Puts a row's controls, which all go by row.back, where its entry stands.
    local function Place(row, cell)
        local function Edge(column)
            return area.Left() + math.floor(area.Width() * column / cell.columns)
        end
        row.back.Left:Set(function() return Edge(cell.column - 1) end)
        row.back.Right:Set(function() return Edge(cell.column) - Scale(8) end)
        row.back.Top:Set(function() return area.Top() + Scale(cell.down) end)
    end

    local function Row(index)
        local row = view.rows[index]
        if row then
            return row
        end
        row = {}
        row.back = Theme.Rect(area, C.clear)
        row.back.Height:Set(Scale(size.line - 4))
        row.back.Width:Set(function() return row.back.Right() - row.back.Left() end)
        local top = row.back.Top
        local function Right()
            return row.back.Right() + Scale(8)
        end
        row.title = Theme.Cell(area, size.titleSize, C.text)
        row.title.Left:Set(function() return row.back.Left() + Scale(size.left) end)
        row.title.Right:Set(function() return Right() - Scale(size.controls) end)
        row.title.Top:Set(function() return top() + Scale(size.title) end)
        row.about = Theme.Cell(area, 11, C.subtle)
        row.about.Left:Set(row.title.Left)
        row.about.Right:Set(row.title.Right)
        row.about.Top:Set(function() return top() + Scale(size.about) end)
        row.heading = Theme.Text(area, '', 12, C.accent, true)
        row.heading.Left:Set(row.back.Left)
        row.heading.Top:Set(function() return top() + Scale(size.heading) end)
        -- A toggle: a dropdown of its states.
        -- Made with a label: a button made without one has no text to change later.
        row.choice = Theme.Button(area, 'Off', function()
            local item = row.entry and row.entry.item
            if not item then
                return
            end
            local items = {}
            for _, state in item.custom and item.custom.states or {} do
                table.insert(items, { Text(state.text), key = state.key,
                    color = state.key == view.pending[item.key] and C.accent or C.text })
            end
            Widgets.Dropdown(row.choice, items, function(picked)
                view:Set(item, picked.key)
            end, { width = 300, maxRows = 14 })
        end, 'secondary', { width = size.choice, icon = 'chevronDown', caps = false })
        row.choice.Right:Set(function() return Right() - Scale(size.right) end)
        row.choice.Top:Set(function() return top() + Scale(size.button) end)
        -- A slider: its track (a click sets the value), its fill and its value; the wheel over it steps.
        row.track = Theme.Rect(area, C.line)
        row.track.Right:Set(function() return Right() - Scale(size.trackRight) end)
        row.track.Width:Set(Scale(size.trackWidth))
        row.track.Left:Set(function() return row.track.Right() - row.track.Width() end)
        row.track.Top:Set(function() return top() + Scale(size.track) end)
        row.track.Height:Set(Scale(4))
        row.fill = Theme.Rect(area, C.accent)
        row.fill.Left:Set(row.track.Left)
        row.fill.Top:Set(row.track.Top)
        row.fill.Height:Set(row.track.Height)
        row.fill:DisableHitTest()
        -- The knob, centred on the track, and a glow behind it that shows while the mouse is over the slider.
        row.halo = Theme.Rect(area, C.clear)
        row.halo:DisableHitTest()
        row.knob = Theme.Rect(area, C.text)
        row.knob.Top:Set(function()
            return row.track.Top() + math.floor(row.track.Height() / 2) - math.floor(row.knob.Height() / 2)
        end)
        row.knob.Width:Set(Scale(6))
        row.knob.Height:Set(Scale(18))
        row.knob.Depth:Set(function() return row.halo.Depth() + 1 end)
        row.knob:DisableHitTest()
        row.halo.Left:Set(function() return row.knob.Left() - Scale(5) end)
        row.halo.Right:Set(function() return row.knob.Right() + Scale(5) end)
        row.halo.Top:Set(function() return row.knob.Top() - Scale(4) end)
        row.halo.Bottom:Set(function() return row.knob.Bottom() + Scale(4) end)
        Theme.SizeFromEdges(row.halo)
        -- Hover (1): the knob grows and glows and the track lightens; a drag (1.6) glows brighter. A short tween, at
        -- once with Reduce motion.
        row.hover = 0
        local function PaintHover(level)
            row.hover = level
            local grow = math.min(1, level)
            row.knob.Width:Set(Scale(6 + 4 * grow))
            row.knob.Height:Set(Scale(18 + 6 * grow))
            row.track:SetSolidColor(Theme.Mix(C.line, C.lineStrong, grow))
            row.halo:SetSolidColor(level > 0 and Theme.WithAlpha(C.accent, 0.2 * level) or C.clear)
        end
        row.SetHover = function(level, now)
            local from = row.hover or 0
            if from == level then
                return
            end
            if now then
                Anim.Run(row.knob, 0, function() end)
                PaintHover(level)
                return
            end
            Anim.Run(row.knob, 0.12, function(t)
                PaintHover(from + (level - from) * t)
            end)
        end
        row.value = Theme.Text(area, '', size.valueSize, C.gold)
        row.value.Right:Set(function() return Right() - Scale(size.right) end)
        row.value.Top:Set(function() return top() + Scale(size.value) end)
        local sliderArea = Theme.Rect(area, C.clear)
        sliderArea.Left:Set(function() return row.track.Left() - Scale(6) end)
        sliderArea.Right:Set(function() return row.track.Right() + Scale(6) end)
        sliderArea.Top:Set(function() return row.track.Top() - Scale(size.grip) end)
        sliderArea.Bottom:Set(function() return row.track.Bottom() + Scale(size.grip) end)
        Theme.SizeFromEdges(sliderArea)
        -- Above the row's hover area (row.back + 1, below), which takes every press it is over and passes it only to
        -- its own parents: under it the slider never got a click, a drag or the wheel.
        sliderArea.Depth:Set(function() return row.back.Depth() + 2 end)
        row.sliderArea = sliderArea
        local function SliderAt(x)
            local item = row.entry and row.entry.item
            local custom = item and item.custom
            if not custom then
                return
            end
            local share = math.max(0, math.min(1, (x - row.track.Left()) / math.max(1, row.track.Width())))
            local inc = SliderStep(item)
            local value = custom.min + share * (custom.max - custom.min)
            value = custom.min + math.floor((value - custom.min) / inc + 0.5) * inc
            view:Set(item, math.max(custom.min, math.min(custom.max, value)))
        end
        sliderArea.HandleEvent = function(self, event)
            local item = row.entry and row.entry.item
            if not item or item.type ~= 'slider' then
                return false
            end
            if event.Type == 'MouseEnter' then
                if not low then
                    ShowHelp(row) -- the row's hover area is under the slider
                end
                if not row.dragging then
                    row.SetHover(1)
                end
            elseif event.Type == 'MouseExit' then
                if not row.dragging then
                    row.SetHover(0)
                    row.wheelHeld = false
                end
            elseif event.Type == 'ButtonPress' and event.Modifiers.Left then
                -- The mouse stays with the slider until the button is let go, wherever it moves meanwhile.
                row.dragging = true
                row.wheelHeld = true
                row.SetHover(1.6)
                AddInputCapture(self)
                SliderAt(event.MouseX)
                return true
            elseif event.Type == 'MouseMotion' and row.dragging then
                SliderAt(event.MouseX)
                return true
            elseif event.Type == 'MouseMotion' then
                -- After a drag that ended outside, coming back sends no MouseEnter: a move over the slider is enough.
                row.SetHover(1)
            elseif event.Type == 'ButtonRelease' and row.dragging then
                row.dragging = false
                RemoveInputCapture(self)
                local inside = event.MouseX >= self.Left() and event.MouseX <= self.Right() and
                    event.MouseY >= self.Top() and event.MouseY <= self.Bottom()
                row.SetHover(inside and 1 or 0)
                row.wheelHeld = inside
                return true
            elseif event.Type == 'WheelRotation' and (row.dragging or row.wheelHeld) then
                -- Only a slider just clicked, until the mouse leaves it: else the wheel scrolls the list, which a
                -- slider under the mouse would stop and change by surprise (#521).
                local custom = item.custom
                local value = (view.pending[item.key] or custom.min) + (event.WheelRotation > 0 and 1 or -1) * SliderStep(item)
                view:Set(item, math.max(custom.min, math.min(custom.max, value)))
                return true
            end
            return false
        end
        -- A profile: Use; the manager: FAF's profile dialog.
        row.use = Theme.Button(area, 'Use', function()
            local entry = row.entry
            if entry and entry.kind == 'profile' then
                SetPreference('profile.current', entry.index)
                SavePreferences()
                LOG('LAUNCHER: profile ' .. entry.title .. ' in use')
                view:Load()
                view:Refresh()
            elseif entry and entry.kind == 'manage' then
                launcher:OpenScreen('Profiles', function(host, back)
                    import('/lua/ui/dialogs/profile.lua').CreateDialog(function()
                        ForkThread(function()
                            back()
                            view:Load()
                            view:Refresh()
                        end)
                    end)
                end)
            end
        end, 'secondary', { width = size.use })
        row.use.Right:Set(function() return Right() - Scale(size.right) end)
        row.use.Top:Set(function() return top() + Scale(size.button) end)
        -- The mouse over the row: its help. A finger leaves no mouse there: a tap shows the tip, another takes it away.
        Theme.HitArea(row.back, function(self, event)
            if event.Type == (taps and 'ButtonPress' or 'MouseEnter') then
                ShowHelp(not (taps and tip.saying and tip.row == row) and row or nil)
            elseif event.Type == 'MouseExit' and not taps then
                ShowHelp(nil)
            end
            return false
        end).Depth:Set(function() return row.back.Depth() + 1 end)
        view.rows[index] = row
        return row
    end

    function view:Paint()
        if not self.pending then
            return
        end
        local cells = OnScreen()
        local shown = table.getn(cells)
        for i = 1, shown do
            local row = Row(i)
            local entry = cells[i].entry
            Place(row, cells[i])
            if row.entry ~= entry then
                row.wheelHeld = false -- a click armed the wheel for the option shown then, not this one
            end
            row.entry = entry
            local kind = entry and entry.kind
            local item = entry and entry.item
            Theme.SetVisible(row.back, kind == 'item' or kind == 'profile' or kind == 'manage')
            Theme.SetVisible(row.title, kind == 'item' or kind == 'profile' or kind == 'manage')
            Theme.SetVisible(row.about, kind == 'item')
            Theme.SetVisible(row.heading, kind == 'header')
            local isToggle = kind == 'item' and item.type == 'toggle'
            local isSlider = kind == 'item' and item.type == 'slider'
            Theme.SetVisible(row.choice, isToggle)
            Theme.SetVisible(row.track, isSlider)
            Theme.SetVisible(row.fill, isSlider)
            Theme.SetVisible(row.knob, isSlider)
            Theme.SetVisible(row.halo, isSlider)
            if row.hover > 0 and not isSlider then
                row.dragging = false
                row.SetHover(0, true) -- the row shows another option now
            end
            Theme.SetVisible(row.value, isSlider)
            Theme.SetVisible(row.sliderArea, isSlider)
            Theme.SetVisible(row.use, kind == 'profile' or kind == 'manage')
            if kind == 'header' then
                Theme.SetText(row.heading, string.upper(entry.title))
            elseif kind == 'item' then
                local value = self.pending[item.key]
                local changed = value ~= self.current[item.key]
                Theme.SetText(row.title, Text(item.title))
                local help = Help(item)
                Theme.SetText(row.about, FitLine(row.about, help ~= '' and help or 'No description yet.'))
                Theme.SetColor(row.title, changed and C.accent or C.text)
                row.back:SetSolidColor(changed and Theme.WithAlpha(C.accent, 0.06) or C.clear)
                if isToggle then
                    row.choice:SetLabel(FitLine(row.choice.text, StateText(item, value), Scale(size.choice - 32)))
                elseif isSlider then
                    local custom = item.custom or { min = 0, max = 1 }
                    local share = (custom.max > custom.min) and ((value or custom.min) - custom.min) / (custom.max - custom.min) or 0
                    share = math.max(0, math.min(1, share))
                    row.fill.Width:Set(function() return math.floor(row.track.Width() * share) end)
                    row.knob.Left:Set(function()
                        return row.track.Left() + math.floor(row.track.Width() * share) - math.floor(row.knob.Width() / 2)
                    end)
                    Theme.SetText(row.value, SliderText(item, value))
                end
            elseif kind == 'profile' then
                Theme.SetText(row.title, entry.title .. (entry.current and '   (in use)' or ''))
                Theme.SetColor(row.title, entry.current and C.accent or C.text)
                row.back:SetSolidColor(C.clear)
                row.use:SetLabel('Use')
                row.use:SetEnabled(not entry.current)
            elseif kind == 'manage' then
                Theme.SetText(row.title, entry.title)
                Theme.SetColor(row.title, C.muted)
                row.back:SetSolidColor(C.clear)
                row.use:SetLabel('Manage profiles')
                row.use:SetEnabled(true)
            end
        end
        for i = shown + 1, table.getn(self.rows) do
            local row = self.rows[i]
            row.entry = nil
            for _, control in { row.back, row.title, row.about, row.heading, row.choice, row.track, row.fill, row.halo, row.knob, row.value,
                row.sliderArea, row.use } do
                Theme.SetVisible(control, false)
            end
        end
        local changed = self:Changed()
        Theme.SetText(self.changes, changed > 0 and (changed .. (changed == 1 and ' change' or ' changes') ..
            ' not applied') or '')
        self.apply:SetEnabled(changed > 0)
        self.revert:SetEnabled(changed > 0)
        self.defaults:SetEnabled(self.data[self.tab] ~= nil)
        self.mark:Update()
        if tip and tip.saying and not (tip.row.entry and tip.row.entry.item == tip.item) then
            tip:Quiet() -- its row shows another option now
        end
    end

    function view:Refresh()
        if not self.pending then
            self:Load()
        end
        FitTabs()
        self.tabs:Set(self.tab, {})
        self.search:Refresh()
        -- Key bindings: their own view in place of the options' rows and Apply, Revert and Defaults. Share to phone
        -- takes the search field's place too.
        local keys = self.tab == 'keys' and self.keysView
        local phone = self.tab == 'phone' and self.phoneView
        for _, control in { self.panel, self.help, self.apply, self.revert, self.defaults, self.changes } do
            Theme.SetVisible(control, not keys and not phone)
        end
        Theme.SetVisible(self.search, not phone)
        if self.keysView then
            Theme.SetVisible(self.keysView.root, keys and true or false)
        end
        if self.phoneView then
            Theme.SetVisible(self.phoneView.root, phone and true or false)
        end
        if keys then
            self.keysView:Refresh()
            return
        end
        if phone then
            self.phoneView:Refresh()
            return
        end
        self.entries = self:Entries()
        self.lines = Lines(self.entries)
        self.top = math.min(self.top, math.max(1, table.getn(self.lines) - self:Shown() + 1))
        self:Paint()
    end

    return view
end
