// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
// The launcher's Create game dialog and its background battle, without a renderer or a real game server.

#include <fstream>
#include <iterator>
#include <string>
#include <gtest/gtest.h>

#include "LuaTestSupport.h"

namespace
{
  class LuaLauncherHost : public scfa_lua_tests::LuaFixture
  {
  protected:
    void SetUp() override
    {
      LoadLauncherLang();
      Run(R"(
        function noop() end
        LOG, ConExecute, FafOnline_RequestServerGame = noop, noop, noop
        data = {}
        function GetFrontEndData(key) return data[key] end
        function SetFrontEndData(key, value) data[key] = value end
        function SessionIsActive() return session ~= nil end
        function SessionGetScenarioInfo() return { Options = { ScfaMenuBattle = session == 'menu' } } end
        exits, calls = 0, 0
        function ExitGame() exits = exits + 1 end
        function FafOnline_Status() return { serverCount = 1, login = 'Player', loadedMod = 'faf' } end
        function FafOnline_HostServerGame(request)
          calls = calls + 1
          if SessionIsActive() then return false, 'a game is already running' end
          if refusal then return false, refusal end
          hosted = request
          return true
        end

        scenario = '/maps/setons_clutch/setons_clutch_scenario.lua'
        function DiskFindFiles() return { scenario } end
        local edge = { Set = noop }
        local function Control()
          return { Left = edge, Right = edge, Top = edge, Bottom = edge, Width = edge, Height = edge,
                   SetLabel = noop, SetMap = noop, Paint = noop, Quiet = noop, Destroy = noop }
        end
        local theme = { Colors = {}, Low = function() return false end, Scale = function(n) return n end,
          SetVisible = noop, SetColor = noop,
          SetText = noop, Title = Control, Text = Control, Caption = Control, Cell = Control, Panel = Control,
          Tip = Control, Checkbox = Control, Paragraph = function()
            return { Left = edge, Right = edge, Top = edge, SetText = function(self, text) inlineError = text end }
          end }
        function theme.TextField(parent, width, hint)
          local field = Control()
          local text = hint == 'None: anyone signed in can join' and '1234' or ''
          field.edit = { SetText = function(self, value) text = value end, GetText = function() return text end }
          field.Refresh, field.OnChange = noop, noop
          return field
        end
        function theme.Button(parent, name, click) local c = Control() c.onClick = click return c end
        function theme.Choice(parent, name, width, pick) local c = Control() c.onPick = pick return c end
        local widgets = { FrameUnits = function() return 1280, 720 end, MapPicture = noop, LocalScenario = noop,
          Modal = function() return { panel = Control(), Destroy = noop } end,
          Message = function(root, title, text) message = text end }
        function widgets.VirtualList()
          local list = Control()
          function list:SetItems(items) self.items = items end
          function list:Selected() return self.items[1] end
          function list:IndexOf() return 1 end
          list.ScrollSetTop = noop
          return list
        end
        function import(path)
          if path == '/scfa/modules/lua/ui/launcher/lang.lua' then return launcherLang end
          if path == '/scfa/modules/lua/ui/launcher/battle.lua' then return battle end
          if path == '/scfa/modules/lua/ui/launcher/switchmod.lua' then return switchMod end
          if path == '/scfa/modules/lua/ui/launcher/theme.lua' then return theme end
          if path == '/scfa/modules/lua/ui/launcher/look.lua' then
            return { Platform = function() return android and 'android' or 'windows' end } end
          if path == '/scfa/modules/lua/ui/launcher/widgets.lua' then return widgets end
          if path == '/scfa/modules/lua/ui/launcher/gamecards.lua' then
            return { FeaturedMods = {}, ModName = function(mod) return mod end,
              ForgetModFiles = function(mod) forgotMod = mod end,
              CanReachMod = function(mod) return mod == 'coop' or not android end,
              SearchFirst = function(status)
                return status.matchmaking == 'searching' and 'stop the search first' or nil end } end
          -- The dialog's fixed parts are built from layout specs: fields through the theme's stand-in, so the join
          -- code still gets its text, and everything else as a plain control.
          if path == '/scfa/modules/lua/ui/core/ui.lua' then return { Build = function(parent, specs)
            local built = {}
            for _, spec in specs do
              if spec.id then
                built[spec.id] = spec[1] == 'field' and theme.TextField(parent, spec.width, spec.hint) or Control()
              end
            end
            return built
          end } end
          if path == '/lua/maui/layouthelpers.lua' then return { AtLeftTopIn = noop, AtRightTopIn = noop,
            AtTopIn = noop, AtRightIn = noop, AtBottomIn = noop } end
          if path == '/lua/user/prefs.lua' then return { GetFromCurrentProfile = function() return nil end, SetToCurrentProfile = noop } end
          if path == '/lua/ui/uimain.lua' then return { SetEscapeHandler = noop } end
          if path == '/lua/ui/maputil.lua' then return { LoadScenario = function()
            return { Configurations = { standard = { teams = { { armies = { 1, 2, 3, 4 } } } } } }
          end } end
          return {}
        end
      )");
      std::ifstream battle(SCFA_LAUNCHER_LUA_DIR "/battle.lua", std::ios::binary);
      std::ifstream launcher(SCFA_LAUNCHER_LUA_DIR "/launcher.lua", std::ios::binary);
      std::ifstream switchMod(SCFA_LAUNCHER_LUA_DIR "/switchmod.lua", std::ios::binary);
      ASSERT_TRUE(battle.good() && launcher.good() && switchMod.good());
      Run(std::string(std::istreambuf_iterator<char>(switchMod), {}) + R"(
        switchMod = { ModForMaps = ModForMaps, Possible = Possible, Switch = Switch, TakeAction = TakeAction })");
      Run(std::string(std::istreambuf_iterator<char>(battle), {}) + R"(
        battle = { Leave = Leave, TakePending = TakePending, Loading = Loading, InBattle = InBattle }
        function StartLoading() loading = true end
      )");
      Run(std::string(std::istreambuf_iterator<char>(launcher), {}) + R"(
        function CreateOnPC()
          current = setmetatable({ page = 'online', Refresh = noop }, Launcher)
          local dialog = OpenHostDialog(current)
          for _, choice in dialog.whereChoices do
            if choice.value == 'own' then choice.onPick(choice) end
          end
          assert(dialog.PickMap('setons_clutch'))
          dialog.SetPlayers(3)
          dialog.createButton.onClick()
        end
        function NewLauncher(fields) return setmetatable(fields, Launcher) end
        function SetCurrent(launcher) current = launcher end
        function Current() return current end
        function Resume()
          session = nil
          local action = Battle.TakePending()
          if action then setmetatable({ Refresh = noop }, Launcher):ResumeAfterBattle(action) end
        end
      )");
    }
  };

  TEST_F(
    LuaLauncherHost,
    StartingAgainOnAnotherModLeavesTheScreenUntilTheCallerIsDone
  )
  {
    // The dialog or page that asked goes on after it, and repaints controls of the launcher's screen.
    Run(R"(
      threads, quits = {}, 0
      function ForkThread(run) table.insert(threads, run) end
      function ExitApplication() quits = quits + 1 end
      function FafOnline_RestartOn(mod, action) restarted = mod .. ' ' .. action.kind return true end
      root = { Destroy = function(self) self.gone = true end }
      launcher = NewLauncher({ page = 'online', root = root, StopSounds = noop })
      assert(launcher:HostRequest({ map = 'scmp_009', mod = 'coop' }))
      assert(restarted == 'coop host')
    )");
    EXPECT_TRUE(Bool("return root.gone == nil"));
    EXPECT_EQ(Num("return quits"), 0.0);
    Run("for _, run in threads do run() end");
    EXPECT_TRUE(Bool("return root.gone == true"));
    EXPECT_EQ(Num("return quits"), 1.0);
  }

  // On co-op's files a skirmish map has no start positions: after a co-op game was joined, the lobby had two closed
  // slots.
  TEST_F(
    LuaLauncherHost,
    ASkirmishLeavesTheFilesOfCoopFirst
  )
  {
    Run(R"(
      ForkThread = noop
      function FafOnline_Status() return { loadedMod = loaded } end
      function FafOnline_RestartOn(mod, action)
        if refusal then return false, refusal end
        restarts, asked = restarts + 1, action
        return mod == 'faf'
      end
      function On(mod)
        loaded, restarts, opened, page = mod, 0, 0, nil
        launcher = NewLauncher({ page = 'online', StopSounds = noop,
          TutorialPrompt = function(self, go) go() end,
          OpenScreen = function(self, name) assert(name == 'Skirmish') opened = opened + 1 end,
          ShowPage = function(self, name) page = name end })
        return launcher
      end)");
    for (const char* const mod : {"coop", "tutorials"}) {
      Run("On('" + std::string(mod) + "'):Skirmish()");
      EXPECT_EQ(Num("return restarts"), 1.0) << mod;
      EXPECT_EQ(Num("return opened"), 0.0) << mod;
    }
    // The new start goes on with it, on the page it was asked for on, without a sign-in to FAF. A join waits for one.
    Run(R"(
      function GetSystemTimeSeconds() return 10 end
      On('faf')
      launcher.resume, launcher.resumeSince = asked, 0
      launcher:ResumeWithoutLobby())");
    EXPECT_EQ(Num("return opened"), 1.0);
    EXPECT_EQ(Num("return restarts"), 0.0);
    EXPECT_EQ(Str("return page"), "online");
    Run(R"(
      launcher.resume = { kind = 'join' }
      launcher:ResumeWithoutLobby())");
    EXPECT_EQ(Str("return launcher.resume.kind"), "join");
    // Any other featured mod keeps its skirmish, and so does co-op when the game can't start again.
    Run("On('nomads'):Skirmish()");
    EXPECT_EQ(Num("return opened + restarts * 10"), 1.0);
    Run("refusal = 'a match is running' On('coop'):Skirmish()");
    EXPECT_EQ(Num("return opened + restarts * 10"), 1.0);
  }

  // The player is signed in already when the menus come up on the other files, so a page asks while it is built: what
  // was asked for waits until they stand.
  TEST_F(
    LuaLauncherHost,
    WhatWasAskedForWaitsUntilTheMenusStand
  )
  {
    Run(R"(
      function GetSystemTimeSeconds() return 10 end
      launcher = NewLauncher({ page = 'online', resume = { kind = 'coopsolo', map = 'm' }, resumeSince = 0,
        resumeHeld = true, PlayCoopAlone = function(self, map) played = map return true end })
      launcher:Resume({ lobby = 'signedin' }))");
    EXPECT_TRUE(Bool("return played == nil and launcher.resume ~= false"));
    Run("launcher.resumeHeld = false launcher:ResumeWithoutLobby()");
    EXPECT_EQ(Str("return played"), "m");
  }

  // The files of the mod it went to are checked before the game is created, as the check before was for the others.
  TEST_F(
    LuaLauncherHost,
    AGameOnAnotherModsFilesIsHostedOnceTheyAreChecked
  )
  {
    Run(R"(
      function GetSystemTimeSeconds() return 10 end
      function FafOnline_Host(request) hosts = (hosts or 0) + 1 hosted = request return true end
      function On(answer, why)
        launcher = NewLauncher({ page = 'online', resume = { kind = 'host', map = 'm', mod = 'coop' }, resumeSince = 0,
          updates = { BeforeMatch = function(self, after) kept = after return answer, why end } })
        launcher:Resume({ lobby = 'signedin' })
      end
      On('later'))");
    EXPECT_TRUE(Bool("return hosts == nil and launcher.lastError == nil"));
    EXPECT_TRUE(Bool("return kept.method == 'HostRequest' and kept.args[1].map == 'm' and kept.args[1].kind == nil"));
    Run("On(nil, 'too new')");
    EXPECT_TRUE(Bool("return hosts == nil and string.find(launcher.lastError, 'too new') ~= nil"));
    Run("On('go')");
    EXPECT_TRUE(Bool("return hosts == 1 and hosted.mod == 'coop'"));
  }

  // A change of files ends the menu battle first, and the page that asked for it goes with that.
  TEST_F(
    LuaLauncherHost,
    WhatIsRefusedAfterTheMenuBattleIsSaid
  )
  {
    Run(R"(
      WARN, ForkThread = noop, noop
      function FafOnline_SwitchTo() return false, 'a search for a match is running' end
      function FafOnline_RestartOn() return refusal == nil, refusal end
      function FafOnline_FeaturedModFiles() return missing == nil, missing end
      local real = import
      function import(path)
        if path == '/scfa/modules/lua/ui/launcher/updates.lua' then
          return { StagedGameVersion = function() return 3842 end }
        end
        return real(path)
      end
      function Mission()
        session = 'menu'
        started, why = NewLauncher({ page = 'coop' }):PlayCoopAlone('scca_coop_e01')
      end
      function After()
        session, said = nil, nil
        NewLauncher({ page = 'coop', root = { Destroy = noop }, StopSounds = noop,
          updates = { ApplyGameFiles = function() return false, 'lua.nx2 is in use' end },
          notify = { Add = function(self, kind, title, text) said = text end } }):ResumeAfterBattle(battle.TakePending())
      end
      refusal = 'a search for a match is running'
      Mission()
      After())");
    EXPECT_TRUE(Bool("return started == true and exits == 1"));
    EXPECT_TRUE(Bool("return said ~= nil and string.find(said, refusal) ~= nil"));
    Run("refusal = nil Mission() After()");
    EXPECT_TRUE(Bool("return started == true and exits == 2 and said == nil"));
    // Files that aren't there are known before: the battle goes on, and the page itself says it.
    Run("missing = 'not on this computer' Mission()");
    EXPECT_TRUE(Bool("return started == false and exits == 2 and string.find(why, missing) ~= nil"));
    EXPECT_TRUE(Bool("return battle.TakePending() == nil"));
    // Nor does it end for a mission during a search. The way to the usual files, which matches play on, stays open.
    Run(R"(
      missing = nil
      function FafOnline_Status() return { loadedMod = 'faf', matchmaking = 'searching' } end
      Mission())");
    EXPECT_TRUE(Bool("return started == false and why == 'stop the search first' and exits == 2"));
    Run(R"(
      session = nil
      assert(NewLauncher({ page = 'coop', root = { Destroy = noop }, StopSounds = noop }):RestartOn('faf',
        { kind = 'search' })))");
    // For anything but the search itself, only the way in place is open: a new start would end the search.
    Run("restarted, first = NewLauncher({ page = 'coop' }):RestartOn('faf', { kind = 'campaign' })");
    EXPECT_TRUE(Bool("return restarted == false and first == 'stop the search first'"));
    // An update of FAF's files is tried again by itself: only a game that waited for it is lost.
    Run("session = 'menu' battle.Leave('ApplyGameFiles', {}) After()");
    EXPECT_TRUE(Bool("return exits == 3 and said == nil"));
    Run("session = 'menu' battle.Leave('ApplyGameFiles', { { method = 'HostRequest', args = {} } }) After()");
    EXPECT_TRUE(Bool("return exits == 4 and string.find(said, '3842') ~= nil and string.find(said, 'in use') ~= nil"));
  }

  // FAF's lobby takes no game from a player who searches: the page that asked says so, and the menu battle goes on.
  TEST_F(
    LuaLauncherHost,
    NoGameIsHostedDuringASearch
  )
  {
    Run(R"(
      hosts, state = 0, 'searching'
      function FafOnline_Status() return { loadedMod = 'faf', matchmaking = state } end
      function FafOnline_Host() hosts = hosts + 1 return true end
      session = 'menu'
      hosted, why = NewLauncher({ page = 'online' }):HostRequest({ map = 'm', mod = 'faf' }))");
    EXPECT_TRUE(Bool("return hosted == false and why == 'stop the search first' and hosts == 0"));
    EXPECT_TRUE(Bool("return battle.TakePending() == nil"));
    Run(
      "state, session = 'idle', nil hosted = NewLauncher({ page = 'online' }):HostRequest({ map = 'm', mod = 'faf' })"
    );
    EXPECT_TRUE(Bool("return hosted == true and hosts == 1"));
  }

  // The files of a replay's version came, but a search began meanwhile: the next Watch still plays it on them.
  TEST_F(
    LuaLauncherHost,
    ASearchDuringADownloadKeepsAReplaysOwnFiles
  )
  {
    Run(
      R"(
      WARN, LOG, ForkThread, played = noop, noop, function(run) run() end, 0
      local real = import
      function import(path)
        if path == '/scfa/modules/lua/ui/launcher/updates.lua' then
          return { FafGameVersion = function() return 3842 end }
        end
        return real(path)
      end
      function FafOnline_Status() return { signIn = 'signedin', matchmaking = 'searching' } end
      function GetSystemTimeSeconds() return 10 end
      function FafLibrary_PrepareReplay(path) return true, path end
      function FafGameFiles_Prepare() return true end
      function FafGameFiles_State() return { state = 'ready', result = 'init' } end
      function FafOnline_PlayReplayOn() played = played + 1 return false, 'no' end
      watcher = NewLauncher({ ownFilesTried = {} })
      watcher:WatchOnOwnFiles('r', { mod = 'faf', version = 3800, loadedMod = 'faf' }, function(text) said = text end))"
    );
    EXPECT_TRUE(Bool("return said == 'stop the search first' and played == 0 and watcher.ownFilesTried['r'] == nil"));
    Run(R"(
      function FafOnline_Status() return { signIn = 'signedin', matchmaking = 'idle' } end
      watcher:WatchOnOwnFiles('r', { mod = 'faf', version = 3800, loadedMod = 'faf' }))");
    EXPECT_TRUE(Bool("return played == 1 and watcher.ownFilesTried['r'] == true"));
  }

  // FAF's matchmaker makes its matches on FAF's usual files alone: a match found on others ended for everybody in it.
  TEST_F(
    LuaLauncherHost,
    ASearchForAMatchGoesToTheUsualFilesFirst
  )
  {
    std::ifstream matchPage(SCFA_LAUNCHER_LUA_DIR "/matchpage.lua", std::ios::binary);
    ASSERT_TRUE(matchPage.good());
    Run(R"(
      -- A screen that takes everything: only what a press on Search does counts here.
      local function Any()
        return setmetatable({}, { __call = Any,
          __index = function(self, key) local value = Any() rawset(self, key, value) return value end })
      end
      local real = import
      function import(path)
        if path == '/scfa/modules/lua/ui/launcher/lang.lua' then return launcherLang end
        if path == '/lua/user/prefs.lua' then return real(path) end
        return Any()
      end)");
    Run(std::string(std::istreambuf_iterator<char>(matchPage), {}) + R"(
      function FafOnline_Status() return { loadedMod = loaded } end
      function FafOnline_Queues() return { queues = {} } end
      function FafOnline_Party() return { members = members, invites = {} } end
      function FafOnline_SetFactions() return true end
      function FafOnline_FeaturedModFiles(mod) return missing == nil, missing end
      function FafOnline_Search(name, on) searched = name .. ' ' .. tostring(on) return true end
      function FafOnline_RestartOn(mod, action)
        if refusal then return false, refusal end
        asked, askedMod = action, mod
        return true
      end
      ForkThread = noop
      function Press(mod, searching, updates)
        loaded, asked, askedMod, searched = mod, nil, nil, nil
        view = Build(NewLauncher({ page = 'matchmaking', updates = updates }), {})
        view.Refresh = noop
        view:Toggle({ name = 'tmm2v2', searching = searching })
      end
      members = {}
      Press('faf'))");
    EXPECT_EQ(Str("return searched"), "tmm2v2 true");
    EXPECT_TRUE(Bool("return asked == nil"));
    for (const char* const mod : {"coop", "tutorials", "fafbeta"}) {
      Run("Press('" + std::string(mod) + "')");
      EXPECT_TRUE(Bool("return searched == nil and askedMod == 'faf' and asked.kind == 'search'")) << mod;
      EXPECT_TRUE(Bool("return asked.queue == 'tmm2v2' and asked.party == false and view.notice == nil")) << mod;
    }
    Run("members = { {}, {} } Press('coop')");
    EXPECT_TRUE(Bool("return asked.party == true"));
    // It can't go there: no search, and the page says why. One that runs can always be stopped.
    Run("refusal = 'a match is running' Press('coop')");
    EXPECT_TRUE(Bool("return searched == nil and string.find(view.notice, 'a match is running') ~= nil"));
    Run("refusal, missing = nil, 'not on this computer' Press('coop')");
    EXPECT_TRUE(Bool("return searched == nil and asked == nil and string.find(view.notice, missing) ~= nil"));
    Run("Press('coop', true)");
    EXPECT_EQ(Str("return searched"), "tmm2v2 false");
    // A check of co-op's files, as after every co-op game, would refuse the change in place: the search waits for it.
    Run(R"(
      missing = nil
      Press('coop', false, { BeforeMatch = function(self, after) kept = after return 'later' end }))");
    EXPECT_TRUE(Bool("return searched == nil and asked == nil and view.notice == nil"));
    EXPECT_TRUE(Bool("return kept.method == 'SearchQueue' and kept.args[1] == 'tmm2v2'"));
  }

  // On the usual files the search goes on, once the lobby has listed its queues; a player who lost the party on the way
  // doesn't search alone.
  TEST_F(
    LuaLauncherHost,
    TheSearchGoesOnOnTheUsualFiles
  )
  {
    Run(R"(
      function GetSystemTimeSeconds() return 10 end
      queues, members = {}, {}
      function FafOnline_Queues() return { queues = queues } end
      function FafOnline_Party() return { members = members } end
      function On(resume)
        shown, searched = nil, nil
        view = { Refresh = noop }
        launcher = NewLauncher({ page = 'online', resume = resume, resumeSince = 0,
          ShowPage = function(self, name) shown = name end, PageView = function() return view end,
          SearchQueue = function(self, name) searched = name end })
        launcher:Resume({ lobby = 'signedin' })
      end
      On({ kind = 'search', queue = 'tmm2v2', party = false }))");
    EXPECT_TRUE(Bool("return shown == nil and launcher.resume ~= false"));
    Run("queues = { { name = 'tmm2v2' } } launcher:Resume({ lobby = 'signedin' })");
    EXPECT_TRUE(Bool("return shown == 'matchmaking' and searched == 'tmm2v2' and launcher.resume == false"));
    Run("On({ kind = 'search', queue = 'tmm2v2', party = true })");
    EXPECT_TRUE(Bool("return shown == 'matchmaking' and searched == nil and view.notice ~= nil"));
    Run("members = { {}, {} } On({ kind = 'search', queue = 'tmm2v2', party = true })");
    EXPECT_TRUE(Bool("return searched == 'tmm2v2' and view.notice == nil"));
    // From any page: the player may look at the queues while the lobby signs in.
    Run(R"(
      function FafOnline_Status() return { loadedMod = 'faf' } end
      launcher = NewLauncher({ page = 'matchmaking', low = false, resume = { kind = 'search' }, TakePendingJoin = noop,
        Resume = function(self, status) resumed = status.loadedMod end })
      launcher:Refresh())");
    EXPECT_EQ(Str("return resumed"), "faf");
    // One that the party's leader started runs already: its page is enough.
    Run("On({ kind = 'search', party = true })");
    EXPECT_TRUE(Bool("return shown == 'matchmaking' and searched == nil and view.notice == nil"));
  }

  // The leader of a party searches for everybody in it, also for a player whose game stands on co-op's files.
  TEST_F(
    LuaLauncherHost,
    TheLeadersSearchBringsAPartyMemberToTheUsualFiles
  )
  {
    Run(R"(
      ForkThread, WARN = noop, noop
      state = 'idle'
      function FafOnline_Status() return { loadedMod = loaded } end
      function FafOnline_Queues() return { state = state, queues = {} } end
      function FafOnline_Party() return { members = { {}, {} } } end
      function FafOnline_FeaturedModFiles() return true end
      function FafOnline_RestartOn(mod, action)
        asks, asked = asks + 1, action
        if refusal then return false, refusal end
        return mod == 'faf'
      end
      function On(mod)
        loaded, asks, stops, asked, shown = mod, 0, 0, nil, nil
        view = { StopAll = function() stops = stops + 1 end }
        launcher = NewLauncher({ page = 'coop', lastStatus = { match = 'idle' },
          ShowPage = function(self, name) shown = name end, PageView = function() return view end })
      end
      On('coop')
      launcher:FollowPartySearch())");
    EXPECT_EQ(Num("return asks"), 0.0);
    // Not while a match still ends or the files are being checked, which refuse it: asked again after that.
    Run("state = 'searching' launcher.lastStatus.match = 'ending' launcher:FollowPartySearch()");
    Run(R"(
      launcher.lastStatus.match, checking = 'idle', 'working'
      function FafGameFiles_UpdateState() return { state = checking } end
      launcher:FollowPartySearch())");
    EXPECT_EQ(Num("return asks + stops"), 0.0);
    // An update that waits for the files it leaves goes into place first.
    Run(R"(
      checking = 'done'
      On('coop')
      launcher.updates = { stagedGameVersion = 'v', ApplyGameFiles = function() applied = true return true end }
      launcher:FollowPartySearch() launcher:FollowPartySearch())");
    EXPECT_TRUE(Bool("return applied == true and asks + stops == 0"));
    Run("On('coop') launcher:FollowPartySearch() launcher:FollowPartySearch()");
    EXPECT_EQ(Num("return asks"), 1.0);
    EXPECT_TRUE(Bool("return asked.kind == 'search' and asked.party == true and asked.queue == nil and stops == 0"));
    Run("On('faf') launcher:FollowPartySearch()");
    EXPECT_EQ(Num("return asks + stops"), 0.0);
    // Where it can't go there, the search ends rather than the match.
    Run("refusal = 'its files are missing' On('coop') launcher:FollowPartySearch() launcher:FollowPartySearch()");
    EXPECT_TRUE(Bool("return asks == 1 and stops == 1 and shown == 'matchmaking'"));
    EXPECT_TRUE(Bool("return string.find(view.notice, 'its files are missing') ~= nil"));
  }

  // Co-op and FAF's usual game change places without a new start: the menus' Lua is made anew on the other files and
  // goes on with what was asked for.
  TEST_F(
    LuaLauncherHost,
    ChangesTheFilesInPlaceWhereItCan
  )
  {
    Run(R"(
      threads, built, texts, loaded = {}, 0, 0, 'faf'
      function ForkThread(run) table.insert(threads, run) end
      function doscript(path) assert(path == '/lua/system/Localization.lua') texts = texts + 1 end
      function DiskForgetFileInfo() forgot = true end
      function EngineStartFrontEndUI() built = built + 1 aliveThen, forgotThen = alive, forgot end
      function ExitApplication() error('the game must not end') end
      function FafOnline_Status() return { loadedMod = loaded } end
      function FafOnline_SwitchTo(mod) if refusal then return false, refusal end loaded = mod return true end
      function FafOnline_RestartOn(mod, action) restarted = mod .. ' ' .. action.kind return true end
      __modules = { lobby = {}, launcher = {} }
      alive = true
      launcher = NewLauncher({ page = 'online', StopSounds = noop })
      SetCurrent({ root = { Destroy = function() alive = false end } })
      assert(launcher:RestartOn('coop', { kind = 'join', uid = 7 })))");
    EXPECT_EQ(Str("return loaded"), "coop");
    // The page that asked still paints itself: its modules go in the next frame.
    EXPECT_EQ(Num("return built"), 0.0);
    EXPECT_TRUE(Bool("return __modules.lobby ~= nil"));
    Run("for _, run in threads do run() end");
    EXPECT_EQ(Num("return built"), 1.0);
    EXPECT_EQ(Num("return texts"), 1.0);
    EXPECT_TRUE(Bool("return next(__modules) == nil and restarted == nil"));
    EXPECT_TRUE(Bool("return forgotThen == true"));
    // The old launcher has ended by then: a thread of its that still waits finds another one, or none, and stops.
    EXPECT_TRUE(Bool("return aliveThen == false and Current() == false and launcher.left == true"));
    // The new menus take the action up, once.
    EXPECT_TRUE(Bool("local a = switchMod.TakeAction() return a.kind == 'join' and a.uid == 7"));
    EXPECT_TRUE(Bool("return switchMod.TakeAction() == nil"));
  }

  TEST_F(
    LuaLauncherHost,
    StartsAgainWhereTheFilesCantChangeInPlace
  )
  {
    Run(R"(
      ForkThread = noop
      function FafOnline_Status() return { loadedMod = 'faf' } end
      function FafOnline_SwitchTo() switches = (switches or 0) + 1 return false, 'a map is loading' end
      function FafOnline_RestartOn(mod, action) restarted = mod .. ' ' .. action.kind return true end
      launcher = NewLauncher({ page = 'online', root = { Destroy = noop }, StopSounds = noop })
      assert(launcher:RestartOn('coop', { kind = 'join' })))");
    EXPECT_EQ(Str("return restarted"), "coop join"); // refused in place
    EXPECT_TRUE(Bool("return switchMod.TakeAction() == nil"));
    // Another mod may hook what the menus' Lua runs only as it is made.
    for (const std::string mod : {"nomads", "tutorials"}) {
      Run("assert(launcher:RestartOn('" + mod + "', { kind = 'join' }))");
      EXPECT_EQ(Str("return restarted"), mod + " join");
    }
    EXPECT_EQ(Num("return switches"), 1.0);
  }

  // After a co-op game the Maps page and the Create game dialog host on FAF's usual files again.
  TEST_F(
    LuaLauncherHost,
    AMapOfThePlayersOwnIsNotHostedOnTheFilesOfCoop
  )
  {
    EXPECT_EQ(Str("return switchMod.ModForMaps({ loadedMod = 'coop' })"), "faf");
    EXPECT_EQ(Str("return switchMod.ModForMaps({ loadedMod = 'tutorials' })"), "faf");
    EXPECT_EQ(Str("return switchMod.ModForMaps({ loadedMod = 'fafbeta' })"), "fafbeta");
    EXPECT_EQ(Str("return switchMod.ModForMaps({ loadedMod = '' })"), "");
  }

  TEST_F(
    LuaLauncherHost,
    EndsTheMenuBattleBeforeHostingOnceWithTheChosenSettings
  )
  {
    Run("session = 'menu' CreateOnPC()");
    EXPECT_EQ(Num("return exits"), 1);
    EXPECT_EQ(Num("return calls"), 0);
    Run("Resume() Resume()");
    EXPECT_EQ(Num("return calls"), 1);
    EXPECT_TRUE(Bool(R"(
      return hosted ~= nil and hosted.map == 'setons_clutch' and hosted.scenario == scenario and
             hosted.name == "Player's game" and hosted.seats == 3 and hosted.code == '1234'
    )"));
  }

  TEST_F(
    LuaLauncherHost,
    AlsoWaitsForALoadingBattleAndReportsALaterRefusal
  )
  {
    Run("StartLoading() CreateOnPC()");
    EXPECT_EQ(Num("return exits"), 1);
    EXPECT_EQ(Num("return calls"), 0);
    Run("refusal = 'port in use' Resume()");
    EXPECT_EQ(Num("return calls"), 1);
    EXPECT_EQ(Str("return message"), "Could not start the server: port in use");
  }

  TEST_F(
    LuaLauncherHost,
    HostsImmediatelyWithoutABattle
  )
  {
    Run("CreateOnPC()");
    EXPECT_EQ(Num("return exits"), 0);
    EXPECT_EQ(Num("return calls"), 1);
    EXPECT_TRUE(Bool("return hosted ~= nil and battle.TakePending() == nil"));
  }

  TEST_F(
    LuaLauncherHost,
    NeverEndsAPlayerGameAndKeepsTheRefusalInTheDialog
  )
  {
    Run("session = 'player' CreateOnPC()");
    EXPECT_EQ(Num("return exits"), 0);
    EXPECT_EQ(Str("return inlineError"), "Could not start the server: a game is already running");
    EXPECT_TRUE(Bool("return hosted == nil and battle.TakePending() == nil"));
  }

  TEST_F(
    LuaLauncherHost,
    MissingFeaturedModFilesDownloadAndSwitchInPlace
  )
  {
    Run(R"(
      threads, installs, switches, forgotMod, loaded, hasFiles = {}, 0, 0, nil, 'faf', false
      ticks, seenMessage = 0, nil
      function ForkThread(run) table.insert(threads, run) end
      function WaitSeconds() seenMessage = launcher and launcher.modInstall and launcher.modInstall.message end
      function FafOnline_Status() return { loadedMod = loaded, signIn = signIn or 'signedin', match = 'idle' } end
      function FafOnline_FeaturedModFiles(mod)
        if hasFiles then return true end
        return false, 'not on this computer'
      end
      function FafGameFiles_InstallMod(mod)
        installs = installs + 1
        fileState = { state = 'working', key = 'mod-' .. mod, index = 1, count = 3, received = 50, total = 100 }
        return true, ''
      end
      function FafGameFiles_State()
        if fileState and fileState.state == 'working' and finishDownload then
          ticks = ticks + 1
          if ticks >= 2 then
            hasFiles = downloadProvidesFiles
            fileState = { state = downloadOutcome, key = fileState.key, message = downloadError or '' }
          end
        end
        return fileState
      end
      function FafOnline_SwitchTo(mod)
        switches = switches + 1
        loaded = mod
        return true
      end
      function FafOnline_RestartOn() error('should switch in place') end
      session = 'menu'
      launcher = NewLauncher({ page = 'coop', root = { Destroy = noop }, StopSounds = noop, Refresh = noop })
      SetCurrent(launcher)
      ok, why = launcher:PlayCoopAlone('scca_coop_e01')
    )");
    // Menu battle stays alive while downloading.
    EXPECT_TRUE(Bool("return ok == true and installs == 1 and exits == 0 and launcher.modInstall ~= nil"));
    EXPECT_TRUE(Bool("return launcher:Busy() == true"));
    // Finish download with files present: forgets cache and asks the menu battle to leave before switching in place.
    Run("finishDownload, downloadProvidesFiles, downloadOutcome = true, true, 'ready' threads[1]()");
    EXPECT_NE(Str("return seenMessage").find("(1/3)... 50 %"), std::string::npos);
    EXPECT_EQ(Str("return forgotMod"), "coop");
    EXPECT_EQ(Num("return exits"), 1.0);
    EXPECT_EQ(Num("return switches"), 0.0);
    EXPECT_TRUE(Bool("return launcher.modInstall == nil and launcher.lastError == nil"));
    // Once the menu battle ends, ResumeAfterBattle calls RestartOn and switches in place.
    Run("session = nil launcher:ResumeAfterBattle(battle.TakePending())");
    EXPECT_EQ(Num("return switches"), 1.0);
    EXPECT_EQ(Str("return loaded"), "coop");
    EXPECT_TRUE(Bool("return launcher.lastError == nil"));
  }

  // A download takes a while: a lobby or a dialog the player opened meanwhile stays, and the next try switches.
  TEST_F(
    LuaLauncherHost,
    ADownloadedModDoesNotTakeThePlayerOutOfAnotherScreen
  )
  {
    Run(R"(
      threads, switches, hasFiles, safe = {}, 0, false, false
      function ForkThread(run) table.insert(threads, run) end
      function WaitSeconds() end
      function FafOnline_Status() return { loadedMod = 'faf', signIn = 'signedin', match = 'idle' } end
      function FafOnline_FeaturedModFiles() return hasFiles, 'not on this computer' end
      function FafGameFiles_InstallMod(mod) hasFiles = true return true, '' end
      function FafGameFiles_State() return { state = 'ready', key = 'mod-coop' } end
      function FafOnline_SwitchTo() switches = switches + 1 return true end
      launcher = NewLauncher({ page = 'coop', root = { Destroy = noop }, StopSounds = noop, Refresh = noop,
        updates = { SafeToRebuild = function() return safe end } })
      SetCurrent(launcher)
      ok = launcher:RestartOn('coop', { kind = 'coopsolo' })
      hasFiles = false
    )");
    Run("local download = threads[1] hasFiles = true download()");
    EXPECT_TRUE(Bool("return ok == true and switches == 0 and launcher.modInstall == nil"));
    EXPECT_NE(Str("return launcher.lastError").find("doing something else"), std::string::npos);
    Run("safe = true ok = launcher:RestartOn('coop', { kind = 'coopsolo' })");
    EXPECT_TRUE(Bool("return ok == true and switches == 1"));
    // The menu battle that still loads is nothing the player does: the switch waits for it.
    Run(R"(
      hasFiles, safe, loads, launcher.left, launcher.lastError = false, false, true, nil, nil
      function battle.Loading() return loads end
      function WaitSeconds() loads, safe = false, true end
      ok = launcher:RestartOn('coop', { kind = 'coopsolo' })
      hasFiles = true
      threads[table.getn(threads)]()
    )");
    EXPECT_TRUE(Bool("return ok == true and switches == 2 and launcher.lastError == nil"));
  }

  // The Android app can't start itself again, so it gets no files that only a new start could use.
  TEST_F(
    LuaLauncherHost,
    AndroidDownloadsOnlyWhatItCanSwitchTo
  )
  {
    Run(R"(
      ForkThread, installs, android = noop, 0, true
      function FafOnline_Status() return { loadedMod = 'faf', signIn = 'signedin', match = 'idle' } end
      function FafOnline_FeaturedModFiles() return false, 'not on this computer' end
      function FafGameFiles_InstallMod() installs = installs + 1 return true, '' end
      function FafGameFiles_State() return { state = 'working' } end
      launcher = NewLauncher({ page = 'online', Refresh = noop })
      ok, why = launcher:RestartOn('nomads', { kind = 'join' })
    )");
    EXPECT_TRUE(Bool("return ok == false and installs == 0"));
    EXPECT_NE(Str("return why").find("not on this computer"), std::string::npos);
    Run("ok = launcher:RestartOn('coop', { kind = 'join' })");
    EXPECT_TRUE(Bool("return ok == true and installs == 1"));
    // Nor does it try a new start when the switch in place is refused.
    Run(R"(
      function FafOnline_FeaturedModFiles() return true end
      function FafOnline_SwitchTo() return false, 'an update waits' end
      function FafOnline_RestartOn() restarted = true return true end
      ok, why = launcher:RestartOn('coop', { kind = 'join' })
    )");
    EXPECT_TRUE(Bool("return ok == false and restarted == nil"));
    EXPECT_NE(Str("return why").find("an update waits"), std::string::npos);
  }

  TEST_F(
    LuaLauncherHost,
    MissingFeaturedModFilesRequireSignInAndReportFailuresWithoutLooping
  )
  {
    Run(R"(
      threads, installs, forgotMod, loaded, hasFiles = {}, 0, nil, 'faf', false
      function ForkThread(run) table.insert(threads, run) end
      function WaitSeconds() end
      function FafOnline_Status() return { loadedMod = loaded, signIn = signIn, match = 'idle' } end
      function FafOnline_FeaturedModFiles() return false, 'not on this computer' end
      function FafGameFiles_InstallMod(mod)
        installs = installs + 1
        fileState = { state = 'working', key = 'mod-' .. mod, message = '' }
        return true, ''
      end
      function FafGameFiles_State()
        return { state = outcome, key = 'mod-coop', message = errMsg or '' }
      end
      launcher = NewLauncher({ page = 'coop', root = { Destroy = noop }, StopSounds = noop, Refresh = noop })
      SetCurrent(launcher)
      -- Signed out: returns clear sign-in message without starting download.
      signIn = 'signedout'
      ok, why = launcher:PlayCoopAlone('scca_coop_e01')
    )");
    EXPECT_TRUE(Bool("return ok == false and installs == 0"));
    EXPECT_NE(Str("return why").find("sign in to FAF"), std::string::npos);

    // Failed download: reports error and clears modInstall without retrying.
    Run("signIn, outcome, errMsg = 'signedin', 'failed', 'HTTP 503' ok = launcher:PlayCoopAlone('scca_coop_e01')");
    EXPECT_TRUE(Bool("return ok == true and installs == 1"));
    Run("threads[1]()");
    EXPECT_TRUE(Bool("return launcher.modInstall == nil and installs == 1"));
    EXPECT_NE(Str("return launcher.lastError").find("HTTP 503"), std::string::npos);

    // Different task finished in gFiles: rejected instead of treating another download's ready as this mod.
    Run(R"(
      threads, installs, launcher.lastError = {}, 0, nil
      function FafGameFiles_State() return { state = 'ready', key = 'faf-3810', message = '' } end
      ok = launcher:PlayCoopAlone('scca_coop_e01')
      threads[1]()
    )");
    EXPECT_TRUE(Bool("return ok == true and installs == 1 and launcher.modInstall == nil"));
    EXPECT_NE(Str("return launcher.lastError").find("another download took its place"), std::string::npos);

    // Ready but init file still missing: installed=true guard prevents infinite retry.
    Run(R"(
      threads, installs, launcher.lastError, outcome, errMsg = {}, 0, nil, 'ready', nil
      function FafGameFiles_State() return { state = outcome, key = 'mod-coop', message = errMsg or '' } end
      ok = launcher:PlayCoopAlone('scca_coop_e01')
      threads[1]()
    )");
    EXPECT_TRUE(Bool("return ok == true and installs == 1 and launcher.modInstall == nil"));
    EXPECT_NE(Str("return launcher.lastError").find("not on this computer"), std::string::npos);
  }

  TEST_F(
    LuaLauncherHost,
    WhyNotJoinableAllowsAutoInstallableFeaturedModOnlyWhenSignedIn
  )
  {
    std::ifstream cards(SCFA_LAUNCHER_LUA_DIR "/gamecards.lua", std::ios::binary);
    ASSERT_TRUE(cards.good());
    Run(R"(
      local real = import
      function import(path)
        if path == '/scfa/modules/lua/ui/launcher/lang.lua' then return launcherLang end
        if path == '/scfa/modules/lua/ui/launcher/theme.lua' then return { Colors = {}, Scale = function(n) return n end } end
        if path == '/scfa/modules/lua/ui/launcher/widgets.lua' then return {} end
        if path == '/scfa/modules/lua/ui/launcher/look.lua' then
          return { Platform = function() return platform or 'windows' end }
        end
        return real(path)
      end
      function GetSystemTimeSeconds() return 100 end
      function FafOnline_FeaturedModFiles() return false, 'missing' end
      function FafGameFiles_InstallMod() return true, '' end
      coopGame = { source = 'faf', state = 'open', featuredMod = 'coop', players = 1, maxPlayers = 4 }
    )");
    Run(std::string(std::istreambuf_iterator<char>(cards), {}));
    EXPECT_TRUE(Bool("return WhyNotJoinable(coopGame, { loadedMod = 'faf', signIn = 'signedin' }) == nil"));
    EXPECT_NE(
      Str("return tostring(WhyNotJoinable(coopGame, { loadedMod = 'faf', signIn = 'signedout' }))").find("missing"),
      std::string::npos
    );
    EXPECT_FALSE(Bool("return CanInstallMod('fafbeta', { loadedMod = 'faf', signIn = 'signedin' })"));
    // The Android app switches to co-op in place and can't start again for Nomads.
    Run(R"(
      function FafOnline_Status() return { loadedMod = 'faf', signIn = 'signedin' } end
      function FafOnline_SwitchTo() return true end
    )");
    EXPECT_TRUE(Bool("return CanInstallMod('nomads', { loadedMod = 'faf', signIn = 'signedin' })"));
    Run("platform = 'android'");
    EXPECT_FALSE(Bool("return CanInstallMod('nomads', { loadedMod = 'faf', signIn = 'signedin' })"));
    EXPECT_TRUE(Bool("return CanInstallMod('coop', { loadedMod = 'faf', signIn = 'signedin' })"));
    Run("FafGameFiles_InstallMod = nil");
    EXPECT_NE(
      Str("return tostring(WhyNotJoinable(coopGame, { loadedMod = 'faf', signIn = 'signedin' }))").find("missing"),
      std::string::npos
    );
  }

  TEST_F(
    LuaLauncherHost,
    PlayCoopAloneDropsPlayerAndCoopPartnerSlots
  )
  {
    Run(R"(
      WARN = noop
      function FafOnline_Status() return { loadedMod = 'coop' } end
      function LaunchSinglePlayerSession(s) launched = s end
      import('/scfa/modules/lua/ui/launcher/widgets.lua').LocalScenario = function()
        return { file = '/maps/coop/coop_scenario.lua' }
      end
      local real = import
      function import(path)
        if path == '/lua/singleplayerlaunch.lua' then
          return {
            SetupCampaignSession = function()
              return {
                scenarioInfo = { Options = {} },
                teamInfo = {
                  { ArmyName = 'Player1', Human = true },
                  { ArmyName = 'Seraphim', Human = false },
                  { ArmyName = 'Player2', Human = false },
                  { ArmyName = 'Player3', Human = false },
                  { ArmyName = 'Player4', Human = false },
                  { ArmyName = 'Coop1', Human = false },
                },
              }
            end,
          }
        elseif path == '/lua/ui/lobby/lobbyOptions.lua' then
          return { globalOpts = {}, teamOptions = {} }
        elseif path == '/lua/mods.lua' then
          return { GetCampaignMods = function() return {} end }
        end
        return real(path)
      end
      ok, why = NewLauncher({ page = 'coop' }):PlayCoopAlone('coop_map')
      names = {}
      if launched and launched.teamInfo then
        for _, player in launched.teamInfo do
          table.insert(names, tostring(player.ArmyName))
        end
      end
    )");
    EXPECT_TRUE(Bool("return ok == true and launched ~= nil")) << Str("return tostring(why)");
    EXPECT_EQ(Str("return table.concat(names, ',')"), "Player1,Seraphim");
  }
} // namespace
