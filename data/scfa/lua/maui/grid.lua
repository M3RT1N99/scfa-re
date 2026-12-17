-- Engine hook (data/scfa, mounted by the engine at /scfa and registered as a hook directory): appended to
-- /lua/maui/grid.lua.
--
-- The interface scale without a restart (/scfa/modules/lua/ui/uiscale.lua): a grid also keeps the size its items were
-- given, so a later scale change reaches them (FAF's Grid stores the scaled size once). The orders panel has one grid
-- for the whole match: after a change to a smaller scale its second row, Overcharge and the shield's button among it,
-- didn't fit any more and stayed hidden.

do
    local ScaleNumber = import('/lua/maui/layouthelpers.lua').ScaleNumber
    local OldInit, OldSetDimensions = Grid.__init, Grid.SetDimensions

    Grid.__init = function(self, parent, itemWidth, itemHeight)
        OldInit(self, parent, itemWidth, itemHeight)
        self._itemSize = { itemWidth, itemHeight }
    end

    Grid.SetDimensions = function(self, itemWidth, itemHeight)
        OldSetDimensions(self, itemWidth, itemHeight)
        self._itemSize = { itemWidth, itemHeight }
    end

    --- Gives the items their size at the scale of now. They are laid out for it with the next EndBatch.
    Grid.ScaleItems = function(self)
        self._itemWidth = ScaleNumber(self._itemSize[1])
        self._itemHeight = ScaleNumber(self._itemSize[2])
        -- How many fit is cached and reads the sizes as plain numbers: set again, as SetDimensions does. A hidden grid
        -- lays its items out when it is shown (OnHide); laid out now, they would draw over the hidden panel.
        local visible = rawget(self, '_visible')
        if not visible then
            return
        end
        local hidden = self:IsHidden()
        for axis, count in { Horz = function() return math.floor(self.Width() / self._itemWidth) end,
                             Vert = function() return math.floor(self.Height() / self._itemHeight) end } do
            local var = visible[axis]
            local onDirty = var.OnDirty
            if hidden then
                var.OnDirty = nil
            end
            var:Set(count)
            var.OnDirty = onDirty
        end
    end
end
