// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
// The buttons of the touch scheme Griff in FAF's UI (data/scfa/modules/lua/ui/griff/griffhud.lua): Time and a replay's
// timeline bar, the key actions' rows, the draft's tick with Plus's + and a pressed button's glow. FAF's controls,
// layout and skin are stand-ins that take whatever is asked of them.

#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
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

    /** Stand-ins for what Frame asks of the touch layer and the layout; the rail's looks are `looks`. */
    void StandInsForFrame()
    {
      Run(R"(
        -- The layout's sizes are stand-ins too, and so is the map's corner the tick stands at without the panels'
        -- anchors: what is reckoned with them is a stand-in.
        getmetatable(import('a size')).__sub = function(size) return size end
        looks = 0
        function Griff_Hud() return looks, 0, 0 end
        function Griff_DraftPlans() return 0 end
        function Griff_Escapes() return false end
        function Griff_Marked() end
        function Griff_HudPlaces(...) said = arg end
        anchors = {top = -1, left = -1})");
    }
  };

  // Each texture of the engine's own that the HUD names (/scfa/...) is in data/scfa, which the game mounts at /scfa:
  // without it a button is a plain square.
  TEST_F(
    LuaGriffHud,
    TheEnginesOwnTexturesAreInItsData
  )
  {
    Run(R"(
      named = {}
      local others = import
      local bitmaps = {
        Bitmap = function(parent, texture)
          if type(texture) == 'string' and string.find(texture, '^/scfa/') then
            named[texture] = true
          end
          return others('a bitmap')
        end,
      }
      function import(name)
        if name == '/lua/maui/bitmap.lua' then return bitmaps end
        return others(name)
      end)");
    LoadHud();
    Run("Create(import('the parent'))");
    std::istringstream names(
      Str("local list = {} for name in named do table.insert(list, name) end return table.concat(list, ';')")
    );
    const std::filesystem::path data = std::filesystem::path(SCFA_GRIFF_LUA_DIR) / ".." / ".." / ".." / "..";
    int found = 0;
    for (std::string name; std::getline(names, name, ';'); ++found) {
      EXPECT_TRUE(std::filesystem::is_regular_file(data / name.substr(std::string("/scfa/").size()))) << name;
    }
    EXPECT_GT(found, 0) << "the buttons' key frame";
  }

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

  // The touch layer does not know the builders' orders: where the tick with Plus's + does not show, the HUD says it
  // aside, which leaves a finger on its place to the map.
  TEST_F(
    LuaGriffHud,
    TheTickWithPlusTakesAFingerOnlyWhereItShows
  )
  {
    StandInsForFrame();
    Run(R"(
      local tickPlus = buttons.tickplus
      function tickPlus:Show() self.shown = true end
      function tickPlus:Hide() self.shown = false end)");
    Run("Frame({}, 0.1, anchors, false, false, false)");
    EXPECT_EQ(Num("return said.n"), 30);
    EXPECT_EQ(Num("return said[30]"), 1) << "the plans it queued would never be built";
    EXPECT_EQ(Num("return said[20]"), 0) << "the tick takes the finger";
    EXPECT_FALSE(Bool("return buttons.tickplus.shown"));
    Run("Frame({}, 0.1, anchors, false, false, true)");
    EXPECT_EQ(Num("return said[30]"), 0);
    EXPECT_TRUE(Bool("return buttons.tickplus.shown"));
  }

  // A key action runs at the press, which the touch layer doesn't hold: the press lights FAF's glow over its button at
  // its brightest, and it fades within a third of a second, so that the player sees the tap was taken.
  TEST_F(
    LuaGriffHud,
    AKeyActionLightsUpAtATapAndFades
  )
  {
    Run(R"(
      local others = import
      keys = {
        Pinned = function() return {{'spreadattack', 'Spread', 'attack'}} end,
        Run = function(name) ran = name end,
        Waiting = function() return waiting end,
      }
      function import(name)
        if name == '/scfa/modules/lua/ui/griff/griffkeys.lua' then return keys end
        return others(name)
      end)");
    LoadHud();
    Run("Create(import('the parent'))");
    StandInsForFrame();
    Run(R"(
      glow = buttons.spreadattack.glow
      function glow:SetAlpha(alpha) self.alpha = alpha end
      buttons.spreadattack:HandleEvent({Type = 'ButtonPress'}))");
    EXPECT_EQ(Str("return ran"), "spreadattack");
    EXPECT_NEAR(Num("return glow.alpha"), 0.4, 1e-6) << "the tap shows at once";
    Run("Frame({}, 0.1, anchors, false, false, false)");
    EXPECT_NEAR(Num("return glow.alpha"), 0.28, 1e-6) << "it fades";
    Run("for i = 1, 3 do Frame({}, 0.1, anchors, false, false, false) end");
    EXPECT_EQ(Num("return glow.alpha"), 0.0);
    // An action that waits for a tap on the map lights its button, or Keys where it has none in the rail.
    Run("waiting = 'spreadattack' Frame({}, 0.1, anchors, false, false, false)");
    EXPECT_TRUE(Bool("return buttons.spreadattack.lit == true and buttons.keys.lit == false"));
    Run("waiting = 'cap' Frame({}, 0.1, anchors, false, false, false)");
    EXPECT_TRUE(Bool("return buttons.spreadattack.lit == false and buttons.keys.lit == true"));
    Run("waiting = false Frame({}, 0.1, anchors, false, false, false)");
    EXPECT_TRUE(Bool("return buttons.spreadattack.lit == false and buttons.keys.lit == false"));
  }

  // A finger on Box lights its glow at its brightest at once, which a quick tap wouldn't reach rising from nothing, and
  // after the lift it fades from where it was.
  TEST_F(
    LuaGriffHud,
    AFingerOnBoxLightsItAtOnceAndItFadesAfterTheLift
  )
  {
    StandInsForFrame();
    Run(R"(
      glow = buttons.box.glow
      function glow:SetAlpha(alpha) self.alpha = alpha end
      looks = 1 -- a finger on Box
      Frame({}, 0.1, anchors, false, false, false))");
    EXPECT_NEAR(Num("return glow.alpha"), 0.4, 1e-6);
    Run("Frame({}, 0.1, anchors, false, false, false)");
    EXPECT_NEAR(Num("return glow.alpha"), 0.28, 1e-6) << "held, it pulses as FAF's";
    Run("looks = 0 Frame({}, 0.1, anchors, false, false, false)");
    EXPECT_NEAR(Num("return glow.alpha"), 0.16, 1e-6) << "lifted, it fades from where it was";
    Run("for i = 1, 2 do Frame({}, 0.1, anchors, false, false, false) end");
    EXPECT_EQ(Num("return glow.alpha"), 0.0);
  }

  // The rail is 212 by 150 at (10, 145), on a picture of 1280 by 768 whose lowest 120 are FAF's panels'.
  TEST_F(
    LuaGriffHud,
    TheRailStandsBesideAWindowOnItsPlace
  )
  {
    Run(R"(
      function Rail(windows, right, bottom, kept)
        local left, top = Stand(10, 145, 212, 150, 2, windows, kept or {{}}, right or 1280, bottom or 648)
        return left .. ' ' .. top
      end)");
    EXPECT_EQ(Str("return Rail({})"), "10 145");
    // The minimap where FAF opens it: the rail goes under it.
    EXPECT_EQ(Str("return Rail({0, 160, 250, 365})"), "10 367");
    // On a phone's low picture there is no room under it: right of it.
    EXPECT_EQ(Str("return Rail({0, 160, 250, 365}, 1280, 480)"), "252 145");
    // One that the player dragged away leaves it alone, also where it only touches it.
    EXPECT_EQ(Str("return Rail({800, 160, 1050, 365})"), "10 145");
    EXPECT_EQ(Str("return Rail({222, 160, 472, 365})"), "10 145");
    // Under the minimap lies the chat: right of the minimap, and with a third there under the chat.
    EXPECT_EQ(Str("return Rail({0, 160, 250, 365, 0, 370, 400, 600})"), "252 145");
    EXPECT_EQ(Str("return Rail({0, 160, 250, 300, 0, 310, 400, 480, 260, 100, 700, 290})"), "10 482");
    // A window over all of it: it stays, and its pieces step aside.
    EXPECT_EQ(Str("return Rail({0, 0, 1280, 768})"), "10 145");
    // A mission's speaker under the minimap, and the unit view under the rail's place there: right of the minimap.
    EXPECT_EQ(Str("return Rail({0, 160, 250, 365}, 1280, 648, {{0, 373, 250, 480}})"), "252 145");
    // Where the unit view may come leaves no place: it goes where that isn't now, and stays where it is.
    EXPECT_EQ(Str("return Rail({0, 160, 250, 365}, 1280, 648, {{0, 200, 700, 648}, {}})"), "10 367");
    EXPECT_EQ(Str("return Rail({0, 160, 250, 365}, 1280, 648, {{0, 200, 700, 648}, {0, 200, 700, 648}})"), "10 145");
  }

  // The rail in a layout that reckons: FAF's edges as MAUI's, values or functions of others, at a scale of its own.
  TEST_F(
    LuaGriffHud,
    TheRailMovesForTheMinimapAndGoesBackAtTheScaleOfThen
  )
  {
    Run(R"(
      scale = 1
      local others = import
      local Any = getmetatable(others('any'))
      local function Edge(value)
        return setmetatable({Set = function(edge, to) edge.value = to end},
          {__index = {value = value or 0}, __call = function(edge)
            return type(edge.value) == 'number' and edge.value or edge.value()
          end})
      end
      groups = {}
      local function Control()
        local control = {Left = Edge(), Top = Edge(), Width = Edge(), Height = Edge()}
        control.Right = Edge(function() return control.Left() + control.Width() end)
        control.Bottom = Edge(function() return control.Top() + control.Height() end)
        setmetatable(control, {__index = Any.__index, __newindex = Any.__newindex})
        return control
      end
      local layout = setmetatable({
        ScaleNumber = function(units) return units * scale end,
        AtLeftTopIn = function(control, parent, left, top)
          control.Left:Set(function() return parent.Left() + (left or 0) * scale end)
          control.Top:Set(function() return parent.Top() + (top or 0) * scale end)
        end,
        RightOf = function(control, left, gap)
          control.Left:Set(function() return left.Right() + (gap or 0) * scale end)
          control.Top:Set(left.Top)
        end,
        Below = function(control, above, gap)
          control.Left:Set(above.Left)
          control.Top:Set(function() return above.Bottom() + (gap or 0) * scale end)
        end,
        SetDimensions = function(control, width, height)
          control.Width:Set(function() return width * scale end)
          control.Height:Set(function() return height * scale end)
        end,
      }, {__index = Any.__index})
      unitView = Control()
      unitView.Width:Set(330)
      unitView.Height:Set(130)
      function IsDestroyed() return false end
      function import(name)
        if name == '/lua/maui/layouthelpers.lua' then return layout end
        if name == '/lua/maui/group.lua' then
          return {Group = function() table.insert(groups, Control()) return groups[table.getn(groups)] end}
        end
        if name == '/lua/maui/bitmap.lua' then return {Bitmap = Control} end
        if name == '/lua/ui/game/missiontext.lua' then return {controls = {movieBrackets = speaker or false}} end
        if name == '/lua/ui/game/unitview.lua' then return {controls = {bg = unitView}} end
        if name == '/scfa/modules/lua/ui/griff/griffkeys.lua' then
          return {Pinned = function() return {} end, Waiting = function() return false end}
        end
        if name == '/scfa/modules/lua/ui/griff/opened.lua' then
          return {Shows = function(control) return control.shown == true end}
        end
        return others(name)
      end)");
    LoadHud();
    StandInsForFrame();
    Run(R"(
      function Griff_DraftPlans() return -1 end
      picture = import('/lua/maui/group.lua').Group()
      picture.Width:Set(1280)
      picture.Height:Set(768)
      Create(picture)
      row = groups[2]
      function At(windows)
        Frame(windows or {}, 0.1, anchors, false, '', false, windows)
        return row.Left() .. ' ' .. row.Top()
      end
      minimap = {0, 160, 250, 365})");
    EXPECT_EQ(Str("return At()"), "10 145");
    EXPECT_EQ(Str("return At(minimap)"), "10 367");
    // A mission's speaker comes up under the minimap, and goes.
    EXPECT_EQ(
      Str(
        "speaker = import('/lua/maui/group.lua').Group() speaker.shown = true speaker.Top:Set(373) "
        "speaker.Width:Set(250) speaker.Height:Set(110) return At(minimap)"
      ),
      "252 145"
    );
    EXPECT_EQ(Str("speaker.shown = false return At(minimap)"), "10 367");
    // The minimap closed: the rail's own place, which goes with the interface's scale as before.
    EXPECT_EQ(Str("return At()"), "10 145");
    EXPECT_EQ(Str("scale = 2 return At()"), "20 290");
  }

  // opened.lua: the minimap is a window the player may keep open, a popup is not.
  TEST_F(
    LuaGriffHud,
    WhatThePlayerOpenedTellsItsWindowsApart
  )
  {
    const std::string path = std::string(SCFA_GRIFF_LUA_DIR) + "/opened.lua";
    std::ifstream in(path, std::ios::binary);
    ASSERT_TRUE(in.good()) << path;
    Run(std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()));
    Run(R"(
      function IsDestroyed() return false end
      function import() return {ModalBoxes = function() return {} end} end
      function Opened(left, top, right, bottom)
        local function Edge(at) return function() return at end end
        return {hidden = false, IsHidden = function(self) return self.hidden end, GetParent = function() end,
          Left = Edge(left), Top = Edge(top), Right = Edge(right), Bottom = Edge(bottom)}
      end
      minimap, popup = Opened(0, 160, 250, 365), Opened(400, 200, 800, 500)
      Add(minimap, false, true)
      Add(popup)
      function Said()
        local boxes, windows = Boxes()
        local text = table.getn(boxes) / 4 .. ' opened, windows'
        for _, value in windows do text = text .. ' ' .. value end
        return text
      end)");
    EXPECT_EQ(Str("return Said()"), "2 opened, windows 0 160 250 365");
    EXPECT_EQ(Str("minimap.hidden = true return Said()"), "1 opened, windows");
  }

  // The hook of FAF's windows: the rail moves beside each but the chat's, by the names FAF gives them.
  TEST_F(
    LuaGriffHud,
    TheChatIsNoWindowTheRailMovesBeside
  )
  {
    const std::string path = std::string(SCFA_HOOK_LUA_DIR) + "/maui/window.lua";
    std::ifstream in(path, std::ios::binary);
    ASSERT_TRUE(in.good()) << path;
    Run("Window = {__init = function() end}");
    Run(std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()));
    Run(R"(
      function import() return {Add = function(_, covers, window) beside = window end} end
      function Beside(name)
        beside = nil
        Window.__init({}, 'parent', 'title', false, true, true, false, false, name)
        return tostring(beside)
      end)");
    EXPECT_EQ(Str("return Beside('mini_ui_minimap')"), "true");
    EXPECT_EQ(Str("return Beside()"), "true");
    EXPECT_EQ(Str("return Beside('chat_window_v2')"), "false");
    EXPECT_EQ(Str("return Beside('chat_window')"), "false");
  }

  // opened.lua MenuBoxes includes modal/dropdown covers and opened panels, excluding noMenu windows (minimap) and
  // fading-out panels (`scfaLeaving`).
  TEST_F(
    LuaGriffHud,
    OpenedMenuBoxesIncludesDialogsAndDropdownsAndExcludesMinimap
  )
  {
    const std::string path = std::string(SCFA_GRIFF_LUA_DIR) + "/opened.lua";
    std::ifstream in(path, std::ios::binary);
    ASSERT_TRUE(in.good()) << path;
    Run(std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()));
    Run(R"(
      function IsDestroyed() return false end
      function import() return {MenuCoverBoxes = function() return {10, 20, 300, 400} end} end
      function Opened(left, top, right, bottom)
        local function Edge(at) return function() return at end end
        return {hidden = false, IsHidden = function(self) return self.hidden end, GetParent = function() end,
          Left = Edge(left), Top = Edge(top), Right = Edge(right), Bottom = Edge(bottom)}
      end
      minimap = Opened(0, 160, 250, 365)
      dipl = Opened(400, 120, 836, 540)
      fading = Opened(50, 50, 200, 200)
      fading.scfaLeaving = true
      Add(minimap, false, true, true)
      Add(dipl)
      Add(fading)
      function SaidMenu()
        local out = {}
        for _, value in MenuBoxes() do table.insert(out, tostring(value)) end
        return table.concat(out, ' ')
      end)");
    EXPECT_EQ(Str("return SaidMenu()"), "10 20 300 400 400 120 836 540");
  }

  // window.lua hook works for Touch_Screen() even when Griff_Wanted() is false, and marks only minimap as noMenu.
  TEST_F(
    LuaGriffHud,
    WindowHookExcludesOnlyMinimapFromMenuBoxesAndWorksWithoutGriff
  )
  {
    const std::string path = std::string(SCFA_HOOK_LUA_DIR) + "/maui/window.lua";
    std::ifstream in(path, std::ios::binary);
    ASSERT_TRUE(in.good()) << path;
    Run("Window = {__init = function() end}");
    Run(std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()));
    Run(R"(
      Griff_Wanted = function() return false end
      Touch_Screen = function() return true end
      function import() return {Add = function(_, covers, window, noMenu)
        lastBeside = tostring(window)
        lastNoMenu = tostring(noMenu)
      end} end
      function Check(name)
        lastBeside, lastNoMenu = nil, nil
        Window.__init({}, 'parent', 'title', false, true, true, false, false, name)
        return tostring(lastBeside) .. ':' .. tostring(lastNoMenu)
      end)");
    EXPECT_EQ(Str("return Check('mini_ui_minimap')"), "true:true");
    EXPECT_EQ(Str("return Check('chat_window_v2')"), "false:false");
    EXPECT_EQ(Str("return Check('some_window')"), "true:false");
  }
} // namespace
