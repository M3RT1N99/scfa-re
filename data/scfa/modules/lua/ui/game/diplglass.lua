-- Remastered UI look (Options > Interface): diplomacy as the design draws it (social.js diplomacy()), one glass panel
-- under the top menu. Allies and enemies, a row each: sign and name, or that they were defeated; an ally's row sends
-- mass and energy (the panel beside it), gives the selected units or breaks the alliance; an enemy's row offers one.
-- Under them what the lobby leaves to the players (sharing, allied victory, a draw) and the recall. An alliance
-- offered to you waits under the top menu until it is answered. FAF's rules and sim calls are kept as
-- /lua/ui/game/diplomacy.lua has them: which rows get which buttons, the lobby's team lock and unit sharing, the recall.

local Bitmap = import('/lua/maui/bitmap.lua').Bitmap
local Group = import('/lua/maui/group.lua').Group
local Dragger = import('/lua/maui/dragger.lua').Dragger
local LayoutHelpers = import('/lua/maui/layouthelpers.lua')
local UIUtil = import('/lua/ui/uiutil.lua')
local Tooltip = import('/lua/ui/game/tooltip.lua')
local Frame = import('/scfa/modules/lua/ui/remaster/frame.lua')
local Vector = import('/scfa/modules/lua/ui/remaster/vector.lua')
local Anim = import('/scfa/modules/lua/ui/launcher/anim.lua')
local Glass = import('/scfa/modules/lua/ui/remaster/glass.lua')

local P = Vector.Parts
local N = P.N
local Argb = Glass.Argb

local kWidth, kTop, kRow = 436, 126, 40
local kMass, kEnergy = '9be52e', 'ffa51f'

local current = false -- the panel on screen
local toast = false   -- the offer waiting for an answer
local sent = {}       -- enemies offered an alliance, by army index

local function Skin()
    return Frame.Faction(UIUtil.GetCurrentSkinName and UIUtil.GetCurrentSkinName() or 'uef')
end

local function Arc(r, a0, a1)
    local function At(a)
        return N(24 + r * math.cos(a * math.pi / 180)) .. ' ' .. N(24 + r * math.sin(a * math.pi / 180))
    end
    return 'M' .. At(a0) .. 'A' .. N(r) .. ' ' .. N(r) .. ' 0 ' .. (a1 - a0 > 180 and 1 or 0) .. ' 1 ' .. At(a1)
end

-- The icons (social.js socIc, kit.js I.mass and I.energy) at x, y in colour `c`.
local Icons = {
    mass = function(x, y, c, size)
        return '<g transform="translate(' .. N(x) .. ' ' .. N(y) .. ') scale(' .. N((size or 18) / 48) .. ')" fill="#' .. c ..
            '"><path d="M5.5 26A18.5 18.5 0 0 1 42.5 26H34A10 10 0 0 0 14 26Z"/><circle cx="24" cy="24.5" r="5.4"/>' ..
            '<path d="M12 33.5H19.6L24 37.6L28.4 33.5H36L24 45Z"/></g>'
    end,
    energy = function(x, y, c, size)
        return '<g transform="translate(' .. N(x) .. ' ' .. N(y) .. ') scale(' .. N((size or 18) / 48) .. ')"><g fill="none" ' ..
            'stroke="#' .. c .. '" stroke-width="4.4"><path d="' .. Arc(18.5, -38, 128) .. '"/><path d="' ..
            Arc(18.5, 142, 308) .. '"/></g><path d="M29 9L14 25.5H22.5L18 39L34 21.5H25Z" fill="#' .. c .. '"/></g>'
    end,
    units = function(x, y, c)
        return '<g transform="translate(' .. N(x) .. ' ' .. N(y) .. ')" fill="#' .. c .. '"><rect x="0" y="6" width="7" ' ..
            'height="7" rx="1"/><rect x="9" y="6" width="7" height="7" rx="1"/><rect x="4.5" y="-1" width="7" height="6" ' ..
            'rx="1"/></g>'
    end,
    link = function(x, y, c)
        return '<g transform="translate(' .. N(x) .. ' ' .. N(y) .. ')" fill="none" stroke="#' .. c .. '" stroke-width="2">' ..
            '<circle cx="6" cy="8" r="4.5"/><circle cx="12" cy="8" r="4.5"/></g>'
    end,
    cut = function(x, y, c)
        return '<g transform="translate(' .. N(x) .. ' ' .. N(y) .. ')" fill="none" stroke="#' .. c .. '" stroke-width="2">' ..
            '<circle cx="5" cy="8" r="4"/><circle cx="13" cy="8" r="4"/><path d="M8 1l2 14"/></g>'
    end,
}

local function Layer(depth)
    local frame = GetFrame(0)
    local panel = Group(frame)
    panel.Depth:Set(function() return frame.Depth() + depth end)
    panel:DisableHitTest()
    return panel
end

-- A panel `w` x `h` design pixels at x, y of the screen (1920 x 1080 design pixels), centred on the screen's middle.
local function Place(panel, x, y, w, h)
    local frame = GetFrame(0)
    local px = Glass.Px()
    panel.Left:Set(function() return frame.Left() + math.floor(frame.Width() / 2 + (x - 960) * px) end)
    panel.Top:Set(function() return frame.Top() + math.floor(y * px) end)
    panel.Width:Set(math.floor(w * px))
    panel.Height:Set(math.floor(h * px))
end

-- The sign of `army` (its faction's shape in its colour), grey once it is out.
local function Sign(canvas, list, army, x, y, size, d)
    canvas.Sign(list, army.faction, army.outOfGame and 'ff5a6468' or army.color, x, y, size, d)
end

-- A design button (metal.js hbtn) with `label`; `o.rim` another light, `o.off` greyed and without clicks.
local function HButton(canvas, list, x, y, w, h, label, size, onClick, o)
    o = o or {}
    if not o.off then
        return canvas.Button(list, x, y, w, h, label, size, onClick, { rim = o.rim, c = o.c or 8, inset = o.inset or 6,
            color = o.color })
    end
    canvas.Picture(list, x - 14, y - 14, w + 28, h + 28, 6, 'dbuttonoff', function()
        return '<g opacity=".45">' .. P.HButton(canvas.T, x, y, w, h, '5a6468', false,
            { c = o.c or 8, inset = o.inset or 6, flat = true }) .. '</g>'
    end)
    return canvas.Text(list, x + w / 2, y + h / 2 + size * 0.35, label, size, 'ff7d8a8e', 'title', 'middle')
end

-- A small square button with an icon (social.js sqBtn): a lit ring under the mouse, red when it breaks something.
local function SquareButton(canvas, list, x, y, icon, tooltip, onClick, o)
    o = o or {}
    local T = canvas.T
    local rim = o.red and 'ff5a4a' or T.dim
    local looks = {}
    for k, lit in { false, true } do
        local over = lit
        looks[k] = canvas.Picture(list, x - 1, y - 1, 34, 30, 6, 'dsq', function()
            local d = P.Box(x, y, 32, 28, 5)
            local s = '<path d="' .. d .. '" fill="#' .. (o.on and T.glow or '04080a') .. '" fill-opacity="' ..
                (o.on and '.22' or '.6') .. '" stroke="#' .. (o.on and T.core or rim) .. '" stroke-opacity="' ..
                (o.red and '.8' or '.7') .. '"/>'
            if over then
                s = s .. '<path d="' .. d .. '" fill="#' .. (o.red and 'ff5a4a' or T.glow) .. '" opacity=".25"/>'
            end
            return s .. Icons[icon](x + 8, y + 6, o.red and 'ff8a7c' or ((o.on or over) and T.core or T.arrow))
        end)
    end
    local Light = Glass.Lights(looks[1], looks[2], canvas.panel)
    local area = canvas.Area(list, x, y, 32, 28, 20, function(event)
        if event.Type == 'MouseEnter' then
            Light(true)
        elseif event.Type == 'MouseExit' then
            Light(false)
        elseif event.Type == 'ButtonPress' and event.Modifiers.Left then
            Glass.Press(looks[1], looks[2])
            onClick()
            return true
        end
    end)
    if tooltip then
        Tooltip.AddControlTooltip(area, tooltip)
    end
end

-- A check box with its words (dialogs.js chk); `onToggle(on)` on a click.
local function Check(canvas, list, x, y, label, on, tooltip, onToggle)
    local T = canvas.T
    canvas.Picture(list, x - 1, y - 11, 20, 20, 6, 'dchk', function()
        local s = '<path d="' .. P.Box(x, y - 10, 18, 18, 3) .. '" fill="#' .. (on and T.glow or '04080a') ..
            '" fill-opacity="' .. (on and '.9' or '.6') .. '" stroke="#' .. (on and T.core or T.dim) .. '"/>'
        if on then
            s = s .. '<path d="M' .. N(x + 4) .. ' ' .. N(y - 1) .. 'l4 4l7 -9" fill="none" stroke="#04090b" ' ..
                'stroke-width="2.4"/>'
        end
        return s
    end)
    local text = canvas.Text(list, x + 28, y + 4, label, 15, Argb(T.text), false)
    local area = canvas.Area(list, x - 4, y - 15, text.Width() / Glass.Px() + 40, 26, 20, function(event)
        if event.Type == 'MouseEnter' then
            text:SetColor('ffffffff')
        elseif event.Type == 'MouseExit' then
            text:SetColor(Argb(T.text))
        elseif event.Type == 'ButtonPress' and event.Modifiers.Left then
            onToggle(not on)
            return true
        end
    end)
    if tooltip then
        Tooltip.AddControlTooltip(area, tooltip)
    end
end

-- A section's head (dialogs.js secHead): the words in the light, a hairline to the right edge.
local function Head(canvas, list, x0, x1, y, label)
    local T = canvas.T
    local text = canvas.Text(list, x0, y, label, 14, Argb(T.glow), true)
    local start = x0 + text.Width() / Glass.Px() + 14
    canvas.Picture(list, start - 1, y - 6, x1 - start + 2, 3, 5, 'dhead', function()
        return P.Hair(T, start, y - 4.5, x1, y - 4.5, 0.55)
    end)
end

local function Backdrop(canvas, list, w, h, a, dark, tube)
    local T = canvas.T
    canvas.Glass(w, h, 10)
    canvas.Picture(list, -12, -12, w + 24, h + 24, 1, 'dframe', function()
        local d = P.Box(0, 0, w, h, 10)
        return P.Glass(d, a) .. P.Coat(d, dark) ..
            (tube == 0.8 and P.Wash(T, d, 18, 0.18) or '') .. P.Tube(T, d, 1.2 + (tube == 0.8 and 0.1 or 0), tube)
    end)
end

local function Lobby()
    local options = SessionGetScenarioInfo().Options or {}
    return options, options.TeamLock == 'locked'
end

local function Diplomacy()
    return import('/lua/ui/game/diplomacy.lua')
end

local Build, OpenShare, CloseShare

--- The panel on screen (tests), or false.
function Current()
    return current
end

--- Closes the panel; `quiet` keeps the tab as it is.
function Close(quiet)
    if not current then
        return
    end
    local panel = current
    current = false
    CloseShare(panel)
    panel.closed = true
    Anim.Leave(panel)
    if panel.onClose and not quiet then
        panel.onClose()
    end
    if toast then
        toast.Place()
    end
end

local function TrackTouch(control)
    if (rawget(_G, 'Touch_Screen') and Touch_Screen()) or (rawget(_G, 'Griff_Wanted') and Griff_Wanted()) then
        import('/scfa/modules/lua/ui/griff/opened.lua').Add(control)
    end
end

--- Opens the panel; `onClose` when it closes by itself.
function Open(onClose)
    if current then
        Close()
        return false
    end
    local focus = GetFocusArmy()
    if focus == -1 then
        focus = import('/lua/ui/game/gamemain.lua').OriginalFocusArmy
        if focus == -1 then
            return false
        end
    end
    local panel = Layer(4000)
    panel.onClose = onClose
    panel.skin = Skin()
    panel.canvas = Glass.Canvas(panel, panel.skin)
    panel.parts = {}
    current = panel
    Build(panel)
    TrackTouch(panel)
    Anim.PanelIn(panel)
    return panel
end

--- Builds the rows again (alliances, defeats, the recall's state changed).
function Refresh()
    if current then
        Build(current)
    end
    if toast then
        toast.Place()
    end
end

Build = function(panel)
    local canvas = panel.canvas
    local T = canvas.T
    canvas.Clear(panel.parts)
    local list = panel.parts
    local focus = GetFocusArmy()
    if focus == -1 then
        focus = import('/lua/ui/game/gamemain.lua').OriginalFocusArmy
    end
    local options, locked = Lobby()
    local free = not locked
    local allies, enemies = {}, {}
    local allHuman = true
    for index, army in GetArmiesTable().armiesTable do
        if not army.civilian and index ~= focus then
            army.armyIndex = index
            if IsAlly(focus, index) then
                table.insert(allies, army)
            else
                table.insert(enemies, army)
            end
            if not (army.human or army.outOfGame) then
                allHuman = false
            end
        end
    end
    local reason = Diplomacy().GetCannotRequestRecallReason()
    local campaign = import('/lua/ui/campaign/campaignmanager.lua').campaignMode
    local checks = {}
    if table.getn(allies) > 0 and free then
        table.insert(checks, 'share')
        table.insert(checks, 'victory')
    end
    if table.getn(enemies) > 0 and allHuman then
        table.insert(checks, 'draw')
    end
    local recall = not campaign and reason ~= 'observer'

    local W, L = kWidth, 16
    local headerH = 66
    local rowsH = 0
    if table.getn(allies) > 0 then rowsH = rowsH + 30 + table.getn(allies) * kRow + 4 end
    if table.getn(enemies) > 0 then rowsH = rowsH + 30 + table.getn(enemies) * kRow + 4 end
    local footerH = 8 + table.getn(checks) * 28
    if table.getn(checks) > 0 then footerH = footerH + 10 end
    if recall then footerH = footerH + 20 + 42 end
    footerH = footerH + 24
    local maxH = math.max(320, GetFrame(0).Height() / Glass.Px() - kTop - 24)
    local availRowsH = math.min(rowsH, math.max(120, maxH - headerH - footerH))
    local scrollRows = rowsH > availRowsH
    local Rr = scrollRows and (W - 24) or (W - 16)
    local H = headerH + availRowsH + footerH
    panel.size = { W, H }
    Place(panel, 960 - W / 2, kTop, W, H)
    if not panel.opened then
        panel.opened = true
        canvas.Open(W, H)
    end

    Backdrop(canvas, list, W, H, 0.92, 0.42, 0.8)
    local title = canvas.Text(list, W / 2, 34, LOC('<LOC scfa_dipl_0000>Diplomacy'), 21, 'fff4fbfc', 'title', 'middle')
    local tw = string.len(LOC('<LOC scfa_dipl_0000>Diplomacy')) * 21 * 0.3 + 30
    canvas.Picture(list, 18, 20, W - 36, 16, 5, 'dtitle', function()
        return P.HoloTitle(T, W / 2, 34 - 21 * 0.34, W - 60, tw)
    end)
    -- the panel takes the mouse where it is, so the world under it does not
    canvas.Area(list, 0, 0, W, H, 2, function(event)
        return event.Type == 'ButtonPress' or event.Type == 'WheelRotation'
    end)

    local rowCanvas = canvas
    local rowScroll = nil
    if scrollRows then
        rowScroll = canvas.ScrollArea(list, 0, headerH, W, availRowsH, 4, {
            wheelStep = kRow * 2.0,
            consumeWheel = true,
            bar = { bx = W - 10, b0 = headerH + 6, bh = availRowsH - 12, minThumb = 32 },
            onScroll = function(pos)
                panel.scrollPos = pos
            end,
        })
        rowCanvas = rowScroll.canvas
    else
        panel.scrollPos = 0
    end

    local yy = headerH
    local function Row(army, ally)
        local cy = yy + kRow / 2
        local hoverW = scrollRows and (W - 28) or (W - 16)
        local hover = rowCanvas.Solid(list, 8, yy, hoverW, kRow, 3, Argb(T.glow, 0.1))
        hover:Hide()
        rowCanvas.Area(list, 8, yy, hoverW, kRow, 4, function(event)
            if event.Type == 'MouseEnter' and not panel:IsHidden() then
                hover:Show()
            elseif event.Type == 'MouseExit' then
                hover:Hide()
            end
            return event.Type == 'ButtonPress'
        end)
        Sign(rowCanvas, list, army, L, cy - 9, 18, 8)
        rowCanvas.Text(list, L + 28, cy + 5, army.nickname or '', 15, army.outOfGame and 'ff7d8a8e' or 'fff1f6f7', true)
        local index = army.armyIndex
        if army.outOfGame then
            rowCanvas.Text(list, Rr, cy + 5, LOC('<LOC scfa_dipl_0001>Defeated'), 13, 'ff8a9599', false, 'end')
        elseif ally then
            if army.human then
                local share = options.ManualUnitShare
                SquareButton(rowCanvas, list, Rr - 108, cy - 14, 'mass', 'dip_give_resources', function()
                    OpenShare(panel, army)
                end, { on = panel.share and panel.share.army == index })
                if share ~= 'none' then
                    SquareButton(rowCanvas, list, Rr - 72, cy - 14, 'units', 'dip_give_units', function()
                        UIUtil.QuickDialog(GetFrame(0),
                            LOC('<LOC unitxfer_0000>Give Selected Units to %s?'):format(army.nickname),
                            '<LOC _Yes>', function()
                                if IsKeyDown('Shift') then
                                    IssueCommand('UNITCOMMAND_Script', { TaskName = 'GiveTask', To = index }, false)
                                else
                                    SimCallback({ Func = 'GiveUnitsToPlayer', Args = { From = GetFocusArmy(), To = index } },
                                        true)
                                end
                            end,
                            '<LOC _No>', nil, nil, nil, nil, { worldCover = false, enterButton = 1, escapeButton = 2 })
                    end)
                end
            end
            -- as FAF: an alliance breaks only while teams aren't locked, with an ally still in the game
            if free and not army.outOfGame then
                SquareButton(rowCanvas, list, Rr - 36, cy - 14, 'cut', 'dip_break_alliance', function()
                    SimCallback({ Func = 'DiplomacyHandler', Args = { Action = 'break', From = GetFocusArmy(), To = index } })
                    ForkThread(function()
                        WaitSeconds(1)
                        Refresh()
                    end)
                end, { red = true })
            end
        elseif army.human and free and not army.outOfGame then
            -- as FAF: offered only to a player still in the game, and never while teams are locked
            if sent[index] then
                rowCanvas.Text(list, Rr, cy + 5, LOC('<LOC scfa_dipl_0002>Offer sent'), 13, Argb(T.glow), true, 'end')
            else
                SquareButton(rowCanvas, list, Rr - 36, cy - 14, 'link', 'dip_offer_alliance', function()
                    sent[index] = true
                    SimCallback({ Func = 'DiplomacyHandler', Args = { Action = 'offer', From = GetFocusArmy(), To = index } })
                    Refresh()
                end)
            end
        end
        yy = yy + kRow
    end
    if table.getn(allies) > 0 then
        Head(rowCanvas, list, L, Rr, yy + 22, LOC('<LOC diplomacy_0002>Allies'))
        yy = yy + 30
        for _, army in allies do Row(army, true) end
        yy = yy + 4
    end
    if table.getn(enemies) > 0 then
        Head(rowCanvas, list, L, Rr, yy + 22, LOC('<LOC diplomacy_0003>Enemies'))
        yy = yy + 30
        for _, army in enemies do Row(army, false) end
        yy = yy + 4
    end
    if rowScroll then
        local saved = panel.scrollPos or 0
        rowScroll:SetContentHeight(rowsH, false)
        rowScroll:Jump(saved)
    end
    yy = headerH + availRowsH
    if table.getn(checks) > 0 then
        local y0 = yy
        canvas.Picture(list, 9, y0 + 9, W - 18, 3, 5, 'dhair', function()
            return P.Hair(T, 10, y0 + 10, W - 10, y0 + 10, 0.35)
        end)
        yy = yy + 36
        local state = Diplomacy().ScfaState()
        for _, kind in checks do
            if kind == 'share' then
                Check(canvas, list, L, yy, LOC('<LOC scfa_dipl_0003>Share extra mass and energy with your allies'),
                    state.share, 'dip_share_resources', function(on)
                        Diplomacy().ScfaSetShare(on)
                        Refresh()
                    end)
            elseif kind == 'victory' then
                Check(canvas, list, L, yy, LOC('<LOC scfa_dipl_0004>Allied victory: win together with your allies'),
                    state.victory, 'dip_allied_victory', function(on)
                        Diplomacy().ScfaSetVictory(on)
                        Refresh()
                    end)
            else
                Check(canvas, list, L, yy, LOC('<LOC scfa_dipl_0005>Offer a draw (every player has to)'), state.draw,
                    'dip_offer_draw', function(on)
                        Diplomacy().ScfaSetDraw(on)
                        Refresh()
                    end)
            end
            yy = yy + 28
        end
        yy = yy - 28 + 20
    else
        yy = yy + 8
    end
    if recall then
        local label = LOC('<LOC scfa_dipl_0006>Recall from battle')
        HButton(canvas, list, W / 2 - 110, yy, 220, 42, label, 17, function()
            Diplomacy().ScfaRecall()
        end, { off = reason and true or false, color = 'ffeef8fa' })
        if reason then
            -- why it cannot be asked now
            local area = canvas.Area(list, W / 2 - 110, yy, 220, 42, 20, function() return false end)
            Tooltip.AddControlTooltip(area, 'dip_recall_request_dis_' .. reason)
        end
    end
    if panel.share then
        OpenShare(panel, nil)
    end
end

-- The panel beside it that sends mass and energy to an ally, in tenths of what is stored now.
CloseShare = function(panel)
    if panel and panel.sharePanel then
        panel.sharePanel:Destroy()
        panel.sharePanel = false
    end
    if panel then
        panel.share = false
    end
end

OpenShare = function(panel, army)
    if army then
        if panel.share and panel.share.army == army.armyIndex then
            CloseShare(panel)
            Build(panel)
            return
        end
        panel.share = { army = army.armyIndex, mass = 0, energy = 0 }
        CloseShare(panel)
        panel.share = { army = army.armyIndex, mass = 0, energy = 0 }
        Build(panel)
        return
    end
    local share = panel.share
    army = GetArmiesTable().armiesTable[share.army]
    if not army then
        return
    end
    local sw, sh = 380, 222
    local sp = panel.sharePanel
    if not sp then
        sp = Layer(4001)
        panel.sharePanel = sp
        sp.canvas = Glass.Canvas(sp, panel.skin)
        sp.parts = {}
        TrackTouch(sp)
    end
    Place(sp, 960 + kWidth / 2 + 18, kTop + 100, sw, sh)
    local canvas = sp.canvas
    local T = canvas.T
    local list = sp.parts
    canvas.Clear(list)
    local SL, SR = 18, sw - 18
    Backdrop(canvas, list, sw, sh, 0.94, 0.5, 0.8)
    canvas.Area(list, 0, 0, sw, sh, 2, function(event) return event.Type == 'ButtonPress' end)
    canvas.Text(list, SL, 30, LOC('<LOC scfa_dipl_0007>Send to'), 15, Argb(T.soft), false)
    army.armyIndex = share.army
    Sign(canvas, list, army, SL + 62, 16, 17, 8)
    canvas.Text(list, SL + 86, 30, army.nickname or '', 16, army.color or 'ffffffff', true)
    local stored = (GetEconomyTotals() or {}).stored or {}
    local function Fmt(v)
        if v >= 1e6 then return string.format(v >= 1e7 and '%.0fM' or '%.1fM', v / 1e6) end
        if v >= 1e4 then return string.format('%dk', math.floor(v / 1e3 + 0.5)) end
        if v >= 1e3 then return string.format('%.1fk', v / 1e3) end
        return tostring(math.floor(v + 0.5))
    end
    local function Slider(key, label, icon, color, have, y2)
        local tx = SL + 96
        local tw = SR - tx - 92
        local value = share[key]
        canvas.Picture(list, SL - 1, y2 - 12, 24, 24, 6, 'dsicon', function()
            return Icons[icon](SL, y2 - 11, color, 22)
        end)
        canvas.Text(list, SL + 30, y2 + 5, label, 14.5, 'ffe6f0f2', false)
        canvas.Picture(list, tx - 10, y2 - 15, tw + 20, 30, 6, 'dslider', function()
            local kx = tx + tw * value / 100
            local s = '<path d="M' .. N(tx) .. ' ' .. N(y2) .. 'H' .. N(tx + tw) .. '" stroke="#' .. T.dim ..
                '" stroke-width="1.6" opacity=".7"/>'
            for j = 0, 10 do
                s = s .. '<path d="M' .. N(tx + tw * j / 10) .. ' ' .. N(y2 + 5) .. 'v' .. (math.mod(j, 5) == 0 and 6 or 3) ..
                    '" stroke="#' .. T.dim .. '" opacity=".8"/>'
            end
            if value > 0 then
                s = s .. P.Tube(T, 'M' .. N(tx) .. ' ' .. N(y2) .. 'H' .. N(kx), 2.2, 1)
            end
            return s .. '<path d="M' .. N(kx - 5) .. ' ' .. N(y2 - 10) .. 'h10l3 4v12l-3 4h-10l-3 -4v-12z" fill="#0b1113" ' ..
                'stroke="#' .. T.core .. '" stroke-width="1.5"/>'
        end)
        canvas.Text(list, SR, y2 + 5, value .. '%', 15, 'ffffffff', true, 'end')
        canvas.Text(list, SR, y2 + 23, Fmt((have or 0) * value / 100), 12.5, 'ff' .. color, false, 'end')
        local function At(x)
            local v = (x - sp.Left()) / Glass.Px() - tx
            return math.max(0, math.min(100, math.floor(v / tw * 10 + 0.5) * 10))
        end
        canvas.Area(list, tx - 8, y2 - 14, tw + 16, 28, 20, function(event)
            if event.Type == 'ButtonPress' and event.Modifiers.Left then
                share[key] = At(event.MouseX)
                local dragger = Dragger()
                dragger.OnMove = function(_, x)
                    local v = At(x)
                    if v ~= share[key] then
                        share[key] = v
                        OpenShare(panel, nil)
                    end
                end
                dragger.OnRelease = function() dragger:Destroy() end
                dragger.OnCancel = function() dragger:Destroy() end
                PostDragger(sp:GetRootFrame(), event.KeyCode, dragger)
                OpenShare(panel, nil)
                return true
            end
        end)
    end
    Slider('mass', LOC('<LOC scfa_dipl_0008>Mass'), 'mass', kMass, stored.MASS, 70)
    Slider('energy', LOC('<LOC scfa_dipl_0009>Energy'), 'energy', kEnergy, stored.ENERGY, 118)
    HButton(canvas, list, SR - 200, sh - 62, 96, 42, LOC('<LOC scfa_dipl_0010>Send'), 17, function()
        SimCallback({ Func = 'GiveResourcesToPlayer', Args = { From = GetFocusArmy(), To = share.army,
            Mass = share.mass * 0.01, Energy = share.energy * 0.01 } })
        CloseShare(panel)
        Build(panel)
    end, { color = 'ffeef8fa' })
    HButton(canvas, list, SR - 96, sh - 62, 96, 42, LOC('<LOC _Cancel>Cancel'), 17, function()
        CloseShare(panel)
        Build(panel)
    end, { color = 'ffeef8fa' })
end

--- An alliance offered by `action.From`: a bar under the top menu (or under the panel) until it is answered with
--- `answer(word)` ('accept' or 'reject').
function Offer(action, answer)
    if toast then
        toast.Destroy()
    end
    local army = GetArmiesTable().armiesTable[action.From]
    if not army then
        return false
    end
    army.armyIndex = action.From
    local bar = Layer(4002)
    local canvas = Glass.Canvas(bar, Skin())
    local T = canvas.T
    local list = {}
    local oh = 58
    local words = LOC('<LOC scfa_dipl_0011>%s offers you an alliance'):format(army.nickname or '')
    local text = canvas.Text(list, 70, 34, words, 15, 'fff1f6f7', true)
    -- as wide as the design's 556, or wider for a long name
    local ow = math.max(556, math.ceil(70 + text.Width() / Glass.Px() + 16 + 264))
    local entry = {}
    entry.Place = function()
        local y = kTop
        if current and current.size then
            y = kTop + current.size[2] + 18
        end
        Place(bar, 960 - ow / 2, y, ow, oh)
    end
    entry.Destroy = function()
        if toast ~= entry then
            return
        end
        toast = false
        Anim.Leave(bar)
    end
    entry.Place()
    Backdrop(canvas, list, ow, oh, 0.94, 0.5, 0.9)
    canvas.Area(list, 0, 0, ow, oh, 2, function(event) return event.Type == 'ButtonPress' end)
    canvas.Picture(list, 15, 20, 20, 20, 6, 'dolink', function() return Icons.link(16, 21, T.core) end)
    Sign(canvas, list, army, 46, 20, 17, 8)
    HButton(canvas, list, ow - 264, 10, 80, 38, LOC('<LOC _Accept>Accept'), 15, function()
        entry.Destroy()
        answer('accept')
    end, { c = 7, color = 'ffeef8fa' })
    HButton(canvas, list, ow - 178, 10, 80, 38, LOC('<LOC _Reject>Reject'), 15, function()
        entry.Destroy()
        answer('reject')
    end, { c = 7, rim = 'ff5a4a', color = 'ffffd2cb' })
    -- never: this player's offers no longer reach you (FAF's third answer)
    HButton(canvas, list, ow - 92, 10, 80, 38, LOC('<LOC scfa_dipl_0012>Never'), 15, function()
        entry.Destroy()
        answer('never')
    end, { c = 7, rim = '8a9599', color = 'ffd9e3e6' })
    toast = entry
    Anim.PanelIn(bar)
    return entry
end

--- The offer waiting for an answer (tests), or false.
function CurrentOffer()
    return toast
end
