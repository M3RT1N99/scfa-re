// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2026 Draiget and contributors. Source-available; see LICENSE.
// The buttons of the touch scheme Griff in FAF's UI (data/scfa/modules/lua/ui/griff/griffhud.lua): Time and a replay's
// timeline bar. FAF's controls, layout and skin are stand-ins that take whatever is asked of them.

#include <fstream>
#include <iterator>
#include <string>
#include <gtest/gtest.h>

#include "LuaTestSupport.h"

namespace
{
  class LuaGriffHud : public scfa_lua_tests::LuaFixture
  {
  protected:
    void SetUp() override
    {
      Run(R"(
        local StandIn = {}
        local function New() return setmetatable({}, StandIn) end
        buttons = {}
        StandIn.__index = New
        StandIn.__call = New
        StandIn.__newindex = function(control, key, value)
          rawset(control, key, value)
          if key == 'name' then buttons[value] = control end
        end

        -- FAF's bar (replay_timeline.lua), which comes up while the mouse is at the screen's bottom or it is pinned.
        bar = {pinned = false}
        function bar.Toggle() bar.pinned = not bar.pinned end
        function MouseSeenByTheBar() return (rawget(bar, 'GetMouseScreenPos') or GetMouseScreenPos)()[2] end

        local files = {['/lua/ui/game/replay_timeline.lua'] = bar}
        function DiskGetFileInfo(name) return files[name] end
        function import(name) return files[name] or New() end
        function SessionIsReplay() return true end
        function GetMouseScreenPos() return {800, 1070} end
        function Griff_Wanted() return griff end
        function Sound() end
        function PlaySound() end)");
      LoadHud();
      Run("griff = true Create(import('the parent'))");
    }

    /** Loads griffhud.lua, which imports what `import` gives at that time. */
    void LoadHud()
    {
      const std::string path = std::string(SCFA_GRIFF_LUA_DIR) + "/griffhud.lua";
      std::ifstream in(path, std::ios::binary);
      ASSERT_TRUE(in.good()) << path;
      Run(std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()));
    }
  };

  // The mouse is where the last finger was, so a map moved down to the screen's bottom opened the bar.
  TEST_F(
    LuaGriffHud,
    AFingerAtTheBottomLeavesTheTimelineBarAlone
  )
  {
    EXPECT_EQ(Num("return MouseSeenByTheBar()"), 0);
    // The scheme that plays the fingers as the mouse has no Time: there the bottom opens the bar.
    Run("griff = false");
    EXPECT_EQ(Num("return MouseSeenByTheBar()"), 1070);
  }

  TEST_F(
    LuaGriffHud,
    TimeOpensTheTimelineBarAndPutsItAway
  )
  {
    Run("buttons.timeline:HandleEvent({Type = 'ButtonPress'})");
    EXPECT_TRUE(Bool("return bar.pinned"));
    Run("buttons.timeline:HandleEvent({Type = 'ButtonRelease'})");
    EXPECT_TRUE(Bool("return bar.pinned"));
    Run("buttons.timeline:HandleEvent({Type = 'ButtonPress'})");
    EXPECT_FALSE(Bool("return bar.pinned"));
  }

  // Putting an action in or out makes the key actions' rows anew; a failure there costs them alone, as when the rail
  // is made, instead of leaving destroyed rows for each frame to show, which stops the rail.
  TEST_F(
    LuaGriffHud,
    KeyActionsThatFailWhenMadeAnewCostThemAlone
  )
  {
    Run(R"(
      local others = import
      keys = {
        Pinned = function()
          if failing then error('no actions') end
          return {}
        end,
        Open = function(changed) changed() end,
      }
      function import(name)
        if name == '/scfa/modules/lua/ui/griff/griffkeys.lua' then return keys end
        return others(name)
      end
      function WARN(text) warned = text end)");
    LoadHud();
    Run("Create(import('the parent'))");
    Run("failing = true buttons.keys:HandleEvent({Type = 'ButtonPress'})");
    EXPECT_TRUE(Bool("return warned ~= nil and string.find(warned, 'no actions') ~= nil"));
  }
} // namespace
