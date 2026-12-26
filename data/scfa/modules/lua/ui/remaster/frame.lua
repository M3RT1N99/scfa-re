-- Panels of the engine's interface drawn at any size. With an engine that draws SVG (ScfaUi_Svg) each frame is one
-- picture drawn from the design at the control's size (vector.lua). Otherwise from pieces tools/ui-textures cuts from
-- the design: fixed corners and stretched strips laid around a control (framespec.lua and
-- textures/ui/remaster/<faction>/frames/ in scfa-ui.nx2). With neither, Attach returns nil and the caller draws its
-- plain look.

local Bitmap = import('/lua/maui/bitmap.lua').Bitmap
local LayoutHelpers = import('/lua/maui/layouthelpers.lua')
local Vector = import('/scfa/modules/lua/ui/remaster/vector.lua')

local kUnits = 0.8 -- the design's pixels are screen pixels at UI scale 1.25
local spec = false

local function Spec()
    if spec == false then
        spec = nil
        local path = '/scfa/modules/lua/ui/remaster/framespec.lua'
        if DiskGetFileInfo(path) then
            local ok, module = pcall(import, path)
            spec = ok and module.Frames or nil
        end
    end
    return spec
end

function Faction(skin)
    if skin == 'cybran' or skin == 'aeon' or skin == 'seraphim' then
        return skin
    end
    return 'uef'
end

local function Path(skin, name, row, column)
    return string.format('/scfa/textures/ui/remaster/%s/frames/%s_%d%d.dds', Faction(skin), name, row, column)
end

--- Whether frame `name` can be drawn: as a vector picture, or from its pieces.
--- FAF's /lua/ui/game/replay_timeline.lua calls this too (issue #712): keep its arguments and result.
function Has(name, skin)
    if Vector.Has(name) then
        return true
    end
    local s = Spec()
    return s and s[name] and DiskGetFileInfo(Path(skin, name, 0, 0)) and true or false
end

-- Screen pixels per design pixel: the exact scale, as ScaleNumber rounds down (0.8 would be 0 at UI scale 1.0).
local function Px()
    return kUnits * LayoutHelpers.GetPixelScaleFactor()
end

-- Starts and lengths (screen pixels, from the padded edge) of one side's parts for a control `size` pixels long.
local function Parts(parts, pad, size)
    local px = Px()
    local fixed, stretched = 0, 0
    for _, v in parts do
        if v == 's' then
            stretched = stretched + 1
        else
            fixed = fixed + v * px
        end
    end
    local each = stretched > 0 and math.max(0, (size + 2 * pad * px - fixed) / stretched) or 0
    local starts, lengths, at = {}, {}, 0
    for i, v in parts do
        local length = v == 's' and each or v * px
        starts[i] = at
        lengths[i] = length
        at = at + length
    end
    return starts, lengths
end

-- The screen edges of part `i` of a side starting at `origin`: each edge is rounded once, so neighbours meet.
local function Edges(parts, pad, origin, size, i)
    local starts, lengths = Parts(parts, pad, size)
    local base = origin - pad * Px()
    return math.floor(base + starts[i]), math.floor(base + starts[i] + lengths[i])
end

-- Frame `name` as one vector picture over `control` and its padding, drawn again when its pixel size has changed and
-- then held still a moment (a growing panel is stretched meanwhile).
local function AttachVector(control, name, skin, depth)
    local frame = { name = name, skin = skin }
    local UseSvg -- the picture drawn from SVG, below; also where shapes stop being drawable
    local cell = Bitmap(control)
    cell:DisableHitTest()
    local function ControlScale()
        return rawget(control, 'KeptScale') or LayoutHelpers.GetPixelScaleFactor()
    end
    local function ControlPx()
        return kUnits * ControlScale()
    end
    local function GlobalShapeScale()
        local get = rawget(_G, 'ScfaUi_ShapeScale')
        local value = get and get()
        return type(value) == 'number' and value > 0 and value or nil
    end
    local function Pad(side)
        local l, t, r, b = Vector.Pad(frame.name)
        return ({ l, t, r, b })[side] * ControlPx()
    end
    cell.Left:Set(function() return math.floor(control.Left() - Pad(1)) end)
    cell.Top:Set(function() return math.floor(control.Top() - Pad(2)) end)
    cell.Width:Set(function() return math.floor(control.Left() + control.Width() + Pad(3)) - cell.Left() end)
    cell.Height:Set(function() return math.floor(control.Top() + control.Height() + Pad(4)) - cell.Top() end)
    cell.Depth:Set(function() return control.Depth() + (depth or 0) end)
    frame.cells = { { bitmap = cell, row = 0, column = 0 } }
    -- the world behind the frame's glass is blurred (backdrop.lua); the name is read each frame, as :Set changes it
    import('/scfa/modules/lua/ui/remaster/backdrop.lua').Add(cell, function(w, h)
        local l, t, r, b = Vector.Pad(frame.name)
        local glass = Vector.GlassOf(frame.name, w - l - r, h - t - b)
        if not glass then
            return nil
        end
        local out = {}
        for _, g in glass do
            table.insert(out, { g[1] + l, g[2] + t, g[3], g[4], g[5] })
        end
        return out
    end)
    -- Where the renderer draws vector shapes, the frame is layers on this one bitmap: they follow the control by
    -- their own anchors and the UI scale by ScfaUi_ShapeScale, so they are set again only for a new name, faction or
    -- (for frames that grow with their control) width. Elsewhere it is a picture drawn from SVG. When the renderer
    -- stops drawing shapes the engine calls OnShapesUnavailable and the picture takes over; when it draws them again
    -- (the GPU interface pass back on) the frame goes back to shapes.
    local drawn, pending, still = nil, nil, 0
    local shapesWidth = nil
    local shapesGlobalScale = nil
    local sized = Vector.ShapesFollowWidth(name)
    local function Key()
        return frame.name .. '|' .. cell.Width() .. 'x' .. cell.Height() .. '|' .. ControlPx()
    end
    local function Redraw(key)
        local path = Vector.Draw(frame.name, frame.skin, cell.Width(), cell.Height(), ControlPx())
        if path then
            cell:SetTexture(path)
            drawn = key
        end
    end
    local function ApplyShapes()
        -- the size matters only to frames that grow with their control, and may not be laid out yet
        local scale = ControlScale()
        local px = kUnits * scale
        local okw, w = pcall(control.Width)
        local okh, h = pcall(control.Height)
        shapesWidth = okw and w or nil
        local globalShape = GlobalShapeScale()
        shapesGlobalScale = globalShape
        local shapeScale = globalShape and (kUnits * scale / globalShape) or kUnits
        local layers = Vector.ShapesOf(frame.name, frame.skin, (okw and w or 0) / px, (okh and h or 0) / px)
        if layers then
            cell:SetShapes(layers, shapeScale)
        end
    end
    local function NeedsFrameUpdate()
        local fitted = rawget(control, 'KeptScale') ~= nil or
            (shapesGlobalScale ~= nil and math.abs(ControlScale() - shapesGlobalScale) > 0.0001)
        return sized or fitted
    end
    local function UseShapes()
        frame.svg = false
        ApplyShapes()
        -- per frame only to follow the width, or to keep a fitted dialog's shapes locked if global shape scale changes
        cell:SetNeedsFrameUpdate(NeedsFrameUpdate())
    end
    UseSvg = function()
        if frame.svg == false then
            cell:SetShapes(nil) -- only a frame that had shapes (frame.svg is nil until the first choice)
        end
        frame.svg = true
        cell:SetNeedsFrameUpdate(true)
        -- at once, so the frame never shows blank; a control not laid out yet is drawn by OnFrame
        local ok, key = pcall(Key)
        if ok then
            Redraw(key)
        end
    end
    cell.OnShapesUnavailable = function(self)
        -- tried again only after the renderer stopped drawing shapes and started again, or it would fail each frame
        frame.failed = true
        UseSvg()
    end
    cell.OnFrame = function(self, delta)
        if not frame.svg then
            local okw, w = pcall(control.Width)
            local curGlobal = GlobalShapeScale()
            local scaleMoved = rawget(control, 'KeptScale') ~= nil and curGlobal ~= shapesGlobalScale
            if (sized and okw and w ~= shapesWidth) or scaleMoved then
                ApplyShapes()
            end
            return
        end
        if not Vector.HasShapes(frame.name) then
            frame.failed = nil
        elseif not frame.failed then
            UseShapes()
            return
        end
        local key = Key()
        if key == drawn then
            pending = nil
            return
        end
        if not drawn then
            Redraw(key)
        elseif key ~= pending then
            pending, still = key, 0
        else
            still = still + (delta or 0)
            if still >= 0.12 then
                Redraw(key)
            end
        end
    end
    local function Refresh()
        if frame.svg then Redraw(Key()) else ApplyShapes() end
    end
    import('/scfa/modules/lua/ui/remaster/glasslevel.lua').Watch(cell, Refresh)
    frame.Set = function(self, other)
        if other == self.name or not Vector.Has(other) then
            return
        end
        self.name = other
        sized = Vector.ShapesFollowWidth(other)
        if not frame.svg and not Vector.HasShapes(other) then
            UseSvg()
        else
            Refresh()
            if not frame.svg then cell:SetNeedsFrameUpdate(NeedsFrameUpdate()) end
        end
    end
    frame.SetSkin = function(self, skinName)
        if skinName ~= self.skin then
            self.skin = skinName
            Refresh()
        end
    end
    frame.Show = function(self, shown)
        if shown then cell:Show() else cell:Hide() end
    end
    frame.Destroy = function(self)
        cell:Destroy()
        self.cells = {}
    end
    if Vector.HasShapes(name) then
        UseShapes()
    else
        UseSvg()
    end
    return frame
end

--- Lays frame `name` around `control`, `depth` above it (negative: below its other children). Returns the frame
--- (:Set(name) swaps to another frame with the same cuts, :Destroy()), or nil when it can't be drawn.
--- FAF's /lua/ui/game/replay_timeline.lua calls this too (issue #712): keep its arguments and result.
function Attach(control, name, skin, depth)
    if Vector.Has(name) then
        return AttachVector(control, name, skin, depth)
    end
    if not Has(name, skin) then
        return nil
    end
    local s = Spec()[name]
    local frame = { cells = {}, name = name, skin = skin }
    for r, _ in s.y do
        for c, _ in s.x do
            local row, column = r, c
            local cell = Bitmap(control, Path(skin, name, r - 1, c - 1))
            cell:DisableHitTest()
            cell.Left:Set(function()
                local left = Edges(s.x, s.pad, control.Left(), control.Width(), column)
                return left
            end)
            cell.Width:Set(function()
                local left, right = Edges(s.x, s.pad, control.Left(), control.Width(), column)
                return right - left
            end)
            cell.Top:Set(function()
                local top = Edges(s.y, s.pad, control.Top(), control.Height(), row)
                return top
            end)
            cell.Height:Set(function()
                local top, bottom = Edges(s.y, s.pad, control.Top(), control.Height(), row)
                return bottom - top
            end)
            if s.g and s.tx and s.ty then
                -- the piece's texture has s.g texels of its neighbours around it: draw only the inside
                local gu, gv = s.g / s.tx[column], s.g / s.ty[row]
                cell:SetUV(gu, gv, 1 - gu, 1 - gv)
            end
            cell.Depth:Set(function() return control.Depth() + (depth or 0) end)
            frame.cells[(r - 1) * 10 + c] = { bitmap = cell, row = r - 1, column = c - 1 }
        end
    end
    frame.Set = function(self, other)
        if other == self.name or not Has(other, self.skin) then
            return
        end
        self.name = other
        for _, cell in self.cells do
            cell.bitmap:SetTexture(Path(self.skin, other, cell.row, cell.column))
        end
    end
    frame.Show = function(self, shown)
        for _, cell in self.cells do
            if shown then cell.bitmap:Show() else cell.bitmap:Hide() end
        end
    end
    frame.Destroy = function(self)
        for _, cell in self.cells do
            cell.bitmap:Destroy()
        end
        self.cells = {}
    end
    return frame
end
