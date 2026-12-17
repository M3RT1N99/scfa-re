-- Engine hook (data/scfa, appended to FAF's /lua/ui/game/orders.lua, so this file's locals are FAF's): the attack-move
-- button for factories too. FAF offers it to units that move, and a factory's rally point is an attack-move only from
-- Alt and the right button, which a touch screen doesn't have and the panel doesn't tell of. The engine gives factories
-- that same order from the button's click (CWldSessionCommands.cpp IssueScriptCommandForDrag): the engineers a factory
-- makes reclaim on their way to the rally point, and its troops stop and fight at their range.

--- Whether these units have a factory whose rally point the attack-move sets.
function AttackMoveRallies(units)
    return not table.empty(EntityCategoryFilterDown(categories.STRUCTURE * categories.RALLYPOINT, units))
end

local oldSetAvailableOrders = SetAvailableOrders
function SetAvailableOrders(availableOrders, availableToggles, newSelection)
    oldSetAvailableOrders(availableOrders, availableToggles, newSelection)
    local button = orderCheckboxMap['AttackMove']
    if button and newSelection and AttackMoveRallies(newSelection) then
        button:Enable()
    end
end
