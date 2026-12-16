-- Engine hook (data/scfa, appended to FAF's /lua/ui/controls/popups/popup.lua): a popup, each of FAF's question boxes,
-- is what the player opened, which no piece of the touch scheme Griff's may cover (issue #480,
-- /scfa/modules/lua/ui/griff/opened.lua): its shadow over the whole screen takes every press outside it, which closes
-- it. And Esc in the lobby's chat line, which FAF takes for leaving, closes the newest (lobby.lua).
do
    local open = {} -- the popups made, the newest last, until they are found destroyed

    --- Has the newest popup on screen do what Esc does to it, and says whether there was one.
    function CloseNewest()
        for i = table.getn(open), 1, -1 do
            local popup = open[i]
            if IsDestroyed(popup) then
                table.remove(open, i)
            elseif not popup:IsHidden() then
                popup:OnEscapePressed()
                return true
            end
        end
        return false
    end

    local fafInit = Popup.__init
    Popup.__init = function(self, GUI, content)
        fafInit(self, GUI, content)
        table.insert(open, self)
        if rawget(_G, 'Griff_Wanted') and Griff_Wanted() then
            import('/scfa/modules/lua/ui/griff/opened.lua').Add(self, function()
                local frame = GetFrame(0)
                return frame.Left(), frame.Top(), frame.Right(), frame.Bottom()
            end)
        end
    end
end
