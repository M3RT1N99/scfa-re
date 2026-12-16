-- Engine hook (data/scfa, mounted by the engine at /scfa and registered as a hook directory): appended to FAF's
-- /lua/ui/controls/filepicker.lua, the list of files in the save, load and replay dialogs.
--
-- FAF makes the header and the rows a frame after the dialog, and again for another order or everybody's files, and
-- sets the name's font then: they get the scale of a dialog that was fitted to a small window (uiscale.lua's Fitted).
-- And its rows are 20 pixels high at every UI Scale, so from 150 % on their texts overlapped: they grow with it, and a
-- touch screen's suit a finger.
do
    local UiScale = import('/scfa/modules/lua/ui/uiscale.lua')
    local RowHeight = import('/scfa/modules/lua/ui/launcher/theme.lua').RowHeight
    local kRowHeight = 20

    local function FitRows(rows, bottom)
        local height = math.max(kRowHeight, LayoutHelpers.ScaleNumber(RowHeight() > 28 and RowHeight() or kRowHeight))
        for _, row in rows do
            row.Height:Set(height)
        end
        for index = table.getn(rows), 2, -1 do
            if rows[index].Bottom() > bottom then
                rows[index]:Destroy()
                rows[index] = nil
            end
        end
    end

    local fafSetTabConfiguration = FilePicker.SetTabConfiguration
    FilePicker.SetTabConfiguration = function(self, configID)
        UiScale.AddFitted(self, function() fafSetTabConfiguration(self, configID) end)
        local list = self._filelist
        if list.CreateOptionElements and not list.RowsFit then
            list.RowsFit = true
            local edit = self._filenameEdit
            local fafSetFont = edit.SetFont
            edit.SetFont = function(control, family, size)
                UiScale.AddFitted(self, function() fafSetFont(control, family, size) end)
            end
            local fafCreateRows = list.CreateOptionElements
            list.CreateOptionElements = function()
                UiScale.AddFitted(self, fafCreateRows)
                FitRows(self._filelistObjects, list.Bottom())
            end
        end
    end
end
