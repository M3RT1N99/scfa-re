-- Engine hook (data/scfa, mounted by the engine at /scfa and registered as a hook directory): appended to FAF's
-- /lua/ui/dialogs/saveload.lua, so this file's locals are FAF's.
--
-- The save and load dialogs fit a window with fewer units than they are large, as a phone's: their buttons were under
-- its lower edge.

do
    local Fitted = import('/scfa/modules/lua/ui/uiscale.lua').Fitted
    local kWidth, kHeight = 740, 620 -- FAF's panel with the brackets around it

    local function Fitting(create)
        return function(parent, exitBehavior, fileType)
            Fitted(kWidth, kHeight, function()
                create(parent, exitBehavior, fileType)
                return dlg
            end)
        end
    end
    CreateSaveDialog = Fitting(CreateSaveDialog)
    CreateLoadDialog = Fitting(CreateLoadDialog)
end
