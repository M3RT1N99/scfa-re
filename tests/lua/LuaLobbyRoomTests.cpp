// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2026 Draiget and contributors. Source-available; see LICENSE.
// scfa-re's lobby screen (data/scfa/modules/lua/ui/room/roomview.lua) without a lobby: which seats Fill with AI fills,
// and the chat's lines.

#include <fstream>
#include <iterator>
#include <string>
#include <gtest/gtest.h>

#include "LuaTestSupport.h"

namespace
{
  class LuaLobbyRoom : public scfa_lua_tests::LuaFixture
  {
  protected:
    void SetUp() override
    {
      const std::string path = std::string(SCFA_LAUNCHER_LUA_DIR) + "/../room/roomview.lua";
      std::ifstream in(path, std::ios::binary);
      ASSERT_TRUE(in.good()) << path;
      const std::string source{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
      Run(
        R"(
        function LOG() end
        -- FAF's WrapText: words on lines as wide as width(line) allows.
        function WrapText(text, width, advance)
          local lines, line = {}, ''
          for word in string.gfind(text, '%S+') do
            local longer = line == '' and word or line .. ' ' .. word
            if line ~= '' and advance(longer) > width(table.getn(lines) + 1) then
              table.insert(lines, line)
              longer = word
            end
            line = longer
          end
          table.insert(lines, line)
          return lines
        end
        function import(path)
          if path == '/scfa/modules/lua/ui/launcher/theme.lua' then
            return { Colors = {}, Scale = function(n) return n end,
                     SetVisible = function(cell, visible) cell.visible = visible end,
                     SetText = function(cell, text) cell.shown = text end, SetColor = function() end }
          elseif path == '/lua/maui/text.lua' then
            return { WrapText = WrapText }
          end
          return {}
        end
        function Seats(info, count)
          if info.firstUpdateAvailableSlotsDone == nil then
            info.firstUpdateAvailableSlotsDone = true
          end
          local seats = OpenSeats(info, count)
          for i, slot in seats do
            seats[i] = tostring(slot)
          end
          return table.concat(seats, ',')
        end)"
      );
      Run(source);
    }
  };

  TEST_F(
    LuaLobbyRoom,
    FillWithAiTakesEmptySeatsAndLeavesPlayersAndClosedSeats
  )
  {
    EXPECT_EQ(
      Str(
        "return Seats({ PlayerOptions = { [1] = { Human = true }, [3] = { Human = false } }, ClosedSlots = { [4] = "
        "true } }, "
        "6)"
      ),
      "2,5,6"
    );
  }

  TEST_F(
    LuaLobbyRoom,
    AFullOrAllClosedLobbyHasNoSeatToFill
  )
  {
    EXPECT_EQ(Str("return Seats({ PlayerOptions = { { Human = true }, { Human = true } }, ClosedSlots = {} }, 2)"), "");
    EXPECT_EQ(Str("return Seats({ PlayerOptions = {}, ClosedSlots = { true, true } }, 2)"), "");
  }

  TEST_F(
    LuaLobbyRoom,
    AnEmptyLobbyFillsEverySeatUpToItsSlotCount
  )
  {
    EXPECT_EQ(Str("return Seats({ PlayerOptions = {}, ClosedSlots = {} }, 3)"), "1,2,3");
  }

  TEST_F(
    LuaLobbyRoom,
    NoSeatIsOpenBeforeTheMapHasSetTheSeatCount
  )
  {
    EXPECT_EQ(
      Str("return Seats({ PlayerOptions = {}, ClosedSlots = {}, firstUpdateAvailableSlotsDone = false }, 16)"), ""
    );
  }

  // A chat panel with room for three lines of 60 units, where every character is 2 wide. Lines() is what it shows.
  constexpr const char* kChat = R"(
    local Room
    for i = 1, 100 do
      local name, value = debug.getupvalue(Create, i)
      if name == 'LobbyView' then Room = value end
    end
    local function Cell()
      return { Left = { Set = function() end }, GetStringAdvance = function(self, text) return 2 * string.len(text) end }
    end
    rows = { { name = Cell(), text = Cell() }, { name = Cell(), text = Cell() }, { name = Cell(), text = Cell() } }
    room = setmetatable({
      chat = {}, chatRows = rows, chatBack = 0, chatCount = 0, unread = 0, side = 'chat', sides = {},
      chatPanel = { Width = function() return 88 end },
      ChatFit = function() return 3 end,
      ChatRow = function(self, i) return rows[i] end,
    }, Room)
    function Lines()
      local lines = {}
      for i, row in rows do
        lines[i] = (row.name.visible and row.name.shown .. ' ' or '') .. row.text.shown
      end
      return table.concat(lines, '|')
    end
  )";

  TEST_F(
    LuaLobbyRoom,
    AChatMessageLongerThanALineGoesOnInTheNext
  )
  {
    Run(kChat);
    Run("room:AddChat('Ann', 'short')");
    EXPECT_EQ(Str("return Lines()"), "||Ann: short");
    Run("room:AddChat('Bob', 'this one needs more than one line of the panel')");
    EXPECT_EQ(Str("return Lines()"), "Bob: this one needs|more than one line of|the panel");
  }

  TEST_F(
    LuaLobbyRoom,
    AChatScrolledBackStaysWhereItIsWhenAMessageComes
  )
  {
    Run(kChat);
    Run("for i = 1, 9 do room:AddChat(nil, 'line ' .. i) end");
    EXPECT_EQ(Str("return Lines()"), "line 7|line 8|line 9");
    Run("room.chatBack = 2 room:PaintChat()");
    EXPECT_EQ(Str("return Lines()"), "line 5|line 6|line 7");
    Run("room:AddChat(nil, 'line 10')");
    EXPECT_EQ(Str("return Lines()"), "line 5|line 6|line 7");
    Run("room.chatBack = 100 room:PaintChat()");
    EXPECT_EQ(Str("return Lines()"), "line 1|line 2|line 3");
    Run("room.chatBack = 0 room:AddChat(nil, 'line 11')");
    EXPECT_EQ(Str("return Lines()"), "line 9|line 10|line 11");
  }

  TEST_F(
    LuaLobbyRoom,
    ItsTabCountsThePlayersMessagesThatCameWhileAnotherSideWasOpen
  )
  {
    Run(kChat);
    Run("room:AddChat('Ann', 'seen') room.side = 'map' room:AddChat('Ann', 'new') room:AddChat(nil, 'Bob left')");
    EXPECT_EQ(Num("return room.unread"), 1.0);
  }
} // namespace
