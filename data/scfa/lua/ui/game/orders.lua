-- Engine hook (data/scfa, appended to FAF's /lua/ui/game/orders.lua, so this file's locals are FAF's): the attack-move
-- button for factories alone. FAF offers it to units that move, and a factory's rally point is an attack-move only from
-- Alt and the right button, which a touch screen doesn't have and the panel doesn't tell of. The engine gives factories
-- that same order from the button's click (CWldSessionCommands.cpp IssueScriptCommandForDrag): the engineers a factory
-- makes reclaim on their way to the rally point, and its troops stop and fight at their range. With any other unit
-- selected, the button and its order are FAF's.

--- Whether the attack-move is a rally point for these units: each one is a factory that has one. Units destroyed
--- meanwhile are left out, as FAF's CreateCommonOrders leaves them out.
function AttackMoveRallies(units)
    local alive = {}
    for _, unit in units do
        if not IsDestroyed(unit) then
            table.insert(alive, unit)
        end
    end
    local factories = EntityCategoryFilterDown(categories.STRUCTURE * categories.RALLYPOINT, alive)
    return not table.empty(factories) and table.getn(factories) == table.getn(alive)
end

local oldSetAvailableOrders = SetAvailableOrders
function SetAvailableOrders(availableOrders, availableToggles, newSelection)
    oldSetAvailableOrders(availableOrders, availableToggles, newSelection)
    local button = orderCheckboxMap['AttackMove']
    if button and newSelection and AttackMoveRallies(newSelection) then
        button:Enable()
    end
end
