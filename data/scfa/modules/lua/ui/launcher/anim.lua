-- The launcher's motion: short eased tweens on a control's opacity and position, all driven from one frame update
-- (a hidden control on the root whose OnFrame runs while any tween does). What moves, and why:
--   * a page coming in fades in and slides a little from the side it comes from, so the player sees where they went;
--   * a dialog fades in and rises a little; its cover darkens with it;
--   * a list's rows fade in one after another when the list fills, so new content reads as new;
--   * a toast fades in.
-- Every tween is short (120 to 260 ms) and eases out (fast start, soft stop), and none blocks input: a click during a
-- tween acts on the end state. "Reduce motion" (Options, scfa_reduce_motion, or the startup switch /reducemotion)
-- puts everything at its end at once.

local LayoutHelpers = import('/lua/maui/layouthelpers.lua')
local Group = import('/lua/maui/group.lua').Group
local Prefs = import('/lua/user/prefs.lua')

local kMaxStepSeconds = 0.05

local driver = false
local tweens = {}
local count = 0
local followers = {}
local followerCount = 0
local followerKeys = {}
local followerFns = {}
local holds = setmetatable({}, { __mode = 'k' })
local motionBoosted = false

local function SyncMotionBoost()
    local active = driver ~= false and (count > 0 or followerCount > 0 or next(holds) ~= nil)
    if active == motionBoosted then
        return
    end
    motionBoosted = active
    local exec = rawget(_G, 'ConExecute')
    if exec then
        exec('ren_BackdropMotion ' .. (active and '1' or '0'))
    end
end

local function ResetState()
    tweens = {}
    count = 0
    followers = {}
    followerCount = 0
    holds = setmetatable({}, { __mode = 'k' })
    SyncMotionBoost()
end

local function DriverAlive()
    if not driver then
        return false
    end
    local isDestroyed = rawget(_G, 'IsDestroyed')
    if isDestroyed and isDestroyed(driver) then
        driver = false
        ResetState()
        return false
    end
    return true
end

local function StopDriverIfIdle()
    if count <= 0 and followerCount <= 0 then
        count = 0
        followerCount = 0
        if DriverAlive() then
            driver:SetNeedsFrameUpdate(false)
        end
    end
    SyncMotionBoost()
end

--- Easing curves on 0..1.
Ease = {
    out = function(t)
        local u = 1 - t
        return 1 - u * u * u
    end,
    inOut = function(t)
        if t < 0.5 then
            return 4 * t * t * t
        end
        local u = -2 * t + 2
        return 1 - u * u * u / 2
    end,
    linear = function(t) return t end,
}

--- Whether motion is off: the player's option, or the startup switch.
function ReduceMotion()
    if HasCommandLineArg('/reducemotion') then
        return true
    end
    local value = Prefs.GetOption('scfa_reduce_motion')
    return value == true or value == 1 or value == 'on'
end

local function Step(delta)
    -- The finished ones' done() run after the walk: a done() may start the next tween (a fade out after a fade in),
    -- and a table must not get new keys while it is walked.
    local finished = {}
    for key, tween in tweens do
        tween.elapsed = tween.elapsed + delta
        local progress = math.min(1, tween.elapsed / tween.duration)
        if progress > 0 then
            local ok = pcall(tween.apply, tween.ease(progress))
            if not ok then
                progress = 1
            end
        end
        if progress >= 1 then
            table.insert(finished, { key = key, tween = tween })
        end
    end
    for _, entry in finished do
        if tweens[entry.key] == entry.tween then
            tweens[entry.key] = nil
            count = count - 1
        end
    end
    for _, entry in finished do
        if entry.tween.done then
            pcall(entry.tween.done)
        end
    end
    if followerCount > 0 then
        local n = 0
        for key, stepFn in followers do
            n = n + 1
            followerKeys[n] = key
            followerFns[n] = stepFn
        end
        local stepDt = math.min(math.max(0, delta or 0), kMaxStepSeconds)
        for i = 1, n do
            local key, stepFn = followerKeys[i], followerFns[i]
            followerKeys[i] = nil
            followerFns[i] = nil
            if followers[key] == stepFn then
                local ok, keepGoing = pcall(stepFn, stepDt)
                if not ok then
                    local warn = rawget(_G, 'WARN')
                    if warn then
                        warn('Anim follower failed: ' .. tostring(keepGoing))
                    end
                end
                if (not ok or not keepGoing) and followers[key] == stepFn then
                    followers[key] = nil
                    followerCount = math.max(0, followerCount - 1)
                end
            end
        end
    end
    StopDriverIfIdle()
end

--- The screen the driver is on now, or nil.
function Attached()
    return DriverAlive() and driver.scfaRoot or nil
end

--- Makes the driver on `root` (once; the launcher's root).
function Attach(root)
    local isDestroyed = rawget(_G, 'IsDestroyed')
    local old = driver
    driver = false
    ResetState()
    if old and (not isDestroyed or not isDestroyed(old)) then
        old:Destroy()
    end
    local nextDriver = Group(root, 'launcher motion')
    nextDriver.scfaRoot = root
    driver = nextDriver
    nextDriver:DisableHitTest()
    LayoutHelpers.AtLeftTopIn(nextDriver, root)
    nextDriver.Width:Set(1)
    nextDriver.Height:Set(1)
    nextDriver.OnFrame = function(self, delta)
        Step(delta)
    end
    nextDriver.OnDestroy = function(self)
        if driver == self then
            driver = false
            ResetState()
        end
    end
end

--- Attaches a motion driver to `root` only when no live driver exists.
function Ensure(root)
    if DriverAlive() or not root then
        return false
    end
    Attach(root)
    return true
end

-- Until this time (GetSystemTimeSeconds) tweens land at once unless opts.always: a launcher built again for the
-- battle's load shows what was already on screen, so its pages and rows must not come in a second time.
local quietUntil = 0

--- Tweens land at once for the next `seconds` (Run's opts.always still move).
function Quiet(seconds)
    quietUntil = GetSystemTimeSeconds() + (seconds or 0.5)
end

--- Runs apply(eased progress 0..1) over `seconds` (after `delay`), then done(); a later tween with the same key
--- takes this one's place. With motion off, or no driver, apply(1) and done() run at once; so they do in a Quiet
--- time unless opts.always.
function Run(key, seconds, apply, done, opts)
    opts = opts or {}
    if tweens[key] then
        local old = tweens[key]
        tweens[key] = nil
        count = count - 1
        if old.done then
            pcall(old.done)
        end
    end
    if ReduceMotion() or not DriverAlive() or seconds <= 0 or (not opts.always and GetSystemTimeSeconds() < quietUntil) then
        StopDriverIfIdle() -- the tween just replaced may have been the last one running
        pcall(apply, 1)
        if done then
            pcall(done)
        end
        return
    end
    pcall(apply, 0)
    tweens[key] = { duration = seconds, elapsed = -(opts.delay or 0), apply = apply, done = done,
        ease = opts.ease or Ease.out }
    count = count + 1
    driver:SetNeedsFrameUpdate(true)
    SyncMotionBoost()
end

--- Holds or releases a backdrop FPS cap boost for non-tween continuous UI motion (such as scrollbar dragging).
--- `key` must be a non-nil table/userdata identity so weak cleanup can release abandoned holds.
function Boost(key, active)
    if not DriverAlive() or not key then
        return
    end
    if active then
        holds[key] = true
    else
        holds[key] = nil
    end
    SyncMotionBoost()
end

--- Runs `stepFn(dt)` every frame until it returns false or nil (or StopFollow is called).
function Follow(key, stepFn)
    if not DriverAlive() then
        return false
    end
    if not followers[key] then
        followerCount = followerCount + 1
    end
    followers[key] = stepFn
    driver:SetNeedsFrameUpdate(true)
    SyncMotionBoost()
    return true
end

--- True when one was running.
function StopFollow(key)
    if not followers[key] then
        return false
    end
    followers[key] = nil
    followerCount = math.max(0, followerCount - 1)
    StopDriverIfIdle()
    return true
end

--- Critically-damped spring smooth scroll position in `[0, max]` driving `onApply(current)`.
function SmoothScroll(key, onApply, opts)
    opts = opts or {}
    local omega = opts.speed or 12
    local epsilon = opts.epsilon or 0.004
    local current = 0
    local target = 0
    local velocity = 0
    local max = 0
    local applying = false
    local scroller = {}

    local function Clamp(pos)
        return math.max(0, math.min(max, pos or 0))
    end

    local function Apply(pos)
        if applying then
            return
        end
        applying = true
        local ok, err = pcall(onApply, pos)
        applying = false
        if not ok then
            error(err, 0)
        end
    end

    local function Settled()
        return math.abs(current - target) <= epsilon and math.abs(velocity) <= epsilon * omega
    end

    local function StepScroll(dt)
        if Settled() then
            current = target
            velocity = 0
            Apply(current)
            return false
        end
        if dt <= 0 then
            return true
        end
        local u = current - target
        local b = velocity + omega * u
        local decay = math.exp(-omega * dt)
        local nextU = (u + b * dt) * decay
        velocity = (velocity - omega * b * dt) * decay
        local nextPos = target + nextU
        if nextPos <= 0 then
            nextPos = 0
            velocity = 0
        elseif nextPos >= max then
            nextPos = max
            velocity = 0
        end
        current = nextPos
        if Settled() then
            current = target
            velocity = 0
            Apply(current)
            return false
        end
        Apply(current)
        return true
    end

    function scroller:Current()
        return current
    end

    function scroller:Target()
        return target
    end

    function scroller:Max()
        return max
    end

    function scroller:SetMax(maxPos, silent)
        max = math.max(0, maxPos or 0)
        local clampedTarget = Clamp(target)
        local clampedCurrent = Clamp(current)
        local currentMoved = clampedCurrent ~= current
        if clampedTarget ~= target or currentMoved then
            velocity = 0
        end
        target = clampedTarget
        current = clampedCurrent
        if currentMoved then
            if math.abs(current - target) <= epsilon then
                StopFollow(key)
            end
            -- Guard against SetMax -> Apply -> Paint -> SetMax recursion even if max shrinks mid-Apply.
            if not silent and not applying then
                Apply(current)
            end
        end
    end

    function scroller:Sync(pos)
        StopFollow(key)
        local clamped = Clamp(pos)
        current = clamped
        target = clamped
        velocity = 0
    end

    function scroller:Jump(pos)
        StopFollow(key)
        local clamped = Clamp(pos)
        current = clamped
        target = clamped
        velocity = 0
        Apply(current)
    end

    function scroller:ScrollTo(pos)
        target = Clamp(pos)
        if ReduceMotion() or not DriverAlive() then
            StopFollow(key)
            current = target
            velocity = 0
            Apply(current)
            return
        end
        if Settled() then
            StopFollow(key)
            velocity = 0
            if current ~= target then
                current = target
                Apply(current)
            end
            return
        end
        Follow(key, StepScroll)
    end

    function scroller:ScrollBy(delta)
        self:ScrollTo(target + (delta or 0))
    end

    function scroller:Stop()
        StopFollow(key)
        velocity = 0
    end

    return scroller
end

--- Exponential inertial fling glide driven by `Follow(key, ...)`, frame-rate independent across 60/120+ Hz.
--- `opts.getState()` returns `cur, minPos, maxPos, pxPerUnit`; `opts.apply(pos)` jumps immediately to `pos`.
function Fling(key, velPx, opts)
    StopFollow(key)
    velPx = velPx or 0
    local decel = opts.decel or 2.2
    local minSpeed = opts.minSpeedPx or 25
    local stopSpeed = opts.stopSpeedPx or 6
    local externalTol = opts.externalTol or 0.001
    if ReduceMotion() or math.abs(velPx) < minSpeed then
        return false
    end
    if opts.animRoot then
        Ensure(opts.animRoot)
    else
        local getFrame = rawget(_G, 'GetFrame')
        if getFrame then
            Ensure(getFrame(0))
        end
    end
    local cur, minPos, maxPos, pxPerUnit = opts.getState()
    if not pxPerUnit or pxPerUnit <= 0 or maxPos <= minPos then
        return false
    end
    local vel = -velPx / pxPerUnit
    local lastApplied = cur
    Follow(key, function(dt)
        local pos, lo, hi, scale = opts.getState()
        if not scale or scale <= 0 or hi <= lo then
            return false
        end
        if math.abs(pos - lastApplied) > externalTol then
            return false
        end
        local decay = math.exp(-decel * dt)
        local nextPos = pos + vel * (1 - decay) / decel
        vel = vel * decay
        local hitEdge = false
        if nextPos <= lo then
            nextPos = lo
            hitEdge = true
        elseif nextPos >= hi then
            nextPos = hi
            hitEdge = true
        end
        opts.apply(nextPos)
        local appliedPos = opts.getState()
        lastApplied = appliedPos or nextPos
        if hitEdge or math.abs(vel) * scale <= stopSpeed then
            return false
        end
        return true
    end)
    return true
end

--- How many tweens run (tests).
function Running()
    return count + followerCount
end

--- Fades `control` (and its children) in from transparent.
function FadeIn(control, seconds, delay)
    Run(control, seconds or 0.18, function(t)
        control:SetAlpha(t, true)
    end, function()
        control:SetAlpha(1, true)
    end, { delay = delay })
end

--- A page coming in: from `from` units to its side (positive: from the right), fading in, over its parent's place.
--- The page's left and right edges return to `parent`'s at the end.
function PageIn(page, parent, from)
    local offset = 0
    local Scale = LayoutHelpers.ScaleNumber
    -- In our engine the page rests in its place at once and the engine slides and fades it as drawn
    -- (Control:Transition), so no Lua runs each frame and the page is not laid out again on every step.
    if page.Transition then
        page.Left:Set(parent.Left)
        page.Right:Set(parent.Right)
        if not ReduceMotion() and GetSystemTimeSeconds() >= quietUntil then
            page:Transition({ alpha = { 0, 1 }, x = { Scale(from or 24), 0 }, seconds = 0.22 })
        end
        return
    end
    page.Left:Set(function() return parent.Left() + offset end)
    page.Right:Set(function() return parent.Right() + offset end)
    Run(page, 0.22, function(t)
        offset = math.floor(Scale(from or 24) * (1 - t))
        page.Left:Set(function() return parent.Left() + offset end)
        page.Right:Set(function() return parent.Right() + offset end)
        page:SetAlpha(t, true)
    end, function()
        page.Left:Set(parent.Left)
        page.Right:Set(parent.Right)
        page:SetAlpha(1, true)
    end)
end

--- A dialog opening: its cover darkens in and its panel rises a little into place while it fades in.
--- `place(panel, rise)`, when given, puts the panel where it rests, `rise` pixels lower while it comes in; else it
--- rests in the middle of `root`.
function DialogIn(cover, panel, root, place)
    local Scale = LayoutHelpers.ScaleNumber
    -- In our engine the dialog rests where it ends at once and the engine fades and lifts it as drawn
    -- (Control:Transition), so no Lua runs each frame and its layout never moves.
    if cover.Transition and panel.Transition then
        if place then
            place(panel, 0)
        else
            LayoutHelpers.AtCenterIn(panel, root)
        end
        if not ReduceMotion() and GetSystemTimeSeconds() >= quietUntil then
            cover:Transition({ alpha = { 0, 1 }, seconds = 0.2 })
            panel:Transition({ y = { Scale(16), 0 }, seconds = 0.2 })
        end
        return
    end
    Run(cover, 0.2, function(t)
        cover:SetAlpha(t, true)
        local rise = math.floor(Scale(16) * (1 - t))
        if place then
            place(panel, rise)
        else
            panel.Top:Set(function() return root.Top() + math.floor((root.Height() - panel.Height()) / 2) + rise end)
        end
    end, function()
        cover:SetAlpha(1, true)
        if place then
            place(panel, 0)
        else
            LayoutHelpers.AtCenterIn(panel, root)
        end
    end)
end

--- A dialog leaving: `root` stops taking input at once and fades out as drawn, then `done()` runs (it destroys
--- `root`). Without the engine's transitions, or with motion off, `done()` runs at once.
function DialogOut(root, done)
    root.scfaLeaving = true -- closed already for whoever counts open dialogs (Widgets.OpenModals) or sends Esc
    -- a field in it gives the keyboard back now, not after the fade
    local typing = root.GetCurrentFocusControl and root:GetCurrentFocusControl()
    local at = typing
    while at and at ~= root do
        at = at:GetParent()
    end
    if at and typing.AbandonFocus then
        typing.OnLoseKeyboardFocus = nil
        typing:AbandonFocus()
    end
    -- one hidden already (with the panel it stands in) has nothing to fade, and the engine would never say it is done
    if root.SetHideTransition and not ReduceMotion() and not root:IsHidden() then
        pcall(import('/scfa/modules/lua/ui/remaster/opening.lua').Close, root)
        root:SetHideTransition({ alpha = 0, seconds = 0.14, ease = 'in', notify = true })
        root.OnTransitionDone = function(self, leaving)
            if leaving then
                done()
            end
        end
        root:Hide()
        -- shown again by the panel it stands in, it would stay: it goes on leaving
        root.OnHide = function(self, hidden) return not hidden end
        return
    end
    done()
end

--- `root` leaves as a dialog does and is destroyed once it is gone.
function Leave(root)
    DialogOut(root, function()
        if not IsDestroyed(root) then
            root:Destroy()
        end
    end)
end

--- Whether something new on screen moves into its place now: motion is on, and nothing is built again quietly.
function Moves()
    return not ReduceMotion() and GetSystemTimeSeconds() >= quietUntil
end

--- A panel without a cover opening (a vote, an offer): it fades in and drops `drop` units (8) into its place.
function PanelIn(panel, drop)
    if panel.Transition and not ReduceMotion() and GetSystemTimeSeconds() >= quietUntil then
        panel:Transition({ alpha = { 0, 1 }, y = { -LayoutHelpers.ScaleNumber(drop or 8), 0 }, seconds = 0.2 })
    end
end

--- Rows filling a list: each fades in a little after the one above it (at most `limit` rows staggered).
function RowsIn(rows, limit)
    for i, row in rows do
        if i > (limit or 12) then
            break
        end
        local control = row
        Run(control, 0.16, function(t)
            control:SetAlpha(t, true)
        end, function()
            control:SetAlpha(1, true)
        end, { delay = (i - 1) * 0.02 })
    end
end
