-- What the launcher downloads, in its top bar: the file, how far it is (percent and a thin bar), and, while the
-- network is down, that it waits and when it tries again (the download goes on from where it stopped; the engine
-- side is src/update/ResumableDownload.cpp). A tip on hover lists every download under way. From: FAF's game files
-- kept current (FafGameFiles_UpdateState), the game files of a replay's version (FafGameFiles_State), this engine's
-- update (ScfaUpdate_State), and the maps, mods and replays from FAF's vault (FafLibrary_Downloads). Hidden while
-- nothing downloads.

local LayoutHelpers = import('/lua/maui/layouthelpers.lua')
local Group = import('/lua/maui/group.lua').Group
local Theme = import('/scfa/modules/lua/ui/launcher/theme.lua')
local Lang = import('/scfa/modules/lua/ui/launcher/lang.lua')
local T, Mark = Lang.T, Lang.Mark
local C = Theme.Colors
local Scale = Theme.Scale

local kWidth = 236
local kUpdateSeconds = 0.25

--- A size for the player: 820 KB, 12.4 MB, 1.21 GB.
function Bytes(n)
    n = n or 0
    if n >= 1024 * 1024 * 1024 then
        return T('%.2f GB', n / (1024 * 1024 * 1024))
    elseif n >= 1024 * 1024 then
        return T('%.1f MB', n / (1024 * 1024))
    end
    return T('%d KB', math.floor(n / 1024))
end

--- How far a download is, 0 to 100 (100 only once all of it came), or nil while its size isn't known.
function Percent(received, total)
    if not total or total <= 0 then
        return nil
    end
    local percent = math.floor(100 * (received or 0) / total)
    if percent >= 100 and (received or 0) < total then
        return 99
    end
    return math.min(100, percent)
end

--- An engine task's state (FafGameFiles_UpdateState and the like) as a download, or nil while it downloads nothing.
local function FromTask(state, group)
    if type(state) ~= 'table' or state.state ~= 'working' or (state.item or '') == '' then
        return nil
    end
    return { group = group, name = state.item, index = state.index or 0, count = state.count or 0,
        received = state.received or 0, total = state.total or 0, waiting = state.waiting, retryIn = state.retryIn }
end

local kLibraryGroups = { map = Mark('Map'), mod = Mark('Mod'), replay = Mark('Replay') }
local kFeaturedModNames = { coop = Mark('Co-op'), tutorials = Mark('Tutorials'), nomads = Mark('Nomads') }

--- Every download under way, from the states the engine gives (`sources`: latest, files, update, library); the
--- first is the one the bar shows: FAF's game files, then the update, a replay's game files, the vault's.
function Entries(sources)
    local list = {}
    local function Add(entry)
        if entry then
            table.insert(list, entry)
        end
    end
    Add(FromTask(sources.latest, T('FAF game files')))
    Add(FromTask(sources.update, T('Update %s', tostring(sources.update and sources.update.key or ''))))
    if sources.files then
        local key = tostring(sources.files.key or '')
        if string.find(key, '^mod%-') then
            local mod = string.sub(key, 5)
            local name = kFeaturedModNames[mod] and T(kFeaturedModNames[mod]) or mod
            Add(FromTask(sources.files, T('%s game files', name)))
        else
            local _, _, version = string.find(key, '%-(%d+)$')
            Add(FromTask(sources.files, T('Game files %s for a replay', version or '')))
        end
    end
    for _, job in sources.library or {} do
        Add({ group = T(kLibraryGroups[job.kind] or Mark('Download')), name = job.name or '', index = 0, count = 0,
            received = job.received or 0, total = job.total or 0, waiting = job.waiting, retryIn = job.retryIn })
    end
    return list
end

--- The engine's states now.
function Read()
    local function Call(name)
        local fn = rawget(_G, name)
        if not fn then
            return nil
        end
        local ok, state = pcall(fn)
        return ok and state or nil
    end
    return { latest = Call('FafGameFiles_UpdateState'), files = Call('FafGameFiles_State'),
        update = Call('ScfaUpdate_State'), library = Call('FafLibrary_Downloads') }
end

--- One download in words, for the tip: what, which file of how many, how much came, and a wait.
function Describe(entry)
    local text = entry.group .. ': ' .. entry.name
    if entry.count > 1 then
        text = text .. ' ' .. T('(file %d of %d)', entry.index, entry.count)
    end
    local percent = Percent(entry.received, entry.total)
    if percent then
        text = text .. ', ' .. T('%s of %s (%s %%)', Bytes(entry.received), Bytes(entry.total), percent)
    else
        text = text .. ', ' .. Bytes(entry.received)
    end
    if entry.waiting then
        local retry = (entry.retryIn or 0) > 0 and T('trying again in %d s', entry.retryIn) or T('trying again now')
        text = text .. '. ' .. T('No connection (%s): %s; what came is kept.', entry.waiting, retry)
    end
    return text
end

--- What the bar shows for `list` (Entries), or nil when it is empty: a heading, the file, its percent or size so far,
--- the bar's fill (0 to 1, nil when the size isn't known), whether it waits, and the tip.
function Summary(list)
    local first = list[1]
    if not first then
        return nil
    end
    local more = table.getn(list) - 1
    local heading
    if first.waiting then
        -- While a try is under way (the wait is over): that it tries, not "in 0 s".
        heading = Theme.Upper((first.retryIn or 0) > 0 and T('No connection - retry in %d s', first.retryIn) or
            T('No connection - trying again'))
    else
        heading = Theme.Upper(first.group)
        if first.count > 1 then
            heading = heading .. '  ' .. first.index .. '/' .. first.count
        end
    end
    if more > 0 then
        heading = heading .. '  +' .. more
    end
    local percent = Percent(first.received, first.total)
    local lines = {}
    for _, entry in list do
        table.insert(lines, Describe(entry))
    end
    return { heading = heading, name = first.name, amount = percent and (percent .. ' %') or Bytes(first.received),
        fraction = percent and math.min(1, first.received / first.total) or nil, waiting = first.waiting ~= nil,
        tip = table.concat(lines, '\n') }
end

--- `text` cut with '...' to fit `room` pixels in `label`'s font.
local function Fit(label, text, room)
    if room <= 0 or label:GetStringAdvance(text) <= room then
        return text
    end
    local cut = string.len(text)
    while cut > 1 and label:GetStringAdvance(string.sub(text, 1, cut) .. '...') > room do
        cut = cut - 1
    end
    return string.sub(text, 1, cut) .. '...'
end

--- The top bar's indicator, hidden until something downloads. :Update() reads the engine's states (it also runs by
--- itself a few times a second while shown).
function Create(launcher, bar)
    local box = Group(bar)
    LayoutHelpers.SetDimensions(box, kWidth, 40)
    LayoutHelpers.AtVerticalCenterIn(box, bar)
    local icon = Theme.Icon(box, 'download', 18, C.accent)
    LayoutHelpers.AtLeftIn(icon, box, 0)
    LayoutHelpers.AtVerticalCenterIn(icon, box)
    local heading = Theme.Text(box, '', 10, C.muted, true)
    heading.Left:Set(function() return icon.Right() + Scale(10) end)
    LayoutHelpers.AtTopIn(heading, box, 1)
    local amount = Theme.Text(box, '', 12, C.text, true)
    amount.Right:Set(box.Right)
    LayoutHelpers.AtTopIn(amount, box, 15)
    local name = Theme.Text(box, '', 12, C.text)
    name.Left:Set(heading.Left)
    LayoutHelpers.AtTopIn(name, box, 15)
    local track = Theme.Rect(box, C.line)
    track.Left:Set(heading.Left)
    track.Right:Set(box.Right)
    track.Bottom:Set(box.Bottom)
    track.Height:Set(Scale(3))
    track.Width:Set(function() return track.Right() - track.Left() end)
    track:DisableHitTest()
    local fill = Theme.Rect(box, C.accent)
    fill.Left:Set(track.Left)
    fill.Top:Set(track.Top)
    fill.Height:Set(track.Height)
    fill:DisableHitTest()
    box.fraction = 0
    fill.Width:Set(function() return math.max(0, math.floor(track.Width() * box.fraction)) end)
    local tip = Theme.Tip(bar, 380)
    box.summary = nil

    box.Update = function(self)
        local summary = Summary(Entries(Read()))
        self.summary = summary
        Theme.SetVisible(self, summary ~= nil)
        -- Shown or gone: the bar fits its tabs to the room at once (onVisibility), not at its next refresh.
        if (summary ~= nil) ~= (self.shown or false) then
            self.shown = summary ~= nil
            if self.onVisibility and not self.inBar then
                self.onVisibility()
            end
        end
        if not summary then
            if self.hovered then
                tip:Quiet()
            end
            return
        end
        local tint = summary.waiting and C.warn or C.accent
        -- A narrow window leaves the icon and its bar under it only (launcher.lua gives the width); the tip says all.
        local compact = self.Width() < Scale(120)
        if compact ~= self.compact then
            self.compact = compact
            track.Left:Set(compact and icon.Left or heading.Left)
            Theme.SetVisible(heading, not compact)
            Theme.SetVisible(name, not compact)
            Theme.SetVisible(amount, not compact)
        end
        Theme.SetText(heading, Fit(heading, summary.heading, self.Width() - Scale(28)))
        Theme.SetColor(heading, summary.waiting and C.warn or C.muted)
        Theme.SetText(amount, summary.amount)
        Theme.SetText(name, Fit(name, summary.name, amount.Left() - name.Left() - Scale(8)))
        icon:SetIcon('download', tint)
        fill:SetSolidColor(tint)
        self.fraction = summary.fraction or 0
        fill.Width:Set(function() return math.max(0, math.floor(track.Width() * self.fraction)) end)
        if self.hovered then
            tip:Say(summary.tip, C.text, self)
        end
        if summary.name ~= self.lastName or summary.waiting ~= self.lastWaiting then
            self.lastName, self.lastWaiting = summary.name, summary.waiting
            LOG('LAUNCHER: downloads: ' .. summary.heading .. ' | ' .. summary.name .. ' ' .. summary.amount)
        end
    end
    Theme.HitArea(box, function(self, event)
        if event.Type == 'MouseEnter' then
            box.hovered = true
            if box.summary then
                tip:Say(box.summary.tip, C.text, box)
            end
        elseif event.Type == 'MouseExit' then
            box.hovered = false
            tip:Quiet()
        end
        return false
    end)
    box.elapsed = 0
    box:SetNeedsFrameUpdate(true)
    box.OnFrame = function(self, delta)
        self.elapsed = self.elapsed + delta
        if self.elapsed >= kUpdateSeconds then
            self.elapsed = 0
            self:Update()
        end
    end
    Theme.SetVisible(box, false)
    return box
end
