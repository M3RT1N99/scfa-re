// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2026 Draiget and contributors. Source-available; see LICENSE.
// The mass fabricators' panel keeps clear of the game's tabs (data/scfa/lua/ui/game/massfabs.lua).

#include <fstream>
#include <iterator>
#include <string>

#include <gtest/gtest.h>

#include "LuaTestSupport.h"

namespace
{
  // FAF's file as far as the hook sees it: its locals, and a panel 104 wide it puts where the player had it. A window
  // `wide` units across at `scale`, with the tabs, 180 by 72 units, at its top centre.
  constexpr const char* kFafsFile = R"(
    local function Value(first)
      local value = { [1] = first }
      function value:Set(to) self[1] = to end
      return setmetatable(value, { __call = function(self)
        return type(self[1]) == 'function' and self[1]() or self[1]
      end })
    end
    local function Control(left, top, width, height)
      local control = { Left = Value(left), Top = Value(top), Width = Value(width), Height = Value(height) }
      control.Right = Value(function() return control.Left() + control.Width() end)
      control.Bottom = Value(function() return control.Top() + control.Height() end)
      function control:DisableHitTest() end
      return control
    end
    local LayoutHelpers = {
      ScaleNumber = function(number) return math.floor(number * scale) end,
      FillParent = function(control, parent) control.Left:Set(parent.Left) control.Top:Set(parent.Top) end,
      AtTopIn = function(control, parent, offset)
        control.Top:Set(function() return parent.Top() + math.floor(offset * scale) end)
      end,
    }
    local Group = function() return Control(0, 0, 0, 0) end
    function import()
      return { controls = { parent = Control((wide - 180) / 2 * scale, 0, 180 * scale, 72 * scale) } }
    end
    function Create(parent)
      local panel = Control(0, 0, 104 * scale, 72 * scale)
      panel.DefaultWidth = 104
      function panel:_LoadPosition() return { left = saved or 500 } end
      return panel
    end
    function Screen() return Control(0, 0, wide * scale, 600 * scale) end
  )";

  class LuaMassFabs : public scfa_lua_tests::LuaFixture
  {
  protected:
    /// Makes the panel in a window so wide at UI Scale `scale`, dragged to `saved` before; `left` and `top` are its
    /// edges in units.
    void Panel(
      const std::string& wide,
      const std::string& scale,
      const std::string& saved = "nil"
    )
    {
      std::ifstream in(SCFA_HOOK_LUA_DIR "/ui/game/massfabs.lua", std::ios::binary);
      EXPECT_TRUE(in.good());
      const std::string hook{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
      Run("wide, scale, saved = " + wide + ", " + scale + ", " + saved);
      Run(kFafsFile + hook);
      Run("panel = Create(Screen()) left = panel.Left() / scale top = panel.Top() / scale");
    }
  };
} // namespace

TEST_F(
  LuaMassFabs,
  APanelClearOfTheTabsStaysWhereItWas
)
{
  Panel("1920", "1");
  EXPECT_EQ(Num("return left"), 500);
  EXPECT_EQ(Num("return top"), 4);
  Panel("1920", "1", "1100"); // the player's own place, right of the tabs
  EXPECT_EQ(Num("return left"), 1100);
  EXPECT_EQ(Num("return top"), 4);
}

TEST_F(
  LuaMassFabs,
  APhonesPanelGoesBesideTheTabs
)
{
  for (const char* const scale : {"1", "2"}) {
    Panel("1236", scale);
    EXPECT_EQ(Num("return left"), 416) << scale; // the tabs begin at 528
    EXPECT_EQ(Num("return top"), 4) << scale;
  }
}

TEST_F(
  LuaMassFabs,
  WithoutRoomBesideThemItGoesBelow
)
{
  Panel("1000", "2"); // between 348, the economy panel's end, and 410 are 62 of its 104
  EXPECT_EQ(Num("return left"), 448);
  EXPECT_EQ(Num("return top"), 76);
}
