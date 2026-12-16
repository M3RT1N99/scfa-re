-- Engine hook (data/scfa, mounted by the engine at /scfa and registered as a hook directory): appended to FAF's
-- /lua/ui/dialogs/hotstats.lua, so this file's locals are FAF's.
--
-- The score screen's charts read UI Scale once, when FAF's file loads: they follow the scale the screen has
-- (/scfa/modules/lua/ui/uiscale.lua).
function SetPixelScaleFactor(scale)
    pixelScaleFactor = scale
end
