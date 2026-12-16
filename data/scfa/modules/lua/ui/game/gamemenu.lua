-- The in-game menu in the launcher's look: FAF's own entries and actions (lua/ui/game/tabs.lua's menus and actions,
-- handed in by the tabs hook) as a dialog over the game instead of the tab's drop-down of textured buttons. Options
-- and Key bindings open the launcher's options page (optionspage.lua, its Key bindings tab) in a dialog, so a game
-- shows the same settings screen as the launcher. FAF's question dialogs ("Are you sure you'd like to quit?") stay as
-- they are. /fafmenu keeps FAF's own menu.

local LayoutHelpers = import('/lua/maui/layouthelpers.lua')
local Group = import('/lua/maui/group.lua').Group
local Theme = import('/scfa/modules/lua/ui/launcher/theme.lua')
local Widgets = import('/scfa/modules/lua/ui/launcher/widgets.lua')
local Anim = import('/scfa/modules/lua/ui/launcher/anim.lua')
local C = Theme.Colors
local Scale = Theme.Scale

local current = false
local currentOptions = false

-- How each of FAF's actions looks here: the leaving ones in red, Close as a quiet one at the end.
local kDanger = { EndSPGame = true, EndMPGame = true, ExitSPGame = true, ExitMPGame = true }
local kIcons = { ScfaSaveVote = 'download', Save = 'download', Load = 'upload', LoadReplay = 'replays', Options = 'settings', KeyBindings = 'keyboard',
    Customiser = 'bell', ShowObj = 'info', ScfaShareLogs = 'upload', RestartGame = 'refresh', RestartReplay = 'refresh', RehostGame = 'refresh',
    EndSPGame = 'logout', EndMPGame = 'logout', ExitSPGame = 'close', ExitMPGame = 'close', Return = 'arrowLeft' }

--- A layer over the whole game, above its HUD and overlays (the unit preview's panel, chat), for one dialog: the
--- launcher's Modal sits 500 above its root, which in a game is under some of FAF's own controls.
local function Layer()
    local frame = GetFrame(0)
    local layer = Group(frame, 'game menu layer')
    LayoutHelpers.FillParent(layer, frame)
    layer.Width:Set(function() return layer.Right() - layer.Left() end)
    layer.Height:Set(function() return layer.Bottom() - layer.Top() end)
    layer.Depth:Set(function() return frame.Depth() + 5000 end)
    layer:DisableHitTest()
    return layer
end

--- The menu on screen (tests), or false.
function Current()
    return current
end

--- A button's height and the gap under it, in units, for `count` rows: 38 and 8, closer and then smaller when the
--- screen is too short for them all (a phone's 1080 lines hold 540 units at UI Scale 2), down to 30 and 4.
local function Rows(count)
    local _, height = Widgets.FrameUnits()
    local pitch = math.floor((height - 116) / count) -- the title and the panel's padding take 96, the screen's edges 20
    local gap = pitch >= 46 and 8 or 4
    return math.max(30, math.min(38, pitch - gap)), gap
end

--- Opens the menu with FAF's `entries` ({action, label, disableOnGameOver}, ...), running `actions[action]` on a
--- click; a second call closes it. onClose runs when it goes (the tab's button unchecks).
function Open(entries, actions, onClose, gameOver)
    if current then
        current:Close()
        return false
    end
    local root = Layer()
    Anim.Attach(root)
    local count = table.getn(entries)
    -- Two columns in a low window: as one, the rows FAF's menu has are too many for a finger's height.
    local columns = Theme.Low() and 2 or 1
    local width = columns == 1 and 344 or 300
    local perColumn = math.ceil(count / columns)
    local row, gap = Rows(perColumn)
    local cover = Widgets.Modal(root, 44 + columns * (width + 12), 96 + perColumn * (row + gap))
    local panel = cover.panel
    local menu = { cover = cover, buttons = {} }
    current = menu
    local title = Theme.Title(panel, 'Game menu', 18, C.text)
    LayoutHelpers.AtLeftTopIn(title, panel, 28, 24)
    local before = nil
    for i, entry in entries do
        local action = entry.action
        local kind = kDanger[action] and 'danger' or (action == 'Return' and 'ghost' or 'secondary')
        local button = Theme.Button(panel, LOC(entry.label), function()
            menu:Close()
            local run = actions[action]
            if run then
                local ok, why = pcall(run)
                if not ok then
                    WARN('GAME MENU: ' .. tostring(action) .. ': ' .. tostring(why))
                end
            end
        end, kind, { width = width, height = row, icon = kIcons[action] })
        button.action = action
        LayoutHelpers.AtLeftIn(button, panel, 28 + math.floor((i - 1) / perColumn) * (width + 12))
        local above = math.mod(i - 1, perColumn) > 0 and before
        button.Top:Set(function() return above and (above.Bottom() + Scale(gap)) or (title.Bottom() + Scale(22)) end)
        button:SetEnabled(not (gameOver and entry.disableOnGameOver))
        table.insert(menu.buttons, button)
        before = button
    end

    function menu:Close()
        if current == menu then
            current = false
        end
        root:Destroy()
        if onClose then
            pcall(onClose)
        end
    end

    cover.Close = function() menu:Close() end
    LOG('GAME MENU: open, ' .. count .. ' entries')
    return menu
end

-- The options dialog's smallest size in units, and the preference that keeps where the player left it.
local kOptionsMinWidth, kOptionsMinHeight = 940, 460
local kOptionsPlace = 'scfa_options_window'

--- Where the options dialog opens, in units: the place saved last time, kept on the screen, or a large one in the
--- middle.
local function OptionsPlace()
    local width, height = Widgets.FrameUnits()
    local saved = GetPreference(kOptionsPlace)
    local w, h, left, top
    if type(saved) == 'table' and type(saved.width) == 'number' and type(saved.height) == 'number' and
        type(saved.left) == 'number' and type(saved.top) == 'number' then
        w, h, left, top = saved.width, saved.height, saved.left, saved.top
    else
        w, h = math.min(1400, width - 80), math.min(860, height - 60)
    end
    w = math.max(math.min(kOptionsMinWidth, width), math.min(w, width))
    h = math.max(math.min(kOptionsMinHeight, height), math.min(h, height))
    left = math.max(0, math.min(left or math.floor((width - w) / 2), width - w))
    top = math.max(0, math.min(top or math.floor((height - h) / 2), height - h))
    return w, h, left, top
end

--- The launcher's options page in a dialog over the game; `tab` 'keys' opens its Key bindings tab. The game stays
--- undimmed and clickable around it, so a graphics change shows behind it; it moves by its header and resizes by its
--- edges. In a low window it takes the screen and stays there.
function OpenOptions(tab)
    if currentOptions then
        currentOptions:Close()
    end
    local root = Layer()
    Anim.Attach(root)
    local low = Theme.Low()
    local w, h, left, top = OptionsPlace()
    -- In pixels from here on: where the dialog rests, which a move or a resize changes.
    local spot = { left = Scale(left), top = Scale(top) }
    local cover = low and Widgets.Modal(root, w, h) or Widgets.Modal(root, w, h, {
        see = true,
        place = function(panel, rise)
            panel.Left:Set(root.Left() + spot.left)
            panel.Top:Set(root.Top() + spot.top + rise)
        end,
    })
    local panel = cover.panel
    local dialog = { cover = cover }
    currentOptions = dialog
    local page = Group(panel, 'game options')
    LayoutHelpers.AtLeftTopIn(page, panel, low and 20 or 28, low and 10 or 24)
    page.Right:Set(function() return panel.Right() - Scale(low and 20 or 28) end)
    page.Bottom:Set(function() return panel.Bottom() - Scale(low and 12 or 20) end)
    page.Width:Set(function() return page.Right() - page.Left() end)
    page.Height:Set(function() return page.Bottom() - page.Top() end)
    -- What the options page asks of the launcher: its root, and a screen for FAF's profile dialog.
    local host = { root = root }
    function host:OpenScreen(name, build)
        local screen = Group(root, 'game options ' .. name)
        LayoutHelpers.FillParent(screen, root)
        screen.Depth:Set(function() return cover.Depth() + 50 end)
        build(screen, function() screen:Destroy() end)
    end
    local OptionsPage = import('/scfa/modules/lua/ui/launcher/optionspage.lua')
    local built, why = pcall(OptionsPage.Build, host, page)
    if not built then
        WARN('GAME MENU: the options page failed: ' .. tostring(why))
        root:Destroy()
        currentOptions = false
        import('/lua/ui/dialogs/options.lua').CreateDialog(GetFrame(0))
        return false
    end
    local view = host.optionsView
    dialog.view = view
    local close = Theme.Button(panel, '', function() dialog:Close() end, 'ghost', { icon = 'close', width = 40 })
    LayoutHelpers.AtRightTopIn(close, panel, 12, low and 8 or 12)
    close.Depth:Set(function() return page.Depth() + 20 end)
    if tab and view and view.tabs then
        view.tab = tab
        view.top = 1
    end
    if view and view.Refresh then
        view:Refresh()
    end
    -- Moved by the band above the search field (the title and the tabs), resized by any edge or corner; the place is
    -- saved when the mouse is let go.
    if not low then
        Widgets.Movable(panel, {
            header = function()
                return view and view.search and view.search.Top() or (panel.Top() + Scale(80))
            end,
            minWidth = kOptionsMinWidth,
            minHeight = kOptionsMinHeight,
            onPlace = function(newLeft, newTop, newWidth, newHeight)
                local resized = newWidth ~= spot.width or newHeight ~= spot.height
                spot.width, spot.height = newWidth, newHeight
                spot.left, spot.top = newLeft - root.Left(), newTop - root.Top()
                if resized and view and view.Refresh then
                    pcall(view.Refresh, view)
                end
            end,
            onDone = function()
                SetPreference(kOptionsPlace, {
                    left = LayoutHelpers.InvScaleNumber(spot.left),
                    top = LayoutHelpers.InvScaleNumber(spot.top),
                    width = LayoutHelpers.InvScaleNumber(panel.Width()),
                    height = LayoutHelpers.InvScaleNumber(panel.Height()),
                })
                SavePreferences()
            end,
        })
    end
    -- The page repaints as the launcher's pages do (a few times a second).
    local since = 0
    cover:SetNeedsFrameUpdate(true)
    cover.OnFrame = function(self, delta)
        since = since + delta
        if since > 0.25 and view and view.Refresh then
            since = 0
            pcall(view.Refresh, view)
        end
    end

    function dialog:Close()
        if currentOptions == dialog then
            currentOptions = false
        end
        root:Destroy()
    end

    cover.Close = function() dialog:Close() end
    LOG('GAME MENU: options open' .. (tab and (', tab ' .. tab) or ''))
    return dialog
end

--- The options dialog on screen (tests), or false.
function CurrentOptions()
    return currentOptions
end
