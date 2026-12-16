-- scfa-re hook of FAF's lua/ui/lobby/changelog/changelogdialog.lua: FAF's lobby opens its patch notes (once per new
-- game version when a player joins, and from its Patchnotes button) as the launcher's Changelog page in a dialog, the
-- same notes in the launcher's look, instead of FAF's old window. The engine appends this file to FAF's
-- (SCR_LuaDoFileConcat), so these definitions replace FAF's CreateChangelogDialog, CloseChangelogDialog and IsOpen;
-- ShouldOpenChangelog and the "seen" preference (LobbyChangelog) stay FAF's. FAF's Lua errors on reading an undefined
-- global, so every engine name is looked up with rawget. If the page can't be built, FAF's own window opens.

do
    local fafCreate = rawget(getfenv(1), 'CreateChangelogDialog')
    local fafClose = rawget(getfenv(1), 'CloseChangelogDialog')
    local fafIsOpen = rawget(getfenv(1), 'IsOpen')
    local current = false -- { root, Close } while ours shows
    local building = false -- the layer of a dialog being built, removed if building fails

    local function MarkSeen()
        local ok, version = pcall(function()
            return tonumber((import('/lua/version.lua').GetVersionData()))
        end)
        if ok and version then
            import('/lua/user/prefs.lua').SetToCurrentProfile('LobbyChangelog', version)
        end
    end

    local function Open()
        local LayoutHelpers = import('/lua/maui/layouthelpers.lua')
        local Group = import('/lua/maui/group.lua').Group
        local Theme = import('/scfa/modules/lua/ui/launcher/theme.lua')
        local Widgets = import('/scfa/modules/lua/ui/launcher/widgets.lua')
        local Anim = import('/scfa/modules/lua/ui/launcher/anim.lua')
        local Scale = Theme.Scale
        local EscapeHandler = import('/lua/ui/dialogs/eschandler.lua')

        -- A layer over the whole lobby (FAF's and the launcher's lobby screens), so the dialog sits above both.
        local frame = GetFrame(0)
        local root = Group(frame, 'lobby changelog layer')
        LayoutHelpers.FillParent(root, frame)
        root.Width:Set(function() return root.Right() - root.Left() end)
        root.Height:Set(function() return root.Bottom() - root.Top() end)
        root.Depth:Set(function() return frame.Depth() + 5000 end)
        root:DisableHitTest()
        building = root
        Anim.Attach(root)
        local width, height = Widgets.FrameUnits()
        local cover = Widgets.Modal(root, math.min(1400, width - 80), math.min(860, height - 60))
        local panel = cover.panel
        local page = Group(panel, 'lobby changelog')
        LayoutHelpers.AtLeftTopIn(page, panel, 28, 24)
        page.Right:Set(function() return panel.Right() - Scale(28) end)
        page.Bottom:Set(function() return panel.Bottom() - Scale(20) end)
        page.Width:Set(function() return page.Right() - page.Left() end)
        page.Height:Set(function() return page.Bottom() - page.Top() end)
        local host = { root = root }
        local view = import('/scfa/modules/lua/ui/launcher/changelog.lua').Build(host, page)
        -- A unit card's "Preview in game" starts a skirmish: not from a lobby, so the cards show without it.
        view.document.onAction = nil
        view:Refresh()

        local dialog = { root = root, view = view }
        function dialog:Close()
            if current == dialog then
                current = false
            end
            MarkSeen()
            pcall(EscapeHandler.PopEscapeHandler)
            if not IsDestroyed(root) then
                root:Destroy()
            end
        end
        local close = Theme.Button(panel, '', function() dialog:Close() end, 'ghost', { icon = 'close', width = 40 })
        LayoutHelpers.AtRightTopIn(close, panel, 12, 12)
        close.Depth:Set(function() return page.Depth() + 20 end)
        EscapeHandler.PushEscapeHandler(function() dialog:Close() end)
        function cover:Close() dialog:Close() end
        current = dialog
        building = false
        LOG('LOBBY CHANGELOG: open, ' .. table.getn(view.items) .. ' versions, showing ' ..
            tostring(view.shown and view.shown.key))
        return dialog
    end

    CloseChangelogDialog = function()
        if current then
            current:Close()
        end
        if fafClose then
            fafClose()
        end
    end

    CreateChangelogDialog = function(parent)
        CloseChangelogDialog()
        local ok, dialog = pcall(Open)
        if ok then
            return dialog
        end
        WARN('LOBBY CHANGELOG: the launcher\'s changelog failed, FAF\'s opens: ' .. tostring(dialog))
        if building and not IsDestroyed(building) then
            building:Destroy()
        end
        building = false
        return fafCreate and fafCreate(parent)
    end

    IsOpen = function()
        if current and not IsDestroyed(current.root) then
            return true
        end
        return fafIsOpen and fafIsOpen() or false
    end

    --- The dialog on screen (tests), or false.
    CurrentLauncherChangelog = function()
        return current
    end
end
