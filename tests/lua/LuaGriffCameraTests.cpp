// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2026 Draiget and contributors. Source-available; see LICENSE.
// The camera under the fingers of the touch scheme Griff (data/scfa/modules/lua/ui/griff/griff.lua): two fingers move
// and zoom it, but not while the game holds the view's input, as in a mission's cutscene. FAF's controls are stand-ins
// that take whatever is asked of them; the camera looks straight down, a pixel of the picture to a unit at a zoom of
// 100.

#include <fstream>
#include <iterator>
#include <string>
#include <gtest/gtest.h>

#include "LuaTestSupport.h"

namespace
{
  class LuaGriffCamera : public scfa_lua_tests::LuaFixture
  {
  protected:
    void SetUp() override
    {
      Run(R"(
        local StandIn = {}
        local function New() return setmetatable({}, StandIn) end
        StandIn.__index = New
        StandIn.__call = New

        camera = {focus = {0, 0, 0}, zoom = 100, moves = 0}
        function camera:SaveSettings() return {Focus = self.focus, Zoom = self.zoom} end
        function camera:RestoreSettings(settings)
          self.focus, self.zoom, self.moves = settings.Focus, settings.Zoom, self.moves + 1
        end
        function camera:GetMinZoom() return 10 end
        function camera:GetMaxZoom() return 1000 end
        function GetCamera() return camera end
        view = {locked = false}
        function view:IsInputLocked() return self.locked end
        function Vector(x, y, z) return {x, y, z} end
        function UnProject(_, place)
          local scale = camera.zoom / 100
          return {camera.focus[1] + place[1] * scale, 0, camera.focus[3] + place[2] * scale}
        end

        -- The control whose frames Griff works in.
        reporter = New()
        local files = {
          ['/lua/maui/group.lua'] = {Group = function() return reporter end},
          ['/lua/ui/game/worldview.lua'] = {viewLeft = view},
          ['/lua/ui/game/gamemain.lua'] = {gameUIHidden = true},
        }
        function import(name) return files[name] or New() end
        function WARN(text) warned = text end
        for _, name in {'Box', 'Wanted', 'Frame', 'DraftPlans', 'Escapes', 'Ended'} do
          _G['Griff_' .. name] = function() return name == 'Wanted' or name == 'DraftPlans' and -1 or nil end
        end)");
      const std::string path = std::string(SCFA_GRIFF_LUA_DIR) + "/griff.lua";
      std::ifstream in(path, std::ios::binary);
      ASSERT_TRUE(in.good()) << path;
      Run(std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()));
      Run("Start(reporter) function Frame() rawget(reporter, 'OnFrame')(reporter, 0.1) end Frame()");
    }
  };

  TEST_F(
    LuaGriffCamera,
    TwoFingersMoveAndZoomTheCamera
  )
  {
    Run("PinchStart(50, 0, 100, 1) Pinch(60, 0, 100)");
    EXPECT_TRUE(Bool("return camera.focus[1] == -10")) << "what was under the fingers is under them again";
    EXPECT_TRUE(Bool("return camera.zoom == 100"));
    Run("Frame() Pinch(60, 0, 200)");
    EXPECT_TRUE(Bool("return camera.zoom == 50")) << "twice as far apart: twice as near";
  }

  TEST_F(
    LuaGriffCamera,
    NoFingerTakesTheCameraOfACutscene
  )
  {
    Run("view.locked = true Frame() PinchStart(50, 0, 100, 1) Pinch(60, 0, 200)");
    EXPECT_TRUE(Bool("return camera.moves == 0"));
    // Fingers that were down before it, and stay down after it.
    Run("view.locked = false Frame() PinchStart(50, 0, 100, 1) view.locked = true Pinch(60, 0, 200)");
    Run("view.locked = false Frame() Pinch(70, 0, 300)");
    EXPECT_TRUE(Bool("return camera.moves == 0"));
    EXPECT_TRUE(Bool("return warned == nil")) << Str("return tostring(warned)");
  }
} // namespace
