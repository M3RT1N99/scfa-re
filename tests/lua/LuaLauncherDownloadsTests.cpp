// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
// The launcher's download indicator (data/scfa/modules/lua/ui/launcher/downloads.lua) without the launcher: what its
// top bar says for the engine's download states, a wait for the network included.

#include <fstream>
#include <iterator>
#include <string>
#include <gtest/gtest.h>

#include "LuaTestSupport.h"

namespace
{
  class LuaLauncherDownloads : public scfa_lua_tests::LuaFixture
  {
  protected:
    void SetUp() override
    {
      const std::string path = std::string(SCFA_LAUNCHER_LUA_DIR) + "/downloads.lua";
      std::ifstream in(path, std::ios::binary);
      ASSERT_TRUE(in.good()) << path;
      const std::string source{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
      LoadLauncherLang();
      Run(
        R"(
        function LOG() end
        function import(path)
          if path == '/scfa/modules/lua/ui/launcher/lang.lua' then return launcherLang end
          if path == '/scfa/modules/lua/ui/launcher/theme.lua' then
            return { Colors = {}, Scale = function(n) return n end, Upper = launcherLang.Upper }
          end
          return {}
        end
        latest = { state = 'working', item = 'textures.nx2', index = 3, count = 12, received = 157286400,
                   total = 314572800 }
        function Heading(sources) local s = Summary(Entries(sources)) return s and s.heading or 'nothing' end
        function Field(sources, key) local s = Summary(Entries(sources)) return s and tostring(s[key]) or 'nothing' end)"
      );
      Run(source);
    }
  };

  TEST_F(
    LuaLauncherDownloads,
    AGameFileShowsItsNameWhichOfHowManyAndHowFar
  )
  {
    EXPECT_EQ(Str("return Heading({ latest = latest })"), "FAF GAME FILES  3/12");
    EXPECT_EQ(Str("return Field({ latest = latest }, 'name')"), "textures.nx2");
    EXPECT_EQ(Str("return Field({ latest = latest }, 'amount')"), "50 %");
    EXPECT_EQ(Str("return Field({ latest = latest }, 'fraction')"), "0.5");
    EXPECT_EQ(
      Str("return Field({ latest = latest }, 'tip')"),
      "FAF game files: textures.nx2 (file 3 of 12), 150.0 MB of 300.0 MB (50 %)"
    );
  }

  TEST_F(
    LuaLauncherDownloads,
    AWaitForTheNetworkSaysWhenItGoesOnAndThatNothingIsLost
  )
  {
    Run(
      "latest.waiting = 'no answer from https://content.faforever.com (the name didn\\'t resolve (DNS), error 12007)' "
      "latest.retryIn = 7"
    );
    EXPECT_EQ(Str("return Heading({ latest = latest })"), "NO CONNECTION - RETRY IN 7 S");
    // The wait is over and a try is under way.
    EXPECT_EQ(Str("latest.retryIn = 0 return Heading({ latest = latest })"), "NO CONNECTION - TRYING AGAIN");
    Run("latest.retryIn = 7");
    EXPECT_EQ(Str("return Field({ latest = latest }, 'waiting')"), "true");
    EXPECT_EQ(
      Str("return Field({ latest = latest }, 'tip')"),
      "FAF game files: textures.nx2 (file 3 of 12), 150.0 MB of 300.0 MB (50 %). No connection (no answer from "
      "https://content.faforever.com (the name didn't resolve (DNS), error 12007)): trying again in 7 s; what came is "
      "kept."
    );
  }

  TEST_F(
    LuaLauncherDownloads,
    NothingDownloadingHidesIt
  )
  {
    EXPECT_EQ(Str("return Heading({})"), "nothing");
    // Checking files, not downloading one: no item.
    EXPECT_EQ(
      Str("return Heading({ latest = { state = 'working', item = '', step = 'checking lua.nx2' } })"), "nothing"
    );
    EXPECT_EQ(Str("return Heading({ latest = { state = 'ready', item = 'lua.nx2' }, library = {} })"), "nothing");
  }

  TEST_F(
    LuaLauncherDownloads,
    MoreDownloadsShowTheFirstAndHowManyMore
  )
  {
    const std::string sources = R"({ latest = latest, update = { state = 'working', key = '2026.12.990',
      item = 'scfa-re-windows-x64.zip', received = 1, total = 4 },
      library = { { kind = 'map', name = 'Seton\'s Clutch', received = 2097152, total = 0 } } })";
    EXPECT_EQ(Str("return Heading(" + sources + ")"), "FAF GAME FILES  3/12  +2");
    EXPECT_EQ(
      Str("return Field(" + sources + ", 'tip')"),
      "FAF game files: textures.nx2 (file 3 of 12), 150.0 MB of 300.0 MB (50 %)\n"
      "Update 2026.12.990: scfa-re-windows-x64.zip, 0 KB of 0 KB (25 %)\n"
      "Map: Seton's Clutch, 2.0 MB"
    );
    // A map alone, its size not known: what came so far, no fill.
    EXPECT_EQ(
      Str(
        "return Field({ library = { { kind = 'map', name = 'X', received = 2097152, total = 0 } } }, "
        "'amount')"
      ),
      "2.0 MB"
    );
    EXPECT_EQ(
      Str(
        "return Field({ library = { { kind = 'map', name = 'X', received = 1, total = 0 } } }, "
        "'fraction')"
      ),
      "nil"
    );
  }

  TEST_F(
    LuaLauncherDownloads,
    AlmostDoneIsNotAHundred
  )
  {
    EXPECT_EQ(Num("return Percent(999, 1000)"), 99.0);
    EXPECT_EQ(Num("return Percent(1000, 1000)"), 100.0);
    EXPECT_EQ(Str("return tostring(Percent(5, 0))"), "nil");
    EXPECT_EQ(Str("return Bytes(1288490188)"), "1.20 GB");
  }

  TEST_F(
    LuaLauncherDownloads,
    AReplaysGameFilesNameTheirVersion
  )
  {
    EXPECT_EQ(
      Str(
        "return Heading({ files = { state = 'working', key = 'faf-3810', item = 'lua.nx2', index = 1, count = 1 } })"
      ),
      "GAME FILES 3810 FOR A REPLAY"
    );
  }

  TEST_F(
    LuaLauncherDownloads,
    AFeaturedModsGameFilesNameTheMod
  )
  {
    EXPECT_EQ(
      Str(
        "return Heading({ files = { state = 'working', key = 'mod-coop', item = 'lobby.cop', index = 1, count = 2 } })"
      ),
      "CO-OP GAME FILES  1/2"
    );
    EXPECT_EQ(
      Str(
        "return Heading({ files = { state = 'working', key = 'mod-tutorials', item = 'init_tutorials.lua', "
        "index = 1, count = 1 } })"
      ),
      "TUTORIALS GAME FILES"
    );
  }
} // namespace
