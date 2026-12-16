-- Engine hook (data/scfa, mounted by the engine at /scfa and registered as a hook directory): appended to FAF's
-- /lua/ui/lobby/presets.lua, so this file's locals are FAF's.
--
-- The lobby's presets fit a window with fewer units than they are large, as a phone's: their buttons were out of reach.
do
    local fafCreateUI = CreateUI
    function CreateUI(parent)
        import('/scfa/modules/lua/ui/uiscale.lua').Fitted(620, 550, function()
            fafCreateUI(parent)
            return GUI:GetParent()
        end)
    end
end
