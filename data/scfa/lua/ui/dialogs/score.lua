-- Engine hook (data/scfa, mounted by the engine at /scfa and registered as a hook directory): appended to FAF's
-- /lua/ui/dialogs/score.lua.
--
-- The score screen gets a scale that fits the window (uiscale.lua's BeginScore), and a touch screen's fingers are the
-- menus' on it: it covers the map, which they moved until then, after the game's end too.
do
    local fafCreateDialog2 = CreateDialog2
    function CreateDialog2(victory, showCampaign, operationVictoryTable, midGame)
        import('/scfa/modules/lua/ui/uiscale.lua').BeginScore()
        if rawget(_G, 'Touch_SetFingers') then
            Touch_SetFingers(true)
        end
        fafCreateDialog2(victory, showCampaign, operationVictoryTable, midGame)
    end
end
