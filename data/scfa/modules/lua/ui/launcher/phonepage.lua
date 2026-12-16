-- The Options page's Share to phone tab: this computer gives Forged Alliance's files and FAF's game files to the scfa-re
-- app on an Android phone on the same network, so setting the app up needs neither a cable nor FAF's download
-- (src/moho/app/LauncherPhoneShare.cpp, docs/PHONE_SHARE.md). While it shares, a QR code opens the app from the phone's
-- camera; the app also lists the computer under From computer, or takes its address and PIN by hand.

local LayoutHelpers = import('/lua/maui/layouthelpers.lua')
local Group = import('/lua/maui/group.lua').Group
local Theme = import('/scfa/modules/lua/ui/launcher/theme.lua')
local Bytes = import('/scfa/modules/lua/ui/launcher/downloads.lua').Bytes
local C = Theme.Colors
local Scale = Theme.Scale

local kPollSeconds = 0.5
local kQuiet = 4 -- the light border around a QR code that readers need, in modules
-- In units: the code, the PIN's and the texts' sizes, and the gaps over each piece, in a window with room and in a low
-- one, which has the code's smaller neighbours and the steps on the glass but no title.
local kRoomy = { code = 264, address = 18, pinCaption = 12, pin = 26, other = 12, about = 10, button = 18, status = 14,
    stepsCaption = 22, step = 8, note = 18, text = 14, noteText = 12 }
local kLow = { code = 150, address = 8, pinCaption = 6, pin = 22, other = 6, about = 0, button = 8, status = 8,
    stepsCaption = 10, step = 4, note = 8, text = 12, noteText = 11 }
local kLight = 'ffffffff'
local kDark = 'ff000000'

--- Whether this build shares: not the Android app, which is the share's other side.
function Available()
    return rawget(_G, 'ScfaPhoneShare_Start') ~= nil
end

function Build(launcher, parent, options)
    local view = { address = 1 }
    options.phoneView = view
    local low = Theme.Low()
    local at = low and kLow or kRoomy

    local root = Group(parent)
    root.Left:Set(parent.Left)
    root.Right:Set(parent.Right)
    root.Top:Set(function() return options.search.Top() end)
    root.Bottom:Set(parent.Bottom)
    Theme.SizeFromEdges(root)
    view.root = root

    -- The QR code on the right: white with its border, the dark modules drawn as one rectangle per run in a row.
    local qr = Theme.Rect(root, kLight)
    qr.Right:Set(root.Right)
    qr.Top:Set(function() return root.Top() + Scale(4) end)
    qr.Width:Set(function() return Scale(at.code) end)
    qr.Height:Set(function() return Scale(at.code) end)
    qr:DisableHitTest()
    view.qr = qr
    view.modules = {}
    local qrFrame = Theme.Panel(root, C.clear, C.line)
    qrFrame.Left:Set(function() return qr.Left() - Scale(10) end)
    qrFrame.Right:Set(function() return qr.Right() + Scale(10) end)
    qrFrame.Top:Set(function() return qr.Top() - Scale(10) end)
    qrFrame.Bottom:Set(function() return qr.Bottom() + Scale(10) end)
    Theme.Brackets(qrFrame, C.accent)
    qrFrame:DisableHitTest()
    view.qrFrame = qrFrame
    view.qrHint = Theme.Paragraph(root, 13, C.subtle)
    view.qrHint.centered = true
    view.qrHint.Left:Set(qr.Left)
    view.qrHint.Right:Set(qr.Right)
    view.qrHint.Top:Set(function() return qr.Top() + Scale(at.code / 2 - 20) end)

    -- Under the code: the address and the PIN for the app's From computer.
    local addressCaption = Theme.Caption(root, 'Address')
    addressCaption.Left:Set(qrFrame.Left)
    addressCaption.Top:Set(function() return qrFrame.Bottom() + Scale(at.address) end)
    view.addressText = Theme.Text(root, '', 18, C.text, true)
    view.addressText.Left:Set(qrFrame.Left)
    view.addressText.Top:Set(function() return addressCaption.Bottom() + Scale(4) end)
    local pinCaption = Theme.Caption(root, 'PIN')
    pinCaption.Left:Set(qrFrame.Left)
    pinCaption.Top:Set(function() return view.addressText.Bottom() + Scale(at.pinCaption) end)
    view.pinText = Theme.Text(root, '', at.pin, C.gold, true)
    view.pinText.Left:Set(qrFrame.Left)
    view.pinText.Top:Set(function() return pinCaption.Bottom() + Scale(2) end)
    -- A computer on several networks (a VPN, a virtual switch): the player picks the phone's.
    view.otherButton = Theme.Button(root, 'Other address', function()
        view.address = view.address + 1
        view:Update()
    end, 'ghost', { icon = 'refresh', width = 170 })
    view.otherButton.Left:Set(qrFrame.Left)
    view.otherButton.Top:Set(function() return view.pinText.Bottom() + Scale(at.other) end)
    view.details = { addressCaption, view.addressText, pinCaption, view.pinText }

    -- On the left: what it does, the button, and how it goes.
    local column = Group(root)
    column.Left:Set(root.Left)
    column.Right:Set(function() return qrFrame.Left() - Scale(40) end)
    column.Top:Set(root.Top)
    column.Bottom:Set(root.Bottom)
    Theme.SizeFromEdges(column)
    column:DisableHitTest()
    local over = column.Top
    if not low then
        local title = Theme.Text(column, 'Set up the Android app from this computer', 20, C.text, true)
        LayoutHelpers.AtLeftTopIn(title, column, 0, 6)
        over = title.Bottom
    end
    local about = Theme.Paragraph(column, at.text, C.muted)
    about.Left:Set(column.Left)
    about.Right:Set(column.Right)
    about.Top:Set(function() return over() + Scale(at.about) end)

    view.button = Theme.Button(column, 'Start sharing', function() view:Toggle() end, 'primary',
        { icon = 'upload', width = 220 })
    view.button.Left:Set(column.Left)
    view.button.Top:Set(function() return about.Bottom() + Scale(at.button) end)

    view.status = Theme.Paragraph(column, at.text, C.muted)
    view.status.Left:Set(column.Left)
    view.status.Right:Set(column.Right)
    view.status.Top:Set(function() return view.button.Bottom() + Scale(at.status) end)

    local stepsCaption = Theme.Caption(column, 'On the phone')
    stepsCaption.Left:Set(column.Left)
    stepsCaption.Top:Set(function() return view.status.Bottom() + Scale(at.stepsCaption) end)
    local below = stepsCaption
    local steps = {}
    for i = 1, 3 do
        local step = Theme.Paragraph(column, at.text, C.text)
        local above = below
        step.Left:Set(column.Left)
        step.Right:Set(column.Right)
        step.Top:Set(function() return above.Bottom() + Scale(at.step) end)
        steps[i] = step
        below = step
    end

    local note = Theme.Paragraph(column, at.noteText, C.subtle)
    note.Left:Set(column.Left)
    note.Right:Set(column.Right)
    note.Top:Set(function() return below.Bottom() + Scale(at.note) end)

    -- Wrapped to the column's width each time the tab shows, which follows the window.
    view.texts = {
        { about, "The scfa-re app takes Forged Alliance's files and FAF's game files from this computer over the " ..
            "network, so it needs no cable and no download from FAF. FAF's files go only when they are FAF's " ..
            'newest; the app downloads the rest. The phone has to be on the same network as this computer.' },
        { steps[1], "1. Scan the code with the phone's camera and open the link, or open the app, choose From " ..
            'computer and pick this computer.' },
        { steps[2], "2. If the app doesn't list it, enter the address and the PIN shown here." },
        { steps[3], '3. Keep the game open until the app says Ready.' },
        { note, 'If Windows asks whether the game may use the network, allow it on private networks, or the phone ' ..
            "can't reach this computer. Sharing stops after five wrong PINs, and after 15 minutes in which no " ..
            'phone asks for anything.' },
    }

    root.elapsed = kPollSeconds
    root:SetNeedsFrameUpdate(true)
    root.OnFrame = function(self, delta)
        self.elapsed = self.elapsed + delta
        if self.elapsed >= kPollSeconds and not self:IsHidden() then
            self.elapsed = 0
            view:Update()
        end
    end

    ----------------------------------------------------------------------------------------------------------------

    --- The code of `text`, or none: drawn again only when the text changes.
    function view:DrawQr(text)
        if text == self.qrText then
            return
        end
        self.qrText = text
        for _, module in self.modules do
            module:Destroy()
        end
        self.modules = {}
        local code = text and ScfaPhoneShare_Qr(text)
        Theme.SetVisible(self.qr, code ~= nil)
        if not code then
            return
        end
        local span = code.size + 2 * kQuiet
        -- Whole pixels per module, the code centred in the white: a reader takes blurred edges badly.
        local function Module() return math.max(1, math.floor(qr.Width() / span)) end
        local function Margin() return math.floor((qr.Width() - Module() * code.size) / 2) end
        for y, row in code.rows do
            local top = y - 1
            local x = 1
            while x <= code.size do
                if string.sub(row, x, x) == '#' then
                    local left, run = x - 1, 1
                    while x + run <= code.size and string.sub(row, x + run, x + run) == '#' do
                        run = run + 1
                    end
                    local rect = Theme.Rect(qr, kDark)
                    rect:DisableHitTest()
                    rect.Left:Set(function() return qr.Left() + Margin() + left * Module() end)
                    rect.Top:Set(function() return qr.Top() + Margin() + top * Module() end)
                    rect.Width:Set(function() return run * Module() end)
                    rect.Height:Set(function() return Module() end)
                    table.insert(self.modules, rect)
                    x = x + run
                else
                    x = x + 1
                end
            end
        end
    end

    function view:Toggle()
        if self.running then
            ScfaPhoneShare_Stop()
            self.problem = nil
        else
            local ok, why = ScfaPhoneShare_Start()
            self.problem = (not ok) and why or nil
            self.address = 1
        end
        self:Update()
    end

    function view:Say(text, color)
        self.status:SetText(text, color or C.muted)
    end

    function view:Update()
        local state = ScfaPhoneShare_State() or {}
        self.running = state.running and true or false
        self.button:SetLabel(self.running and 'Stop sharing' or 'Start sharing')
        self.button:SetIconName(self.running and 'power' or 'upload')
        local addresses = state.addresses or {}
        local count = table.getn(addresses)
        if self.address > count then
            self.address = 1
        end
        local address = self.running and addresses[self.address]
        for _, control in self.details do
            Theme.SetVisible(control, address and true or false)
        end
        Theme.SetVisible(self.otherButton, self.running and count > 1)
        if address then
            local where = address .. ':' .. tostring(state.port)
            Theme.SetText(self.addressText, where)
            Theme.SetText(self.pinText, state.pin or '')
            self:DrawQr('http://' .. where .. '/?pin=' .. (state.pin or ''))
            self.qrHint:SetText('')
        else
            self:DrawQr(nil)
            self.qrHint:SetText(self.running and 'This computer is on no network' or
                'The code shows here while sharing')
        end
        if not self.running then
            if self.problem then
                self:Say(self.problem, C.bad)
            elseif state.stopped and state.stopped ~= '' then
                self:Say(state.stopped .. '. Start sharing again for the phone.', C.warn)
            else
                self:Say('Not sharing.')
            end
            return
        end
        local files = string.format('%d files, %s', state.files or 0, Bytes(state.total))
        local text
        if (state.sent or 0) > 0 then
            text = string.format('Sending to %s: %s, %d of %d files whole.', state.phone or 'the phone',
                Bytes(state.sent), state.filesSent or 0, state.files or 0)
        elseif state.phone and state.phone ~= '' then
            text = 'The phone at ' .. state.phone .. ' asked. Sharing ' .. files .. '.'
        else
            text = 'Sharing ' .. files .. '. Waiting for the phone.'
        end
        if not state.announcing then
            text = text .. ' The app may not list this computer: enter the address and the PIN by hand.'
        end
        self:Say(text, C.good)
    end

    function view:Refresh()
        for _, entry in self.texts do
            entry[1]:SetText(entry[2])
        end
        self:Update()
    end

    return view
end
