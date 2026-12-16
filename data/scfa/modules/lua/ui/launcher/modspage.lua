-- The launcher's Mods page: the mods on this computer and FAF's mod vault, in the launcher's look. A mod from the
-- vault downloads into the vault's mods folder and is usable at once (the engine mounts it: FafLibrary_InstallMod);
-- turning a mod on or off is FAF's own choice of mods (/lua/mods.lua SetSelectedMods, the active_mods preference),
-- which the next game uses. Removing takes it out of the game and off the disk.

local LayoutHelpers = import('/lua/maui/layouthelpers.lua')
local Group = import('/lua/maui/group.lua').Group
local Theme = import('/scfa/modules/lua/ui/launcher/theme.lua')
local Widgets = import('/scfa/modules/lua/ui/launcher/widgets.lua')
local C = Theme.Colors
local Scale = Theme.Scale

local kPageSize = 36

local function Mods()
    return import('/lua/mods.lua')
end

local function Available()
    return rawget(_G, 'FafLibrary_InstallMod') ~= nil
end

local function LocalTime(when)
    if not when or when == '' or not rawget(_G, 'FafLibrary_LocalTime') then
        return ''
    end
    return FafLibrary_LocalTime(when)
end

local function Contains(text, filter)
    return text and string.find(string.lower(text), filter, 1, true) ~= nil
end

--- The installed mods the local tab lists, by name: of type `modType` ('' for any, 'UI' or 'SIM') and, when `filter`
--- (lower case) isn't empty, with it in their name or author. Each one's key is its uid.
function InstalledMatching(installed, modType, filter)
    local items = {}
    for uid, mod in installed do
        if (modType == '' or modType == (mod.ui_only and 'UI' or 'SIM'))
            and (filter == '' or Contains(mod.name, filter) or Contains(mod.author, filter)) then
            mod.key = uid
            table.insert(items, mod)
        end
    end
    table.sort(items, function(a, b) return string.lower(a.name or '') < string.lower(b.name or '') end)
    return items
end

--- The folder of an installed mod under /mods/, or nil.
local function FolderOf(mod)
    local _, _, folder = string.find(mod.location or '', '^/mods/([^/]+)/?$')
    return folder
end

-- Only create labels for complete lines above the fixed action area. Metadata scrolls too,
-- so a long author or folder name cannot consume the description on a short screen.
local function DetailsBody(parent, left, right, top, bottom)
    local body = Theme.Rect(parent, C.clear)
    body.Left:Set(left)
    body.Right:Set(right)
    body.Top:Set(top)
    body.Bottom:Set(bottom)
    Theme.SizeFromEdges(body)
    body.top = 1
    local rows, lines = {}, {}
    local probe = Theme.Cell(body, 13, C.text)
    probe.Left:Set(body.Left)
    probe.Right:Set(function() return body.Right() - Scale(16) end)
    probe.Top:Set(body.Top)
    rows[1] = probe

    function body:Scrolled()
        return self.top, math.max(0, math.floor(self.Height() / Scale(18))), table.getn(lines)
    end

    function body:ScrollTo(first)
        local _, fit, total = self:Scrolled()
        self.top = math.max(1, math.min(first, total - math.max(1, fit) + 1))
        for i = 1, math.max(table.getn(rows), math.min(fit, total)) do
            local label = rows[i]
            if not label then
                label = Theme.Cell(self, 13, C.text)
                label.Left:Set(self.Left)
                label.Right:Set(probe.Right)
                local offset = (i - 1) * Scale(18)
                label.Top:Set(function() return self.Top() + offset end)
                rows[i] = label
            end
            local index = self.top + i - 1
            Theme.SetText(label, i <= fit and lines[index] or '')
            Theme.SetColor(label, index <= self.metaCount and C.muted or C.text)
        end
        self.mark:Update()
    end

    function body:SetContent(key, meta, text)
        local width = math.max(Scale(40), probe.Right() - self.Left())
        if width ~= self.wrapWidth or meta ~= self.meta or text ~= self.description then
            local function Wrap(value)
                return import('/lua/maui/text.lua').WrapText(value, width, function(piece)
                    return probe:GetStringAdvance(piece)
                end)
            end
            lines = meta ~= '' and Wrap(meta) or {}
            self.metaCount = table.getn(lines)
            if text ~= '' then
                table.insert(lines, '')
                for _, line in Wrap(text) do
                    table.insert(lines, line)
                end
            end
            self.wrapWidth, self.meta, self.description = width, meta, text
        end
        self:ScrollTo(self.key == key and self.top or 1)
        self.key = key
    end

    body.mark = Widgets.ScrollMark(body, body)
    body.HandleEvent = function(self, event)
        if event.Type == 'WheelRotation' then
            self:ScrollTo(self.top + (event.WheelRotation > 0 and -3 or 3))
            return true
        end
        return false
    end
    return body
end

--- The page. Returns its view; view:Refresh() runs while the page shows.
function Build(launcher, page)
    local view = { tab = 'local', vaultItems = {}, vaultPage = 1, vaultPages = 0, vaultTotal = 0,
        typeByTab = { ['local'] = '', vault = '' },
        status = '', statusColor = C.subtle }
    launcher.modsView = view

    view.tabs = Widgets.Tabs(page, { { 'local', 'Installed' }, { 'vault', 'FAF vault' } }, function(key)
        view:SetTab(key)
    end)
    local top = Widgets.Heading(page, 'Mods', view.tabs, launcher.vaultStrip)
    local low = Theme.Low()

    -- Installed filters immediately. The vault sends its own type with Search.
    view.search = Theme.TextField(page, low and 220 or 300, 'Search mods by name', 'search', 60)
    LayoutHelpers.AtLeftIn(view.search, page, 0)
    view.search.Top:Set(top)
    view.search:OnChange(function()
        if view.tab == 'local' then
            view.localList.top = 1
            view:Refresh()
        end
    end)
    view.search.edit.OnEnterPressed = function()
        if view.tab == 'vault' then
            view:SearchVault(1)
        end
        return true
    end
    view.types = {}
    local lastType = view.search
    for _, entry in { { '', 'All' }, { 'UI', 'UI' }, { 'SIM', 'Sim' } } do
        local value = entry[1]
        local choice = Theme.Choice(page, entry[2], low and 64 or 80, function()
            view.typeByTab[view.tab] = value
            if view.tab == 'local' then
                view.localList.top = 1
            end
            view:Refresh()
        end)
        choice.value = value
        choice.selected = value == ''
        choice:Paint(false)
        local after = lastType
        choice.Left:Set(function() return after.Right() + Scale(after == view.search and 12 or 6) end)
        choice.Top:Set(function() return view.search.Top() + Scale(1) end)
        table.insert(view.types, choice)
        lastType = choice
    end
    view.recommended = Theme.Checkbox(page, 'Recommended', function() end)
    view.recommended.Left:Set(function() return lastType.Right() + Scale(18) end)
    view.recommended.Top:Set(view.search.Top)
    view.searchButton = Theme.Button(page, 'Search', function()
        view:SearchVault(1)
    end, 'secondary', { icon = 'search', width = 120 })
    view.searchButton.Left:Set(function() return view.recommended.Right() + Scale(18) end)
    view.searchButton.Top:Set(view.search.Top)

    -- The list on the left, the details on the right.
    local listArea, details = Widgets.ListAndDetails(page, top, view.search, low and 340 or 400,
        { across = true, under = 16, between = 20, foot = low and 36 or 34 })
    view.details = details

    local jobs = {}
    local function Picture(item)
        if item.thumbnailUrl and item.thumbnailUrl ~= '' and rawget(_G, 'FafLibrary_Thumbnail') then
            if item.picture == nil and not jobs[item] then
                local path, job = FafLibrary_Thumbnail(item.thumbnailUrl)
                item.picture = path or false
                if not path and job and job >= 0 then
                    jobs[item] = job
                end
            end
            if item.picture then
                return item.picture
            end
        end
        return Widgets.ModIcon(view.installed[item.uid] or item)
    end

    local function Pick(item, double)
        view.selected = item
        view:ShowDetails()
        if double then
            view:Act()
        end
    end
    -- In a low window the list is narrower: who made a mod is in the details.
    local localColumns = {
        { 'Name', low and 0.54 or 0.42, function(item) return item.name end, thumbnail = Picture },
        { 'Type', low and 0.14 or 0.10, function(item) return item.ui_only and { 'UI', C.accent } or { 'Sim', C.gold } end,
            kind = 'badge' },
        { 'Version', low and 0.18 or 0.12, function(item) return tostring(item.version or '') end, C.muted },
        { 'Author', 0.22, function(item) return item.author or '' end, C.subtle },
        { 'On', 0.14, function(item) return view:IsOn(item.uid) and 'On' or '' end, C.good },
    }
    local vaultColumns = {
        { 'Name', low and 0.48 or 0.38, function(item) return item.name end, thumbnail = Picture },
        { 'Type', low and 0.12 or 0.08, function(item) return item.type == 'UI' and { 'UI', C.accent } or { 'Sim', C.gold } end,
            kind = 'badge' },
        { 'Author', 0.20, function(item) return item.author ~= '' and item.author or item.uploader end, C.subtle },
        { 'Reviews', low and 0.20 or 0.14, function(item)
            return item.reviews > 0 and string.format('%.1f (%d)', item.reviewScore, item.reviews) or ''
        end, C.muted },
        { 'Status', 0.20, function(item) return view:VaultStatus(item) end, C.good },
    }
    if low then
        table.remove(localColumns, 4)
        table.remove(vaultColumns, 3)
    end
    view.localList = Widgets.VirtualList(listArea, localColumns, Pick, { sort = 'mods' })
    LayoutHelpers.FillParent(view.localList, listArea)
    view.vaultList = Widgets.VirtualList(listArea, vaultColumns, Pick,
        { sort = false }) -- read page by page: a page sorted by itself would read as the whole vault
    LayoutHelpers.FillParent(view.vaultList, listArea)
    view.empty = Theme.Text(listArea, '', 14, C.subtle)
    LayoutHelpers.AtCenterIn(view.empty, listArea)
    view.loader = Theme.Loader(listArea)
    LayoutHelpers.AtHorizontalCenterIn(view.loader, listArea)
    view.loader.Bottom:Set(function() return view.empty.Top() - Scale(14) end)

    view.footer = Theme.Cell(page, 12, C.subtle)
    view.footer.Left:Set(page.Left)
    view.footer.Right:Set(function() return listArea.Right() - Scale(low and 172 or 240) end)
    view.footer.Bottom:Set(function() return page.Bottom() - Scale(6) end)
    view.next = Theme.Button(page, '', function()
        view:SearchVault(view.vaultPage + 1)
    end, 'ghost', { icon = 'chevronRight', width = 34, height = low and 32 or 26 })
    view.next.Right:Set(listArea.Right)
    view.next.Bottom:Set(page.Bottom)
    view.pageText = Theme.Text(page, '', 12, C.muted)
    view.pageText.Right:Set(function() return view.next.Left() - Scale(8) end)
    LayoutHelpers.AtVerticalCenterIn(view.pageText, view.next)
    view.previous = Theme.Button(page, '', function()
        view:SearchVault(view.vaultPage - 1)
    end, 'ghost', { icon = 'arrowLeft', width = 34, height = low and 32 or 26 })
    view.previous.Right:Set(function() return view.pageText.Left() - Scale(8) end)
    view.previous.Bottom:Set(page.Bottom)

    -- The details: name, who made it, kind, version, reviews, what it does; the next step for it.
    -- The buttons stand under each other, in a low window two to a row.
    local edge = low and 14 or 18
    local textLeft = function() return details.Left() + Scale(edge) end
    local textRight = function() return details.Right() - Scale(edge) end
    local halfLeft = low and function() return textRight() - Scale(150) end or textLeft
    local halfRight = low and function() return textLeft() + Scale(150) end or textRight
    view.picture = Widgets.Thumbnail(details, low and 40 or 54, textLeft, function() return details.Top() + Scale(low and 10 or 14) end)
    view.detailTitle = Theme.Paragraph(details, low and 15 or 16, C.text)
    view.detailTitle.maxLines = low and 2 or 3
    view.detailTitle.Left:Set(textLeft)
    local function TitleWithPicture()
        return view.picture.Right() + Scale(12)
    end
    local function SetPicture(path)
        -- Maui caches layout coordinates. Changing a bitmap path alone does not invalidate the title.
        if path ~= view.picture.path then
            view.detailTitle.Left:Set(path and TitleWithPicture or textLeft)
        end
        view.picture:ShowPath(path)
    end
    view.detailTitle.Right:Set(textRight)
    view.detailTitle.Top:Set(function() return details.Top() + Scale(low and 12 or 16) end)
    view.action = Theme.Button(details, 'Install', function()
        view:Act()
    end, 'primary', { icon = 'download', height = low and 34 or 38 })
    view.action.Left:Set(halfLeft)
    view.action.Right:Set(textRight)
    view.action.Width:Set(function() return view.action.Right() - view.action.Left() end)
    view.action.Bottom:Set(function() return details.Bottom() - Scale(edge) end)
    view.remove = Theme.Button(details, 'Remove', function()
        view:Remove()
    end, 'danger', { icon = 'trash', height = 32 })
    view.remove.Left:Set(halfLeft)
    view.remove.Right:Set(textRight)
    view.remove.Width:Set(function() return view.remove.Right() - view.remove.Left() end)
    view.remove.Bottom:Set(function() return view.action.Top() - Scale(low and 8 or 10) end)
    -- FAF's reviews of a vault mod, and the player's own (reviews.lua).
    view.reviewsButton = Theme.Button(details, 'Reviews', function()
        local item = view.selected
        if item and item.id and item.id ~= '' then
            import('/scfa/modules/lua/ui/launcher/reviews.lua').Open(launcher, { kind = 'mod', id = item.id,
                name = item.name, icon = view.picture.path })
        end
    end, 'ghost', { icon = 'star', height = 30 })
    view.reviewsButton.Left:Set(textLeft)
    view.reviewsButton.Right:Set(halfRight)
    view.reviewsButton.Width:Set(function() return view.reviewsButton.Right() - view.reviewsButton.Left() end)
    view.reviewsButton.Bottom:Set(low and view.action.Bottom or function() return view.remove.Top() - Scale(10) end)
    -- An installed mod of the vault's own folder up to FAF's vault (upload.lua).
    view.uploadButton = Theme.Button(details, 'Upload to FAF', function()
        local item = view.selected
        local installed = item and view:Installed()[item.uid]
        local folder = installed and FolderOf(installed)
        if folder then
            import('/scfa/modules/lua/ui/launcher/upload.lua').Open(launcher, { kind = 'mod', folder = folder,
                name = item.name, icon = view.picture.path })
        end
    end, 'ghost', { icon = 'upload', height = 30 })
    view.uploadButton.Left:Set(textLeft)
    view.uploadButton.Right:Set(halfRight)
    view.uploadButton.Width:Set(function() return view.uploadButton.Right() - view.uploadButton.Left() end)
    view.uploadButton.Bottom:Set(view.reviewsButton.Bottom)
    view.detailNote = Theme.Paragraph(details, 12, C.muted)
    view.detailNote.maxLines = low and 2 or 3
    view.body = DetailsBody(details, textLeft, textRight,
        function() return math.max(details.Top() + Scale(low and 50 or 68), view.detailTitle.Bottom()) + Scale(low and 6 or 10) end,
        function() return view.detailNote.Top() - Scale(8) end)
    view.detailNote.Left:Set(textLeft)
    view.detailNote.Right:Set(halfRight)
    view.detailNote.Top:Set(low and view.remove.Top or function() return view.reviewsButton.Top() - Scale(56) end)

    -- -------------------------------------------------------------------------------------------------------------

    function view:Selected()
        local ok, selected = pcall(Mods().GetSelectedMods)
        return ok and selected or {}
    end

    function view:IsOn(uid)
        return uid ~= nil and self:Selected()[uid] and true or false
    end

    --- The installed mods by uid (FAF's list, read again after an install or removal).
    function view:Installed()
        local ok, all = pcall(Mods().AllMods)
        return ok and all or {}
    end

    function view:VaultStatus(item)
        if self.installing and self.installing.uid == item.uid then
            return 'Installing...'
        end
        local installed = self:Installed()[item.uid]
        if installed then
            return self:IsOn(item.uid) and 'On' or 'Installed'
        end
        return ''
    end

    function view:SetOn(uid, on)
        local selected = {}
        for key, value in self:Selected() do
            selected[key] = value
        end
        selected[uid] = on and true or nil
        Mods().SetSelectedMods(selected)
        if rawget(_G, 'SavePreferences') then
            SavePreferences()
        end
        LOG('LAUNCHER: mod ' .. uid .. (on and ' on' or ' off'))
    end

    function view:SetTab(key)
        self.tab = key
        self.selected = nil
        if key == 'vault' and not self.vaultSearched then
            self:SearchVault(1)
        end
        self:Refresh()
    end

    function view:SearchVault(number)
        if number < 1 or (self.vaultPages > 0 and number > self.vaultPages) or self.searchJob or not Available() then
            return
        end
        self.vaultSearched = true
        self.searchJob = FafLibrary_SearchMods({
            name = self.search.edit:GetText(), type = self.typeByTab.vault,
            recommended = self.recommended.on and true or false, page = number, pageSize = kPageSize,
        })
        self.searchPage = number
        self.status, self.statusColor = 'Searching FAF\'s mod vault...', C.accent
        self:Refresh()
    end

    --- The selected mod's next step: install it (vault), or turn it on or off.
    function view:Act()
        local item = self.selected
        if not item then
            return
        end
        local installed = self:Installed()[item.uid]
        if self.tab == 'vault' and not installed then
            if self.installJob then
                return
            end
            local job, why = FafLibrary_InstallMod({ url = item.downloadUrl, uid = item.uid, name = item.name })
            if not job then
                self.status, self.statusColor = 'Can\'t install it: ' .. tostring(why), C.bad
            else
                self.installJob = job
                self.installing = item
                self.status, self.statusColor = 'Downloading ' .. item.name .. '...', C.accent
            end
            self:Refresh()
            return
        end
        if installed then
            self:SetOn(item.uid, not self:IsOn(item.uid))
            self:Refresh()
        end
    end

    function view:Remove()
        local item = self.selected
        local mod = item and self:Installed()[item.uid]
        local folder = mod and FolderOf(mod)
        if not folder then
            return
        end
        local ok, why = FafLibrary_RemoveMod(folder)
        if ok then
            if self:IsOn(item.uid) then
                self:SetOn(item.uid, false)
            end
            pcall(Mods().ClearCache)
            self.status, self.statusColor = 'Removed ' .. (mod.name or folder) .. '.', C.good
            if self.tab == 'local' then
                self.selected = nil
            end
        else
            self.status, self.statusColor = 'Can\'t remove it: ' .. tostring(why), C.bad
        end
        self:Refresh()
    end

    function view:Poll()
        for item, id in jobs do
            local job = id > 0 and FafLibrary_Job(id)
            if not job or job.state ~= 'working' then
                jobs[item] = nil
                -- Retry the cache lookup only after a successful download or a pending mount.
                if id == 0 or (job and job.state == 'done') then
                    item.picture = nil
                    self.mountWanted = true
                end
            end
        end
        -- Once the page's downloads are in, as the maps page does: each mount remounts the whole folder.
        if self.mountWanted and not next(jobs) then
            self.mountWanted = false
            FafLibrary_MountThumbnails()
        end
        if self.searchJob then
            local job = FafLibrary_Job(self.searchJob)
            if not job or job.state ~= 'working' then
                self.searchJob = nil
                if job and job.state == 'done' then
                    for _, item in job.items do
                        item.key = item.uid ~= '' and item.uid or item.id
                    end
                    self.vaultItems = job.items
                    self.vaultPage = self.searchPage
                    self.vaultPages = job.totalPages or 0
                    self.vaultTotal = job.totalRecords or 0
                    self.vaultList.top = 1
                    self.status, self.statusColor = '', C.subtle
                    LOG('LAUNCHER: mod vault page ' .. self.vaultPage .. ' of ' .. self.vaultPages .. ', ' ..
                        table.getn(job.items) .. ' mods')
                else
                    self.status = 'The search failed: ' .. tostring(job and job.message or 'no answer')
                    self.statusColor = C.bad
                    WARN('LAUNCHER: ' .. self.status)
                end
            end
        end
        if self.installJob then
            local job = FafLibrary_Job(self.installJob)
            if job and job.state == 'working' then
                if job.total > 0 then
                    self.status = string.format('Downloading %s... %d%%', self.installing.name,
                        math.floor(job.received * 100 / job.total))
                end
            else
                local item = self.installing
                self.installJob = nil
                self.installing = nil
                if job and job.state == 'done' then
                    pcall(Mods().ClearCache)
                    self.status, self.statusColor = 'Installed ' .. item.name .. '. Turn it on to use it in your next game.',
                        C.good
                    LOG('LAUNCHER: mod installed: ' .. item.name .. ' in ' .. tostring(job.path))
                else
                    self.status = 'The install failed: ' .. tostring(job and job.message or 'no answer')
                    self.statusColor = C.bad
                    WARN('LAUNCHER: ' .. self.status)
                end
            end
        end
    end

    function view:ShowDetails()
        local item = self.selected
        if not item then
            self.detailTitle:SetText('Pick a mod to see what it does.', C.subtle)
            SetPicture(nil)
            self.body:SetContent(nil, '', '')
            self.detailNote:SetText('')
            self.action:SetEnabled(false)
            self.action:SetLabel('Install')
            Theme.SetVisible(self.remove, false)
            Theme.SetVisible(self.reviewsButton, false)
            Theme.SetVisible(self.uploadButton, false)
            return
        end
        Theme.SetVisible(self.reviewsButton, item.id ~= nil and item.id ~= '' and self.tab == 'vault')
        local installed = self:Installed()[item.uid]
        local on = self:IsOn(item.uid)
        local lines = {}
        local description
        if self.tab == 'local' then
            table.insert(lines, (item.ui_only and 'UI mod' or 'Sim mod') .. '  -  version ' .. tostring(item.version or ''))
            if item.author and item.author ~= '' then
                table.insert(lines, 'By ' .. item.author)
            end
            table.insert(lines, (item.location or '') .. '  -  ' .. tostring(item.uid))
            description = item.description or ''
        else
            table.insert(lines, (item.type == 'UI' and 'UI mod' or 'Sim mod') .. '  -  version ' .. item.version ..
                (item.ranked and ', ranked' or ''))
            table.insert(lines, 'By ' .. (item.author ~= '' and item.author or item.uploader) ..
                (item.uploader ~= '' and item.uploader ~= item.author and (', uploaded by ' .. item.uploader) or ''))
            if item.reviews > 0 then
                table.insert(lines, string.format('Reviews: %.1f of 5 (%d)', item.reviewScore, item.reviews))
            end
            if item.updateTime ~= '' then
                table.insert(lines, 'Updated ' .. LocalTime(item.updateTime))
            end
            description = item.description
        end
        SetPicture(Picture(item))
        self.detailTitle:SetText(item.name or '', C.text)
        self.body:SetContent(self.tab .. (item.key or item.uid), table.concat(lines, '\n'), description or '')

        local note = ''
        if not installed then
            self.action:SetLabel(self.installing and self.installing.uid == item.uid and 'Installing...' or 'Install')
            self.action:SetIconName('download')
            self.action:SetEnabled(self.tab == 'vault' and not self.installJob and item.downloadUrl ~= '')
            note = 'Downloads into ' .. (not low and rawget(_G, 'FafLibrary_ModsFolder') and FafLibrary_ModsFolder() or
                'the mods folder')
        else
            self.action:SetLabel(on and 'Turn off' or 'Turn on')
            self.action:SetIconName(on and 'minus' or 'plus')
            self.action:SetEnabled(true)
            if on then
                note = (installed.ui_only and 'On: your next game has it.' or
                    'On: games you host have it.')
            else
                note = 'Installed, off.'
            end
        end
        Theme.SetVisible(self.remove, installed ~= nil and FolderOf(installed) ~= nil)
        Theme.SetVisible(self.uploadButton, self.tab == 'local' and installed ~= nil and FolderOf(installed) ~= nil and
            rawget(_G, 'FafLibrary_Upload') ~= nil)
        self.detailNote:SetText(note, C.muted)
    end

    function view:Refresh()
        self:Poll()
        local vault = self.tab == 'vault'
        local installed = self:Installed()
        self.installed = installed
        local filter = string.lower(self.search.edit:GetText())
        local modType = self.typeByTab[self.tab]
        local installedCount = 0
        for _ in installed do
            installedCount = installedCount + 1
        end
        local localItems = vault and {} or InstalledMatching(installed, modType, filter)
        self.tabs:Set(self.tab, { ['local'] = vault and installedCount or table.getn(localItems),
            vault = vault and self.vaultTotal > 0 and self.vaultTotal or nil })
        for _, choice in self.types do
            local selected = choice.value == modType
            if choice.selected ~= selected then
                choice.selected = selected
                choice:Paint(false)
            end
        end
        Theme.SetVisible(self.recommended, vault)
        Theme.SetVisible(self.searchButton, vault)
        Theme.SetVisible(self.localList, not vault)
        Theme.SetVisible(self.vaultList, vault)
        Theme.SetVisible(self.previous, vault)
        Theme.SetVisible(self.next, vault)
        Theme.SetVisible(self.pageText, vault)
        self.search:Refresh()

        local empty = ''
        local loading = false
        if not Available() then
            empty = 'This build of the game has no mod library.'
        elseif vault then
            if self.searchJob and table.getn(self.vaultItems) == 0 then
                empty, loading = 'Searching FAF\'s mod vault...', true
            elseif table.getn(self.vaultItems) == 0 and self.vaultSearched and not self.searchJob then
                empty = 'No mod matches.'
            end
            self.vaultList:SetItems(self.vaultItems)
            Theme.SetText(self.pageText, self.vaultPages > 0 and
                string.format('Page %d of %d', self.vaultPage, self.vaultPages) or '')
            self.previous:SetEnabled(self.vaultPage > 1 and not self.searchJob)
            self.next:SetEnabled(self.vaultPage < self.vaultPages and not self.searchJob)
        else
            if table.getn(localItems) == 0 then
                empty = installedCount > 0 and 'No installed mod matches these filters.' or
                    'No mods installed yet. The FAF vault has many.'
            end
            self.localList:SetItems(localItems)
            self.selected = self.localList:Selected()
            if not self.selected then
                self.localList.selectedKey = false
            end
        end
        Theme.SetText(self.empty, empty)
        Theme.SetVisible(self.loader, loading)
        Theme.SetText(self.footer, self.status ~= '' and self.status or (vault and
            'Pick a mod, then Install.' .. (low and '' or ' Installed mods are usable at once.') or
            Theme.Clicks('Double-click a mod to turn it on or off.') ..
            (low and '' or ' Your next game uses the mods that are on.')))
        Theme.SetColor(self.footer, self.statusColor)
        self:ShowDetails()
    end

    return view
end
