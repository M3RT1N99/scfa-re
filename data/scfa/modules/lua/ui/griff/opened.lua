-- What FAF shows that the player opened, which nothing of the touch scheme Griff's may cover (docs/playing/TOUCH_CONTROLS.md
-- "Griff"): its windows (the chat, its options, the minimap), its popups (each question box), the dropouts of its
-- multifunction panel (the overlay filters, the map's options, the team colours) and the content of its tabs (FAF's
-- Menu, the diplomacy); and the launcher's dialogs: the game menu and the others cover the whole screen, the game's
-- options page only its window. The hooks of the files that make FAF's say each one here as it is made; griff.lua
-- looks at those that show each frame and reports them where they changed, and Griff's pieces over the picture (the
-- rail's buttons, the undo's pill, the draft's tick and cross) step aside from them until they are gone. A window may
-- stay open the whole game, as the minimap does: the rail moves beside one instead (griffhud.lua Stand). Nothing here
-- imports FAF's files at load: a window of the front end says itself here too.

-- Each control said, weakly: what it covers, a function that gives its box, or false for the control's own box; and
-- whether it is a window.
local said = setmetatable({}, {__mode = 'k'})

--- `control` was opened, and covers its own box; or the box `covers(control)` gives, left, top, right and bottom.
--- `window`: it is a window of FAF's that the player may keep open. `noMenu`: keep game fingers over it (minimap).
function Add(control, covers, window, noMenu)
    said[control] = {covers = covers or false, window = window or false, noMenu = noMenu or false}
end

local function OwnBox(control)
    return control.Left(), control.Top(), control.Right(), control.Bottom()
end

--- Whether the control shows: it is not destroyed, and neither it nor a control that holds it is hidden.
function Shows(control)
    if IsDestroyed(control) then
        return false
    end
    local at = control
    while at do
        if at:IsHidden() or at.scfaLeaving then
            return false
        end
        at = at:GetParent()
    end
    return true
end

--- What the launcher's open dialogs cover (widgets.lua Modal): the whole screen for a dimmed one, which takes every
--- press, and its panel for one that leaves the game around it in view (the game's options page).
local function LauncherDialogBoxes()
    local ok, boxes = pcall(function()
        return import('/scfa/modules/lua/ui/launcher/widgets.lua').ModalBoxes()
    end)
    return ok and boxes or {}
end

local function LauncherMenuBoxes()
    local ok, boxes = pcall(function()
        local Widgets = import('/scfa/modules/lua/ui/launcher/widgets.lua')
        if Widgets.MenuCoverBoxes then
            return Widgets.MenuCoverBoxes()
        end
        return Widgets.ModalBoxes()
    end)
    return ok and boxes or {}
end

local function AppendOpenBoxes(boxes, windows, skipNoMenu)
    for control, opened in said do
        if (not skipNoMenu or not opened.noMenu) and Shows(control) then
            local ok, left, top, right, bottom = pcall(opened.covers or OwnBox, control)
            if ok and right > left and bottom > top then
                table.insert(boxes, left)
                table.insert(boxes, top)
                table.insert(boxes, right)
                table.insert(boxes, bottom)
                if windows and opened.window then
                    table.insert(windows, left)
                    table.insert(windows, top)
                    table.insert(windows, right)
                    table.insert(windows, bottom)
                end
            end
        end
    end
end

--- The boxes of open dialogs, dropdowns and panels whose touches should use menu fingers (excludes `noMenu` windows
--- such as the minimap), in picture pixels.
function MenuBoxes()
    local boxes = LauncherMenuBoxes()
    AppendOpenBoxes(boxes, nil, true)
    return boxes
end

--- The boxes of those that show now, in the picture's pixels: left, top, right and bottom of each in one list, and the
--- windows' among them in a second. One whose box cannot be worked out is left out, as it is drawn nowhere either.
function Boxes()
    local boxes, windows = LauncherDialogBoxes(), {}
    AppendOpenBoxes(boxes, windows, false)
    return boxes, windows
end
