// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
// The screen while a game loads (data/scfa/modules/lua/ui/game/loadingglass.lua): whom it lists, whose start place it
// keeps secret, and the hook that opens it in place of FAF's (data/scfa/lua/ui/game/gamemain.lua).

#include <fstream>
#include <iterator>
#include <string>
#include <gtest/gtest.h>

#include "LuaTestSupport.h"

namespace
{
  [[nodiscard]] std::string LuaFile(
    const std::string& name
  )
  {
    std::ifstream in(name, std::ios::binary);
    EXPECT_TRUE(in.good()) << name;
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
  }

  class LuaLoadingScreen : public scfa_lua_tests::LuaFixture
  {
  protected:
    void SetUp() override
    {
      Run(R"(
        function LOG() end
        function LOC(text) return (string.gsub(text, '^<LOC [^>]*>', '')) end
        function import() return {} end
        function Load(source)
          local env = setmetatable({}, { __index = _G })
          local module = assert(loadstring(source))
          setfenv(module, env)
          module()
          return env
        end
        function Army(name, team, human, civilian)
          return { PlayerName = name, ArmyName = 'ARMY_' .. name, Team = team, Human = human, Civilian = civilian,
            PlayerColor = 1, Faction = 2 }
        end
        function Names(model)
          local text = {}
          for _, row in model.rows do
            table.insert(text, row.name .. (row.known and '' or '?'))
          end
          return table.concat(text, ' ')
        end
      )");
      Give("source", LuaFile(SCFA_GAME_UI_LUA_DIR "/loadingglass.lua"));
      Run("Screen = Load(source)");
    }

    void Give(
      const char* const name,
      const std::string& text
    )
    {
      lua_pushlstring(L(), text.data(), text.size());
      lua_setglobal(L(), name);
    }
  };

  TEST_F(
    LuaLoadingScreen,
    TheTeamsStandSideBySideWithoutTheCivilians
  )
  {
    Run(R"(
      local model = Screen.Model({ player = 'Ann', scenario = { name = '<LOC x>Map', Options = { TeamSpawn = 'fixed' } },
        armies = { Army('Ann', 2, true), Army('Bob', 3, true), Army('Cat', 2, false), Army('Dan', 3, false),
          Army('Folk', 1, false, true) } }, { 'ff0000ff' })
      assert(model.title == 'Map' and model.kind == nil and model.columns == true)
      assert(Names(model) == 'Ann Cat Bob Dan', Names(model))
      assert(model.rows[1].color == 'ff0000ff')
      local places, lines = Screen.Places(model)
      assert(lines == 2)
      assert(places[1][1] == 0 and places[2][1] == 0 and places[3][1] == 1 and places[4][1] == 1)
      assert(places[2][2] == 1 and places[3][2] == 0)
    )");
  }

  TEST_F(
    LuaLoadingScreen,
    RandomStartPlacesOfTheOtherTeamStaySecret
  )
  {
    Run(R"(
      local function Rows(spawn, replay, player)
        return Names(Screen.Model({ player = player or 'Bob', replay = replay, scenario = { name = 'Map',
          Options = { TeamSpawn = spawn } }, armies = { Army('Zoe', 2, true), Army('Bob', 3, true), Army('Ann', 2, true),
          Army('Cat', 3, true) } }, {}))
      end
      -- the other team by name, as its order would tell the places too
      assert(Rows('random') == 'Ann? Zoe? Bob Cat', Rows('random'))
      assert(Rows('balanced') == 'Ann? Zoe? Bob Cat')
      assert(Rows('random_reveal') == 'Zoe Ann Bob Cat', Rows('random_reveal'))
      assert(Rows('fixed') == 'Zoe Ann Bob Cat')
      assert(Rows('random', true) == 'Zoe Ann Bob Cat')
      -- someone who only watches knows none
      assert(Rows('random', false, 'Guest') == 'Ann? Zoe? Bob? Cat?')
    )");
  }

  TEST_F(
    LuaLoadingScreen,
    FreeForAllKeepsEveryOtherPlaceSecret
  )
  {
    Run(R"(
      local model = Screen.Model({ player = 'Bob', scenario = { name = 'Map', Options = { TeamSpawn = 'random' } },
        armies = { Army('Zoe', 1, true), Army('Bob', 1, true), Army('Ann', 1, true) } }, {})
      assert(Names(model) == 'Ann? Bob Zoe?', Names(model))
      assert(not model.columns)
      local places, lines = Screen.Places(model)
      assert(lines == 2 and places[2][1] == 1 and places[3][1] == 0 and places[3][2] == 1)
    )");
  }

  TEST_F(
    LuaLoadingScreen,
    SaysWhatIsLoading
  )
  {
    Run(R"(
      assert(Screen.Model(nil, {}).title == 'Loading')
      local armies = { Army('Ann', 1, true) }
      assert(Screen.Model({ replay = true, armies = armies, scenario = { name = 'Map' } }, {}).kind == 'Replay')
      assert(Screen.Model({ saved = true, armies = armies, scenario = { name = 'Map' } }, {}).kind == 'Saved game')
      local mission = Screen.Model({ armies = armies, scenario = { name = 'Black Day', type = 'campaign' } }, {})
      assert(mission.kind == 'Mission' and table.getn(mission.rows) == 0)
      assert(mission.title == 'Black Day')
    )");
  }

  TEST_F(
    LuaLoadingScreen,
    AMissionHasTheNameOfItsOperation
  )
  {
    Run(R"(
      local there, operation = true, { operationData = { long_name = '<LOC OPNAME_X01>Operation: Black Day' } }
      Screen.DiskGetFileInfo = function(name) return there and name == '/maps/X1CA_001/X1CA_001_operation.lua' end
      Screen.import = function(name)
        assert(name == '/maps/X1CA_001/X1CA_001_operation.lua', name)
        return operation or error('a broken file')
      end
      local function Title(map)
        return Screen.Model({ scenario = { name = 'X1CA_001', type = 'campaign', map = map } }, {}).title
      end
      assert(Title('/maps/X1CA_001/X1CA_001.scmap') == 'Black Day')
      -- without its operation file, or with one that doesn't load, the map's own name stays
      operation = { operationData = {} }
      assert(Title('/maps/X1CA_001/X1CA_001.scmap') == 'X1CA_001')
      operation = nil
      assert(Title('/maps/X1CA_001/X1CA_001.scmap') == 'X1CA_001')
      there = false
      assert(Title('/maps/X1CA_001/X1CA_001.scmap') == 'X1CA_001')
      assert(Title(nil) == 'X1CA_001')
    )");
  }

  TEST_F(
    LuaLoadingScreen,
    AStartPlaceOnAMapThatIsNotSquare
  )
  {
    Run(R"(
      local x, y = Screen.OnMap({ 128, 64 }, { 256, 128 })
      assert(x == 0.5 and y == 0.5)
      x, y = Screen.OnMap({ 0, 0 }, { 256, 128 })
      assert(x == 0 and y == 0.25)
    )");
  }

  TEST_F(
    LuaLoadingScreen,
    TheHookFallsBackToTheOriginalScreen
  )
  {
    Give("hook", LuaFile(SCFA_HOOK_LUA_DIR "/ui/game/gamemain.lua"));
    Run(R"(
      -- the hook's LoadingScreen alone: the whole file needs FAF's
      local from = string.find(hook, 'local function LoadingScreen', 1, true)
      local to = string.find(hook, 'local battleCreateWldUIProvider', 1, true)
      did, warned = {}, {}
      local function Note(name) return function() table.insert(did, name) end end
      function WARN(text) table.insert(warned, text) end
      function GetCursor() return { Hide = Note('cursor off'), Show = Note('cursor on') } end
      function ConExecute() end
      HideGameUI, FlushEvents = Note('hud'), Note('flush')
      function GetNumRootFrames() return 1 end
      function IsDestroyed(c) return c.gone == true end
      available, screen = true, nil
      local modules = {
        ['/scfa/modules/lua/ui/game/glasswin.lua'] = { Available = function() return available end },
        ['/scfa/modules/lua/ui/game/loadingglass.lua'] = { Open = function(o)
          if broken then return nil, broken end
          table.insert(did, o.over and 'over' or 'open')
          screen = { root = {}, Wait = function(on) table.insert(did, 'wait ' .. tostring(on)) end }
          return screen
        end },
      }
      function import(path) return modules[path] or {} end
      local Hook = assert(loadstring(string.sub(hook, from, to - 1) .. ' return LoadingScreen'))()
      function Provider()
        local made = {}
        for _, name in { 'StartLoadingDialog', 'StopLoadingDialog', 'StartWaitingDialog', 'StopWaitingDialog' } do
          made[name] = Note('faf ' .. name)
        end
        Hook(made)
        made:StartLoadingDialog() made:StopLoadingDialog() made:StartWaitingDialog() made:StopWaitingDialog()
        local text = table.concat(did, ', ')
        did = {}
        return text
      end
      local ours = Provider()
      assert(ours == 'open, cursor off, hud, over, cursor on, flush, wait true, wait false, faf StopWaitingDialog', ours)
      local faf = 'faf StartLoadingDialog, faf StopLoadingDialog, faf StartWaitingDialog, faf StopWaitingDialog'
      available = false
      assert(Provider() == faf)
      assert(table.getn(warned) == 0)
      available, broken = true, 'no picture'
      assert(Provider() == faf)
      assert(table.getn(warned) == 2 and warned[1] == 'LOADING: no picture', warned[1])
    )");
  }

  TEST_F(
    LuaLoadingScreen,
    FittedHoloFrameKeepsScaleForGpuShapesAndSvgFallback
  )
  {
    Give("frameSource", LuaFile(SCFA_GAME_UI_LUA_DIR "/../remaster/frame.lua"));
    Run(R"(
      local function Var(value)
        local v = { value = value }
        function v:Set(next) self.value = next end
        return setmetatable(v, { __call = function(self)
          if type(self.value) == 'function' then return self.value() end
          return self.value
        end })
      end

      local function MakeControl(left, top, width, height)
        local c = { Left = Var(left or 0), Top = Var(top or 0), Width = Var(width or 0),
          Height = Var(height or 0), Depth = Var(0) }
        function c:DisableHitTest() end
        function c:SetTexture(path) self.texture = path end
        function c:SetNeedsFrameUpdate(on) self.needsFrame = on end
        function c:SetShapes(layers, scale)
          self.shapes = layers
          self.shapeScale = scale
          table.insert(shapeCalls, { layers = layers, scale = scale })
        end
        function c:Destroy() self.destroyed = true end
        function c:Show() end
        function c:Hide() end
        return c
      end

      local function Near(a, b)
        assert(math.abs(a - b) < 0.0001, tostring(a) .. ' ~= ' .. tostring(b))
      end

      local layoutScale, shapeGlobal = 2.0, 2.0
      local hasShapes, followWidth = true, true
      shapeCalls, shapesOfCalls, drawCalls, lastCell = {}, {}, {}, nil

      function ScfaUi_ShapeScale() return shapeGlobal end
      local modules = {
        ['/lua/maui/bitmap.lua'] = { Bitmap = function() lastCell = MakeControl() return lastCell end },
        ['/lua/maui/layouthelpers.lua'] = { GetPixelScaleFactor = function() return layoutScale end },
        ['/scfa/modules/lua/ui/remaster/backdrop.lua'] = { Add = function() end },
        ['/scfa/modules/lua/ui/remaster/glasslevel.lua'] = { Watch = function() end },
        ['/scfa/modules/lua/ui/remaster/vector.lua'] = {
          Has = function(name) return name == 'holo' or name == 'card' end,
          HasShapes = function() return hasShapes end,
          ShapesFollowWidth = function() return followWidth end,
          Pad = function() return 30, 30, 30, 30 end,
          GlassOf = function() return nil end,
          ShapesOf = function(name, skin, w, h)
            table.insert(shapesOfCalls, { name = name, w = w, h = h })
            return { { kind = 'box', w = w, h = h } }
          end,
          Draw = function(name, skin, w, h, px)
            table.insert(drawCalls, { name = name, w = w, h = h, px = px })
            return 'svg:' .. name .. ':' .. tostring(px)
          end,
        },
      }
      local prevImport = import
      function import(path) return modules[path] or prevImport(path) end
      local Frame = Load(frameSource)

      -- Case 1: GPU shapes on a fitted panel (built at fit=1.0 while global scale is 2.0).
      layoutScale, shapeGlobal = 1.0, 2.0
      hasShapes, followWidth = true, true
      local panel = MakeControl(100, 50, 1000 * 0.8 * 1.0, 700 * 0.8 * 1.0)
      Frame.Attach(panel, 'holo', 'uef', 0)
      local cell1 = lastCell
      panel.KeptScale = 1.0
      layoutScale = 2.0
      assert(table.getn(shapesOfCalls) == 1)
      Near(shapesOfCalls[1].w, 1000)
      Near(shapesOfCalls[1].h, 700)
      Near(cell1.shapeScale, 0.8 * (1.0 / 2.0))
      Near(cell1.shapeScale * ScfaUi_ShapeScale(), 0.8)
      assert(cell1.needsFrame == true)

      -- Global ScfaUi_ShapeScale changes while the fitted dialog stays open -> shapeScale compensates.
      shapeGlobal = 2.5
      cell1:OnFrame(0.016)
      Near(cell1.shapeScale, 0.8 * (1.0 / 2.5))
      Near(cell1.shapeScale * ScfaUi_ShapeScale(), 0.8)
      Near(shapesOfCalls[2].w, 1000)

      -- Case 2: SVG fallback on a fitted panel keeps KeptScale in OnFrame (no redraw at global px=1.6).
      drawCalls = {}
      layoutScale, shapeGlobal = 1.0, 2.0
      hasShapes, followWidth = false, true
      local svgPanel = MakeControl(100, 50, 1000 * 0.8 * 1.0, 700 * 0.8 * 1.0)
      Frame.Attach(svgPanel, 'holo', 'uef', 0)
      local cell2 = lastCell
      svgPanel.KeptScale = 1.0
      layoutScale = 2.0
      assert(table.getn(drawCalls) == 1)
      Near(drawCalls[1].px, 0.8)
      cell2:OnFrame(0.2)
      assert(table.getn(drawCalls) == 1)

      -- Case 3: Normal non-fitted panel uses plain kUnits=0.8 and does not poll OnFrame.
      layoutScale, shapeGlobal = 2.0, 2.0
      hasShapes, followWidth = true, false
      local normalPanel = MakeControl(0, 0, 200, 100)
      Frame.Attach(normalPanel, 'card', 'uef', 0)
      local cell3 = lastCell
      Near(cell3.shapeScale, 0.8)
      assert(cell3.needsFrame == false)
    )");
  }
} // namespace
