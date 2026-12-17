-- Engine hook (data/scfa, appended to FAF's /lua/ui/game/massfabs.lua, so this file's locals are FAF's).
--
-- FAF puts the mass fabricators' panel 500 from the window's left edge, or where the player dragged it to. In a window
-- less than 1400 wide at UI Scale 1, as a phone's is, that is on the game's tabs at the top centre, and the two show
-- through each other. There the panel goes beside the tabs, or below them where the economy panel leaves no room.
do
    -- Where the economy panel ends, in the window's units at UI Scale 1 (uiscale.lua's row of panels), and the gap.
    local economyEnd = 348
    local gap = 8

    local fafCreate = Create
    function Create(parent)
        local mfp = fafCreate(parent)
        local tabs = import('/lua/ui/game/tabs.lua').controls.parent
        local Scale = LayoutHelpers.ScaleNumber
        local wanted = mfp:_LoadPosition().left

        -- 'free' where the tabs aren't in the way, else 'beside' or 'below'; computed, so it follows the window.
        local function Place()
            local left, width = parent.Left() + Scale(wanted), Scale(mfp.DefaultWidth)
            if left + width + Scale(gap) <= tabs.Left() or left >= tabs.Right() + Scale(gap) then
                return 'free', left
            elseif tabs.Left() - Scale(gap) - width >= parent.Left() + Scale(economyEnd) then
                return 'beside', tabs.Left() - Scale(gap) - width
            end
            return 'below', tabs.Left() + math.floor((tabs.Width() - width) / 2)
        end

        -- FAF lays the panel, its arrow and its sliding out from its parent's top.
        local row = Group(parent)
        LayoutHelpers.FillParent(row, parent)
        row.Top:Set(function()
            return Place() == 'below' and tabs.Bottom() or parent.Top()
        end)
        row:DisableHitTest()
        mfp._parent = row
        LayoutHelpers.AtTopIn(mfp, row, 4)
        mfp.Left:Set(function()
            local place, left = Place()
            return left
        end)
        return mfp
    end
end
