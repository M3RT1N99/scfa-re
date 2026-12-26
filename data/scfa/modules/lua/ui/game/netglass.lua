-- Remastered UI look (Options > Interface): FAF's Connectivity window as the design draws it (social.js connectivity()):
-- the game's mode (peer to peer or a game server), who runs its links (this game's own ICE or a launcher's adapter) and
-- the lane's encryption; then every client with its sign and name, its ping in green, yellow or red (FAF's 200 and
-- 400 ms), how long a quiet one has said nothing (after 3 s), its link's loss, resends, data, path and lane as the F11
-- network panel counts them (ScfaNet_Links), whether its links are its own game's (it announced NativeLinks) or an
-- outside adapter's, and whether it is connected or defeated. Twice a second. Close, Esc or Enter leaves it.

local Bitmap = import('/lua/maui/bitmap.lua').Bitmap
local Group = import('/lua/maui/group.lua').Group
local UIUtil = import('/lua/ui/uiutil.lua')
local Frame = import('/scfa/modules/lua/ui/remaster/frame.lua')
local Vector = import('/scfa/modules/lua/ui/remaster/vector.lua')
local Glass = import('/scfa/modules/lua/ui/remaster/glass.lua')

local P = Vector.Parts
local Argb = Glass.Argb

local kWidth, kRow, kTop = 1060, 40, 132
-- the columns' x in the window (design pixels), as social.js connectivity()
local C = { ping = 290, quiet = 360, loss = 440, res = 515, data = 640, path = 690, ice = 770, enc = 850 }
local current = false

local function LossColor(percent)
    if percent < 1 then return 'ff7fe08a' end
    if percent < 3 then return 'ffffcf3a' end
    return 'ffff5a4a'
end

-- The game's links now: ScfaNet_Links's table, or one that says nothing is known (an engine without it).
local function Links()
    local f = rawget(_G, 'ScfaNet_Links')
    local ok, links = false, nil
    if f then
        ok, links = pcall(f)
    end
    if not ok or type(links) ~= 'table' then
        return { peers = {}, announced = {}, native = {} }
    end
    return links
end

-- The link to `client` among `links.peers`: by the player's id, else by name.
local function PeerOf(links, client)
    for _, p in links.peers or {} do
        if (client.uid and p.id == client.uid) or (p.login ~= '' and p.login == client.name) then
            return p
        end
    end
    return nil
end

local function Kilo(n)
    return string.format('%.1fk', (n or 0) / 1000)
end

local function PingColor(ms)
    if ms < 200 then return 'ff7fe08a' end
    if ms < 400 then return 'ffffcf3a' end
    return 'ffff5a4a'
end

--- The window on screen (tests), or false.
function Current()
    return current
end

--- Closes the window; `onClose` (FAF's own clean-up) runs once.
function Close()
    if not current then
        return
    end
    local window = current
    current = false
    if window.thread then
        KillThread(window.thread)
    end
    RemoveInputCapture(window.root)
    import('/scfa/modules/lua/ui/launcher/anim.lua').Leave(window.root)
    if window.onClose then
        window.onClose()
    end
end

--- Opens the window. `clients()` gives the rows (GetSessionClients's shape; tests give their own), `onClose` runs
--- when it closes.
function Open(clients, onClose)
    if current then
        Close()
        return false
    end
    clients = clients or GetSessionClients
    local frame = GetFrame(0)
    local root = Group(frame)
    root.Depth:Set(frame:GetTopmostDepth() + 10)
    local LayoutHelpers = import('/lua/maui/layouthelpers.lua')
    LayoutHelpers.FillParent(root, frame)
    if (rawget(_G, 'Touch_Screen') and Touch_Screen()) or (rawget(_G, 'Griff_Wanted') and Griff_Wanted()) then
        import('/scfa/modules/lua/ui/griff/opened.lua').Add(root)
    end
    local dim = Bitmap(root)
    dim:SetSolidColor('73000000')
    LayoutHelpers.FillParent(dim, root)
    dim.Depth:Set(function() return root.Depth() end)

    local list = clients()
    local count = table.getn(list)
    local px = Glass.Px()
    local maxH = math.max(280, frame.Height() / px - 40)
    local rowsTotalH = count * kRow
    local bodyH = math.min(rowsTotalH, math.max(kRow * 3, maxH - kTop - 74))
    local scrollRows = rowsTotalH > bodyH
    local W, H = kWidth, kTop + bodyH + 74
    local panel = Group(root)
    panel.Left:Set(function() return frame.Left() + math.floor(frame.Width() / 2 - W / 2 * px) end)
    panel.Top:Set(function() return frame.Top() + math.floor(frame.Height() / 2 - H / 2 * px) end)
    panel.Width:Set(math.floor(W * px))
    panel.Height:Set(math.floor(H * px))
    panel.Depth:Set(function() return root.Depth() + 2 end)
    panel:DisableHitTest()
    local skin = Frame.Faction(UIUtil.GetCurrentSkinName and UIUtil.GetCurrentSkinName() or 'uef')
    local canvas = Glass.Canvas(panel, skin)
    canvas.Open(W, H)
    local T = canvas.T
    local parts = {}
    local L, Rr = 24, scrollRows and (W - 26) or (W - 24)

    canvas.Glass(W, H, 12)
    canvas.Picture(parts, -12, -12, W + 24, H + 24, 1, 'cframe', function()
        local d = P.Box(0, 0, W, H, 12)
        local s = P.Glass(d, 0.92) .. P.Coat(d, 0.42) .. P.Wash(T, d, 18, 0.18) ..
            P.Tube(T, d, 1.3, 0.8) .. P.Hair(T, 12, 128, W - 12, 128, 0.5)
        for i = 0, 2 do -- the three chips of the game's links
            s = s .. '<path d="' .. P.Box(24 + i * 250, 56, 236, 28, 5) .. '" fill="#04080a" fill-opacity=".55" stroke="#' ..
                T.dim .. '" stroke-opacity=".6"/>'
        end
        if not scrollRows then
            for i = 1, count do
                s = s .. P.Hair(T, 12, kTop + i * kRow, W - 12, kTop + i * kRow, 0.2)
            end
        end
        return s
    end)
    local title = LOC('<LOC _Connectivity>Connectivity')
    canvas.Text(parts, W / 2, 34, title, 21, 'fff4fbfc', 'title', 'middle')
    canvas.Picture(parts, 18, 20, W - 36, 16, 5, 'ctitle', function()
        return P.HoloTitle(T, W / 2, 34 - 21 * 0.34, W - 60, string.len(title) * 21 * 0.3 + 30)
    end)
    local soft = Argb(T.soft)
    local chips = {}
    for i, name in { 'Mode', 'Links', 'Lane' } do
        canvas.Text(parts, 36 + (i - 1) * 250, 75, LOC(name), 12.5, soft, false)
        chips[i] = canvas.Text(parts, 86 + (i - 1) * 250, 75, '', 13.5, 'fff1f6f7', true)
    end
    for _, col in { { L, 'Player' }, { C.ping, 'Ping', 'end' }, { C.quiet, 'Quiet', 'end' }, { C.loss, 'Loss', 'end' },
        { C.res, 'Resends', 'end' }, { C.data, 'Sent / received', 'end' }, { C.path, 'Path' }, { C.ice, 'ICE' },
        { C.enc, 'Lane' }, { Rr, 'State', 'end' } } do
        canvas.Text(parts, col[1], 118, LOC(col[2]), 12.5, soft, true, col[3])
    end

    local rowCanvas = canvas
    local rowScroll = nil
    if scrollRows then
        rowScroll = canvas.ScrollArea(parts, 0, kTop, W, bodyH, 4, {
            wheelStep = kRow * 2.0,
            consumeWheel = true,
            bar = { bx = W - 10, b0 = kTop + 6, bh = bodyH - 12, minThumb = 32 },
        })
        rowCanvas = rowScroll.canvas
    end

    local armies = GetArmiesTable().armiesTable
    local rows = {}
    for i = 1, count do
        local cy = kTop + (i - 1) * kRow + kRow / 2
        if scrollRows then
            rowCanvas.Solid(parts, 12, kTop + i * kRow - 1, W - 36, 1, 3, Argb(T.dim, 0.2))
        end
        local army = armies[i]
        local row = {}
        if army then
            rowCanvas.Sign(parts, army.faction, army.color, L, cy - 9, 18, 8)
        end
        row.name = rowCanvas.Text(parts, L + 28, cy + 5, '', 15, 'fff1f6f7', true)
        row.ping = rowCanvas.Text(parts, C.ping, cy + 5, '', 14, 'fff1f6f7', true, 'end')
        row.quiet = rowCanvas.Text(parts, C.quiet, cy + 5, '', 14, 'ffffcf3a', false, 'end')
        row.loss = rowCanvas.Text(parts, C.loss, cy + 5, '', 13.5, 'ffeef4f5', false, 'end')
        row.res = rowCanvas.Text(parts, C.res, cy + 5, '', 13.5, 'ffeef4f5', false, 'end')
        row.data = rowCanvas.Text(parts, C.data, cy + 5, '', 13.5, 'ffeef4f5', false, 'end')
        row.path = rowCanvas.Text(parts, C.path, cy + 5, '', 13.5, 'ffeef4f5', false)
        row.ice = rowCanvas.Text(parts, C.ice, cy + 5, '', 13.5, Argb(T.glow), true)
        row.enc = rowCanvas.Text(parts, C.enc, cy + 5, '', 13.5, 'ffeef4f5', false)
        row.state = rowCanvas.Text(parts, Rr, cy + 5, '', 13, Argb(T.glow), true, 'end')
        rows[i] = row
    end
    if rowScroll then
        rowScroll:SetContentHeight(rowsTotalH, true)
    end

    import('/scfa/modules/lua/ui/launcher/anim.lua').DialogIn(dim, panel, root, function() end) -- it has its place already
    local window = { root = root, panel = panel, onClose = onClose, rows = rows, scroll = rowScroll }
    current = window
    canvas.Button(parts, W / 2 - 80, H - 62, 160, 44, LOC('<LOC _Close>Close'), 18, function() Close() end,
        { c = 8, inset = 6, color = 'ffeef8fa' })

    AddInputCapture(root)
    root.HandleEvent = function(self, event)
        if event.Type == 'KeyDown' and (event.KeyCode == UIUtil.VK_ESCAPE or event.KeyCode == UIUtil.VK_ENTER or
            event.KeyCode == 352) then
            Close()
            return true
        end
        if event.Type == 'WheelRotation' and window.scroll then
            return window.scroll:OnWheel(event)
        end
        return event.Type == 'ButtonPress' or event.Type == 'WheelRotation'
    end

    local function Refresh()
        local now = clients()
        local outs = GetArmiesTable().armiesTable
        local links = Links()
        local server = links.mode == 'server'
        chips[1]:SetText(LOC(server and 'Game server' or links.mode and 'Peer to peer' or '–'))
        chips[2]:SetText(LOC(server and 'The server' or links.links == 'native' and 'Native ICE (this game)' or
            links.links == 'adapter' and 'ICE adapter (launcher)' or '–'))
        -- the links' lanes: all encrypted, all plain, or some of each
        local enc, plain = 0, 0
        for _, p in links.peers or {} do
            if p.lane == 'encrypted' then enc = enc + 1 elseif p.lane == 'plain' then plain = plain + 1 end
        end
        local lane = enc > 0 and plain > 0 and 'Partly encrypted' or enc > 0 and 'Encrypted' or plain > 0 and 'Plain' or '–'
        chips[3]:SetText(LOC(lane))
        chips[3]:SetColor(plain == 0 and enc > 0 and 'ff7fe08a' or 'fff1f6f7')
        for i, row in rows do
            local client = now[i]
            if client then
                local peer = not client['local'] and PeerOf(links, client) or nil
                local native = links.native and links.native[i]
                if links.native and links.native[i] == nil then
                    native = client['local'] and links.links == 'native'
                end
                row.ice:SetText((server or not links.links) and '–' or LOC(native and 'Native' or 'External'))
                row.ice:SetColor(native and Argb(T.glow) or Argb(T.soft))
                if peer and peer.received > 0 and peer.loss >= 0 then
                    row.loss:SetText(string.format(peer.loss < 1 and '%.2f %%' or '%.1f %%', peer.loss))
                    row.loss:SetColor(LossColor(peer.loss))
                else
                    row.loss:SetText('–')
                    row.loss:SetColor(Argb(T.soft))
                end
                row.res:SetText(peer and tostring(peer.resends) or '–')
                row.res:SetColor(peer and peer.resends > 500 and 'ffffcf3a' or 'ffeef4f5')
                row.data:SetText(peer and (Kilo(peer.sent) .. ' / ' .. Kilo(peer.received)) or '–')
                row.path:SetText(peer and LOC(peer.path == 'relayed' and 'Relayed' or peer.path == 'direct' and 'Direct' or '–') or '–')
                row.path:SetColor(peer and peer.path == 'relayed' and 'ffffcf3a' or 'ffeef4f5')
                row.enc:SetText(peer and LOC(peer.lane == 'encrypted' and 'Encrypted' or peer.lane == 'plain' and 'Plain' or '–') or '–')
                row.enc:SetColor(peer and peer.lane == 'encrypted' and 'ff7fe08a' or Argb(T.soft))
                local quiet = client.quiet or 0
                local bad = not client.connected or quiet > 3000
                row.name:SetText(client.name or '')
                row.name:SetColor(bad and 'ffff7a6a' or 'fff1f6f7')
                if client.connected then
                    row.ping:SetText(string.format('%d ms', client.ping or 0))
                    row.ping:SetColor(PingColor(client.ping or 0))
                    if quiet > 3000 then
                        row.quiet:SetText(string.format('%d:%02d', math.floor(quiet / 60000), math.mod(math.floor(quiet / 1000), 60)))
                    else
                        row.quiet:SetText('')
                    end
                    local out = outs[i] and outs[i].outOfGame
                    row.state:SetText(out and LOC('<LOC scfa_net_0005>Defeated') or LOC('<LOC connectivity_0002>Connected'))
                    row.state:SetColor(out and Argb(T.soft) or Argb(T.glow))
                else
                    row.ping:SetText('–')
                    row.ping:SetColor(Argb(T.soft))
                    row.quiet:SetText('')
                    row.state:SetText(LOC('<LOC scfa_net_0006>Not connected'))
                    row.state:SetColor('ffff7a6a')
                end
            end
        end
    end
    Refresh()
    window.thread = ForkThread(function()
        while current == window do
            WaitSeconds(0.5)
            if current == window then
                Refresh()
            end
        end
    end)
    return window
end
