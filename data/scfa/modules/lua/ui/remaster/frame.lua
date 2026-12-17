-- Panels of the engine's interface drawn at any size from pieces tools/ui-textures cuts from the design: fixed
-- corners and stretched strips laid around a control (framespec.lua and textures/ui/remaster/<faction>/frames/ in
-- scfa-ui.nx2). Without the archive Attach returns nil, and the caller draws its plain look.

local Bitmap = import('/lua/maui/bitmap.lua').Bitmap
local LayoutHelpers = import('/lua/maui/layouthelpers.lua')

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

--- Whether the pieces of frame `name` are there.
function Has(name, skin)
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

--- Lays frame `name` around `control`, `depth` above it (negative: below its other children). Returns the frame
--- (:Set(name) swaps to another frame with the same cuts, :Destroy()), or nil without its pieces.
function Attach(control, name, skin, depth)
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
