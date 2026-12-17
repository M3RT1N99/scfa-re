// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2026 Draiget and contributors. Source-available; see LICENSE.
// The Advanced section of Options > Video (data/scfa/lua/options/optionslogic.lua, ScfaGroupAdvanced): the original
// game's entries first, then one header and this engine's graphics additions, the Visual preset first. The header's
// text comes from the launcher's optionhelp.lua in the player's language. The engine appends the hook to FAF's
// optionslogic.lua; the tests run it after stand-ins for what it takes from FAF's file.

#include <fstream>
#include <iterator>
#include <string>
#include <gtest/gtest.h>

#include "LuaTestSupport.h"

namespace
{
  std::string ReadFile(
    const std::string& path
  )
  {
    std::ifstream in(path, std::ios::binary);
    EXPECT_TRUE(in.good()) << path;
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
  }

  /** `text` as a Lua string literal (Lua 5.0 has no long brackets with levels). */
  std::string Quoted(
    const std::string& text
  )
  {
    std::string out = "\"";
    for (const char c : text) {
      switch (c) {
      case '\\':
        out += "\\\\";
        break;
      case '"':
        out += "\\\"";
        break;
      case '\n':
        out += "\\n";
        break;
      case '\r':
        out += "\\r";
        break;
      default:
        out += c;
      }
    }
    return out + "\"";
  }

  class LuaOptionsAdvanced : public scfa_lua_tests::LuaFixture
  {
  protected:
    void SetUp() override
    {
      const std::string help = ReadFile(std::string(SCFA_LAUNCHER_LUA_DIR) + "/optionhelp.lua");
      const std::string hook = ReadFile(std::string(SCFA_HOOK_LUA_DIR) + "/options/optionslogic.lua");
      // optionhelp.lua as the game imports it: a module of its own, reading __language from the globals.
      Run(
        "local chunk = assert(loadstring(" + Quoted(help) +
        "))\n"
        R"(
        help = setmetatable({}, { __index = _G })
        setfenv(chunk, help)
        chunk()
        helpBroken = false
        function import(path)
          if path == '/scfa/modules/lua/ui/launcher/optionhelp.lua' then
            if helpBroken then error('no such module') end
            return help
          end
          return {}
        end
        -- What the hook takes from FAF's optionslogic.lua.
        optionItemMap = {}
        function GetOptionsData() return {} end
        function SetValue() end
        function SetCustomData() end
        function Item(key, extra)
          local item = extra or {}
          item.key = key
          item.title = key
          item.type = item.type or 'toggle'
          return item
        end
        -- The tab's keys in order, '#' for a header.
        function Keys(video)
          local out = ''
          for _, item in video.items do
            out = out .. (item.type == 'header' and '#' or item.key) .. ' '
          end
          return out
        end
        function Header(video)
          for _, item in video.items do
            if item.type == 'header' then return item end
          end
        end)"
      );
      Run(hook);
      // A Video tab as GetOptionsData leaves it before the grouping: FAF's entries, the registry's features placed
      // after their neighbours, and options.lua blocks marked advanced.
      Run(R"(
        function Tab()
          return { items = {
            Item('primary_adapter'),
            Item('fidelity'),
            Item('ambient_occlusion', { renderFeature = true }),
            Item('vsync'),
            Item('graphics_api'),
            Item('fps_limit', { renderFeature = true }),
            Item('hdr', { advanced = true }),
            Item('scfa_visual_preset', { renderFeature = true }),
            Item('bloom_render'),
            Item('interface_text'),
          } }
        end)");
    }
  };

  TEST_F(
    LuaOptionsAdvanced,
    TheAdditionsFollowTheOriginalEntriesUnderOneHeaderVisualPresetFirst
  )
  {
    Run("video = Tab() ScfaGroupAdvanced(video)");
    EXPECT_EQ(
      Str("return Keys(video)"),
      "primary_adapter fidelity vsync fps_limit graphics_api bloom_render interface_text "
      "# scfa_visual_preset ambient_occlusion hdr "
    );
    // FAF's headers carry an empty key and default; the screens look items up by key.
    EXPECT_EQ(Str("return Header(video).key"), "");
    EXPECT_EQ(Str("return Header(video).default"), "");
  }

  // Every options sync for a new graphics API groups the tab again.
  TEST_F(
    LuaOptionsAdvanced,
    GroupingAgainKeepsOneHeader
  )
  {
    Run("video = Tab() ScfaGroupAdvanced(video) ScfaGroupAdvanced(video)");
    EXPECT_EQ(
      Str("return Keys(video)"),
      "primary_adapter fidelity vsync fps_limit graphics_api bloom_render interface_text "
      "# scfa_visual_preset ambient_occlusion hdr "
    );
  }

  TEST_F(
    LuaOptionsAdvanced,
    ATabWithoutAdditionsGetsNoHeader
  )
  {
    Run(
      "video = { items = { Item('fidelity'), Item('vsync'), Item('fps_limit', { renderFeature = true }) } }"
      " ScfaGroupAdvanced(video)"
    );
    EXPECT_EQ(Str("return Keys(video)"), "fidelity vsync fps_limit ");
  }

  TEST_F(
    LuaOptionsAdvanced,
    TheHeaderIsInThePlayersLanguage
  )
  {
    const std::string english = "Advanced: added by this engine, some lower the frame rate";
    Run("__language = 'us' video = Tab() ScfaGroupAdvanced(video)");
    EXPECT_EQ(Str("return Header(video).title"), english);
    Run("__language = 'ru' video = Tab() ScfaGroupAdvanced(video)");
    EXPECT_NE(Str("return Header(video).title"), english);
    EXPECT_EQ(Num("return string.byte(Header(video).title, 1)"), 208.0); // Cyrillic, UTF-8 lead byte 0xD0
    // A language without a text, and no optionhelp.lua at all: English.
    Run("__language = 'xx' video = Tab() ScfaGroupAdvanced(video)");
    EXPECT_EQ(Str("return Header(video).title"), english);
    Run("__language = 'ru' helpBroken = true video = Tab() ScfaGroupAdvanced(video)");
    EXPECT_EQ(Str("return Header(video).title"), english);
  }

  // data/scfa/lua/options/options.lua wraps the game's own setter of the display option, which the options call at the
  // start: an error there leaves every option after it unset.
  TEST_F(
    LuaOptionsAdvanced,
    TheDisplayOptionStillCallsTheGamesSetter
  )
  {
    const std::string hook = ReadFile(std::string(SCFA_HOOK_LUA_DIR) + "/options/options.lua");
    const std::size_t from = hook.find("-- Windowed Menu & Lobby");
    ASSERT_NE(from, std::string::npos);
    const std::size_t to = hook.find("\nend", from);
    ASSERT_NE(to, std::string::npos);
    Run(R"(
      applied = nil
      options = { video = { items = {
        { key = 'primary_adapter', set = function(key, value, startup) applied = value end },
        { key = 'vsync' },
        { key = 'lock_fullscreen_cursor_to_window' },
      } } }
      function HasOptionKey(items, key) return false end
    )");
    Run(hook.substr(from, to + 4 - from));
    Run("options.video.items[1].set('primary_adapter', 5, true)");
    EXPECT_EQ(Num("return applied"), 5.0);
  }
} // namespace
