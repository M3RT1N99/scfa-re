// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
// The lobby's launch with the game options Instant Assist and Build From Range (data/scfa/lua/ui/lobby/lobby.lua):
// FAF's TryLaunch sends the launch to everyone, so the hook holds it back, with a chat line, while a connected player's
// engine hasn't announced the option's feature (CLobby.GetPeers `features`), and lets it through otherwise.

#include <gtest/gtest.h>

#include "LuaLobbyHookSupport.h"

namespace
{
  class LuaLobbyInstantAssist : public scfa_lua_tests::LuaLobbyHookFixture
  {
  protected:
    const char* BeforeHook() const override
    {
      return R"(
        launches = 0
        chat = {}
        peers = {}
        function TryLaunch() launches = launches + 1 end
        function AddChatText(text) table.insert(chat, text) end
        lobbyComm = { GetPeers = function() return peers end }
      )";
    }
  };

  TEST_F(
    LuaLobbyInstantAssist,
    APlayerWithoutTheFeatureHoldsTheLaunchOnlyWithTheOptionOn
  )
  {
    Run(R"(
      peers = {
        { id = '2', name = 'Ours', status = 'Established', features = { InstantAssist = true } },
        { id = '3', name = 'Older', status = 'Established', features = { LobbyConnectionTest = true } },
        { id = '4', name = 'Retail', status = 'Established' },
        { id = '5', name = 'Leaving', status = 'Disconnected' },
      }
      gameInfo.GameOptions.FafInstantAssist = 'On'
      TryLaunch()
    )");
    EXPECT_EQ(Num("return launches"), 0.0);
    EXPECT_EQ(
      Str("return chat[1]"),
      "Instant Assist is on, and these players' games don't have it (turn it off to play with them): Older, Retail"
    );

    Run("gameInfo.GameOptions.FafInstantAssist = 'Off' TryLaunch()");
    EXPECT_EQ(Num("return launches"), 1.0);
    Run("gameInfo.GameOptions.FafInstantAssist = nil TryLaunch()");
    EXPECT_EQ(Num("return launches"), 2.0);
    EXPECT_EQ(Num("return table.getn(chat)"), 1.0);
  }

  TEST_F(
    LuaLobbyInstantAssist,
    EveryPlayerWithTheFeatureLaunches
  )
  {
    Run(R"(
      peers = {
        { id = '2', name = 'A', status = 'Established', features = { InstantAssist = true } },
        { id = '3', name = 'B', status = 'Established', features = { InstantAssist = true, SignedStyle = true } },
      }
      gameInfo.GameOptions.FafInstantAssist = 'On'
      TryLaunch()
    )");
    EXPECT_EQ(Num("return launches"), 1.0);
    EXPECT_EQ(Num("return table.getn(chat)"), 0.0);
    const std::string assist = "'FafInstantAssist', 'InstantAssist'))";
    EXPECT_EQ(Num("return table.getn(ScfaSimOptionMissing({ FafInstantAssist = 'On' }, nil, " + assist), 0.0);
    EXPECT_EQ(Num("return table.getn(ScfaSimOptionMissing(nil, peers, " + assist), 0.0);
  }

  TEST_F(
    LuaLobbyInstantAssist,
    EachOptionAsksForItsOwnFeature
  )
  {
    Run(R"(
      peers = {
        { id = '2', name = 'Newest', status = 'Established', features = { InstantAssist = true, BuildFromReach = true } },
        { id = '3', name = 'Older', status = 'Established', features = { InstantAssist = true } },
      }
      gameInfo.GameOptions.FafInstantAssist = 'On'
      gameInfo.GameOptions.ScfaBuildFromReach = 'On'
      TryLaunch()
    )");
    EXPECT_EQ(Num("return launches"), 0.0);
    EXPECT_EQ(
      Str("return chat[1]"),
      "Build From Range is on, and these players' games don't have it (turn it off to play with them): Older"
    );
    Run("peers[2].features.BuildFromReach = true TryLaunch()");
    EXPECT_EQ(Num("return launches"), 1.0);
  }
} // namespace
