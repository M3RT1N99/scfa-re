-- Engine hook (data/scfa, mounted by the engine at /scfa and registered as a hook directory): appended to FAF's
-- /lua/ui/notify/customiser.lua, so this file's locals are FAF's.
--
-- Notify Management fits a window with fewer units than it is large, as a phone's: its buttons were out of reach.
do
    local fafCreateUI = CreateUI
    function CreateUI()
        import('/scfa/modules/lua/ui/uiscale.lua').Fitted(1040, 790, function()
            fafCreateUI()
            return popup
        end)
    end
end
