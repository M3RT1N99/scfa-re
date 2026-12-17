-- Engine hook (data/scfa, appended to FAF's /lua/ui/game/missiontext.lua, so this file's locals are FAF's): the
-- speaker's window of a campaign on a touch screen or in a low window. FAF puts the picture under the multifunction
-- panel and the words under the picture, 395 of its pixels down: in a window lower than 600 the words were below the
-- screen but for their first line, and on a touch screen the picture lay over the touch scheme's buttons
-- (docs/TOUCH_CONTROLS.md "The rail"), whatever the window's height. There the picture is half as large, beside those
-- panels and under the tabs at the top, with the words at its right; in a cinematic, where the panels are gone, both
-- stand at the bottom.
do
    --- A window lower than this, in FAF's pixels at the HUD's scale, as the launcher's low layout (theme.lua).
    local LOW = 600
    --- The picture's size of FAF's, and where the picture and the words go: from the left and the top, in a cinematic
    --- from the left and the bottom. Right of the rail's undo button (220), under the tabs (65).
    local PICTURE = 0.5
    local LEFT, TOP = 226, 72
    local NIS_LEFT, NIS_BOTTOM = 20, 14
    --- The words from the picture, past their own frame's edge.
    local GAP, DOWN = 34, 26
    --- FAF's size of the film and of what covers it (PlayMFDMovie).
    local FILM = 190

    local function Low()
        return GetFrame(0).Height() / LayoutHelpers.GetPixelScaleFactor() < LOW
    end

    --- A touch screen plays with Griff, whose rail stands where FAF puts the picture: a phone of 1080 lines at two
    --- thirds of its display's 2.8125 has 617 of FAF's pixels, not low, and the rail all the same.
    local function Touch()
        return rawget(_G, 'Touch_Screen') ~= nil and Touch_Screen()
    end

    --- The picture's frame, its film and the cover at their part of FAF's size, once for each speaker.
    local function Shrink(brackets)
        if brackets.scfaLow then
            return
        end
        brackets.scfaLow = true
        -- FAF's frame opens up to the size of its bitmap (PlayMFDMovie's OnFrame).
        local width, height = brackets.BitmapWidth, brackets.BitmapHeight
        brackets.BitmapWidth = function() return width() * PICTURE end
        brackets.BitmapHeight = function() return height() * PICTURE end
        local panel = brackets.panel
        panel.Width:Set(function() return LayoutHelpers.ScaleNumber(panel.BitmapWidth() * PICTURE) end)
        panel.Height:Set(function() return LayoutHelpers.ScaleNumber(panel.BitmapHeight() * PICTURE) end)
        LayoutHelpers.SetDimensions(brackets.cover, FILM * PICTURE, FILM * PICTURE)
        LayoutHelpers.SetDimensions(brackets.movie, FILM * PICTURE, FILM * PICTURE)
    end

    local oldSetLayout = SetLayout
    function SetLayout()
        local brackets = controls.movieBrackets
        if not brackets or not (brackets.scfaLow or Touch() or Low()) then
            return oldSetLayout()
        end
        Shrink(brackets)
        local words = controls.subtitles.text[1]
        local size = brackets.BitmapWidth()
        if GameMain.IsNISMode() then
            LayoutHelpers.AtLeftIn(brackets, GetFrame(0), NIS_LEFT)
            brackets.Top:Set(function()
                return GetFrame(0).Bottom() - LayoutHelpers.ScaleNumber(brackets.BitmapHeight() + NIS_BOTTOM)
            end)
            LayoutHelpers.AtLeftIn(words, GetFrame(0), NIS_LEFT + size + GAP)
        else
            LayoutHelpers.AtLeftTopIn(brackets, GetFrame(0), LEFT, TOP)
            LayoutHelpers.AtLeftIn(words, GetFrame(0), LEFT + size + GAP)
        end
        -- The frame opens from the size of a point: the words keep their place from its corner.
        LayoutHelpers.AtTopIn(words, brackets, DOWN)
    end
end
