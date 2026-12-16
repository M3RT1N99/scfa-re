-- Engine hook (data/scfa, mounted by the engine at /scfa and registered as a hook directory): appended to FAF's
-- /lua/ui/dialogs/replay.lua.
--
-- The dialog that saves and loads replays fits a window with fewer units than it is large, as a phone's (saveload.lua
-- beside this file does the same for saved games).
do
    local fafCreateDialog = CreateDialog

    function CreateDialog(over, isLoad, exitBehavior)
        import('/scfa/modules/lua/ui/uiscale.lua').Fitted(740, 620, function()
            local before = {}
            over:ApplyFunction(function(child) before[child] = true end)
            fafCreateDialog(over, isLoad, exitBehavior)
            -- FAF doesn't return the dialog: it is the new control with the brackets around it.
            local dialog = nil
            over:ApplyFunction(function(child)
                if not before[child] and child.brackets then
                    dialog = child
                end
            end)
            return dialog
        end)
    end
end
