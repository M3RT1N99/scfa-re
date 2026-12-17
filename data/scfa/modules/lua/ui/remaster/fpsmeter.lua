-- The score panel's FPS meter for Updated UI visuals (Options > Interface): frames per second with a small line of
-- the last frame times, at the right end of the panel's map line, coloured green at 60 and above, amber from 30, red
-- below. A click opens the frame-time graph inside the panel below the line (the last 120 frames, with the 60 and 144 FPS
-- lines, the frame time, 1% low, sim speed and ping); the panel grows while it is open. Frame times come from this control's own frame updates. With the option off it
-- shows nothing.

local Bitmap = import('/lua/maui/bitmap.lua').Bitmap
local Group = import('/lua/maui/group.lua').Group
local LayoutHelpers = import('/lua/maui/layouthelpers.lua')
local UIUtil = import('/lua/ui/uiutil.lua')
local Remaster = import('/scfa/modules/lua/ui/remaster/remaster.lua')
local Frame = import('/scfa/modules/lua/ui/remaster/frame.lua')

local Scale = LayoutHelpers.ScaleNumber
local kHistory = 120
local kSpark = 30
local kGood, kFair, kBad = 'ff8fe06a', 'ffffc04a', 'ffff5a4a'

local meter = false

local function Rect(parent, color, depth)
    local r = Bitmap(parent)
    r:SetSolidColor(color)
    r:DisableHitTest()
    r.Depth:Set(function() return parent.Depth() + (depth or 1) end)
    return r
end

local function Text(parent, text, size, color, depth)
    local t = UIUtil.CreateText(parent, text, size, UIUtil.bodyFont)
    t:SetColor(color)
    t:DisableHitTest()
    t.Depth:Set(function() return parent.Depth() + (depth or 3) end)
    return t
end

-- A bar of the graph, placed at the bottom left of `area` until the first update moves it.
local function Bar(parent, area, depth)
    local bar = Rect(parent, kGood, depth)
    bar.Left:Set(area.Left)
    bar.Top:Set(area.Bottom)
    bar.Width:Set(1)
    bar.Height:Set(0)
    return bar
end

local function ColorFor(fps)
    return fps >= 60 and kGood or fps >= 30 and kFair or kBad
end

-- Bars from the bottom of `area` for the last `count` frame times (seconds), full height at `top` seconds.
local function Bars(area, bars, history, count, top)
    local n = table.getn(history)
    local width = area.Width() / count
    for i = 1, count do
        local bar = bars[i]
        local v = history[n - count + i]
        if v then
            local h = math.max(1, math.floor(math.min(1, v / top) * area.Height()))
            bar.Left:Set(math.floor(area.Left() + (i - 1) * width))
            bar.Width:Set(math.max(1, math.floor(width)))
            bar.Top:Set(area.Bottom() - h)
            bar.Height:Set(h)
        else
            bar.Height:Set(0)
        end
    end
end

-- The graph's height inside the panel, in layout units: gap, hairline, graph area, gap.
local kGraphUnits = 50
-- The graph area's full height, in seconds (the design's 20 ms).
local kGraphTop = 1 / 50

-- The open graph, below `line` and inside its group, which the score hook grows by kGraphUnits.
local function Graph(line)
    local group = line:GetParent()
    local graph = Group(group)
    graph.Left:Set(group.Left)
    graph.Width:Set(group.Width)
    graph.Top:Set(line.Bottom)
    LayoutHelpers.SetHeight(graph, kGraphUnits)
    graph.Depth:Set(function() return line.Depth() + 2 end)
    graph:DisableHitTest(true)
    local hair = Rect(graph, '806a98a2', 0)
    hair.Left:Set(graph.Left)
    hair.Width:Set(graph.Width)
    hair.Top:Set(function() return graph.Top() + Scale(4) end)
    hair.Height:Set(1)
    local area = Group(graph)
    LayoutHelpers.AtLeftTopIn(area, graph, 0, 10)
    LayoutHelpers.SetDimensions(area, 200, 35)
    local back = Rect(graph, 'bf03070a', 0)
    back.Left:Set(function() return area.Left() - 1 end)
    back.Top:Set(function() return area.Top() - 1 end)
    back.Width:Set(function() return area.Width() + 2 end)
    back.Height:Set(function() return area.Height() + 2 end)
    graph.mArea = area
    graph.mBars = {}
    graph.mCaps = {}
    for i = 1, kHistory do
        graph.mBars[i] = Bar(graph, area, 1)
        graph.mCaps[i] = Bar(graph, area, 2)
    end
    for _, mark in { { 1 / 60, '60' }, { 1 / 144, '144' } } do
        local line = Rect(graph, 'b36a98a2', 3)
        local seconds = mark[1]
        line.Left:Set(area.Left)
        line.Width:Set(area.Width)
        line.Height:Set(1)
        line.Top:Set(function() return math.floor(area.Bottom() - seconds / kGraphTop * area.Height()) end)
        local label = Text(graph, mark[2] .. ' FPS', 7, 'ff8fb4bc', 4)
        label.Left:Set(function() return area.Right() - Scale(2) - label.Width() end)
        label.Top:Set(function() return line.Top() + 1 end)
    end
    graph.mRows = {}
    for i, name in { 'Frame time', '1% low', 'Sim speed', 'Ping' } do
        local top = 10 + (i - 1) * 9
        local label = Text(graph, name, 9, 'ff8fb4bc')
        LayoutHelpers.AtLeftTopIn(label, graph, 213, top - 1)
        local value = Text(graph, '', 9, 'ffffffff')
        value:SetFont(UIUtil.bodyFont, 9)
        value.Left:Set(function() return graph.Left() + Scale(299) - value.Width() end)
        value.Top:Set(label.Top)
        graph.mRows[i] = value
    end
    return graph
end

-- The highest ping to another connected player, or nil alone.
local function Ping()
    local worst = nil
    for _, client in GetSessionClients() or {} do
        if client.connected and not client['local'] and client.ping then
            worst = math.max(worst or 0, client.ping)
        end
    end
    return worst
end

-- Graph bars as a soft fill with a bright cap, as the design's filled line.
local function GraphBars(graph, history, color)
    local area = graph.mArea
    local n = table.getn(history)
    local width = area.Width() / kHistory
    for i = 1, kHistory do
        local bar, cap = graph.mBars[i], graph.mCaps[i]
        local v = history[n - kHistory + i]
        if v then
            local h = math.max(1, math.floor(math.min(1, v / kGraphTop) * area.Height()))
            local left = math.floor(area.Left() + (i - 1) * width)
            local w = math.max(1, math.floor(area.Left() + i * width) - left)
            bar.Left:Set(left)
            bar.Width:Set(w)
            bar.Top:Set(area.Bottom() - h)
            bar.Height:Set(h)
            cap.Left:Set(left)
            cap.Width:Set(w)
            cap.Top:Set(area.Bottom() - h)
            cap.Height:Set(math.min(h, 2))
        else
            bar.Height:Set(0)
            cap.Height:Set(0)
        end
    end
    local fill = '29' .. string.sub(color, 3)
    for i = 1, kHistory do
        graph.mBars[i]:SetSolidColor(fill)
        graph.mCaps[i]:SetSolidColor(color)
    end
end

--- Puts the meter on `line`, the score panel's map line, inside `panel` (the panel's background group). `grow(units)`
--- makes the panel that much taller while the graph is open below the line.
function Attach(line, panel, grow)
    if meter then
        meter:Destroy()
        meter = false
    end
    if not line then
        return
    end
    local m = Group(line)
    meter = m
    LayoutHelpers.SetDimensions(m, 77, 15)
    m.Right:Set(function() return line.Right() + Scale(2) end)
    LayoutHelpers.AtVerticalCenterIn(m, line)
    m.Depth:Set(function() return line.Depth() + 5 end)
    local skin = UIUtil.GetCurrentSkinName and UIUtil.GetCurrentSkinName() or 'uef'
    local frame = Frame.Attach(m, 'btn_off', skin, 0)
    local parts = {}
    if not frame then
        local back = Rect(m, 'b304080a', 0)
        LayoutHelpers.FillParent(back, m)
        table.insert(parts, back)
    else
        for _, cell in frame.cells do
            table.insert(parts, cell.bitmap)
        end
    end
    local spark = Group(m)
    LayoutHelpers.AtLeftTopIn(spark, m, 4, 3)
    LayoutHelpers.SetDimensions(spark, 28, 10)
    local bars = {}
    for i = 1, kSpark do
        bars[i] = Bar(m, spark, 2)
        table.insert(parts, bars[i])
    end
    local number = Text(m, '--', 11, kGood)
    number.Right:Set(function() return m.Right() - Scale(19) end)
    LayoutHelpers.AtVerticalCenterIn(number, m)
    local unit = Text(m, 'FPS', 7, 'ff8fb4bc')
    unit.Left:Set(function() return number.Right() + Scale(2) end)
    LayoutHelpers.AtVerticalCenterIn(unit, m, 1)
    table.insert(parts, number)
    table.insert(parts, unit)
    import('/lua/ui/game/tooltip.lua').AddControlTooltip(m,
        { text = 'Frames per second', body = 'Click for the frame-time graph.' })

    local history = {}
    local shown = nil
    local graph = false
    local since = 1
    local function Close()
        if graph then
            graph:Destroy()
            graph = false
            if grow then
                grow(0)
            end
        end
    end
    m:SetNeedsFrameUpdate(true)
    local function Tick(delta)
        local on = Remaster.Enabled() and not (panel and panel:IsHidden())
        if on ~= shown then
            shown = on
            for _, part in parts do
                if on then part:Show() else part:Hide() end
            end
            if not on then
                Close()
            end
        end
        if delta and delta > 0 then
            table.insert(history, delta)
            if table.getn(history) > kHistory then
                table.remove(history, 1)
            end
        end
        since = since + (delta or 0)
        if not on or since < 0.25 then
            return
        end
        since = 0
        local n = table.getn(history)
        local count = math.min(kSpark, n)
        local sum = 0
        for i = n - count + 1, n do
            sum = sum + history[i]
        end
        local fps = sum > 0 and math.floor(count / sum + 0.5) or 0
        local color = ColorFor(fps)
        number:SetText(tostring(fps))
        number:SetColor(color)
        for _, bar in bars do
            bar:SetSolidColor(color)
        end
        Bars(spark, bars, history, kSpark, 1 / 15)
        if graph then
            GraphBars(graph, history, color)
            local slow = {}
            for i = 1, n do
                slow[i] = history[i]
            end
            table.sort(slow, function(a, b) return a > b end)
            local low = slow[math.min(2, n)]
            local ping = Ping()
            graph.mRows[1]:SetText(string.format('%.1f ms', count > 0 and sum / count * 1000 or 0))
            graph.mRows[2]:SetText(low and string.format('%d FPS', math.floor(1 / low + 0.5)) or '-')
            graph.mRows[3]:SetText(string.format('%+d', GetSimRate and GetSimRate() or 0))
            graph.mRows[4]:SetText(ping and string.format('%d ms', ping) or '-')
        end
    end
    local warned = false
    m.OnFrame = function(self, delta)
        local ok, why = pcall(Tick, delta)
        if not ok and not warned then
            warned = true
            WARN('FPS meter: ' .. tostring(why))
        end
    end
    m.HandleEvent = function(self, event)
        if event.Type == 'ButtonPress' and event.Modifiers.Left and shown then
            if graph then
                Close()
            else
                graph = Graph(line)
                if grow then
                    grow(kGraphUnits)
                end
                since = 1
            end
            return true
        end
        return false
    end
    m.OnDestroy = function(self)
        Close()
    end
    return m
end

--- The meter now (tests), or false.
function Current()
    return meter
end
