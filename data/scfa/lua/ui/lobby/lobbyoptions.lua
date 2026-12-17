-- Engine hook (data/scfa, mounted by the engine at /scfa and registered as a hook directory): appended to FAF's
-- /lua/ui/lobby/lobbyOptions.lua, so this file's locals are FAF's.
--
-- Instant assist (src/moho/sim/FafGameVersion.h, EScfaSimFix::InstantAssist): an engineer told to assist a factory or
-- other structure it already stands in build range of works from where it stands instead of walking up first. It
-- changes what the sim computes, so it is a game option: the launch carries it to every player's sim and into the
-- replay, and the engine starts such a game only when every player's game has the feature.
table.insert(globalOpts, {
    default = 1,
    label = "Instant Assist",
    help = "Engineers told to assist a factory or other structure they are already in build range of work from where they stand, without walking up to it first. Every player needs this engine.",
    key = 'FafInstantAssist',
    values = {
        {
            text = "Off",
            help = "Engineers walk up to a factory before assisting it, as in the original game.",
            key = 'Off',
        },
        {
            text = "On",
            help = "Engineers in build range of a factory or structure assist it from where they stand.",
            key = 'On',
        },
    },
})
