-- The launcher's Options page: FAF's options (/lua/options/options.lua, with the engine's own merged in by
-- scfa's hook), drawn in the launcher's look. A tab per section and a search over all of them; toggles as their two
-- or three states side by side, or a dropdown of more, sliders with their value. Changes wait for Apply, which goes
-- through FAF's options logic
-- (optionsLogic.SetCurrent), so an option that needs a restart or a check ("keep these settings?") asks as in FAF's own
-- screen. A Profile tab switches profiles (each profile has its own options) and takes one to another device as a file
-- (profilefile.lua).

local UIUtil = import('/lua/ui/uiutil.lua')
local LayoutHelpers = import('/lua/maui/layouthelpers.lua')
local Group = import('/lua/maui/group.lua').Group
local Theme = import('/scfa/modules/lua/ui/launcher/theme.lua')
local Look = import('/scfa/modules/lua/ui/launcher/look.lua')
local Lang = import('/scfa/modules/lua/ui/launcher/lang.lua')
local T, N = Lang.T, Lang.N
local Anim = import('/scfa/modules/lua/ui/launcher/anim.lua')
local Widgets = import('/scfa/modules/lua/ui/launcher/widgets.lua')
local ProfileFile = import('/scfa/modules/lua/ui/launcher/profilefile.lua')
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
function Help(item)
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
--- Why `item` can't be changed while `pending` holds the values being edited (an option's `locked`, such as Interface
--- text under the remastered look), and the value it shows meanwhile; nil when it can.
function Locked(item, pending)
    if not item or not item.locked then
        return nil
    end
    local ok, why, value = pcall(item.locked, pending or {})
    if ok and why then
        return why, value
    end
    return nil
end

function FitLine(control, text, width)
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

--- Whether a toggle's state `key` is `value`. Names compare without case: FAF lists the languages in capitals
--- (userInit.lua) while the language in use, and so the option's value, is the folder's name in lower case.
function SameState(key, value)
    if type(key) == 'string' and type(value) == 'string' then
        return string.lower(key) == string.lower(value)
    end
    return key == value
end

--- A toggle's state text for `value`.
local function StateText(item, value)
    for _, state in item.custom and item.custom.states or {} do
        if SameState(state.key, value) then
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
        { T('Menu and lobby size'), 'menu_scale', 'menu_text_scale' },
        { T('Network diagnostics'), 'scfa_menu_ice_debug', 'scfa_menu_ice_scale' },
        { T('Hosting'), 'scfa_lobby_rotate_invitations' },
        { T('Notifications'), 'scfa_menu_toasts', 'scfa_menu_desktop', 'scfa_menu_match_sound',
            'scfa_menu_room_alerts', 'scfa_menu_message_notices', 'scfa_menu_party_notices',
            'scfa_menu_friend_notices' },
        { T('Appearance and sound'), 'scfa_reduce_motion', 'scfa_menu_battle', 'scfa_menu_battle_sound' },
        { 'Discord', 'scfa_discord_status', 'scfa_discord_join' },
        { 'Steam', 'scfa_steam_status', 'scfa_steam_overlay' },
        { T('Updates'), 'scfa_auto_update' },
    }
    local byKey = {}
    for _, item in data.ui.items do
        if item.key then byKey[item.key] = item end
    end
    local menu = { title = T('Menu Settings'), items = {} }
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

-- The views Model made that still exist: this page and the in-game options window (game/optionsglass.lua). Each has its
-- root control as `root` and paints itself with `Repaint`.
local views = setmetatable({}, { __mode = 'k' })

--- The option values of `view` (its data, tab and Paint): load, change, apply, revert and defaults. The launcher's
--- options page and the game's compact options window share it; `view.Hush` is called before a change.
function Model(view)
    views[view] = true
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

    --- The changed options as `key=value`, in the keys' order: what the log says an apply changed.
    function view:ChangedNames()
        local names = {}
        for key, value in self.pending do
            if self.current[key] ~= value then
                table.insert(names, tostring(key) .. '=' .. (type(value) == 'table' and 'table' or tostring(value)))
            end
        end
        table.sort(names)
        return names
    end

    function view:Set(item, value)
        if self.Hush then
            self:Hush()
        end
        self.pending[item.key] = value
        if item.update then
            pcall(item.update, nil, value) -- a live preview (volumes)
        end
        self:Paint()
    end

    function view:Apply()
        local logic = Logic()
        logic.SetSummonRestartDialogCallback(function(proceed, cancel)
            if view.launcher and view.launcher.hosted then
                -- Browsing from a lobby: a restart would end the room without its own Leave, so the change goes back.
                UIUtil.QuickDialog(GetFrame(0), T('Leave the lobby before changing options that need a restart.'),
                    T('OK'),
                    cancel, nil, nil, nil, nil, true, { worldCover = true, enterButton = 1, escapeButton = 1 })
                return
            end
            -- Added in our engine implementation (issue #729): outside a match the game starts again by itself.
            local label, button = import('/scfa/modules/lua/ui/restart.lua').Button(proceed)
            UIUtil.QuickDialog(GetFrame(0), T('Some of these changes take effect only after the game starts again.'),
                T(label), button, T('Keep playing'), cancel, nil, nil, true,
                { worldCover = true, enterButton = 1, escapeButton = 2 })
        end)
        logic.SetSummonVerifyDialogCallback(function(undo)
            local answered = false
            local dialog = UIUtil.QuickDialog(GetFrame(0),
                T('Keep these display settings? They go back in 15 seconds.'),
                T('Keep'), function() answered = true end, T('Go back'), function()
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
        local names = self:ChangedNames()
        local done, why = pcall(logic.SetCurrent, CopyTable(self.pending))
        if not done then
            WARN('LAUNCHER: options failed to apply: ' .. tostring(why))
        end
        LOG('LAUNCHER: options applied (' .. changed .. ' changed' ..
            (changed > 0 and ': ' .. table.concat(names, ', ') or '') .. ')')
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
end

-- The page is built again (a profile switch, a new text size) while open; it comes back on the same tab.
local lastTab

--- `launcher.only`, a tab's key, makes the page show that tab alone (the game's Key bindings window: only 'keys').
function Build(launcher, page)
    -- view.launcher: the game's options window has none, and a restart there is never refused.
    local view = { tab = nil, rows = {}, top = 1, entries = {}, lines = {}, launcher = launcher }
    launcher.optionsView = view
    local low = Theme.Low()
    local size = low and kLow or kRoomy

    -- A toggle's states side by side in its dropdown's place (the cells of Row), when it has two or three and each name
    -- fits its cell; `shown` is marked, a locked toggle's cells are greyed. Returns whether they show.
    local function PaintSegments(row, item, shown, lockedWhy)
        local states = item.custom and item.custom.states or {}
        local count = table.getn(states)
        local gap = 4
        local width = count > 0 and math.floor((size.choice - gap * (count - 1)) / count) or 0
        local fits = count >= 2 and count <= 3
        for s = 1, count do
            local cell = row.segments[s]
            if not fits or not cell or cell.text:GetStringAdvance(Text(states[s].text)) > Scale(width - 12) then
                fits = false
            end
        end
        Theme.SetVisible(row.choice, not fits)
        for s, cell in row.segments do
            local state = fits and states[s]
            Theme.SetVisible(cell, state and true or false)
            if state then
                -- the closures keep copies: FA's Lua gives them the loop's own variables as nil once it is over
                local at, this = s, cell
                cell.key = state.key
                Theme.SetText(cell.text, Text(state.text))
                cell.Width:Set(Scale(width))
                cell.Height:Set(Scale(32))
                cell.Right:Set(function() return row.RightEdge() - Scale(size.right) - (count - at) * Scale(width + gap) end)
                cell.Left:Set(function() return this.Right() - this.Width() end)
                cell.Top:Set(function() return row.TopEdge() + Scale(size.button) + Scale(1) end)
                cell.selected = SameState(state.key, shown)
                cell.enabled = not lockedWhy
                cell:Paint(false)
            end
        end
        return fits
    end

    view.sections = {}
    local tabs = {}
    local ok, data = pcall(Logic().GetOptionsData)
    view.data = LauncherSections(ok and data or {})
    local ordered = import('/lua/options/options.lua').optionsOrder or {}
    for _, key in ordered do
        if view.data[key] and not launcher.only then
            table.insert(tabs, { key, Text(view.data[key].title) })
            table.insert(view.sections, key)
            if key == 'ui' and view.data.menu then
                table.insert(tabs, { 'menu', view.data.menu.title })
                table.insert(view.sections, 'menu')
            end
        end
    end
    table.insert(tabs, { 'keys', T('Key bindings') })
    local PhonePage = import('/scfa/modules/lua/ui/launcher/phonepage.lua')
    local sharing = not launcher.only and PhonePage.Available()
    if sharing then
        table.insert(tabs, { 'phone', T('Share to phone') })
    end
    if not launcher.only then
        table.insert(tabs, { 'profile', T('Profile') })
    end
    -- The tab last shown, while it still exists (Menu Settings is there only when its options are).
    local known = lastTab == 'keys' or lastTab == 'profile' or (lastTab == 'phone' and sharing) or
        (lastTab and view.data[lastTab] ~= nil)
    view.tab = launcher.only or known and lastTab or view.sections[1] or 'profile'
    view.tabs = Widgets.Tabs(page, tabs, function(key)
        lastTab = key
        view.tab = key
        view.top = 1
        view.paintedTop = nil
        view.search.edit:SetText('')
        view:Refresh()
    end)
    local top, title = Widgets.Heading(page, T('Options'), view.tabs)
    -- A host with its own title over the page (the in-game dialog with Remastered UI look) drops the page's heading.
    if launcher.ownTitle and title then
        title:Destroy()
        title = nil
        view.tabs.Left:Set(page.Left)
    end
    -- One tab alone needs no strip: the host's title names it.
    if launcher.only then
        view.tabs.Height:Set(1)
        Theme.SetVisible(view.tabs, false)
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

    view.search = Theme.TextField(page, low and 200 or 320, launcher.only and T('Search') or T('Search all options'),
        'search', 60)
    LayoutHelpers.AtLeftIn(view.search, page, 0)
    view.search.Top:Set(top)
    view.search:OnChange(function()
        view.top = 1
        view.paintedTop = nil
        view:Refresh()
    end)

    -- Apply, Revert and Defaults at the top right; what changed beside them.
    view.apply = Theme.Button(page, T('Apply'), function() view:Apply() end, 'primary', { width = 140, icon = 'check' })
    view.apply.Right:Set(page.Right)
    view.apply.Top:Set(view.search.Top)
    view.revert = Theme.Button(page, T('Revert'), function() view:Revert() end, 'secondary',
        { width = low and 90 or 120 })
    view.revert.Right:Set(function() return view.apply.Left() - Scale(10) end)
    view.revert.Top:Set(view.search.Top)
    view.defaults = Theme.Button(page, T('Defaults'), function() view:Defaults() end, 'ghost',
        { width = low and 90 or 120 })
    view.defaults.Right:Set(function() return view.revert.Left() - Scale(10) end)
    view.defaults.Top:Set(view.search.Top)
    view.changes = Theme.Text(page, '', 12, C.accent)
    view.changes.Right:Set(function() return view.defaults.Left() - Scale(16) end)
    LayoutHelpers.AtVerticalCenterIn(view.changes, view.apply)

    -- The rows, and the help of the one under the mouse below them, or beside its row when it is longer than the room
    -- there; in a low window the rows take that room too, and every help shows beside its row.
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
    area:SetClip(true)
    local offsetAnchor = Widgets.ScrollContent(area)
    view.scrollPos = 0
    view.paintedTop = 1
    view.paintedFirstLine = nil
    view.paintedLastLine = nil
    local function TotalUnits()
        return view.totalUnits or 0
    end
    local function ViewUnits()
        return LayoutHelpers.InvScaleNumber(math.max(0, area.Bottom() - area.Top()))
    end
    local function MaxUnits()
        return math.max(0, TotalUnits() - ViewUnits())
    end
    -- A first line past the last one (a caller counting entries, which can share a line) scrolls to the end.
    local function LineUnits(lineIndex)
        local line = view.lines and view.lines[math.min(lineIndex, table.getn(view.lines))]
        return line and line.y or 0
    end
    local function ScrollPixels(pos)
        return math.floor((pos or 0) * (Scale(1000) / 1000) + 0.5)
    end
    view.scroller = Anim.SmoothScroll(view, function(pos)
        view.scrollPos = pos
        offsetAnchor:SetShift(ScrollPixels(pos))
        local firstLine, lastLine = Widgets.VisibleLines(view.lines or {}, pos, ViewUnits())
        if firstLine == view.paintedFirstLine and lastLine == view.paintedLastLine then
            if firstLine > 0 then
                view.top = firstLine
                view.paintedTop = firstLine
            end
            if view.mark then
                view.mark:Update()
            end
            return
        end
        view:Paint(true)
    end, { epsilon = 0.35 })
    offsetAnchor:StopOnDestroy(view.scroller)
    function view:ScrollToFloat(first)
        local maxUnits = MaxUnits()
        self.scroller:SetMax(maxUnits, true)
        self.scroller:Jump(math.max(0, math.min(maxUnits, (first or 1) - 1)))
    end
    function view:ScrollWheel(event)
        local notches = Theme.WheelNotches(event)
        if notches == 0 then
            return
        end
        self.scroller:SetMax(MaxUnits(), true)
        self.scroller:ScrollBy(notches * 96)
    end
    view.mark = Widgets.ScrollMark(area, view)
    Theme.WheelArea(area, function(_, _, event)
        view:ScrollWheel(event)
    end)
    view.help = Theme.Paragraph(page, 13, C.muted)
    view.help.Left:Set(page.Left)
    view.help.Right:Set(page.Right)
    view.help.Top:Set(function() return panel.Bottom() + Scale(12) end)
    view.help.maxLines = 3 -- what fits between the panel and the page's end
    local taps = low and Theme.Touch()
    local tip = Theme.Tip(page, low and 380 or 520, taps)
    --- The whole help of the option in `row`; nil: none any more (under the rows the last one stays to be read).
    local function ShowHelp(row)
        local item = row and row.entry and row.entry.item
        local beside = item and Help(item) ~= ''
        if item and not low then
            view.help:SetText(Help(item), C.muted)
            beside = view.help.cut
        end
        if beside then
            tip.row, tip.item = row, item
            tip:Say(Text(item.title) .. ': ' .. Help(item), C.text, row.back) -- the row may have cut the title
        else
            tip:Quiet()
        end
    end

    view.Hush = function() ShowHelp(nil) end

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

    -- In a game with Remastered UI look on (Options > Interface), a wide options window shows two columns, as the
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

    --- The entries on screen from the first line on, each with its place: its column of `columns`, and its absolute
    --- unit offset `y` from the list top.
    local function OnScreen()
        local cells = {}
        local firstLine, lastLine = Widgets.VisibleLines(view.lines, view.scrollPos or 0, ViewUnits())
        for i = firstLine, lastLine do
            local line = view.lines[i]
            for column, entry in ipairs(line) do
                table.insert(cells, { entry = entry, column = column, columns = line.columns, y = line.y })
            end
        end
        return cells, firstLine, lastLine
    end

    function view:Scrolled()
        local totalUnits = TotalUnits()
        local viewUnits = ViewUnits()
        if totalUnits <= viewUnits then
            return 1, totalUnits, totalUnits
        end
        return (self.scrollPos or 0) + 1, viewUnits, totalUnits
    end

    Model(view)

    --- The rows: the tab's items, or every item whose title matches the search (with its tab's name).
    function view:Entries()
        local entries = {}
        local filter = string.lower(self.search.edit:GetText())
        if self.tab == 'profile' and filter == '' then
            local profiles = GetPreference('profile.profiles') or {}
            local current = GetPreference('profile.current')
            table.insert(entries, { kind = 'header', title = T('Profiles: each has its own options') })
            for index, profile in profiles do
                table.insert(entries, { kind = 'profile', index = index, title = tostring(profile.Name),
                    current = index == current })
            end
            table.insert(entries, { kind = 'manage', title = T('Create, rename or delete profiles') })
            -- The launcher's alone: a game's options window has no vault to get mods from, and a game's profile stays.
            if launcher.FetchMod and ProfileFile.Available() then
                table.insert(entries, { kind = 'header', title = T('Profile file: for another device or a new install') })
                table.insert(entries, { kind = 'export', title = T('Export this profile'), button = T('Export'),
                    about = T('Its options, keys and the list of its UI mods that are on, as one file. ' ..
                        'Nothing of the FAF sign-in.') })
                table.insert(entries, { kind = 'import', title = T('Import a profile'), button = T('Import'),
                    about = T("It becomes a new profile. UI mods that aren't here download from FAF's vault.") })
            end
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
        row.back.Top:Set(function() return offsetAnchor.Top() + Scale(cell.y) end)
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
        row.choice = Theme.Button(area, T('Off'), function()
            local item = row.entry and row.entry.item
            if not item or Locked(item, view.pending) then
                return
            end
            local items = {}
            for _, state in item.custom and item.custom.states or {} do
                table.insert(items, { Text(state.text), key = state.key,
                    color = SameState(state.key, view.pending[item.key]) and C.accent or C.text })
            end
            Widgets.Dropdown(row.choice, items, function(picked)
                view:Set(item, picked.key)
            end, { width = 300, maxRows = 14 })
        end, 'secondary', { width = size.choice, icon = 'chevronDown', caps = false })
        row.choice.Right:Set(function() return Right() - Scale(size.right) end)
        row.choice.Top:Set(function() return top() + Scale(size.button) end)
        -- A toggle of two or three states whose names fit: the states side by side in the dropdown's place, the one
        -- in use marked (Paint places and names them).
        row.segments = {}
        for s = 1, 3 do
            row.segments[s] = Theme.Choice(area, '', 10, function(cell)
                local item = row.entry and row.entry.item
                if item and cell.key ~= nil and not Locked(item, view.pending) then
                    view:Set(item, cell.key)
                end
            end)
            Theme.SetVisible(row.segments[s], false)
        end
        row.RightEdge = Right
        row.TopEdge = top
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
        local prevSliderDestroy = sliderArea.OnDestroy
        sliderArea.OnDestroy = function(self)
            if row.dragging then
                row.dragging = false
                RemoveInputCapture(self)
            end
            if prevSliderDestroy then
                prevSliderDestroy(self)
            end
        end
        -- A profile: Use; the manager: FAF's profile dialog; a profile's file: its export and import.
        row.use = Theme.Button(area, T('Use'), function()
            local entry = row.entry
            if entry and entry.kind == 'profile' then
                SetPreference('profile.current', entry.index)
                SavePreferences()
                LOG('LAUNCHER: profile ' .. entry.title .. ' in use')
                view:Load()
                view:Refresh()
                Look.FollowProfile()
            elseif entry and entry.kind == 'manage' then
                launcher:OpenScreen('Profiles', function(host, back)
                    import('/lua/ui/dialogs/profile.lua').CreateDialog(function()
                        ForkThread(function()
                            back()
                            view:Load()
                            view:Refresh()
                            Look.FollowProfile()
                        end)
                    end)
                end)
            elseif entry and (entry.kind == 'export' or entry.kind == 'import') then
                -- How far it is stands in the entry's line of help. The page may be gone when it ends.
                local function Say(text, bad)
                    view.fileSaid = { kind = entry.kind, text = text, bad = bad }
                    if launcher.optionsView == view then
                        view:Paint()
                    end
                end
                if entry.kind == 'export' then
                    ProfileFile.Export(Say)
                else
                    ProfileFile.Import(launcher, Say, function()
                        if launcher.optionsView == view then
                            view:Load()
                            view:Refresh()
                        end
                    end)
                end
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

    function view:Paint(fromScroller)
        if not self.pending then
            return
        end
        self.scroller:SetMax(MaxUnits(), true)
        if not fromScroller and self.top ~= self.paintedTop then
            self.scroller:Sync(LineUnits(self.top))
        end
        self.scrollPos = self.scroller:Current()
        offsetAnchor:SetShift(ScrollPixels(self.scrollPos))
        local cells, firstLine, lastLine = OnScreen()
        self.top = firstLine > 0 and firstLine or 1
        self.paintedTop = self.top
        self.paintedFirstLine = firstLine
        self.paintedLastLine = lastLine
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
            local isFile = kind == 'export' or kind == 'import'
            Theme.SetVisible(row.back, kind == 'item' or kind == 'profile' or kind == 'manage' or isFile)
            Theme.SetVisible(row.title, kind == 'item' or kind == 'profile' or kind == 'manage' or isFile)
            Theme.SetVisible(row.about, kind == 'item' or isFile)
            Theme.SetVisible(row.heading, kind == 'header')
            local isToggle = kind == 'item' and item.type == 'toggle'
            local isSlider = kind == 'item' and item.type == 'slider'
            Theme.SetVisible(row.choice, isToggle)
            if not isToggle then
                for _, cell in row.segments do
                    Theme.SetVisible(cell, false)
                end
            end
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
            Theme.SetVisible(row.use, kind == 'profile' or kind == 'manage' or isFile)
            if kind == 'header' then
                Theme.SetText(row.heading, Theme.Upper(entry.title))
            elseif kind == 'item' then
                local value = self.pending[item.key]
                local changed = value ~= self.current[item.key]
                -- Another option decides this one for now: it shows the value that applies, dimmed, and why.
                local lockedWhy, lockedValue = Locked(item, self.pending)
                Theme.SetText(row.title, Text(item.title))
                local help = lockedWhy and T(lockedWhy) or Help(item)
                Theme.SetText(row.about, FitLine(row.about, help ~= '' and help or T('No description yet.')))
                Theme.SetColor(row.about, C.subtle)
                Theme.SetColor(row.title, lockedWhy and C.muted or (changed and C.accent or C.text))
                row.back:SetSolidColor((changed and not lockedWhy) and Theme.WithAlpha(C.accent, 0.06) or C.clear)
                if isToggle then
                    local shown = lockedWhy and lockedValue or value
                    row.choice:SetLabel(FitLine(row.choice.text, StateText(item, shown), Scale(size.choice - 32)))
                    row.choice:SetEnabled(not lockedWhy)
                    PaintSegments(row, item, shown, lockedWhy)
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
                Theme.SetText(row.title, entry.current and T('%s   (in use)', entry.title) or entry.title)
                Theme.SetColor(row.title, entry.current and C.accent or C.text)
                row.back:SetSolidColor(C.clear)
                row.use:SetLabel(T('Use'))
                row.use:SetEnabled(not launcher.hosted and not entry.current)
            elseif kind == 'manage' then
                Theme.SetText(row.title, entry.title)
                Theme.SetColor(row.title, C.muted)
                row.back:SetSolidColor(C.clear)
                row.use:SetLabel(T('Manage profiles'))
                row.use:SetEnabled(not launcher.hosted)
            elseif isFile then
                local said = self.fileSaid and self.fileSaid.kind == kind and self.fileSaid
                Theme.SetText(row.title, entry.title)
                Theme.SetColor(row.title, C.text)
                Theme.SetText(row.about, FitLine(row.about, said and said.text or entry.about))
                Theme.SetColor(row.about, said and (said.bad and C.bad or C.accent) or C.subtle)
                row.back:SetSolidColor(C.clear)
                row.use:SetLabel(entry.button)
                row.use:SetEnabled(not launcher.hosted)
            end
        end
        for i = shown + 1, table.getn(self.rows) do
            local row = self.rows[i]
            row.entry = nil
            for _, control in { row.back, row.title, row.about, row.heading, row.choice, row.track, row.fill, row.halo, row.knob, row.value,
                row.sliderArea, row.use, row.segments[1], row.segments[2], row.segments[3] } do
                Theme.SetVisible(control, false)
            end
        end
        local changed = self:Changed()
        Theme.SetText(self.changes, changed > 0 and N(changed, '%d change not applied', '%d changes not applied')
            or '')
        self.apply:SetEnabled(changed > 0)
        self.revert:SetEnabled(changed > 0)
        self.defaults:SetEnabled(self.data[self.tab] ~= nil)
        self.mark:Update()
        if tip.saying and not (tip.row.entry and tip.row.entry.item == tip.item) then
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
        self.totalUnits = Widgets.StackLines(self.lines)
        self.paintedFirstLine = nil
        self.paintedLastLine = nil
        self:Paint()
    end

    view.root = page
    function view:Repaint()
        if self.pending and self.tab ~= 'keys' and self.tab ~= 'phone' then
            self:Paint()
        end
    end
    return view
end

--- The window has another size: what an option says of it (Render resolution's Default) is read again.
function OnWindowResized()
    local isDestroyed = rawget(_G, 'IsDestroyed')
    local shown = {}
    local alive = false
    for view in views do
        if view.root and not (isDestroyed and isDestroyed(view.root)) then
            alive = true
            if not view.root:IsHidden() then
                table.insert(shown, view)
            end
        end
    end
    if alive then
        pcall(Logic().GetOptionsData) -- a hidden view shows the new text once it is up again
    end
    for _, view in shown do
        view:Repaint()
    end
end
