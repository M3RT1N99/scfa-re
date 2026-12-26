-- Updates of this engine: once a session the launcher reads the engine's releases on GitHub (FafLibrary_Releases) and
-- compares them with the running build (GetEngineInfo().Version: "2026.11.015", "2026.11.013-nightly", or the newest
-- release in a build's history with its commit, "2026.11.015-a48d131"). A newer release of the same channel (releases
-- for a release build, nightlies too for a nightly) shows as a notice; its notes, and those of every release between,
-- open in "What's new" with the download page a click away. After an update the running release's notes show once.
-- The list is read again every hour while the launcher is open.
--
-- With "Update automatically" on (Options, on by default) and a release build installed by setup or by hand, the
-- newest release downloads by itself (ScfaUpdate_Start: its release.json signature, then the package and setup, each
-- checked) and installs when the game closes, or at once with Restart now (ScfaUpdate_Install; the engine side is
-- src/moho/app/LauncherUpdates.cpp). A development build, a release without a signed release.json, or the option
-- off: the notice and the download page only. On a phone the notice leads to the release's app in the browser.
--
-- The FAF game version FAF plays (/lua/version.lua) is checked against the versions this build's replay checks
-- covered and the engine patches it carries (GetEngineInfo): a version it wasn't tested on shows as a notice, and
-- one newer than the newest whose engine patches it carries keeps it out of games with other players
-- (Updates:VersionBlock).
--
-- FAF's game files themselves stay at FAF's latest version without FAF's client (Updates:PollGameFiles), and are
-- checked again before a host, join or search when the last check is older than a few minutes (Updates:BeforeMatch).

local UI = import('/scfa/modules/lua/ui/core/ui.lua')
local Group = import('/lua/maui/group.lua').Group
local Prefs = import('/lua/user/prefs.lua')
local Theme = import('/scfa/modules/lua/ui/launcher/theme.lua')
local T = import('/scfa/modules/lua/ui/launcher/lang.lua').T
local Widgets = import('/scfa/modules/lua/ui/launcher/widgets.lua')
local Battle = import('/scfa/modules/lua/ui/launcher/battle.lua')
local C = Theme.Colors
local Scale = Theme.Scale

local kSeenKey = 'scfa_whatsnew_seen' -- the newest version whose notes the player has seen
local kAutoKey = 'scfa_auto_update' -- Options: a new release downloads and installs by itself (default on)
local kRecheckSeconds = 3600
local kAppliedKey = 'scfa_gamefiles_applied' -- front-end data across the rebuild: { version, after = { method, args } }
local kApplyRetrySeconds = 30 -- a staged update that couldn't go into place is tried again this often
local kFailedRecheckSeconds = 300 -- a check that failed (no answer, a download that broke off) runs again then
-- A host, join or search runs a check first when the last one finished longer ago than this: FAF's client checks
-- before every game, and a game on older files than the other players' is another game version.
local kMatchCheckSeconds = 300
local kCheckedKey = 'scfa_gamefiles_checked_' -- front-end data: GetSystemTimeSeconds() of the last finished check

--- Each featured mod has files of its own, and the game can change them while it runs (switchmod.lua).
local function CheckedKey()
    local status = rawget(_G, 'FafOnline_Status') and FafOnline_Status() or {}
    return kCheckedKey .. tostring(status.loadedMod or '')
end

local function FrontEndValue(key)
    local ok, value = pcall(GetFrontEndData, key)
    return ok and value or nil
end

local function SetFrontEndValue(key, value)
    pcall(SetFrontEndData, key, value)
end

--- Whether a new release downloads and installs by itself: the option, on unless turned off.
function AutoUpdate()
    return Prefs.GetOption(kAutoKey) ~= false
end

--- Whether a GitHub release lists a file of that name.
function HasAsset(release, name)
    for _, asset in (release and release.assets) or {} do
        if asset.name == name then
            return true
        end
    end
    return false
end

--- The FAF game version FAF's files say (/lua/version.lua) as text, or nil. Read through GetVersionData: FAF's
--- GetVersion writes a log line on every call, and the launcher's status bar asks on every refresh (twice a second).
--- Files without version.lua (not FAF's) give nil without importing it, as a failed import warns each time too.
function FafGameVersionText()
    if rawget(_G, 'DiskGetFileInfo') and not DiskGetFileInfo('/lua/version.lua') then
        return nil
    end
    local ok, version = pcall(function()
        local module = import('/lua/version.lua')
        if module.GetVersionData then
            return (module.GetVersionData())
        end
        return module.GetVersion() -- FAF's files before GetVersionData
    end)
    return ok and version and tostring(version) ~= '' and tostring(version) or nil
end

--- The FAF game version FAF's files say (/lua/version.lua), or nil.
function FafGameVersion()
    return tonumber(FafGameVersionText())
end

--- A line about the FAF game version against what this build was tested on, or nil when it was tested on it.
--- `info` is GetEngineInfo()'s table; `faf` the version FAF plays.
function VersionNote(info, faf)
    if not info or not faf or not info.TestedGameVersions then
        return nil
    end
    local tested = {}
    for _, version in info.TestedGameVersions do
        if version == faf then
            return nil
        end
        table.insert(tested, tostring(version))
    end
    local latest = info.LatestGameVersion or 0
    if faf > latest then
        return T('FAF plays game version %s, newer than this build knows (up to %s). Hosting, joining and ' ..
            'matchmaking stay off until an update for it is out; replays of %s may not match.', faf, latest, faf)
    end
    return T('FAF plays game version %s. This build carries its engine changes, but its replay checks covered %s ' ..
        'only.', faf, tested[1] and table.concat(tested, ', ') or T('no version'))
end

--- A version's numbers {year, month, number} and whether it's a nightly; nil for a build without a release number.
function Parse(version)
    local _, _, year, month, number = string.find(version or '', '^(%d+)%.(%d+)%.(%d+)')
    if not year then
        return nil
    end
    return { tonumber(year), tonumber(month), tonumber(number), nightly = string.find(version, 'nightly') ~= nil,
        exact = string.find(version, '^%d+%.%d+%.%d+$') ~= nil or string.find(version, '^%d+%.%d+%.%d+%-nightly$') ~= nil }
end

--- -1, 0 or 1 as release number a is older than, the same as or newer than b.
function Compare(a, b)
    for i = 1, 3 do
        if a[i] ~= b[i] then
            return a[i] < b[i] and -1 or 1
        end
    end
    return 0
end

--- The releases newer than `running` that a player on its channel would take, newest first.
function Newer(releases, running)
    local mine = Parse(running)
    local list = {}
    if not mine then
        return list
    end
    for _, release in releases or {} do
        local version = Parse(release.tag_name)
        -- A build of a commit after a release ("2026.11.015-a48d131") is past that release already.
        local newer = version and (Compare(version, mine) > 0 or (Compare(version, mine) == 0 and mine.nightly and
            not version.nightly))
        if newer and not release.draft and (mine.nightly or not (release.prerelease or version.nightly)) then
            table.insert(list, release)
        end
    end
    table.sort(list, function(a, b) return Compare(Parse(a.tag_name), Parse(b.tag_name)) > 0 end)
    return list
end

--- A release's notes (GitHub Markdown) as the launcher's text blocks: headings, bullets, paragraphs.
function Blocks(body)
    local blocks = {}
    body = string.gsub(body or '', '\r', '')
    for line in string.gfind(body .. '\n', '([^\n]*)\n') do
        local text = string.gsub(line, '%*%*', '')
        text = string.gsub(text, '`', '')
        text = string.gsub(text, '!%[([^%]]*)%]%([^%)]*%)', '[%1]') -- a picture, such as an entry's badge, as [its words]
        text = string.gsub(text, '%[([^%]]*)%]%([^%)]*%)', '%1') -- [words](address) as the words
        local _, _, hashes, heading = string.find(text, '^(#+)%s+(.*)$')
        local _, _, indent, bullet = string.find(text, '^(%s*)[%-%*]%s+(.*)$')
        if heading then
            table.insert(blocks, { style = string.len(hashes) <= 2 and 'h2' or 'h3', text = heading })
        elseif bullet then
            table.insert(blocks, { style = string.len(indent) >= 2 and 'bullet2' or 'bullet', text = bullet })
        elseif string.find(text, '%S') then
            table.insert(blocks, { style = 'text', text = text })
        end
    end
    return blocks
end

local Updates = {}
Updates.__index = Updates

function Updates:Running()
    if self.testVersion then
        return self.testVersion -- a test's stand-in for the build's own version
    end
    local ok, info = pcall(function() return GetEngineInfo() end)
    return ok and info and info.Version or ''
end

function Updates:Check()
    if not rawget(_G, 'FafLibrary_Releases') then
        return
    end
    self.job = FafLibrary_Releases()
    self.failure = nil
end

function Updates:Notify(title, text, action)
    local launcher = self.launcher
    if launcher.notify then
        launcher.notify:Add('update', title, text, action)
    end
end

--- How a downloaded release fits the FAF game version FAF plays (ScfaUpdate_State's versions from its release.json):
--- '' when it was tested on it, else one sentence saying how far it is from it.
function ReleaseFit(state, faf)
    if not state or not faf then
        return ''
    end
    for _, version in state.testedGameVersions or {} do
        if version == faf then
            return ''
        end
    end
    if (state.latestGameVersion or 0) > 0 and faf > state.latestGameVersion then
        return ' ' .. T("It doesn't carry the engine changes of game version %s, which FAF plays, either.", faf)
    end
    local tested = {}
    for _, version in state.testedGameVersions or {} do
        table.insert(tested, tostring(version))
    end
    return ' ' .. T('Its parity run tested game version %s; FAF plays %s.',
        tested[1] and table.concat(tested, ', ') or T('none'), faf)
end

--- The newest release: downloaded and installed by itself when it can be, else the notice with the download page.
function Updates:Offer(newest)
    local running = self:Running()
    local system = rawget(_G, 'ScfaUpdate_System') and ScfaUpdate_System()
    self.app = system and system.app
    if self.app then
        self.autoWhy = T("The phone installs it from the browser's download.")
    elseif not AutoUpdate() then
        self.autoWhy = T('Automatic updates are off (Options).')
    elseif not system then
        self.autoWhy = T("This build can't update itself.")
    elseif not system.canInstall then
        self.autoWhy = T("This build can't update itself: %s.", tostring(system.why))
    elseif not (HasAsset(newest, 'release.json') and HasAsset(newest, 'release.json.sig')) then
        self.autoWhy = T('%s came out before automatic updates.', newest.tag_name)
    else
        self.autoWhy = nil
    end
    if self.autoWhy then
        LOG('LAUNCHER: updates: ' .. newest.tag_name .. ' by hand: ' .. self.autoWhy)
        if self.offered ~= newest.tag_name then
            self.offered = newest.tag_name
            self:Notify(T('Update available: %s', newest.tag_name),
                T('You run %s.', running) .. ' ' .. Theme.Clicks("Click to see what's new and where to download it."),
                function() self:Open() end)
        end
        return
    end
    local state = ScfaUpdate_State()
    if state.key == newest.tag_name and (state.state == 'working' or state.state == 'ready') then
        self.staging = newest.tag_name -- the launcher was made again after a match; the download goes on
        return
    end
    if ScfaUpdate_Start(newest) then
        if self.failNoted ~= newest.tag_name then
            self.failNoted = nil
        end
        self.staging = newest.tag_name
        self.armed = nil
        self.stageFailure = nil
        LOG('LAUNCHER: updates: downloading ' .. newest.tag_name)
        self:Notify(T('Downloading %s', newest.tag_name), T('You run %s.', running) .. ' ' ..
            Theme.Clicks("It installs when you close the game. Click to see what's new."),
            function() self:Open() end)
    elseif state.state == 'ready' then
        self.staging = state.key -- setup waits to install this one; the newer one comes after it
    end
end

--- The download under way: once it's ready, setup is started to install it when the game closes.
function Updates:PollStaging()
    if not self.staging or not rawget(_G, 'ScfaUpdate_State') then
        return
    end
    local state = ScfaUpdate_State()
    if state.key ~= self.staging then
        return
    end
    self.stageState = state
    -- A download that gave up (the connection stayed down) keeps what came: the release list is read again within
    -- kFailedRecheckSeconds, not the hour, and the download goes on from there (Offer starts it again).
    if state.state == 'failed' and self.nextCheck and string.find(tostring(state.message), 'gave up after', 1, true) then
        self.nextCheck = math.min(self.nextCheck, GetSystemTimeSeconds() + kFailedRecheckSeconds)
    end
    -- nil until setup was started, false when it didn't start: said once, not tried again on every poll.
    if state.state == 'ready' and self.armed == nil then
        local ok, why = ScfaUpdate_Install(false)
        self.armed = ok and 'exit' or false
        if ok then
            LOG('LAUNCHER: updates: ' .. self.staging .. ' installs when the game closes')
            self.fit = ReleaseFit(state, FafGameVersion())
            LOG('LAUNCHER: updates: ' .. self.staging .. ' against FAF\'s game version:' ..
                (self.fit ~= '' and self.fit or ' tested on it'))
            self:Notify(T('%s is ready', self.staging),
                Theme.Clicks('It installs when you close the game. Click to restart now.') .. self.fit,
                function() self:RestartNow() end)
            -- /scfa_update_restart_test: Restart now, as a click on the notice.
            if HasCommandLineArg('/scfa_update_restart_test') then
                self:RestartNow()
            end
        else
            self.stageFailure = why
            WARN('LAUNCHER: updates: setup didn\'t start: ' .. tostring(why))
            self:Notify(T('Update not installed'), tostring(why) .. ' ' .. Theme.Clicks('Click for the download page.'),
                function() self:Open() end)
        end
    elseif state.state == 'failed' and self.failNoted ~= self.staging then
        self.failNoted = self.staging
        self.stageFailure = state.message
        WARN('LAUNCHER: updates: ' .. self.staging .. ' didn\'t download: ' .. tostring(state.message))
        self:Notify(T('Update not downloaded'), tostring(state.message) .. '. ' ..
            Theme.Clicks('Click for the download page.'),
            function() self:Open() end)
    end
end

--- Restart now: setup installs the downloaded release once this game has closed, then starts it again.
function Updates:RestartNow()
    if self.armed ~= 'exit' then
        self:Open()
        return
    end
    local ok, why = ScfaUpdate_Install(true)
    if not ok then
        self:Notify(T("Can't restart"), tostring(why), nil)
        return
    end
    LOG('LAUNCHER: updates: restarting to install ' .. tostring(self.staging))
    if rawget(_G, 'SavePreferences') then
        SavePreferences()
    end
    -- In the next frame: the notice whose click this is goes on after it, on the launcher's screen.
    ForkThread(function()
        local launcher = self.launcher
        if launcher.StopSounds then
            launcher:StopSounds()
        end
        if launcher.root then
            launcher.root:Destroy()
        end
        ExitApplication()
    end)
end

--- FAF's game version the last check staged (FafGameFiles_UpdateState: "staged <version>"), or nil. Kept by the engine,
--- so a launcher built again still knows it.
function StagedGameVersion()
    if not rawget(_G, 'FafGameFiles_UpdateState') then
        return nil
    end
    local state = FafGameFiles_UpdateState()
    if state.state ~= 'ready' then
        return nil
    end
    local _, _, staged = string.find(tostring(state.result or ''), '^staged (%d+)')
    return tonumber(staged)
end

--- FAF's game files: once signed in, and again every hour, the files the game runs on are checked against FAF's
--- latest (FafGameFiles_Update); what changed downloads into a staging folder, and goes into place without a restart
--- (ApplyGameFiles) as soon as nothing would be lost by building the front end again. Until then `stagedGameVersion`
--- is set, and hosting, joining or searching puts it in place first (launcher.lua HostRequest, Join; matchpage.lua).
function Updates:PollGameFiles()
    if not rawget(_G, 'FafGameFiles_Update') then
        return
    end
    self:AfterApplied()
    if self.gameFilesChecking then
        local state = FafGameFiles_UpdateState()
        if state.state == 'working' then
            return
        end
        self.gameFilesChecking = false
        self.nextGameFilesCheck = GetSystemTimeSeconds() + kRecheckSeconds
        if state.state ~= 'ready' then
            -- A download that broke off (the network dropped) goes again soon; what it finished stays staged.
            self.nextGameFilesCheck = GetSystemTimeSeconds() + kFailedRecheckSeconds
            LOG('LAUNCHER: game files: the check failed: ' .. tostring(state.message))
            self:ResumeMatch(tostring(state.message))
            return
        end
        SetFrontEndValue(CheckedKey(), GetSystemTimeSeconds())
        local staged = StagedGameVersion()
        if staged and self.stagedGameVersion ~= staged then
            self.stagedGameVersion = staged
            LOG('LAUNCHER: game files: FAF game version ' .. staged .. ' downloaded; it goes into place without a restart')
        end
        self:ResumeMatch(nil)
        return
    end
    -- A staged update goes into place once the player loses nothing by it (tried again while it can't).
    if self.stagedGameVersion then
        if (not self.applyRetryAt or GetSystemTimeSeconds() >= self.applyRetryAt) and self:SafeToRebuild() then
            self:ApplyGameFiles(nil)
        end
        return
    end
    if self.nextGameFilesCheck and GetSystemTimeSeconds() < self.nextGameFilesCheck then
        return
    end
    local status = rawget(_G, 'FafOnline_Status') and FafOnline_Status() or {}
    if status.signIn ~= 'signedin' then
        return
    end
    -- An update staged before this launcher was built (an earlier one, or the battle ended for it): no new check.
    local staged = StagedGameVersion()
    if staged then
        self.stagedGameVersion = staged
        return
    end
    -- A check an earlier launcher started (the front end was built again over the battle meanwhile): this one
    -- follows it.
    if FafGameFiles_UpdateState().state == 'working' then
        self.gameFilesChecking = true
        return
    end
    local started, why = FafGameFiles_Update()
    if started then
        self.gameFilesChecking = true
    else
        -- On a replay's own files, or a start without FAF's init file: nothing to keep current this session.
        LOG('LAUNCHER: game files: no check: ' .. tostring(why))
        self.nextGameFilesCheck = GetSystemTimeSeconds() + 1e9
    end
end

--- Whether the front end can be built again now without taking anything from the player: no dialog or screen of the
--- launcher open, no FAF match being prepared or played, no matchmaker search, no host or join waiting for the lobby.
function Updates:SafeToRebuild()
    local launcher = self.launcher
    if not launcher or launcher:Busy() or launcher.resume then
        return false
    end
    -- Options that are changed and not applied yet would be lost.
    local options = launcher.page == 'options' and launcher.optionsView
    if options and options.pending and options:Changed() > 0 then
        return false
    end
    -- The battle loading (or its load flag still up on the front end it just left to): once it runs, or is gone.
    if Battle.Loading and Battle.Loading() and not Battle.InBattle() then
        return false
    end
    local status = rawget(_G, 'FafOnline_Status') and FafOnline_Status() or {}
    if status.match == 'preparing' or status.match == 'running' then
        return false
    end
    local queues = rawget(_G, 'FafOnline_Queues') and FafOnline_Queues() or {}
    return queues.state ~= 'searching' and queues.state ~= 'found'
end

--- Puts FAF's staged game files into place now, with no restart: the engine moves them over the mounted ones and
--- mounts them again (FafGameFiles_ApplyNow), and the front end is built again on them. The battle behind the
--- launcher is a game, so it ends first and this runs again on the front end it leaves to (battle.lua Leave).
--- `after` = { method, args }: a launcher action that waited for the update (hosting, joining), run on the new front
--- end. False with why when it couldn't (a file another program holds: nothing changed, and it is tried again).
function Updates:ApplyGameFiles(after)
    if not rawget(_G, 'FafGameFiles_ApplyNow') then
        return false, 'this engine puts new game files in place at its next start'
    end
    -- Nothing staged (any more: an earlier launcher put it in place, or a new check runs): what waited goes on.
    local version = StagedGameVersion()
    if not version then
        self.stagedGameVersion = nil
        self:RunAfter(after, 0)
        return true, 'nothing staged'
    end
    if self.leavingBattle then
        return true -- the battle ends for it already; the front end it leaves to applies it
    end
    if Battle.Leave('ApplyGameFiles', { after }) then
        self.leavingBattle = true
        return true
    end
    local ok, why = FafGameFiles_ApplyNow()
    if not ok then
        self.applyRetryAt = GetSystemTimeSeconds() + kApplyRetrySeconds
        -- A game running or a check downloading passes by itself: tried again without a word. A file in use is said.
        local passing = why == 'a game is running' or why == 'a check is still downloading' or
            why == 'nothing was staged'
        if not passing and not self.applyRefusedShown then
            self.applyRefusedShown = true
            WARN('LAUNCHER: game files: FAF game version ' .. tostring(version) .. ' not in place yet: ' .. tostring(why))
            if not after then -- else the game that waits for it says why it doesn't start
                self:Notify(T('FAF game version %s not installed yet', tostring(version)),
                    T("A game file is in use (another game or FAF's client). It installs once that closes."), nil)
            end
        end
        return false, why
    end
    LOG('LAUNCHER: game files: FAF game version ' .. tostring(version) .. ' in place; the front end is built again')
    SetFrontEndData(kAppliedKey, { version = version, after = after })
    self.stagedGameVersion = nil
    ForkThread(function()
        WaitSeconds(0.3) -- the disk watcher marks the Lua modules read from the changed files for reload first
        EngineStartFrontEndUI()
    end)
    return true
end

--- Runs `after` = { method, args }, a launcher action that waited for the game files, in its own thread after `delay`
--- seconds. Its caller is gone by then, so a refusal it returns (false, why) shows as a notice.
function Updates:RunAfter(after, delay)
    local launcher = self.launcher
    if type(after) ~= 'table' or not after.method or not launcher or not launcher[after.method] then
        return
    end
    local updates = self
    ForkThread(function()
        if delay and delay > 0 then
            WaitSeconds(delay)
        end
        local ok, why = launcher[after.method](launcher, unpack(after.args or {}))
        if ok == false and why then
            WARN('LAUNCHER: ' .. after.method .. ' after the game files check: ' .. tostring(why))
            updates:Notify(T('Game not started'), tostring(why), nil)
        end
    end)
end

--- Why this build stays out of games with other players on the game files it runs, or nil when it may play: FAF's
--- game version (/lua/version.lua) is newer than the newest whose engine patches it carries
--- (GetEngineInfo().LatestGameVersion). Those players' exe has patches this one lacks, so the game would desync.
function Updates:VersionBlock()
    local ok, info = pcall(function() return GetEngineInfo() end)
    local latest = ok and info and tonumber(info.LatestGameVersion) or 0
    local faf = FafGameVersion()
    if latest <= 0 or not faf or faf <= latest then
        return nil
    end
    local why = T('FAF plays game version %s, and this build supports game versions up to %s. A game with players ' ..
        'on %s would go out of sync, so hosting, joining and matchmaking wait for an update of this game that ' ..
        'supports it.', faf, latest, faf)
    if self.armed == 'exit' and self.staging then
        why = why .. ' ' .. T('%s is downloaded: restart the game to install it.', tostring(self.staging))
    end
    return why
end

--- Whether the last check of FAF's game files finished within kMatchCheckSeconds.
function Updates:GameFilesFresh()
    local at = FrontEndValue(CheckedKey())
    return type(at) == 'number' and GetSystemTimeSeconds() - at <= kMatchCheckSeconds
end

--- Starts a check of FAF's game files for a host, join or search (or follows the one running), and keeps `after` to
--- run once it is done. False when no check can run here (a replay's own files, a start without FAF's init file).
function Updates:CheckBeforeMatch(after)
    if not rawget(_G, 'FafGameFiles_Update') then
        return false
    end
    if not self.gameFilesChecking then
        if FafGameFiles_UpdateState().state ~= 'working' then
            local started, why = FafGameFiles_Update()
            if not started and why ~= 'a check runs already' then
                LOG('LAUNCHER: game files: no check before the game: ' .. tostring(why))
                return false
            end
        end
        self.gameFilesChecking = true
    end
    if not self.matchWaiting then
        self:Notify(T("Checking FAF's game files"), T('The game goes on once they are current.'), nil)
    end
    self.matchWaiting = { after = after }
    LOG('LAUNCHER: game files: checking against FAF\'s latest before ' .. tostring(after and after.method or 'the game'))
    return true
end

--- The check a host, join or search waited for is done: `failure` is why it failed, else nil. On new files staged,
--- they go into place and the action runs on the front end built on them (ApplyGameFiles); else it runs now, and
--- BeforeMatch lets it through, or says why not.
function Updates:ResumeMatch(failure)
    local waiting = self.matchWaiting
    if not waiting then
        return
    end
    self.matchWaiting = nil
    if failure then
        WARN('LAUNCHER: game files: the check before the game failed: ' .. failure)
        self:Notify(T('Game not started'), T("FAF's game files could not be checked (%s). Try again in a moment.",
            failure), nil)
        return
    end
    if self.stagedGameVersion then
        local applied, why = self:ApplyGameFiles(waiting.after)
        if not applied then
            self:Notify(T('Game not started'), T("FAF game version %s is downloaded but can't be installed yet " ..
                "(%s): close the other game or FAF's client, then try again.", tostring(self.stagedGameVersion),
                tostring(why)), nil)
        end
        return
    end
    self:RunAfter(waiting.after, 0)
end

--- Before the player hosts, joins or searches, as a game on other game files than the other players' is another game
--- version: FAF's staged game files go into place first; game files not checked against FAF's latest in the last
--- kMatchCheckSeconds are checked first; and a game version newer than this build supports stops it (VersionBlock).
--- `after` = { method, args } is the launcher action to run once the files are current. Returns 'go' (go on now),
--- 'later' (`after`, if any, runs once the files are in or checked: nothing more to do now), or nil and why not.
function Updates:BeforeMatch(after)
    local staged = self.stagedGameVersion
    if staged then
        local applied, why = self:ApplyGameFiles(after)
        if not applied then
            return nil, T("FAF game version %s is downloaded but can't be installed yet (%s): close the other " ..
                "game or FAF's client, then try again.", tostring(staged), tostring(why))
        end
        if why ~= 'nothing staged' or after then
            return 'later' -- with `after`, ApplyGameFiles runs it already
        end
    end
    if (self.gameFilesChecking or not self:GameFilesFresh()) and self:CheckBeforeMatch(after) then
        return 'later'
    end
    local blocked = self:VersionBlock()
    if blocked then
        LOG('LAUNCHER: updates: no game with other players: ' .. blocked)
        return nil, blocked
    end
    return 'go'
end

--- On the front end built again after ApplyGameFiles: says the version is in, and runs what waited for it. Once.
function Updates:AfterApplied()
    local ok, applied = pcall(GetFrontEndData, kAppliedKey)
    if not ok or type(applied) ~= 'table' then
        return
    end
    SetFrontEndData(kAppliedKey, false)
    LOG('LAUNCHER: game files: FAF game version ' .. tostring(applied.version) .. ' installed without a restart')
    self:Notify(T('FAF game version %s installed', tostring(applied.version)), T('No restart was needed.'), nil)
    self:RunAfter(applied.after, 0.2)
end

function Updates:Poll()
    self:PollGameFiles()
    if not self.job then
        self:PollStaging()
        if self.nextCheck and GetSystemTimeSeconds() >= self.nextCheck then
            self:Check()
        end
        return
    end
    local state = FafLibrary_Job(self.job)
    if state and state.state == 'working' then
        return
    end
    self.job = nil
    self.nextCheck = GetSystemTimeSeconds() + kRecheckSeconds
    if not state or state.state ~= 'done' then
        self.failure = state and state.message or T("GitHub didn't answer")
        LOG('LAUNCHER: updates: the release list didn\'t load: ' .. tostring(self.failure))
        return
    end
    self.releases = state.data or {}
    local running = self:Running()
    self.newer = Newer(self.releases, running)
    LOG('LAUNCHER: updates: running ' .. running .. ', ' .. table.getn(self.releases) .. ' releases, ' ..
        table.getn(self.newer) .. ' newer' .. (self.newer[1] and (', newest ' .. self.newer[1].tag_name) or ''))
    if self.newer[1] then
        self:Offer(self.newer[1])
    end
    -- The running release's notes once, after an update: the version differs from the one last seen.
    local mine = Parse(running)
    local seen = Parse(Prefs.GetFromCurrentProfile(kSeenKey) or '')
    if mine and mine.exact and seen and Compare(mine, seen) > 0 then
        for _, release in self.releases do
            if release.tag_name == running then
                self:Open({ release }, T("What's new in %s", running))
                break
            end
        end
    end
    if mine and mine.exact and (not seen or Compare(mine, seen) > 0) then
        Prefs.SetToCurrentProfile(kSeenKey, running)
    end
end

--- Where the player gets `release`, and whether that is the file itself: on a phone its app, where it carries one, else
--- its page.
function Updates:DownloadAddress(release)
    for _, asset in self.app and release.assets or {} do
        if string.sub(asset.name or '', -string.len(self.app)) == self.app and asset.browser_download_url then
            return asset.browser_download_url, true
        end
    end
    return release.html_url, false
end

--- "What's new": the notes of `list` (the newer releases by default), newest first, with their download pages.
function Updates:Open(list, heading)
    list = list or self.newer or {}
    if self.dialog then
        self.dialog:Destroy()
        self.dialog = nil
    end
    local launcher = self.launcher
    local running = self:Running()
    local newest = list[1]
    local address, file
    if newest then
        address, file = self:DownloadAddress(newest)
    end
    local hintText = T('Install it the way you installed this build; your settings stay.')
    if self.armed == 'exit' then
        hintText = T('%s is downloaded: it installs when you close the game.', tostring(self.staging)) .. (self.fit or '')
    elseif self.staging and self.stageState and self.stageState.state == 'working' then
        local total = self.stageState.total or 0
        hintText = total > 0 and T('Downloading %s (%d %%); it installs when you close the game.', tostring(self.staging),
            math.floor(100 * (self.stageState.received or 0) / total)) or
            T('Downloading %s; it installs when you close the game.', tostring(self.staging))
    elseif self.stageFailure then
        hintText = T('The update failed (%s); install it the way you installed this build.', tostring(self.stageFailure))
    elseif self.app then
        hintText = T("Open the browser's download to install it over this one; your settings stay.")
    elseif self.autoWhy then
        hintText = self.autoWhy .. ' ' .. T('Install it the way you installed this build; your settings stay.')
    end
    local cover, dialog = UI.Dialog(launcher.root, { width = 820, height = Widgets.DialogHeight(640), children = {
        { 'title', id = 'title', text = heading or T("What's new"), size = 18, color = C.text, at = { left = 26, top = 22 } },
        { 'label', id = 'note', style = 'muted', at = { alignLeft = 'title', below = { 'title', 8 } },
            text = newest and heading == nil and T('You run %s; %s is out.', running, newest.tag_name) or
                T('You run %s.', running) },
        { 'button', label = '', kind = 'ghost', icon = 'close', width = 40, at = { right = 16, top = 16 },
            onClick = function() self:Close() end },
        { 'button', id = 'download', label = file and T('Download') or T('Download page'), kind = 'primary',
            icon = 'download', width = 200, at = { right = 26, bottom = 20 }, onClick = function()
                if address then
                    LOG('LAUNCHER: updates: opening ' .. address)
                    OpenURL(address)
                end
            end },
        { 'button', id = 'later', label = heading and T('Close') or T('Later'), kind = 'secondary', width = 120,
            at = { bottom = 20 }, onClick = function() self:Close() end },
        { 'label', id = 'hint', text = hintText, size = 12, color = C.subtle,
            at = { alignLeft = 'title', centerYOn = 'later' } },
        { 'document', id = 'document', at = { alignLeft = 'title', right = 16, below = { 'note', 16 }, bottomAbove = { 'later', 14 } } },
    } })
    self.dialog = cover
    cover.Close = function() self:Close() end
    local panel = cover.panel
    local nodes = dialog.nodes
    local download, later, document = nodes.download, nodes.later, nodes.document
    Theme.SetVisible(download, address ~= nil and heading == nil)
    -- Next to Download, or at the edge when there is none.
    later.Right:Set(function() return (download:IsHidden() and panel.Right() - Scale(26)) or (download.Left() - Scale(10)) end)
    Theme.SetVisible(nodes.hint, heading == nil)
    local blocks = {}
    for _, release in list do
        local when = rawget(_G, 'FafLibrary_LocalTime') and release.published_at and
            FafLibrary_LocalTime(release.published_at) or release.published_at or ''
        table.insert(blocks, { style = 'h1', text = release.tag_name .. '   ' .. string.sub(tostring(when), 1, 10) })
        for _, block in Blocks(release.body) do
            table.insert(blocks, block)
        end
        table.insert(blocks, { style = 'gap', text = '' })
    end
    if not list[1] then
        blocks = { { style = 'text', text = T('You run the newest release.') } }
    end
    document:SetBlocks(blocks)
    self.shownBlocks = table.getn(blocks)
    LOG('LAUNCHER: updates: what\'s new open, ' .. table.getn(list) .. ' releases, ' .. self.shownBlocks .. ' blocks')
end

function Updates:Close()
    if self.dialog then
        self.dialog:Destroy()
        self.dialog = nil
    end
end

--- Once a start: what the last install by setup came to, and FAF's game version against what this build was tested on.
local startChecked = false

function Updates:StartChecks()
    if startChecked then
        return
    end
    startChecked = true
    if rawget(_G, 'ScfaUpdate_LastResult') then
        local result = ScfaUpdate_LastResult()
        if result and not result.ok then
            self:Notify(T('The update to %s failed', tostring(result.tag)),
                tostring(result.message) .. '. ' .. T('The game you run is as it was.'), function() self:Open() end)
        end
    end
    -- On a replay's own game files the version is the replay's, on purpose.
    if rawget(_G, 'FafOnline_ReturnInit') and FafOnline_ReturnInit() then
        return
    end
    local ok, info = pcall(function() return GetEngineInfo() end)
    local faf = FafGameVersion()
    local note = ok and VersionNote(info, faf)
    if note then
        LOG('LAUNCHER: updates: ' .. note)
        -- As a notice once per FAF game version and build: the same one each start would only be noise.
        local key = tostring(faf) .. ' ' .. tostring(info and info.Version)
        if Prefs.GetFromCurrentProfile('scfa_version_note') ~= key then
            Prefs.SetToCurrentProfile('scfa_version_note', key)
            self:Notify(T('Game version %s not tested', tostring(faf)), note, function() self:Open() end)
        end
    end
end

function Create(launcher)
    local updates = setmetatable({ launcher = launcher }, Updates)
    updates:StartChecks()
    updates:Check()
    return updates
end
