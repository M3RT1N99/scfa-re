// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2026 Draiget and contributors. Source-available; see LICENSE.
// FAF's key actions of the touch scheme Griff (data/scfa/modules/lua/ui/griff/griffkeys.lua): what a tap runs and which
// stand in the rail. FAF's controls and layout are stand-ins that take whatever is asked of them.

#include <fstream>
#include <iterator>
#include <string>
#include <gtest/gtest.h>

#include "LuaTestSupport.h"

namespace
{
  class LuaGriffKeys : public scfa_lua_tests::LuaFixture
  {
  protected:
    void SetUp() override
    {
      Run(R"(
        local StandIn = {}
        local function New() return setmetatable({}, StandIn) end
        StandIn.__index = New
        StandIn.__call = New

        -- FAF's actions, its Distribute orders, which takes the orders of the unit nearest the mouse, and the profile.
        actions = {
          spreadattack = {action = 'by the mouse'},
          select_air = {action = 'UI_SelectByCategory AIR'},
          select_land = {action = 'UI_SelectByCategory LAND'},
        }
        distribute = {DistributeOrders = function(clear)
          spread = (rawget(distribute, 'GetMouseWorldPos') or GetMouseWorldPos)()
          if broken then error('no such unit') end
        end}
        profile, saves = {}, 0
        local files = {
          ['/lua/keymap/keymapper.lua'] = {GetKeyActions = function() return actions end},
          ['/lua/ui/game/hotkeys/distribute-queue.lua'] = distribute,
          ['/lua/ui/controls/popups/popup.lua'] = {Popup = function() return popup end},
          ['/scfa/modules/lua/ui/uiscale.lua'] = {Fitted = function(width, height, build) return build() end},
          ['/lua/user/prefs.lua'] = {
            GetFromCurrentProfile = function(key) return profile[key] end,
            SetToCurrentProfile = function(key, value) profile[key] = value end,
          },
        }
        function import(name) return files[name] or New() end
        -- FAF's popup, as far as the panel closes it.
        popup = {closed = 0, OnClosed = function(self) self.closed = self.closed + 1 end}
        function popup:Close() self:OnClosed() end
        function GetFrame() return New() end
        function SavePreferences() saves = saves + 1 end
        function ConExecute(command) ran = command end
        function WARN(text) warned = text end
        function GetMouseWorldPos() return 'the last finger' end
        categories = {FACTORY = 'factories'}
        function EntityCategoryFilterOut(category, units) return units end
        function GetSelectedUnits() return selected end
        function Unit(place, orders)
          return {
            GetPosition = function() return place end,
            GetCommandQueue = function()
              local queue = {}
              for at = 1, orders do queue[at] = at end
              return queue
            end,
          }
        end
        function Names()
          local names = {}
          for _, action in Pinned() do table.insert(names, action[1]) end
          return table.concat(names, ' ')
        end)");
      const std::string path = std::string(SCFA_GRIFF_LUA_DIR) + "/griffkeys.lua";
      std::ifstream in(path, std::ios::binary);
      ASSERT_TRUE(in.good()) << path;
      Run(std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()));
    }
  };

  TEST_F(
    LuaGriffKeys,
    ATapRunsTheActionAsItsKeyDoes
  )
  {
    Run("Run('select_air')");
    EXPECT_EQ(Str("return ran"), "UI_SelectByCategory AIR");
  }

  // The mouse is where the last finger was, on the button itself.
  TEST_F(
    LuaGriffKeys,
    SpreadAttackTakesTheOrdersOfTheUnitWithTheMost
  )
  {
    Run("selected = {Unit('near the button', 1), Unit('far', 3), Unit('further', 2)} Run('spreadattack')");
    EXPECT_EQ(Str("return spread"), "far");
    // FAF's own key G keeps the mouse's place, also after a failure here.
    EXPECT_TRUE(Bool("return rawget(distribute, 'GetMouseWorldPos') == nil"));
    Run("broken = true Run('spreadattack')");
    EXPECT_TRUE(Bool("return rawget(distribute, 'GetMouseWorldPos') == nil and warned ~= nil"));
    // Without orders, or a selection, FAF says that there is nothing to distribute.
    Run("broken = false selected = nil Run('spreadattack')");
    EXPECT_EQ(Str("return spread"), "the last finger");
  }

  TEST_F(
    LuaGriffKeys,
    ARestPutsAnActionInTheRailOrTakesItOutAndTheProfileKeepsThem
  )
  {
    EXPECT_EQ(Str("return Names()"), "spreadattack");
    EXPECT_TRUE(Bool("return Pin('select_land')"));
    EXPECT_TRUE(Bool("return Pin('select_air')"));
    EXPECT_EQ(Str("return Names()"), "spreadattack select_land select_air");
    EXPECT_FALSE(Bool("return Pin('spreadattack')"));
    EXPECT_EQ(Str("return Names()"), "select_land select_air");
    EXPECT_EQ(Num("return saves"), 3);
    // With all taken out the rail stays empty: the first ones are only for a profile that chose none yet.
    Run("Pin('select_land') Pin('select_air')");
    EXPECT_EQ(Str("return Names()"), "");
    // An action of the profile's that this FAF or the panel doesn't have is left out.
    Run("profile.scfa_griff_keys = {'select_air', 'gone', 'select_radars'}");
    EXPECT_EQ(Str("return Names()"), "select_air");
  }

  // FAF hides its UI while a mission's scene runs (griffhud.lua, Frame), and the panel lay over the prologue.
  TEST_F(
    LuaGriffKeys,
    TheOpenPanelIsPutAwayOnce
  )
  {
    Run("Close()");
    EXPECT_EQ(Num("return popup.closed"), 0.0);
    Run("actions = {} Open(function() end) Close() Close()");
    EXPECT_EQ(Num("return popup.closed"), 1.0);
  }

  TEST_F(
    LuaGriffKeys,
    AFullRailTakesNoMore
  )
  {
    Run(R"(
      profile.scfa_griff_keys = {}
      for _, name in {'soft_stop', 'rename', 'suicide', 'select_all', 'select_naval', 'track_unit', 'cam_free'} do
        actions[name] = {action = name}
        Pin(name)
      end)");
    EXPECT_FALSE(Bool("return Pin('select_air')"));
    EXPECT_EQ(Str("return Names()"), "soft_stop rename suicide select_all select_naval track_unit cam_free");
  }
} // namespace
