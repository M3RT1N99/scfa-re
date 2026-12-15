-- Engine hook (data/scfa, appended to FAF's /lua/ui/controls/popups/popup.lua): a popup, each of FAF's question boxes,
-- is what the player opened, which no piece of the touch scheme Griff's may cover (issue #480,
-- /scfa/modules/lua/ui/griff/opened.lua): its shadow over the whole screen takes every press outside it, which closes
-- it.
do
    local fafInit = Popup.__init
    Popup.__init = function(self, GUI, content)
        fafInit(self, GUI, content)
        if rawget(_G, 'Griff_Wanted') and Griff_Wanted() then
            import('/scfa/modules/lua/ui/griff/opened.lua').Add(self, function()
                local frame = GetFrame(0)
                return frame.Left(), frame.Top(), frame.Right(), frame.Bottom()
            end)
        end
    end
end
