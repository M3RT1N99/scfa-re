-- Engine hook (data/scfa, appended to FAF's /lua/ui/controls/popups/popup.lua): a popup, each of FAF's question boxes,
-- is what the player opened, which no piece of the touch scheme Griff's may cover (issue #480,
-- /scfa/modules/lua/ui/griff/opened.lua): its shadow over the whole screen takes every press outside it, which closes
-- it. And Esc in the lobby's chat line, which FAF takes for leaving, closes the newest (lobby.lua).
do
    local popups = {} -- the newest last

    --- Those still there.
    local function Open()
        for i = table.getn(popups), 1, -1 do
            if IsDestroyed(popups[i]) then
                table.remove(popups, i)
            end
        end
        return popups
    end

    --- Has the newest popup on screen do what Esc does to it, and says whether there was one.
    function CloseNewest()
        local open = Open()
        for i = table.getn(open), 1, -1 do
            if not open[i]:IsHidden() then
                open[i]:OnEscapePressed()
                return true
            end
        end
        return false
    end

    local fafInit = Popup.__init
    Popup.__init = function(self, GUI, content)
        fafInit(self, GUI, content)
        table.insert(Open(), self)
        if (rawget(_G, 'Touch_Screen') and Touch_Screen()) or (rawget(_G, 'Griff_Wanted') and Griff_Wanted()) then
            import('/scfa/modules/lua/ui/griff/opened.lua').Add(self, function()
                local frame = GetFrame(0)
                return frame.Left(), frame.Top(), frame.Right(), frame.Bottom()
            end)
        end
    end
end
