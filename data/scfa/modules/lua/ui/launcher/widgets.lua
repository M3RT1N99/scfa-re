-- The launcher's shared pieces, used by its screens and by the lobby screen: maps on this computer and their
-- pictures, a modal panel, a list that has controls only for the rows on screen, a thin scroll mark and a dropdown.

local UIUtil = import('/lua/ui/uiutil.lua')
local LayoutHelpers = import('/lua/maui/layouthelpers.lua')
local Bitmap = import('/lua/maui/bitmap.lua').Bitmap
local Group = import('/lua/maui/group.lua').Group
local Prefs = import('/lua/user/prefs.lua')
local Theme = import('/scfa/modules/lua/ui/launcher/theme.lua')
local C = Theme.Colors
local Scale = Theme.Scale

-- ModIcon's answer per mod table (false for none): a list asks again on every paint, and each answer is a disk lookup.
local modIcons = setmetatable({}, { __mode = 'k' })

--- A mod's picture: its mod_info icon when the file exists, else icon.png in its folder, else nil.
function ModIcon(mod)
    if not mod then
        return nil
    end
    local known = modIcons[mod]
    if known == nil then
        known = false
        local path = mod.icon
        if type(path) == 'string' and path ~= '' and DiskGetFileInfo(path) then
            known = path
        elseif mod.location and DiskGetFileInfo(mod.location .. '/icon.png') then
            known = mod.location .. '/icon.png'
        end
        modIcons[mod] = known
    end
    return known or nil
end

-- Recycled rows must clear the previous picture even when the next mod has no icon.
function Thumbnail(parent, size, left, top)
    local image = Bitmap(parent)
    image:DisableHitTest()
    LayoutHelpers.SetDimensions(image, size, size)
    image.Left:Set(left)
    if top then
        image.Top:Set(top)
    else
        LayoutHelpers.AtVerticalCenterIn(image, parent)
    end
    image.Depth:Set(function() return parent.Depth() + 2 end)
    function image:ShowPath(path)
        if path and self.path ~= path then
            self:SetTexture(path)
        end
        self.path = path
        Theme.SetVisible(self, path ~= nil)
    end
    return image
end

-- Maps on this computer: the scenario of a map folder, or false.
local scenarios = {}
function LocalScenario(map)
    if not map or map == '' then
        return false
    end
    local key = string.lower(map)
    if scenarios[key] == nil then
        local path = '/maps/' .. key .. '/' .. key .. '_scenario.lua'
        if not DiskGetFileInfo(path) then
            -- A vault map keeps its version only in the folder's name (scca_coop_e01.v0021/SCCA_Coop_E01_scenario.lua):
            -- the scenario named after the folder without it, else the folder's only one.
            local base = string.gsub(key, '%.v%d+$', '')
            local files = DiskFindFiles('/maps/' .. key, '*_scenario.lua') or {}
            path = nil
            for _, file in files do
                if string.lower(file) == '/maps/' .. key .. '/' .. base .. '_scenario.lua' then
                    path = file
                    break
                end
            end
            if not path and table.getn(files) == 1 then
                path = files[1]
            end
        end
        local found = false
        if path and DiskGetFileInfo(path) then
            local ok, scenario = pcall(import('/lua/ui/maputil.lua').LoadScenario, path)
            found = ok and scenario or false
        end
        scenarios[key] = found
    end
    return scenarios[key]
end

--- Forgets what LocalScenario found for a map's folder (a map just downloaded or removed).
function ForgetScenario(map)
    if map then
        scenarios[string.lower(map)] = nil
    end
end

function MapTitle(map)
    local scenario = LocalScenario(map)
    if scenario and scenario.name then
        return LOC(scenario.name)
    end
    return map or ''
end

local mapPictures = setmetatable({}, { __mode = 'k' }) -- frames with a map picture (tests; pieces in frame.pictureParts)

--- How many map pictures' pieces draw although their page (an ancestor) is hidden, and how many pictures there are
--- (tests: a picture that came in after its page was left must not draw over the page shown).
function StrayMapPictures()
    local stray, total = 0, 0
    for frame in mapPictures do
        local alive = pcall(frame.IsHidden, frame)
        if alive then
            total = total + 1
            for _, piece in frame.pictureParts do
                if not piece:IsHidden() then
                    local parent = piece:GetParent()
                    while parent do
                        if parent:IsHidden() then
                            stray = stray + 1
                            break
                        end
                        parent = parent:GetParent()
                    end
                end
            end
        end
    end
    return stray, total
end

--- A map's picture in `frame` (a panel): the map's own preview when it's on this computer, else FAF's preview of it
--- (mappreviews.lua; a bar runs along the frame while it downloads), else a map icon.
function MapPicture(frame)
    local MapPreview = import('/lua/ui/controls/mappreview.lua').MapPreview
    local MapPreviews = import('/scfa/modules/lua/ui/launcher/mappreviews.lua')
    local picture = MapPreview(frame)
    LayoutHelpers.FillParentFixedBorder(picture, frame, 1)
    picture:DisableHitTest()
    picture.Depth:Set(function() return frame.Depth() + 1 end)
    local remote = Bitmap(frame)
    LayoutHelpers.FillParentFixedBorder(remote, frame, 1)
    remote:DisableHitTest()
    remote.Depth:Set(function() return frame.Depth() + 1 end)
    -- While FAF's preview is on its way, this follows the downloads and paints the frame again when one came.
    remote.OnFrame = function(self, delta)
        MapPreviews.Poll()
        if frame.remoteWaiting and frame.generation ~= MapPreviews.Generation() then
            frame:SetMap(frame.map)
        end
    end
    local placeholder = Theme.Icon(frame, 'maps', 28, C.subtle, 1.5)
    LayoutHelpers.AtCenterIn(placeholder, frame)
    placeholder.Depth:Set(function() return frame.Depth() + 1 end)
    local bar -- the loading bar (below)
    -- The texture loads when the map changes; which of the two shows is set every time, as a Show on an ancestor
    -- shows both.
    frame.SetMap = function(self, map)
        local generation = MapPreviews.Generation()
        if self.map ~= map or (self.remoteWaiting and self.generation ~= generation) then
            local changed = self.map ~= map
            self.map = map
            self.generation = generation
            local scenario = LocalScenario(map)
            local shown = false
            if scenario then
                shown = (scenario.preview and scenario.preview ~= '' and picture:SetTexture(scenario.preview)) or false
                if not shown and scenario.map then
                    shown = picture:SetTextureFromMap(scenario.map) or false
                end
            end
            self.shown = shown and true or false
            -- Not on this computer: FAF's preview of it, by its folder name.
            local remoteShown, waiting, later = false, false, false
            if not self.shown and map and map ~= '' then
                local path
                path, waiting, later = MapPreviews.Get(map)
                if path then
                    if self.remotePath ~= path then
                        self.remotePath = path
                        remote:SetTexture(path)
                    end
                    remoteShown = true
                end
            end
            self.remoteShown = remoteShown
            -- Waiting: while it downloads (with the loading bar), or for a failed download's next try (without).
            self.remoteWaiting = (waiting or later) and true or false
            remote:SetNeedsFrameUpdate(self.remoteWaiting)
            -- The page's own SetLoading (its own thumbnails) comes after SetMap and wins; a new map starts clean.
            if changed or not waiting then
                self:SetLoading(waiting and true or false)
            end
        end
        Theme.SetVisible(picture, self.shown)
        Theme.SetVisible(remote, self.remoteShown and true or false)
        Theme.SetVisible(placeholder, not self.shown and not self.remoteShown)
        Theme.SetVisible(bar, self.loading and self.barMoving and true or false)
    end
    -- While a picture is on its way (SetLoading(true), set with every paint like SetMap): a short bar runs along the
    -- frame's bottom edge and the map icon breathes; with Reduce motion only the icon dims.
    local Anim = import('/scfa/modules/lua/ui/launcher/anim.lua')
    bar = Theme.Rect(frame, C.accent)
    bar.Bottom:Set(function() return frame.Bottom() - Scale(1) end)
    bar.Height:Set(Scale(2))
    bar.Left:Set(frame.Left)
    bar.Right:Set(frame.Left)
    bar.Width:Set(function() return bar.Right() - bar.Left() end)
    bar.Depth:Set(function() return frame.Depth() + 6 end)
    bar:DisableHitTest()
    bar.phase = 0
    bar.OnFrame = function(self, delta)
        self.phase = math.mod(self.phase + delta / 1.2, 1)
        local width = frame.Width()
        local span = math.floor(width * 0.4)
        local x = -span + (width + span) * Anim.Ease.inOut(self.phase)
        local left = frame.Left() + math.max(1, math.floor(x))
        local right = frame.Left() + math.min(width - 1, math.floor(x + span))
        self.Left:Set(left)
        self.Right:Set(math.max(left, right))
        placeholder:SetAlpha(0.45 + 0.35 * math.sin(self.phase * 6.2832), false)
    end
    frame.SetLoading = function(self, loading)
        loading = loading and not self.shown and not self.remoteShown and true or false
        local moving = loading and not Anim.ReduceMotion()
        if self.loading ~= loading or self.barMoving ~= moving then
            self.loading = loading
            self.barMoving = moving
            bar:SetNeedsFrameUpdate(moving)
            placeholder:SetAlpha(loading and 0.5 or 1, false)
        end
        Theme.SetVisible(bar, moving)
    end
    frame.pictureParts = { picture, remote, placeholder, bar }
    mapPictures[frame] = true
    return picture
end

--- Tabs along a page's heading: {key, label} each; onPick(key). :Set(chosen, counts) marks one and writes counts.
function Tabs(parent, entries, onPick)
    local tabs = Group(parent)
    tabs:DisableHitTest()
    LayoutHelpers.SetHeight(tabs, Theme.Low() and 36 or 40)
    tabs.items = {}
    for i, entry in entries do
        local key = entry[1]
        local tab = Group(tabs)
        tab.label = Theme.Text(tab, string.upper(entry[2]), 13, C.muted, true)
        tab.count = Theme.Text(tab, '', 11, C.subtle, true)
        LayoutHelpers.AtLeftIn(tab.label, tab, 0)
        LayoutHelpers.AtVerticalCenterIn(tab.label, tab)
        tab.count.Left:Set(function() return tab.label.Right() + Scale(8) end)
        LayoutHelpers.AtVerticalCenterIn(tab.count, tab)
        -- The tab ends where its text ends: at the label, or at the count when there is one (Set re-points it), so the
        -- underline sits under the text and not under the count's empty slot.
        tab.Width:Set(function() return tab.label.Right() - tab.Left() end)
        tab.Top:Set(tabs.Top)
        tab.Bottom:Set(tabs.Bottom)
        tab.Height:Set(function() return tab.Bottom() - tab.Top() end)
        if i == 1 then
            tab.Left:Set(tabs.Left)
        else
            local before = tabs.items[i - 1]
            tab.Left:Set(function() return before.Right() + Scale(28) end)
        end
        tab.underline = Theme.Rect(tab, C.accent)
        tab.underline.Left:Set(tab.Left)
        tab.underline.Right:Set(tab.Right)
        tab.underline.Bottom:Set(tab.Bottom)
        tab.underline.Height:Set(Scale(2))
        tab.underline.Width:Set(function() return tab.underline.Right() - tab.underline.Left() end)
        tab.underline:DisableHitTest()
        tab.key = key
        Theme.HitArea(tab, function(self, event)
            if event.Type == 'MouseEnter' then
                tab.over = true
                tabs:Paint()
            elseif event.Type == 'MouseExit' then
                tab.over = false
                tabs:Paint()
            elseif event.Type == 'ButtonPress' and event.Modifiers.Left then
                Theme.ClickSound()
                onPick(key)
                return true
            end
            return false
        end)
        tabs.items[i] = tab
    end
    -- One underline for the strip, sliding from the tab left to the tab chosen (anim.lua); each tab's own stays hidden.
    local slider = Theme.Rect(tabs, C.accent)
    slider.Bottom:Set(tabs.Bottom)
    slider.Height:Set(Scale(2))
    slider.Left:Set(tabs.Left)
    slider.Right:Set(tabs.Left)
    slider.Width:Set(function() return slider.Right() - slider.Left() end)
    slider:DisableHitTest()
    tabs.slider = slider
    tabs.Paint = function(self)
        local chosenTab = nil
        for _, tab in self.items do
            local chosen = tab.key == self.chosen
            Theme.SetColor(tab.label, chosen and C.accent or (tab.over and C.text or C.muted))
            Theme.SetVisible(tab.underline, false)
            if chosen then
                chosenTab = tab
            end
        end
        Theme.SetVisible(slider, chosenTab ~= nil and not self:IsHidden())
        if chosenTab and chosenTab ~= self.sliderOn then
            local from, to = self.sliderOn, chosenTab
            self.sliderOn = to
            local function Rest()
                slider.Left:Set(to.Left)
                slider.Right:Set(to.Right)
            end
            if from then
                local fromLeft, fromRight = from.Left(), from.Right()
                import('/scfa/modules/lua/ui/launcher/anim.lua').Run(slider, 0.22, function(t)
                    local left = math.floor(fromLeft + (to.Left() - fromLeft) * t)
                    local right = math.floor(fromRight + (to.Right() - fromRight) * t)
                    slider.Left:Set(left)
                    slider.Right:Set(right)
                end, Rest)
            else
                Rest()
            end
        end
    end
    tabs.Set = function(self, chosen, counts)
        self.chosen = chosen
        for _, tab in self.items do
            local count = counts[tab.key] and tostring(counts[tab.key]) or ''
            Theme.SetText(tab.count, count)
            local this = tab
            if count ~= '' then
                tab.Width:Set(function() return this.count.Right() - this.Left() end)
            else
                tab.Width:Set(function() return this.label.Right() - this.Left() end)
            end
        end
        self:Paint()
    end
    return tabs
end

--- A page's heading: its name, the page's own tabs after it and a line under both. Returns where the page goes on
--- below (`gap` units under the line, 16 by default), for a Top to take, and the name's control. In a low window
--- (Theme.Low) the top bar and `strip`, the strip of pages this one is on (nil: it is on none), say the name: the tabs
--- stand in the strip's row after the strip's own, or start the page.
function Heading(page, name, tabs, strip, gap)
    local low = Theme.Low()
    local title = nil
    tabs.Right:Set(page.Right)
    if low and strip then
        local split = Theme.Rect(page, C.lineStrong)
        local last = strip.tabs.items[table.getn(strip.tabs.items)]
        split.Left:Set(function() return last.Right() + Scale(20) end)
        split.Width:Set(1)
        split.Height:Set(Scale(16))
        LayoutHelpers.AtVerticalCenterIn(split, strip)
        split:DisableHitTest()
        tabs.Left:Set(function() return split.Right() + Scale(20) end)
        tabs.Top:Set(strip.Top)
        return page.Top, title
    end
    LayoutHelpers.AtLeftTopIn(tabs, page, 0, 0)
    if not low then
        title = Theme.Title(page, name, 24)
        LayoutHelpers.AtLeftTopIn(title, page, 0, 6)
        tabs.Left:Set(function() return title.Right() + Scale(40) end)
    end
    local divider = Theme.Rect(page, C.line)
    divider.Left:Set(page.Left)
    divider.Right:Set(page.Right)
    divider.Top:Set(tabs.Bottom)
    divider.Height:Set(1)
    divider.Width:Set(function() return divider.Right() - divider.Left() end)
    divider:DisableHitTest()
    return function() return divider.Bottom() + Scale(low and 8 or gap or 16) end, title
end

--- A page's list and its details under the row of `over` (a control): returns the group for the list, on the left, and
--- the panel with the chosen one's details, `width` units wide, on the right. In a low window the panel starts at the
--- page's top (`top`, Heading's), beside that row, unless the row needs the page's whole width (opts.across).
--- opts.under: from the row to the two (18 units), opts.between: from one to the other (24), opts.foot: the list ends
--- this far above the page's bottom (0); in a low window under and between are small.
function ListAndDetails(page, top, over, width, opts)
    opts = opts or {}
    local low = Theme.Low()
    local detail = Theme.Panel(page, C.panel, C.line)
    Theme.Brackets(detail, C.accent)
    local function Under()
        return over.Bottom() + Scale(low and 8 or opts.under or 18)
    end
    detail.Right:Set(page.Right)
    detail.Top:Set(low and not opts.across and top or Under)
    detail.Bottom:Set(page.Bottom)
    LayoutHelpers.SetWidth(detail, width)
    detail.Left:Set(function() return detail.Right() - detail.Width() end)
    detail.Height:Set(function() return detail.Bottom() - detail.Top() end)
    local area = Group(page)
    area.Left:Set(page.Left)
    area.Right:Set(function() return detail.Left() - Scale(low and 12 or opts.between or 24) end)
    area.Top:Set(Under)
    area.Bottom:Set(function() return page.Bottom() - Scale(opts.foot or 0) end)
    Theme.SizeFromEdges(area)
    return area, detail
end

--- A scrolling document: blocks of text, each {style, text} with style 'h1', 'h2', 'h3', 'bullet', 'text' or 'gap',
--- wrapped to the view's width and drawn with controls only for the lines on screen. :SetBlocks(blocks) shows a
--- document from its top; the mouse wheel scrolls it.
local kTextStyles = {
    h1 = { size = 20, color = C.text, bold = true, gapAfter = 6 },
    h2 = { size = 15, color = C.accent, bold = true, gapBefore = 8, gapAfter = 2 },
    h3 = { size = 13, color = C.text, bold = true, gapBefore = 4 },
    text = { size = 13, color = C.muted },
    bullet = { size = 13, color = C.muted, indent = 18 },
    bullet2 = { size = 13, color = C.muted, indent = 36 },
    gap = { size = 6 },
    -- The Chat page's lines: others', one's own, and what happened (joined, a notice).
    chat = { size = 13, color = C.text },
    chatSelf = { size = 13, color = C.accent },
    chatEvent = { size = 12, color = C.subtle },
}
local kUnitIcon = 48 -- a 'units' block's icons, as large as the build bar's
local kHeadHeight = 76 -- a unit card's head
local kStatHeight = 28 -- a stat row, in a card or on its own
local kUnitCell = 84 -- an icon and the room for its name under it
function TextView(parent)
    local view = Group(parent, 'launcher text')
    view.blocks = {}
    view.lines = {}
    view.top = 1
    view.rows = {}
    view.wrappedFor = -1
    local probes = {}
    local function Probe(style)
        if not probes[style] then
            local spec = kTextStyles[style]
            local probe = Theme.Text(view, '', spec.size, spec.color, spec.bold)
            probe.Left:Set(view.Left)
            probe.Top:Set(view.Top)
            Theme.SetVisible(probe, false)
            probes[style] = probe
        end
        return probes[style]
    end
    local WrapText = import('/lua/maui/text.lua').WrapText
    --- The blocks as lines of the view's width: {style, text, height, indent, mark}.
    function view:Wrap()
        local width = self.Right() - self.Left() - Scale(14)
        self.wrappedFor = width
        local lines = {}
        for _, block in self.blocks do
            local spec = kTextStyles[block.style] or kTextStyles.text
            if spec.gapBefore then
                table.insert(lines, { style = 'gap', text = '', height = Scale(spec.gapBefore) })
            end
            if block.style == 'gap' then
                table.insert(lines, { style = 'gap', text = '', height = Scale(spec.size) })
            elseif block.style == 'unitHead' then
                -- A unit's card head: its icon, name and kind, and the card's action (view.onAction).
                local count = table.getn(block.stats or {})
                table.insert(lines, { style = 'unitHead', text = '', head = block, indent = Scale(block.indent or 0),
                    height = Scale(kHeadHeight + count * kStatHeight + (count > 0 and 10 or 0) + 12) })
            elseif block.style == 'stat' then
                -- A stat a version changed: name, before, after and by how much, in columns.
                table.insert(lines, { style = 'stat', text = '', stat = block, indent = Scale(block.indent or 0),
                    height = Scale(28) })
            elseif block.style == 'units' then
                -- Units as the build bar shows them, as many to a line as fit: {id, name, icon} each.
                local indent = Scale(block.indent or 18)
                local perLine = math.max(1, math.floor((width - indent) / Scale(kUnitCell)))
                local count = table.getn(block.units or {})
                for first = 1, count, perLine do
                    local units = {}
                    for i = first, math.min(count, first + perLine - 1) do
                        table.insert(units, block.units[i])
                    end
                    table.insert(lines, { style = 'units', text = '', units = units, indent = indent,
                        height = Scale(kUnitIcon + 26) })
                end
            else
                local indent = Scale(spec.indent or 0)
                local probe = Probe(block.style)
                local wrapped = WrapText(block.text, math.max(Scale(60), width - indent), function(piece)
                    return probe:GetStringAdvance(piece)
                end)
                for i, text in wrapped do
                    table.insert(lines, { style = block.style, text = text, height = Scale(spec.size + 6), indent = indent,
                        mark = (block.style == 'bullet' or block.style == 'bullet2') and i == 1,
                        markAt = indent - Scale(14) })
                end
                if spec.gapAfter then
                    table.insert(lines, { style = 'gap', text = '', height = Scale(spec.gapAfter) })
                end
            end
        end
        self.lines = lines
    end
    function view:SetBlocks(blocks)
        self.blocks = blocks or {}
        self.top = 1
        self.wrappedFor = -1
        self:Paint()
    end
    local function Row(index)
        local row = view.rows[index]
        if not row then
            row = {}
            for style, spec in kTextStyles do
                if style ~= 'gap' and style ~= 'units' and style ~= 'unitHead' and style ~= 'stat' then
                    local text = Theme.Text(view, '', spec.size, spec.color, spec.bold)
                    text.Left:Set(view.Left)
                    text.Top:Set(view.Top)
                    row[style] = text
                end
            end
            row.dot = Theme.Text(view, '-', 13, C.subtle)
            row.dot.Left:Set(view.Left)
            row.dot.Top:Set(view.Top)
            view.rows[index] = row
        end
        return row
    end
    -- A line's unit icons and names, kept apart from its texts (Paint hides every text of a row by walking it).
    view.iconRows = {}
    local function Icons(index, count)
        local pool = view.iconRows[index]
        if not pool then
            pool = {}
            view.iconRows[index] = pool
        end
        for i = table.getn(pool) + 1, count do
            local cell = {}
            cell.frame = Theme.Panel(view, 'ff08121a', C.line)
            LayoutHelpers.SetDimensions(cell.frame, kUnitIcon + 2, kUnitIcon + 2)
            cell.frame.Left:Set(view.Left)
            cell.frame.Top:Set(view.Top)
            cell.icon = Bitmap(cell.frame)
            cell.icon:DisableHitTest()
            LayoutHelpers.FillParentFixedBorder(cell.icon, cell.frame, 1)
            cell.icon.Depth:Set(function() return cell.frame.Depth() + 2 end)
            cell.name = Theme.Cell(view, 11, C.muted)
            pool[i] = cell
        end
        return pool
    end
    local function HideIcons(index, from)
        for i, cell in (view.iconRows[index] or {}) do
            if i >= from then
                Theme.SetVisible(cell.frame, false)
                Theme.SetVisible(cell.name, false)
            end
        end
    end
    -- Card pieces: a unit's head (icon, name, kind, action button) and a stat row (name, before, after, change).
    view.headRows = {}
    view.statRows = {}
    -- A stat row's pieces under `parent`: name, before, ">", after, and the change as a tag.
    local function StatPieces(parent)
        local row = {}
        row.label = Theme.Cell(parent, 13, C.muted)
        row.old = Theme.Text(parent, '', 13, C.subtle)
        row.arrow = Theme.Text(parent, '>', 13, C.subtle)
        row.new = Theme.Text(parent, '', 13, C.text, true)
        row.change = Theme.Tag(parent, '', C.accent)
        for _, control in { row.label, row.old, row.arrow, row.new, row.change } do
            control.Depth:Set(function() return parent.Depth() + 4 end)
        end
        return row
    end
    --- Puts a stat in its row: columns from `left()`, its line at `top()`.
    local function PlaceStat(row, stat, left, top)
        local y = function() return top() + Scale(5) end
        row.label.Left:Set(left)
        row.label.Right:Set(function() return left() + Scale(210) end)
        row.label.Top:Set(y)
        row.old.Right:Set(function() return left() + Scale(280) end)
        row.old.Top:Set(y)
        row.arrow.Left:Set(function() return left() + Scale(290) end)
        row.arrow.Top:Set(y)
        row.new.Left:Set(function() return left() + Scale(306) end)
        row.new.Top:Set(y)
        row.change.Left:Set(function() return left() + Scale(376) end)
        row.change.Top:Set(y)
        Theme.SetText(row.label, stat.label)
        Theme.SetText(row.old, stat.oldText or tostring(stat.old))
        Theme.SetText(row.new, (stat.newText or tostring(stat.new)) .. (stat.unit or ''))
        local tag = ''
        if stat.old ~= 0 then
            local share = math.floor((stat.new - stat.old) * 1000 / math.abs(stat.old) + 0.5) / 10
            tag = (share > 0 and '+' or '') .. share .. '%'
        else
            tag = stat.new > 0 and 'new' or ''
        end
        row.change:SetTag(tag, stat.new > stat.old and C.accent or C.warn)
        for _, control in { row.label, row.old, row.arrow, row.new } do
            Theme.SetVisible(control, true)
        end
        Theme.SetVisible(row.change, tag ~= '')
    end
    local function HideStatPieces(row)
        for _, control in { row.label, row.old, row.arrow, row.new, row.change } do
            Theme.SetVisible(control, false)
        end
    end
    -- A unit's card: the head (icon, name, kind, the action button) and, under a line, the unit's own stat table.
    local function Head(index, line, top)
        local head = view.headRows[index]
        if not head then
            head = { stats = {} }
            head.back = Theme.Panel(view, 'ff0d1c27', C.line)
            head.accent = Theme.Rect(head.back, C.accent)
            head.accent:DisableHitTest()
            head.accent.Left:Set(head.back.Left)
            head.accent.Top:Set(head.back.Top)
            head.accent.Bottom:Set(head.back.Bottom)
            head.accent.Width:Set(Scale(3))
            head.frame = Theme.Panel(head.back, 'ff08121a', C.line)
            LayoutHelpers.SetDimensions(head.frame, 56, 56)
            LayoutHelpers.AtLeftTopIn(head.frame, head.back, 12, 10)
            head.icon = Bitmap(head.frame)
            head.icon:DisableHitTest()
            LayoutHelpers.FillParentFixedBorder(head.icon, head.frame, 1)
            head.icon.Depth:Set(function() return head.frame.Depth() + 2 end)
            head.name = Theme.Text(head.back, '', 17, C.text, true)
            head.name.Left:Set(function() return head.frame.Right() + Scale(14) end)
            head.name.Top:Set(function() return head.back.Top() + Scale(12) end)
            head.kind = Theme.Cell(head.back, 12, C.muted)
            head.kind.Left:Set(head.name.Left)
            head.kind.Top:Set(function() return head.back.Top() + Scale(38) end)
            head.button = Theme.Button(head.back, 'Preview in game', function()
                if head.line and view.onAction then
                    view.onAction('preview', head.line.head)
                end
            end, 'secondary', { width = 180, icon = 'play', height = 32 })
            head.button.Right:Set(function() return head.back.Right() - Scale(12) end)
            head.button.Top:Set(function() return head.back.Top() + Scale((kHeadHeight - 32) / 2) end)
            head.divider = Theme.Rect(head.back, C.line)
            head.divider:DisableHitTest()
            head.divider.Left:Set(function() return head.back.Left() + Scale(12) end)
            head.divider.Right:Set(function() return head.back.Right() - Scale(12) end)
            head.divider.Top:Set(function() return head.back.Top() + Scale(kHeadHeight) end)
            head.divider.Height:Set(1)
            head.divider.Width:Set(function() return head.divider.Right() - head.divider.Left() end)
            view.headRows[index] = head
        end
        head.line = line
        local data = line.head
        local stats = data.stats or {}
        local count = table.getn(stats)
        local indent = line.indent or 0
        head.back.Left:Set(function() return view.Left() + indent end)
        head.back.Right:Set(function() return view.Right() - Scale(14) end)
        head.back.Top:Set(function() return view.Top() + top + Scale(4) end)
        head.back.Height:Set(Scale(kHeadHeight + count * kStatHeight + (count > 0 and 10 or 0)))
        head.back.Width:Set(function() return head.back.Right() - head.back.Left() end)
        if data.icon and head.shownIcon ~= data.icon then
            head.shownIcon = data.icon
            head.icon:SetTexture(data.icon)
        end
        Theme.SetText(head.name, data.name or '')
        Theme.SetText(head.kind, data.kind or '')
        head.accent:SetSolidColor(data.color or C.accent)
        Theme.SetVisible(head.back, true)
        local withButton = view.onAction ~= nil and data.preview ~= false
        Theme.SetVisible(head.button, withButton)
        head.kind.Right:Set(function() return head.back.Right() - Scale(withButton and 200 or 16) end)
        Theme.SetVisible(head.divider, count > 0)
        -- The unit's stats in its card, lined up under its name.
        for i, stat in stats do
            local row = head.stats[i]
            if not row then
                row = StatPieces(head.back)
                head.stats[i] = row
            end
            local offset = kHeadHeight + 4 + (i - 1) * kStatHeight
            PlaceStat(row, stat, function() return head.name.Left() end,
                function() return head.back.Top() + Scale(offset) end)
        end
        for i = count + 1, table.getn(head.stats) do
            HideStatPieces(head.stats[i])
        end
    end
    local function HideHead(index)
        if view.headRows[index] then
            Theme.SetVisible(view.headRows[index].back, false)
        end
    end
    -- A stat row of no unit's card (a stat line under a note naming several units).
    local function Stat(index, line, top)
        local row = view.statRows[index]
        if not row then
            row = StatPieces(view)
            view.statRows[index] = row
        end
        local indent = line.indent or 0
        PlaceStat(row, line.stat, function() return view.Left() + indent end, function() return view.Top() + top end)
    end
    local function HideStat(index)
        if view.statRows[index] then
            HideStatPieces(view.statRows[index])
        end
    end
    function view:Paint()
        if self.wrappedFor ~= self.Right() - self.Left() - Scale(14) then
            self:Wrap()
        end
        local y = 0
        local height = self.Bottom() - self.Top()
        local used = 0
        local index = self.top
        while index <= table.getn(self.lines) do
            local line = self.lines[index]
            if y + line.height > height then
                break
            end
            used = used + 1
            local row = Row(used)
            local top = y
            for style, text in row do
                if style ~= 'dot' then
                    if style == line.style then
                        Theme.SetText(text, line.text)
                        local indent = line.indent or 0
                        text.Left:Set(function() return view.Left() + indent end)
                        text.Top:Set(function() return view.Top() + top end)
                        Theme.SetVisible(text, true)
                    else
                        Theme.SetVisible(text, false)
                    end
                end
            end
            Theme.SetVisible(row.dot, line.mark and true or false)
            if line.style == 'unitHead' then
                Head(used, line, top)
            else
                HideHead(used)
            end
            if line.style == 'stat' then
                Stat(used, line, top)
            else
                HideStat(used)
            end
            if line.style == 'units' then
                local pool = Icons(used, table.getn(line.units))
                for i, unit in line.units do
                    local cell = pool[i]
                    local left = (line.indent or 0) + Scale((i - 1) * kUnitCell)
                    cell.frame.Left:Set(function() return view.Left() + left end)
                    cell.frame.Top:Set(function() return view.Top() + top + Scale(2) end)
                    if cell.shownIcon ~= unit.icon then
                        cell.shownIcon = unit.icon
                        cell.icon:SetTexture(unit.icon)
                    end
                    Theme.SetText(cell.name, unit.name)
                    -- The name under the icon, centred on it when it fits, else cut to the cell.
                    local nameWidth = cell.name:GetStringAdvance(unit.name)
                    local room = Scale(kUnitCell - 8)
                    cell.name.Left:Set(function()
                        return cell.frame.Left() + math.floor((cell.frame.Width() - math.min(nameWidth, room)) / 2)
                    end)
                    cell.name.Right:Set(function() return cell.name.Left() + room end)
                    cell.name.Top:Set(function() return cell.frame.Bottom() + Scale(3) end)
                    Theme.SetVisible(cell.frame, true)
                    Theme.SetVisible(cell.name, true)
                end
                HideIcons(used, table.getn(line.units) + 1)
            else
                HideIcons(used, 1)
            end
            if line.mark then
                local markAt = line.markAt or Scale(4)
                row.dot.Left:Set(function() return view.Left() + markAt end)
                row.dot.Top:Set(function() return view.Top() + top end)
            end
            y = y + line.height
            index = index + 1
        end
        for i = used + 1, table.getn(self.rows) do
            for _, text in self.rows[i] do
                Theme.SetVisible(text, false)
            end
            HideIcons(i, 1)
            HideHead(i)
            HideStat(i)
        end
        self.shownLines = used
        if self.mark then
            self.mark:Update()
        end
    end
    function view:Scrolled()
        return self.top, self.shownLines or 0, table.getn(self.lines)
    end
    view.mark = ScrollMark(view, view)
    -- Groups take no events: the wheel goes to a transparent area over the text.
    Theme.HitArea(view, function(self, event)
        if event.Type == 'WheelRotation' then
            local step = event.WheelRotation > 0 and -3 or 3
            view.top = math.max(1, math.min(view.top + step, math.max(1, table.getn(view.lines) - (view.shownLines or 1) + 1)))
            view:Paint()
            return true
        end
        return false
    end)
    return view
end

--- A country's flag as FAF ships them (/countries/<code>.dds, lower case), or nil for none (or FAF's "world").
function FlagPath(country)
    if country and country ~= '' and string.lower(country) ~= 'world' then
        local path = UIUtil.UIFile('/countries/' .. string.lower(country) .. '.dds')
        if DiskGetFileInfo(path) then
            return path
        end
    end
    return nil
end

--- What FAF's lobby told us about a player (FafOnline_Player: country, clan, ratings), or an empty table.
function PlayerFacts(login)
    if login and login ~= '' and rawget(_G, 'FafOnline_Player') then
        return FafOnline_Player(login) or {}
    end
    return {}
end

--- A player as the launcher shows one everywhere: flag, [clan] and name, the name clickable (onClick(login)) when
--- given. :Set{login=, country=, clan=, color=} (country and clan from FAF's lobby when not given); :Width() follows.
function PlayerTag(parent, size, onClick)
    local tag = Group(parent)
    tag:DisableHitTest()
    tag.flag = Bitmap(tag)
    tag.flag:DisableHitTest()
    LayoutHelpers.SetDimensions(tag.flag, 20, 14)
    LayoutHelpers.AtLeftIn(tag.flag, tag, 0)
    LayoutHelpers.AtVerticalCenterIn(tag.flag, tag)
    tag.clan = Theme.Text(tag, '', size or 13, C.accent)
    LayoutHelpers.AtVerticalCenterIn(tag.clan, tag)
    tag.name = Theme.Text(tag, '', size or 13, C.text)
    LayoutHelpers.AtVerticalCenterIn(tag.name, tag)
    -- Placed from the start (no flag, no clan) so a tag a list makes before its first :Set has edges to draw with.
    tag.clan.Left:Set(tag.Left)
    tag.name.Left:Set(function() return tag.clan.Right() end)
    LayoutHelpers.SetHeight(tag, (size or 13) + 8)
    tag.Width:Set(function() return tag.name.Right() - tag.Left() end)
    tag.Set = function(self, player)
        player = player or {}
        local facts = (player.country == nil or player.clan == nil) and PlayerFacts(player.login) or {}
        local flag = FlagPath(player.country or facts.country)
        local clan = player.clan or facts.clan or ''
        self.login = player.login
        self.color = player.color or C.text
        if flag then
            self.flag:SetTexture(flag)
            LayoutHelpers.SetDimensions(self.flag, 20, 14)
        end
        Theme.SetVisible(self.flag, flag ~= nil)
        Theme.SetText(self.clan, clan ~= '' and ('[' .. clan .. ']') or '')
        self.clan.Left:Set(function() return self.Left() + (flag and Scale(26) or 0) end)
        self.name.Left:Set(function() return self.clan.Right() + (clan ~= '' and Scale(5) or 0) end)
        Theme.SetText(self.name, player.login or '')
        Theme.SetColor(self.name, self.color)
    end
    if onClick then
        local area = Theme.HitArea(tag, function(self, event)
            if not tag.login or tag.login == '' then
                return false
            end
            if event.Type == 'MouseEnter' then
                Theme.SetColor(tag.name, C.accent)
            elseif event.Type == 'MouseExit' then
                Theme.SetColor(tag.name, tag.color)
            elseif event.Type == 'ButtonPress' and event.Modifiers.Left then
                Theme.ClickSound()
                onClick(tag.login)
                return true
            end
            return false
        end)
        area.Width:Set(tag.Width)
    end
    return tag
end

-- What is open over the page now, the newest last: the covers of dialogs (Modal, with their panel) and of lists
-- (Dropdown).
local covers = {}

--- Those still there: one that went with its screen drops out here.
local function OpenCovers()
    for i = table.getn(covers), 1, -1 do
        if IsDestroyed(covers[i]) then
            table.remove(covers, i)
        end
    end
    return covers
end

--- How many Modal dialogs are open, for "is the player busy in a dialog".
function OpenModals()
    local count = 0
    for _, cover in OpenCovers() do
        if cover.panel then
            count = count + 1
        end
    end
    return count
end

--- Closes the newest open dialog or list, through its cover's Close where it has one, and says whether there was one:
--- what Esc does, and Back on a phone, before anything the screen under it makes of them (uimain.lua).
function CloseNewest()
    local open = OpenCovers()
    local cover = open[table.getn(open)]
    if not cover then
        return false
    end
    if cover.Close then
        cover:Close()
    else
        cover:Destroy()
    end
    return true
end

--- What the open dialogs cover, in pixels: left, top, right and bottom of each in one list; the whole screen for a
--- dimmed one, the panel for one made with opts.see.
function ModalBoxes()
    local boxes = {}
    local frame = GetFrame(0)
    for _, cover in OpenCovers() do
        if cover.panel then
            local box = cover.see and not IsDestroyed(cover.panel) and cover.panel or frame
            table.insert(boxes, box.Left())
            table.insert(boxes, box.Top())
            table.insert(boxes, box.Right())
            table.insert(boxes, box.Bottom())
        end
    end
    return boxes
end

--- A dimmed cover over the whole screen that takes every click, with a bracketed panel in its middle, no larger than the
--- screen leaves it. opts.see: no dimming, and the screen around the panel keeps its clicks; opts.place(panel, rise):
--- where the panel rests (see Anim.DialogIn); opts.bare: the panel draws nothing of its own, for a caller that draws its
--- frame (the remastered game menu); opts.dim: the cover's colour. A dialog with more to end than its controls sets
--- cover.Close, which Esc calls.
function Modal(root, width, height, opts)
    opts = opts or {}
    local dim = opts.dim or 'e0020508'
    if opts.see then
        dim = C.clear
    end
    local cover = Theme.Rect(root, dim)
    LayoutHelpers.FillParent(cover, root)
    Theme.SizeFromEdges(cover)
    cover.Depth:Set(function() return root.Depth() + 500 end)
    if opts.see then
        cover:DisableHitTest()
    else
        cover.HandleEvent = function(self, event)
            return true
        end
    end
    local panel = opts.bare and Group(cover) or Theme.Panel(cover, 'ff0b161e', C.lineStrong)
    local roomWide, roomHigh = FrameUnits()
    LayoutHelpers.SetDimensions(panel, math.min(width, roomWide - 16), math.min(height, roomHigh - 16))
    LayoutHelpers.AtCenterIn(panel, root)
    panel.Depth:Set(function() return cover.Depth() + 1 end)
    if not opts.bare then
        Theme.Brackets(panel, C.accent, true)
    end
    cover.panel = panel
    cover.see = opts.see
    table.insert(covers, cover)
    import('/scfa/modules/lua/ui/launcher/anim.lua').DialogIn(cover, panel, root, opts.place)
    return cover
end

--- Lets `panel` be moved by its header and resized by its edges and corners, with the matching cursor over each; its
--- empty parts take their clicks. opts: header() -> the y where the header ends, minWidth and minHeight in units,
--- onPlace(left, top, width, height) in pixels after each change, onDone() when the mouse is let go.
function Movable(panel, opts)
    opts = opts or {}
    local frame = GetFrame(0)
    local catcher = Theme.Rect(panel, C.clear)
    LayoutHelpers.FillParent(catcher, panel)
    Theme.SizeFromEdges(catcher)
    catcher.Depth:Set(function() return panel.Depth() end) -- under everything the panel holds
    local grab = false
    local shown = nil

    -- What a press at x, y does: {l, r, t, b} for the edges it resizes, {move} in the header, else nil.
    local function Zone(x, y)
        local edge, corner = Scale(8), Scale(18)
        local left, top, right, bottom = panel.Left(), panel.Top(), panel.Right(), panel.Bottom()
        local inCorner = (x <= left + corner or x >= right - corner) and (y <= top + corner or y >= bottom - corner)
        local reach = inCorner and corner or edge
        local zone = { l = x <= left + reach, r = x >= right - reach, t = y <= top + reach, b = y >= bottom - reach }
        if zone.l or zone.r or zone.t or zone.b then
            return zone
        end
        if opts.header and y < opts.header() then
            return { move = true }
        end
        return nil
    end

    local function CursorFor(zone)
        if not zone then
            return nil
        elseif zone.move then
            return 'MOVE_WINDOW'
        elseif (zone.l and zone.t) or (zone.r and zone.b) then
            return 'NW_SE'
        elseif (zone.r and zone.t) or (zone.l and zone.b) then
            return 'NE_SW'
        elseif zone.l or zone.r then
            return 'W_E'
        end
        return 'N_S'
    end

    local function ShowCursor(name)
        if name == shown then
            return
        end
        shown = name
        pcall(function()
            if name then
                GetCursor():SetTexture(import('/lua/ui/uiutil.lua').GetCursor(name))
            else
                GetCursor():Reset()
            end
        end)
    end

    local function Place(left, top, width, height)
        left, top, width, height = math.floor(left), math.floor(top), math.floor(width), math.floor(height)
        panel.Left:Set(left)
        panel.Top:Set(top)
        panel.Width:Set(width)
        panel.Height:Set(height)
        if opts.onPlace then
            opts.onPlace(left, top, width, height)
        end
    end

    -- A move keeps the header on the screen; a resize stops at the screen's edges (or where the edge already was)
    -- and at the smallest size.
    local function Drag(x, y)
        local dx, dy = x - grab.x, y - grab.y
        local fl, ft, fr, fb = frame.Left(), frame.Top(), frame.Right(), frame.Bottom()
        local left, top, right, bottom = grab.left, grab.top, grab.right, grab.bottom
        local zone = grab.zone
        if zone.move then
            local width, height = right - left, bottom - top
            local keep = Scale(120)
            left = math.max(fl + keep - width, math.min(fr - keep, left + dx))
            top = math.max(ft, math.min(fb - Scale(40), top + dy))
            right, bottom = left + width, top + height
        else
            local minWidth, minHeight = Scale(opts.minWidth or 320), Scale(opts.minHeight or 240)
            if zone.l then
                left = math.max(math.min(fl, grab.left), math.min(right - minWidth, left + dx))
            elseif zone.r then
                right = math.min(math.max(fr, grab.right), math.max(left + minWidth, right + dx))
            end
            if zone.t then
                top = math.max(math.min(ft, grab.top), math.min(bottom - minHeight, top + dy))
            elseif zone.b then
                bottom = math.min(math.max(fb, grab.bottom), math.max(top + minHeight, bottom + dy))
            end
        end
        Place(left, top, right - left, bottom - top)
    end

    catcher.HandleEvent = function(self, event)
        local kind = event.Type
        if kind == 'ButtonPress' then
            local zone = event.Modifiers.Left and Zone(event.MouseX, event.MouseY)
            if zone and not grab then
                grab = { zone = zone, x = event.MouseX, y = event.MouseY, left = panel.Left(), top = panel.Top(),
                    right = panel.Right(), bottom = panel.Bottom() }
                AddInputCapture(self)
                ShowCursor(CursorFor(zone))
            end
            return true
        elseif kind == 'MouseMotion' then
            if grab then
                Drag(event.MouseX, event.MouseY)
            else
                ShowCursor(CursorFor(Zone(event.MouseX, event.MouseY)))
            end
            return true
        elseif kind == 'ButtonRelease' and grab then
            grab = false
            RemoveInputCapture(self)
            ShowCursor(CursorFor(Zone(event.MouseX, event.MouseY)))
            if opts.onDone then
                opts.onDone()
            end
            return true
        elseif kind == 'MouseExit' and not grab then
            ShowCursor(nil)
        end
        return false
    end
    local destroyBitmap = catcher.OnDestroy
    catcher.OnDestroy = function(self)
        if grab then
            grab = false
            RemoveInputCapture(self)
        end
        ShowCursor(nil)
        if destroyBitmap then
            destroyBitmap(self)
        end
    end
    return catcher
end

function Message(root, title, text)
    local cover = Modal(root, 520, 190)
    local panel = cover.panel
    local head = Theme.Title(panel, title, 16, C.text)
    LayoutHelpers.AtLeftTopIn(head, panel, 24, 20)
    local body = Theme.Paragraph(panel, 13, C.muted)
    body.Left:Set(function() return panel.Left() + Scale(24) end)
    body.Right:Set(function() return panel.Right() - Scale(24) end)
    body.Top:Set(function() return panel.Top() + Scale(60) end)
    body.maxLines = 4 -- down to the button
    body:SetText(text)
    local ok = Theme.Button(panel, 'OK', function() cover:Destroy() end, 'primary', { width = 120 })
    LayoutHelpers.AtRightIn(ok, panel, 24)
    LayoutHelpers.AtBottomIn(ok, panel, 20)
    return cover
end

--- The size of the screen in layout units (pixels over the UI scale).
function FrameUnits()
    local frame = GetFrame(0)
    return LayoutHelpers.InvScaleNumber(frame.Width()), LayoutHelpers.InvScaleNumber(frame.Height())
end

--- The height in units of a dialog that takes up to `most`: the page shows around it, unless the window is low.
function DialogHeight(most)
    local _, height = FrameUnits()
    return math.min(most, height - (Theme.Low() and 16 or 60))
end

--- Lets a finger dragged over `area` take `list` along, row by row (docs/TOUCH_CONTROLS.md, "Menus"): area says what
--- FAF's own lists say of themselves. list:Scrolled() -> first, shown, total; ScrollTo(first) shows it from that row on.
function FollowFinger(area, list, ScrollTo)
    area.IsScrollable = function(self, axis)
        return axis == 'Vert'
    end
    area.GetScrollValues = function(self, axis)
        local first, shown, total = list:Scrolled()
        return 0, total, first - 1, math.min(first - 1 + shown, total)
    end
    area.ScrollLines = function(self, axis, lines)
        local first, shown, total = list:Scrolled()
        ScrollTo(math.max(1, math.min(first + lines, total - shown + 1)))
    end
end

--- A thin scrollbar along `area`'s right edge for a list with `Scrolled()` -> first, shown, total, a `top` (its first
--- row) and `Paint()`. The thumb can be dragged, a click on the track moves the thumb's middle there, and the bar
--- widens under the mouse; a list may give `ScrollTo(first)` for anything more than `top` and `Paint`.
function ScrollMark(area, list)
    local track = Theme.Rect(area, C.line)
    track.Right:Set(area.Right)
    track.Top:Set(area.Top)
    track.Bottom:Set(area.Bottom)
    track.Width:Set(Scale(3))
    track.Height:Set(function() return track.Bottom() - track.Top() end)
    track:DisableHitTest()
    local thumb = Theme.Rect(area, C.accent)
    thumb.Right:Set(area.Right)
    thumb.Width:Set(Scale(3))
    -- Edges from the start: a parent's Show shows the thumb too, before Update has placed it (a thumb with only a
    -- height asks its top for its bottom and its bottom for its top).
    thumb.Top:Set(track.Top)
    thumb.Height:Set(Scale(16))
    thumb:DisableHitTest()
    thumb.Depth:Set(function() return track.Depth() + 1 end)
    local mark = { track = track, thumb = thumb, size = Scale(16), offset = 0 }
    local over, dragging = false, false

    local function Range()
        local first, shown, total = list:Scrolled()
        return first, math.max(1, total - shown + 1), total > shown
    end
    -- The first row for the thumb's top at `y` (screen pixels).
    local function FirstAt(y)
        local _, last = Range()
        local room = math.max(1, track.Height() - mark.size)
        local share = math.max(0, math.min(1, (y - track.Top()) / room))
        return math.max(1, math.min(last, math.floor(share * (last - 1) + 1.5)))
    end
    local function ScrollTo(first)
        if list.ScrollTo then
            list:ScrollTo(first)
        elseif first ~= list.top then
            list.top = first
            list:Paint()
        end
    end
    --- The thumb's grip (where it was taken, mark.offset) at `y`: the list scrolls to match (a drag's every move).
    function mark:DragTo(y)
        ScrollTo(FirstAt(y - self.offset))
    end
    FollowFinger(area, list, ScrollTo)
    local function Style()
        local wide = over or dragging
        track.Width:Set(Scale(wide and 6 or 3))
        thumb.Width:Set(Scale(wide and 6 or 3))
        thumb:SetSolidColor(dragging and C.text or C.accent)
    end

    -- The mouse's side of the bar: wider than the line so it is easy to hit, over the list's own controls.
    local hit = Theme.Rect(area, C.clear)
    hit.Right:Set(area.Right)
    hit.Top:Set(area.Top)
    hit.Bottom:Set(area.Bottom)
    hit.Width:Set(Scale(12))
    hit.Depth:Set(function() return area.Depth() + 40 end)
    hit.HandleEvent = function(self, event)
        local _, _, scrolls = Range()
        if not scrolls then
            return false
        end
        if event.Type == 'WheelRotation' and list.ScrollTo then
            local first = list:Scrolled()
            list:ScrollTo(first + (event.WheelRotation > 0 and -3 or 3))
            return true
        elseif event.Type == 'MouseEnter' then
            over = true
            Style()
        elseif event.Type == 'MouseExit' then
            over = false
            Style()
        elseif event.Type == 'ButtonPress' and event.Modifiers.Left then
            local y = event.MouseY
            if y >= thumb.Top() and y <= thumb.Bottom() then
                mark.offset = y - thumb.Top()
            else
                -- A click beside the thumb puts its middle there, and the drag goes on from it.
                mark.offset = math.floor(mark.size / 2)
                ScrollTo(FirstAt(y - mark.offset))
            end
            if event.NoDrag then
                return true -- a test's press: the jump only (a drag follows the real pointer at once)
            end
            dragging = true
            Style()
            local Dragger = import('/lua/maui/dragger.lua').Dragger
            local drag = Dragger()
            drag.OnMove = function(dragSelf, x, moveY)
                mark:DragTo(moveY)
            end
            drag.OnRelease = function(dragSelf, x, upY)
                dragging = false
                mark.drag = nil
                Style()
                dragSelf:Destroy()
            end
            drag.OnCancel = function(dragSelf)
                dragging = false
                mark.drag = nil
                Style()
                dragSelf:Destroy()
            end
            mark.drag = drag
            import('/lua/maui/dragger.lua').PostDragger(self:GetRootFrame(), event.KeyCode, drag)
            return true
        end
        return false
    end
    mark.hit = hit

    mark.Update = function(self)
        local first, shown, total = list:Scrolled()
        local visible = total > shown
        Theme.SetVisible(track, visible)
        Theme.SetVisible(thumb, visible)
        Theme.SetVisible(hit, visible)
        if visible then
            local height = track.Height()
            local size = math.max(Scale(16), math.floor(height * shown / total))
            local top = math.floor((height - size) * (first - 1) / math.max(1, total - shown))
            self.size = size
            thumb.Top:Set(function() return track.Top() + top end)
            thumb.Height:Set(size)
        end
    end
    return mark
end

-- Sorting. What a list is sorted by: the column's title (nil: the order the list came in) and the direction. Kept in
-- the player's profile under `name` (nil: only while the list lives).
function SortState(name)
    local pref = name and ('scfa_launcher_sort_' .. name)
    local kept = pref and Prefs.GetFromCurrentProfile(pref)
    local sort = { column = nil, down = false }
    if type(kept) == 'table' and type(kept.column) == 'string' then
        sort.column = kept.column
        sort.down = kept.down and true or false
    end
    --- A click on a column's title: up, then down, then the list's own order again.
    sort.Click = function(self, column)
        if self.column ~= column then
            self.column = column
            self.down = false
        elseif not self.down then
            self.down = true
        else
            self.column = nil
            self.down = false
        end
        if pref then
            Prefs.SetToCurrentProfile(pref, { column = self.column or false, down = self.down })
            if rawget(_G, 'SavePreferences') then
                SavePreferences()
            end
        end
    end
    return sort
end

--- What a text sorts by: its number when it is one ("1,203", "#4", "12.5%", "10 km"), else its letters, '' being none.
local function SortValue(value)
    if type(value) ~= 'string' then
        return value
    end
    local _, _, digits = string.find(value, '^#?(%-?%d[%d,]*%.?%d*) ?%%?k?m?$')
    local number = digits and tonumber((string.gsub(digits, ',', '')))
    if number then
        return number
    end
    return value ~= '' and string.lower(value) or nil
end

--- `items` in the order of key(item), in a new table: numbers before texts, and items with no key last either way.
--- Equal ones keep the order they came in (table.sort alone would mix them on every refresh).
function Sorted(items, key, down)
    local entries = {}
    for index, item in items do
        entries[index] = { item = item, index = index, value = SortValue(key(item)) }
    end
    table.sort(entries, function(a, b)
        local x, y = a.value, b.value
        if x == y then
            return a.index < b.index
        elseif x == nil or y == nil then
            return y == nil
        elseif type(x) ~= type(y) then
            return (type(x) == 'number') ~= down
        elseif down then
            return x > y
        end
        return x < y
    end)
    local sorted = {}
    for index, entry in entries do
        sorted[index] = entry.item
    end
    return sorted
end

--- Makes a column's title `label` (a Theme.Cell inside `header`, from left() to right()) sort by it: a click tells
--- `sort` (SortState) and then calls onChange; an arrow after the title shows the direction. Returns the title's
--- Paint, to call when the sort changes.
function SortTitle(header, label, title, left, right, sort, onChange)
    local arrows = {}
    for _, name in { 'chevronUp', 'chevronDown' } do
        local arrow = Theme.Icon(header, name, 10, C.accent, 2.4)
        arrow.Left:Set(function()
            return math.min(left() + label:GetStringAdvance(string.upper(title)) + Scale(4), right() - arrow.Width())
        end)
        LayoutHelpers.AtVerticalCenterIn(arrow, header)
        Theme.SetVisible(arrow, false)
        arrows[name] = arrow
    end
    label.Left:Set(left)
    label.Right:Set(function()
        return right() - (sort.column == title and Scale(13) or 0)
    end)
    local over = false
    local shownFor = nil
    local function Paint()
        local chosen = sort.column == title
        Theme.SetColor(label, chosen and C.accent or (over and C.text or C.subtle))
        -- Nothing for a column with no room (VirtualList drops columns from the right).
        local room = right() > left()
        Theme.SetVisible(arrows.chevronUp, chosen and not sort.down and room)
        Theme.SetVisible(arrows.chevronDown, chosen and sort.down and room)
        if shownFor ~= chosen then
            shownFor = chosen
            label.Right:Set(function()
                return right() - (chosen and Scale(13) or 0)
            end)
        end
    end
    local area = Theme.HitArea(header, function(self, event)
        if event.Type == 'MouseEnter' then
            over = true
            Paint()
        elseif event.Type == 'MouseExit' then
            over = false
            Paint()
        elseif (event.Type == 'ButtonPress' or event.Type == 'ButtonDClick') and event.Modifiers.Left then
            Theme.ClickSound()
            sort:Click(title)
            onChange()
            return true
        end
        return false
    end)
    area.Left:Set(left)
    area.Right:Set(function() return math.max(left(), right()) end)
    header.areas = header.areas or {} -- for the test walk
    header.areas[title] = area
    return Paint
end

--- A list that has controls only for the rows on screen. columns: { {title, share, text(item), color}, ... };
--- onPick(item, double). A column with kind = 'player' draws a PlayerTag (flag, [clan], name) from text(item), which
--- then gives { login, country, clan, color } (or nil); the launcher's lists show players that way everywhere. A column
--- with kind = 'badge' draws a Theme.Tag from text(item), which gives { text, color } (or nil for none).
---
--- A click on a column's title sorts by it (SortState): by the column's text, or by key(item) of a column with
--- sort = key. A column with sort = false doesn't. opts.sort = false: no sorting (a list with sections, or of one
--- column); opts.sort = name: remembered under that name. list.items stays in the caller's order, list.shown is the
--- order on screen. opts.onHover(item, row): the row under the mouse (nil: none). opts.rowHeight: the units of a row
--- that is only read (Theme.RowHeight otherwise). A column's least: the units it needs to be of use (when they don't
--- all fit, columns go from the right).
local lists = setmetatable({}, { __mode = 'k' })

--- Every list there is (a set; destroyed ones too), for the test walk.
function Lists()
    return lists
end

function VirtualList(parent, columns, onPick, opts)
    opts = opts or {}
    local sortable = opts.sort ~= false and table.getn(columns) > 1
    local list = Group(parent, 'launcher list')
    list.items = {}
    list.shown = list.items
    lists[list] = true
    list.sortable = sortable
    list.columns = columns
    list.sort = SortState(type(opts.sort) == 'string' and opts.sort or nil)
    list.top = 1
    list.rows = {}
    list.selectedKey = false
    list.hoverRow = false
    local rowHeight = opts.rowHeight or Theme.RowHeight()

    local header = Group(list)
    LayoutHelpers.AtLeftTopIn(header, list, 0, 0)
    header.Right:Set(list.Right)
    LayoutHelpers.SetHeight(header, Theme.Touch() and sortable and 30 or 22)
    local body = Group(list)
    body.Left:Set(list.Left)
    body.Right:Set(function() return list.Right() - Scale(10) end)
    body.Top:Set(function() return header.Bottom() + Scale(4) end)
    body.Bottom:Set(list.Bottom)
    list.body = body
    list.header = header

    -- The columns' places for a width: each its share, but never narrower than its title (the first, widest one gives
    -- the room up); when even that doesn't fit, columns go from the right. starts[i], widths[i] in pixels (0: gone).
    local titles = {}
    local layoutWidth, starts, widths = -1, {}, {}
    local function Layout(width)
        if width == layoutWidth then
            return
        end
        layoutWidth = width
        local count = table.getn(columns)
        local least = {}
        for i = 1, count do
            local advance = titles[i] and titles[i]:GetStringAdvance(string.upper(columns[i][1])) or 0
            least[i] = math.max(advance + Scale(18), Scale(columns[i].least or 0))
        end
        local shown = count
        local function Sum(from, to, values)
            local total = 0
            for i = from, to do
                total = total + values[i]
            end
            return total
        end
        while shown > 1 and Sum(1, shown, least) > width do
            shown = shown - 1
        end
        local want = {}
        for i = 1, count do
            want[i] = i <= shown and math.max(columns[i][2] * width, least[i]) or 0
        end
        -- Too wide: the room comes from the columns above their least, in proportion; too narrow (columns gone):
        -- the first column takes the rest.
        local over = Sum(1, shown, want) - width
        if over > 0 then
            local spare = 0
            for i = 1, shown do
                spare = spare + (want[i] - least[i])
            end
            for i = 1, shown do
                if spare > 0 then
                    want[i] = want[i] - over * (want[i] - least[i]) / spare
                end
            end
        elseif over < 0 then
            want[1] = want[1] - over
        end
        local at = 0
        for i = 1, count do
            starts[i] = math.floor(at)
            widths[i] = math.floor(want[i])
            at = at + want[i]
        end
    end
    local function Edge(index, of, last)
        if last then
            return function()
                Layout(of.Width())
                if widths[index] <= 0 then
                    return of.Left() + starts[index]
                end
                return of.Left() + starts[index] + widths[index] - Scale(6)
            end
        end
        return function()
            Layout(of.Width())
            if widths[index] <= 0 then
                return of.Left() + starts[index]
            end
            return of.Left() + starts[index] + Scale(10)
        end
    end
    for index, column in columns do
        local title = Theme.Cell(header, 10, C.subtle, true)
        titles[index] = title
    end
    local sortPaints = {}
    for index, column in columns do
        local title = titles[index]
        LayoutHelpers.AtVerticalCenterIn(title, header)
        title:SetText(string.upper(column[1]))
        if sortable and column.sort ~= false then
            table.insert(sortPaints, SortTitle(header, title, column[1], Edge(index, body, false),
                Edge(index, body, true), list.sort, function()
                    list.top = 1
                    list:Arrange()
                    list:Paint()
                end))
        else
            title.Left:Set(Edge(index, body, false))
            title.Right:Set(Edge(index, body, true))
        end
    end
    local line = Theme.Rect(list, C.line)
    line.Left:Set(list.Left)
    line.Right:Set(list.Right)
    line.Top:Set(header.Bottom)
    line.Height:Set(1)

    local function VisibleCount()
        return math.max(1, math.floor(body.Height() / Scale(rowHeight)))
    end

    local function MakeRow(index)
        local row = Theme.Rect(body, C.clear)
        row.Left:Set(body.Left)
        row.Right:Set(body.Right)
        row.Top:Set(function() return body.Top() + (index - 1) * Scale(rowHeight) end)
        LayoutHelpers.SetHeight(row, rowHeight)
        row.Width:Set(function() return row.Right() - row.Left() end)
        row.cells = {}
        for c, column in columns do
            local cell
            if column.kind == 'player' then
                cell = PlayerTag(row, 13)
                cell.Left:Set(Edge(c, body, false))
            elseif column.kind == 'badge' then
                cell = Theme.Tag(row, '', C.muted)
                cell.Left:Set(Edge(c, body, false))
                cell.roomRight = Edge(c, body, true) -- what the tag may take: its column, as a text cell's
            else
                cell = Theme.Cell(row, 13, column[4] or C.text)
                cell.Left:Set(Edge(c, body, false))
                cell.Right:Set(Edge(c, body, true))
                if column.thumbnail then
                    local left = Edge(c, body, false)
                    row.thumbnail = Thumbnail(row, 22, left)
                    cell.Left:Set(function() return left() + Scale(28) end)
                end
            end
            LayoutHelpers.AtVerticalCenterIn(cell, row)
            cell.Depth:Set(function() return row.Depth() + 1 end)
            row.cells[c] = cell
        end
        row.HandleEvent = function(self, event)
            if event.Type == 'WheelRotation' then
                list:ScrollLines(nil, event.WheelRotation > 0 and -3 or 3)
                return true
            end
            -- A row the mouse leaves after its item went (a game that closed) still stops being the one under it.
            if event.Type == 'MouseExit' then
                if list.hoverRow == self then
                    list.hoverRow = false
                end
                list:Paint()
                return false
            end
            if not self.item then
                return false
            end
            if event.Type == 'MouseEnter' then
                list.hoverRow = self
                list:Paint()
            elseif (event.Type == 'ButtonPress' or event.Type == 'ButtonDClick') and event.Modifiers.Left then
                list.selectedKey = self.item.key
                list:Paint()
                onPick(self.item, event.Type == 'ButtonDClick', self)
                return true
            end
            return false
        end
        return row
    end

    function list:EnsureRows()
        local wanted = VisibleCount()
        if table.getn(self.rows) == wanted then
            return
        end
        for _, row in self.rows do
            row:Destroy()
        end
        self.rows = {}
        self.hoverRow = false
        for i = 1, wanted do
            self.rows[i] = MakeRow(i)
        end
    end

    --- Puts list.shown in the order the titles say. Done again only for other items (or more of them), as a refresh
    --- paints the same list twice a second; `again` also does it for the same ones.
    local arranged, arrangedCount, arrangedBy = nil, 0, nil
    function list:Arrange(again)
        local by = sortable and self.sort.column and (self.sort.column .. (self.sort.down and ' down' or ' up')) or nil
        local count = table.getn(self.items)
        if not again and arranged == self.items and arrangedCount == count and arrangedBy == by then
            return
        end
        arranged, arrangedCount, arrangedBy = self.items, count, by
        self.shown = self.items
        if by then
            for _, column in columns do
                if column[1] == self.sort.column and column.sort ~= false then
                    local key = column.sort
                    if not key then
                        local text, kind = column[3], column.kind
                        key = function(item)
                            local value = text(item)
                            if kind == 'player' then
                                return value and value.login
                            elseif kind == 'badge' then
                                return value and (value[1] or value.text)
                            end
                            return value
                        end
                    end
                    self.shown = Sorted(self.items, key, self.sort.down)
                end
            end
        end
    end

    --- Where the item with that key is on screen's order, or nil.
    function list:IndexOf(key)
        self:Arrange()
        for index, item in self.shown do
            if item.key == key then
                return index
            end
        end
        return nil
    end

    function list:SetItems(items)
        -- New content fades in row by row; the same list painted again (a refresh) doesn't.
        local fresh = items ~= self.items and table.getn(items) > 0 and table.getn(self.items or {}) == 0
        self.items = items
        self.top = math.min(self.top, math.max(1, table.getn(items) - VisibleCount() + 1))
        self:Paint()
        if fresh then
            import('/scfa/modules/lua/ui/launcher/anim.lua').RowsIn(self.rows, 14)
        end
    end

    function list:Selected()
        for _, item in self.items do
            if item.key == self.selectedKey then
                return item
            end
        end
        return nil
    end

    function list:Scrolled()
        return self.top, VisibleCount(), table.getn(self.items)
    end

    function list:Paint()
        self:EnsureRows()
        self:Arrange()
        for _, paint in sortPaints do
            paint()
        end
        for i, row in self.rows do
            local item = self.shown[self.top + i - 1]
            row.item = item
            if item then
                local selected = item.key == self.selectedKey
                for c, column in columns do
                    if column.kind == 'player' then
                        local player = column[3](item)
                        if player then
                            player.color = selected and C.accent or (player.color or item.color or column[4] or C.text)
                        end
                        row.cells[c]:Set(player)
                        Theme.SetVisible(row.cells[c], player ~= nil)
                    elseif column.kind == 'badge' then
                        local badge = column[3](item)
                        local cell = row.cells[c]
                        local room = cell.roomRight() - cell.Left()
                        if badge and room > 0 then
                            cell:SetTag(badge[1] or badge.text or '', badge[2] or badge.color or C.muted, room)
                        end
                        -- Not in a column left out for want of room.
                        Theme.SetVisible(cell, badge ~= nil and room > 0)
                    else
                        if column.thumbnail then
                            row.thumbnail:ShowPath(column.thumbnail(item))
                        end
                        Theme.SetText(row.cells[c], column[3](item) or '')
                        Theme.SetColor(row.cells[c], selected and C.accent or (item.color or column[4] or C.text))
                    end
                end
                row:SetSolidColor(selected and C.selected or (self.hoverRow == row and C.raised or C.clear))
            else
                for c, column in columns do
                    if column.kind == 'player' or column.kind == 'badge' then
                        Theme.SetVisible(row.cells[c], false)
                    else
                        if column.thumbnail then
                            row.thumbnail:ShowPath(nil)
                        end
                        Theme.SetText(row.cells[c], '')
                    end
                end
                row:SetSolidColor(C.clear)
            end
        end
        -- The item under the mouse changes with the mouse, and also when the list moves under it.
        if opts.onHover then
            local item = self.hoverRow and self.hoverRow.item or nil
            local key = item and item.key or nil
            if key ~= self.hoverKey then
                self.hoverKey = key
                opts.onHover(item, item and self.hoverRow or nil)
            end
        end
        if self.mark then
            self.mark:Update()
        end
    end

    function list:ScrollLines(axis, delta)
        self:ScrollSetTop(axis, self.top + math.floor(delta))
    end

    function list:ScrollSetTop(axis, top)
        local maxTop = math.max(1, table.getn(self.items) - VisibleCount() + 1)
        top = math.max(1, math.min(math.floor(top), maxTop))
        if top ~= self.top then
            self.top = top
            self:Paint()
        end
    end

    list.mark = ScrollMark(body, list)
    return list
end

--- Cards in rows over `area`, scrolled by `view.top` rows (0 at the first) with view:Paint(): the wheel, a finger that
--- takes the rows along, and in a low window a scroll bar, beside which the cards grow to fill the area.
function CardList(area, view)
    local low = Theme.Low()
    local cards = { shown = 1, total = 0 }
    function cards:Scrolled()
        return view.top + 1, self.shown, self.total
    end
    function cards:ScrollTo(first)
        view.top = math.max(0, first - 1)
        view:Paint()
    end
    Theme.WheelArea(area, function(up)
        cards:ScrollTo(view.top + 1 + (up and -1 or 1))
    end)
    local mark = low and ScrollMark(area, cards) or nil
    if not mark then
        FollowFinger(area, cards, function(first) cards:ScrollTo(first) end)
    end
    --- The area shows `shown` rows of `total`.
    function cards:Rows(shown, total)
        self.shown, self.total = shown, total
        view.top = math.max(0, math.min(view.top, total - shown))
        if mark then
            mark:Update()
        end
    end
    --- Where `count` cards of `width` by `height` units stand, `gap` units apart: how many are above the area's first
    --- row, how many places the area has, and Place(card, i), which puts a card at the `i`th of them.
    function cards:Fit(count, width, height, gap)
        local between = Scale(gap)
        local wide, high = area.Width() - Scale(low and 10 or 0) + between, area.Height() + between
        local across, down = Scale(width + gap), Scale(height + gap)
        local perRow, rows = math.max(1, math.floor(wide / across)), math.max(1, math.floor(high / down))
        if low then
            across, down = math.floor(wide / perRow), math.floor(high / rows)
        end
        self:Rows(rows, math.ceil(count / perRow))
        return view.top * perRow, perRow * rows, function(card, i)
            local slot = i - 1
            card.Left:Set(function() return area.Left() + math.mod(slot, perRow) * across end)
            card.Top:Set(function() return area.Top() + math.floor(slot / perRow) * down end)
            if low then
                card.Width:Set(across - between)
                card.Height:Set(down - between)
            end
        end
    end
    return cards
end

--- How many dropdown lists are open now (the launcher's test walk checks none outlives its screen).
function OpenDropdowns()
    return table.getn(OpenCovers()) - OpenModals()
end

--- A list that opens under `anchor` and closes on a pick or a click anywhere else. items: { {text, key, color,
--- icon (texture path), swatch (colour), ticked (true or false: a box before it)}, ... }; onPick(item). opts.width
--- (units), opts.maxRows.
function Dropdown(anchor, items, onPick, opts)
    opts = opts or {}
    local frame = GetFrame(0)
    local catcher = Theme.Rect(frame, C.clear)
    LayoutHelpers.FillParent(catcher, frame)
    Theme.SizeFromEdges(catcher)
    catcher.Depth:Set(frame:GetTopmostDepth() + 1) -- once: a live topmost depth would count the catcher itself
    local rowHeight = Theme.RowHeight()
    local count = table.getn(items)
    local frameWidth, frameHeight = FrameUnits()
    local shown = math.min(count, opts.maxRows or 14, math.floor((frameHeight - 8) / rowHeight))
    local panel = Theme.Panel(catcher, 'ff0b161e', C.lineStrong)
    panel.Depth:Set(function() return catcher.Depth() + 1 end)
    LayoutHelpers.SetDimensions(panel, math.min(frameWidth, opts.width or
        math.max(120, LayoutHelpers.InvScaleNumber(anchor.Width()))), shown * rowHeight + 8)
    -- Under the anchor's left edge; moved left when it would run past the screen's right (a status bar's corner).
    panel.Left:Set(function() return math.max(frame.Left(), math.min(anchor.Left(), frame.Right() - panel.Width())) end)
    -- Above the anchor when there is no room under it, and over it when there is none above either.
    panel.Top:Set(function()
        local below = anchor.Bottom() + Scale(2)
        if below + panel.Height() > frame.Bottom() then
            return math.max(frame.Top(), anchor.Top() - Scale(2) - panel.Height())
        end
        return below
    end)
    local list = { top = 1 }
    local rows = {}
    table.insert(covers, catcher)
    local function Close()
        if not IsDestroyed(catcher) then
            catcher:Destroy()
        end
    end
    function list:Scrolled()
        return self.top, shown, count
    end
    function list:Paint()
        for i, row in rows do
            local item = items[self.top + i - 1]
            row.item = item
            Theme.SetText(row.label, item and item[1] or '')
            Theme.SetColor(row.label, item and (item.color or item[3]) or C.text)
            if row.icon then
                Theme.SetVisible(row.icon, item ~= nil and item.icon ~= nil)
                if item and item.icon then
                    row.icon:SetTexture(item.icon)
                    LayoutHelpers.SetDimensions(row.icon, 20, 20)
                end
            end
            Theme.SetVisible(row.swatch, item ~= nil and item.swatch ~= nil)
            if item and item.swatch then
                row.swatch:SetSolidColor(item.swatch)
            end
            if row.box then
                row.box:SetColors(item and item.ticked and C.accent or C.field, C.lineStrong)
                Theme.SetVisible(row.tick, item ~= nil and item.ticked)
            end
        end
        self.mark:Update()
    end
    for loopRow = 1, shown do
        -- Lua 5.0 keeps one loop variable for every pass: a closure needs its own copy.
        local i = loopRow
        local row = Theme.Rect(panel, C.clear)
        row.Left:Set(function() return panel.Left() + 1 end)
        row.Right:Set(function() return panel.Right() - 1 end)
        row.Top:Set(function() return panel.Top() + Scale(4) + (i - 1) * Scale(rowHeight) end)
        row.Height:Set(Scale(rowHeight))
        row.Width:Set(function() return row.Right() - row.Left() end)
        row.Depth:Set(function() return panel.Depth() + 2 end)
        row.icon = Bitmap(row)
        row.icon:DisableHitTest()
        LayoutHelpers.AtLeftIn(row.icon, row, 8)
        LayoutHelpers.AtVerticalCenterIn(row.icon, row)
        row.icon.Depth:Set(function() return row.Depth() + 1 end)
        row.swatch = Theme.Rect(row, C.clear)
        row.swatch:DisableHitTest()
        LayoutHelpers.AtLeftIn(row.swatch, row, 10)
        LayoutHelpers.AtVerticalCenterIn(row.swatch, row)
        LayoutHelpers.SetDimensions(row.swatch, 16, 16)
        row.swatch.Depth:Set(function() return row.Depth() + 1 end)
        if items[1] and items[1].ticked ~= nil then
            row.box = Theme.Panel(row, C.field, C.lineStrong)
            LayoutHelpers.SetDimensions(row.box, 16, 16)
            LayoutHelpers.AtLeftIn(row.box, row, 10)
            LayoutHelpers.AtVerticalCenterIn(row.box, row)
            row.box:DisableHitTest(true)
            row.tick = Theme.Tick(row.box, 16, 12, C.page, 2.6)
        end
        row.label = Theme.Cell(row, 13, C.text)
        row.label.Left:Set(function() return row.Left() + Scale(34) end)
        row.label.Right:Set(function() return row.Right() - Scale(8) end)
        LayoutHelpers.AtVerticalCenterIn(row.label, row)
        row.label.Depth:Set(function() return row.Depth() + 1 end)
        row.HandleEvent = function(self, event)
            if event.Type == 'WheelRotation' then
                list.top = math.max(1, math.min(list.top + (event.WheelRotation > 0 and -1 or 1), count - shown + 1))
                list:Paint()
                return true
            elseif event.Type == 'MouseEnter' then
                self:SetSolidColor(C.raised)
            elseif event.Type == 'MouseExit' then
                self:SetSolidColor(C.clear)
            elseif event.Type == 'ButtonPress' and event.Modifiers.Left then
                local item = self.item
                Close()
                Theme.ClickSound()
                if item then
                    onPick(item)
                end
                return true
            end
            return false
        end
        rows[i] = row
    end
    catcher.HandleEvent = function(self, event)
        if event.Type == 'ButtonPress' or event.Type == 'ButtonDClick' then
            Close()
            return true
        end
        return event.Type == 'WheelRotation'
    end
    -- The list sits on the root frame, not in its screen, so it goes with the screen by hand: it closes once the
    -- control it opened from is destroyed or hidden (the lobby left, another page shown).
    local isDestroyed = rawget(_G, 'IsDestroyed')
    local function AnchorGone()
        if isDestroyed and isDestroyed(anchor) then
            return true
        end
        local control = anchor
        while control do
            if control:IsHidden() then
                return true
            end
            control = control:GetParent()
        end
        return false
    end
    catcher:SetNeedsFrameUpdate(true)
    catcher.OnFrame = function(self, delta)
        if AnchorGone() then
            LOG('LAUNCHER: a dropdown closed with its screen')
            Close()
        end
    end
    list.mark = ScrollMark(panel, list)
    list:Paint()
    catcher.Close = Close
    return catcher
end

--- Stands `controls` in rows over `area` from its top left, `between` units apart, as many to a row as fit; the rows
--- are `pitch` units from one to the next.
function Flow(area, controls, between, pitch)
    for i, entry in controls do
        local control, before = entry, controls[i - 1]
        if before then
            local function Next()
                return before.Right() + Scale(between)
            end
            local function Fits()
                return Next() + control.Width() <= area.Right()
            end
            control.Left:Set(function() return Fits() and Next() or area.Left() end)
            control.Top:Set(function() return before.Top() + (Fits() and 0 or Scale(pitch)) end)
        else
            control.Left:Set(area.Left)
            control.Top:Set(area.Top)
        end
    end
end

--- A button that says which of `entries` ({ { key, text }, ... }) is picked, `width` units wide, and opens them all to
--- pick another: onPick(key). button:SetPicked(key) says which it is.
function Picker(parent, entries, width, onPick)
    local picked = nil
    local button
    button = Theme.Button(parent, entries[1][2], function()
        local items = {}
        for _, entry in entries do
            table.insert(items, { entry[2], key = entry[1], color = entry[1] == picked and C.accent or C.text })
        end
        Dropdown(button, items, function(item) onPick(item.key) end)
    end, 'secondary', { icon = 'chevronDown', width = width, caps = false })
    button.SetPicked = function(self, key)
        picked = key
        for _, entry in entries do
            if entry[1] == key then
                self:SetLabel(entry[2])
            end
        end
    end
    return button
end
