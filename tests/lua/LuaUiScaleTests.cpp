// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2026 Draiget and contributors. Source-available; see LICENSE.
// Run the launcher's and game's scale transitions without a window.

#include <fstream>
#include <iterator>
#include <string>

#include <gtest/gtest.h>

#include "LuaTestSupport.h"

namespace
{
  class LuaUiScale : public scfa_lua_tests::LuaFixture
  {
  protected:
    void SetUp() override
    {
      module = TextOf("/../uiscale.lua");
      Run(R"(
        profile = 1
        options = { ui_scale = 1.25, ui_scale_auto = false }
        active = false
        function SessionIsActive() return active end
        function GetNumRootFrames() return 0 end
        function LOG() end
        threads = {}
        function ForkThread(callback) table.insert(threads, callback) end
        function WaitSeconds() end
        battleOwnsScreen = false
        leaves = {}
        -- LayoutHelpers.ScaleNumber rounds down after applying the layout scale.
        function PointSize(points) return math.floor(layout * FontSize(points)) end
        function import(path)
          if path == '/lua/user/prefs.lua' then
            return {
              GetCurrentProfile = function() return profile end,
              GetFromCurrentProfile = function() return profile and options end,
              SetToCurrentProfile = function(key, value) options = value end,
            }
          elseif path == '/scfa/modules/lua/ui/launcher/battle.lua' then
            return {
              Leave = function(page)
                table.insert(leaves, page)
                return battleOwnsScreen
              end,
            }
          elseif path == '/lua/maui/layouthelpers.lua' then
            return {
              GetPixelScaleFactor = function() return layout end,
              ScaleNumber = function(number) return math.floor(number * layout) end,
              SetPixelScaleFactor = function(value) layout = value end,
            }
          elseif path == '/lua/ui/dialogs/hotstats.lua' then
            return { SetPixelScaleFactor = function(value) charts = value end }
          end
          return {}
        end
      )");
      Start();
    }

    /** The Lua file at `path` from the launcher's folder. */
    static std::string TextOf(
      const std::string& path
    )
    {
      std::ifstream in(SCFA_LAUNCHER_LUA_DIR + path, std::ios::binary);
      EXPECT_TRUE(in.good()) << path;
      return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    }

    /** Loads the module anew, as the game's start does. */
    void Start()
    {
      Run(module);
      Run("layout = StartupScale()");
    }

    std::string module;
  };

  // A window of 2316 by 1080 pixels on a phone that draws everything at 2.8125 of its size, and one of 3088 by 1440 at
  // 3.75: the same glass, sharper.
  constexpr const char* kPhone = R"(
    function Touch_Screen() return true end
    function Window(wide, high, display)
      function GetFrame() return { Width = function() return wide end, Height = function() return high end } end
      function GetDisplayScale() return display end
    end
    Window(2316, 1080, 2.8125)
    options = {}
  )";

  constexpr const char* kControls = R"(
    -- A control with a computed width of 100 units, as FAF's LayoutHelpers make it: slot 4 is the function.
    function Control(children)
      local width = { [4] = function() return 100 * layout end }
      function width:SetFunction(compute) self[4] = compute end
      local control = { Width = width, children = children or {} }
      function control:IsHidden() return self.hidden == true end
      function control:ApplyFunction(call)
        call(self)
        for _, child in self.children do child:ApplyFunction(call) end
      end
      return control
    end
    function Width(control) return rawget(control, 'Width')[4]() end
  )";

  TEST_F(
    LuaUiScale,
    ExistingProfileInheritsTheOldScaleOnlyOnce
  )
  {
    EXPECT_EQ(Num("return options.menu_scale"), 1.25);
    EXPECT_EQ(Num("return PointSize(16)"), 20);
    Run("options.ui_scale = 1");
    EXPECT_EQ(Num("return StartupScale()"), 1.25);
    Run("active = true");
    EXPECT_EQ(Num("return StartupScale()"), 1);
  }

  TEST_F(
    LuaUiScale,
    BackgroundBattleUsesMenuTextAndMatchRestoresHudEvenAtTheSameLayoutScale
  )
  {
    Run("active = true options.menu_text_scale = 1.5 BeginScreen(true)");
    EXPECT_EQ(Num("return PointSize(14)"), 21);
    Run("BeginScreen(false)");
    EXPECT_EQ(Num("return PointSize(14)"), 17);
    Run("BeginScreen(true)");
    EXPECT_EQ(Num("return PointSize(14)"), 21);
  }

  TEST_F(
    LuaUiScale,
    MenuTextFitsTheRowsAndCanFollowTheLayoutAgain
  )
  {
    Run("options.menu_scale = 1 options.menu_text_scale = 2 BeginScreen(true)");
    EXPECT_EQ(Num("return PointSize(14)"), 21);
    Run("options.menu_text_scale = 0 BeginScreen(true)");
    EXPECT_EQ(Num("return PointSize(14)"), 14);
    // A hand-edited profile: values that aren't numbers count as unset.
    Run("options.menu_scale = 'big' options.menu_text_scale = 'x' BeginScreen(true)");
    EXPECT_EQ(Num("return layout"), 1.25);
    EXPECT_EQ(Num("return PointSize(14)"), 17);
    EXPECT_EQ(Num("return options.ui_scale"), 1.25);
  }

  // The options dialog calls the `set` of both pre-game sizes when Apply is pressed: one rebuild follows, a frame
  // later, and none at startup or in a match; a background battle hands the rebuild to the launcher's return path.
  TEST_F(
    LuaUiScale,
    AChosenMenuSizeAppliesOnceAndOnlyInTheMenus
  )
  {
    Run("OnMenuChosen('menu_scale', 1.5, true)");
    EXPECT_EQ(Num("return table.getn(threads)"), 0.0);
    Run("BeginScreen(false) OnMenuChosen('menu_scale', 1.5)");
    EXPECT_EQ(Num("return table.getn(threads)"), 0.0);

    Run("BeginScreen(true) options.menu_scale = 1.5");
    Run("OnMenuChosen('menu_scale', 1.5) OnMenuChosen('menu_text_scale', 0)");
    EXPECT_EQ(Num("return table.getn(threads)"), 1.0);
    Run("threads[1]()");
    EXPECT_EQ(Str("return table.concat(leaves, ',')"), "Options");
    EXPECT_EQ(Num("return layout"), 1.5);

    // Over a background battle the launcher's return path rebuilds, so the scale isn't applied here.
    Run("threads = {} battleOwnsScreen = true options.menu_scale = 1 OnMenuChosen('menu_scale', 1) threads[1]()");
    EXPECT_EQ(Num("return layout"), 1.5);
  }

  TEST_F(
    LuaUiScale,
    APhonesFirstStartGetsItsSystemsScaleHoweverSharpItsScreenIs
  )
  {
    Run(kPhone);
    Start();
    // The profile keeps the step nearest the display's scale, the layout takes the largest the window has room for.
    EXPECT_EQ(Num("return options.menu_scale"), 3);
    EXPECT_EQ(Num("return layout"), 2.5);
    Run("options = {} Window(3088, 1440, 3.75)");
    Start();
    EXPECT_EQ(Num("return layout"), 3.5);
    // Without a touch screen the steps are FAF's, up to 200 %.
    Run("options = {} function Touch_Screen() return false end");
    Start();
    EXPECT_EQ(Num("return layout"), 2);
  }

  // A first start has no profile until the launcher's page has made one: nothing can be kept yet, and the page is
  // already as large as the player will find it afterwards.
  TEST_F(
    LuaUiScale,
    BeforeAProfileTheDisplayDecidesAndTheNewProfileKeepsIt
  )
  {
    Run(kPhone);
    Run("profile = nil");
    Start();
    EXPECT_EQ(Num("return layout"), 2.5);
    EXPECT_TRUE(Bool("return options.ui_scale == nil"));
    Run("profile = 1 Seed()");
    EXPECT_EQ(Num("return options.ui_scale"), 1.75)
      << "two thirds of the display's 2.8125, the lower of two steps as near";
    EXPECT_EQ(Num("return options.menu_scale"), 3);
    EXPECT_TRUE(Bool("return options.ui_scale_auto"));
    // What the player chose since stays.
    Run("options.menu_scale = 2 options.ui_scale_auto = false options.ui_scale = 1.5 Seed()");
    EXPECT_EQ(Num("return options.menu_scale"), 2);
    EXPECT_EQ(Num("return options.ui_scale"), 1.5);
  }

  // FAF's panels covered most of a phone's map at the scale its menus have.
  TEST_F(
    LuaUiScale,
    ATouchScreensMatchIsAtTwoThirdsOfTheMenusScale
  )
  {
    Run(kPhone);
    Run("Window(1544, 720, 1.875)");
    Start();
    EXPECT_EQ(Num("return layout"), 1.75);
    Run("BeginScreen(false)");
    EXPECT_EQ(Num("return layout"), 1.25);
    EXPECT_EQ(Num("return options.ui_scale"), 1.25);
    // The same glass, drawn twice as fine.
    Run("options = {} Window(3088, 1440, 3.75)");
    Start();
    Run("BeginScreen(false)");
    EXPECT_EQ(Num("return layout"), 2.5);
    // A screen of another sharpness, and the player's own choice, which stays.
    Run("OnDisplayScaleChanged(1.875)");
    EXPECT_EQ(Num("return layout"), 1.25);
    Run("options.ui_scale = 2 OnChosen(2) threads[table.getn(threads)]()");
    EXPECT_EQ(Num("return layout"), 2);
    EXPECT_FALSE(Bool("return options.ui_scale_auto"));
    // With a mouse the match has the display's scale, as the menus.
    Run("options = {} function Touch_Screen() return false end Window(3840, 2160, 1.5)");
    Start();
    Run("BeginScreen(false)");
    EXPECT_EQ(Num("return layout"), 1.5);
    EXPECT_EQ(Num("return options.menu_scale"), 1.5);
  }

  // A phone's profile from before the match had a scale of its own followed the display at the menus' scale: the next
  // start gives the match two thirds of it and leaves the menus as they were.
  TEST_F(
    LuaUiScale,
    APhonesProfileThatFollowsTheDisplayTakesTheMatchsScaleAtTheNextStart
  )
  {
    Run(kPhone);
    Run("options = { ui_scale = 3, menu_scale = 3, ui_scale_auto = true }");
    Start();
    Run("Seed()");
    EXPECT_EQ(Num("return options.ui_scale"), 1.75);
    EXPECT_EQ(Num("return options.menu_scale"), 3);
    EXPECT_TRUE(Bool("return options.ui_scale_auto"));
    // 1080 lines at 1.75 are 617 of FAF's pixels: not a low window (the campaign speaker's hook asks for touch too).
    Run("BeginScreen(false)");
    EXPECT_EQ(Num("return layout"), 1.75);
  }

  TEST_F(
    LuaUiScale,
    TheScoreScreenGetsAScaleThatFitsItAndTheNextScreenTheChosenOne
  )
  {
    Run(kPhone);
    Start();
    Run("BeginScreen(false) BeginScore()");
    EXPECT_FLOAT_EQ(Num("return layout"), 1080.0 / 768.0);
    EXPECT_TRUE(Bool("return charts == layout"));
    Run("BeginScreen(true)");
    EXPECT_EQ(Num("return layout"), 2.5);
    // A window with room for it keeps the player's scale.
    Run("Window(3840, 2160, 2) options.ui_scale = 2 BeginScreen(false) BeginScore()");
    EXPECT_EQ(Num("return layout"), 2);
  }

  // FAF's dialogs with one layout for every window are laid out at the scale that fits and keep it, whatever is worked
  // out later and whatever scale the interface has then.
  TEST_F(
    LuaUiScale,
    ADialogLargerThanTheWindowIsLaidOutToFitAndStaysSo
  )
  {
    Run(kPhone);
    Run(kControls);
    Start();
    Run("button = Control() dialog = Fitted(800, 600, function() built = layout return Control({ button }) end)");
    EXPECT_FLOAT_EQ(Num("return built"), 1.8);
    EXPECT_EQ(Num("return layout"), 2.5);
    EXPECT_EQ(Num("return Width(dialog)"), 180);
    EXPECT_EQ(Num("return Width(button)"), 180);
    Run("layout = 1");
    EXPECT_EQ(Num("return Width(button)"), 180);

    // What FAF adds to it a frame later gets the same scale.
    Run("AddFitted(dialog, function() late = Control() table.insert(dialog.children, late) end)");
    EXPECT_EQ(Num("return Width(late)"), 180);

    // With room for it, and in a dialog that had it, the interface's scale stays.
    Run("layout = 2 roomy = Fitted(400, 300, function() return Control() end)");
    Run("AddFitted(roomy, function() table.insert(roomy.children, Control()) end)");
    EXPECT_EQ(Num("return Width(roomy)"), 200);
    EXPECT_EQ(Num("return Width(roomy.children[1])"), 200);
  }

  // The orders panel has one grid for the whole match. Its items kept the old scale's size, so at a smaller one the
  // second row, Overcharge among it, no longer fitted.
  TEST_F(
    LuaUiScale,
    AGridShowsAsManyItemsAtASmallerScale
  )
  {
    Run(kControls);
    Run("options.ui_scale = 1.5 BeginScreen(false)");
    // What FAF's grid.lua does with the items' size, and the hook after it.
    Run(R"(
      ScaleNumber = import('/lua/maui/layouthelpers.lua').ScaleNumber
      Grid = {
        __init = function(self, parent, width, height)
          self._itemWidth, self._itemHeight = ScaleNumber(width), ScaleNumber(height)
        end,
        EndBatch = function(self) self.shown = math.floor(Width(self) / self._itemWidth) end,
      }
    )");
    Run(TextOf("/../../../../lua/maui/grid.lua"));
    Run(R"(
      grid = Control()
      for name, method in Grid do grid[name] = method end
      grid:__init(nil, 50, 50)
      grid:EndBatch()
    )");
    EXPECT_EQ(Num("return grid.shown"), 2);

    Run("function GetNumRootFrames() return 1 end function GetFrame() return Control({ grid }) end");
    Run("options.ui_scale = 1.25 Apply(1.25)");
    EXPECT_EQ(Num("return layout"), 1.25);
    EXPECT_EQ(Num("return grid._itemWidth"), 62);
    EXPECT_EQ(Num("return grid.shown"), 2);
  }

  // A grid of a fixed size keeps how many items fit cached, and a hidden grid's items would draw over its hidden panel.
  TEST_F(
    LuaUiScale,
    AFixedSizeGridCountsItsItemsAgainAndAHiddenOneIsLaidOutWhenShown
  )
  {
    Run(kControls);
    Run("options.ui_scale = 1.5 BeginScreen(false)");
    // FAF's grid.lua as far as the count goes: lazy vars that work it out when set and then tell OnDirty, which lays
    // the items out.
    Run(R"(
      ScaleNumber = import('/lua/maui/layouthelpers.lua').ScaleNumber
      function Cached(compute)
        local var = {}
        function var:Set(f)
          self.value = f()
          if self.OnDirty then self:OnDirty() end
        end
        var:Set(compute)
        return var
      end
      Grid = {
        __init = function(self, parent, width, height)
          self._itemWidth, self._itemHeight = ScaleNumber(width), ScaleNumber(height)
          self._visible = {
            Horz = Cached(function() return math.floor(self.Width() / self._itemWidth) end),
            Vert = Cached(function() return math.floor(self.Height() / self._itemHeight) end),
          }
          self._visible.Horz.OnDirty = function() self.laidOut = (self.laidOut or 0) + 1 end
        end,
        EndBatch = function(self) self.shown = self._visible.Horz.value end,
      }
    )");
    Run(TextOf("/../../../../lua/maui/grid.lua"));
    Run(R"(
      function Fixed(size) return setmetatable({ size }, { __call = function(var) return var[1] end }) end
      function FixedGrid()
        local grid = Control()
        grid.Width, grid.Height = Fixed(150), Fixed(40)
        for name, method in Grid do grid[name] = method end
        grid:__init(nil, 40, 40)
        grid:EndBatch()
        return grid
      end
      shown, hidden = FixedGrid(), FixedGrid()
      hidden.hidden = true
    )");
    EXPECT_EQ(Num("return shown.shown"), 2); // 150 / 60

    Run("function GetNumRootFrames() return 1 end function GetFrame() return Control({ shown, hidden }) end");
    Run("options.ui_scale = 1.25 Apply(1.25)");
    EXPECT_EQ(Num("return shown.shown"), 3); // 150 / 50
    EXPECT_EQ(Num("return hidden._visible.Horz.value"), 3);
    EXPECT_EQ(Num("return hidden.shown"), 2) << "laid out only once it is shown";
    EXPECT_EQ(Num("return hidden.laidOut or 0"), 0);
  }

  // FAF's orders panel hides itself in the five frames after a layout pass, and units selected by then left it hidden.
  TEST_F(
    LuaUiScale,
    TheSelectionComesBackOnceTheLastLayoutPassShowsTheOrders
  )
  {
    Run(R"(
      function IsDestroyed(unit) return unit.destroyed == true end
      unit = { IsDead = function() return false end }
      selection, selects = { unit }, 0
      function GetSelectedUnits() return selection end
      function SelectUnits(units)
        selection = units
        if units then selects = selects + 1 end
      end
      function WaitFrames(frames) waited = frames end
      KeepSelection(function() during = selection end)
      KeepSelection(function() end) -- a resize that changes the scale as well
      threads[1]()
    )");
    EXPECT_EQ(Num("return during and 1 or 0"), 0);
    EXPECT_EQ(Num("return selects"), 0);
    Run("threads[2]()");
    EXPECT_EQ(Num("return selects"), 1);
    EXPECT_EQ(Num("return selection[1] == unit and 1 or 0"), 1);
    EXPECT_GT(Num("return waited"), 5);

    // What the player selected in the meantime stays.
    Run("KeepSelection(function() end) other = {} selection = { other } threads[3]()");
    EXPECT_EQ(Num("return selection[1] == other and 1 or 0"), 1);

    // A unit of a match that ended during the wait is asked nothing, and the next pass doesn't keep it.
    Run(R"(
      gone = { destroyed = true, IsDead = function() error('a destroyed unit was asked') end }
      selection = { gone }
      KeepSelection(function() end)
      threads[4]()
      KeepSelection(function() end)
    )");
    EXPECT_TRUE(Bool("return selection == nil"));
    EXPECT_EQ(Num("return table.getn(threads)"), 4);
  }

  TEST_F(
    LuaUiScale,
    ADialogThatFailsToBuildLeavesTheInterfacesScale
  )
  {
    Run(kPhone);
    Start();
    EXPECT_NE(ErrorOf("Fitted(800, 600, function() error('no file') end)").find("no file"), std::string::npos);
    EXPECT_EQ(Num("return layout"), 2.5);
  }
} // namespace
