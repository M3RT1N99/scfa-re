-- The launcher's shared pieces, used by its screens and by the lobby screen: maps on this computer and their
-- pictures, a modal panel, a list that has controls only for the rows on screen, a thin scroll mark and a dropdown.

local UIUtil = import('/lua/ui/uiutil.lua')
local LayoutHelpers = import('/lua/maui/layouthelpers.lua')
local Bitmap = import('/lua/maui/bitmap.lua').Bitmap
local Group = import('/lua/maui/group.lua').Group
local LazyVar = import('/lua/lazyvar.lua')
local Prefs = import('/lua/user/prefs.lua')
local Theme = import('/scfa/modules/lua/ui/launcher/theme.lua')
local T = import('/scfa/modules/lua/ui/launcher/lang.lua').T
local Anim = import('/scfa/modules/lua/ui/launcher/anim.lua')
local Look = import('/scfa/modules/lua/ui/launcher/look.lua')
local C = Theme.Colors
local Scale = Theme.Scale

local function NewLazyVar(initial)
    if LazyVar and LazyVar.Create then
        return LazyVar.Create(initial)
    end
    return nil
end

-- ModIcon's answer per mod table (false for none): a list asks again on every paint, and each answer is a disk lookup.
local modIcons = setmetatable({}, { __mode = 'k' })

--- A clipped list's moving inner container: binds to `viewport` edges and shifts by `px` pixels upward without
--- dirtying LazyVars when `px` has not changed.
function ScrollContent(viewport)
    local content = Group(viewport)
    content:DisableHitTest()
    content.Left:Set(viewport.Left)
    content.Right:Set(viewport.Right)
    content.Top:Set(viewport.Top)
    content.Bottom:Set(viewport.Bottom)
    Theme.SizeFromEdges(content)
    local lastPx = 0
    local shiftVar = NewLazyVar(0)
    if shiftVar then
        content.Top:Set(function() return viewport.Top() - shiftVar() end)
    end
    function content:SetShift(px)
        px = math.floor((px or 0) + 0.5)
        if px == lastPx then
            return false
        end
        lastPx = px
        if shiftVar then
            shiftVar:Set(px)
        elseif px == 0 then
            self.Top:Set(viewport.Top)
        else
            self.Top:Set(function() return viewport.Top() - px end)
        end
        return true
    end
    function content:StopOnDestroy(scroller)
        local prevDestroy = self.OnDestroy
        self.OnDestroy = function(self)
            scroller:Stop()
            if prevDestroy then
                prevDestroy(self)
            end
        end
    end
    return content
end

--- Shared fractional row-scrolling controller for virtualized 1-based row lists.
--- Keeps `owner.top`, `owner.paintedTop`, and `owner.scrollOffset` synchronized with `content:SetShift`.
function RowScroller(owner, content, opts)
    owner.top = owner.top or 1
    owner.paintedTop = owner.paintedTop or owner.top
    owner.scrollOffset = owner.scrollOffset or math.max(0, owner.top - 1)
    local wheelStep = opts.wheelStep or 2.5

    local function MaxOffset()
        return math.max(0, (opts.total() or 0) - (opts.exactShown() or 1))
    end

    local function PitchPx()
        return math.max(1, opts.pitch())
    end

    local function ApplyShift(offset, first)
        local subPx = math.floor((offset - (first - 1)) * PitchPx() + 0.5)
        content:SetShift(subPx)
    end

    local function UpdateMark()
        local mark = opts.mark and opts.mark() or owner.mark
        if mark then
            mark:Update()
        end
    end

    local scroller = Anim.SmoothScroll(owner, function(offset)
        owner.scrollOffset = offset
        local first = math.floor(offset) + 1
        ApplyShift(offset, first)
        if first ~= owner.top then
            owner.top = first
            opts.paint(true)
        else
            UpdateMark()
        end
    end, { speed = opts.speed, epsilon = opts.epsilon or 0.004 })
    content:StopOnDestroy(scroller)

    local rowScroller = { scroller = scroller }

    local function CommitCurrent()
        local offset = scroller:Current()
        owner.scrollOffset = offset
        local top = math.floor(offset) + 1
        owner.top = top
        owner.paintedTop = top
        ApplyShift(offset, top)
    end

    function rowScroller:SyncPaint(fromScroller)
        scroller:SetMax(MaxOffset(), true)
        if not fromScroller and owner.top ~= owner.paintedTop then
            scroller:Sync((owner.top or 1) - 1)
        end
        CommitCurrent()
    end

    function rowScroller:SyncTo(first)
        scroller:SetMax(MaxOffset(), true)
        scroller:Sync((first or 1) - 1)
        CommitCurrent()
    end

    function rowScroller:Scrolled()
        return (owner.scrollOffset or (owner.top - 1)) + 1, opts.exactShown() or 1, opts.total() or 0
    end

    function rowScroller:Jump(first)
        scroller:SetMax(MaxOffset(), true)
        scroller:Jump((first or 1) - 1)
    end

    function rowScroller:ScrollBy(delta)
        scroller:SetMax(MaxOffset(), true)
        scroller:ScrollBy(delta)
    end

    function rowScroller:Wheel(event, step)
        local notches = Theme.WheelNotches(event)
        if notches == 0 then
            return
        end
        self:ScrollBy(notches * (step or wheelStep))
    end

    function rowScroller:Stop()
        scroller:Stop()
    end

    return rowScroller
end

--- Lays `lines` (each with a `height`) out top to bottom: sets every `line.y` and returns the total height.
function StackLines(lines)
    local total = 0
    for _, line in lines do
        line.y = total
        total = total + line.height
    end
    return total
end

--- The first and last of `lines` (laid out by StackLines) that overlap `[from, from + size)`; 0, -1 when none.
function VisibleLines(lines, from, size)
    local count = table.getn(lines)
    local lo, hi = 1, count + 1
    while lo < hi do
        local mid = math.floor((lo + hi) / 2)
        if lines[mid].y + lines[mid].height > from then
            hi = mid
        else
            lo = mid + 1
        end
    end
    if lo > count or lines[lo].y >= from + size then
        return 0, -1
    end
    local last = lo
    while last < count and lines[last + 1].y < from + size do
        last = last + 1
    end
    return lo, last
end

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

--- A row of short choices, one of them chosen (a filter's "Any, 2, 4, 6, 8+"): {key, label} each; onPick(key).
--- :Set(key) marks one. Its width is its chips'; the caller places its left and top. Given `wrapRight`, a function of
--- the x the chips have to stay left of, those that would pass it go on rows below, and its height counts the rows.
function Chips(parent, entries, onPick, height, wrapRight)
    local chips = Group(parent)
    chips:DisableHitTest()
    local rowHeight, gap = height or 24, 6
    chips.items = {}
    -- Each chip's row and its distance from the chips' left, from the widths alone: the places and the height follow
    -- from these, so the height waits for no place, and a caller may hang the chips from their bottom.
    local function Flow()
        local limit = wrapRight and wrapRight() - chips.Left()
        local places, row, x = {}, 1, 0
        for i, chip in chips.items do
            local width = chip.Width()
            if i > 1 then
                x = x + Scale(gap)
                if limit and x + width > limit then
                    row, x = row + 1, 0
                end
            end
            places[i] = { row = row, x = x }
            x = x + width
        end
        return places, row
    end
    for i, entry in entries do
        local index = i -- for the functions below: FA's Lua gives them the loop's own variable as nil once it is over
        local chip = Theme.Panel(chips, C.field, C.line)
        chip.key = entry[1]
        chip.label = Theme.Text(chip, entry[2], 12, C.muted, true)
        LayoutHelpers.AtCenterIn(chip.label, chip)
        chip.Width:Set(function() return chip.label.Width() + Scale(20) end)
        chip.Height:Set(function() return Scale(rowHeight) end)
        chip.Left:Set(function() return chips.Left() + Flow()[index].x end)
        chip.Top:Set(function() return chips.Top() + (Flow()[index].row - 1) * (Scale(rowHeight) + Scale(gap)) end)
        chip.Bottom:Set(function() return chip.Top() + chip.Height() end)
        chip.wash = Theme.Wash(chip)
        Theme.HitArea(chip, function(self, event)
            if event.Type == 'MouseEnter' then
                chip.over = true
                chips:Paint(true)
            elseif event.Type == 'MouseExit' then
                chip.over = false
                chips:Paint(true)
            elseif event.Type == 'ButtonPress' and event.Modifiers.Left then
                if chips.chosen ~= chip.key then
                    Theme.ClickSound()
                    Theme.Press(chip)
                    chips:Set(chip.key)
                    onPick(chip.key)
                end
                return true
            end
            return false
        end)
        chips.items[i] = chip
    end
    chips.Width:Set(function()
        local widest = 0
        for _, chip in chips.items do
            widest = math.max(widest, chip.Right() - chips.Left())
        end
        return widest
    end)
    chips.Height:Set(function()
        local _, rows = Flow()
        return rows * Scale(rowHeight) + (rows - 1) * Scale(gap)
    end)
    --- The width of all the chips in one row, wherever they stand: for a caller that places them by whether they fit.
    chips.RowWidth = function(self)
        local width = 0
        for i, chip in self.items do
            width = width + chip.Width() + (i > 1 and Scale(gap) or 0)
        end
        return width
    end
    --- `ease`: the mouse came or went, so the wash under it fades.
    chips.Paint = function(self, ease)
        for _, chip in self.items do
            local chosen = chip.key == self.chosen
            chip:SetColors(chosen and C.selected or C.field, chosen and C.accent or C.line)
            chip.wash:Light(chip.over and not chosen, not ease)
            Theme.SetColor(chip.label, chosen and C.accent or (chip.over and C.text or C.muted))
        end
    end
    chips.Set = function(self, key)
        self.chosen = key
        self:Paint()
    end
    --- As a click on the chip of `key`.
    chips.Pick = function(self, key)
        if self.chosen ~= key then
            self:Set(key)
            onPick(key)
        end
    end
    chips:Paint()
    return chips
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
        tab.label = Look.Metal() and Theme.TitleText(tab, Theme.Upper(entry[2]), 14, C.muted) or
            Theme.Text(tab, Look.Modern() and entry[2] or Theme.Upper(entry[2]), 14, C.muted, true)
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
        -- The quiet line the mouse lights under a tab not chosen, where the strip's own line would lie.
        tab.underline = Theme.Lightable(Theme.Underline(tab, true))
        tab.underline.Left:Set(tab.Left)
        tab.underline.Right:Set(tab.Right)
        tab.underline.Bottom:Set(tab.Bottom)
        tab.underline.Width:Set(function() return tab.underline.Right() - tab.underline.Left() end)
        tab.key = key
        Theme.HitArea(tab, function(self, event)
            if event.Type == 'MouseEnter' then
                tab.over = true
                tabs:Paint(true)
                if tabs.onHover then tabs.onHover(key) end
            elseif event.Type == 'MouseExit' then
                tab.over = false
                tabs:Paint(true)
            elseif event.Type == 'ButtonPress' and event.Modifiers.Left then
                Theme.ClickSound()
                onPick(key)
                return true
            end
            return false
        end)
        tabs.items[i] = tab
    end
    -- One underline for the strip, sliding from the tab left to the tab chosen (anim.lua); a tab's own is the quiet one
    -- under the mouse.
    -- Metal: a light tube; Modern: a rounded bar of the accent.
    local slider = Theme.Underline(tabs)
    slider.Bottom:Set(tabs.Bottom)
    slider.Left:Set(tabs.Left)
    slider.Right:Set(tabs.Left)
    slider.Width:Set(function() return slider.Right() - slider.Left() end)
    slider:DisableHitTest()
    tabs.slider = slider
    --- `ease`: the mouse came or went, so the line under it fades.
    tabs.Paint = function(self, ease)
        local chosenTab = nil
        for _, tab in self.items do
            local chosen = tab.key == self.chosen
            Theme.SetColor(tab.label, chosen and Theme.ChosenText() or (tab.over and C.text or C.muted))
            tab.underline:Light(tab.over and not chosen and not self:IsHidden(), not ease)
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
                local Anim = import('/scfa/modules/lua/ui/launcher/anim.lua')
                Anim.Run(slider, 0.24, function(t)
                    local left = math.floor(fromLeft + (to.Left() - fromLeft) * t)
                    local right = math.floor(fromRight + (to.Right() - fromRight) * t)
                    slider.Left:Set(left)
                    slider.Right:Set(right)
                end, Rest, { ease = Anim.Ease.inOut })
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
            local firstOfBlock = table.getn(lines) + 1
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
            if lines[firstOfBlock] then
                lines[firstOfBlock].block = block
            end
        end
        self.lines = lines
        self.totalHeight = StackLines(lines)
        self.paintedFirst = nil
        self.paintedLast = nil
    end
    view:SetClip(true)
    local offsetAnchor = ScrollContent(view)
    view.scrollY = 0
    view.paintedTop = 1
    view.paintedFirst = nil
    view.paintedLast = nil
    local docScroller = Anim.SmoothScroll(view, function(y)
        view.scrollY = y
        offsetAnchor:SetShift(y)
        local width = view.Right() - view.Left() - Scale(14)
        local height = math.max(0, view.Bottom() - view.Top())
        local firstLine, lastLine = VisibleLines(view.lines or {}, y, height)
        if view.wrappedFor == width and firstLine == view.paintedFirst and lastLine == view.paintedLast then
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
    offsetAnchor:StopOnDestroy(docScroller)
    local function MaxScroll()
        return math.max(0, (view.totalHeight or 0) - math.max(0, view.Bottom() - view.Top()))
    end
    function view:ResetScroll()
        self.top = 1
        self.paintedTop = 1
        self.paintedFirst = nil
        self.paintedLast = nil
        self.scrollY = 0
        offsetAnchor:SetShift(0)
        docScroller:Sync(0)
    end
    --- Scrolls so `block` (one of the blocks set) is the first line shown.
    function view:ShowBlock(block)
        if self.wrappedFor ~= self.Right() - self.Left() - Scale(14) then
            self:Wrap()
        end
        for _, line in self.lines do
            if line.block == block then
                docScroller:SetMax(MaxScroll(), true)
                docScroller:Jump(math.min(line.y or 0, MaxScroll()))
                return
            end
        end
    end
    function view:SetBlocks(blocks)
        self.blocks = blocks or {}
        self:ResetScroll()
        self.wrappedFor = -1
        self:Paint()
    end
    --- At the document's end (within a pixel), where a chat that follows its newest lines stays.
    function view:AtEnd()
        return (self.scrollY or 0) >= MaxScroll() - 1
    end
    --- Shows the document's end at once: its last line whole at the bottom, not only the top of a line near it.
    function view:ScrollToEnd()
        if self.wrappedFor ~= self.Right() - self.Left() - Scale(14) then
            self:Wrap()
        end
        docScroller:SetMax(MaxScroll(), true)
        docScroller:Sync(MaxScroll())
        self:Paint(true)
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
            cell.frame = Theme.Panel(view, C.field, C.line)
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
        row.note = Theme.Cell(parent, 12, C.subtle)
        for _, control in { row.label, row.old, row.arrow, row.new, row.change, row.note } do
            control.Depth:Set(function() return parent.Depth() + 4 end)
        end
        return row
    end
    --- The colour of a change: up green, down red, unchanged grey, mixed amber; with view.colourMode 'better', better
    --- green and worse red by the stat's polarity (grey for neither).
    local function ChangeColor(stat)
        local dir = stat.dir
        if dir and view.colourMode == 'better' then
            dir = dir * (stat.polarity or 1)
        end
        if dir == 1 then
            return C.good
        elseif dir == -1 then
            return C.bad
        elseif dir == 0 then
            return C.subtle
        end
        return C.warn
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
        row.change.Left:Set(function() return left() + Scale(392) end)
        row.change.Top:Set(y)
        row.note.Left:Set(function() return left() + Scale(470) end)
        row.note.Right:Set(function() return view.Right() - Scale(28) end)
        row.note.Top:Set(y)
        Theme.SetText(row.label, stat.label)
        if stat.isGroup then
            -- A group line of a card ("Main gun"): the changes under it are its.
            Theme.SetColor(row.label, C.accent)
            Theme.SetVisible(row.label, true)
            for _, control in { row.old, row.arrow, row.new, row.change, row.note } do
                Theme.SetVisible(control, false)
            end
            return
        end
        Theme.SetColor(row.label, C.muted)
        local newText = stat.newText or tostring(stat.new)
        Theme.SetText(row.note, stat.note or '')
        Theme.SetVisible(row.note, (stat.note or '') ~= '')
        if stat.only then
            -- A value the notes state without changing it.
            Theme.SetText(row.new, newText)
            Theme.SetColor(row.new, C.text)
            for _, control in { row.label, row.new } do
                Theme.SetVisible(control, true)
            end
            for _, control in { row.old, row.arrow, row.change } do
                Theme.SetVisible(control, false)
            end
            return
        end
        Theme.SetText(row.old, stat.oldText or tostring(stat.old))
        Theme.SetText(row.new, newText .. (stat.unit or ''))
        local color = ChangeColor(stat)
        Theme.SetColor(row.new, color)
        local tag = stat.pct or ''
        if tag == '' and stat.old and stat.new then
            if stat.old ~= 0 then
                -- One decimal at most: the engine's numbers are single floats (4.3 is 4.3000001907349).
                local share = math.floor((stat.new - stat.old) * 1000 / math.abs(stat.old) + 0.5) / 10
                local digits = share == math.floor(share) and '%d' or '%.1f'
                tag = share ~= 0 and ((share > 0 and '+' or '') .. string.format(digits, share) .. '%') or ''
            elseif stat.new > 0 then
                tag = 'new'
            end
        end
        if tag == '' then
            tag = (stat.dir == 1 and 'up') or (stat.dir == -1 and 'down') or (stat.dir == nil and 'mixed') or ''
        end
        row.change:SetTag(tag, color)
        for _, control in { row.label, row.old, row.arrow, row.new } do
            Theme.SetVisible(control, true)
        end
        Theme.SetVisible(row.change, tag ~= '')
    end
    local function HideStatPieces(row)
        for _, control in { row.label, row.old, row.arrow, row.new, row.change, row.note } do
            Theme.SetVisible(control, false)
        end
    end
    -- A unit's card: the head (icon, name, kind, the action button) and, under a line, the unit's own stat table.
    local function Head(index, line, top)
        local head = view.headRows[index]
        if not head then
            head = { stats = {} }
            head.back = Theme.Panel(view, C.raised, C.line)
            head.accent = Theme.Rect(head.back, C.accent)
            head.accent:DisableHitTest()
            head.accent.Left:Set(head.back.Left)
            head.accent.Top:Set(head.back.Top)
            head.accent.Bottom:Set(head.back.Bottom)
            head.accent.Width:Set(Scale(3))
            head.frame = Theme.Panel(head.back, C.field, C.line)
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
            head.button = Theme.Button(head.back, T('Preview in game'), function()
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
        head.back.Top:Set(function() return offsetAnchor.Top() + top + Scale(4) end)
        head.back.Height:Set(Scale(kHeadHeight + count * kStatHeight + (count > 0 and 10 or 0)))
        head.back.Width:Set(function() return head.back.Right() - head.back.Left() end)
        if data.icon and head.shownIcon ~= data.icon then
            head.shownIcon = data.icon
            head.icon:SetTexture(data.icon)
        end
        Theme.SetVisible(head.frame, data.icon ~= nil)
        head.name.Left:Set(function() return (data.icon and head.frame.Right() or head.back.Left()) + Scale(14) end)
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
        PlaceStat(row, line.stat, function() return view.Left() + indent end, function() return offsetAnchor.Top() + top end)
    end
    local function HideStat(index)
        if view.statRows[index] then
            HideStatPieces(view.statRows[index])
        end
    end
    function view:Paint(fromScroller)
        if self.wrappedFor ~= self.Right() - self.Left() - Scale(14) then
            self:Wrap()
        end
        local height = math.max(0, self.Bottom() - self.Top())
        docScroller:SetMax(MaxScroll(), true)
        if not fromScroller and self.top ~= self.paintedTop then
            -- A first line past the last one scrolls to the end, not back to the top.
            local line = self.lines[math.min(self.top, table.getn(self.lines))]
            docScroller:Sync(line and line.y or 0)
        end
        local scrollY = docScroller:Current()
        self.scrollY = scrollY
        offsetAnchor:SetShift(scrollY)
        local firstShownLine, lastShownLine = VisibleLines(self.lines, scrollY, height)
        local used = 0
        for index = firstShownLine, lastShownLine do
            local line = self.lines[index]
            local top = line.y
            used = used + 1
            local row = Row(used)
            for style, text in row do
                if style ~= 'dot' then
                    if style == line.style then
                        Theme.SetText(text, line.text)
                        local indent = line.indent or 0
                        text.Left:Set(function() return view.Left() + indent end)
                        text.Top:Set(function() return offsetAnchor.Top() + top end)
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
                    cell.frame.Top:Set(function() return offsetAnchor.Top() + top + Scale(2) end)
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
                row.dot.Top:Set(function() return offsetAnchor.Top() + top end)
            end
        end
        for i = used + 1, table.getn(self.rows) do
            for _, text in self.rows[i] do
                Theme.SetVisible(text, false)
            end
            HideIcons(i, 1)
            HideHead(i)
            HideStat(i)
        end
        self.top = firstShownLine > 0 and firstShownLine or 1
        self.paintedTop = self.top
        self.paintedFirst = firstShownLine
        self.paintedLast = lastShownLine
        self.shownLines = used
        if self.mark then
            self.mark:Update()
        end
    end
    -- The scroll bar counts in pixels: position, view height, document height.
    function view:Scrolled()
        local height = math.max(1, self.Bottom() - self.Top())
        return (self.scrollY or 0) + 1, height, math.max(height, self.totalHeight or 0)
    end
    function view:ScrollToFloat(first)
        docScroller:SetMax(MaxScroll(), true)
        docScroller:Jump((first or 1) - 1)
    end
    function view:ScrollWheel(event)
        docScroller:SetMax(MaxScroll(), true)
        docScroller:ScrollBy(Theme.WheelNotches(event) * Scale(84))
    end
    view.mark = ScrollMark(view, view)
    -- Groups take no events: the wheel goes to a transparent area over the text.
    Theme.HitArea(view, function(self, event)
        if event.Type == 'WheelRotation' then
            view:ScrollWheel(event)
            return true
        end
        return false
    end)
    return view
end

local flagPaths = {} -- positive FlagPath cache (code -> path); misses are not cached so late mounts still resolve

--- A country's flag as FAF ships them (/countries/<code>.dds, lower case), or nil for none (or FAF's "world").
function FlagPath(country)
    if country and country ~= '' then
        local code = string.lower(country)
        if code ~= 'world' then
            local cached = flagPaths[code]
            if cached then
                return cached
            end
            local path = UIUtil.UIFile('/countries/' .. code .. '.dds')
            if DiskGetFileInfo(path) then
                flagPaths[code] = path
                return path
            end
        end
    end
    return nil
end

--- A country's name as FAF's lobby says it, the code itself where FAF has no name for it, or nil for none (or FAF's
--- "world").
function CountryName(country)
    local code = string.lower(country or '')
    if code == '' or code == 'world' then
        return nil
    end
    local name = import('/lua/ui/help/tooltips-country.lua').tooltip[code]
    return name and LOC(name) or string.upper(code)
end

--- The tip that `flag`'s screen says its countries in, made the first time the mouse is on a flag there.
local function CountryTip(flag)
    local screen, frame = flag:GetParent(), flag:GetRootFrame()
    while screen:GetParent() ~= frame do
        screen = screen:GetParent()
    end
    local tip = screen.countryTip
    if not tip then
        tip = Theme.Tip(screen)
        screen.countryTip = tip
        -- The mouse sends nothing when it stays and what is under it goes: the flag's row gets another player or
        -- scrolls, its page or its dialog closes. A hidden tip gets no frames.
        tip:SetNeedsFrameUpdate(true)
        tip.OnFrame = function(self)
            local on = self.flag
            if IsDestroyed(on) or on:IsHidden() or on.country ~= self.country or on.Left() ~= self.flagLeft or
                on.Top() ~= self.flagTop then
                self:Quiet()
            end
        end
    end
    return tip
end

--- Lets a flag's picture say its country, the code in flag.country, while the mouse is on it. The mouse still does what
--- it did there: every event goes on to `under`, the Theme.HitArea that took the mouse at the flag's place (a tag's, a
--- lobby row's; nil for none), and then up the flag's parents.
function FlagTip(flag, under)
    if under then
        flag.Depth:Set(function() return under.Depth() + 1 end)
    end
    flag.HandleEvent = function(self, event)
        local tip = CountryTip(self)
        if event.Type == 'MouseMotion' then
            local name = not tip.saying and CountryName(self.country)
            if name then
                tip.flag, tip.country, tip.flagLeft, tip.flagTop = self, self.country, self.Left(), self.Top()
                tip.Depth:Set(self.Depth() + 400) -- over the flag's dialog too, which is over the screen
                tip:Say(name, C.text, self)
            end
        else
            tip:Quiet() -- the mouse comes or left, or its click opens something, or its wheel scrolls
        end
        return under and under:HandleEvent(event) or false
    end
end

--- What FAF's lobby told us about a player (FafOnline_Player: country, clan, ratings), or an empty table.
function PlayerFacts(login)
    if login and login ~= '' and rawget(_G, 'FafOnline_Player') then
        return FafOnline_Player(login) or {}
    end
    return {}
end

--- A player as the launcher shows one everywhere: flag, the picture FAF gave the player (avatars.lua), [clan] and
--- name, the name clickable (onClick(login)) when given. :Set{login=, country=, clan=, color=, avatar=} (country,
--- clan and picture from FAF's lobby when not given; avatar = false for none); :Width() follows. tag.roomRight (an
--- edge, optional): the picture is left out when the name would pass it.
function PlayerTag(parent, size, onClick)
    local Avatars = import('/scfa/modules/lua/ui/launcher/avatars.lua')
    local tag = Group(parent)
    tag:DisableHitTest()
    tag.flag = Bitmap(tag)
    LayoutHelpers.SetDimensions(tag.flag, 20, 14)
    LayoutHelpers.AtLeftIn(tag.flag, tag, 0)
    LayoutHelpers.AtVerticalCenterIn(tag.flag, tag)
    -- The picture at its own size (FAF's are 40 by 20, sharp only unscaled); a tag in small type has it smaller.
    local avatarHigh = (size or 13) >= 12 and Avatars.Height or 16
    tag.avatar = Bitmap(tag)
    tag.avatar:DisableHitTest()
    LayoutHelpers.SetDimensions(tag.avatar, avatarHigh * 2, avatarHigh)
    LayoutHelpers.AtVerticalCenterIn(tag.avatar, tag)
    Theme.SetVisible(tag.avatar, false)
    tag.clan = Theme.Text(tag, '', size or 13, C.accent)
    LayoutHelpers.AtVerticalCenterIn(tag.clan, tag)
    tag.name = Theme.Text(tag, '', size or 13, C.text)
    LayoutHelpers.AtVerticalCenterIn(tag.name, tag)
    local afterFlagVar = NewLazyVar(0)
    local afterAvatarVar = NewLazyVar(0)
    local clanGapVar = NewLazyVar(0)
    -- Placed from the start (no flag, no clan) so a tag a list makes before its first :Set has edges to draw with;
    -- LazyVar inputs avoid reallocating layout closures on every row change.
    if afterFlagVar and afterAvatarVar and clanGapVar then
        tag.avatar.Left:Set(function() return tag.Left() + afterFlagVar() end)
        tag.clan.Left:Set(function() return tag.Left() + afterAvatarVar() end)
        tag.name.Left:Set(function() return tag.clan.Right() + clanGapVar() end)
    else
        tag.avatar.Left:Set(function() return tag.Left() end)
        tag.clan.Left:Set(tag.Left)
        tag.name.Left:Set(function() return tag.clan.Right() end)
    end
    LayoutHelpers.SetHeight(tag, (size or 13) + 8)
    tag.Width:Set(function() return tag.name.Right() - tag.Left() end)
    local flagCountry, flagPath, hasClan = nil, nil, false
    local avatarPath = nil
    -- The flag, then the picture, then the clan: each takes its room only when it is there.
    local function Place()
        local afterFlag = flagPath and Scale(26) or 0
        local afterAvatar = afterFlag + (avatarPath and Scale(avatarHigh * 2 + 6) or 0)
        if afterFlagVar and afterAvatarVar then
            afterFlagVar:Set(afterFlag)
            afterAvatarVar:Set(afterAvatar)
        else
            tag.avatar.Left:Set(function() return tag.Left() + afterFlag end)
            tag.clan.Left:Set(function() return tag.Left() + afterAvatar end)
        end
    end
    -- In a column or a row with something after the name (tag.roomRight, the edge the tag may reach): whether flag,
    -- picture, clan and name fit before it. The picture gives way first, the name never.
    local function Fits()
        if not tag.roomRight then
            return true
        end
        local need = (flagPath and Scale(26) or 0) + Scale(avatarHigh * 2 + 6) + tag.clan.Width() +
            (hasClan and Scale(5) or 0) + tag.name.Width()
        return tag.Left() + need <= tag.roomRight()
    end
    local function ShowAvatar(self)
        if not self.avatarUrl then
            if avatarPath ~= nil then
                avatarPath = nil
                Place()
                Theme.SetVisible(self.avatar, false)
            end
            return
        end
        local path = Avatars.Get(self.avatarUrl, self)
        if path and not Fits() then
            path = nil
        end
        if path ~= avatarPath then
            if path then
                self.avatar:SetTexture(path)
                LayoutHelpers.SetDimensions(self.avatar, avatarHigh * 2, avatarHigh)
            end
            avatarPath = path
            Place()
        end
        Theme.SetVisible(self.avatar, path ~= nil)
    end
    --- Its picture finished downloading (avatars.lua).
    tag.AvatarCame = ShowAvatar
    tag.Set = function(self, player)
        local country, clan = player and player.country, player and player.clan
        if player and (country == nil or clan == nil) then
            local facts = PlayerFacts(player.login)
            country = country or facts.country
            clan = clan or facts.clan
        end
        self.login = player and player.login or nil
        self.color = player and player.color or C.text
        -- Keep looking up missing flags, but do not reload a texture already on this tag.
        local flag = (country == flagCountry and flagPath) or FlagPath(country)
        if flag ~= flagPath then
            if flag then
                self.flag:SetTexture(flag)
                LayoutHelpers.SetDimensions(self.flag, 20, 14)
            end
            flagPath = flag
            Place()
        end
        flagCountry = country
        self.flag.country = country
        Theme.SetVisible(self.flag, flag ~= nil)
        local avatar = player and player.avatar
        if player and avatar == nil then
            avatar = Avatars.Of(player.login)
        end
        self.avatarUrl = avatar or nil
        clan = clan or ''
        Theme.SetText(self.clan, clan ~= '' and ('[' .. clan .. ']') or '')
        local nowHasClan = clan ~= ''
        if hasClan ~= nowHasClan then
            hasClan = nowHasClan
            if clanGapVar then
                clanGapVar:Set(hasClan and Scale(5) or 0)
            else
                self.name.Left:Set(function() return self.clan.Right() + (hasClan and Scale(5) or 0) end)
            end
        end
        Theme.SetText(self.name, self.login or '')
        Theme.SetColor(self.name, self.color)
        ShowAvatar(self) -- after the texts: it asks whether it fits beside them
    end
    local area = nil
    if onClick then
        area = Theme.HitArea(tag, function(self, event)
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
    FlagTip(tag.flag, area)
    return tag
end

-- What is open over the page now, the newest last: the covers of dialogs (Modal, with their panel) and of lists
-- (Dropdown).
local covers = {}

--- Those still there: one that went with its screen drops out here.
local function OpenCovers()
    for i = table.getn(covers), 1, -1 do
        local cover = covers[i]
        if IsDestroyed(cover) or (cover.root and cover.root.scfaLeaving) then -- gone, or fading out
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

--- Whether a dialog on `root` or a list (Dropdown) is open: a screen that is built again takes both along.
function OpenOver(root)
    for _, cover in OpenCovers() do
        if not cover.panel or cover.root == root then
            return true
        end
    end
    return false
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

local function CoverBoxes(includeDropdowns)
    local boxes = {}
    local frame = GetFrame(0)
    for _, cover in OpenCovers() do
        if includeDropdowns or cover.panel then
            local box = (cover.panel and cover.see and not IsDestroyed(cover.panel)) and cover.panel or frame
            table.insert(boxes, box.Left())
            table.insert(boxes, box.Top())
            table.insert(boxes, box.Right())
            table.insert(boxes, box.Bottom())
        end
    end
    return boxes
end

--- What the open dialogs cover, in pixels: left, top, right and bottom of each in one list; the whole screen for a
--- dimmed one, the panel for one made with opts.see.
function ModalBoxes()
    return CoverBoxes(false)
end

--- What open dialogs and dropdown covers take in pixels for touch menu routing (left, top, right, bottom of each):
--- the whole screen for dimmed modals or full-screen dropdown catchers, and the panel for `opts.see` modals.
function MenuCoverBoxes()
    return CoverBoxes(true)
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
    local panel = opts.bare and Group(cover) or Theme.Panel(cover, C.panel, C.lineStrong, 'pop')
    local roomWide, roomHigh = FrameUnits()
    LayoutHelpers.SetDimensions(panel, math.min(width, roomWide - 16), math.min(height, roomHigh - 16))
    LayoutHelpers.AtCenterIn(panel, root)
    panel.Depth:Set(function() return cover.Depth() + 1 end)
    if not opts.bare then
        Theme.Brackets(panel, C.accent, true)
    end
    cover.panel = panel
    cover.root = root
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
    -- ui.lua builds on this file, so it is looked up when a message opens
    local UI = import('/scfa/modules/lua/ui/core/ui.lua')
    local cover = UI.Dialog(root, { width = 520, height = 190, children = {
        { 'title', text = title, size = 16, color = C.text, at = { left = 24, top = 20 } },
        -- down to the button
        { 'paragraph', text = text, size = 13, color = C.muted, maxLines = 4, at = { left = 24, right = 24, top = 60 } },
        { 'button', label = T('OK'), kind = 'primary', width = 120, at = { right = 24, bottom = 20 },
            onClick = function(dialog) dialog:Close() end },
    } })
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

--- Lets a finger dragged over `area` take `list` along (docs/playing/TOUCH_CONTROLS.md, "Menus"): area says what
--- FAF's own lists say of themselves. list:Scrolled() -> first, shown, total; ScrollTo(first) shows it from that row on.
--- Lists with sub-row scrolling (`smooth == true`, `ScrollToFloat`, or `Jump`) also expose `area.ScrollTouch` for 1:1
--- pixel drags and inertial fling glides; its 'stop' answers whether the list was gliding, as the tap that stops a list
--- clicks nothing (TouchMenus.cpp).
function FollowFinger(area, list, ScrollTo, smooth)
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
    if smooth == true or list.ScrollToFloat ~= nil or list.Jump ~= nil then
        local flingKey = {}
        local boostKey = {}
        local function AreaHeight()
            local h = area.Height and area.Height() or 0
            if h <= 0 and area.Top and area.Bottom then
                h = area.Bottom() - area.Top()
            end
            return h
        end
        local function StopFling()
            return Anim.StopFollow ~= nil and Anim.StopFollow(flingKey) == true
        end
        local function SetBoost(on)
            if Anim.Boost then
                Anim.Boost(boostKey, on)
            end
        end
        area.ScrollTouch = function(self, mode, value)
            if mode == 'stop' then
                local gliding = StopFling()
                SetBoost(false)
                return gliding
            elseif mode == 'drag' then
                StopFling()
                SetBoost(true)
                local first, shown, total = list:Scrolled()
                local height = AreaHeight()
                if shown > 0 and height > 0 and total > shown then
                    local maxFirst = math.max(1, total - shown + 1)
                    local nextFirst = math.max(1, math.min(first - (value or 0) * (shown / height), maxFirst))
                    ScrollTo(nextFirst)
                end
            elseif mode == 'fling' then
                SetBoost(false)
                if Anim.Fling then
                    Anim.Fling(flingKey, value, {
                        getState = function()
                            local cur, curShown, curTotal = list:Scrolled()
                            local curH = AreaHeight()
                            local curMax = math.max(1, curTotal - curShown + 1)
                            local pxPerUnit = (curShown > 0 and curH > 0) and (curH / curShown) or 0
                            return cur, 1, curMax, pxPerUnit
                        end,
                        apply = ScrollTo,
                    })
                else
                    StopFling()
                end
            end
        end
        if list.ScrollWheel then
            local origWheel = list.ScrollWheel
            list.ScrollWheel = function(self, ...)
                StopFling()
                return origWheel(self, unpack(arg))
            end
        end
        local prevDestroy = area.OnDestroy
        area.OnDestroy = function(self)
            StopFling()
            SetBoost(false)
            if prevDestroy then
                prevDestroy(self)
            end
        end
    end
end

--- A thin scrollbar along `area`'s right edge for a list with `Scrolled()` -> first, shown, total, a `top` (its first
--- row) and `Paint()`. The thumb can be dragged, a click on the track moves the thumb's middle there, and the bar
--- widens under the mouse; a list may give `ScrollTo(first)` for anything more than `top` and `Paint`.
--- Optional `host` parents the bar (`track`, `thumb`, `hit`) along `host.Right` (unclipped, in an outer gutter) while
--- keeping its vertical bounds and touch scrolling on `area`.
function ScrollMark(area, list, host)
    local bar = host or area
    local track = Theme.Rect(bar, C.line)
    track.Right:Set(bar.Right)
    track.Top:Set(area.Top)
    track.Bottom:Set(area.Bottom)
    track.Width:Set(Scale(3))
    track.Height:Set(function() return track.Bottom() - track.Top() end)
    track:DisableHitTest()
    local thumb = Theme.Rect(bar, C.accent)
    thumb.Right:Set(bar.Right)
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
        local _, shown, total = list:Scrolled()
        local last = math.max(1, total - shown + 1)
        local room = math.max(1, track.Height() - mark.size)
        local share = math.max(0, math.min(1, (y - track.Top()) / room))
        if list.ScrollToFloat then
            return 1 + share * (last - 1)
        end
        return math.max(1, math.min(math.floor(last), math.floor(share * (last - 1) + 1.5)))
    end
    local function ScrollTo(first)
        if list.ScrollToFloat then
            list:ScrollToFloat(first)
        elseif list.ScrollTo then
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
    local hit = Theme.Rect(bar, C.clear)
    hit.Right:Set(bar.Right)
    hit.Top:Set(area.Top)
    hit.Bottom:Set(area.Bottom)
    hit.Width:Set(Scale(12))
    hit.Depth:Set(function() return area.Depth() + 40 end)
    hit.HandleEvent = function(self, event)
        local _, _, scrolls = Range()
        if not scrolls then
            return false
        end
        if event.Type == 'WheelRotation' then
            if area.ScrollTouch then
                area:ScrollTouch('stop', 0)
            end
            if list.ScrollWheel then
                list:ScrollWheel(event)
                return true
            elseif list.ScrollToFloat then
                local notches = Theme.WheelNotches(event)
                list:ScrollToFloat(list:Scrolled() + notches * 3)
                return true
            elseif list.ScrollTo then
                local first = list:Scrolled()
                list:ScrollTo(first + (event.WheelRotation > 0 and -3 or 3))
                return true
            end
        elseif event.Type == 'MouseEnter' then
            over = true
            Style()
        elseif event.Type == 'MouseExit' then
            over = false
            Style()
        elseif event.Type == 'ButtonPress' and event.Modifiers.Left then
            if area.ScrollTouch then
                area:ScrollTouch('stop', 0)
            end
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
            Anim.Boost(mark, true)
            local Dragger = import('/lua/maui/dragger.lua').Dragger
            local drag = Dragger()
            drag.OnMove = function(dragSelf, x, moveY)
                mark:DragTo(moveY)
            end
            drag.OnRelease = function(dragSelf, x, upY)
                dragging = false
                mark.drag = nil
                Anim.Boost(mark, false)
                Style()
                dragSelf:Destroy()
            end
            drag.OnCancel = function(dragSelf)
                dragging = false
                mark.drag = nil
                Anim.Boost(mark, false)
                Style()
                dragSelf:Destroy()
            end
            mark.drag = drag
            import('/lua/maui/dragger.lua').PostDragger(self:GetRootFrame(), event.KeyCode, drag)
            return true
        end
        return false
    end
    hit.OnDestroy = function(self)
        Anim.Boost(mark, false)
        if mark.drag then
            local drag = mark.drag
            mark.drag = nil
            drag:Destroy()
        end
    end
    if host then
        -- A finger looks for the list from what is under it up, and the bar isn't in `area`: it says what `area` does.
        for _, name in { 'IsScrollable', 'GetScrollValues', 'ScrollLines', 'ScrollTouch' } do
            local answer = area[name]
            if answer then
                hit[name] = function(self, a, b) return answer(area, a, b) end
            end
        end
    end
    mark.hit = hit

    local lastTop, lastSize, lastHeight
    local thumbTopVar = NewLazyVar(0)
    if thumbTopVar then
        thumb.Top:Set(function() return track.Top() + thumbTopVar() end)
    end
    mark.Update = function(self)
        local first, shown, total = list:Scrolled()
        local visible = total > shown
        Theme.SetVisible(track, visible)
        Theme.SetVisible(thumb, visible)
        Theme.SetVisible(hit, visible)
        if visible then
            local height = track.Height()
            local size = math.max(Scale(16), math.floor(height * shown / total))
            local span = math.max(0.0001, total - shown)
            local top = math.floor((height - size) * math.max(0, math.min(1, (first - 1) / span)) + 0.5)
            self.size = size
            if top ~= lastTop or size ~= lastSize or height ~= lastHeight then
                lastTop, lastSize, lastHeight = top, size, height
                if thumbTopVar then
                    thumbTopVar:Set(top)
                else
                    thumb.Top:Set(function() return track.Top() + top end)
                end
                thumb.Height:Set(size)
            end
        else
            lastTop, lastSize, lastHeight = nil, nil, nil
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
    sort.Set = function(self, column, down)
        self.column = column
        self.down = down and true or false
        if pref then
            Prefs.SetToCurrentProfile(pref, { column = self.column or false, down = self.down })
            if rawget(_G, 'SavePreferences') then
                SavePreferences()
            end
        end
    end
    --- A click on a column's title: up, then down, then the list's own order again.
    sort.Click = function(self, column)
        if self.column ~= column then
            self:Set(column, false)
        elseif not self.down then
            self:Set(column, true)
        else
            self:Set(nil, false)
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
    -- Sort the original positions, then reuse that array for the result. A large replay
    -- list needs two arrays instead of a temporary table for every replay.
    local sorted, values = {}, {}
    for index, item in items do
        sorted[index] = index
        values[index] = SortValue(key(item))
    end
    table.sort(sorted, function(a, b)
        local x, y = values[a], values[b]
        if x == y then
            return a < b
        elseif x == nil or y == nil then
            return y == nil
        elseif type(x) ~= type(y) then
            return (type(x) == 'number') ~= down
        elseif down then
            return x > y
        end
        return x < y
    end)
    for index, original in sorted do
        sorted[index] = items[original]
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
            return math.min(left() + label:GetStringAdvance(Theme.Upper(T(title))) + Scale(4), right() - arrow.Width())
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
--- onPick(item, double). A title is in English (Mark) and shows in the player's language (lang.lua); sorting goes by
--- the English. A column with kind = 'player' draws a PlayerTag (flag, [clan], name) from text(item), which
--- then gives { login, country, clan, color } (or nil); the launcher's lists show players that way everywhere. A column
--- with kind = 'badge' draws a Theme.Tag from text(item), which gives { text, color } (or nil for none).
--- One text column can supply mapThumbnail(item), a map folder to preview beside the text of visible rows only.
--- opts.onContext(item, row, event) opens a menu after a right-click selects the row without activating it.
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
    local mapColumn
    for c, column in columns do
        if column.mapThumbnail then
            mapColumn = c
        end
    end
    local rowHeight = opts.rowHeight or (mapColumn and 38) or Theme.RowHeight()

    local header = Group(list)
    LayoutHelpers.AtLeftTopIn(header, list, 0, 0)
    header.Right:Set(list.Right)
    LayoutHelpers.SetHeight(header, Theme.Touch() and sortable and 30 or 22)
    local body = Group(list)
    body.Left:Set(list.Left)
    body.Right:Set(function() return list.Right() - Scale(10) end)
    body.Top:Set(function() return header.Bottom() + Scale(4) end)
    body.Bottom:Set(list.Bottom)
    body:SetClip(true)
    local content = ScrollContent(body)
    list.body = body
    list.content = content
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
            local advance = titles[i] and titles[i]:GetStringAdvance(Theme.Upper(T(columns[i][1]))) or 0
            least[i] = math.max(advance + Scale(i == mapColumn and 56 or 18), Scale(columns[i].least or 0))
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
    -- The header and all visible cells in a column use the same two layout functions.
    local leftEdges, rightEdges = {}, {}
    local function Edge(index, last)
        return function()
            Layout(body.Width())
            local left = body.Left() + starts[index]
            if widths[index] <= 0 then
                return left
            end
            if last then
                return left + widths[index] - Scale(6)
            end
            return left + Scale(10)
        end
    end
    for index, column in columns do
        titles[index] = Theme.Cell(header, 10, C.subtle, true)
        leftEdges[index] = Edge(index, false)
        rightEdges[index] = Edge(index, true)
    end
    local sortPaints = {}
    local rowScroller
    for index, column in columns do
        local title = titles[index]
        LayoutHelpers.AtVerticalCenterIn(title, header)
        title:SetText(Theme.Upper(T(column[1])))
        if sortable and column.sort ~= false then
            table.insert(sortPaints, SortTitle(header, title, column[1], leftEdges[index],
                rightEdges[index], list.sort, function()
                    rowScroller:SyncTo(1)
                    list:Paint()
                end))
        else
            title.Left:Set(leftEdges[index])
            title.Right:Set(rightEdges[index])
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

    local function ExactShown()
        return math.max(1, body.Height() / math.max(1, Scale(rowHeight)))
    end

    local function PaintRowColor(row)
        local selected = row.item and row.item.key == list.selectedKey
        local color = selected and C.selected or (row.item and list.hoverRow == row and Theme.HoverFill() or C.clear)
        if color ~= row.rowColor then
            row.rowColor = color
            row:SetSolidColor(color)
        end
    end

    local function UpdateHover()
        if opts.onHover then
            local item = list.hoverRow and list.hoverRow.item or nil
            local key = item and item.key or nil
            if key ~= list.hoverKey then
                list.hoverKey = key
                opts.onHover(item, item and list.hoverRow or nil)
            end
        end
    end

    local ringBuffer = opts.ringBuffer == true
    local function MakeRow(index)
        local row = Theme.Rect(content, C.clear)
        row.rowColor = C.clear
        local function CellDepth() return row.Depth() + 1 end
        row.Left:Set(content.Left)
        row.Right:Set(content.Right)
        if ringBuffer then
            local offsetPx = (index - 1) * Scale(rowHeight)
            local offsetVar = NewLazyVar(offsetPx)
            row.offsetVar = offsetVar
            row.offsetPx = offsetPx
            row.place = index
            if offsetVar then
                row.Top:Set(function() return content.Top() + offsetVar() end)
            else
                row.Top:Set(function() return content.Top() + row.offsetPx end)
            end
        else
            row.Top:Set(function() return content.Top() + (index - 1) * Scale(rowHeight) end)
        end
        LayoutHelpers.SetHeight(row, rowHeight)
        row.Width:Set(function() return row.Right() - row.Left() end)
        row.cells = {}
        for c, column in columns do
            local cell
            if column.kind == 'player' then
                cell = PlayerTag(row, 13)
                cell.Left:Set(leftEdges[c])
                cell.roomRight = rightEdges[c] -- the player's picture shows only while the name stays in its column
            elseif column.kind == 'badge' then
                cell = Theme.Tag(row, '', C.muted)
                cell.Left:Set(leftEdges[c])
                cell.roomRight = rightEdges[c] -- what the tag may take: its column, as a text cell's
            else
                cell = Theme.Cell(row, 13, column[4] or C.text)
                cell.Left:Set(leftEdges[c])
                cell.Right:Set(rightEdges[c])
                if c == mapColumn then
                    local frame = Theme.Panel(row, C.field, C.line)
                    LayoutHelpers.SetDimensions(frame, 32, 32)
                    frame.Left:Set(leftEdges[c])
                    LayoutHelpers.AtVerticalCenterIn(frame, row)
                    MapPicture(frame)
                    row.mapFrame = frame
                    cell.Left:Set(function() return math.min(frame.Right() + Scale(6), cell.Right()) end)
                elseif column.thumbnail then
                    local left = leftEdges[c]
                    row.thumbnail = Thumbnail(row, 22, left)
                    cell.Left:Set(function() return left() + Scale(28) end)
                end
            end
            LayoutHelpers.AtVerticalCenterIn(cell, row)
            cell.Depth:Set(CellDepth)
            row.cells[c] = cell
        end
        row.HandleEvent = function(self, event)
            if event.Type == 'WheelRotation' then
                list:ScrollWheel(event)
                return true
            end
            -- A row the mouse leaves after its item went (a game that closed) still stops being the one under it.
            if event.Type == 'MouseExit' then
                local over = list.hoverRow
                -- In a ring the rows may have moved on since the mouse came: another one is lit in this one's place.
                if over and (ringBuffer or over == self) then
                    list.hoverRow = false
                    PaintRowColor(over)
                    UpdateHover()
                end
                return false
            end
            if not self.item then
                return false
            end
            if event.Type == 'MouseEnter' then
                local prevHover = list.hoverRow
                list.hoverRow = self
                if prevHover and prevHover ~= self then
                    PaintRowColor(prevHover)
                end
                PaintRowColor(self)
                UpdateHover()
            elseif event.Type == 'ButtonPress' or event.Type == 'ButtonDClick' then
                local context = event.Modifiers.Right and opts.onContext
                if not event.Modifiers.Left and not context then return false end
                local item = self.item
                list.selectedKey = item.key
                list:Paint()
                onPick(item, not context and event.Type == 'ButtonDClick', self)
                if context then context(item, self, event) end
                return true
            end
            return false
        end
        return row
    end

    function list:EnsureRows()
        local wanted = VisibleCount() + 2
        local count = table.getn(self.rows)
        -- The existing rows already follow the body's edges. Only the tail changes on resize.
        for i = count, wanted + 1, -1 do
            local row = self.rows[i]
            if self.hoverRow == row then
                self.hoverRow = false
            end
            table.remove(self.rows)
            row:Destroy()
        end
        for i = count + 1, wanted do
            table.insert(self.rows, MakeRow(i))
        end
        if ringBuffer and table.getn(self.rows) ~= count then
            for _, row in self.rows do
                row.boundKey = nil
            end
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

    rowScroller = RowScroller(list, content, {
        exactShown = ExactShown,
        total = function() return table.getn(list.items) end,
        pitch = function() return Scale(rowHeight) end,
        paint = function(fromScroller) list:Paint(fromScroller) end,
    })

    function list:SetItems(items)
        -- New content fades in row by row; the same list painted again (a refresh) doesn't.
        local fresh = items ~= self.items and table.getn(items) > 0 and table.getn(self.items or {}) == 0
        self.items = items
        self:Paint()
        if fresh then
            Anim.RowsIn(self.rows, 14)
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
        return rowScroller:Scrolled()
    end

    local function BindRow(row, item, selected)
        if row.mapFrame then
            local visible = item ~= nil and row.mapFrame.Right() <= row.cells[mapColumn].Right()
            Theme.SetVisible(row.mapFrame, visible)
            row.mapFrame:SetMap(visible and columns[mapColumn].mapThumbnail(item) or nil)
        end
        if item then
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
        end
    end

    function list:Paint(fromScroller)
        self:EnsureRows()
        self:Arrange()
        rowScroller:SyncPaint(fromScroller)
        for _, paint in sortPaints do
            paint()
        end
        if ringBuffer then
            local rowCount = table.getn(self.rows)
            local pitch = Scale(rowHeight)
            -- The mouse rests on a place of the list, and the engine says nothing when another row moves under it.
            local over = self.hoverRow and self.hoverRow.place
            if over then
                self.hoverRow = over <= rowCount and self.rows[math.mod(self.top + over - 2, rowCount) + 1] or false
            end
            for i = 1, rowCount do
                local itemIndex = self.top + i - 1
                local row = self.rows[math.mod(itemIndex - 1, rowCount) + 1]
                row.place = i
                local item = self.shown[itemIndex]
                local wantPx = (i - 1) * pitch
                if row.offsetPx ~= wantPx then
                    row.offsetPx = wantPx
                    if row.offsetVar then
                        row.offsetVar:Set(wantPx)
                    end
                end
                local key = item and item.key or false
                local selected = item ~= nil and key == self.selectedKey
                if not (fromScroller and row.item == item and row.boundKey == key and row.boundSelected == selected) then
                    row.item = item
                    row.boundKey = key
                    row.boundSelected = selected
                    BindRow(row, item, selected)
                end
                PaintRowColor(row)
            end
        else
            for i, row in self.rows do
                local item = self.shown[self.top + i - 1]
                row.item = item
                BindRow(row, item, item ~= nil and item.key == self.selectedKey)
                PaintRowColor(row)
            end
        end
        -- The item under the mouse changes with the mouse, and also when the list moves under it.
        UpdateHover()
        if self.mark then
            self.mark:Update()
        end
    end

    function list:ScrollLines(axis, delta)
        rowScroller:ScrollBy(delta)
    end

    function list:ScrollWheel(event)
        rowScroller:Wheel(event)
    end

    function list:ScrollToFloat(first)
        rowScroller:Jump(first)
    end

    function list:ScrollSetTop(axis, top)
        rowScroller:Jump(math.floor(top or 1))
    end
    function list:ResetScroll()
        rowScroller:SyncTo(1)
    end

    list.mark = ScrollMark(body, list, list)
    Theme.WheelArea(body, function(_, _, event)
        list:ScrollWheel(event)
    end)
    return list
end

--- Cards in rows over `area`, scrolled by `view.top` rows (0 at the first) with view:Paint(): the wheel, a finger that
--- takes the rows along, and in a low window a scroll bar, beside which the cards grow to fill the area.
function CardList(area, view, opts)
    opts = opts or {}
    local low = Theme.Low()
    area:SetClip(true)
    local offsetAnchor = ScrollContent(area)
    local cards = { shown = 1, total = 0, exactShown = 1, down = 1, rowPitchPx = 1, scrollOffset = 0,
        syncedTop = view.top or 0, offsetTop = offsetAnchor.Top }
    local mark
    local scroller = Anim.SmoothScroll(cards, function(offset)
        cards.scrollOffset = offset
        local firstRow = math.floor(offset)
        local subPx = math.floor((offset - firstRow) * math.max(1, cards.rowPitchPx) + 0.5)
        offsetAnchor:SetShift(subPx)
        if firstRow ~= view.top then
            view.top = firstRow
            cards.syncedTop = firstRow
            view:Paint()
        elseif mark then
            mark:Update()
        end
    end, { speed = opts.speed, epsilon = opts.epsilon or 0.001 })
    offsetAnchor:StopOnDestroy(scroller)
    function cards:Scrolled()
        return self.scrollOffset + 1, self.exactShown or self.shown, self.total
    end
    function cards:ScrollTo(first)
        scroller:SetMax(math.max(0, self.total - (self.exactShown or self.shown)), true)
        scroller:Jump((first or 1) - 1)
    end
    function cards:ScrollToFloat(first)
        scroller:SetMax(math.max(0, self.total - (self.exactShown or self.shown)), true)
        scroller:Jump((first or 1) - 1)
    end
    function cards:Reset()
        view.top = 0
        self.syncedTop = 0
        self.scrollOffset = 0
        scroller:Sync(0)
        offsetAnchor:SetShift(0)
        if mark then
            mark:Update()
        end
    end
    view.ResetScroll = function()
        cards:Reset()
    end
    function cards:Wheel(event)
        local notches = Theme.WheelNotches(event)
        if notches == 0 then
            return
        end
        scroller:SetMax(math.max(0, self.total - (self.exactShown or self.shown)), true)
        local step = opts.wheelStep
        if not step and opts.wheelUnits then
            step = math.max(0.25, math.min(0.9, Scale(opts.wheelUnits) / math.max(1, self.rowPitchPx)))
        end
        scroller:ScrollBy(notches * (step or 0.65))
    end
    cards.ScrollWheel = cards.Wheel
    Theme.WheelArea(area, function(_, _, event)
        cards:Wheel(event)
    end)
    mark = low and ScrollMark(area, cards) or nil
    if not mark then
        FollowFinger(area, cards, function(first) cards:ScrollTo(first) end)
    end
    --- The area shows `shown` rows of `total`.
    function cards:Rows(shown, total, exactShown, rowPitchPx)
        self.shown, self.total = shown, total
        self.exactShown = exactShown or shown
        if rowPitchPx then
            self.rowPitchPx = rowPitchPx
        end
        local maxOffset = math.max(0, total - self.exactShown)
        scroller:SetMax(maxOffset, true)
        if (view.top or 0) ~= self.syncedTop then
            scroller:Sync(view.top or 0)
        end
        self.scrollOffset = scroller:Current()
        view.top = math.floor(self.scrollOffset)
        self.syncedTop = view.top
        local subPx = math.floor((self.scrollOffset - view.top) * math.max(1, self.rowPitchPx) + 0.5)
        offsetAnchor:SetShift(subPx)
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
        local exactRows = math.max(1, high / math.max(1, down))
        self:Rows(rows, math.ceil(count / perRow), exactRows, down)
        local firstRow = math.floor(self.scrollOffset)
        local allocRows = math.max(rows + 1, math.ceil(exactRows) + 1)
        return firstRow * perRow, perRow * allocRows, function(card, i)
            local slot = i - 1
            card.Left:Set(function() return area.Left() + math.mod(slot, perRow) * across end)
            card.Top:Set(function() return offsetAnchor.Top() + math.floor(slot / perRow) * down end)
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
    local panel = Theme.Panel(catcher, C.panel, C.lineStrong, 'pop')
    panel.Depth:Set(function() return catcher.Depth() + 1 end)
    LayoutHelpers.SetDimensions(panel, math.min(frameWidth, opts.width or
        math.max(120, LayoutHelpers.InvScaleNumber(anchor.Width()))), shown * rowHeight + 8)
    -- Under the anchor's left edge; moved left when it would run past the screen's right (a status bar's corner).
    panel.Left:Set(function()
        return math.max(frame.Left(), math.min(opts.mouseX or anchor.Left(), frame.Right() - panel.Width()))
    end)
    panel.Top:Set(function()
        local below = (opts.mouseY or anchor.Bottom()) + Scale(2)
        if below + panel.Height() > frame.Bottom() then
            return math.max(frame.Top(), (opts.mouseY or anchor.Top()) - Scale(2) - panel.Height())
        end
        return below
    end)
    local viewport = Group(panel)
    viewport:DisableHitTest()
    viewport.Left:Set(function() return panel.Left() + 1 end)
    viewport.Right:Set(function() return panel.Right() - 1 end)
    viewport.Top:Set(function() return panel.Top() + Scale(4) end)
    viewport.Bottom:Set(function() return panel.Bottom() - Scale(4) end)
    Theme.SizeFromEdges(viewport)
    viewport:SetClip(true)
    local content = ScrollContent(viewport)
    local list = { top = 1, paintedTop = 1, scrollOffset = 0 }
    local rows = {}
    table.insert(covers, catcher)
    local rowScroller
    local function Close()
        if rowScroller then
            rowScroller:Stop()
        end
        if not IsDestroyed(catcher) then
            catcher:Destroy()
        end
    end
    function list:Scrolled()
        return rowScroller:Scrolled()
    end
    function list:Paint(fromScroller)
        rowScroller:SyncPaint(fromScroller)
        for i, row in rows do
            local item = items[self.top + i - 1]
            row.item = item
            Theme.SetVisible(row, item ~= nil)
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
    rowScroller = RowScroller(list, content, {
        exactShown = function() return shown end,
        total = function() return count end,
        pitch = function() return Scale(rowHeight) end,
        paint = function(fromScroller) list:Paint(fromScroller) end,
        wheelStep = 2.0,
        speed = 18,
    })
    function list:ScrollToFloat(first)
        rowScroller:Jump(first)
    end
    function list:ScrollWheel(event)
        rowScroller:Wheel(event)
    end
    local rowSlots = count > shown and (shown + 1) or shown
    for loopRow = 1, rowSlots do
        -- Lua 5.0 keeps one loop variable for every pass: a closure needs its own copy.
        local i = loopRow
        local row = Theme.Rect(content, C.clear)
        row.Left:Set(content.Left)
        row.Right:Set(content.Right)
        row.Top:Set(function() return content.Top() + (i - 1) * Scale(rowHeight) end)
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
                list:ScrollWheel(event)
                return true
            elseif event.Type == 'MouseEnter' then
                self:SetSolidColor(Theme.HoverFill())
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
