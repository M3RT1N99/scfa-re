// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2026 Draiget and contributors. Source-available; see LICENSE.
// The engine's hook of FAF's /lua/ui/game/orders.lua (data/scfa/lua/ui/game/orders.lua): the attack-move button for
// factories. The engine appends the hook to FAF's file, so the test runs a stand-in for it with the hook after it.

#include <fstream>
#include <iterator>
#include <string>
#include <gtest/gtest.h>

#include "LuaTestSupport.h"

namespace
{
  class LuaOrdersHook : public scfa_lua_tests::LuaFixture
  {
  protected:
    void SetUp() override
    {
      const std::string path = std::string(SCFA_HOOK_LUA_DIR) + "/ui/game/orders.lua";
      std::ifstream in(path, std::ios::binary);
      ASSERT_TRUE(in.good()) << path;
      const std::string hook(std::istreambuf_iterator<char>(in), {});
      // FAF makes the buttons anew for each selection, its attack-move off but for mobile units; none while its panel
      // shows something else.
      Run(
        R"(
        local Category = {}
        local function New(name) return setmetatable({name = name}, Category) end
        Category.__mul = function(one, other) return New(one.name .. ' ' .. other.name) end
        categories = {STRUCTURE = New('structure'), RALLYPOINT = New('rallypoint')}
        function EntityCategoryFilterDown(category, units)
          local found = {}
          for _, unit in units do
            if unit == 'destroyed' then error('a destroyed unit was filtered') end
            if unit == category.name then table.insert(found, unit) end
          end
          return found
        end
        function table.empty(list) return table.getn(list) == 0 end
        function IsDestroyed(unit) return unit == 'destroyed' end
        local orderCheckboxMap = false
        function SetAvailableOrders(orders, toggles, selection)
          orderCheckboxMap = {}
          if orders then
            orderCheckboxMap['AttackMove'] = {Enable = function() enabled = true end}
          end
        end
        function Offered(orders, selection)
          enabled = false
          SetAvailableOrders(orders, {}, selection)
          return enabled
        end
        )" +
        hook
      );
    }
  };

  TEST_F(
    LuaOrdersHook,
    FactoriesAloneGetTheAttackMoveButton
  )
  {
    EXPECT_TRUE(Bool("return Offered({}, {'structure rallypoint'})"));
    EXPECT_TRUE(Bool("return Offered({}, {'structure rallypoint', 'structure rallypoint'})"));
    // With any other unit the button stays as FAF has it.
    EXPECT_FALSE(Bool("return Offered({}, {'a tank', 'structure rallypoint'})"));
    EXPECT_FALSE(Bool("return Offered({}, {'structure rallypoint', 'a power generator'})"));
    EXPECT_FALSE(Bool("return Offered({}, {'a power generator'})"));
    EXPECT_FALSE(Bool("return Offered({}, {})"));
    // FAF's panel also gets no selection at all, and a selection without orders.
    EXPECT_FALSE(Bool("return Offered({}, nil)"));
    EXPECT_FALSE(Bool("return Offered(nil, {'structure rallypoint'})"));
    // A unit destroyed while the panel is made anew is left out, as FAF's own orders leave it out.
    EXPECT_TRUE(Bool("return Offered({}, {'structure rallypoint', 'destroyed'})"));
    EXPECT_FALSE(Bool("return Offered({}, {'destroyed'})"));
  }
} // namespace
