-- FAF's key actions for the touch scheme Griff (docs/TOUCH_CONTROLS.md "Keys"), as a touch screen has no keyboard: the
-- rail's button Keys (griffhud.lua) opens this panel of them in FAF's own popup, and a tap runs one as its key does. A
-- rest on one, FAF's right press, puts it in the rail as a button of its own or takes it out, and the profile keeps
-- those. Each shows FAF's own words for it, those of its key list (F1). The panel leaves out what FAF's panels have a
-- button for or Griff a gesture, what acts where the mouse is, and what FAF's developers have keys for.

local Bitmap = import('/lua/maui/bitmap.lua').Bitmap
local Group = import('/lua/maui/group.lua').Group
local LayoutHelpers = import('/lua/maui/layouthelpers.lua')
local Popup = import('/lua/ui/controls/popups/popup.lua').Popup
local Prefs = import('/lua/user/prefs.lua')
local UIUtil = import('/lua/ui/uiutil.lua')

--- The panel's columns: a heading, then FAF's actions (keyactions.lua), each with the two words its button says.
local COLUMNS = {
    {'Orders',
        {'spreadattack', 'Spread', 'attack'},
        {'filter_support_units_and_assist', 'Support', 'assist'},
        {'filter_highest_engineer_and_assist', 'Best', 'engineers'},
        {'soft_stop', 'Soft', 'stop'},
        {'dock_damaged', 'Dock', 'damaged'},
        {'load_transports_clear', 'Load', 'up'},
        {'abort_navigation', 'End', 'path'},
        {'create_build_template', 'Make', 'template'},
        {'rename', 'Rename', 'unit'},
        {'suicide', 'Self', 'destruct'},
    },
    {'Select',
        {'select_all', 'All', 'units'},
        {'select_all_onscreen', 'On', 'screen'},
        {'select_all_units_of_same_type', 'Same', 'type'},
        {'select_land', 'Land', 'units'},
        {'select_air', 'Air', 'units'},
        {'select_naval', 'Naval', 'units'},
        {'select_engineers', 'All', 'engineers'},
        {'select_all_factory_onscreen', 'All', 'factories'},
        {'select_inview_idle_mex', 'Idle', 'mexes'},
        {'select_all_radars', 'All', 'radars'},
    },
    {'Factories and parts',
        {'select_next_land_factory', 'Land', 'factory'},
        {'select_next_air_factory', 'Air', 'factory'},
        {'select_next_naval_factory', 'Naval', 'factory'},
        {'split_major_axis', 'Split', 'in two'},
        {'split_into_groups_4', 'Split', 'by four'},
        {'split_tech', 'Split', 'by tech'},
        {'split_layer', 'Split', 'by layer'},
        {'split_next', 'Next', 'part'},
        {'revert_selection_set', 'Last', 'selected'},
    },
    {'View and game',
        {'track_unit', 'Follow', 'unit'},
        {'reset_camera', 'Reset', 'view'},
        {'cam_free', 'Free', 'view'},
        {'toggle_lifebars', 'Life', 'bars'},
        {'show_enemy_life', 'Enemy', 'life'},
        {'toggle_reclaim_labels', 'Reclaim', 'labels'},
        {'toggle_disconnect_screen', 'Network', 'state'},
        {'decrease_game_speed', 'Game', 'slower'},
        {'increase_game_speed', 'Game', 'faster'},
        {'reset_game_speed', 'Normal', 'speed'},
    },
}
--- The panel in FAF's pixels: a row holds an action's name over FAF's words for it and is as high as a finger needs.
local COLUMN, ROW, GAP, MARGIN = 236, 40, 6, 18
local TITLE, HEADING = 42, 26
--- FAF's colours of its key list's rows (keybindings.lua GetLineColor), by turns, and of its words.
local ROW_COLOURS = {'ff202020', 'ff343333'}
local QUIET = 'ff9a9a9a'

--- The profile's actions in the rail, and those of a profile that chose none yet.
local PINNED = 'scfa_griff_keys'
local FIRST_PINNED = {'spreadattack'}
--- As many as the rail has room for: two rows as wide as FAF's multifunction panel, less Keys itself.
local MOST = 7

--- FAF's Distribute orders takes the orders of the unit nearest the mouse (distribute-queue.lua), and a touch screen's
--- mouse is where the last finger was, on the button here: the unit with the most orders stands where it looks.
local function Distribute()
    local place, most = false, 0
    for _, unit in EntityCategoryFilterOut(categories.FACTORY, GetSelectedUnits() or {}) do
        local orders = table.getn(unit:GetCommandQueue() or {})
        if orders > most then
            place, most = unit:GetPosition(), orders
        end
    end
    local fafs = import('/lua/ui/game/hotkeys/distribute-queue.lua')
    fafs.GetMouseWorldPos = place and function() return place end or nil
    local ok, failure = pcall(fafs.DistributeOrders, true)
    fafs.GetMouseWorldPos = nil
    if not ok then
        error(failure, 0)
    end
end

--- FAF's actions by name (keymapper.lua), the player's own ones among them.
local function Actions()
    return import('/lua/keymap/keymapper.lua').GetKeyActions()
end

--- Runs FAF's action `name` as its key does.
function Run(name)
    local ok, failure = pcall(function()
        if name == 'spreadattack' then
            Distribute()
        else
            ConExecute(Actions()[name].action)
        end
    end)
    if not ok then
        WARN('Griff: the key action ' .. name .. ': ' .. tostring(failure))
    end
end

--- The actions in the rail, in the order the player put them there, each with its button's two words, less those that
--- this FAF doesn't have.
function Pinned()
    local words, actions = {}, Actions()
    for _, column in COLUMNS do
        for at = 2, table.getn(column) do
            words[column[at][1]] = column[at]
        end
    end
    local pinned = {}
    for _, name in Prefs.GetFromCurrentProfile(PINNED) or FIRST_PINNED do
        if words[name] and actions[name] then
            table.insert(pinned, words[name])
        end
    end
    return pinned
end

--- Puts the action in the rail, or takes it out; whether it is there now. A full rail takes no more.
function Pin(name)
    local pinned, there = {}, false
    for _, entry in Pinned() do
        if entry[1] == name then
            there = true
        else
            table.insert(pinned, entry[1])
        end
    end
    local added = not there and table.getn(pinned) < MOST
    if added then
        table.insert(pinned, name)
    end
    Prefs.SetToCurrentProfile(PINNED, pinned)
    SavePreferences()
    return added
end

--- As many of the words as fit the text's width, and dots where some are left out.
local function Fit(text, words)
    local fitting, cut = words, words
    while text:GetStringAdvance(fitting) > text.Width() and string.find(cut, ' ') do
        cut = string.gsub(cut, '%s+%S*$', '')
        fitting = cut .. ' ...'
    end
    text:SetText(fitting)
end

--- A row of the panel: the action's name over FAF's words for it, lit in the faction's colour while it is in the rail.
local function Row(content, entry, colour, words)
    local row = Bitmap(content)
    LayoutHelpers.SetDimensions(row, COLUMN, ROW)
    local name = UIUtil.CreateText(row, entry[2] .. ' ' .. entry[3], 14, UIUtil.bodyFont)
    name:DisableHitTest()
    LayoutHelpers.AtLeftTopIn(name, row, 8, 4)
    local told = UIUtil.CreateText(row, '', 11, UIUtil.bodyFont)
    told:SetColor(QUIET)
    told:DisableHitTest()
    LayoutHelpers.AtLeftTopIn(told, row, 8, 22)
    LayoutHelpers.SetWidth(told, COLUMN - 14)
    Fit(told, words)
    row.Light = function(pinned)
        row:SetSolidColor(pinned and UIUtil.factionBackColor or colour)
    end
    return row
end

--- The open panel, or false.
local open = false

--- Puts the panel away where it is open.
function Close()
    if open then
        open:Close()
    end
end

--- Opens the panel over the game. `changed` is called when the player put an action in the rail or took one out.
function Open(changed)
    local actions = Actions()
    local told = import('/lua/keymap/keydescriptions.lua').keyDescriptions
    local pinned = {}
    for _, entry in Pinned() do
        pinned[entry[1]] = true
    end
    local columns, rows = table.getn(COLUMNS), 0
    for _, column in COLUMNS do
        rows = math.max(rows, table.getn(column) - 1)
    end
    local width = 2 * MARGIN + columns * COLUMN + (columns - 1) * GAP
    local height = TITLE + HEADING + rows * ROW + MARGIN

    import('/scfa/modules/lua/ui/uiscale.lua').Fitted(width + 2 * MARGIN, height + 2 * MARGIN, function()
        local content = Group(GetFrame(0))
        LayoutHelpers.SetDimensions(content, width, height)
        local popup = Popup(GetFrame(0), content)
        local Closed = popup.OnClosed
        popup.OnClosed = function(self)
            open = false
            Closed(self)
        end
        open = popup

        local title = UIUtil.CreateText(content, 'Keys', 20, UIUtil.titleFont)
        LayoutHelpers.AtLeftTopIn(title, content, MARGIN + 8, 8)
        local help = UIUtil.CreateText(content, 'Tap: do it.  Hold: a button of its own at the left', 13, UIUtil.bodyFont)
        help:SetColor(QUIET)
        LayoutHelpers.AtRightTopIn(help, content, MARGIN + 8, 14)

        for index, column in COLUMNS do
            local left = MARGIN + (index - 1) * (COLUMN + GAP)
            local heading = UIUtil.CreateText(content, column[1], 15, UIUtil.bodyFont)
            heading:SetColor(UIUtil.factionTextColor)
            LayoutHelpers.AtLeftTopIn(heading, content, left + 8, TITLE + 2)
            local line = 0
            for at = 2, table.getn(column) do
                local entry = column[at]
                local name = entry[1]
                if actions[name] then
                    local row = Row(content, entry, ROW_COLOURS[math.mod(line, 2) + 1], LOC(told[name] or ''))
                    LayoutHelpers.AtLeftTopIn(row, content, left, TITLE + HEADING + line * ROW)
                    row.Light(pinned[name])
                    row.HandleEvent = function(self, event)
                        if event.Type == 'ButtonPress' and event.Modifiers.Right then
                            row.Light(Pin(name))
                            changed()
                        elseif event.Type == 'ButtonPress' then
                            popup:Close()
                            Run(name)
                        end
                        return true
                    end
                    line = line + 1
                end
            end
        end
        return popup
    end)
end
