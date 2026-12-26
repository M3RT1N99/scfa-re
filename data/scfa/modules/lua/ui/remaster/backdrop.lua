-- Added in our engine implementation (Remastered UI look): where the interface's glass panels are, told to the engine
-- each frame (ScfaUi_Backdrop), which draws the world blurred behind them as the design does. A panel is a control and
-- a function giving its glass in design pixels from the control's top left: { x, y, w, h, cut }, the cut one number
-- or the four corners (top left, then clockwise).

local Remaster = import('/scfa/modules/lua/ui/remaster/remaster.lua')
local LayoutHelpers = import('/lua/maui/layouthelpers.lua')

local kUnits = 0.8 -- the design's pixels are screen pixels at UI scale 1.25
local entries = setmetatable({}, { __mode = 'k' })
local owned = setmetatable({}, { __mode = 'k' }) -- windows blurred with the look off too (Own)
local driver = nil

-- The engine leaves out the driver's frames while no panel has moved, faded or been shown or hidden, for this many at
-- most (ScfaUi_FrameOnChange, added in our engine implementation); a panel added or removed wakes it.
local kQuiet = 15
local asked = kQuiet
-- Asks for `frames` (or what was asked last); either way the driver runs in the next frame.
local function Quiet(frames)
    asked = frames or asked
    local ask = rawget(_G, 'ScfaUi_FrameOnChange')
    if ask and driver and not IsDestroyed(driver) then
        ask(driver, asked)
    end
end

local function Px()
    return kUnits * LayoutHelpers.GetPixelScaleFactor()
end

local function ControlPx(control, px)
    local kept = rawget(control, 'KeptScale')
    return kept and (kUnits * kept) or px
end

-- Whether a control shows: neither it nor a control above it hidden, and not faded out.
local function Shown(control)
    local at = control
    while at do
        if IsDestroyed(at) or at:IsHidden() then
            return false
        end
        at = at:GetParent()
    end
    if control.GetAlpha then
        local ok, alpha = pcall(control.GetAlpha, control)
        if ok and type(alpha) == 'number' and alpha < 0.05 then
            return false
        end
    end
    return true
end

-- Whether `control` is in a window that keeps its blur while the look is off.
local function InOwned(control)
    local at = control
    while at and not IsDestroyed(at) do
        if owned[at] then
            return true
        end
        at = at:GetParent()
    end
    return false
end

local function Edges(control)
    return control.Left(), control.Top(), control.Width(), control.Height()
end

-- A panel's glass rectangles in screen pixels, from its edges and the scale.
local function Rects(shapes, left, top, width, height, px)
    local rects = {}
    local ok, glass = pcall(shapes, width / px, height / px)
    if ok and glass then
        for _, g in glass do
            local c = g[5] or 0
            local a, b, d, e = c, c, c, c
            if type(c) == 'table' then
                a, b, d, e = c[1], c[2], c[3], c[4]
            end
            table.insert(rects, { left + g[1] * px, top + g[2] * px, left + (g[1] + g[3]) * px,
                top + (g[2] + g[4]) * px, a * px, b * px, d * px, e * px })
        end
    end
    return rects
end

-- Each panel's rectangles, made again only when it moves, changes size or the scale changes; and the one list handed
-- to the engine, filled again each frame without new tables.
local made = setmetatable({}, { __mode = 'k' })
local list, listCount = {}, 0
local whose = {} -- the control of each rectangle in the list, whose transitions the blur follows

-- One panel's rectangles, from the cache while its edges and the scale stay.
local function PanelRects(control, shapes, left, top, right, bottom, px)
    local cpx = ControlPx(control, px)
    local m = made[control]
    if not m or m.left ~= left or m.top ~= top or m.right ~= right or m.bottom ~= bottom or m.px ~= cpx or
        m.shapes ~= shapes then
        local width, height = control.Width(), control.Height()
        m = { left = left, top = top, right = right, bottom = bottom, px = cpx, shapes = shapes,
            rects = Rects(shapes, left, top, width, height, cpx) }
        made[control] = m
    end
    return m.rects
end

-- With the engine's one-call reader (ScfaUi_Edges, added in our engine implementation): the panels in a list, made
-- again when one is added, removed or gone; what it read last frame (seven entries a panel); and whether the list
-- handed to the engine must be made again although no panel moved.
local order, orderDirty = {}, true
local seen, seenCount, seenPx = {}, 0, nil

local function MakeOrder()
    order = {}
    for control in entries do
        if not IsDestroyed(control) then
            table.insert(order, control)
        end
    end
    orderDirty = false
end

local function CollectNative(native, px)
    local force = orderDirty
    if orderDirty then
        MakeOrder()
    end
    local changed, shown, gone = native(order, seen)
    if gone > 0 then
        MakeOrder()
        changed, shown = native(order, seen)
        force = true
    end
    if not force and not changed and shown == seenCount and px == seenPx then
        return list
    end
    for k = shown * 7 + 1, seenCount * 7 do
        seen[k] = nil
    end
    seenCount, seenPx = shown, px
    local n = 0
    for i = 0, shown - 1 do
        local at = i * 7
        local control = seen[at + 1]
        local shapes = entries[control]
        if shapes and seen[at + 7] >= 0.05 then
            local ok, rects = pcall(PanelRects, control, shapes, seen[at + 2], seen[at + 3], seen[at + 4],
                seen[at + 5], px)
            if ok then
                for _, r in rects do
                    n = n + 1
                    list[n], whose[n] = r, control
                end
            end
        end
    end
    for i = n + 1, listCount do
        list[i], whose[i] = nil, nil
    end
    listCount = n
    return list
end

-- Whether the last Collect followed panels from Lua, which the engine does not watch.
local fromLua = false

local function Collect()
    local n = 0
    local native = rawget(_G, 'ScfaUi_Edges')
    if native and Remaster.Enabled() then
        fromLua = false
        return CollectNative(native, Px())
    end
    seenPx = nil -- the look turned off: the next native read makes the list again
    local on = Remaster.Enabled()
    fromLua = on or next(owned) ~= nil
    if fromLua then
        local px = Px()
        for control, shapes in pairs(entries) do
            if (on or InOwned(control)) and Shown(control) then
                local ok, left, top, width, height = pcall(Edges, control)
                if ok then
                    local cpx = ControlPx(control, px)
                    local m = made[control]
                    if not m or m.left ~= left or m.top ~= top or m.width ~= width or m.height ~= height or
                        m.px ~= cpx or m.shapes ~= shapes then
                        m = { left = left, top = top, width = width, height = height, px = cpx, shapes = shapes,
                            rects = Rects(shapes, left, top, width, height, cpx) }
                        made[control] = m
                    end
                    for _, r in m.rects do
                        n = n + 1
                        list[n], whose[n] = r, control
                    end
                end
            end
        end
    end
    for i = n + 1, listCount do
        list[i], whose[i] = nil, nil
    end
    listCount = n
    return list
end

local function Drive()
    if driver and not IsDestroyed(driver) then
        return
    end
    local Group = import('/lua/maui/group.lua').Group
    driver = Group(GetFrame(0))
    driver:DisableHitTest()
    driver.Left:Set(0)
    driver.Top:Set(0)
    driver.Width:Set(1)
    driver.Height:Set(1)
    driver:SetNeedsFrameUpdate(true)
    Quiet(kQuiet)
    -- With no world behind the interface (the menus) the engine blurs nothing: the glass is looked at again every
    -- 30 frames only, so a world that appears (a battle behind the launcher) is blurred within half a second.
    local waitFrames = 0
    driver.OnFrame = function(self, delta)
        if waitFrames > 0 then
            waitFrames = waitFrames - 1
            return
        end
        local ok, list = pcall(Collect)
        local world = ScfaUi_Backdrop(ok and list or {}, whose) ~= false
        local quiet = rawget(_G, 'ScfaUi_QuietFrames')
        if quiet and quiet() then
            -- panels followed from Lua (a glass window of the original look) are looked at every frame
            local most = (not world and 29) or (fromLua and 0) or kQuiet
            if most ~= asked then
                Quiet(most)
            end
        elseif not world then
            waitFrames = 29
        end
    end
end

--- Blurs the world behind `control`'s glass: `shapes(w, h)` gives it for the control's size in design pixels.
function Add(control, shapes)
    if not rawget(_G, 'ScfaUi_Backdrop') or not control then
        return
    end
    entries[control] = shapes
    orderDirty = true
    Drive()
    Quiet()
end

--- Keeps the blur behind the glass of the window `control` while the remastered look is off (the game's options and key
--- bindings, which are glass either way).
function Own(control)
    owned[control] = true
    Quiet()
end

--- Glass over `control` and its padding (a frame's picture): frame `name`'s glass (vector.lua GlassOf).
function AddFrame(control, name, padLeft, padTop, padRight, padBottom)
    local Vector = import('/scfa/modules/lua/ui/remaster/vector.lua')
    Add(control, function(w, h)
        local glass = Vector.GlassOf(name, w - padLeft - padRight, h - padTop - padBottom)
        if not glass then
            return nil
        end
        local out = {}
        for _, g in glass do
            table.insert(out, { g[1] + padLeft, g[2] + padTop, g[3], g[4], g[5] })
        end
        return out
    end)
end

--- The glass everywhere may have come or gone (glasslevel.lua): every panel's is worked out again.
function Refresh()
    made = setmetatable({}, { __mode = 'k' })
    orderDirty = true
    Quiet()
end

function Remove(control)
    entries[control] = nil
    orderDirty = true
    Quiet()
end

--- The rectangles told to the engine last, for tests: one line per panel.
function Describe()
    local out = {}
    for _, a in Collect() do
        table.insert(out, string.format('%d,%d %dx%d', a[1], a[2], a[3] - a[1], a[4] - a[2]))
    end
    return out
end
