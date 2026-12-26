-- Engine hook (data/scfa, appended to FAF's /lua/ui/game/multifunction.lua): the multifunction panel's dropouts, the
-- overlay filters' list right of the panel, the map's options and the team colours in the middle, are what the player
-- opened, which no piece of the touch scheme Griff's may cover (issue #480, /scfa/modules/lua/ui/griff/opened.lua).
-- Each comes from one background, whose box holds its rows.
do
    local fafCreateDropoutBG = CreateDropoutBG
    function CreateDropoutBG(createConnector)
        local background = fafCreateDropoutBG(createConnector)
        if background and ((rawget(_G, 'Touch_Screen') and Touch_Screen()) or (rawget(_G, 'Griff_Wanted') and Griff_Wanted())) then
            import('/scfa/modules/lua/ui/griff/opened.lua').Add(background)
        end
        return background
    end
end
