-- faf_re_iassist: sim half of the assist start test (tools/scenarios/1p-instant-assist.yaml).
-- Engineers that already stand within build range of a target are told to assist it, the way the UI's
-- assist does, and the script measures how far each walks before it starts working. Everything is ordered
-- by this script, so a replay of the game holds no commands and plays the same test headless under any switch.
--
-- Cases, each at the same spot after the previous one is cleared:
--   guard_build:   IssueGuard on a T3 power generator a T3 engineer is building; helpers on a ring in range.
--   repair_build:  IssueRepair on the same kind of target.
--   guard_stacked: IssueGuard by helpers standing packed together in range.
--   guard_factory: IssueGuard on a T1 land factory building tanks; helpers on a ring in range.
--   guard_factory_near: the same with the helpers 6 from the factory's centre (within twice their build distance).
--   guard_factory_idle: IssueGuard on a factory that builds nothing; helpers on a ring in range.
--   guard_engineer: IssueGuard on the engineer that builds the generator; helpers in range of the generator.
-- Lines: "IASSIST <case> RESULT helpers=N working=W firstTick=<median>/<max> moved=<mean>/<max> ...",
-- then "IASSIST DONE".

local ScenarioUtils = import('/lua/sim/ScenarioUtilities.lua')

local Builder = 'uel0309'
local Helper = 'uel0105'
local Target = 'ueb1301'
local Factory = 'ueb0101'
local Tank = 'uel0201'
local Helpers = 8
local WatchTicks = 200
local LandRadius = 40

local function IsLand(x, z)
    if x < 64 or z < 64 or x > 960 or z > 960 then
        return false
    end
    return GetTerrainHeight(x, z) >= GetSurfaceHeight(x, z)
end

local function IsFlatOpenLand(x, z)
    if not IsLand(x, z) then
        return false
    end
    local h = GetTerrainHeight(x, z)
    for i = 0, 15 do
        local a = i * math.pi / 8
        for _, r in { LandRadius / 3, LandRadius * 2 / 3, LandRadius } do
            local px, pz = x + math.cos(a) * r, z + math.sin(a) * r
            if not IsLand(px, pz) or math.abs(GetTerrainHeight(px, pz) - h) > 3 then
                return false
            end
        end
    end
    return true
end

local function FindSpot(sx, sz)
    for r = 60, 480, 8 do
        for i = 0, 31 do
            local a = i * math.pi / 16
            local x, z = sx + math.cos(a) * r, sz + math.sin(a) * r
            if IsFlatOpenLand(x, z) then
                return math.floor(x) + 0.5, math.floor(z) + 0.5
            end
        end
    end
    return nil
end

local function Spawn(army, id, x, z)
    return CreateUnitHPR(id, army, x, GetTerrainHeight(x, z), z, 0, 0, 0)
end

local function Alive(units)
    local out = {}
    for _, u in units do
        if not u:IsDead() then
            table.insert(out, u)
        end
    end
    return out
end

local function Clear(units)
    for _, u in Alive(units) do
        u:Destroy()
    end
end

-- The same reach as the sim's build-range test: MaxBuildDistance plus the larger footprint side of the
-- helper plus the larger skirt side of the target, measured between centres.
local function Reach(helperBp, targetBp)
    local foot = math.max(helperBp.Footprint.SizeX or 1, helperBp.Footprint.SizeZ or 1)
    local skirt = math.max(targetBp.Physics.SkirtSizeX or 1, targetBp.Physics.SkirtSizeZ or 1)
    return (helperBp.Economy.MaxBuildDistance or 5) + foot + skirt
end

local function Ring(army, cx, cz, radius, count, phase)
    local units = {}
    for i = 0, count - 1 do
        local a = phase + i * 2 * math.pi / count
        table.insert(units, Spawn(army, Helper, cx + math.cos(a) * radius, cz + math.sin(a) * radius))
    end
    return units
end

local function Pack(army, x, z, count)
    local units = {}
    for i = 0, count - 1 do
        table.insert(units, Spawn(army, Helper, x + math.mod(i, 3) * 0.6, z + math.floor(i / 3) * 0.6))
    end
    return units
end

-- An engineer assisting a factory guards it with the unit inside as its focus (as tools/scenarios/crowd-assist counts).
local function IsWorking(u)
    return u:IsUnitState('Repairing') or u:IsUnitState('Building') or
        (u:IsUnitState('Guarding') and u:GetFocusUnit() ~= nil)
end

-- Watches the helpers after the order: the tick each first works, how far it is from where it stood then,
-- and the farthest it went before working.
local function Watch(name, helpers, targetFn, ticksToWatch)
    local start, first, movedAtWork, farthest = {}, {}, {}, {}
    for i, u in helpers do
        local p = u:GetPosition()
        start[i] = { p[1], p[3] }
        farthest[i] = 0
    end
    for t = 1, ticksToWatch or WatchTicks do
        WaitTicks(1)
        for i, u in helpers do
            if not u:IsDead() and first[i] == nil then
                local p = u:GetPosition()
                local d = VDist2(p[1], p[3], start[i][1], start[i][2])
                if d > farthest[i] then farthest[i] = d end
                if IsWorking(u) then
                    first[i] = t
                    movedAtWork[i] = d
                end
            end
        end
    end
    local ticks, working, movedSum, movedMax, wentMax = {}, 0, 0, 0, 0
    for i = 1, table.getn(helpers) do
        if first[i] then
            working = working + 1
            table.insert(ticks, first[i])
            movedSum = movedSum + movedAtWork[i]
            if movedAtWork[i] > movedMax then movedMax = movedAtWork[i] end
        end
        if farthest[i] > wentMax then wentMax = farthest[i] end
    end
    table.sort(ticks)
    local median = ticks[math.floor((table.getn(ticks) + 1) / 2)] or -1
    local maxTick = ticks[table.getn(ticks)] or -1
    local target = targetFn and targetFn() or nil
    local tp = target and not target:IsDead() and target:GetPosition() or nil
    -- endInRange: helpers in build range of the target at the end; endMoved: the farthest any helper stands from
    -- where it started, at the end (a walk after it first worked shows here).
    local inRange, endMoved = 0, 0
    for i, u in helpers do
        if not u:IsDead() then
            local p = u:GetPosition()
            endMoved = math.max(endMoved, VDist2(p[1], p[3], start[i][1], start[i][2]))
            if tp and VDist2(p[1], p[3], tp[1], tp[3]) < Reach(u:GetBlueprint(), target:GetBlueprint()) then
                inRange = inRange + 1
            end
        end
    end
    LOG(string.format(
        'IASSIST %s RESULT helpers=%d working=%d firstTick=%d/%d moved=%.2f/%.2f farthest=%.2f endInRange=%d endMoved=%.2f',
        name, table.getn(helpers), working, median, maxTick,
        working > 0 and movedSum / working or 0, movedMax, wentMax, inRange, endMoved))
end

-- A T3 engineer starts the generator; returns the builder and, once it exists, the generator.
local function StartBuild(army, cx, cz)
    local builder = Spawn(army, Builder, cx - 9, cz)
    IssueBuildMobile({ builder }, { cx, GetTerrainHeight(cx, cz), cz }, Target, {})
    local target
    for _ = 1, 200 do
        WaitTicks(1)
        target = builder:GetFocusUnit()
        if target then break end
    end
    WaitTicks(5)
    return builder, target
end

local function BuildCase(army, cx, cz, name, order)
    local builder, target = StartBuild(army, cx, cz)
    if not target then
        LOG('IASSIST ' .. name .. ' no build started')
        Clear({ builder })
        return
    end
    local reach = Reach(__blueprints[Helper], target:GetBlueprint())
    local helpers
    if name == 'guard_stacked' then
        helpers = Pack(army, cx + reach - 2.5, cz + 0.5, Helpers)
    else
        helpers = Ring(army, cx, cz, reach - 1.5, Helpers, 0.3)
    end
    WaitTicks(2)
    LOG(string.format('IASSIST %s START reach=%.2f maxBuildDistance=%.2f', name, reach,
        __blueprints[Helper].Economy.MaxBuildDistance))
    if order == 'repair' then
        IssueRepair(helpers, target)
    elseif order == 'guard_engineer' then
        IssueGuard(helpers, builder)
    else
        IssueGuard(helpers, target)
    end
    Watch(name, helpers, function() return target end)
    Clear(helpers)
    Clear({ builder, target })
    WaitTicks(10)
end

-- Unit states of the helpers, counted, for the log.
local function States(helpers)
    local counts = {}
    for _, u in Alive(helpers) do
        for _, state in { 'Guarding', 'Moving', 'Repairing', 'Building', 'Busy' } do
            if u:IsUnitState(state) then
                counts[state] = (counts[state] or 0) + 1
            end
        end
    end
    local text = ''
    for state, n in counts do
        text = text .. ' ' .. state .. '=' .. n
    end
    return text
end

-- Finished tanks of the army, for the factory cases' production count.
local function Tanks()
    local n = 0
    for _, u in ArmyBrains[1]:GetListOfUnits(categories[Tank], false) do
        if not u:IsDead() and u:GetFractionComplete() >= 1 then n = n + 1 end
    end
    return n
end

-- One factory building tanks, assisted by a ring of helpers at each radius in turn (from the factory's centre;
-- nil: just inside build range), each watched for FactoryTicks so a walk between two tanks shows. A second
-- factory made after the first was cleared didn't start building, so both rings share one. With idle, the
-- factory builds nothing.
local FactoryTicks = 400
local function FactoryCases(army, cx, cz, cases, idle)
    local factory = Spawn(army, Factory, cx, cz)
    if not idle then
        IssueBuildFactory({ factory }, Tank, 500)
    end
    WaitTicks(20)
    local reach = Reach(__blueprints[Helper], factory:GetBlueprint())
    for _, case in cases do
        local name, radius = case[1], case[2] or (reach - 1.5)
        local helpers = Ring(army, cx, cz, radius, Helpers, 0.3)
        WaitTicks(2)
        local tanksBefore = Tanks()
        LOG(string.format('IASSIST %s START reach=%.2f radius=%.2f factoryBuilding=%s', name, reach, radius,
            tostring(factory:GetFocusUnit() ~= nil)))
        IssueGuard(helpers, factory)
        Watch(name, helpers, function() return factory end, FactoryTicks)
        LOG(string.format('IASSIST %s END factoryBuilding=%s tanksBuilt=%d states:%s', name,
            tostring(factory:GetFocusUnit() ~= nil), Tanks() - tanksBefore, States(helpers)))
        Clear(helpers)
        WaitTicks(10)
    end
    local brain = factory:GetAIBrain()
    Clear(brain:GetListOfUnits(categories.MOBILE, false))
    Clear({ factory })
    WaitTicks(10)
end

function OnPopulate(scenario)
    ScenarioUtils.InitializeArmies()
end

function OnStart(self)
    ForkThread(function()
        local brain = ArmyBrains[1]
        brain:GiveStorage('MASS', 1000000)
        brain:GiveStorage('ENERGY', 1000000)
        brain:GiveResource('MASS', 1000000)
        brain:GiveResource('ENERGY', 1000000)
        local start = ScenarioUtils.GetMarker('ARMY_1').position
        local cx, cz = FindSpot(start[1], start[3])
        if cx == nil then
            LOG('IASSIST no land for the test')
            return
        end
        local army = brain.Name
        -- The commander and anything else the army starts with stay out of the way.
        Clear(brain:GetListOfUnits(categories.ALLUNITS, false))
        LOG(string.format('IASSIST spot (%.1f, %.1f)', cx, cz))
        FactoryCases(army, cx, cz, { { 'guard_factory' }, { 'guard_factory_near', 6 } })
        FactoryCases(army, cx, cz + 30, { { 'guard_factory_idle' } }, true)
        BuildCase(army, cx, cz, 'guard_build', 'guard')
        BuildCase(army, cx, cz, 'repair_build', 'repair')
        BuildCase(army, cx, cz, 'guard_stacked', 'guard')
        BuildCase(army, cx, cz, 'guard_engineer', 'guard_engineer')
        LOG('IASSIST DONE')
    end)
end
