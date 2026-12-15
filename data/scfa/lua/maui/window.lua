-- Engine hook (data/scfa, appended to FAF's /lua/maui/window.lua): each window, the chat's, its options', the
-- minimap's, is one the player opened, which no piece of the touch scheme Griff's may cover (issue #480,
-- /scfa/modules/lua/ui/griff/opened.lua): its own box, where its title and its borders for a resize lie.
do
    local fafInit = Window.__init
    Window.__init = function(self, ...)
        fafInit(self, unpack(arg))
        if rawget(_G, 'Griff_Wanted') and Griff_Wanted() then
            import('/scfa/modules/lua/ui/griff/opened.lua').Add(self)
        end
    end
end
