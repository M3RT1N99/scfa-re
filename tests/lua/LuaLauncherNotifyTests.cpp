// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2026 Draiget and contributors. Source-available; see LICENSE.
// The launcher's notices (data/scfa/modules/lua/ui/launcher/notify.lua) without the launcher: a match found in FAF's
// matchmaker plays its alert and shows its notice once, also when the game started before the next look (issue #556).

#include <fstream>
#include <iterator>
#include <string>
#include <gtest/gtest.h>

#include "LuaTestSupport.h"

namespace
{
  class LuaLauncherNotify : public scfa_lua_tests::LuaFixture
  {
  protected:
    void SetUp() override
    {
      const std::string path = std::string(SCFA_LAUNCHER_LUA_DIR) + "/notify.lua";
      std::ifstream in(path, std::ios::binary);
      ASSERT_TRUE(in.good()) << path;
      const std::string source{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
      Run(
        R"(
        function LOG() end
        function WARN() end
        function GetSystemTimeSeconds() return 0 end
        prefs = {}
        function import(path)
          if path == '/lua/user/prefs.lua' then return prefs end
          if path == '/scfa/modules/lua/ui/launcher/theme.lua' then
            return { Colors = {}, Scale = function(n) return n end }
          end
          return {}
        end
        sounds = {}
        function Sound(spec) return spec end
        function PlaySound(spec) table.insert(sounds, spec.Bank .. '/' .. spec.Cue) end
        queues = { state = 'idle', foundCount = 0 }
        function FafOnline_Queues() return queues end)"
      );
      Run(source);
      Run("notifier = Create({}) notifier:PollMatch()");
    }
  };

  TEST_F(
    LuaLauncherNotify,
    AMatchFoundPlaysTheAlertAndShowsTheNoticeOnce
  )
  {
    Run(
      "queues = { state = 'found', matched = 'ladder1v1', foundCount = 1 } notifier:PollMatch() notifier:PollMatch()"
    );
    EXPECT_EQ(Num("return table.getn(sounds)"), 1.0);
    EXPECT_EQ(Str("return sounds[1]"), "Interface/UI_Announcement_Open");
    EXPECT_EQ(Num("return table.getn(notifier.notices)"), 1.0);
    EXPECT_EQ(Str("return notifier.notices[1].title"), "Match found");
  }

  TEST_F(
    LuaLauncherNotify,
    MenuSettingsControlToastsAndSoundWithoutLosingBellHistory
  )
  {
    Run(R"(
      options = { scfa_menu_toasts = false, scfa_menu_match_sound = false }
      function prefs.GetOption(key) return options[key] end
      toasts = 0
      function notifier:Toast() toasts = toasts + 1 end
      queues.foundCount = 1
      notifier:PollMatch()
    )");
    EXPECT_EQ(Num("return toasts"), 0.0);
    EXPECT_EQ(Num("return table.getn(sounds)"), 0.0);
    Run("options = {} queues.foundCount = 2 notifier:PollMatch()");
    EXPECT_EQ(Num("return toasts"), 1.0);
    EXPECT_EQ(Num("return table.getn(sounds)"), 1.0);
    EXPECT_EQ(Num("return notifier.unseen"), 2.0);
    EXPECT_EQ(Num("return table.getn(notifier.notices)"), 2.0);
  }

  TEST_F(
    LuaLauncherNotify,
    MutedCategoriesSkipTheBellAndBothPopups
  )
  {
    Run(R"(
      options = { scfa_menu_friend_notices = false, scfa_menu_message_notices = false, scfa_menu_party_notices = false }
      function prefs.GetOption(key) return options[key] end
      function FafOnline_DesktopNotice() error('Unexpected desktop notice') end
      function notifier:Toast() error('Unexpected toast') end
      notifier:Add('friend', 'Online')
      notifier:Add('message', 'Message')
      notifier:Add('mention', 'Mention')
      notifier:Add('party', 'Invite')
    )");
    EXPECT_EQ(Num("return notifier.unseen"), 0.0);
    EXPECT_EQ(Num("return table.getn(notifier.notices)"), 0.0);
  }

  // match_found and game_launch between two looks: the state is idle again, the count tells.
  TEST_F(
    LuaLauncherNotify,
    AMatchWhoseGameStartedBeforeTheNextLookStillAlerts
  )
  {
    Run("queues = { state = 'idle', matched = 'tmm2v2', foundCount = 1 } notifier:PollMatch()");
    EXPECT_EQ(Num("return table.getn(sounds)"), 1.0);
    EXPECT_EQ(Num("return table.getn(notifier.notices)"), 1.0);
  }

  // A launcher made again after a game sees the count of the matches before it: no alert for those.
  TEST_F(
    LuaLauncherNotify,
    ANewLauncherDoesNotAlertForEarlierMatches
  )
  {
    Run("queues = { state = 'idle', foundCount = 3 } fresh = Create({}) fresh:PollMatch() fresh:PollMatch()");
    EXPECT_EQ(Num("return table.getn(sounds)"), 0.0);
    EXPECT_EQ(Num("return table.getn(fresh.notices)"), 0.0);
    Run("queues = { state = 'found', matched = 'ladder1v1', foundCount = 4 } fresh:PollMatch()");
    EXPECT_EQ(Num("return table.getn(sounds)"), 1.0);
  }

  TEST_F(
    LuaLauncherNotify,
    DesktopNoticesKeepChatBodiesInTheLauncher
  )
  {
    Run(R"(
      desktop = {}
      function FafOnline_DesktopNotice(title, body)
        table.insert(desktop, { title = title, body = body })
      end
      notifier:Add('message', 'Message from Ada', 'private text')
      notifier:Add('mention', 'Mention in chat', 'channel text')
      notifier:Add('party', 'Party invite', 'Join Ada')
      function prefs.GetOption(key) return key ~= 'scfa_menu_desktop' end
      notifier:Add('friend', 'Bob', 'Online')
    )");
    EXPECT_EQ(Num("return table.getn(desktop)"), 3.0);
    EXPECT_EQ(Str("return desktop[1].title"), "scfa-re - Message from Ada");
    EXPECT_EQ(Str("return desktop[1].body"), "Open the game to read the message.");
    EXPECT_EQ(Str("return desktop[2].body"), "Open the game to read the message.");
    EXPECT_EQ(Str("return desktop[3].body"), "Join Ada");
    EXPECT_EQ(Str("return notifier.notices[4].text"), "private text");
  }

  TEST_F(
    LuaLauncherNotify,
    UpdateAndDiscordNoticesStayInTheLauncher
  )
  {
    Run(R"(
      desktop = {}
      function FafOnline_DesktopNotice(title, body)
        table.insert(desktop, title)
      end
      notifier:Add('update', 'Game not started', 'C:/Users/someone/game.log')
      notifier:Add('discord', 'Discord', 'Ada wants to join')
      notifier:Add('match', 'Match found', 'In ladder')
    )");
    EXPECT_EQ(Num("return table.getn(desktop)"), 1.0);
    EXPECT_EQ(Str("return desktop[1]"), "scfa-re - Match found");
    EXPECT_EQ(Num("return table.getn(notifier.notices)"), 3.0);
  }
} // namespace
