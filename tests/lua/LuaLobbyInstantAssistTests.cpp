// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2026 Draiget and contributors. Source-available; see LICENSE.
// The lobby's launch with the game option Instant Assist (data/scfa/lua/ui/lobby/lobby.lua): FAF's TryLaunch sends the
// launch to everyone, so the hook holds it back, with a chat line, while a connected player's engine hasn't announced
// the feature (CLobby.GetPeers `features.InstantAssist`), and lets it through otherwise.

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
    EXPECT_EQ(Num("return table.getn(ScfaInstantAssistMissing({ FafInstantAssist = 'On' }, nil))"), 0.0);
    EXPECT_EQ(Num("return table.getn(ScfaInstantAssistMissing(nil, peers))"), 0.0);
  }
} // namespace
