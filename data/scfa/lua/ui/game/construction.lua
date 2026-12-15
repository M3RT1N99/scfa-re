-- Engine hook (data/scfa, appended to FAF's /lua/ui/game/construction.lua): with the touch scheme Griff (issue #480,
-- docs/TOUCH_CONTROLS.md "The draft"), a build icon of this panel puts its building into Griff's draft instead of FAF's
-- ghost (griff.lua BuildIconClicked, after FAF's own handler). The panel's buttons take the handler when they are made,
-- after this runs. FAF's build mode keys arm the build mode themselves (buildmode.lua) and never come here; a
-- template's key comes without a mouse button (BuildTemplate) and a template's click is no build item's, so both stay
-- FAF's.
do
    local fafOnClickHandler = OnClickHandler
    local warned = false
    function OnClickHandler(button, modifiers)
        fafOnClickHandler(button, modifiers)
        if not rawget(_G, 'Griff_Wanted') or not Griff_Wanted() then
            return
        end
        local ok, why = pcall(function()
            import('/scfa/modules/lua/ui/griff/griff.lua').BuildIconClicked(button.Data, modifiers)
        end)
        if not ok and not warned then
            warned = true
            WARN('Griff: a build icon: ' .. tostring(why))
        end
    end
end
