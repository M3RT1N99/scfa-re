-- Engine hook (data/scfa, appended to FAF's /lua/maui/window.lua): each window, the chat's, its options', the
-- minimap's, is one the player opened, which no piece of the touch scheme Griff's may cover (issue #480,
-- /scfa/modules/lua/ui/griff/opened.lua): its own box, where its title and its borders for a resize lie. A window may
-- stay open the whole game, so Griff's rail moves beside one; not beside the chat's, which closes by itself, as the rail
-- would move back under a finger.
do
    local fafInit = Window.__init
    Window.__init = function(self, ...)
        fafInit(self, unpack(arg))
        if (rawget(_G, 'Touch_Screen') and Touch_Screen()) or (rawget(_G, 'Griff_Wanted') and Griff_Wanted()) then
            -- The name of its place in the prefs: chat_window_v2 in FAF now, chat_window before.
            local pref = string.lower(tostring(arg[8]))
            local chat = string.find(pref, '^chat_window') ~= nil
            local minimap = string.find(pref, 'minimap') ~= nil
            import('/scfa/modules/lua/ui/griff/opened.lua').Add(self, false, not chat, minimap)
        end
    end
end
