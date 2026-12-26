-- Remastered UI look (Options > Interface): the game's options as the design's compact window (metal.js options()):
-- the notched glass window with its title, four flat tabs on a rail with the carriage under the open one, the rows
-- (a section heading, a two-state switch, a box that steps through choices, a slider), a scroll bar, the hint line
-- and Reset / Ok / Cancel / Apply. It moves by its title band, resizes by its edges and shows two columns from 1400
-- design pixels. Every piece is drawn by the engine from SVG (vector.lua) at its pixel size; the texts are the game's.
-- The values go through the launcher's options model (optionspage.lua Model), so they behave as on its page.

local Bitmap = import('/lua/maui/bitmap.lua').Bitmap
local Edit = import('/lua/maui/edit.lua').Edit
local Group = import('/lua/maui/group.lua').Group
local LayoutHelpers = import('/lua/maui/layouthelpers.lua')
local UIUtil = import('/lua/ui/uiutil.lua')
local Widgets = import('/scfa/modules/lua/ui/launcher/widgets.lua')
local Frame = import('/scfa/modules/lua/ui/remaster/frame.lua')
local Vector = import('/scfa/modules/lua/ui/remaster/vector.lua')
local OptionsPage = import('/scfa/modules/lua/ui/launcher/optionspage.lua')
local Glass = import('/scfa/modules/lua/ui/remaster/glass.lua')

local P = Vector.Parts
local N = P.N

local kUnits = 0.8 -- the design's pixels are screen pixels at UI scale 1.25
local kSize = { 1040, 719 } -- design pixels
local kMin = { 900, 480 }
local kSearchW = 270 -- the search box at the tab rail's right end
local kPlace = 'scfa_options_glass'
local kTabs = { 'gameplay', 'ui', 'video', 'sound' }
local kTabIcons = {
    '<path d="M12 3v5M12 16v5M3 12h5M16 12h5"/><circle cx="12" cy="12" r="5.5"/>',
    '<path d="M3 5h18v14H3zM3 9.5h18M9 9.5V19"/>',
    '<path d="M3 4h18v12H3zM9 20h6M12 16v4"/>',
    '<path d="M4 9.5v5h3.5L13 19V5L7.5 9.5zM16.5 9a4 4 0 0 1 0 6M19 6.5a8 8 0 0 1 0 11"/>',
}
local kHint = 'Point at an option to see what it does.'

local Px, Argb = Glass.Px, Glass.Argb

--- Where the window opens, in units: the place saved last time kept on the screen, or the design's size in the
--- middle.
function Place()
    local width, height = Widgets.FrameUnits()
    local saved = GetPreference(kPlace)
    local w, h, left, top
    if type(saved) == 'table' and type(saved.width) == 'number' and type(saved.height) == 'number' and
        type(saved.left) == 'number' and type(saved.top) == 'number' then
        w, h, left, top = saved.width, saved.height, saved.left, saved.top
    else
        w, h = kSize[1] * kUnits, kSize[2] * kUnits
    end
    w = math.max(math.min(kMin[1] * kUnits, width), math.min(w, width))
    h = math.max(math.min(kMin[2] * kUnits, height), math.min(h, height))
    left = math.max(0, math.min(left or math.floor((width - w) / 2), width - w))
    top = math.max(0, math.min(top or math.floor((height - h) / 2), height - h))
    return w, h, left, top
end

--- Whether the window at its smallest fits the screen.
function Fits()
    local width, height = Widgets.FrameUnits()
    return width >= kMin[1] * kUnits and height >= kMin[2] * kUnits
end

function MinUnits()
    return kMin[1] * kUnits, kMin[2] * kUnits
end

function Save(left, top, width, height)
    SetPreference(kPlace, { left = left, top = top, width = width, height = height })
    SavePreferences()
end

-- The rows of section `section`: headings and the options this window can show.
local function Rows(section)
    local rows = {}
    for _, item in section and section.items or {} do
        local custom = item.custom or {}
        if item.type == 'header' then
            table.insert(rows, { k = 'h', item = item })
        elseif item.type == 'toggle' and custom.states and table.getn(custom.states) > 0 then
            table.insert(rows, { k = 'st', item = item })
        elseif item.type == 'slider' and custom.min and custom.max then
            table.insert(rows, { k = 'sl', item = item })
        end
    end
    return rows
end

-- The rows of every tab whose option title or help holds `query` (lower case), under a heading for each tab.
local function SearchRows(data, tabs, query)
    local rows = {}
    for _, key in tabs do
        local section = data[key]
        local found = {}
        for _, r in Rows(section) do
            if r.k ~= 'h' then
                local title = string.lower(LOC(r.item.title or ''))
                local help = string.lower(OptionsPage.Help(r.item) or '')
                if string.find(title, query, 1, true) or string.find(help, query, 1, true) then
                    table.insert(found, r)
                end
            end
        end
        if table.getn(found) > 0 then
            table.insert(rows, { k = 'h', item = { title = section.title or key } })
            for _, r in found do
                table.insert(rows, r)
            end
        end
    end
    return rows
end

local function SliderStep(item)
    local custom = item.custom or {}
    local inc = tonumber(custom.inc) or 1
    if inc <= 0 then
        inc = ((custom.max or 1) - (custom.min or 0)) >= 10 and 1 or 0.01
    end
    return inc
end

local function SliderText(item, value)
    if SliderStep(item) < 1 then
        return string.format('%.2f', value or 0)
    end
    return tostring(math.floor((value or 0) + 0.5))
end

local function OnLike(key)
    return key == true or key == 1 or (type(key) == 'string' and (string.lower(key) == 'on' or string.lower(key) == 'true'))
end

local function OffLike(key)
    return key == false or key == 0 or (type(key) == 'string' and (string.lower(key) == 'off' or string.lower(key) == 'false'))
end

local function StateIndex(item, value)
    for i, state in item.custom.states do
        if OptionsPage.SameState(state.key, value) then
            return i
        end
    end
    return 1
end

--- The options by tab. The launcher's options page keeps those of its menus on a tab of their own; here they close the
--- Interface tab, where the game's own dialog has them too.
function Sections(data)
    local sections = OptionsPage.LauncherSections(data)
    if not sections.menu or not sections.ui then
        return sections
    end
    local ui = {}
    for key, value in sections.ui do
        ui[key] = value
    end
    ui.items = {}
    for _, from in { sections.ui.items, sections.menu.items } do
        for _, item in from do
            table.insert(ui.items, item)
        end
    end
    local out = {}
    for key, value in sections do
        out[key] = value
    end
    out.ui, out.menu = ui, nil
    return out
end

--- Opens the window on `panel` (Widgets.Modal's, bare): `dialog` gets Close's helpers, `spot` keeps where it rests.
function Build(panel, dialog, onPlace)
    local skin = Frame.Faction(UIUtil.GetCurrentSkinName and UIUtil.GetCurrentSkinName() or 'uef')
    local T = Vector.Palette(skin)
    local ok, data = pcall(import('/lua/options/optionsLogic.lua').GetOptionsData)
    data = Sections(ok and data or {})
    local tabs = {}
    for _, key in kTabs do
        if data[key] then
            table.insert(tabs, key)
        end
    end
    local view = { data = data, tab = tabs[1], scroll = 0, search = '' }
    OptionsPage.Model(view)
    dialog.view = view
    local W, H = kSize[1], kSize[2] -- the window in design pixels, from its size on the screen
    local hover = { tab = nil, row = nil, button = nil }
    local layer = {} -- what Layout made, destroyed when it lays out again
    local rowsLayer = {}
    local scroll = nil -- Glass.ScrollArea handle for the options list
    local lastGeom = nil
    local points = {} -- where the rows' parts are, in window design pixels (unscrolled), by option key
    local hintText

    local frame = Frame.Attach(panel, 'holo', skin, 0)
    local Layout, PaintRows, OnWheel -- made below; the areas call them

    local canvas = Glass.Canvas(panel, skin, { wheel = function(event) return OnWheel and OnWheel(event) end })
    local Depth, Pin, Picture, Solid = canvas.Depth, canvas.Pin, canvas.Picture, canvas.Solid
    local Text, Area, Clear = canvas.Text, canvas.Area, canvas.Clear

    -- The hint line: the option's help, cut to the line's width (the whole text is FAF's tooltip).
    local hintWidth = 0
    local function Hint(text)
        if hintText then
            hintText:SetText(OptionsPage.FitLine(hintText, text ~= '' and text or kHint, hintWidth))
        end
    end


    -- The list's geometry for the window's size (metal.js options()).
    local function Geometry()
        local g = {}
        g.L, g.R = 22, W - 22
        g.top, g.bot = 129, H - 102
        g.lh = g.bot - g.top - 46
        g.per = math.max(3, math.floor((g.lh - 8) / 39))
        g.RH = math.min(46, (g.lh - 8) / g.per)
        g.cols = W >= 1400 and 2 or 1
        g.gap = 34
        g.cw = (W - 92 - g.gap * (g.cols - 1)) / g.cols
        return g
    end

    -- The rows on show: the open tab's, or every tab's matches while the search box holds text.
    local function CurrentRows()
        if view.search ~= '' then
            return SearchRows(view.data, tabs, view.search)
        end
        return Rows(view.data[view.tab])
    end

    -- Assigns every row to a column and vertical index (0-based), plus the total scrollable content height.
    local function ColumnSplit(rows, g)
        local n = table.getn(rows)
        local out = {}
        if g.cols <= 1 or n <= 1 then
            for i = 1, n do
                table.insert(out, { i, 0, i - 1 })
            end
            return out, 8 + n * g.RH + 8
        end
        local half = math.ceil(n / 2)
        local best = nil
        for i = 2, n - 1 do
            if rows[i].k == 'h' then
                local splitAt = i - 1
                if not best or math.abs(2 * splitAt - n) < math.abs(2 * best - n) then
                    best = splitAt
                end
            end
        end
        if best and math.abs(2 * best - n) <= math.max(4, math.floor(n * 0.35)) then
            half = best
        elseif half > 1 and rows[half].k == 'h' then
            half = half - 1
        end
        for i = 1, half do
            table.insert(out, { i, 0, i - 1 })
        end
        for i = half + 1, n do
            table.insert(out, { i, 1, i - half - 1 })
        end
        local maxRows = math.max(half, n - half)
        return out, 8 + maxRows * g.RH + 8
    end

    local function Set(item, value)
        view:Set(item, value)
    end

    -- A click on an option another one decides: why, on a line under its row (above it at the list's foot), for a few
    -- seconds or until the rows are made again.
    local warning = {}
    local warned = 0
    local function Warn(text, x0, yy, g)
        Clear(warning)
        warned = warned + 1
        local mine = warned
        local h = 28
        local visY = yy - (scroll and scroll:ScrollPos() or 0)
        local y = visY + g.RH
        if y + h > g.top + g.lh - 4 then
            y = visY - h
        end
        y = math.max(g.top + 4, math.min(g.top + g.lh - h - 4, y))
        Solid(warning, x0 - 16, y, g.cw + 24, h, 30, 'f00e0a04')
        Solid(warning, x0 - 16, y, 3, h, 31, 'ffe0b74a')
        local t = Text(warning, x0, y + 18.5, text, 14, 'ffe0b74a', false, nil, 31)
        t:SetText(OptionsPage.FitLine(t, text, math.floor((g.cw - 8) * Px())))
        ForkThread(function()
            WaitSeconds(4)
            if warned == mine then
                Clear(warning)
            end
        end)
    end

    -- One option's row in column `col` at vertical index `rowIndex` (0-based), inside `rcanvas`.
    local function Row(rcanvas, list, rows, index, col, rowIndex, g)
        local rowPanel = rcanvas.panel
        local ox0 = rcanvas.origin[1]
        local rPicture, rSolid, rText, rArea = rcanvas.Picture, rcanvas.Solid, rcanvas.Text, rcanvas.Area
        local r = rows[index]
        local item = r.item
        local x0 = g.L + 24 + col * (g.cw + g.gap)
        local x1 = x0 + g.cw
        local yy = g.top + 8 + rowIndex * g.RH
        local mid = yy + g.RH / 2
        local title = LOC(item.title or '')
        if r.k == 'h' then
            local t = rText(list, x0, mid + 8, title, 14, Argb(T.glow), true)
            local px = Px()
            local hair = rSolid(list, x0, mid + 3, 1, 1, 6, Argb(T.dim, 0.55))
            hair.Left:Set(function() return t.Right() + math.floor(14 * px) end)
            hair.Width:Set(function() return math.max(1, rowPanel.Left() + math.floor((x1 - ox0) * px) - hair.Left()) end)
            return
        end
        local cwid = math.max(180, math.min(420, g.cw * 0.345, g.cw - 445))
        local first = rowIndex == 0 or (rows[index - 1] and rows[index - 1].k == 'h')
        local hov = rSolid(list, x0 - 16, yy + 1, g.cw + 24, g.RH - 2, 3, Argb(T.glow, 0.1))
        local hov2 = rSolid(list, x0 - 16, yy + 1, 3, g.RH - 2, 4, Argb(T.core))
        local function Lit(on)
            if on then hov:Show() hov2:Show() else hov:Hide() hov2:Hide() end
        end
        Lit(false)
        if not first then
            rSolid(list, x0, yy, g.cw, 1, 5, Argb(T.dim, 0.22))
        end
        -- Another option decides this one for now: it shows the value that applies, dimmed, and why, and takes no change.
        local lockedWhy, lockedValue = OptionsPage.Locked(item, view.pending)
        local pt = { row = { x0 + 40, mid - 6 }, cells = {}, bars = {}, arrows = {} }
        points[item.key] = pt
        rText(list, x0, mid + 5.5, title, 17, lockedWhy and Argb(T.soft) or 'ffe6f0f2')
        local help = lockedWhy and LOC(lockedWhy) or OptionsPage.Help(item) or ''
        -- a press on a locked row or its control says why nothing changes
        local function Refuse()
            if lockedWhy then
                Warn(LOC(lockedWhy), x0, yy, g)
            end
        end
        -- The whole row shows the hint; the control's own areas lie over it.
        rArea(list, x0 - 16, yy + 1, g.cw + 24, g.RH - 2, 14, function(event)
            if event.Type == 'ButtonPress' and lockedWhy then
                Refuse()
                return true
            end
            if event.Type == 'MouseEnter' then
                hover.row = item.key
                Lit(true)
                Hint(help)
            elseif event.Type == 'MouseExit' then
                if hover.row == item.key then
                    hover.row = nil
                end
                Lit(false)
                Hint('')
            end
            return false
        end)
        -- the row's controls light it too, and leaving one leaves the row unlit (the row's own area lights it again
        -- when the mouse goes back onto it)
        local function Over(event)
            if event.Type == 'MouseEnter' then
                hover.row = item.key
                Lit(true)
                Hint(help)
            elseif event.Type == 'MouseExit' then
                if hover.row == item.key then
                    hover.row = nil
                end
                Lit(false)
                Hint('')
            end
        end
        local value = view.pending[item.key]
        if lockedWhy then
            value = lockedValue
        end
        if r.k == 'st' then
            local states = item.custom.states
            local count = table.getn(states)
            local v = StateIndex(item, value)
            if r.pill then
                -- The switch shows off on the left and on, lit, on the right, whatever order the option lists them in.
                local order = { 1, 2 }
                if OnLike(states[1].key) and OffLike(states[2].key) then
                    order = { 2, 1 }
                end
                v = order[1] == v and 1 or 2
                local w, h, x = 60, 26, x1 - 120
                rPicture(list, x - 8, mid - h / 2 - 8, 2 * w + 16, h + 16, 8, 'pill' .. v, function()
                    local s = ''
                    for j = 0, 1 do
                        local on = v == j + 1
                        local d = P.Box(x + j * w, mid - h / 2, w, h, j > 0 and { 0, 6, 6, 0 } or { 6, 0, 0, 6 })
                        if on and j > 0 then
                            s = s .. '<path d="' .. d .. '" fill="#' .. T.glow .. '" opacity=".5" filter="blur(3.4)"/>'
                        end
                        local fill = on and (j > 0 and T.glow or T.dim) or '04080a'
                        s = s .. '<path d="' .. d .. '" fill="#' .. fill .. '" fill-opacity="' ..
                            (on and (j > 0 and '.92' or '.5') or '.6') .. '" stroke="#' .. ((on and j > 0) and T.core or T.dim) ..
                            '" stroke-opacity="' .. (on and '1' or '.6') .. '"/>'
                    end
                    return s
                end)
                for j = 0, 1 do
                    local on = v == j + 1
                    local color = on and (j > 0 and 'ff04090b' or 'ffffffff') or Argb(T.soft)
                    local state = states[order[j + 1]]
                    rText(list, x + j * w + w / 2, mid + 5, LOC(state.text), 14.5, color, true, 'middle')
                    table.insert(pt.cells, { x + j * w + w / 2, mid })
                    rArea(list, x + j * w, mid - h / 2, w, h, 16, function(event)
                        Over(event)
                        if event.Type == 'ButtonPress' and lockedWhy then
                            Refuse()
                        elseif event.Type == 'ButtonPress' and not on then
                            Set(item, state.key)
                            return true
                        end
                        return event.Type == 'ButtonPress'
                    end)
                end
            else
                local w = cwid + 61
                local x = x1 - w
                local c2 = x + w / 2
                local gp = math.min(34, (w - 100) / count)
                rPicture(list, x - 2, mid - 16, w + 4, 32, 8, 'step' .. count .. '|' .. v .. (lockedWhy and '|locked' or ''), function()
                    local s = '<path d="' .. P.Box(x, mid - 14, w, 28, 6) .. '" fill="#04080a" fill-opacity=".6" stroke="#' ..
                        T.dim .. '" stroke-opacity=".55"/>'
                    for j = 0, count - 1 do
                        local lit = j <= v - 1
                        s = s .. '<rect x="' .. N(c2 - count * gp / 2 + j * gp + 3) .. '" y="' .. N(mid + 7) .. '" width="' ..
                            N(gp - 6) .. '" height="2.6" fill="#' .. (lit and T.glow or T.dim) .. '" opacity="' ..
                            (lit and '1' or '.4') .. '"/>'
                    end
                    for _, k in { -1, 1 } do
                        local ex = k < 0 and x or x1
                        local fine = not lockedWhy and v + k >= 1 and v + k <= count
                        s = s .. '<path d="M' .. N(ex - k * 17) .. ' ' .. N(mid - 6) .. 'l' .. N(k * 6) .. ' 6l' .. N(-k * 6) ..
                            ' 6" fill="none" stroke="#' .. (fine and T.arrow or T.dim) .. '" stroke-width="2.4" opacity="' ..
                            (fine and '1' or '.4') .. '"/>'
                    end
                    return s
                end)
                rText(list, c2, mid + 2.5, LOC(states[v].text), 15.5, 'ffffffff', true, 'middle')
                -- each bar picks its own state, the strip under the name divided between them
                for j = 0, count - 1 do
                    local pick = j + 1
                    table.insert(pt.bars, { c2 - count * gp / 2 + (j + 0.5) * gp, mid + 7 })
                    rArea(list, c2 - count * gp / 2 + j * gp, mid + 1, gp, 13, 16, function(event)
                        Over(event)
                        if event.Type == 'ButtonPress' then
                            if lockedWhy then
                                Refuse()
                            elseif pick ~= v then
                                Set(item, states[pick].key)
                            end
                            return true
                        end
                    end)
                end
                for _, k in { -1, 1 } do
                    local step = k
                    local ex = step < 0 and x or x1 - 40
                    table.insert(pt.arrows, { ex + 20, mid })
                    rArea(list, ex, mid - 14, 40, 28, 16, function(event)
                        Over(event)
                        if event.Type == 'ButtonPress' then
                            local to = v + step
                            if lockedWhy then
                                Refuse()
                            elseif to >= 1 and to <= count then
                                Set(item, states[to].key)
                            end
                            return true
                        end
                    end)
                end
            end
        else
            local custom = item.custom
            local lo, hi = custom.min, custom.max
            local inc = SliderStep(item)
            local sx = x1 - 61 - cwid
            local function Q(v)
                return hi > lo and math.max(0, math.min(1, ((v or lo) - lo) / (hi - lo))) or 0
            end
            rPicture(list, sx - 4, mid - 4, cwid + 8, 16, 8, 'track', function()
                local s = '<path d="M' .. N(sx) .. ' ' .. N(mid) .. 'H' .. N(sx + cwid) .. '" stroke="#' .. T.dim ..
                    '" stroke-width="1.6" opacity=".7"/>'
                for j = 0, 10 do
                    s = s .. '<path d="M' .. N(sx + cwid * j / 10) .. ' ' .. N(mid + 5) .. 'v' .. (math.mod(j, 5) > 0 and 3 or 6) ..
                        '" stroke="#' .. T.dim .. '" opacity=".8"/>'
                end
                return s
            end)
            -- The lit part: the whole tube drawn once, shown up to the knob.
            local fill = rPicture(list, sx - 6, mid - 7, cwid + 12, 14, 9, 'fill', function()
                return P.Tube(T, 'M' .. N(sx) .. ' ' .. N(mid) .. 'H' .. N(sx + cwid), 2.2, 1)
            end)
            local knob = rPicture(list, sx - 9, mid - 12, 18, 24, 10, 'knob', function()
                local kx = sx
                return '<path d="M' .. N(kx - 5) .. ' ' .. N(mid - 10) .. 'h10l3 4v12l-3 4h-10l-3 -4v-12z" fill="#0b1113" ' ..
                    'stroke="#' .. T.core .. '" stroke-width="1.5"/><path d="M' .. N(kx) .. ' ' .. N(mid - 5.5) .. 'V' ..
                    N(mid + 5.5) .. '" stroke="#' .. T.glow .. '" stroke-width="2.6"/>'
            end)
            local number = rText(list, x1, mid + 5.5, SliderText(item, value), 16, 'ffffffff', true, 'end')
            local px = Px()
            local function Show(v)
                local q = Q(v)
                local full = math.floor((sx + cwid + 6) * px) - math.floor((sx - 6) * px)
                local shown = math.floor((6 + cwid * q) * px)
                if q <= 0 then
                    fill:Hide()
                else
                    fill:Show()
                    fill.Width:Set(math.max(1, shown))
                    fill:SetUV(0, 0, shown / full, 1)
                end
                local kx = math.floor((sx - ox0 - 9 + cwid * q) * px)
                knob.Left:Set(function() return rowPanel.Left() + kx end)
                number:SetText(SliderText(item, v))
            end
            Show(value)
            local dragging = false
            local function At(mx)
                local q = math.max(0, math.min(1, (mx - (rowPanel.Left() + (sx - ox0) * px)) / (cwid * px)))
                local v = lo + q * (hi - lo)
                v = lo + math.floor((v - lo) / inc + 0.5) * inc
                return math.max(lo, math.min(hi, v))
            end
            -- Pressed: the value follows the mouse until it is let go, then it is set once (with its preview).
            rArea(list, sx - 10, yy + 3, cwid + 20, g.RH - 6, 16, function(event, self)
                Over(event)
                if event.Type == 'ButtonPress' and lockedWhy then
                    Refuse()
                    return true
                elseif event.Type == 'ButtonPress' and event.Modifiers.Left then
                    dragging = At(event.MouseX)
                    AddInputCapture(self)
                    Show(dragging)
                    if item.update then
                        pcall(item.update, nil, dragging)
                    end
                    return true
                elseif event.Type == 'MouseMotion' and dragging then
                    dragging = At(event.MouseX)
                    Show(dragging)
                    if item.update then
                        pcall(item.update, nil, dragging)
                    end
                    return true
                elseif event.Type == 'ButtonRelease' and dragging then
                    local v = dragging
                    dragging = false
                    RemoveInputCapture(self)
                    Set(item, v)
                    return true
                end
            end)
        end
    end

    -- A two-state option shows both states side by side when their names fit the switch's cells.
    local measure = UIUtil.CreateText(panel, '', 14.5 * kUnits, UIUtil.titleFont)
    measure:Hide()
    local function Fits(text)
        return measure:GetStringAdvance(text) / Px() <= 52
    end

    local pendingReset = false
    PaintRows = function(resetScroll)
        if dialog.closed or IsDestroyed(panel) or not scroll then
            return -- closed meanwhile: a destroyed window stays until the engine frees it, and a cancel repaints
        end
        Clear(rowsLayer)
        Clear(warning)
        points = {}
        -- the rows under the mouse are new: they light when it moves onto them
        hover.row = nil
        Hint('')
        local g = Geometry()
        lastGeom = g
        local rows = CurrentRows()
        for _, r in rows do
            local states = r.item.custom and r.item.custom.states
            r.pill = r.k == 'st' and table.getn(states) == 2 and Fits(LOC(states[1].text)) and Fits(LOC(states[2].text))
        end
        local placed, totalH = ColumnSplit(rows, g)
        -- inside the list, left of every row's own area
        points._list = { cells = {}, bars = {}, arrows = {}, row = { g.L + 4, g.top + 30 } }
        for _, entry in placed do
            Row(scroll.canvas, rowsLayer, rows, entry[1], entry[2], entry[3], g)
        end
        -- Layout made the list anew when the window's size changed: it goes on where it was
        local kept = view.scroll
        scroll:SetContentHeight(totalH, resetScroll)
        if not resetScroll and kept ~= scroll:ScrollPos() then
            scroll:Jump(kept)
        end
    end

    -- The rows are made again after the event that changed them is handled (it may be one of theirs).
    local due = false
    function view:Paint(resetScroll)
        if resetScroll then
            pendingReset = true
        end
        if not due then
            due = true
            ForkThread(function()
                due = false
                local reset = pendingReset
                pendingReset = false
                PaintRows(reset)
            end)
        end
    end

    view.root = panel
    view.Repaint = view.Paint

    OnWheel = function(event)
        return scroll and scroll:OnWheel(event) or true
    end

    function view:Hush()
    end

    -- The search box: typing lists the matching options of every tab; a tab picked clears it.
    local search = Edit(panel)
    -- placed before the font, which measures the field (Layout places it again for the window's size)
    canvas.Pin(search, W - 22 - kSearchW + 36, 83, kSearchW - 46, 20)
    search:SetFont(UIUtil.bodyFont, 15 * 0.8)
    search:SetForegroundColor('fff1f6f7')
    search:SetBackgroundColor('00000000')
    search:SetHighlightForegroundColor('ff05090b')
    search:SetHighlightBackgroundColor(Argb(T.glow))
    search:SetCaretColor(Argb(T.core))
    search:ShowBackground(false)
    search:SetDropShadow(false)
    search:SetMaxChars(40)
    dialog.search = search -- for tests
    local searchHint
    search.OnTextChanged = function(self, new, old)
        local query = string.lower(new or '')
        if searchHint then
            if query == '' then searchHint:Show() else searchHint:Hide() end
        end
        if query ~= view.search then
            view.search = query
            view.scroll = 0
            view:Paint(true)
        end
    end
    search.OnEnterPressed = function(self) return true end
    search.OnEscPressed = function(self)
        if self:GetText() ~= '' then
            self:SetText('')
            return true
        end
        return false
    end

    -- The window's fixed parts for its size: title, tabs, list box, hint line and buttons.
    Layout = function()
        if dialog.closed or IsDestroyed(panel) then
            return
        end
        Clear(rowsLayer)
        if scroll then
            scroll:Destroy()
            scroll = nil
        end
        Clear(layer)
        local g = Geometry()
        if lastGeom then
            view.scroll = view.scroll * g.RH / lastGeom.RH -- the same row at the top: a row's height goes with the window's
        end
        lastGeom = g
        local cx0 = W / 2
        if not view.opened then
            view.opened = true
            canvas.Open(W, H)
        end
        -- Title with its lines (holoTitle)
        Text(layer, cx0, 47, LOC('<LOC _Options>Options'), 27, 'fff4fbfc', 'title', 'middle')
        local tw = string.len('Options') * 27 * 0.3 + 30
        local half = math.min(W - 160, 900) / 2
        Picture(layer, cx0 - half - 4, 47 - 9.18 - 8, 2 * half + 8, 16, 7, 'title', function()
            return P.HoloTitle(T, cx0, 47 - 27 * 0.34, 2 * half, tw)
        end)
        -- Tabs: flat cells on the rail, the open one lit, with the carriage under it.
        local open = 1
        local labels = {}
        for i, key in tabs do
            if key == view.tab then
                open = i
            end
            table.insert(labels, LOC(view.data[key].title or key))
        end
        local railW = W - 44 - kSearchW - 12
        canvas.Tabs(layer, g.L, railW, 70, math.min(300, railW / 4), labels, kTabIcons, open, function(i)
            if search:GetText() ~= '' then
                search:SetText('')
            end
            if view.tab ~= tabs[i] then
                view.tab = tabs[i]
                view.scroll = 0
                ForkThread(function()
                    Layout()
                    PaintRows(true)
                end)
            end
        end)
        -- The search box at the rail's right end: a dim box with a lens, the field over it.
        local sx, sy = W - 22 - kSearchW, 74
        Picture(layer, sx - 1, sy - 1, kSearchW + 2, 38, 5, 'search', function()
            return '<path d="' .. P.Box(sx, sy, kSearchW, 36, 6) .. '" fill="#04080a" fill-opacity=".7" stroke="#' ..
                T.dim .. '" stroke-opacity=".7"/><g fill="none" stroke="#' .. T.glow .. '" stroke-width="2">' ..
                '<circle cx="' .. N(sx + 19) .. '" cy="' .. N(sy + 16) .. '" r="6"/><path d="M' .. N(sx + 23.5) .. ' ' ..
                N(sy + 20.5) .. 'L' .. N(sx + 28) .. ' ' .. N(sy + 25) .. '"/></g>'
        end)
        canvas.Pin(search, sx + 36, sy + 9, kSearchW - 46, 20)
        canvas.Depth(search, 14)
        searchHint = Text(layer, sx + 38, sy + 23, 'Search options', 15, Argb(T.soft, 0.7))
        if search:GetText() ~= '' then
            searchHint:Hide()
        end
        -- The list's box, the line between its columns, and the smooth scroll region over it.
        Picture(layer, g.L - 1, g.top - 1, W - 42, g.bot - g.top + 2, 2, 'list', function()
            return '<path d="' .. P.Box(g.L, g.top, W - 44, g.bot - g.top, 8) .. '" fill="#04080a" fill-opacity=".66"/>'
        end)
        if g.cols > 1 then
            Solid(layer, g.L + 24 + g.cw + g.gap / 2, g.top + 14, 1, g.lh - 18, 3, Argb(T.dim, 0.35))
        end
        -- above the window's mover (gamemenu.lua puts it at the panel's depth + 1), which would take the turn
        scroll = canvas.ScrollArea(layer, g.L, g.top, W - 44, g.lh, 4, {
            wheelDepth = 2,
            wheelStep = g.RH * 2.0,
            consumeWheel = true,
            bar = { bx = g.R - 13, b0 = g.top + 12, bh = g.lh - 18, minThumb = 40 },
            onScroll = function(pos)
                view.scroll = pos
                Clear(warning)
            end,
        })
        -- The hint line.
        Solid(layer, g.L + 8, g.bot - 43, W - 44 - 36, 1, 3, Argb(T.dim, 0.35))
        Picture(layer, g.L + 22, g.bot - 34, 22, 22, 4, 'info', function()
            return '<g transform="translate(' .. N(g.L + 24) .. ' ' .. N(g.bot - 32) .. ') scale(.75)" fill="none" stroke="#' ..
                T.glow .. '" stroke-width="2"><circle cx="12" cy="12" r="9"/><path d="M12 11v6M12 7v1.6"/></g>'
        end)
        hintText = Text(layer, g.L + 50, g.bot - 18, kHint, 14.5, Argb(T.soft))
        hintWidth = math.floor((g.R - 20 - g.L - 50) * Px())
        -- Reset, Ok, Cancel, Apply.
        local bw = math.min(189, (W - 66 - 42) / 4)
        local b0 = cx0 - (bw * 4 + 42) / 2
        local labels = { 'Reset', 'Ok', 'Cancel', 'Apply' }
        local actions = {
            function() view:Defaults() end,
            function()
                view:Apply()
                dialog:Close(true)
            end,
            function() dialog:Close() end,
            function() view:Apply() end,
        }
        for i, label in labels do
            local index = i
            canvas.Button(layer, b0 + (i - 1) * (bw + 14), H - 82, bw, 50, LOC(label), 19, function() actions[index]() end)
        end
        -- The grip in the lower right corner.
        Picture(layer, W - 50, H - 50, 46, 46, 7, 'grip', function()
            local s = '<g stroke="#' .. T.core .. '" stroke-width="2" stroke-linecap="round">'
            for i, k in { 0, 6, 12 } do
                s = s .. '<path d="M' .. N(W - 27 - k) .. ' ' .. N(H - 9) .. 'L' .. N(W - 9) .. ' ' .. N(H - 27 - k) ..
                    '" opacity="' .. ({ '.95', '.65', '.35' })[i] .. '"/>'
            end
            return s .. '</g>'
        end)
    end

    -- Laid out again when the window's size on the screen changes.
    local laid = nil
    local function Fit()
        local px = Px()
        local key = panel.Width() .. 'x' .. panel.Height() .. '|' .. px
        if key == laid then
            return
        end
        laid = key
        W, H = panel.Width() / px, panel.Height() / px
        Layout()
        PaintRows()
    end
    view:Load()
    Fit()
    dialog.Fit = Fit
    -- Tests: the screen pixel of a shown row's part ('row', or 'cells' / 'bars' / 'arrows' with an index); key
    -- '_list' is a place inside the list that no row takes. Nil when that row isn't shown.
    dialog.Point = function(key, part, index)
        local pt = points[key]
        local at = pt and pt[part]
        if index then
            at = at and at[index]
        end
        if not at or type(at[1]) ~= 'number' then
            return nil
        end
        local x, y = at[1], at[2]
        if key ~= '_list' and scroll and lastGeom then
            y = y - scroll:ScrollPos()
            if y < lastGeom.top or y > lastGeom.top + lastGeom.lh then
                return nil
            end
        end
        local px = Px()
        return math.floor(panel.Left() + x * px + 0.5), math.floor(panel.Top() + y * px + 0.5)
    end
    dialog.ScrollPos = function() return scroll and scroll:ScrollPos() or 0 end
    dialog.Laid = function() return laid end
    dialog.Hovered = function() return hover.row end
    dialog.ShowTab = function(key)
        if view.data[key] then
            view.tab = key
            view.scroll = 0
            Layout()
            PaintRows(true)
        end
    end
    return view
end
