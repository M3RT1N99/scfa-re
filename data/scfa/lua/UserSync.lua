-- Engine hook on /lua/UserSync.lua (appended to FAF's file).
--
-- The changelog preview's scene (Sync.ScfaPreviewScene: the two copies' entity ids and ranges) reaches its overlay,
-- which draws their range rings. Only a preview session's sim sends it.

do
    local previewOnSync = OnSync
    function OnSync()
        previewOnSync()
        if Sync.ScfaPreviewScene then
            local ok, why = pcall(function()
                import('/scfa/modules/lua/ui/game/unitpreview.lua').OnScene(Sync.ScfaPreviewScene)
            end)
            if not ok then
                WARN('UNIT PREVIEW: ' .. tostring(why))
            end
        end
    end
end

-- The launcher's background battle: the armies' start positions (Sync.ScfaBattleSpawns) and where the fight is
-- (Sync.ScfaBattleFocus) for the launcher's camera, and the unit the Units page asked to see (Sync.ScfaBattleShowcase).
do
    local battleOnSync = OnSync
    function OnSync()
        battleOnSync()
        if Sync.ScfaBattleFocus or Sync.ScfaBattleSpawns or Sync.ScfaBattleShowcase then
            local ok, why = pcall(function()
                local Battle = import('/scfa/modules/lua/ui/launcher/battle.lua')
                if Sync.ScfaBattleSpawns then
                    Battle.OnSpawns(Sync.ScfaBattleSpawns)
                end
                if Sync.ScfaBattleFocus then
                    Battle.OnFocus(Sync.ScfaBattleFocus)
                end
                if Sync.ScfaBattleShowcase then
                    Battle.OnShowcase(Sync.ScfaBattleShowcase)
                end
            end)
            if not ok then
                WARN('MENU BATTLE: ' .. tostring(why))
            end
        end
    end
end

-- A replay's key moments for its timeline (/scfa/modules/lua/ui/game/replay_events.lua): every army's score, which a
-- replay's viewer gets in full, with the tick it belongs to.
do
    local eventsOnSync = OnSync
    function OnSync()
        eventsOnSync()
        if Sync.Score and SessionIsReplay() then
            local ok, why = pcall(function()
                import('/scfa/modules/lua/ui/game/replay_events.lua').OnScore(Sync.Score, GameTick())
            end)
            if not ok then
                WARN('REPLAY EVENTS: ' .. tostring(why))
            end
        end
    end
end
