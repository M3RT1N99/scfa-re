-- Engine hook (data/scfa, mounted by the engine at /scfa and registered as a hook directory): appended to
-- /lua/ui/game/replay_timeline.lua, FAF's copy of the replay timeline (issue #327), which FAF's gamemain.lua and
-- uimain.lua call. The engine's own timeline (/scfa/modules/lua/ui/game/replay_timeline.lua) is the one shown: the
-- slim bar with the replay's key moments and the events view. FAF's functions hand over to it, so one bar is built
-- whichever file a caller imports.

do
    local function Ours()
        return import('/scfa/modules/lua/ui/game/replay_timeline.lua')
    end
    function Create()
        return Ours().Create()
    end
    function Toggle()
        return Ours().Toggle()
    end
    function TogglePinned()
        return Ours().TogglePinned()
    end
    function OnEscape()
        return Ours().OnEscape()
    end
    function OnSimReplaced()
        return Ours().OnSimReplaced()
    end
    function Seek(tick)
        return Ours().Seek(tick)
    end
end
