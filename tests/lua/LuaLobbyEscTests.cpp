// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2026 Draiget and contributors. Source-available; see LICENSE.
// Esc, a phone's Back, on scfa-re's lobby screen. FAF's chat line has the keyboard there and takes the key for leaving
// the lobby: what is open on top closes first (data/scfa/lua/ui/lobby/lobby.lua), scfa-re's own dialogs, then FAF's
// popups (data/scfa/lua/ui/controls/popups/popup.lua).

#include <fstream>
#include <iterator>
#include <string>
#include <gtest/gtest.h>

#include "LuaLobbyHookSupport.h"

namespace
{
  class LuaLobbyEsc : public scfa_lua_tests::LuaLobbyHookFixture
  {
  protected:
    void SetUp() override
    {
      LuaLobbyHookFixture::SetUp();
      Run(R"(
        pressed = ''
        Popup = { __init = function(self, GUI, content) self.name = content end }
        function Open(name)
          local popup = { shown = true }
          function popup:IsHidden() return not self.shown end
          function popup:OnEscapePressed() pressed = pressed .. self.name .. ' ' self.destroyed = true end
          Popup.__init(popup, GUI, name)
          return popup
        end
      )");
      const std::string path = std::string(SCFA_HOOK_LUA_DIR) + "/ui/controls/popups/popup.lua";
      std::ifstream in(path, std::ios::binary);
      ASSERT_TRUE(in.good()) << path;
      Run(std::string{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()});
      Run(R"(
        lobbyImports['/lua/ui/controls/popups/popup.lua'] = { CloseNewest = CloseNewest }
        dialogs = 0
        lobbyImports['/scfa/modules/lua/ui/launcher/widgets.lua'] = {
          CloseNewest = function()
            if dialogs == 0 then return false end
            dialogs = dialogs - 1
            pressed = pressed .. 'ours '
            return true
          end,
        }
        ours = true
        lobbyImports['/scfa/modules/lua/ui/room/roomview.lua'] = {
          Wanted = function() return ours end, Create = function() end,
        }
        GUI.chatEdit = { OnEscPressed = function(self, text) pressed = pressed .. 'leave? ' return true end }
        function Esc() return GUI.chatEdit:OnEscPressed('') end
      )");
    }
  };

  TEST_F(
    LuaLobbyEsc,
    ClosesWhatIsOnTopFirstAndAsksAboutLeavingLast
  )
  {
    Run("CreateUI(8) dialogs = 1 Open('presets') Open('question')");
    for (int press = 0; press < 4; ++press) {
      EXPECT_TRUE(Bool("return Esc()"));
    }
    EXPECT_EQ(Str("return pressed"), "ours question presets leave? ");
  }

  TEST_F(
    LuaLobbyEsc,
    PassesOverAPopupThatIsHiddenOrGone
  )
  {
    Run("CreateUI(8) Open('shown') Open('hidden').shown = false Open('gone').destroyed = true Esc() Esc()");
    EXPECT_EQ(Str("return pressed"), "shown leave? ");
  }

  TEST_F(
    LuaLobbyEsc,
    StaysFafsOnFafsOwnScreen
  )
  {
    Run("ours = false CreateUI(8) Open('question') Esc()");
    EXPECT_EQ(Str("return pressed"), "leave? ");
  }
} // namespace
