// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2026 Draiget and contributors. Source-available; see LICENSE.
// The launcher's shared pieces (data/scfa/modules/lua/ui/launcher/widgets.lua) without the launcher: which picture a
// mod shows, a list row's thumbnail that is reused for another mod, a dialog moved and resized by the mouse, what the
// open dialogs cover and which of them Esc closes, and where a page's parts stand in a low window, as a phone's is.

#include <fstream>
#include <iterator>
#include <string>
#include <gtest/gtest.h>

#include "LuaTestSupport.h"

namespace
{
  class LuaLauncherWidgets : public scfa_lua_tests::LuaFixture
  {
  protected:
    void SetUp() override
    {
      const std::string path = std::string(SCFA_LAUNCHER_LUA_DIR) + "/widgets.lua";
      std::ifstream in(path, std::ios::binary);
      ASSERT_TRUE(in.good()) << path;
      const std::string source{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
      Run(
        R"(
        function LOG() end
        files = {}
        lookups = 0
        function DiskGetFileInfo(path) lookups = lookups + 1 return files[path] and {} or false end
        local function Edge()
          return { Set = function(self, value) self.value = value end }
        end
        -- A layout value as MAUI's: a number, a function of others or another value, read by calling it.
        function Var(value)
          local var = { value = value }
          function var:Set(v) self.value = v end
          return setmetatable(var, { __call = function(self)
            if type(self.value) == 'number' then return self.value end
            return self.value()
          end })
        end
        function Control()
          local control = { Left = Var(0), Top = Var(0), Width = Var(0), Height = Var(0), Depth = Var(0) }
          control.Right = Var(function() return control.Left() + control.Width() end)
          control.Bottom = Var(function() return control.Top() + control.Height() end)
          function control:DisableHitTest() self.noHits = true end
          function control:Destroy() self.destroyed = true end
          function control:Place(left, top, width, height)
            self.Left:Set(left) self.Top:Set(top) self.Width:Set(width) self.Height:Set(height)
          end
          return control
        end
        screen = Control()
        screen:Place(0, 0, 1920, 1080)
        function GetFrame() return screen end
        function IsDestroyed(control) return control.destroyed == true end
        captures = 0
        function AddInputCapture() captures = captures + 1 end
        function RemoveInputCapture() captures = captures - 1 end
        cursor = 'default'
        function GetCursor()
          return { SetTexture = function(self, name) cursor = name end, Reset = function(self) cursor = 'default' end }
        end
        low = false
        function import(path)
          if path == '/scfa/modules/lua/ui/launcher/theme.lua' then
            return { Colors = {}, Scale = function(n) return n end, Low = function() return low end,
                     SetVisible = function(control, visible) control.visible = visible end,
                     Rect = function(parent, color) local rect = Control() rect.color = color return rect end,
                     Panel = function() return Control() end, Title = function() return Control() end,
                     SizeFromEdges = function() end, Brackets = function() end, WheelArea = function() end }
          elseif path == '/lua/ui/uiutil.lua' then
            return { GetCursor = function(name) return name end }
          elseif path == '/scfa/modules/lua/ui/launcher/anim.lua' then
            return { DialogIn = function() end }
          elseif path == '/lua/maui/bitmap.lua' then
            return { Bitmap = function()
              local image = { Left = Edge(), Top = Edge(), Depth = Edge(), loads = 0 }
              function image:DisableHitTest() end
              function image:SetTexture(texture) self.texture = texture self.loads = self.loads + 1 end
              return image
            end }
          elseif path == '/lua/maui/group.lua' then
            return { Group = Control }
          elseif path == '/lua/maui/layouthelpers.lua' then
            return { AtVerticalCenterIn = function() end, FillParent = function() end, AtCenterIn = function() end,
                     InvScaleNumber = function(n) return n end,
                     SetWidth = function(control, width) control.Width:Set(width) end,
                     SetDimensions = function(control, width, height)
                       if control.Width then control.Width:Set(width) control.Height:Set(height) end
                     end,
                     AtLeftTopIn = function(control, parent, left, top)
                       control.Left:Set(function() return parent.Left() + left end)
                       control.Top:Set(function() return parent.Top() + top end)
                     end }
          end
          return {}
        end)"
      );
      Run(source);
    }
  };

  TEST_F(
    LuaLauncherWidgets,
    AModShowsItsOwnIconElseTheIconInItsFolderElseNone
  )
  {
    Run("files['/mods/hud/hud.png'] = true files['/mods/eco/icon.png'] = true");
    EXPECT_EQ(Str("return ModIcon({ icon = '/mods/hud/hud.png', location = '/mods/hud' })"), "/mods/hud/hud.png");
    EXPECT_EQ(Str("return ModIcon({ icon = '/mods/eco/gone.png', location = '/mods/eco' })"), "/mods/eco/icon.png");
    EXPECT_EQ(Str("return ModIcon({ icon = '', location = '/mods/eco' })"), "/mods/eco/icon.png");
    EXPECT_TRUE(Bool("return ModIcon({ icon = '/mods/x/x.png', location = '/mods/x' }) == nil"));
    EXPECT_TRUE(Bool("return ModIcon(nil) == nil"));
  }

  TEST_F(
    LuaLauncherWidgets,
    AModsPictureIsLookedUpOnce
  )
  {
    Run(
      "files['/mods/eco/icon.png'] = true eco = { location = '/mods/eco' } ModIcon(eco) first = lookups ModIcon(eco)"
    );
    EXPECT_EQ(Num("return lookups"), Num("return first"));
    EXPECT_EQ(Str("return ModIcon(eco)"), "/mods/eco/icon.png");
    Run("bare = { location = '/mods/x' } ModIcon(bare) first = lookups");
    EXPECT_TRUE(Bool("return ModIcon(bare) == nil and lookups == first"));
  }

  TEST_F(
    LuaLauncherWidgets,
    AReusedRowDropsThePreviousModsPicture
  )
  {
    Run(R"(
      thumb = Thumbnail({ Depth = function() return 1 end }, 22, function() return 0 end)
      thumb:ShowPath('/mods/hud/hud.png')
      thumb:ShowPath('/mods/hud/hud.png')
    )");
    EXPECT_TRUE(Bool("return thumb.visible == true"));
    EXPECT_EQ(Num("return thumb.loads"), 1.0);
    Run("thumb:ShowPath(nil)");
    EXPECT_TRUE(Bool("return thumb.visible == false and thumb.path == nil"));
    Run("thumb:ShowPath('/mods/hud/hud.png')");
    EXPECT_TRUE(Bool("return thumb.visible == true"));
    EXPECT_EQ(Str("return thumb.texture"), "/mods/hud/hud.png");
  }
  // A panel at 100,100 of 1000 by 600 on a 1920 by 1080 screen, its header the band above y 180, at least 940 by 460.
  constexpr const char* kMovablePanel = R"(
    panel = Control()
    panel:Place(100, 100, 1000, 600)
    placed = 0
    done = 0
    catcher = Movable(panel, {
      header = function() return 180 end, minWidth = 940, minHeight = 460,
      onPlace = function() placed = placed + 1 end, onDone = function() done = done + 1 end,
    })
    function Mouse(kind, x, y)
      return catcher:HandleEvent({ Type = kind, MouseX = x, MouseY = y, Modifiers = { Left = true } })
    end
    function Box()
      return panel.Left() .. ',' .. panel.Top() .. ',' .. panel.Width() .. ',' .. panel.Height()
    end
  )";

  TEST_F(
    LuaLauncherWidgets,
    ADialogMovesByItsHeaderAndKeepsItOnTheScreen
  )
  {
    Run(kMovablePanel);
    EXPECT_TRUE(Bool("return Mouse('ButtonPress', 500, 120)"));
    EXPECT_EQ(Num("return captures"), 1.0);
    Run("Mouse('MouseMotion', 600, 220)");
    EXPECT_EQ(Str("return Box()"), "200,200,1000,600");
    // Far up and to the left: 120 of the header stays on the screen, its top at the screen's top.
    Run("Mouse('MouseMotion', -5000, -5000)");
    EXPECT_EQ(Str("return Box()"), "-880,0,1000,600");
    Run("Mouse('MouseMotion', 9000, 9000)");
    EXPECT_EQ(Str("return Box()"), "1800,1040,1000,600");
    Run("Mouse('ButtonRelease', 9000, 9000)");
    EXPECT_EQ(Num("return captures"), 0.0);
    EXPECT_EQ(Num("return done"), 1.0);
    // The mouse let go: moving it no longer moves the dialog.
    Run("Mouse('MouseMotion', 0, 0)");
    EXPECT_EQ(Str("return Box()"), "1800,1040,1000,600");
  }

  TEST_F(
    LuaLauncherWidgets,
    ADialogResizesByACornerBetweenItsSmallestSizeAndTheScreen
  )
  {
    Run(kMovablePanel);
    Run("Mouse('ButtonPress', 1095, 695)");
    Run("Mouse('MouseMotion', 1195, 745)");
    EXPECT_EQ(Str("return Box()"), "100,100,1100,650");
    Run("Mouse('MouseMotion', 0, 0)");
    EXPECT_EQ(Str("return Box()"), "100,100,940,460");
    Run("Mouse('MouseMotion', 5000, 5000)");
    EXPECT_EQ(Str("return Box()"), "100,100,1820,980");
    Run("Mouse('ButtonRelease', 5000, 5000)");
    EXPECT_EQ(Num("return done"), 1.0);
    EXPECT_TRUE(Bool("return placed > 0"));
  }

  TEST_F(
    LuaLauncherWidgets,
    ADialogsLeftEdgeResizesItAndItsRightEdgeStays
  )
  {
    Run(kMovablePanel);
    Run("Mouse('ButtonPress', 103, 400)");
    Run("Mouse('MouseMotion', 53, 400)");
    EXPECT_EQ(Str("return Box()"), "50,100,1050,600");
    EXPECT_EQ(Num("return panel.Right()"), 1100.0);
    Run("Mouse('MouseMotion', 900, 400)");
    EXPECT_EQ(Str("return Box()"), "160,100,940,600");
  }

  TEST_F(
    LuaLauncherWidgets,
    APressInADialogsBodyStaysInTheDialogAndMovesNothing
  )
  {
    Run(kMovablePanel);
    EXPECT_TRUE(Bool("return Mouse('ButtonPress', 500, 400)"));
    EXPECT_EQ(Num("return captures"), 0.0);
    Run("Mouse('MouseMotion', 700, 500)");
    EXPECT_EQ(Str("return Box()"), "100,100,1000,600");
    EXPECT_EQ(Num("return placed"), 0.0);
  }

  TEST_F(
    LuaLauncherWidgets,
    TheCursorShowsWhatAPressOnADialogsEdgeOrHeaderDoes
  )
  {
    Run(kMovablePanel);
    Run("Mouse('MouseMotion', 1097, 400)");
    EXPECT_EQ(Str("return cursor"), "W_E");
    Run("Mouse('MouseMotion', 500, 698)");
    EXPECT_EQ(Str("return cursor"), "N_S");
    Run("Mouse('MouseMotion', 1095, 695)");
    EXPECT_EQ(Str("return cursor"), "NW_SE");
    Run("Mouse('MouseMotion', 1095, 105)");
    EXPECT_EQ(Str("return cursor"), "NE_SW");
    Run("Mouse('MouseMotion', 500, 120)");
    EXPECT_EQ(Str("return cursor"), "MOVE_WINDOW");
    Run("Mouse('MouseMotion', 500, 400)");
    EXPECT_EQ(Str("return cursor"), "default");
    Run("Mouse('MouseMotion', 1097, 400) catcher:HandleEvent({ Type = 'MouseExit' })");
    EXPECT_EQ(Str("return cursor"), "default");
    // A dialog closed with the resize cursor showing gives the cursor back.
    Run("Mouse('MouseMotion', 1097, 400) catcher:OnDestroy()");
    EXPECT_EQ(Str("return cursor"), "default");
  }

  TEST_F(
    LuaLauncherWidgets,
    ADimmedDialogCoversTheScreenAndAnUndimmedOneOnlyItsPanel
  )
  {
    Run(R"(
      root = Control()
      dimmed = Modal(root, 400, 300)
      dimmed.panel:Place(760, 390, 400, 300)
      clear = Modal(root, 1000, 600, { see = true })
      clear.panel:Place(100, 100, 1000, 600)
      boxes = ModalBoxes()
    )");
    EXPECT_EQ(Num("return table.getn(boxes)"), 8.0);
    EXPECT_TRUE(Bool("return clear.noHits == true and dimmed.noHits == nil"));
    EXPECT_TRUE(Bool("return clear.color ~= dimmed.color"));
    // Either order: the dialogs are kept in a table without one.
    EXPECT_EQ(
      Str(
        "local a = boxes[1] .. ',' .. boxes[2] .. ',' .. boxes[3] .. ',' .. boxes[4] "
        "local b = boxes[5] .. ',' .. boxes[6] .. ',' .. boxes[7] .. ',' .. boxes[8] "
        "if a > b then a, b = b, a end return a .. ' ' .. b"
      ),
      "0,0,1920,1080 100,100,1100,700"
    );
    Run("clear.destroyed = true dimmed.destroyed = true");
    EXPECT_EQ(Num("return table.getn(ModalBoxes())"), 0.0);
  }

  TEST_F(
    LuaLauncherWidgets,
    ADialogIsNoLargerThanTheScreenLeavesIt
  )
  {
    Run("screen:Place(0, 0, 882, 411) root = Control() large = Modal(root, 1000, 560) small = Modal(root, 400, 300)");
    EXPECT_EQ(Str("return large.panel.Width() .. 'x' .. large.panel.Height()"), "866x395");
    EXPECT_EQ(Str("return small.panel.Width() .. 'x' .. small.panel.Height()"), "400x300");
  }

  // Esc, and Back on a phone: one thing at a time, the newest first, and a dialog with more to end than its controls
  // through its own Close. One that went with its screen counts no more.
  TEST_F(
    LuaLauncherWidgets,
    EscClosesTheNewestDialogFirstAndThenNothing
  )
  {
    Run(R"(
      closed = ''
      root = Control()
      function Open(name)
        local cover = Modal(root, 400, 300)
        function cover:Destroy() self.destroyed = true closed = closed .. name .. ' ' end
        return cover
      end
      first = Open('first')
      second = Open('second')
      function second:Close() closed = closed .. 'its own way: ' self:Destroy() end
      gone = Open('gone')
      gone.destroyed = true
    )");
    EXPECT_EQ(Num("return OpenModals()"), 2.0);
    EXPECT_TRUE(Bool("return CloseNewest()"));
    EXPECT_EQ(Str("return closed"), "its own way: second ");
    EXPECT_TRUE(Bool("return CloseNewest()"));
    EXPECT_EQ(Str("return closed"), "its own way: second first ");
    EXPECT_FALSE(Bool("return CloseNewest()"));
    EXPECT_EQ(Num("return OpenModals()"), 0.0);
  }

  TEST_F(
    LuaLauncherWidgets,
    AFingerTakesAListAlongAsFarAsItGoes
  )
  {
    Run(R"(
      area = Control()
      list = { first = 1 }
      function list:Scrolled() return self.first, 5, 20 end
      FollowFinger(area, list, function(first) list.first = first end)
    )");
    EXPECT_TRUE(Bool("return area:IsScrollable('Vert') and not area:IsScrollable('Horz')"));
    Run("area:ScrollLines('Vert', 3)");
    EXPECT_EQ(Num("return list.first"), 4.0);
    Run("least, most, top, bottom = area:GetScrollValues('Vert')");
    EXPECT_EQ(Str("return least .. ',' .. most .. ',' .. top .. ',' .. bottom"), "0,20,3,8");
    Run("area:ScrollLines('Vert', 100)");
    EXPECT_EQ(Num("return list.first"), 16.0);
    Run("area:ScrollLines('Vert', -100)");
    EXPECT_EQ(Num("return list.first"), 1.0);
  }

  // A page 800 units wide from 36, 100; its strip of pages above it ends at 236.
  constexpr const char* kPage = R"(
    page = Control()
    page:Place(36, 100, 800, 300)
    tabs = Control()
    tabs.Height:Set(40)
    last = Control()
    last:Place(36, 50, 200, 36)
    strip = Control()
    strip:Place(36, 50, 800, 36)
    strip.tabs = { items = { last } }
  )";

  TEST_F(
    LuaLauncherWidgets,
    APageHasItsHeadingAndTabsAboveItAndInALowWindowItsTabsStandInTheStrip
  )
  {
    Run(kPage);
    Run("top, title = Heading(page, 'Maps', tabs, strip)");
    EXPECT_EQ(Num("return top()"), 157.0);
    EXPECT_TRUE(Bool("return title ~= nil"));
    EXPECT_EQ(Num("return tabs.Top()"), 100.0);

    Run(kPage);
    Run("low = true top, title = Heading(page, 'Maps', tabs, strip)");
    EXPECT_EQ(Num("return top()"), 100.0);
    EXPECT_TRUE(Bool("return title == nil"));
    EXPECT_EQ(Str("return tabs.Left() .. ',' .. tabs.Top()"), "277,50");

    // A page that is on no strip starts with its tabs.
    Run(kPage);
    Run("top = Heading(page, 'Options', tabs, nil)");
    EXPECT_EQ(Num("return top()"), 149.0);
    EXPECT_EQ(Str("return tabs.Left() .. ',' .. tabs.Top()"), "36,100");
  }

  TEST_F(
    LuaLauncherWidgets,
    ALowWindowsDetailsStandBesideTheRowOverTheList
  )
  {
    Run(kPage);
    Run("row = Control() row:Place(36, 100, 300, 34) list, detail = ListAndDetails(page, page.Top, row, 260)");
    EXPECT_EQ(Str("return list.Top() .. ',' .. detail.Top()"), "152,152");
    EXPECT_EQ(Str("return list.Left() .. ',' .. list.Right() .. ',' .. detail.Left()"), "36,552,576");
    Run("low = true list, detail = ListAndDetails(page, page.Top, row, 260)");
    EXPECT_EQ(Str("return list.Top() .. ',' .. detail.Top()"), "142,100");
    EXPECT_EQ(Str("return list.Right() .. ',' .. detail.Left()"), "564,576");
    Run("list, detail = ListAndDetails(page, page.Top, row, 260, { across = true })");
    EXPECT_EQ(Str("return list.Top() .. ',' .. detail.Top()"), "142,142");
  }

  // Thirty cards of 240 by 150 units, ten apart, over 1000 by 500.
  TEST_F(
    LuaLauncherWidgets,
    CardsKeepTheirSizeAndFillALowWindowsAreaAndScrollToTheLastRow
  )
  {
    Run(R"(
      ScrollMark = function() return { Update = function() end } end
      area = Control()
      area:Place(0, 0, 1000, 500)
      view = { top = 0 }
      function view:Paint() above, places, Place = cards:Fit(30, 240, 150, 10) end
      cards = CardList(area, view)
      view:Paint()
      card = Control()
      Place(card, 6)
    )");
    EXPECT_EQ(Str("return above .. ',' .. places"), "0,12");
    EXPECT_EQ(Str("return card.Left() .. ',' .. card.Top() .. ',' .. card.Width()"), "250,160,0");
    Run("cards:ScrollTo(3)");
    EXPECT_EQ(Num("return above"), 8.0);
    Run("cards:ScrollTo(100)");
    EXPECT_EQ(Num("return above"), 20.0);
    Run("low = true cards = CardList(area, view) view:Paint() Place(card, 6)");
    EXPECT_EQ(Str("return card.Left() .. ',' .. card.Top()"), "250,170");
    EXPECT_EQ(Str("return card.Width() .. ',' .. card.Height()"), "240,160");
  }

  TEST_F(
    LuaLauncherWidgets,
    ButtonsThatDontFitARowGoOnInTheNext
  )
  {
    Run(R"(
      area = Control()
      area:Place(50, 20, 250, 100)
      buttons = {}
      for i = 1, 5 do buttons[i] = Control() buttons[i].Width:Set(100) end
      Flow(area, buttons, 10, 38)
      places = {}
      for i, button in buttons do places[i] = button.Left() .. ':' .. button.Top() end
    )");
    EXPECT_EQ(Str("return table.concat(places, ' ')"), "50:20 160:20 50:58 160:58 50:96");
  }

  TEST_F(
    LuaLauncherWidgets,
    TheGameMenuAndTheTouchSchemesListOfOpenedThingsLoad
  )
  {
    for (const char* name : {"/../game/gamemenu.lua", "/../griff/opened.lua"}) {
      const std::string path = std::string(SCFA_LAUNCHER_LUA_DIR) + name;
      std::ifstream in(path, std::ios::binary);
      ASSERT_TRUE(in.good()) << path;
      const std::string source{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
      std::string message;
      EXPECT_EQ(Load(source, &message), 0) << path << ": " << message;
    }
  }
} // namespace
