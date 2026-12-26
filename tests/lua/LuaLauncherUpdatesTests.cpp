// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
// The launcher's update notice (data/scfa/modules/lua/ui/launcher/updates.lua) without the launcher: which
// releases a build is offered, and whether it installs them by itself or only shows the download page (issue #525).

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <gtest/gtest.h>

#include "LuaTestSupport.h"

namespace
{
  class LuaLauncherUpdates : public scfa_lua_tests::LuaFixture
  {
  protected:
    void SetUp() override
    {
      std::ifstream in(SCFA_LAUNCHER_UPDATES_LUA, std::ios::binary);
      ASSERT_TRUE(in.good()) << SCFA_LAUNCHER_UPDATES_LUA;
      const std::string source{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
      // What the file imports and calls, and the engine's side of updates as a test sets it.
      LoadLauncherLang();
      Run(R"(
        option = true
        function LOG() end
        function WARN() end
        function HasCommandLineArg() return false end
        function GetSystemTimeSeconds() return 0 end
        function import(path)
          if path == '/lua/user/prefs.lua' then
            return { GetOption = function() return option end, GetFromCurrentProfile = function() end,
                     SetToCurrentProfile = function() end }
          elseif path == '/lua/version.lua' then
            return { GetVersion = function() return '3840' end }
          elseif path == '/scfa/modules/lua/ui/launcher/battle.lua' then
            return battle
          elseif path == '/scfa/modules/lua/ui/launcher/theme.lua' then
            return { Clicks = function(text) return text end }
          elseif path == '/scfa/modules/lua/ui/launcher/lang.lua' then
            return launcherLang
          end
          return {}
        end
        inBattle = false
        left = {}
        battle = { Leave = function(method, args)
          if inBattle then table.insert(left, method) return true end
          return false
        end }
        function GetEngineInfo() return { Version = running } end
        system = { canInstall = true, why = '' }
        function ScfaUpdate_System() return system end
        started = {}
        function ScfaUpdate_Start(release) table.insert(started, release.tag_name) return true end
        state = { state = 'idle', key = '' }
        function ScfaUpdate_State() return state end
        installs = {}
        function ScfaUpdate_Install(restart) table.insert(installs, restart) return installOk ~= false, 'no setup' end
        notes = {}
        launcher = { notify = { Add = function(self, kind, title) table.insert(notes, title) end } }
        function Signed(tag)
          return { tag_name = tag, assets = { { name = 'release.json' }, { name = 'release.json.sig' } } }
        end
        function NewerTags(version, tags)
          local list = {}
          for _, tag in tags do
            table.insert(list, { tag_name = tag })
          end
          local out = ''
          for _, release in Newer(list, version) do
            out = out .. release.tag_name .. ' '
          end
          return out
        end)");
      Run(source);
    }
  };

  TEST_F(
    LuaLauncherUpdates,
    AReleaseBuildIsOfferedNewerReleasesOnly
  )
  {
    const std::string tags =
      "{'2026.11.015', '2026.11.017', '2026.12.001', '2026.11.018-nightly', '2026.11.016', 'v1.1.2'}";
    EXPECT_EQ(Str("return NewerTags('2026.11.016', " + tags + ")"), "2026.12.001 2026.11.017 ");
    EXPECT_EQ(Str("return NewerTags('2026.12.001', " + tags + ")"), "");
  }

  TEST_F(
    LuaLauncherUpdates,
    ANightlyTakesNightliesAndTheReleaseOfItsNumber
  )
  {
    EXPECT_EQ(
      Str("return NewerTags('2026.11.016-nightly', {'2026.11.016', '2026.11.017-nightly', '2026.11.015'})"),
      "2026.11.017-nightly 2026.11.016 "
    );
  }

  // A changelog entry's type is a badge picture on the release page (tools/docs/changelog.py).
  TEST_F(
    LuaLauncherUpdates,
    ABadgeBeforeAnEntryShowsAsItsWord
  )
  {
    Run(R"(
      function Shown(body)
        local out = ''
        for _, block in Blocks(body) do
          out = out .. block.style .. ':' .. block.text .. '|'
        end
        return out
      end)");
    EXPECT_EQ(
      Str(
        "return Shown('### Interface\\n\\n- ![New](https://img.shields.io/badge/New-1a7f37) **A sky.** See [the "
        "page](https://x/y).')"
      ),
      "h3:Interface|bullet:[New] A sky. See the page.|"
    );
  }

  // 2026.11.016's players are told about 017 although their build can't install it.
  TEST_F(
    LuaLauncherUpdates,
    ADirtyBuildIsStillOfferedNewerReleases
  )
  {
    EXPECT_EQ(Str("return NewerTags('2026.11.016-51b37d2-dirty', {'2026.11.016', '2026.11.017'})"), "2026.11.017 ");
    EXPECT_EQ(Str("return NewerTags('51b37d2-dirty', {'2026.11.017'})"), "");
    EXPECT_EQ(Str("return NewerTags('', {'2026.11.017'})"), "");
  }

  // The notice that was clicked repaints itself after its click, on the launcher's screen.
  TEST_F(
    LuaLauncherUpdates,
    RestartNowLeavesTheScreenUntilItsNoticeIsDone
  )
  {
    Run(R"(
      threads, quits = {}, 0
      function ForkThread(run) table.insert(threads, run) end
      function ExitApplication() quits = quits + 1 end
      root = { Destroy = function(self) self.gone = true end }
      updates = Create({ root = root })
      updates.armed, updates.staging = 'exit', '2026.12.002'
      updates:RestartNow()
    )");
    EXPECT_TRUE(Bool("return installs[1] == true and root.gone == nil"));
    EXPECT_EQ(Num("return quits"), 0.0);
    Run("for _, run in threads do run() end");
    EXPECT_TRUE(Bool("return root.gone == true"));
    EXPECT_EQ(Num("return quits"), 1.0);
  }

  TEST_F(
    LuaLauncherUpdates,
    DraftsAndPreReleasesAreLeftOut
  )
  {
    EXPECT_EQ(
      Num(R"(return table.getn(Newer({{ tag_name = '2026.11.017', draft = true },
                                      { tag_name = '2026.11.018', prerelease = true }}, '2026.11.016')))"),
      0.0
    );
    EXPECT_EQ(Num("return table.getn(Newer(nil, '2026.11.016'))"), 0.0);
  }

  TEST_F(
    LuaLauncherUpdates,
    ASignedReleaseDownloadsAndInstallsWhenTheGameCloses
  )
  {
    Run(R"(
      running = '2026.11.016'
      updates = Create(launcher)
      updates:Offer(Signed('2026.11.017'))
      updates:Offer(Signed('2026.11.017')))");
    EXPECT_EQ(Str("return started[1]"), "2026.11.017");
    EXPECT_EQ(Str("return notes[1]"), "Downloading 2026.11.017");
    Run("state = { state = 'ready', key = '2026.11.017' } updates:PollStaging() updates:PollStaging()");
    EXPECT_EQ(Num("return table.getn(installs)"), 1.0); // set up once, whatever the polls
    EXPECT_FALSE(Bool("return installs[1]"));
    EXPECT_EQ(Str("return notes[table.getn(notes)]"), "2026.11.017 is ready");
  }

  TEST_F(
    LuaLauncherUpdates,
    ABuildThatCannotInstallGetsTheDownloadPageAndWhy
  )
  {
    Run(R"(
      running = '2026.11.016-51b37d2-dirty'
      system = { canInstall = false, why = 'this is a development build' }
      updates = Create(launcher)
      updates:Offer(Signed('2026.11.017'))
      updates:Offer(Signed('2026.11.017')))");
    EXPECT_EQ(Num("return table.getn(started)"), 0.0);
    EXPECT_EQ(Num("return table.getn(notes)"), 1.0); // told once
    EXPECT_EQ(Str("return notes[1]"), "Update available: 2026.11.017");
    EXPECT_EQ(Str("return updates.autoWhy"), "This build can't update itself: this is a development build.");
  }

  TEST_F(
    LuaLauncherUpdates,
    UnsignedReleasesAndTheOptionOffInstallNothing
  )
  {
    Run(R"(
      running = '2026.11.016'
      updates = Create(launcher)
      updates:Offer({ tag_name = '2026.11.017', assets = { { name = 'release.json' } } }))");
    EXPECT_EQ(Num("return table.getn(started)"), 0.0);
    Run("option = false updates:Offer(Signed('2026.11.018'))");
    EXPECT_EQ(Num("return table.getn(started)"), 0.0);
    EXPECT_EQ(Str("return updates.autoWhy"), "Automatic updates are off (Options).");
  }

  TEST_F(
    LuaLauncherUpdates,
    AFailedDownloadOrSetupIsSaidOnce
  )
  {
    Run(R"(
      running = '2026.11.016'
      updates = Create(launcher)
      updates:Offer(Signed('2026.11.017'))
      state = { state = 'failed', key = '2026.11.017', message = 'broke off' }
      updates:PollStaging()
      updates:PollStaging())");
    EXPECT_EQ(Num("return table.getn(notes)"), 2.0);
    EXPECT_EQ(Str("return notes[2]"), "Update not downloaded");
    Run(R"(
      installOk = false
      state = { state = 'ready', key = '2026.11.017' }
      updates:PollStaging()
      updates:PollStaging())");
    EXPECT_EQ(Num("return table.getn(installs)"), 1.0);
    EXPECT_EQ(Str("return notes[3]"), "Update not installed");
    // The same release again an hour later fails again: not said again.
    Run(R"(
      installOk = nil
      state = { state = 'failed', key = '2026.11.017', message = 'broke off' }
      updates:Offer(Signed('2026.11.017'))
      updates:PollStaging())");
    EXPECT_EQ(Num("return table.getn(notes)"), 4.0); // "Downloading" once more, no second failure
    // The next release starts over.
    Run(R"(
      state = { state = 'idle', key = '' }
      updates:Offer(Signed('2026.11.018'))
      state = { state = 'failed', key = '2026.11.018', message = 'broke off' }
      updates:PollStaging()
      updates:PollStaging())");
    EXPECT_EQ(Num("return table.getn(notes)"), 6.0);
    EXPECT_EQ(Str("return notes[6]"), "Update not downloaded");
  }

  // A download that gave up waiting for the connection keeps what came: the release list is read again in five
  // minutes, not the hour, and the download goes on. A download that failed otherwise (a checksum) waits the hour.
  TEST_F(
    LuaLauncherUpdates,
    ADownloadThatGaveUpOnTheConnectionGoesOnSoon
  )
  {
    Run(R"(
      running = '2026.11.016'
      updates = Create(launcher)
      updates:Offer(Signed('2026.11.017'))
      updates.nextCheck = 3600
      state = { state = 'failed', key = '2026.11.017', message = 'checksum: scfa-engine.zip didn\'t match its checksum' }
      updates:PollStaging())");
    EXPECT_EQ(Num("return updates.nextCheck"), 3600.0);
    Run(R"(
      state = { state = 'failed', key = '2026.11.017',
                message = 'x.zip: no answer (gave up after 8 tries; what came is kept)' }
      updates:PollStaging())");
    EXPECT_EQ(Num("return updates.nextCheck"), 300.0);
  }

  // ScfaUpdate_Start refuses a second release once setup waits to install the first.
  TEST_F(
    LuaLauncherUpdates,
    ALaterReleaseWaitsForTheOneSetupInstalls
  )
  {
    Run(R"(
      running = '2026.11.016'
      updates = Create(launcher)
      updates:Offer(Signed('2026.11.017'))
      state = { state = 'ready', key = '2026.11.017' }
      updates:PollStaging()
      function ScfaUpdate_Start() return false end
      updates:Offer(Signed('2026.11.018'))
      updates:PollStaging())");
    EXPECT_EQ(Str("return updates.staging"), "2026.11.017");
    EXPECT_EQ(Str("return updates.armed"), "exit");
    EXPECT_EQ(Num("return table.getn(installs)"), 1.0);
    EXPECT_EQ(Str("return notes[table.getn(notes)]"), "2026.11.017 is ready");
    // The launcher made again after a match.
    Run("updates = Create(launcher) updates:Offer(Signed('2026.11.018')) updates:PollStaging()");
    EXPECT_EQ(Str("return updates.staging"), "2026.11.017");
  }

  // An app that installs others needs a right for it, which a phone's installer warns of: the browser has it.
  TEST_F(
    LuaLauncherUpdates,
    APhoneGetsTheReleasesAppInTheBrowser
  )
  {
    Run(R"(
      running = '2026.11.016'
      system = { canInstall = false, why = 'releases have no package for this system', app = '-android-arm64.apk' }
      updates = Create(launcher)
      release = Signed('2026.11.017')
      release.html_url = 'the page'
      updates:Offer(release))");
    EXPECT_EQ(Num("return table.getn(started)"), 0.0);
    EXPECT_EQ(Str("return notes[1]"), "Update available: 2026.11.017");
    EXPECT_EQ(Str("return updates:DownloadAddress(release)"), "the page");
    Run(
      R"(
      table.insert(release.assets, { name = 'scfa-engine-2026.11.017-linux-x64.tar.gz', browser_download_url = 'no' })
      table.insert(release.assets, { name = 'scfa-engine-2026.11.017-android-arm64.apk', browser_download_url = 'the app' }))"
    );
    EXPECT_EQ(Str("return updates:DownloadAddress(release)"), "the app");
    // A computer's player gets the page, with the setup on it.
    Run(
      "system = { canInstall = false, why = 'this is a development build' } updates = Create(launcher) "
      "updates:Offer(release)"
    );
    EXPECT_EQ(Str("return updates:DownloadAddress(release)"), "the page");
  }

  // FAF's GetVersion writes a log line on every call, and the launcher's status bar asks for the version on every
  // refresh (twice a second): the launcher reads it through GetVersionData, which writes nothing.
  TEST_F(
    LuaLauncherUpdates,
    TheGameVersionIsReadWithoutALogLine
  )
  {
    Run(R"(
      logged = 0
      versionModule = { GetVersion = function() logged = logged + 1 return '3841' end,
                        GetVersionData = function() return '3841', 'FAF', 'f643861' end }
      local plainImport = import
      function import(path)
        if path == '/lua/version.lua' then return versionModule end
        return plainImport(path)
      end
      for i = 1, 10 do FafGameVersion() FafGameVersionText() end)");
    EXPECT_EQ(Num("return logged"), 0.0);
    EXPECT_EQ(Num("return FafGameVersion()"), 3841.0);
    EXPECT_EQ(Str("return FafGameVersionText()"), "3841");
    // FAF's files from before GetVersionData still give the version.
    Run("versionModule.GetVersionData = nil");
    EXPECT_EQ(Num("return FafGameVersion()"), 3841.0);
    // Game files without version.lua: nil, and no import that would warn on every refresh.
    Run(R"(
      imported = 0
      function DiskGetFileInfo() return false end
      versionModule.GetVersion = function() imported = imported + 1 return '1' end)");
    EXPECT_TRUE(Bool("return FafGameVersionText() == nil and FafGameVersion() == nil"));
    EXPECT_EQ(Num("return imported"), 0.0);
  }

  // FAF's game files (updates.lua PollGameFiles): checked once signed in; staged ones are offered as a restart, and
  // a start whose apply was refused doesn't send the player round again.
  class LuaLauncherGameFiles : public LuaLauncherUpdates
  {
  protected:
    void SetUp() override
    {
      LuaLauncherUpdates::SetUp();
      Run(
        R"(
        status = { signIn = 'signedin', loadedMod = 'faf' }
        function FafOnline_Status() return status end
        queues = { state = 'idle' }
        function FafOnline_Queues() return queues end
        checks = 0
        function FafGameFiles_Update() checks = checks + 1 files = { state = 'working' } return true, '' end
        files = { state = 'idle' }
        function FafGameFiles_UpdateState() return files end
        applies = 0
        applyOk, applyWhy = true, ''
        function FafGameFiles_ApplyNow()
          applies = applies + 1
          if applyOk then files = { state = 'ready', result = 'current 3842' } end
          return applyOk, applyWhy
        end
        rebuilds = 0
        function EngineStartFrontEndUI() rebuilds = rebuilds + 1 end
        frontEnd = {}
        function GetFrontEndData(key) return frontEnd[key] end
        function SetFrontEndData(key, value) frontEnd[key] = value end
        now = 0
        function GetSystemTimeSeconds() return now end
        forked = {}
        function ForkThread(fn) table.insert(forked, fn) end
        function WaitSeconds() end
        function RunForked() local list = forked forked = {} for _, fn in list do fn() end end
        busy = false
        function launcher:Busy() return busy end
        restarts = {}
        function launcher:RestartOn(mod, action) table.insert(restarts, mod .. ' ' .. action.kind) return true end
        updates = Create(launcher)
        -- The check runs, and FAF's 3842 is staged.
        function Staged() updates:PollGameFiles() files = { state = 'ready', result = 'staged 3842' } updates:PollGameFiles() end)"
      );
    }
  };

  TEST_F(
    LuaLauncherGameFiles,
    NoCheckBeforeSignIn
  )
  {
    Run("status.signIn = 'signedout' updates:PollGameFiles() updates:PollGameFiles()");
    EXPECT_EQ(Num("return checks"), 0.0);
    Run("status.signIn = 'signedin' updates:PollGameFiles() updates:PollGameFiles()");
    EXPECT_EQ(Num("return checks"), 1.0); // one check runs; polls follow it
  }

  TEST_F(
    LuaLauncherGameFiles,
    StagedFilesGoIntoPlaceWithoutARestart
  )
  {
    Run("Staged()");
    EXPECT_EQ(Num("return updates.stagedGameVersion"), 3842.0);
    Run("updates:PollGameFiles() RunForked()");
    EXPECT_EQ(Num("return applies"), 1.0);
    EXPECT_EQ(Num("return rebuilds"), 1.0); // the front end is built again on the new files
    EXPECT_EQ(Num("return table.getn(restarts)"), 0.0);
    EXPECT_EQ(Num("return frontEnd.scfa_gamefiles_applied.version"), 3842.0);
    // The launcher built again: it says the version is in, once, and finds the files current (no second apply).
    Run("updates = Create(launcher) updates:PollGameFiles() updates:PollGameFiles() updates:PollGameFiles()");
    EXPECT_EQ(Str("return notes[table.getn(notes)]"), "FAF game version 3842 installed");
    EXPECT_EQ(Num("return applies"), 1.0);
    EXPECT_TRUE(Bool("return frontEnd.scfa_gamefiles_applied == false"));
    EXPECT_TRUE(Bool("return updates.stagedGameVersion == nil"));
  }

  TEST_F(
    LuaLauncherGameFiles,
    NothingIsTakenFromThePlayer
  )
  {
    // A dialog open, a match being made, a search: the update waits, and goes in once none of them is there.
    Run("Staged() busy = true updates:PollGameFiles()");
    Run("busy = false status.match = 'preparing' updates:PollGameFiles()");
    Run("status.match = nil queues.state = 'searching' updates:PollGameFiles()");
    // Options changed and not applied yet.
    Run(R"(
      queues.state, changed = 'idle', 1
      launcher.page = 'options'
      launcher.optionsView = { pending = {}, Changed = function() return changed end }
      updates:PollGameFiles()
    )");
    EXPECT_EQ(Num("return applies"), 0.0);
    Run("changed = 0 updates:PollGameFiles()");
    EXPECT_EQ(Num("return applies"), 1.0);
  }

  TEST_F(
    LuaLauncherGameFiles,
    TheBattleEndsFirst
  )
  {
    Run("Staged() inBattle = true updates:PollGameFiles() updates:PollGameFiles()");
    EXPECT_EQ(Str("return left[1]"), "ApplyGameFiles");
    EXPECT_EQ(Num("return table.getn(left)"), 1.0); // asked once
    EXPECT_EQ(Num("return applies"), 0.0);
  }

  TEST_F(
    LuaLauncherGameFiles,
    AnApplyWithNothingStagedSaysNothing
  )
  {
    // The battle's pending apply comes after an earlier launcher put the files in place (a new check runs): no
    // warning, no apply, and what waited goes on.
    Run(R"(
      function launcher:HostRequest(request) hosted = request.title end
      files = { state = 'working' }
      applied, why = updates:ApplyGameFiles({ method = 'HostRequest', args = { { title = 'y' } } })
      RunForked())");
    EXPECT_TRUE(Bool("return applied"));
    EXPECT_EQ(Str("return why"), "nothing staged");
    EXPECT_EQ(Num("return applies"), 0.0);
    EXPECT_EQ(Num("return table.getn(notes)"), 0.0);
    EXPECT_EQ(Str("return hosted"), "y");
  }

  TEST_F(
    LuaLauncherGameFiles,
    AFileInUseIsTriedAgainLater
  )
  {
    Run("Staged() applyOk, applyWhy = false, 'lua.nx2 is in use' updates:PollGameFiles() updates:PollGameFiles()");
    EXPECT_EQ(Num("return applies"), 1.0); // not again at once
    EXPECT_EQ(Str("return notes[table.getn(notes)]"), "FAF game version 3842 not installed yet");
    EXPECT_EQ(Num("return rebuilds"), 0.0);
    Run("now = 31 applyOk = true updates:PollGameFiles() RunForked()");
    EXPECT_EQ(Num("return applies"), 2.0);
    EXPECT_EQ(Num("return rebuilds"), 1.0);
  }

  TEST_F(
    LuaLauncherGameFiles,
    AGameWaitsUntilTheFilesAreIn
  )
  {
    // Hosting, joining and searching with a version staged: the files go in first, and the host request runs on the
    // front end built on them.
    Run("busy = true Staged() busy = false");
    EXPECT_EQ(Num("return applies"), 0.0);
    Run(R"(go = updates:BeforeMatch({ method = 'HostRequest', args = { { title = 'w' } } }) RunForked())");
    EXPECT_EQ(Str("return go"), "later");
    EXPECT_EQ(Num("return applies"), 1.0);
    EXPECT_EQ(Num("return rebuilds"), 1.0);
    EXPECT_EQ(Str("return frontEnd.scfa_gamefiles_applied.after.method"), "HostRequest");
  }

  TEST_F(
    LuaLauncherGameFiles,
    NoGameOnTheOldFilesWhileOneIsInUse
  )
  {
    // A file in use keeps the old version in place: hosting or joining on it would play another game version than
    // the other players, so the player is told why instead.
    Run(R"(
      function launcher:HostRequest(request) hosted = request.title end
      applyOk, applyWhy = false, 'lua.nx2 is in use'
      Staged()
      go, why = updates:BeforeMatch({ method = 'HostRequest', args = { { title = 'z' } } })
      RunForked())");
    EXPECT_FALSE(Bool("return go ~= nil"));
    EXPECT_EQ(Num("return table.getn(notes)"), 0.0); // once is enough: who asked shows why
    EXPECT_TRUE(Bool(
      "return string.find(why, \"3842 is downloaded but can't be installed yet (lua.nx2 is in use)\", 1, "
      "true) ~= nil"
    ));
    EXPECT_FALSE(Bool("return hosted ~= nil"));
    EXPECT_EQ(Num("return rebuilds"), 0.0);
  }

  TEST_F(
    LuaLauncherGameFiles,
    WithNothingStagedTheGameGoesOn
  )
  {
    // Checked within the last five minutes: no second check.
    Run("updates:PollGameFiles() files = { state = 'ready', result = 'current 3842' } updates:PollGameFiles()");
    Run("now = 300 go = updates:BeforeMatch(nil)");
    EXPECT_EQ(Str("return go"), "go");
    EXPECT_EQ(Num("return checks"), 1.0);
    EXPECT_EQ(Num("return applies"), 0.0);
  }

  // The launcher's HostRequest as far as the update is concerned: BeforeMatch first, then the host.
  class LuaLauncherMatchCheck : public LuaLauncherGameFiles
  {
  protected:
    void SetUp() override
    {
      LuaLauncherGameFiles::SetUp();
      Run(R"(
        function launcher:HostRequest(request)
          local go, why = updates:BeforeMatch({ method = 'HostRequest', args = { request } })
          if not go then return false, why end
          if go == 'go' then hosted = request.title end
          return true
        end
        function Checked(result) updates:PollGameFiles() files = { state = 'ready', result = result } updates:PollGameFiles() end
        engineLatest = 3841
        function GetEngineInfo() return { Version = '2026.12.001', LatestGameVersion = engineLatest } end
        gameVersion = '3841'
        local plainImport = import
        function import(path)
          if path == '/lua/version.lua' then return { GetVersion = function() return gameVersion end } end
          return plainImport(path)
        end)");
    }
  };

  // FAF may have released a game version since the last check: hosting checks first, and hosts once it is done.
  TEST_F(
    LuaLauncherMatchCheck,
    AnOldCheckRunsAgainBeforeTheGame
  )
  {
    Run("Checked('current 3841') now = 301 ok = launcher:HostRequest({ title = 'v' })");
    EXPECT_TRUE(Bool("return ok"));
    EXPECT_EQ(Num("return checks"), 2.0);
    EXPECT_FALSE(Bool("return hosted ~= nil"));
    EXPECT_EQ(Str("return notes[table.getn(notes)]"), "Checking FAF's game files");
    Run("updates:PollGameFiles() RunForked()"); // still checking
    EXPECT_FALSE(Bool("return hosted ~= nil"));
    Run("files = { state = 'ready', result = 'current 3841' } updates:PollGameFiles() RunForked()");
    EXPECT_EQ(Str("return hosted"), "v");
    EXPECT_EQ(Num("return checks"), 2.0); // the host after the check finds the files fresh
  }

  // Each featured mod has files of its own: a check of FAF's usual ones says nothing about co-op's, which the game can
  // go to while it runs.
  TEST_F(
    LuaLauncherMatchCheck,
    AnotherModsFilesAreCheckedBeforeTheGame
  )
  {
    Run("Checked('current 3841') status.loadedMod = 'coop' ok = launcher:HostRequest({ title = 'c' })");
    EXPECT_TRUE(Bool("return ok"));
    EXPECT_EQ(Num("return checks"), 2.0);
    EXPECT_FALSE(Bool("return hosted ~= nil"));
    Run("status.loadedMod = 'faf' updates.gameFilesChecking = false launcher:HostRequest({ title = 'f' })");
    EXPECT_EQ(Str("return hosted"), "f"); // and the usual ones stay checked
  }

  // Before the first check of the session is done, a host waits for it rather than starting another.
  TEST_F(
    LuaLauncherMatchCheck,
    AHostWaitsForTheRunningCheck
  )
  {
    Run("updates:PollGameFiles() launcher:HostRequest({ title = 'r' })");
    EXPECT_EQ(Num("return checks"), 1.0);
    Run("files = { state = 'ready', result = 'current 3841' } updates:PollGameFiles() RunForked()");
    EXPECT_EQ(Str("return hosted"), "r");
  }

  // The check before the game finds a new version: it goes into place, and the front end built on it hosts.
  TEST_F(
    LuaLauncherMatchCheck,
    ANewVersionFoundBeforeTheGameGoesInFirst
  )
  {
    Run("launcher:HostRequest({ title = 'n' }) files = { state = 'ready', result = 'staged 3841' }");
    Run("updates:PollGameFiles() RunForked()");
    EXPECT_EQ(Num("return applies"), 1.0);
    EXPECT_EQ(Num("return rebuilds"), 1.0);
    EXPECT_EQ(Str("return frontEnd.scfa_gamefiles_applied.after.method"), "HostRequest");
    EXPECT_FALSE(Bool("return hosted ~= nil"));
  }

  // FAF's files can't be checked (no answer): no game on files that may be another version than the other players'.
  TEST_F(
    LuaLauncherMatchCheck,
    AFailedCheckStartsNoGame
  )
  {
    Run("launcher:HostRequest({ title = 'f' }) files = { state = 'failed', message = 'no answer from FAF' }");
    Run("updates:PollGameFiles() RunForked()");
    EXPECT_FALSE(Bool("return hosted ~= nil"));
    EXPECT_EQ(Str("return notes[table.getn(notes)]"), "Game not started");
    // The next host checks again.
    Run("launcher:HostRequest({ title = 'g' })");
    EXPECT_EQ(Num("return checks"), 2.0);
  }

  // On a replay's own files or without FAF's init file no check can run: the game goes on as before.
  TEST_F(
    LuaLauncherMatchCheck,
    NoCheckPossibleLetsTheGameGoOn
  )
  {
    Run(R"(
      function FafGameFiles_Update() checks = checks + 1 return false, "the game runs on a replay's own game files" end
      launcher:HostRequest({ title = 'p' }))");
    EXPECT_EQ(Str("return hosted"), "p");
  }

  // FAF plays a game version newer than the newest whose engine patches this build carries: its exe has patches
  // this one lacks, so a game with its players would desync. No host, join or search; the reason says what to do.
  TEST_F(
    LuaLauncherMatchCheck,
    ANewerGameVersionThanTheBuildSupportsStartsNoGame
  )
  {
    Run("gameVersion = '3842' Checked('current 3842') ok, why = launcher:HostRequest({ title = 'b' })");
    EXPECT_FALSE(Bool("return ok"));
    EXPECT_FALSE(Bool("return hosted ~= nil"));
    EXPECT_TRUE(Bool("return string.find(why, 'FAF plays game version 3842', 1, true) ~= nil"));
    EXPECT_TRUE(Bool("return string.find(why, 'up to 3841', 1, true) ~= nil"));
    EXPECT_TRUE(Bool("return string.find(why, 'is downloaded', 1, true) == nil"));
    // An update of the engine downloaded already: the reason points at it.
    Run("updates.armed = 'exit' updates.staging = '2026.12.002' ok, why = launcher:HostRequest({ title = 'b' })");
    EXPECT_TRUE(Bool("return string.find(why, '2026.12.002 is downloaded', 1, true) ~= nil"));
    // An engine that supports it plays.
    Run("engineLatest = 3842 ok = launcher:HostRequest({ title = 'c' })");
    EXPECT_EQ(Str("return hosted"), "c");
  }

  // A host that waited for the check and is then refused tells the player why: the dialog that asked is closed.
  TEST_F(
    LuaLauncherMatchCheck,
    ARefusalAfterTheCheckIsANotice
  )
  {
    Run("gameVersion = '3842' launcher:HostRequest({ title = 'd' })");
    Run("files = { state = 'ready', result = 'current 3842' } updates:PollGameFiles() RunForked()");
    EXPECT_FALSE(Bool("return hosted ~= nil"));
    EXPECT_EQ(Str("return notes[table.getn(notes)]"), "Game not started");
  }

  TEST_F(
    LuaLauncherGameFiles,
    TheActionThatWaitedRunsAfterwards
  )
  {
    // Hosting waited for the update: the front end built on the new files hosts it.
    Run(R"(
      function launcher:HostRequest(request) hosted = request.title end
      frontEnd.scfa_gamefiles_applied = { version = 3842, after = { method = 'HostRequest', args = { { title = 'x' } } } }
      files = { state = 'ready', result = 'current 3842' }
      updates:PollGameFiles()
      RunForked())");
    EXPECT_EQ(Str("return hosted"), "x");
    EXPECT_EQ(Str("return notes[1]"), "FAF game version 3842 installed");
  }

  TEST_F(
    LuaLauncherGameFiles,
    ALauncherBuiltAgainFollowsTheRunningCheck
  )
  {
    // The front end was built again over the battle while a check ran: the new launcher follows it, and applies
    // what it staged, instead of giving up on "a check runs already".
    Run("updates:PollGameFiles() updates = Create(launcher) updates:PollGameFiles()");
    EXPECT_EQ(Num("return checks"), 1.0);
    Run("files = { state = 'ready', result = 'staged 3842' } updates:PollGameFiles()");
    EXPECT_EQ(Num("return updates.stagedGameVersion"), 3842.0);
    Run("updates:PollGameFiles()");
    EXPECT_EQ(Num("return applies"), 1.0);
  }

  TEST_F(
    LuaLauncherGameFiles,
    AFailedCheckGoesAgainSoon
  )
  {
    // The network dropped during the check's download: it runs again in 5 minutes, not an hour.
    Run("updates:PollGameFiles() files = { state = 'failed', message = 'lua.nx2 broke off' } updates:PollGameFiles()");
    Run("now = 299 updates:PollGameFiles()");
    EXPECT_EQ(Num("return checks"), 1.0);
    Run("now = 301 updates:PollGameFiles()");
    EXPECT_EQ(Num("return checks"), 2.0);
  }

  TEST_F(
    LuaLauncherGameFiles,
    CurrentFilesChangeNothing
  )
  {
    Run("updates:PollGameFiles() files = { state = 'ready', result = 'current 3842' } updates:PollGameFiles()");
    EXPECT_TRUE(Bool("return updates.stagedGameVersion == nil"));
    EXPECT_EQ(Num("return table.getn(notes)"), 0.0);
    EXPECT_EQ(Num("return applies"), 0.0);
  }

  TEST_F(
    LuaLauncherGameFiles,
    AStartWithoutFafFilesStopsChecking
  )
  {
    Run(R"(
      function FafGameFiles_Update() checks = checks + 1 return false, "the game runs on a replay's own game files" end
      updates:PollGameFiles()
      updates:PollGameFiles())");
    EXPECT_EQ(Num("return checks"), 1.0);
  }
  // Every launcher file compiles in the game's Lua: one that doesn't takes the whole launcher with it.
  class LuaLauncherFiles : public scfa_lua_tests::LuaFixture
  {};

  TEST_F(
    LuaLauncherFiles,
    EveryLauncherFileCompiles
  )
  {
    int files = 0;
    for (const auto& entry : std::filesystem::directory_iterator(SCFA_LAUNCHER_LUA_DIR)) {
      if (entry.path().extension() != ".lua") {
        continue;
      }
      std::ifstream in(entry.path(), std::ios::binary);
      const std::string source{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
      std::string message;
      EXPECT_EQ(Load(source, &message), 0) << entry.path().filename().string() << ": " << message;
      ++files;
    }
    EXPECT_GT(files, 20);
  }

  // The battle behind the launcher (battle.lua): silent unless Options > Battle sound plays it, and the player's
  // volumes back once it ends.
  class LuaLauncherBattleSound : public scfa_lua_tests::LuaFixture
  {
  protected:
    void SetUp() override
    {
      std::ifstream in(std::string(SCFA_LAUNCHER_LUA_DIR) + "/battle.lua", std::ios::binary);
      ASSERT_TRUE(in.good());
      const std::string source{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
      Run(R"(
        function LOG() end
        function WARN() end
        function HasCommandLineArg() return false end
        options = {}
        music = { NotifyBattle = 'faf', StartBattleMusic = 'faf', StartPeaceMusic = 'faf', PlayMusic = 'faf' }
        function import(path)
          if path == '/lua/user/prefs.lua' then
            return { GetOption = function(key) return options[key] end }
          elseif path == '/lua/UserMusic.lua' then
            return music
          end
          return {}
        end
        volumes = { World = 0.8, VO = 0.6, Music = 0.5, Interface = 0.7 }
        function GetVolume(category) return volumes[category] end
        function SetVolume(category, value) volumes[category] = value end
        frontEnd = {}
        function GetFrontEndData(key) return frontEnd[key] end
        function SetFrontEndData(key, value) frontEnd[key] = value end
        -- Forked threads run one wait at a time: Step() resumes each live one once.
        threads = {}
        function ForkThread(fn) table.insert(threads, coroutine.create(fn)) end
        function WaitSeconds() coroutine.yield() end
        function Step()
          for _, thread in threads do
            if coroutine.status(thread) ~= 'dead' then
              local ok, why = coroutine.resume(thread)
              if not ok then error(why) end
            end
          end
        end
        function Alive()
          for _, thread in threads do
            if coroutine.status(thread) ~= 'dead' then return true end
          end
          return false
        end
        inBattle = true
        function SessionIsActive() return inBattle end
        function SessionGetScenarioInfo() return { Options = { ScfaMenuBattle = true } } end
        function ExitGame() end
        commands = {}
        function ConExecute(command) table.insert(commands, command) end
        function LastCommand(prefix)
          for i = table.getn(commands), 1, -1 do
            if string.find(commands[i], prefix, 1, true) == 1 then return commands[i] end
          end
          return nil
        end)");
      Run(source);
    }
  };

  TEST_F(
    LuaLauncherBattleSound,
    SilentByDefaultAndBackAfterwards
  )
  {
    Run("SilenceBattle()");
    EXPECT_EQ(Num("return volumes.World"), 0.0);
    EXPECT_EQ(Num("return volumes.VO"), 0.0);
    EXPECT_EQ(Num("return volumes.Music"), 0.5);                      // the launcher's own menu music
    EXPECT_NEAR(Num("return volumes.Interface"), 0.7, 1e-6);          // its clicks
    EXPECT_EQ(Str("return type(music.StartPeaceMusic)"), "function"); // FAF's game music no longer plays
    Run("SilenceBattle()"); // a second build of the game's UI keeps the player's values, not the zeros
    Run("RestoreSound()");
    EXPECT_NEAR(Num("return volumes.World"), 0.8, 1e-6);
    EXPECT_NEAR(Num("return volumes.VO"), 0.6, 1e-6);
    Run("volumes.World = 0.3 RestoreSound()"); // nothing kept any more: nothing changes
    EXPECT_NEAR(Num("return volumes.World"), 0.3, 1e-6);
  }

  TEST_F(
    LuaLauncherBattleSound,
    TheOptionPlaysTheBattle
  )
  {
    Run("options.scfa_menu_battle_sound = true SilenceBattle()");
    EXPECT_NEAR(Num("return volumes.World"), 0.8, 1e-6);
    EXPECT_EQ(Str("return music.StartPeaceMusic"), "faf");
    EXPECT_TRUE(Bool("return frontEnd.scfa_battle_volumes == nil"));
  }

  TEST_F(
    LuaLauncherBattleSound,
    TheFrontEndPutsTheVolumesBack
  )
  {
    // The battle ended some other way (the game closed it): the front end's launcher restores them.
    Run("SilenceBattle() FrontEnd()");
    EXPECT_NEAR(Num("return volumes.World"), 0.8, 1e-6);
    EXPECT_NEAR(Num("return volumes.VO"), 0.6, 1e-6);
  }

  TEST_F(
    LuaLauncherBattleSound,
    TheWatchFollowsTheOptionsPage
  )
  {
    Run("SilenceBattle() Step()"); // the watch waits its first second
    // Options > Apply during the battle sets the effects volume again (and saves it): down again at once.
    Run("options.fx_volume = 50 volumes.World = 0.5 Step()");
    EXPECT_EQ(Num("return volumes.World"), 0.0);
    EXPECT_NEAR(Num("return frontEnd.scfa_battle_volumes.World"), 0.5, 1e-6);
    // Battle sound turned on while the battle runs: sound and FAF's music come back at once.
    Run("options.scfa_menu_battle_sound = true Step()");
    EXPECT_NEAR(Num("return volumes.World"), 0.5, 1e-6);
    EXPECT_NEAR(Num("return volumes.VO"), 0.6, 1e-6);
    EXPECT_EQ(Str("return music.StartPeaceMusic"), "faf");
    // And off again: silent again.
    Run("options.scfa_menu_battle_sound = false Step()");
    EXPECT_EQ(Num("return volumes.World"), 0.0);
    EXPECT_EQ(Str("return type(music.StartPeaceMusic)"), "function");
  }

  TEST_F(
    LuaLauncherBattleSound,
    AMatchEndsTheWatch
  )
  {
    // A FAF match ends the battle: silent while its session closes, the watch stops, and the match's UI (the
    // gamemain hook) puts the player's volumes and FAF's music back.
    Run("SilenceBattle() Step() EndForMatch() Step()");
    EXPECT_EQ(Num("return volumes.World"), 0.0);
    EXPECT_FALSE(Bool("return Alive()"));
    Run("OnOtherGameUI()");
    EXPECT_NEAR(Num("return volumes.World"), 0.8, 1e-6);
    EXPECT_NEAR(Num("return volumes.VO"), 0.6, 1e-6);
    EXPECT_EQ(Str("return music.StartPeaceMusic"), "faf");
  }

  TEST_F(
    LuaLauncherBattleSound,
    AZeroSetDuringTheBattleStays
  )
  {
    // The player turns effects off in Options while the battle runs: 0 is what comes back, not the old 0.8.
    Run("SilenceBattle() Step() options.fx_volume = 0 options.vo_volume = 40 Step() Leave('Join') Step()");
    EXPECT_EQ(Num("return volumes.World"), 0.0);
    Run("FrontEnd()");
    EXPECT_EQ(Num("return volumes.World"), 0.0);
    EXPECT_NEAR(Num("return volumes.VO"), 0.4, 1e-6);
  }

  // Backdrop mode (ren_Backdrop: fewer frames, a smaller render scale while the launcher covers the battle) ends with
  // the battle, whichever way it ends, so the front end and the next game are drawn in full.
  TEST_F(
    LuaLauncherBattleSound,
    LeavingTheBattleEndsBackdropMode
  )
  {
    Run("Backdrop(true)");
    EXPECT_EQ(Str("return LastCommand('ren_Backdrop')"), "ren_Backdrop 1");
    Run("Leave('Join')");
    EXPECT_EQ(Str("return LastCommand('ren_Backdrop')"), "ren_Backdrop 0");
    Run("Backdrop(true) loading = true EndForMatch()");
    EXPECT_EQ(Str("return LastCommand('ren_Backdrop')"), "ren_Backdrop 0");
    Run("Backdrop(true) FrontEnd()");
    EXPECT_EQ(Str("return LastCommand('ren_Backdrop')"), "ren_Backdrop 0");
  }

  TEST_F(
    LuaLauncherBattleSound,
    NoSoundGivesNoVolumes
  )
  {
    // With /nosound the engine's GetVolume pushes nothing and hands back its argument.
    Run("function GetVolume(category) return category end SilenceBattle() Step() Step() RestoreSound()");
    EXPECT_EQ(Num("return volumes.World"), 0.0); // the stub keeps the last SetVolume: never a string
    EXPECT_TRUE(Bool("return frontEnd.scfa_battle_volumes == false"));
    EXPECT_TRUE(Bool("return Alive()"));
  }

  TEST_F(
    LuaLauncherFiles,
    MenuSettingsReuseProfileOptionsWithoutChangingClassicSections
  )
  {
    LoadLauncherLang();
    Run(R"(
      function GetDisplayScale() return 1 end
      function FafOnline_DesktopNotice() end
      function WARN(text) warned = text end
      function import(path)
        if path == '/scfa/modules/lua/ui/launcher/lang.lua' then return launcherLang end
        return path == '/scfa/modules/lua/ui/uiscale.lua' and { Steps = { 1, 2, 2.5 } } or {}
      end
      options = { ui = { items = { { key = 'ui_scale', custom = { states = { { key = 2 } } } } } } }
    )");
    for (const char* file : {"/../../../../lua/options/options.lua", "/optionspage.lua"}) {
      std::ifstream in(std::string(SCFA_LAUNCHER_LUA_DIR) + file, std::ios::binary);
      ASSERT_TRUE(in.good()) << file;
      Run(std::string{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()});
    }
    Run(R"(
      view = LauncherSections(options)
      menu = {}
      for _, item in view.menu.items do
        if item.key then menu[item.key] = item end
      end
    )");
    // Without the game's prefs module the saved option defaults can't be converted: a warning, and the rest of the
    // file still runs.
    EXPECT_TRUE(Bool("return warned ~= nil and string.find(warned, 'saved defaults', 1, true) ~= nil"));
    EXPECT_TRUE(Bool("return options.menu == nil and view.ui ~= options.ui"));
    EXPECT_TRUE(Bool("return view.ui.items[1].key == 'ui_scale' and view.ui.items[2].key == 'ui_scale_auto'"));
    EXPECT_TRUE(Bool("return view.ui.items[3].key == 'gui_lifebar_only_damaged'"));
    EXPECT_EQ(Num("return table.getn(view.ui.items)"), 3.0);
    Run(R"(
      function toastsChanged() end
      local items = { { key = 'scfa_menu_toasts', set = toastsChanged }, { key = 'ui_scale' } }
      local split = LauncherSections({ ui = { items = items } })
      itemReused = split.menu.items[2] == items[1] and split.menu.items[2].set == toastsChanged
        and split.ui.items[1] == items[2]
    )");
    EXPECT_TRUE(Bool("return itemReused"));
    EXPECT_TRUE(Bool("return menu.scfa_menu_ice_debug.default == false"));
    EXPECT_TRUE(Bool("return menu.scfa_menu_ice_scale.default == 0"));
    Run(R"(
      iceSizes = {}
      for _, size in menu.scfa_menu_ice_scale.custom.states do
        iceSizes[size.key] = size.text
      end
    )");
    EXPECT_EQ(Str("return iceSizes[0]"), "Match in-game UI scale");
    EXPECT_EQ(Str("return iceSizes[50]"), "50%");
    EXPECT_EQ(Str("return iceSizes[100]"), "100%");
    EXPECT_EQ(Str("return iceSizes[300]"), "300%");
    EXPECT_TRUE(Bool("return menu.scfa_menu_toasts.default and menu.scfa_menu_desktop.default"));
    EXPECT_TRUE(Bool("return menu.scfa_discord_status.default and menu.scfa_discord_join.default"));
    EXPECT_TRUE(Bool("return menu.scfa_steam_status ~= nil and menu.scfa_steam_overlay ~= nil"));
    // The pre-game sizes go to Menu Settings, the in-game UI scale stays under Interface.
    EXPECT_TRUE(Bool("return menu.menu_scale ~= nil and menu.menu_text_scale ~= nil and menu.ui_scale == nil"));
    // Each has the steps a touch screen adds to the 200 % it ends at, once.
    Run(R"(
      function Largest(item)
        local states = item.custom.states
        return states[table.getn(states) - 1].key .. ' ' .. states[table.getn(states)].text
      end
    )");
    EXPECT_EQ(Str("return Largest(view.ui.items[1])"), "2 250%");
    EXPECT_EQ(Str("return Largest(menu.menu_scale)"), "2 250%");
    EXPECT_EQ(Str("return Largest(menu.menu_text_scale)"), "2 250%");
    EXPECT_TRUE(Bool("return view.menu.items[1].type == 'header' and view.menu.items[2].key == 'menu_scale'"));
    EXPECT_TRUE(Bool("return menu.scfa_menu_battle and menu.scfa_auto_update and menu.scfa_reduce_motion ~= nil"));
  }

  // A phone's browser gets the releases: "Update automatically" would do nothing there.
  TEST_F(
    LuaLauncherFiles,
    APhoneHasNoOptionToUpdateByItself
  )
  {
    std::ifstream in(std::string(SCFA_LAUNCHER_LUA_DIR) + "/../../../../lua/options/options.lua", std::ios::binary);
    ASSERT_TRUE(in.good());
    const std::string source{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    Run(R"(
      function GetDisplayScale() return 1 end
      function WARN() end
      function import() return { Steps = { 1, 2 } } end
      function Has(key)
        for _, item in options.ui.items do
          if item.key == key then return true end
        end
        return false
      end
    )");
    for (const bool phone : {false, true}) {
      Run("options = { ui = { items = { { key = 'ui_scale', custom = { states = { { key = 2 } } } } } } }");
      Run(std::string("function ScfaUpdate_System() return { app = ") + (phone ? "'.apk'" : "nil") + " } end");
      Run(source);
      EXPECT_EQ(Bool("return Has('scfa_auto_update')"), !phone);
      EXPECT_TRUE(Bool("return Has('scfa_menu_battle') and Has('scfa_steam_status')"));
    }
  }

  // The Android app's menus are always Modern (look.lua Choosable), so it has no Launcher look option.
  TEST_F(
    LuaLauncherFiles,
    APhoneHasNoLauncherLookOption
  )
  {
    std::ifstream in(std::string(SCFA_LAUNCHER_LUA_DIR) + "/../../../../lua/options/options.lua", std::ios::binary);
    ASSERT_TRUE(in.good());
    const std::string source{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    Run(R"(
      function GetDisplayScale() return 1 end
      function WARN() end
      function import(path)
        return { Steps = { 1, 2 }, Default = function() return false end, Choosable = function() return not phone end }
      end
      function Has(key)
        for _, item in options.ui.items do
          if item.key == key then return true end
        end
        return false
      end
    )");
    for (const bool onPhone : {false, true}) {
      Run(
        "options = { ui = { items = { { key = 'skin_change_on_start' },"
        " { key = 'ui_scale', custom = { states = { { key = 2 } } } } } } }"
      );
      Run(std::string("phone = ") + (onPhone ? "true" : "false"));
      Run(source);
      EXPECT_TRUE(Bool("return Has('scfa_launcher_menus') and Has('scfa_ui_remaster')"));
      EXPECT_EQ(Bool("return Has('scfa_launcher_look')"), !onPhone);
    }
  }

  // Options > Gameplay > Queue Over Reclaim: shown only when the engine has ui_QueueOverReclaim, right after Planned
  // Factory Pre-orders, and anything but 1 sets the switch off.
  TEST_F(
    LuaLauncherFiles,
    QueueOverReclaimFollowsFactoryPreordersOnlyWhenTheEngineHasTheSwitch
  )
  {
    std::ifstream in(std::string(SCFA_LAUNCHER_LUA_DIR) + "/../../../../lua/options/options.lua", std::ios::binary);
    ASSERT_TRUE(in.good());
    const std::string source{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    Run(R"(
      function GetDisplayScale() return 1 end
      function WARN() end
      function import() return { Steps = { 1, 2 } } end
      commands = {}
      function ConExecute(command) table.insert(commands, command) end
      function Find(key)
        for index, item in options.gameplay.items do
          if item.key == key then return index, item end
        end
      end
    )");
    for (const bool supported : {false, true}) {
      Run(
        "options = { ui = { items = { { key = 'ui_scale', custom = { states = { { key = 2 } } } } } },"
        " gameplay = { items = { { key = 'factory_preorders' }, { key = 'other' } } } }"
      );
      Run(std::string("function ConTextMatches(text) return ") + (supported ? "{ text }" : "{}") + " end");
      Run(source);
      EXPECT_EQ(Bool("return Find('queue_over_reclaim') ~= nil"), supported);
    }
    EXPECT_EQ(Num("return (Find('queue_over_reclaim'))"), 2.0);
    Run(R"(
      local _, item = Find('queue_over_reclaim')
      item.set('queue_over_reclaim', 1)
      item.set('queue_over_reclaim', 'broken')
      item.set('queue_over_reclaim', nil)
    )");
    EXPECT_EQ(
      Str("return table.concat(commands, ';')"), "ui_QueueOverReclaim 1;ui_QueueOverReclaim 0;ui_QueueOverReclaim 0"
    );
    // Loading the file again keeps one entry.
    Run(source);
    EXPECT_EQ(
      Num(
        "local n = 0 for _, item in options.gameplay.items do if item.key == 'queue_over_reclaim' then n = n + 1 end "
        "end return n"
      ),
      1.0
    );
  }

  // Options > Gameplay > Queue Over Dying Structures: right after Queue Over Reclaim, only when the engine has
  // ui_QueueOverDying (one with Queue Over Reclaim alone shows only that), off by default, and anything but 1 sets the
  // switch off.
  TEST_F(
    LuaLauncherFiles,
    QueueOverDyingFollowsQueueOverReclaimOnlyWhenTheEngineHasTheSwitch
  )
  {
    std::ifstream in(std::string(SCFA_LAUNCHER_LUA_DIR) + "/../../../../lua/options/options.lua", std::ios::binary);
    ASSERT_TRUE(in.good());
    const std::string source{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    Run(R"(
      function GetDisplayScale() return 1 end
      function WARN() end
      function import() return { Steps = { 1, 2 } } end
      function ConTextMatches(text) return switches[text] and { text } or {} end
      commands = {}
      function ConExecute(command) table.insert(commands, command) end
      -- The file's other gameplay options come after `other`.
      function Keys()
        local keys = {}
        for _, item in options.gameplay.items do
          table.insert(keys, item.key)
          if item.key == 'other' then return table.concat(keys, ' ') end
        end
      end
    )");
    struct SEngine
    {
      const char* mSwitches;
      const char* mKeys;
    };
    for (const SEngine& engine : {
           SEngine{"", "factory_preorders other"},
           SEngine{"ui_QueueOverReclaim = true", "factory_preorders queue_over_reclaim other"},
           SEngine{
             "ui_QueueOverReclaim = true, ui_QueueOverDying = true",
             "factory_preorders queue_over_reclaim queue_over_dying other"
           },
         }) {
      Run(
        "options = { ui = { items = { { key = 'ui_scale', custom = { states = { { key = 2 } } } } } },"
        " gameplay = { items = { { key = 'factory_preorders' }, { key = 'other' } } } }"
      );
      Run(std::string("switches = { ") + engine.mSwitches + " }");
      Run(source);
      EXPECT_EQ(Str("return Keys()"), engine.mKeys);
      // Loading the file again adds nothing.
      Run(source);
      EXPECT_EQ(Str("return Keys()"), engine.mKeys);
    }
    Run(R"(
      item = options.gameplay.items[3]
      item.set('queue_over_dying', 1)
      item.set('queue_over_dying', 'broken')
      item.set('queue_over_dying', nil)
    )");
    EXPECT_EQ(Str("return item.title"), "Queue Over Dying Structures");
    EXPECT_EQ(
      Str("return item.tip"),
      "Allow placing a building over a destroyed structure while it is still collapsing. The engineer goes there and "
      "builds as soon as the structure is gone. Only in games where every player runs this engine."
    );
    EXPECT_EQ(Num("return item.default"), 0.0);
    EXPECT_EQ(Str("return table.concat(commands, ';')"), "ui_QueueOverDying 1;ui_QueueOverDying 0;ui_QueueOverDying 0");
  }

  // Options > Gameplay > Snap Blocked Buildings: after the two above, only when the engine has the switch and no touch
  // screen's fingers play, off by default, and anything but 1 sets the switch off.
  TEST_F(
    LuaLauncherFiles,
    SnapBlockedBuildingsIsOfferedWithTheSwitchAndNotForFingers
  )
  {
    std::ifstream in(std::string(SCFA_LAUNCHER_LUA_DIR) + "/../../../../lua/options/options.lua", std::ios::binary);
    ASSERT_TRUE(in.good());
    const std::string source{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    Run(R"(
      function GetDisplayScale() return 1 end
      function WARN() end
      function import() return { Steps = { 1, 2 } } end
      function ConTextMatches(text) return switches[text] and { text } or {} end
      commands = {}
      function ConExecute(command) table.insert(commands, command) end
      function Find()
        for index, item in options.gameplay.items do
          if item.key == 'snap_blocked_buildings' then return item, options.gameplay.items[index - 1].key end
        end
      end
    )");
    struct SEngine
    {
      const char* mSwitches;
      const char* mTouch;
      const char* mAfter;
    };
    for (const SEngine& engine : {
           SEngine{"ui_QueueOverDying = true", "false", "nothing"},
           SEngine{"ui_QueueOverDying = true, ui_SnapBlockedBuildings = true", "true", "nothing"},
           SEngine{"ui_QueueOverDying = true, ui_SnapBlockedBuildings = true", "false", "queue_over_dying"},
         }) {
      Run(
        "options = { ui = { items = { { key = 'ui_scale', custom = { states = { { key = 2 } } } } } },"
        " gameplay = { items = { { key = 'factory_preorders' }, { key = 'other' } } } }"
      );
      Run(std::string("switches = { ") + engine.mSwitches + " }");
      Run(std::string("function Touch_Screen() return ") + engine.mTouch + " end");
      Run(source);
      EXPECT_EQ(Str("local item, after = Find() return after or 'nothing'"), engine.mAfter) << engine.mSwitches;
    }
    Run(R"(
      item = Find()
      item.set('snap_blocked_buildings', 1)
      item.set('snap_blocked_buildings', 'broken')
      item.set('snap_blocked_buildings', nil)
    )");
    EXPECT_EQ(Str("return item.title"), "Snap Blocked Buildings");
    EXPECT_EQ(
      Str("return item.tip"),
      "A building that can't be placed because another one is in the way moves beside it, to the nearest place without "
      "a gap. Places that give an adjacency bonus come first, and the cursor decides the side. A place that is free is "
      "never changed."
    );
    EXPECT_EQ(Num("return item.default"), 0.0);
    EXPECT_EQ(
      Str("return table.concat(commands, ';')"),
      "ui_SnapBlockedBuildings 1;ui_SnapBlockedBuildings 0;ui_SnapBlockedBuildings 0"
    );
  }

  // Options > Interface > Show Lifebars Only When Damaged: after FAF's own life bar options, off until the player turns
  // it on, and anything but 1 sets the switch off.
  TEST_F(
    LuaLauncherFiles,
    LifebarsOnlyWhenDamagedFollowsFafsLifebarOptionsAndIsOffByDefault
  )
  {
    std::ifstream in(std::string(SCFA_LAUNCHER_LUA_DIR) + "/../../../../lua/options/options.lua", std::ios::binary);
    ASSERT_TRUE(in.good());
    const std::string source{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    Run(R"(
      function GetDisplayScale() return 1 end
      function WARN() end
      function import() return { Steps = { 1, 2 } } end
      commands = {}
      function ConExecute(command) table.insert(commands, command) end
      function Where()
        local found = {}
        for index, item in options.ui.items do
          if item.key == 'gui_lifebar_only_damaged' then table.insert(found, tostring(index)) end
        end
        return table.concat(found, ' ')
      end
      options = { ui = { items = {
        { key = 'ui_scale', custom = { states = { { key = 2 } } } },
        { key = 'show_attached_unit_lifebars' }, { key = 'gui_render_enemy_lifebars' }, { key = 'other' },
      } } }
    )");
    Run(source);
    Run(R"(
      local at
      for index, item in options.ui.items do
        if item.key == 'gui_render_enemy_lifebars' then at = index end
      end
      item = options.ui.items[at + 1]
    )");
    EXPECT_EQ(Str("return item.key"), "gui_lifebar_only_damaged");
    EXPECT_EQ(Num("return item.default"), 0.0);
    Run("for _, value in { 1, 0, 'broken' } do item.set(item.key, value) end item.set(item.key, nil)");
    EXPECT_EQ(
      Str("return table.concat(commands, ';')"),
      "ui_LifebarOnlyDamaged 1;ui_LifebarOnlyDamaged 0;ui_LifebarOnlyDamaged 0;ui_LifebarOnlyDamaged 0"
    );
    // Loading the file again keeps one entry, in its place.
    const std::string place = Str("return Where()");
    Run(source);
    EXPECT_EQ(Str("return Where()"), place);
  }

  // Added in our engine implementation (issue #712): an option left at Auto is off in a run FAF's client started, and
  // a profile's saved old defaults become the new ones once, keeping what the player chose.
  TEST_F(
    LuaLauncherFiles,
    AutoOptionsAreOffInFafClientStartsAndOldDefaultsAreConvertedOnce
  )
  {
    std::ifstream in(std::string(SCFA_LAUNCHER_LUA_DIR) + "/../fafstart.lua", std::ios::binary);
    ASSERT_TRUE(in.good());
    Run(std::string{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()});
    Run(R"(
      saved = {}
      function import(path) return { GetOption = function(key) return saved[key] end } end
      fafStart = true
      function GetEngineInfo() return { FafClientStart = fafStart } end
    )");
    // No saved value and 'auto' both follow the start; true and false are kept as set.
    EXPECT_TRUE(Bool("return On('scfa_target_priority') == false"));
    Run("saved.scfa_target_priority = 'auto'");
    EXPECT_TRUE(Bool("return On('scfa_target_priority') == false"));
    Run("fafStart = false");
    EXPECT_TRUE(Bool("return On('scfa_target_priority') == true"));
    Run("saved.scfa_target_priority = false");
    EXPECT_TRUE(Bool("return On('scfa_target_priority') == false"));
    Run("saved.scfa_target_priority = true fafStart = true");
    EXPECT_TRUE(Bool("return On('scfa_target_priority') == true"));
    // An engine without the field, or whose GetEngineInfo fails, is no FAF-client start.
    Run("function GetEngineInfo() return {} end");
    EXPECT_TRUE(Bool("return FromFafClient() == false"));
    Run("function GetEngineInfo() error('broken') end");
    EXPECT_TRUE(Bool("return FromFafClient() == false"));
    Run("GetEngineInfo = nil");
    EXPECT_TRUE(Bool("return FromFafClient() == false"));

    Run("profile = { scfa_target_priority = true, scfa_ui_remaster = 'replay' }");
    EXPECT_TRUE(Bool("return MigrateSavedDefaults(profile) == true"));
    EXPECT_TRUE(Bool(
      "return profile.scfa_target_priority == 'auto' and profile.scfa_ui_remaster == false "
      "and profile.scfa_defaults_712 == true"
    ));
    // Once: a later true is the player's choice.
    Run("profile.scfa_target_priority = true");
    EXPECT_TRUE(Bool("return MigrateSavedDefaults(profile) == false and profile.scfa_target_priority == true"));
    Run("chosen = { scfa_target_priority = false, scfa_ui_remaster = true }");
    EXPECT_TRUE(Bool("return MigrateSavedDefaults(chosen) == true"));
    EXPECT_TRUE(Bool("return chosen.scfa_target_priority == false and chosen.scfa_ui_remaster == true"));
    EXPECT_TRUE(Bool("return MigrateSavedDefaults(nil) == false"));
    // Grass joined the Ultra preset: on once for a profile on Ultra, untouched on any other, and off again stays off.
    EXPECT_TRUE(Bool("return chosen.grass_tufts == nil"));
    Run("ultra = { scfa_visual_preset = 'high', grass_tufts = 0, scfa_defaults_712 = true }");
    EXPECT_TRUE(Bool("return MigrateSavedDefaults(ultra) == true and ultra.grass_tufts == 1"));
    Run("ultra.grass_tufts = 0");
    EXPECT_TRUE(Bool("return MigrateSavedDefaults(ultra) == false and ultra.grass_tufts == 0"));
    // The rows that joined later do the same, also when grass was migrated before them.
    Run("later = { scfa_visual_preset = 'high', grass_tufts = 0, scfa_grass_in_ultra = true, wreck_glow = 0 }");
    EXPECT_TRUE(
      Bool("return MigrateSavedDefaults(later) == true and later.wreck_glow == 1 and later.ground_relief == 1")
    );
    EXPECT_TRUE(Bool("return later.grass_tufts == 0 and later.hit_marks == 1 and later.shield_ripples == 1"));
    Run("low = { scfa_visual_preset = 'original', wreck_glow = 0 }");
    EXPECT_TRUE(Bool("return MigrateSavedDefaults(low) == true and low.wreck_glow == 0 and low.ground_relief == nil"));
    // Units Behind Terrain is on by default and off in Original: a profile on Original gets it off once, a profile on
    // any other preset keeps the default, and a later choice stays.
    EXPECT_TRUE(Bool("return low.hidden_units == 'off' and later.hidden_units == nil and ultra.hidden_units == nil"));
    Run("low.hidden_units = 'silhouette'");
    EXPECT_TRUE(Bool("return MigrateSavedDefaults(low) == false and low.hidden_units == 'silhouette'"));

    // The Android app turns a saved Remastered UI look Off (the old default) On, once; a later Off is the player's.
    Run(R"(
      function import(path)
        return { GetOption = function(key) return saved[key] end, Platform = function() return 'android' end }
      end
      phone = { scfa_defaults_712 = true, scfa_ui_remaster = false }
    )");
    EXPECT_TRUE(Bool("return MigrateSavedDefaults(phone) == true and phone.scfa_ui_remaster == true"));
    Run("phone.scfa_ui_remaster = false");
    EXPECT_TRUE(Bool("return MigrateSavedDefaults(phone) == false and phone.scfa_ui_remaster == false"));
    // the desktop's profiles above were marked done for #712 only: nothing more changes for them
    EXPECT_TRUE(Bool("return profile.scfa_defaults_android_remaster == nil"));
  }

  TEST_F(
    LuaLauncherFiles,
    TheOptionsFileCompiles
  )
  {
    std::ifstream in(std::string(SCFA_LAUNCHER_LUA_DIR) + "/../../../../lua/options/options.lua", std::ios::binary);
    ASSERT_TRUE(in.good());
    const std::string source{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    std::string message;
    EXPECT_EQ(Load(source, &message), 0) << message;
  }
  // A launcher shown just before a handed-over game's launch starts its battle a moment later; by then the game's
  // lobby may be up, and the battle's session would end it. No battle while a FAF match is underway.
  TEST_F(
    LuaLauncherBattleSound,
    NoBattleWhileAFafMatchIsUnderway
  )
  {
    EXPECT_TRUE(Bool("return MayStart()")); // no online status at all: the battle may start
    Run("status = { match = 'idle' } function FafOnline_Status() return status end");
    EXPECT_TRUE(Bool("return MayStart()"));
    for (const char* state : {"preparing", "running", "ending"}) {
      Run(std::string("status.match = '") + state + "'");
      EXPECT_FALSE(Bool("return MayStart()")) << state;
    }
    Run("status.match = 'failed'"); // a failed match is over
    EXPECT_TRUE(Bool("return MayStart()"));
    Run("options.scfa_menu_battle = false"); // the option still turns it off
    EXPECT_FALSE(Bool("return MayStart()"));
  }

  // The lobby screen, the restore lobby and the game's panels compile in the game's Lua too.
  TEST_F(
    LuaLauncherFiles,
    EveryLobbyAndGamePanelFileCompiles
  )
  {
    int files = 0;
    for (const char* folder : {"/../room", "/../lobby", "/../game"}) {
      for (const auto& entry : std::filesystem::directory_iterator(std::string(SCFA_LAUNCHER_LUA_DIR) + folder)) {
        if (entry.path().extension() != ".lua") {
          continue;
        }
        std::ifstream in(entry.path(), std::ios::binary);
        const std::string source{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
        std::string message;
        EXPECT_EQ(Load(source, &message), 0) << entry.path().filename().string() << ": " << message;
        ++files;
      }
    }
    EXPECT_GT(files, 3);
  }

  // A joining player's view of a restored game (issues #576, #580): the save's map and time, every seat, and whether
  // this player has the save, as the lobby screen shows them.
  class LuaRestoreView : public scfa_lua_tests::LuaFixture
  {
  protected:
    void SetUp() override
    {
      std::ifstream in(std::string(SCFA_LAUNCHER_LUA_DIR) + "/../lobby/restore.lua", std::ios::binary);
      ASSERT_TRUE(in.good());
      const std::string source{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
      Run(R"(
        function LOG() end
        function WARN() end
        function ForkThread() end
        chat = {}
        sent = {}
        have = false
        function ScfaSave_Disarm() end
        function ScfaSave_Find(id) return have and ('saves/' .. id .. '.scfamp') or nil end
        function ScfaSave_Arm(path) return true end
        L = {
          HostID = function() return 1 end,
          IsHost = function() return false end,
          GameInfo = function() return { PlayerOptions = {} } end,
          AddChatText = function(text) table.insert(chat, text) end,
          Comm = function() return { SendData = function(self, to, data) table.insert(sent, data) end } end,
        })");
      Run(source);
      Run(R"(
        handlers = {}
        Install(L, handlers)
        message = { Type = 'ScfaRestore', SenderID = 1, Id = 'c517b10f', Map = '/maps/scmp_009/scmp_009.scmap',
          Seconds = 754, Slots = {
            [1] = { Name = 'Dostya', OwnerID = '2', Human = true, Open = false },
            [2] = { Name = 'test', OwnerID = '1', Human = true, Open = true },
            [3] = { Name = 'postman', OwnerID = '5', Human = true, Open = false } } })");
    }
  };

  TEST_F(
    LuaRestoreView,
    APlayerWithTheSaveSeesItsSeats
  )
  {
    EXPECT_TRUE(Bool("return View(L) == nil")); // a new game: nothing to show
    Run("have = true handlers.ScfaRestore.Handle(message) view = View(L)");
    EXPECT_EQ(Str("return view.status"), "You have the saved game.");
    EXPECT_TRUE(Bool("return view.good"));
    EXPECT_EQ(Str("return view.map"), "/maps/scmp_009/scmp_009.scmap");
    EXPECT_EQ(Num("return view.seconds"), 754.0);
    EXPECT_EQ(Str("return view.seats[2].name"), "test");
    EXPECT_TRUE(Bool("return view.seats[2].open"));
    EXPECT_FALSE(Bool("return view.seats[3].open"));
    EXPECT_TRUE(Bool("return sent[1].Type == 'ScfaRestoreHave' and sent[1].Have"));
  }

  TEST_F(
    LuaRestoreView,
    APlayerWithoutTheSaveIsToldWhy
  )
  {
    // No copy, and this game can't fetch one (no ScfaSave_Fetch): the screen says so.
    Run("handlers.ScfaRestore.Handle(message) view = View(L)");
    EXPECT_FALSE(Bool("return view.good"));
    EXPECT_EQ(Str("return view.status"), "You haven't got the saved game: you haven't got this save");
    // The host goes back to a new game: nothing to show again.
    Run("handlers.ScfaRestore.Handle({ Type = 'ScfaRestore', SenderID = 1, Id = false })");
    EXPECT_TRUE(Bool("return View(L) == nil"));
  }

  // The host's copy of a save this player hasn't got is only fetched after the player's own yes.
  class LuaRestoreConsent : public LuaRestoreView
  {
  protected:
    void SetUp() override
    {
      LuaRestoreView::SetUp();
      Run(R"(
        fetched = {}
        armed = {}
        function ScfaSave_Fetch(host, id) table.insert(fetched, id) return true end
        function ScfaSave_FetchState() return { phase = 'fetching', id = message.Id, total = 0, received = 0 } end
        function ScfaSave_Arm(path) table.insert(armed, path) return true end
        questions = {}
        L.Ask = function(text, onYes, onNo)
          local dialog = { text = text, yes = onYes, no = onNo, Destroy = function(self) self.gone = true end }
          table.insert(questions, dialog)
          return dialog
        end
        message.SenderName = 'Stranger')");
    }
  };

  TEST_F(
    LuaRestoreConsent,
    NothingIsFetchedBeforeTheYes
  )
  {
    Run("handlers.ScfaRestore.Handle(message) handlers.ScfaRestore.Handle(message) view = View(L)");
    EXPECT_EQ(Num("return table.getn(fetched)"), 0.0);
    EXPECT_EQ(Num("return table.getn(armed)"), 0.0);
    EXPECT_EQ(Num("return table.getn(questions)"), 1.0); // the host repeats itself, the question doesn't
    EXPECT_TRUE(Bool("return string.find(questions[1].text, 'Stranger', 1, true) ~= nil"));
    EXPECT_FALSE(Bool("return view.good"));
    EXPECT_FALSE(Bool("return sent[1].Have"));
    Run("questions[1].yes()");
    EXPECT_EQ(Num("return table.getn(fetched)"), 1.0);
  }

  TEST_F(
    LuaRestoreConsent,
    ANoStaysANo
  )
  {
    Run("handlers.ScfaRestore.Handle(message) questions[1].no() handlers.ScfaRestore.Handle(message) view = View(L)");
    EXPECT_EQ(Num("return table.getn(fetched)"), 0.0);
    EXPECT_EQ(Num("return table.getn(questions)"), 1.0);
    EXPECT_FALSE(Bool("return view.good"));
    Run("questions[1].yes()"); // too late
    EXPECT_EQ(Num("return table.getn(fetched)"), 0.0);
  }

  TEST_F(
    LuaRestoreConsent,
    AYesToOneSaveIsNotAYesToAnother
  )
  {
    Run(R"(
      handlers.ScfaRestore.Handle(message)
      message.Id = 'd628c21a'
      handlers.ScfaRestore.Handle(message)
      questions[1].yes())");
    EXPECT_TRUE(Bool("return questions[1].gone"));
    EXPECT_EQ(Num("return table.getn(fetched)"), 0.0);
    // The host stops restoring while the question is open: the yes does nothing.
    Run("handlers.ScfaRestore.Handle({ SenderID = 1, Id = false }) questions[2].yes()");
    EXPECT_EQ(Num("return table.getn(fetched)"), 0.0);
  }

  TEST_F(
    LuaRestoreConsent,
    AHostThatKeepsChangingTheSaveStopsBeingAsked
  )
  {
    Run(R"(
      message.Map = string.rep('m', 5000)
      for i = 1, 40 do
        message.Id = 'save' .. i
        handlers.ScfaRestore.Handle(message)
      end)");
    EXPECT_EQ(Num("return table.getn(questions)"), 5.0);
    EXPECT_LT(Num("return string.len(questions[1].text)"), 400.0);
    EXPECT_EQ(Num("return table.getn(fetched)"), 0.0);
    // The next lobby's host starts anew.
    Run("Install(L, handlers) handlers.ScfaRestore.Handle(message)");
    EXPECT_EQ(Num("return table.getn(questions)"), 6.0);
  }

  TEST_F(
    LuaRestoreConsent,
    ThePlayersOwnCopyNeedsNoQuestion
  )
  {
    Run("have = true handlers.ScfaRestore.Handle(message)");
    EXPECT_EQ(Num("return table.getn(questions)"), 0.0);
    EXPECT_EQ(Num("return table.getn(armed)"), 1.0);
  }

} // namespace
