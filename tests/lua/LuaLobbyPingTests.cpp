// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2026 Draiget and contributors. Source-available; see LICENSE.
// The classic lobby's ping column (data/scfa/lua/ui/lobby/lobby.lua): each peer's round trip in milliseconds, from
// FAF's lobby ping or else the engine link's, written over the slot's ping bar once a second.

#include <gtest/gtest.h>

#include "LuaLobbyHookSupport.h"

namespace
{
  class LuaLobbyPing : public scfa_lua_tests::LuaLobbyHookFixture
  {};

  TEST_F(
    LuaLobbyPing,
    TheLobbysPingComesFirstAndTheLinksRoundTripFillsTheRest
  )
  {
    Run(R"(
      pings = ScfaPeerPings(
        { { id = 20, ping = 41.7 }, { id = 30, ping = 0 }, { ping = 99 } },
        { peers = { { id = 20, rttMs = 300 }, { id = 30, rttMs = 12.5 }, { id = 40, rttMs = -1 } } })
    )");
    EXPECT_EQ(Num("return pings['20']"), 41.0);
    EXPECT_EQ(Num("return pings['30']"), 13.0);
    EXPECT_TRUE(Bool("return pings['40'] == nil"));
    EXPECT_TRUE(Bool("return next(ScfaPeerPings(nil, nil)) == nil"));
  }

  TEST_F(
    LuaLobbyPing,
    ASlotShowsADashForThisPlayerTheMillisecondsOrDotsUntilMeasured
  )
  {
    Run("pings = { ['20'] = 41 }");
    EXPECT_EQ(Str("return ScfaPingText({ Human = true, OwnerID = '10' }, pings, '10')"), "-");
    EXPECT_EQ(Str("return ScfaPingText({ Human = true, OwnerID = 10 }, pings, '10')"), "-");
    EXPECT_EQ(Str("return ScfaPingText({ Human = true, OwnerID = 20 }, pings, '10')"), "41 ms");
    EXPECT_EQ(Str("return ScfaPingText({ Human = true, OwnerID = '30' }, pings, '10')"), "...");
    EXPECT_EQ(Str("return ScfaPingText({ Human = false, OwnerID = '20' }, pings, '10')"), "");
    EXPECT_EQ(Str("return ScfaPingText(nil, pings, '10')"), "");
  }

  TEST_F(
    LuaLobbyPing,
    TheClassicLobbyWritesEachSlotsPingEverySecondUntilItsScreenGoes
  )
  {
    Run(R"(
      local function Control(depth)
        local control = { Depth = setmetatable({ Set = function(self, value) self.value = value end },
                                               { __call = function(self) return self.value and self.value() or depth end }) }
        function control:SetText(text) self.text = text end
        function control:SetDropShadow() end
        function control:DisableHitTest() end
        return control
      end
      cells = {}
      UIUtil = { CreateText = function() local cell = Control() table.insert(cells, cell) return cell end }
      LayoutHelpers = { AtCenterIn = function() end }
      GUI.labelGroup = {}
      GUI.slots = { { pingGroup = {}, pingStatus = Control(10) }, { pingGroup = {}, pingStatus = Control(20) },
                    { pingGroup = {}, pingStatus = Control(30) } }
      gameInfo.PlayerOptions[1] = { Human = true, OwnerID = '10' }
      gameInfo.PlayerOptions[2] = { Human = true, OwnerID = '20' }
      peers = { { id = '20', ping = 55 } }
      lobbyComm = { GetPeers = function() return peers end }
      CreateUI(8)
    )");
    EXPECT_EQ(Str("return cells[1].text"), "-");
    EXPECT_EQ(Str("return cells[2].text"), "55 ms");
    EXPECT_EQ(Str("return cells[3].text"), "");
    // Each over its own slot's bar.
    EXPECT_EQ(Str("return cells[1].Depth() .. ',' .. cells[2].Depth() .. ',' .. cells[3].Depth()"), "12,22,32");
    Run("peers[1].ping = 60 RunThreads()");
    EXPECT_EQ(Str("return cells[2].text"), "60 ms");
    Run("GUI.labelGroup = {} RunThreads()");
    EXPECT_EQ(Num("return ThreadCount()"), 0.0);
  }

  TEST_F(
    LuaLobbyPing,
    TheReadingsStopWhenTheLobbyOrItsScreenGoes
  )
  {
    for (const char* teardown : {"lobbyComm = false", "GUI = false", "GUI.labelGroup.destroyed = true"}) {
      Run(R"(
        UIUtil = { CreateText = function()
          local cell = { Depth = { Set = function() end } }
          function cell:SetText() end
          function cell:SetDropShadow() end
          function cell:DisableHitTest() end
          return cell
        end }
        LayoutHelpers = { AtCenterIn = function() end }
        GUI = { uiCreated = true, labelGroup = {}, slots = { { pingGroup = {}, pingStatus = {} } } }
        lobbyComm = { GetPeers = function() return {} end }
        CreateUI(8)
      )");
      ASSERT_EQ(Num("return ThreadCount()"), 1.0) << teardown;
      Run(std::string(teardown) + " RunThreads()");
      EXPECT_EQ(Num("return ThreadCount()"), 0.0) << teardown;
    }
  }

  TEST_F(
    LuaLobbyPing,
    SlotsWithoutAPingBarLeaveTheLobbyWorking
  )
  {
    Run(R"(
      warnings = {}
      function WARN(text) table.insert(warnings, text) end
      UIUtil = { CreateText = function(parent) if not parent then error('a text needs a parent') end end }
      GUI.labelGroup = {}
      GUI.slots = { {} }
      lobbyComm = { GetPeers = function() return {} end }
      CreateUI(8)
    )");
    EXPECT_TRUE(
      Bool(R"(
      for _, text in warnings do
        if string.find(text, 'ping column not shown', 1, true) then return true end
      end
      return false
    )")
    ) << Str("return table.concat(warnings, ' | ')");
    EXPECT_EQ(Num("return ThreadCount()"), 0.0);
  }

  TEST_F(
    LuaLobbyPing,
    ASinglePlayerLobbyShowsNoPings
  )
  {
    Run(R"(
      singlePlayer = true
      made = 0
      UIUtil = { CreateText = function() made = made + 1 end }
      GUI.slots = { {} }
      CreateUI(8)
    )");
    EXPECT_EQ(Num("return made"), 0.0);
  }
} // namespace
