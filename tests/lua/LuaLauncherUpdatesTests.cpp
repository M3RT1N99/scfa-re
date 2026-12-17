// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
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
    EXPECT_EQ(Num("return applies"), 0.0);
    Run("queues.state = 'idle' updates:PollGameFiles()");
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
    Run(R"(
      function GetDisplayScale() return 1 end
      function FafOnline_DesktopNotice() end
      function import(path)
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
    EXPECT_TRUE(Bool("return options.menu == nil and view.ui ~= options.ui"));
    EXPECT_TRUE(Bool("return view.ui.items[1].key == 'ui_scale' and view.ui.items[2].key == 'ui_scale_auto'"));
    EXPECT_EQ(Num("return table.getn(view.ui.items)"), 2.0);
    Run(R"(
      function toastsChanged() end
      local items = { { key = 'scfa_menu_toasts', set = toastsChanged }, { key = 'ui_scale' } }
      local split = LauncherSections({ ui = { items = items } })
      itemReused = split.menu.items[2] == items[1] and split.menu.items[2].set == toastsChanged
        and split.ui.items[1] == items[2]
    )");
    EXPECT_TRUE(Bool("return itemReused"));
    EXPECT_TRUE(Bool("return menu.scfa_menu_ice_debug.default == false"));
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

} // namespace
