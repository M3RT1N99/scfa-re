-- Engine hook (data/scfa, mounted by the engine at /scfa and registered as a hook directory): appended to FAF's
-- /lua/ui/campaign/selectcampaign.lua.
--
-- The campaign's list of operations fits a window with fewer units than it is large, as a phone's. There the consoles
-- at the top and the bottom lay over the list, and with them the title and the button that starts the operation. The
-- lower console is 1020 wide; the list, 568 high and 10 above the middle, leaves room for the consoles' 72 and 96.
do
    local UiScale = import('/scfa/modules/lua/ui/uiscale.lua')
    local fafCreateUI = CreateUI
    local fafSelectOperation = SelectOperation
    local fafCreditsChooser = CreditsChooser

    function CreateUI()
        -- The first visit plays the timeline's film, which comes back here at its end.
        if not Prefs.GetFromCurrentProfile('ViewedTimeline') then
            return fafCreateUI()
        end
        UiScale.Fitted(1020, 740, function()
            fafCreateUI()
            return GUI.parent
        end)
    end

    -- What a chosen operation and the credits add to the page later.
    function SelectOperation(opData)
        UiScale.AddFitted(GUI.parent, function() fafSelectOperation(opData) end)
    end

    function CreditsChooser()
        UiScale.AddFitted(GUI.parent, fafCreditsChooser)
    end
end
