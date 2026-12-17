-- Engine hook (data/scfa, appended to FAF's /lua/ui/game/score.lua, so this file's locals are FAF's): the score
-- panel's "Observer" row stays hidden while the panel is.
--
-- FAF's _OnBeat shows the row (observerLine:Show()) the first time the player watches without an army. A Maui control
-- draws by its own hidden flag, not its parents', so when the panel was hidden before that beat the row drew alone
-- over the screen: the launcher's background battle hides the HUD as it starts and has no army for the player, and the
-- row stood over the launcher; a game watched with the panel collapsed showed it too. Hidden again here, the row comes
-- back with the panel, as the panel's Show copies its hidden flag to every child.
do
    local fafOnBeat = _OnBeat
    local warned = false

    local function KeepObserverRowWithPanel()
        local panel = controls.bg
        if panel and observerLine and panel:IsHidden() and not observerLine:IsHidden() then
            observerLine:Hide()
        end
    end

    function _OnBeat()
        fafOnBeat()
        local ok, why = pcall(KeepObserverRowWithPanel)
        if not ok and not warned then
            warned = true
            WARN('scfa-re score hook: the observer row was not kept with the panel: ' .. tostring(why))
        end
    end
end

-- Updated UI visuals (Options > Interface): the FPS meter at the right end of the panel's map line
-- (/scfa/modules/lua/ui/remaster/fpsmeter.lua), built with the lines; it shows only while the option is on. Its graph
-- opens inside the panel below the map line, so the panel's height adds the graph's while it is open.
do
    local graphUnits = 0
    local fafArmyGroupHeight = armyGroupHeight
    function armyGroupHeight()
        return fafArmyGroupHeight() + LayoutHelpers.ScaleNumber(graphUnits)
    end

    local function Grow(units)
        graphUnits = units
        if controls.armyGroup then
            controls.armyGroup.Height:Set(armyGroupHeight())
        end
    end

    local fafSetupPlayerLines = SetupPlayerLines
    function SetupPlayerLines()
        fafSetupPlayerLines()
        local ok, why = pcall(function()
            local mapLine = nil
            for _, line in controls.armyLines or {} do
                if line.MapName then
                    mapLine = line
                end
            end
            import('/scfa/modules/lua/ui/remaster/fpsmeter.lua').Attach(mapLine, controls.bg, Grow)
        end)
        if not ok then
            WARN('scfa-re score hook: the FPS meter was not built: ' .. tostring(why))
        end
    end
end
