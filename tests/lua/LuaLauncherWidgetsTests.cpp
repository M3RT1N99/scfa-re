// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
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
      LoadLauncherLang();
      Run(
        R"(
        function LOG() end
        files = {}
        lookups = 0
        function DiskGetFileInfo(path) lookups = lookups + 1 return files[path] and {} or false end
        local function Edge()
          return setmetatable({ Set = function(self, value) self.value = value end },
                              { __call = function() return 100 end })
        end
        local function Noop() end
        local function ListControl()
          return { Left = Edge(), Right = Edge(), Top = Edge(), Bottom = Edge(), Width = Edge(), Height = Edge(),
                   Depth = Edge(), SetText = Noop, SetSolidColor = Noop, SetClip = Noop, DisableHitTest = Noop }
        end
        local function Noop() end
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
          if listTest then return ListControl() end
          local control = { Left = Var(0), Top = Var(0), Width = Var(0), Height = Var(0), Depth = Var(0) }
          control.Right = Var(function() return control.Left() + control.Width() end)
          control.Bottom = Var(function() return control.Top() + control.Height() end)
          function control:DisableHitTest() self.noHits = true end
          function control:Destroy() self.destroyed = true end
          function control:SetSolidColor(color) self.color = color end
          function control:SetColors(fill, line) self.fill, self.line = fill, line end
          function control:SetClip(clip) self.clipped = clip end
          function control:SetText(text) self.text = text end
          function control:GetStringAdvance(text) return string.len(text) * 6 end
          function control:GetRootFrame() return screen end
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
          if path == '/scfa/modules/lua/ui/launcher/lang.lua' then return launcherLang end
          if path == '/scfa/modules/lua/ui/launcher/theme.lua' then
            local function Light() local piece = Control() piece.Light = Noop return piece end
            return { Colors = { clear = 'clear', raised = 'raised', selected = 'selected', hover = 'hover' },
                     Wash = Light, Lightable = function(piece) piece.Light = Noop return piece end, Press = Noop,
                     Underline = Light, HoverFill = function() return 'hover' end,
                     Upper = launcherLang.Upper, Cell = Control, Text = Control, SetText = Noop, SetColor = Noop, Touch = function() return false end,
                     RowHeight = function() return 28 end, Scale = function(n) return n end, Low = function() return low end,
                     SetVisible = function(control, visible) control.visible = visible end,
                     Rect = function(parent, color) local rect = Control() rect.parent = parent rect.color = color return rect end,
                     Panel = function() return Control() end, Title = function() return Control() end, HitArea = Noop,
                     SizeFromEdges = function() end, Brackets = function() end, WheelArea = function() end,
                     WheelNotches = function(event) return event.WheelRotation > 0 and -1 or 1 end }
          elseif path == '/scfa/modules/lua/ui/launcher/avatars.lua' then
            -- avatarOf: login -> address; avatarFiles: address -> the picture once it is there
            return { Width = 40, Height = 20,
                     Of = function(login) return avatarOf and avatarOf[login] end,
                     Get = function(url, tag)
                       if avatarFiles and avatarFiles[url] then return avatarFiles[url] end
                       avatarWaiter = tag
                       return nil
                     end }
          elseif path == '/lua/user/prefs.lua' then
            return { GetFromCurrentProfile = function(key) return saved and saved[key] end,
                     SetToCurrentProfile = function(key, value) saved = { [key] = value } end }
          elseif path == '/lua/ui/uiutil.lua' then
            return { GetCursor = function(name) return name end, UIFile = function(path) return path end }
          elseif path == '/scfa/modules/lua/ui/launcher/anim.lua' then
            animStub = animStub or {
              DialogIn = function() end,
              Boost = function() end,
              SmoothScroll = function(key, onApply)
                local cur, max = 0, 0
                return {
                  Current = function() return cur end,
                  Target = function() return cur end,
                  Max = function() return max end,
                  SetMax = function(_, m) max = math.max(0, m or 0); if cur > max then cur = max end end,
                  Sync = function(_, p) cur = math.max(0, math.min(max, p or 0)) end,
                  Jump = function(_, p) cur = math.max(0, math.min(max, p or 0)); onApply(cur) end,
                  ScrollTo = function(_, p) cur = math.max(0, math.min(max, p or 0)); onApply(cur) end,
                  ScrollBy = function(self, d) self:ScrollTo(cur + (d or 0)) end,
                  Stop = function() end,
                }
              end,
            }
            return animStub
          elseif path == '/lua/maui/bitmap.lua' then
            return { Bitmap = function()
              local image = { Left = Edge(), Top = Edge(), Depth = Edge(), loads = 0 }
              function image:DisableHitTest() end
              function image:SetTexture(texture) self.texture = texture self.loads = self.loads + 1 end
              return image
            end }
          elseif path == '/lua/maui/group.lua' then
            return { Group = Control }
          elseif path == '/lua/lazyvar.lua' then
            return { Create = Var }
          elseif path == '/lua/maui/layouthelpers.lua' then
            return { SetHeight = Noop, AtLeftIn = Noop, AtVerticalCenterIn = Noop, FillParent = Noop, AtCenterIn = Noop,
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

    static std::string ReadEscapedLauncherLua(
      const std::string& name
    )
    {
      std::ifstream in(std::string(SCFA_LAUNCHER_LUA_DIR) + "/" + name, std::ios::binary);
      EXPECT_TRUE(in.good()) << name;
      std::string src{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
      std::string out;
      for (const char ch : src) {
        if (ch == '\\') {
          out += "\\\\";
        } else if (ch == '"') {
          out += "\\\"";
        } else if (ch == '\n') {
          out += "\\n";
        } else if (ch == '\r') {
        } else {
          out.push_back(ch);
        }
      }
      return out;
    }

    void InstallRealAnimFling()
    {
      Run("RealAnimSrc = \"" + ReadEscapedLauncherLua("anim.lua") + "\"");
      Run(R"(
        boosts = {}
        local capturedDriver
        local env = setmetatable({
          HasCommandLineArg = function() return false end,
          GetSystemTimeSeconds = function() return 0 end,
        }, { __index = _G })
        env.import = function(path)
          if path == '/lua/maui/layouthelpers.lua' then
            return { AtLeftTopIn = function() end, ScaleNumber = function(n) return n end }
          elseif path == '/lua/maui/group.lua' then
            return { Group = function()
              local g = Control()
              function g:SetNeedsFrameUpdate(on) self.needsFrame = on end
              capturedDriver = g
              return g
            end }
          elseif path == '/lua/user/prefs.lua' then
            return { GetOption = function() return nil end }
          end
          return nil
        end
        local fn, err = loadstring(RealAnimSrc)
        assert(fn, err)
        setfenv(fn, env)
        fn()
        local root = Control()
        root:Place(0, 0, 1920, 1080)
        env.Attach(root)
        realAnim = env
        animStub.Follow = env.Follow
        animStub.StopFollow = env.StopFollow
        animStub.Fling = env.Fling
        animStub.Ensure = env.Ensure
        animStub.ReduceMotion = env.ReduceMotion
        animStub.Boost = function(key, on)
          table.insert(boosts, on == true)
          return env.Boost(key, on)
        end
        StepAnim = function(dt)
          if capturedDriver and capturedDriver.needsFrame and capturedDriver.OnFrame then
            capturedDriver:OnFrame(dt)
          end
        end
        ActiveFollowers = function()
          return env.Running()
        end
      )");
    }
  };

  TEST_F(
    LuaLauncherWidgets,
    SortingReadsEachKeyOnceAndPreservesTiesAndMissingValues
  )
  {
    Run(R"(
      items = {
        { id = 'a', value = 'Tom' }, { id = 'b', value = '#4' }, { id = 'c', value = '' },
        { id = 'd', value = '1,203' }, { id = 'e', value = 4 }, { id = 'f', value = 'tom' },
        { id = 'g' }, { id = 'h', value = 'Alice' }
      }
      reads = 0
      function Order(down)
        local sorted = Sorted(items, function(item) reads = reads + 1 return item.value end, down)
        local names = {}
        for i, item in sorted do names[i] = item.id end
        return table.concat(names)
      end
    )");
    EXPECT_EQ(Str("return Order(false)"), "bedhafcg");
    EXPECT_EQ(Str("return Order(true)"), "afhdbecg");
    EXPECT_EQ(Num("return reads"), 16.0);
    EXPECT_TRUE(Bool("return items[1].id == 'a' and items[8].id == 'h'"));
  }

  TEST_F(
    LuaLauncherWidgets,
    AListResizesOnlyItsTailAndRepaintsChangedRows
  )
  {
    Run(R"(
      function ScrollMark() end
      local function Name(item) return item.key end
      local function Hover(item) hovered = item and item.key or false end
      list = VirtualList({}, { { 'Title', 0.5, Name }, { 'Map', 0.5, Name } },
                         function() end, { sort = false, onHover = Hover })
      list.body:Place(10, 0, 400, 84)
      list.items = { { key='a' }, { key='b' }, { key='c' }, { key='d' }, { key='e' }, { key='f' } }
      list:Paint()
      first, fifth = list.rows[1], list.rows[5]
      writes = 0
      function first:SetSolidColor(color) self.color = color writes = writes + 1 end
      list:Paint()
    )");
    EXPECT_EQ(Num("return writes"), 0.0);
    EXPECT_EQ(Num("return first.cells[1].Right()"), 204.0);
    Run(R"(
      first:HandleEvent({ Type='MouseEnter' })
      list.body:Place(10, 0, 600, 112)
      list:Paint()
      sixth = list.rows[6]
    )");
    EXPECT_TRUE(Bool("return first == list.rows[1] and not first.destroyed and sixth and hovered == 'a'"));
    EXPECT_EQ(Num("return first.cells[1].Right()"), 304.0);
    EXPECT_TRUE(Bool("return first.color == 'hover' and writes == 1"));
    Run(R"(
      list.selectedKey = 'a'
      list:Paint()
      list:Paint()
      sixth:HandleEvent({ Type='MouseEnter' })
      list.body.Height:Set(56)
      list:Paint()
    )");
    EXPECT_TRUE(
      Bool("return list.rows[1] == first and table.getn(list.rows) == 4 and fifth.destroyed and sixth.destroyed")
    );
    EXPECT_TRUE(Bool("return not hovered and not list.hoverRow and first.color == 'selected' and writes == 2"));
    Run("list.items[1] = { key='new' } list:Paint()");
    EXPECT_TRUE(Bool("return first.item.key == 'new' and first.color == 'clear' and writes == 3"));
  }

  // The rows of a ring move with their items, so each has to stand at its item's place, with the light at the mouse's.
  TEST_F(
    LuaLauncherWidgets,
    ARingOfRowsShowsEachItemAtItsPlaceAndTheLightUnderTheMouse
  )
  {
    Run(R"(
      function ScrollMark() end
      local function Name(item) return item.key end
      local function Hover(item) hovered = item and item.key or false end
      list = VirtualList({}, { { 'Title', 1, Name } }, function() end,
                         { sort = false, onHover = Hover, ringBuffer = true })
      list.body:Place(10, 0, 400, 84)
      function Items(keys)
        local items = {}
        for i = 1, string.len(keys) do items[i] = { key = string.sub(keys, i, i) } end
        return items
      end
      -- The keys from the top down, '-' for an empty row, and which of them are lit.
      function Shown()
        local byPlace, text, lit = {}, '', ''
        for _, row in list.rows do byPlace[row.offsetPx / 28 + 1] = row end
        for place = 1, table.getn(list.rows) do
          local row = byPlace[place]
          local key = row.item and row.item.key or '-'
          text = text .. key
          if row.color == 'hover' then lit = lit .. key end
        end
        return text .. ' ' .. lit
      end
      function Scroll(top) list.top = top list:Paint() return Shown() end
      list.items = Items('abcdefghijkl')
      list:Paint()
    )");
    EXPECT_EQ(Str("return Shown()"), "abcde ");
    Run("entered = list.rows[2] entered:HandleEvent({ Type='MouseEnter' })");
    EXPECT_EQ(Str("return Shown() .. ' ' .. hovered"), "abcde b b");
    EXPECT_EQ(Str("return Scroll(2) .. ' ' .. hovered"), "bcdef c c");
    EXPECT_EQ(Str("return Scroll(7) .. ' ' .. hovered"), "ghijk h h");
    EXPECT_EQ(Str("return Scroll(4) .. ' ' .. hovered"), "defgh e e");
    // The engine tells the row that the mouse came to, wherever that one is now.
    Run("entered:HandleEvent({ Type='MouseExit' })");
    EXPECT_EQ(Str("return Shown()"), "defgh ");
    EXPECT_TRUE(Bool("return not hovered and not list.hoverRow"));
    // Another height, and fewer items than rows while scrolled down.
    Run("list.body.Height:Set(140)");
    EXPECT_EQ(Str("return Scroll(3)"), "cdefghi ");
    Run("list.body.Height:Set(56)");
    EXPECT_EQ(Str("return Scroll(6)"), "fghi ");
    Run("list:SetItems(Items('xy'))");
    EXPECT_EQ(Str("return Shown()"), "xy-- ");
  }

  TEST_F(
    LuaLauncherWidgets,
    PlayerTagReusesItsFlagButStillFollowsChangesAndLateFacts
  )
  {
    Run(R"(
      files['/countries/gb.dds'] = true
      tag = PlayerTag({}, 13)
      player = { login='A', country='GB', clan='one' }
      tag:Set(player)
      player.login, player.color = 'B', 'red'
      tag:Set(player)
    )");
    EXPECT_TRUE(Bool("return lookups == 1 and tag.flag.loads == 1 and tag.flag.visible"));
    EXPECT_TRUE(Bool("return tag.login == 'B' and tag.color == 'red' and tag.name.Left() == 31"));
    Run("tag:Set({ login='C' })");
    EXPECT_TRUE(Bool("return not tag.flag.visible and tag.name.Left() == 0"));
    Run(R"(
      function FafOnline_Player(login) return { country='au', clan='two' } end
      tag:Set({ login='C' })
    )");
    EXPECT_TRUE(Bool("return not tag.flag.visible and tag.name.Left() == 5"));
    Run("files['/countries/au.dds'] = true tag:Set({ login='C' })");
    EXPECT_TRUE(
      Bool("return tag.flag.texture == '/countries/au.dds' and tag.flag.loads == 2 and tag.name.Left() == 31")
    );
    Run("tag:Set(nil)");
    EXPECT_TRUE(Bool("return not tag.flag.visible and tag.name.Left() == 0 and tag.login == nil"));
  }

  TEST_F(
    LuaLauncherWidgets,
    PlayerTagShowsThePictureFafGaveBetweenTheFlagAndTheClan
  )
  {
    Run(R"(
      files['/countries/gb.dds'] = true
      avatarOf = { A = 'https://content.example/avatars/a.png' }
      tag = PlayerTag({}, 13)
      tag:Set({ login='A', country='GB', clan='one' })
    )");
    // Still downloading: the name stands where it stood, and the tag waits to be told.
    EXPECT_TRUE(Bool("return not tag.avatar.visible and tag.name.Left() == 31 and avatarWaiter == tag"));
    Run("avatarFiles = { ['https://content.example/avatars/a.png'] = '/thumbnails/a.png' } tag:AvatarCame()");
    EXPECT_TRUE(Bool("return tag.avatar.visible and tag.avatar.texture == '/thumbnails/a.png'"));
    EXPECT_TRUE(Bool("return tag.name.Left() == 77")); // flag 26, picture 40 + 6, clan gap 5
    // The same picture again is not loaded again; a player without one gives the room back.
    Run("tag:Set({ login='A', country='GB', clan='one' })");
    EXPECT_TRUE(Bool("return tag.avatar.loads == 1 and tag.name.Left() == 77"));
    Run("tag:Set({ login='B', country='GB', clan='one' })");
    EXPECT_TRUE(Bool("return not tag.avatar.visible and tag.name.Left() == 31"));
    // No flag: the picture starts the tag. A caller can also say there is none.
    Run("tag:Set({ login='A', clan='one' })");
    EXPECT_TRUE(Bool("return tag.avatar.visible and tag.name.Left() == 51 and tag.name.Width() == 0"));
    Run("tag:Set({ login='A', clan='one', avatar=false })");
    EXPECT_TRUE(Bool("return not tag.avatar.visible and tag.name.Left() == 5"));
    // In a column: the picture is left out when the name would pass the column's edge, and is back when it fits.
    Run("tag.name.Width:Set(60) tag.roomRight = function() return 100 end tag:Set({ login='A', clan='one' })");
    EXPECT_TRUE(Bool("return not tag.avatar.visible and tag.name.Left() == 5"));
    Run("tag.roomRight = function() return 120 end tag:Set({ login='A', clan='one' })");
    EXPECT_TRUE(Bool("return tag.avatar.visible and tag.name.Left() == 51"));
  }

  TEST_F(
    LuaLauncherWidgets,
    TileAndHeaderSortingShareTheSavedDirectionAndReset
  )
  {
    Run(R"(
      local state = SortState('games')
      state:Set('Players', true)
      local restored = SortState('games')
      assert(restored.column == 'Players' and restored.down)
      restored:Click('Players')
      assert(SortState('games').column == nil)
      restored:Click('Map')
      assert(SortState('games').column == 'Map' and not restored.down)
    )");
  }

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

  TEST_F(
    LuaLauncherWidgets,
    RightClickSelectsTheCurrentRowWithoutWatching
  )
  {
    Run(R"(
      listTest = true
      function ScrollMark() end
      local function Pick(item, double) selected, watched = item.key, double end
      local function Menu(item, row, event)
        target, menuRow, mouseX, mouseY = item.key, row, event.MouseX, event.MouseY
      end
      local columns = { { 'Title', 1, function(item) return item.key end } }
      list = VirtualList({}, columns, Pick, { onContext = Menu })
      list.items = { { key = 'A' }, { key = 'B' } }
      list:Paint()
      row = list.rows[1]
      list.selectedKey = 'B'
      click = { Type = 'ButtonPress', Modifiers = { Right = true }, MouseX = 73, MouseY = 26 }
      handled = row:HandleEvent(click)
    )");
    EXPECT_TRUE(Bool("return handled and menuRow == row and mouseX == 73 and mouseY == 26"));
    EXPECT_TRUE(Bool("return target == 'A' and selected == 'A' and list:Selected().key == 'A' and not watched"));
    Run(R"(
      target = nil
      list:SetItems({})
      handled = row:HandleEvent(click)
    )");
    EXPECT_TRUE(Bool("return not handled and target == nil"));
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
    OnlyVisibleReplaysBindMapPicturesAndReusedRowsClearThem
  )
  {
    Run(R"(
      listTest = true
      function ScrollMark() end
      function MapPicture(frame)
        function frame:SetMap(folder) self.map = folder end
      end
      reads = 0
      local function Folder(item) reads = reads + 1 return item.folder end
      local function Pick(item, double) if double then watched = item.key end end
      list = VirtualList({}, { { 'Title', 1, function(item) return item.key end, mapThumbnail = Folder } }, Pick)
      list.items = { { key = 'A', folder = 'alpha' }, { key = 'B', folder = 'beta' }, { key = 'C' }, { key = 'D' }, { key = 'E' } }
      list:Paint()
      first, second = list.rows[1].mapFrame, list.rows[2].mapFrame
    )");
    EXPECT_EQ(Num("return reads"), 4.0); // Two full rows plus the two smooth-scroll buffer rows.
    EXPECT_EQ(Str("return first.map"), "alpha");
    Run("list:ScrollLines(nil, 1)");
    EXPECT_EQ(Str("return first.map"), "beta");
    EXPECT_TRUE(Bool("return second.visible and second.map == nil"));
    Run("list.rows[1]:HandleEvent({ Type = 'ButtonDClick', Modifiers = { Left = true } })");
    EXPECT_EQ(Str("return watched"), "B");
    Run("list:SetItems({})");
    EXPECT_TRUE(Bool("return not first.visible and not second.visible and first.map == nil"));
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
    // one that fades out is closed already
    Run("root = Control() Open('leaving') root.scfaLeaving = true");
    EXPECT_EQ(Num("return OpenModals()"), 0.0);
    EXPECT_FALSE(Bool("return CloseNewest()"));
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
    EXPECT_TRUE(Bool("return area.ScrollTouch == nil"));
  }

  TEST_F(
    LuaLauncherWidgets,
    FollowFingerSmoothScrollTouchDragsFlingsAndStops
  )
  {
    InstallRealAnimFling();
    Run(R"(
      area = Control()
      area:Place(0, 0, 200, 100) -- 5 visible rows -> 20 px per row
      list = { first = 1 }
      wheelCalls = 0
      function list:Scrolled() return self.first, 5, 40 end
      function list:ScrollToFloat(pos) self.first = pos end
      function list:ScrollWheel() wheelCalls = wheelCalls + 1 end
      FollowFinger(area, list, function(first) list:ScrollToFloat(first) end)
    )");
    EXPECT_TRUE(Bool("return area.ScrollTouch ~= nil"));
    // 1:1 drag: -20 px (upward drag) moves 1.0 row forward; -10 px moves 0.5 row (no integer quantization).
    Run("area:ScrollTouch('drag', -20)");
    EXPECT_NEAR(Num("return list.first"), 2.0, 0.001);
    EXPECT_TRUE(Bool("return boosts[table.getn(boosts)] == true"));
    Run("area:ScrollTouch('drag', -10)");
    EXPECT_NEAR(Num("return list.first"), 2.5, 0.001);
    // Fling upward at -400 px/s: releases boost, installs follower, glides forward.
    Run("area:ScrollTouch('fling', -400)");
    EXPECT_TRUE(Bool("return boosts[table.getn(boosts)] == false and ActiveFollowers() == 1"));
    Run("local before = list.first StepAnim(0.05) after = list.first");
    EXPECT_GT(Num("return after"), 2.5);
    // Wheel rotation cancels active fling immediately before forwarding.
    Run("list:ScrollWheel()");
    EXPECT_EQ(Num("return wheelCalls"), 1.0);
    EXPECT_EQ(Num("return ActiveFollowers()"), 0.0);
    // Stop cancels active fling immediately.
    // It says that the list was gliding: the tap that stopped it clicks nothing. One on a list at rest does.
    Run("area:ScrollTouch('fling', -400) stopped = area:ScrollTouch('stop', 0) again = area:ScrollTouch('stop', 0)");
    EXPECT_EQ(Num("return ActiveFollowers()"), 0.0);
    EXPECT_TRUE(Bool("return stopped == true and again == false"));
    // Fling to completion settles and removes the follower automatically.
    Run("area:ScrollTouch('fling', -400) for i = 1, 120 do StepAnim(0.05) end");
    EXPECT_EQ(Num("return ActiveFollowers()"), 0.0);
    EXPECT_GT(Num("return list.first"), Num("return after"));
  }

  TEST_F(
    LuaLauncherWidgets,
    FollowFingerFlingSurvivesSmoothScrollJumpOnSameAreaKey
  )
  {
    InstallRealAnimFling();
    Run(R"(
      local anim = import('/scfa/modules/lua/ui/launcher/anim.lua')
      -- Simulate TextView / Glass.ScrollArea where the SmoothScroll key is the same control as `area`.
      area = Control()
      area:Place(0, 0, 200, 100)
      area.first = 1
      function area:Scrolled() return self.first, 5, 60 end
      function area:ScrollToFloat(pos)
        anim.StopFollow(self)
        self.first = pos
      end
      FollowFinger(area, area, function(first) area:ScrollToFloat(first) end)
      area:ScrollTouch('fling', -400)
      StepAnim(0.05)
      afterOne = area.first
      aliveAfterOne = ActiveFollowers()
      StepAnim(0.05)
      afterTwo = area.first
      for i = 1, 120 do StepAnim(0.05) end
    )");
    EXPECT_EQ(Num("return aliveAfterOne"), 1.0);
    EXPECT_GT(Num("return afterOne"), 1.0);
    EXPECT_GT(Num("return afterTwo"), Num("return afterOne"));
    EXPECT_EQ(Num("return ActiveFollowers()"), 0.0);
  }

  TEST_F(
    LuaLauncherWidgets,
    FollowFingerTwoListsFlingIndependently
  )
  {
    InstallRealAnimFling();
    Run(R"(
      areaA = Control()
      areaA:Place(0, 0, 200, 100)
      listA = { first = 1 }
      function listA:Scrolled() return self.first, 5, 60 end
      function listA:ScrollToFloat(pos) self.first = pos end
      FollowFinger(areaA, listA, function(first) listA:ScrollToFloat(first) end)

      areaB = Control()
      areaB:Place(220, 0, 420, 100)
      listB = { first = 1 }
      function listB:Scrolled() return self.first, 5, 60 end
      function listB:ScrollToFloat(pos) self.first = pos end
      FollowFinger(areaB, listB, function(first) listB:ScrollToFloat(first) end)

      -- Fling list A and let it glide.
      areaA:ScrollTouch('fling', -400)
      StepAnim(0.05)
      aAfterFirstStep = listA.first
      followersAfterA = ActiveFollowers()

      -- Touch, drag, and fling list B while list A is still gliding.
      areaB:ScrollTouch('stop', 0)
      areaB:ScrollTouch('drag', -20)
      areaB:ScrollTouch('fling', -400)
      followersAfterB = ActiveFollowers()
      aBeforeBothStep = listA.first
      bBeforeBothStep = listB.first
      StepAnim(0.05)
      aAfterBothStep = listA.first
      bAfterBothStep = listB.first

      -- Catching list A stops only A; list B keeps gliding.
      areaA:ScrollTouch('stop', 0)
      followersAfterStopA = ActiveFollowers()
      aBeforeFinalStep = listA.first
      bBeforeFinalStep = listB.first
      StepAnim(0.05)
      aAfterFinalStep = listA.first
      bAfterFinalStep = listB.first
    )");
    EXPECT_GT(Num("return aAfterFirstStep"), 1.0);
    EXPECT_EQ(Num("return followersAfterA"), 1.0);
    EXPECT_EQ(Num("return followersAfterB"), 2.0);
    EXPECT_GT(Num("return aAfterBothStep"), Num("return aBeforeBothStep"));
    EXPECT_GT(Num("return bAfterBothStep"), Num("return bBeforeBothStep"));
    EXPECT_EQ(Num("return followersAfterStopA"), 1.0);
    EXPECT_EQ(Num("return aAfterFinalStep"), Num("return aBeforeFinalStep"));
    EXPECT_GT(Num("return bAfterFinalStep"), Num("return bBeforeFinalStep"));
  }

  TEST_F(
    LuaLauncherWidgets,
    RealAnimFlingSurvivesQuantizedApplyAndStopsOnExternalChange
  )
  {
    InstallRealAnimFling();
    Run(R"(
      local pos = 0
      local key = {}
      local started = realAnim.Fling(key, -800, {
        getState = function() return pos, 0, 2000, 1 end,
        -- Quantize far beyond externalTol (0.001): fling must still glide using post-apply position.
        apply = function(p) pos = math.floor(p * 20 + 0.5) / 20 end,
      })
      assert(started)
      StepAnim(0.05)
      afterOne = pos
      aliveAfterOne = ActiveFollowers()
      StepAnim(0.05)
      afterTwo = pos
      aliveAfterTwo = ActiveFollowers()

      -- Simulate an external scroll jump between frames; next step must cancel the fling.
      pos = pos + 5
      local jumped = pos
      StepAnim(0.05)
      afterJump = pos
      aliveAfterJump = ActiveFollowers()
      jumpedPos = jumped
    )");
    EXPECT_EQ(Num("return aliveAfterOne"), 1.0);
    EXPECT_GT(Num("return afterOne"), 0.0);
    EXPECT_EQ(Num("return aliveAfterTwo"), 1.0);
    EXPECT_GT(Num("return afterTwo"), Num("return afterOne"));
    EXPECT_EQ(Num("return aliveAfterJump"), 0.0);
    EXPECT_FLOAT_EQ(Num("return afterJump"), Num("return jumpedPos"));
  }

  TEST_F(
    LuaLauncherWidgets,
    RealAnimFlingIsFrameRateIndependentAcross60And120Hz
  )
  {
    Run("RealAnimSrc = \"" + ReadEscapedLauncherLua("anim.lua") + "\"");
    Run(R"(
      function MeasureFling(hz)
        local captured
        local env = setmetatable({
          HasCommandLineArg = function() return false end,
        }, { __index = _G })
        env.import = function(path)
          if path == '/lua/maui/layouthelpers.lua' then
            return { AtLeftTopIn = function() end, ScaleNumber = function(n) return n end }
          elseif path == '/lua/maui/group.lua' then
            return { Group = function()
              local g = Control()
              function g:SetNeedsFrameUpdate(on) self.needsFrame = on end
              captured = g
              return g
            end }
          elseif path == '/lua/user/prefs.lua' then
            return { GetOption = function() return nil end }
          end
          return nil
        end
        local fn, err = loadstring(RealAnimSrc)
        assert(fn, err)
        setfenv(fn, env)
        fn()
        local root = Control()
        root:Place(0, 0, 1920, 1080)
        env.Attach(root)
        local pos = 0
        local key = {}
        local started = env.Fling(key, -800, {
          animRoot = root,
          getState = function() return pos, 0, 2000, 1 end,
          apply = function(p) pos = p end,
        })
        assert(started)
        local dt = 1.0 / hz
        local frames = hz * 3
        for i = 1, frames do
          if captured.needsFrame and captured.OnFrame then
            captured:OnFrame(dt)
          end
        end
        return pos, captured.needsFrame and 1 or 0
      end
      d60, alive60 = MeasureFling(60)
      d120, alive120 = MeasureFling(120)
    )");
    EXPECT_EQ(Num("return alive60"), 0.0);
    EXPECT_EQ(Num("return alive120"), 0.0);
    EXPECT_GT(Num("return d60"), 300.0);
    EXPECT_NEAR(Num("return d60"), Num("return d120"), 2.0);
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
    EXPECT_EQ(Str("return above .. ',' .. places"), "0,20");
    EXPECT_TRUE(Bool("return area.clipped"));
    EXPECT_EQ(Str("return card.Left() .. ',' .. card.Top() .. ',' .. card.Width()"), "250,160,0");
    Run("cards:ScrollTo(3)");
    EXPECT_EQ(Num("return above"), 8.0);
    Run("cards:ScrollTo(100)");
    EXPECT_EQ(Num("return above"), 16.0);
    // ScrollWheel is exposed for ScrollMark so wheel events over the scrollbar scroll by 0.65 rows, not 3.
    Run("cards:ScrollTo(1) cards:ScrollWheel({ Type = 'WheelRotation', WheelRotation = -120, WheelDelta = 120 })");
    EXPECT_NEAR(Num("return cards:Scrolled()"), 1.65, 1e-6);
    Run("cards:ScrollToFloat(1.4) view:Paint()");
    EXPECT_EQ(Num("return view.top"), 0.0);
    EXPECT_NEAR(Num("return cards.scrollOffset"), 0.4, 1e-6);
    EXPECT_EQ(Num("return card.Top()"), 96.0);
    Run("view:ResetScroll() view:Paint()");
    EXPECT_EQ(Num("return view.top"), 0.0);
    EXPECT_EQ(Num("return cards.scrollOffset"), 0.0);
    EXPECT_EQ(Num("return card.Top()"), 160.0);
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

  TEST_F(
    LuaLauncherWidgets,
    SmoothScrollAccumulatesFractionalWheelEasesOverFramesAndRespectsReduceMotion
  )
  {
    const std::string animPath = std::string(SCFA_LAUNCHER_LUA_DIR) + "/anim.lua";
    std::ifstream animIn(animPath, std::ios::binary);
    ASSERT_TRUE(animIn.good()) << animPath;
    const std::string animSource{std::istreambuf_iterator<char>(animIn), std::istreambuf_iterator<char>()};

    Run(R"(
      reduceMotion = false
      frameDriver = nil
      conCmds = {}
      function ConExecute(cmd) table.insert(conCmds, cmd) end
      function HasCommandLineArg() return false end
      local origImport = import
      function import(path)
        if path == '/lua/user/prefs.lua' then
          return { GetOption = function() return reduceMotion end }
        elseif path == '/lua/maui/group.lua' then
          return {
            Group = function(p, name)
              local g = origImport('/lua/maui/group.lua').Group(p, name)
              function g:SetNeedsFrameUpdate(need) self.needsFrame = need end
              frameDriver = g
              return g
            end
          }
        end
        return origImport(path)
      end
      function LoadModule(src)
        local env = setmetatable({}, { __index = _G })
        local fn, err = loadstring(src)
        assert(fn, err)
        setfenv(fn, env)
        fn()
        return env
      end
    )");

    // Load anim.lua into isolated environment and verify SmoothScroll.
    std::string escapedAnim;
    for (char c : animSource) {
      if (c == '\\' || c == '"') {
        escapedAnim.push_back('\\');
      } else if (c == '\n') {
        escapedAnim += "\\n";
        continue;
      } else if (c == '\r') {
        continue;
      }
      escapedAnim.push_back(c);
    }
    Run("Anim = LoadModule(\"" + escapedAnim + "\")");

    Run(R"(
      root = Control()
      Anim.Attach(root)
      applied = {}
      scroller = Anim.SmoothScroll('test', function(v) table.insert(applied, v) end, { speed = 15, epsilon = 0.004 })
      scroller:SetMax(10)
      scroller:ScrollBy(0.25)
      scroller:ScrollBy(0.25)
      cmdsAfterScrollStart = table.concat(conCmds, ',')
      targetBeforeTick = scroller:Target()
      curBeforeTick = scroller:Current()
      frameDriver:OnFrame(0.016)
      curAfterOne = scroller:Current()
      frameDriver:OnFrame(0.016)
      curAfterTwo = scroller:Current()
      for i = 1, 60 do
        if frameDriver.needsFrame then
          frameDriver:OnFrame(0.025)
        end
      end
      curSettled = scroller:Current()
      needsFrameSettled = frameDriver.needsFrame
      cmdsAfterSettle = table.concat(conCmds, ',')

      -- Jump snaps immediately without needing frames
      scroller:Jump(3.5)
      curJumped = scroller:Current()

      -- ReduceMotion snaps on ScrollTo
      reduceMotion = true
      scroller:ScrollTo(6.0)
      curReduced = scroller:Current()
    )");

    EXPECT_EQ(Str("return cmdsAfterScrollStart"), "ren_BackdropMotion 1");
    EXPECT_EQ(Str("return cmdsAfterSettle"), "ren_BackdropMotion 1,ren_BackdropMotion 0");
    EXPECT_DOUBLE_EQ(Num("return targetBeforeTick"), 0.5);
    EXPECT_DOUBLE_EQ(Num("return curBeforeTick"), 0.0);
    EXPECT_GT(Num("return curAfterOne"), 0.0);
    EXPECT_LT(Num("return curAfterOne"), 0.5);
    EXPECT_GT(Num("return curAfterTwo") - Num("return curAfterOne"), Num("return curAfterOne"));
    EXPECT_DOUBLE_EQ(Num("return curSettled"), 0.5);
    EXPECT_FALSE(Bool("return needsFrameSettled"));
    EXPECT_DOUBLE_EQ(Num("return curJumped"), 3.5);
    EXPECT_DOUBLE_EQ(Num("return curReduced"), 6.0);

    // Non-silent SetMax applies clamped position; silent SetMax updates position without re-entering onApply.
    Run(R"(
      reduceMotion = false
      applied = {}
      scroller:SetMax(10)
      scroller:Jump(5.0)
      appliedBeforeClamp = table.getn(applied)
      scroller:SetMax(3.0, true)
      curSilentClamped = scroller:Current()
      appliedAfterSilentClamp = table.getn(applied)
      scroller:SetMax(1.5)
      curAppliedClamped = scroller:Current()
      appliedAfterNonSilentClamp = table.getn(applied)
      lastAppliedClamped = applied[appliedAfterNonSilentClamp]

      -- Adding a follower inside a running follower step is safe under Lua 5.0 table iteration.
      stepsA, stepsB = 0, 0
      Anim.Follow('a', function()
        stepsA = stepsA + 1
        Anim.Follow('b', function()
          stepsB = stepsB + 1
          return false
        end)
        return false
      end)
      frameDriver:OnFrame(0.016)
      frameDriver:OnFrame(0.016)

      -- Boost raises backdrop motion hold and clears cleanly on release.
      conCmds = {}
      holdKey = {}
      Anim.Boost(holdKey, true)
      Anim.Boost(holdKey, false)
      boostCmds = table.concat(conCmds, ',')

      -- Re-entrancy guard prevents recursive onApply from SetMax inside onApply.
      reentrantCalls = 0
      reentrantScroller = nil
      reentrantScroller = Anim.SmoothScroll('reentrant', function(pos)
        reentrantCalls = reentrantCalls + 1
        if pos > 1.0 then
          reentrantScroller:SetMax(1.0)
        end
      end)
      reentrantScroller:SetMax(10.0)
      reentrantScroller:Jump(5.0)
      reentrantScroller:SetMax(2.0)
      reentrantCurrent = reentrantScroller:Current()
    )");

    EXPECT_DOUBLE_EQ(Num("return curSilentClamped"), 3.0);
    EXPECT_EQ(Num("return appliedAfterSilentClamp"), Num("return appliedBeforeClamp"));
    EXPECT_DOUBLE_EQ(Num("return curAppliedClamped"), 1.5);
    EXPECT_EQ(Num("return appliedAfterNonSilentClamp"), Num("return appliedAfterSilentClamp") + 1);
    EXPECT_DOUBLE_EQ(Num("return lastAppliedClamped"), 1.5);
    EXPECT_EQ(Num("return stepsA"), 1);
    EXPECT_EQ(Num("return stepsB"), 1);
    EXPECT_EQ(Str("return boostCmds"), "ren_BackdropMotion 1,ren_BackdropMotion 0");
    // Jump(5.0) triggers 1 call (SetMax(1.0) inside it sets current=1.0 without recursing); SetMax(2.0) does not move.
    EXPECT_EQ(Num("return reentrantCalls"), 1);
    EXPECT_DOUBLE_EQ(Num("return reentrantCurrent"), 1.0);
  }

  TEST_F(
    LuaLauncherWidgets,
    ScrollMarkDestroyDuringDragReleasesBoostAndDestroysDragger
  )
  {
    const std::string animPath = std::string(SCFA_LAUNCHER_LUA_DIR) + "/anim.lua";
    std::ifstream animIn(animPath, std::ios::binary);
    ASSERT_TRUE(animIn.good()) << animPath;
    const std::string animSource{std::istreambuf_iterator<char>(animIn), std::istreambuf_iterator<char>()};

    const std::string widgetsPath = std::string(SCFA_LAUNCHER_LUA_DIR) + "/widgets.lua";
    std::ifstream widgetsIn(widgetsPath, std::ios::binary);
    ASSERT_TRUE(widgetsIn.good()) << widgetsPath;
    const std::string widgetsSource{std::istreambuf_iterator<char>(widgetsIn), std::istreambuf_iterator<char>()};

    auto escapeLua = [](const std::string& src) {
      std::string out;
      out.reserve(src.size() + 64);
      for (char c : src) {
        if (c == '\\' || c == '"') {
          out.push_back('\\');
        } else if (c == '\n') {
          out += "\\n";
          continue;
        } else if (c == '\r') {
          continue;
        }
        out.push_back(c);
      }
      return out;
    };

    Run(R"(
      reduceMotion = false
      conCmds = {}
      createdDrag = nil
      postedDrag = nil
      function ConExecute(cmd) table.insert(conCmds, cmd) end
      function HasCommandLineArg() return false end
      local origImport = import
      function import(path)
        if path == '/lua/user/prefs.lua' then
          return { GetOption = function() return reduceMotion end }
        elseif path == '/lua/maui/group.lua' then
          return {
            Group = function(p, name)
              local g = origImport('/lua/maui/group.lua').Group(p, name)
              function g:SetNeedsFrameUpdate(need) self.needsFrame = need end
              return g
            end
          }
        elseif path == '/lua/maui/dragger.lua' then
          return {
            Dragger = function()
              createdDrag = { destroyed = false, Destroy = function(self) self.destroyed = true end }
              return createdDrag
            end,
            PostDragger = function(root, keyCode, drag) postedDrag = drag end
          }
        end
        return origImport(path)
      end
      function LoadModule(src)
        local env = setmetatable({}, { __index = _G })
        local fn, err = loadstring(src)
        assert(fn, err)
        setfenv(fn, env)
        fn()
        return env
      end
    )");

    Run("RealAnim = LoadModule(\"" + escapeLua(animSource) + "\")");
    Run(R"(
      local baseImport = import
      function import(path)
        if path == '/scfa/modules/lua/ui/launcher/anim.lua' then
          return RealAnim
        end
        return baseImport(path)
      end
    )");
    Run("RealWidgets = LoadModule(\"" + escapeLua(widgetsSource) + "\")");

    Run(R"(
      RealAnim.Attach(screen)
      area = Control()
      area:Place(0, 0, 200, 100)
      list = { Scrolled = function() return 1, 5, 20 end, ScrollToFloat = function() end }
      mark = RealWidgets.ScrollMark(area, list)
      mark:Update()
      mark.hit:HandleEvent({ Type = 'ButtonPress', Modifiers = { Left = true }, MouseY = 10, KeyCode = 1 })
      cmdsDuringDrag = table.concat(conCmds, ',')
      hadDragBeforeDestroy = mark.drag ~= nil
      mark.hit:OnDestroy()
      cmdsAfterDestroy = table.concat(conCmds, ',')
      hasDragAfterDestroy = mark.drag ~= nil
      dragDestroyed = createdDrag and createdDrag.destroyed or false
    )");

    EXPECT_EQ(Str("return cmdsDuringDrag"), "ren_BackdropMotion 1");
    EXPECT_TRUE(Bool("return hadDragBeforeDestroy"));
    EXPECT_EQ(Str("return cmdsAfterDestroy"), "ren_BackdropMotion 1,ren_BackdropMotion 0");
    EXPECT_FALSE(Bool("return hasDragAfterDestroy"));
    EXPECT_TRUE(Bool("return dragDestroyed"));
  }

  TEST_F(
    LuaLauncherWidgets,
    ScrollMarkWithHostPlacesBarInOuterGutterAndKeepsTouchOnArea
  )
  {
    Run(R"(
      host = Control()
      host:Place(0, 0, 300, 240)
      area = Control()
      area:Place(0, 40, 290, 200)
      list = { first = 1 }
      function list:Scrolled() return self.first, 5, 20 end
      function list:ScrollToFloat(first) self.first = first end
      mark = ScrollMark(area, list, host)
      mark:Update()
    )");

    EXPECT_TRUE(Bool("return mark.track.parent == host"));
    EXPECT_TRUE(Bool("return mark.thumb.parent == host"));
    EXPECT_TRUE(Bool("return mark.hit.parent == host"));
    EXPECT_EQ(Num("return mark.track.Right()"), 300.0);
    EXPECT_EQ(Num("return mark.thumb.Right()"), 300.0);
    EXPECT_EQ(Num("return mark.hit.Right()"), 300.0);
    EXPECT_EQ(Num("return mark.track.Top()"), 40.0);
    EXPECT_EQ(Num("return mark.track.Bottom()"), 240.0);
    EXPECT_EQ(Num("return mark.hit.Top()"), 40.0);
    EXPECT_EQ(Num("return mark.hit.Bottom()"), 240.0);
    EXPECT_TRUE(Bool("return area:IsScrollable('Vert') == true"));
    EXPECT_TRUE(Bool("return area.ScrollTouch ~= nil"));
    EXPECT_TRUE(Bool("return host.ScrollTouch == nil"));
    // A finger on the bar, which isn't in `area`, scrolls the list as one beside it does: 40 px is a row.
    EXPECT_TRUE(Bool("return mark.hit:IsScrollable('Vert') == true"));
    Run("_, total, from, to = mark.hit:GetScrollValues('Vert') mark.hit:ScrollTouch('drag', -80)");
    EXPECT_EQ(Num("return total * 100 + from * 10 + to"), 2005.0);
    EXPECT_NEAR(Num("return list.first"), 3.0, 0.001);
  }

  TEST_F(
    LuaLauncherWidgets,
    StackLinesAndVisibleLinesFindExactOverlap
  )
  {
    Run(R"(
      empty = {}
      emptyTotal = StackLines(empty)
      eFirst, eLast = VisibleLines(empty, 0, 50)

      lines = { { height = 20 }, { height = 30 }, { height = 50 } }
      total = StackLines(lines)
      y1, y2, y3 = lines[1].y, lines[2].y, lines[3].y

      tFirst, tLast = VisibleLines(lines, 0, 40)
      mFirst, mLast = VisibleLines(lines, 25, 25)
      bFirst, bLast = VisibleLines(lines, 50, 60)
      pFirst, pLast = VisibleLines(lines, 100, 40)
      zFirst, zLast = VisibleLines(lines, 0, 0)
    )");

    EXPECT_EQ(Num("return emptyTotal"), 0.0);
    EXPECT_EQ(Num("return eFirst"), 0.0);
    EXPECT_EQ(Num("return eLast"), -1.0);
    EXPECT_EQ(Num("return total"), 100.0);
    EXPECT_EQ(Num("return y1"), 0.0);
    EXPECT_EQ(Num("return y2"), 20.0);
    EXPECT_EQ(Num("return y3"), 50.0);
    EXPECT_EQ(Num("return tFirst"), 1.0);
    EXPECT_EQ(Num("return tLast"), 2.0);
    EXPECT_EQ(Num("return mFirst"), 2.0);
    EXPECT_EQ(Num("return mLast"), 2.0);
    EXPECT_EQ(Num("return bFirst"), 3.0);
    EXPECT_EQ(Num("return bLast"), 3.0);
    EXPECT_EQ(Num("return pFirst"), 0.0);
    EXPECT_EQ(Num("return pLast"), -1.0);
    EXPECT_EQ(Num("return zFirst"), 0.0);
    EXPECT_EQ(Num("return zLast"), -1.0);
  }

  TEST_F(
    LuaLauncherWidgets,
    ATextViewScrolledToItsEndShowsItsLastLineWhole
  )
  {
    // The Chat page follows its newest lines with ScrollToEnd. Its lines are 18 and 19 px, so a view of 110 px is no
    // multiple of them: scrolling to the top of a line near the end left the newest line cut at the bottom.
    Run(R"(
      local baseImport = import
      local function Text()
        local text = Control()
        function text:GetStringAdvance(piece) return 6 * string.len(piece) end
        return text
      end
      function import(path)
        if path == '/lua/maui/text.lua' then
          return { WrapText = function(text) return { text } end }
        end
        local module = baseImport(path)
        if path == '/scfa/modules/lua/ui/launcher/theme.lua' then
          module.Text = Text
          module.Cell = Text
          module.SetText = function() end
          module.SetColor = function() end
          module.HitArea = function() return Control() end
          module.Icon = function() return Control() end
          module.Tag = function() return Control() end
          module.Button = function() return Control() end
        end
        return module
      end
    )");
    const std::string path = std::string(SCFA_LAUNCHER_LUA_DIR) + "/widgets.lua";
    std::ifstream in(path, std::ios::binary);
    ASSERT_TRUE(in.good()) << path;
    Run(std::string{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()});
    Run(R"(
      parent = Control()
      document = TextView(parent)
      document:Place(0, 0, 300, 110)
      blocks = {}
      for i = 1, 10 do
        table.insert(blocks, { style = math.mod(i, 3) == 0 and 'chatEvent' or 'chat', text = 'line ' .. i })
      end
      emptyAtEnd = document:AtEnd()
      document:SetBlocks(blocks)
      atEndAfterFill = document:AtEnd()
      document:ScrollToEnd()
      last = document.lines[table.getn(document.lines)]
      lastBottom = last.y + last.height - document.scrollY
      atEndAfterScroll = document:AtEnd()
      -- A first line past the last one (a caller counting entries or old lines) scrolls to the end, not to the top.
      document:ResetScroll()
      document.top = 99
      document:Paint()
      pastEndScroll = document.scrollY
    )");
    EXPECT_EQ(Num("return pastEndScroll"), 77.0);
    EXPECT_TRUE(Bool("return emptyAtEnd"));
    EXPECT_FALSE(Bool("return atEndAfterFill"));
    EXPECT_EQ(Num("return document.totalHeight"), 187.0);
    EXPECT_EQ(Num("return document.scrollY"), 77.0);
    EXPECT_EQ(Num("return lastBottom"), 110.0);
    EXPECT_TRUE(Bool("return atEndAfterScroll"));
  }

  TEST_F(
    LuaLauncherWidgets,
    RowScrollerContentDestroyStopsAnimationAndWheelNotchesHandlesNegativeDelta
  )
  {
    auto readAndEscape = [](const std::string& fileName) {
      const std::string path = std::string(SCFA_LAUNCHER_LUA_DIR) + "/" + fileName;
      std::ifstream in(path, std::ios::binary);
      EXPECT_TRUE(in.good()) << path;
      const std::string src{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
      std::string out;
      out.reserve(src.size() + 64);
      for (char c : src) {
        if (c == '\\' || c == '"') {
          out.push_back('\\');
        } else if (c == '\n') {
          out += "\\n";
          continue;
        } else if (c == '\r') {
          continue;
        }
        out.push_back(c);
      }
      return out;
    };

    Run(R"(
      reduceMotion = false
      conCmds = {}
      function ConExecute(cmd) table.insert(conCmds, cmd) end
      function HasCommandLineArg() return false end
      local origImport = import
      function import(path)
        if path == '/lua/user/prefs.lua' then
          return { GetOption = function() return reduceMotion end }
        elseif path == '/lua/maui/group.lua' then
          return {
            Group = function(p, name)
              local g = origImport('/lua/maui/group.lua').Group(p, name)
              function g:SetNeedsFrameUpdate(need) self.needsFrame = need end
              return g
            end
          }
        elseif path == '/lua/maui/edit.lua' then
          return { Edit = Control }
        elseif path == '/scfa/modules/lua/ui/launcher/icons.lua' then
          return { Icons = {} }
        elseif path == '/scfa/modules/lua/ui/launcher/look.lua' and RealLook then
          return RealLook
        end
        return origImport(path)
      end
      function LoadModule(src)
        local env = setmetatable({}, { __index = _G })
        local fn, err = loadstring(src)
        assert(fn, err)
        setfenv(fn, env)
        fn()
        return env
      end
    )");

    Run("RealLook = LoadModule(\"" + readAndEscape("look.lua") + "\")");
    Run("RealTheme = LoadModule(\"" + readAndEscape("theme.lua") + "\")");
    Run("RealAnim = LoadModule(\"" + readAndEscape("anim.lua") + "\")");
    Run(R"(
      local baseImport = import
      function import(path)
        if path == '/scfa/modules/lua/ui/launcher/anim.lua' then
          return RealAnim
        elseif path == '/scfa/modules/lua/ui/launcher/theme.lua' then
          return RealTheme
        end
        return baseImport(path)
      end
    )");
    Run("RealWidgets = LoadModule(\"" + readAndEscape("widgets.lua") + "\")");

    Run(R"(
      RealAnim.Attach(screen)
      viewport = Control()
      viewport:Place(0, 0, 200, 100)
      content = RealWidgets.ScrollContent(viewport)
      owner = {}
      rowScroller = RealWidgets.RowScroller(owner, content, {
        exactShown = function() return 4 end,
        total = function() return 20 end,
        pitch = function() return 25 end,
        paint = function() end,
      })
      rowScroller:ScrollBy(3)
      runningBeforeDestroy = RealAnim.Running()
      cmdsDuringScroll = table.concat(conCmds, ',')
      content:OnDestroy()
      runningAfterDestroy = RealAnim.Running()
      cmdsAfterDestroy = table.concat(conCmds, ',')

      notchFrac = RealTheme.WheelNotches({ WheelRotation = 30, WheelDelta = 120 })
      notchNegDelta = RealTheme.WheelNotches({ WheelRotation = 120, WheelDelta = -120 })
      notchZero = RealTheme.WheelNotches({ WheelRotation = 0, WheelDelta = 120 })
    )");

    EXPECT_EQ(Num("return runningBeforeDestroy"), 1.0);
    EXPECT_EQ(Str("return cmdsDuringScroll"), "ren_BackdropMotion 1");
    EXPECT_EQ(Num("return runningAfterDestroy"), 0.0);
    EXPECT_EQ(Str("return cmdsAfterDestroy"), "ren_BackdropMotion 1,ren_BackdropMotion 0");
    EXPECT_DOUBLE_EQ(Num("return notchFrac"), -0.25);
    EXPECT_DOUBLE_EQ(Num("return notchNegDelta"), -1.0);
    EXPECT_DOUBLE_EQ(Num("return notchZero"), 0.0);
  }

  TEST_F(
    LuaLauncherWidgets,
    AnimAttachOldDriverDestroyDoesNotClearNewDriver
  )
  {
    auto readAndEscape = [](const std::string& fileName) {
      const std::string path = std::string(SCFA_LAUNCHER_LUA_DIR) + "/" + fileName;
      std::ifstream in(path, std::ios::binary);
      EXPECT_TRUE(in.good()) << path;
      const std::string src{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
      std::string out;
      out.reserve(src.size() + 64);
      for (char c : src) {
        if (c == '\\' || c == '"') {
          out.push_back('\\');
        } else if (c == '\n') {
          out += "\\n";
          continue;
        } else if (c == '\r') {
          continue;
        }
        out.push_back(c);
      }
      return out;
    };

    Run(R"(
      reduceMotion = false
      drivers = {}
      conCmds = {}
      function ConExecute(cmd) table.insert(conCmds, cmd) end
      function HasCommandLineArg() return false end
      local origImport = import
      function import(path)
        if path == '/lua/user/prefs.lua' then
          return { GetOption = function() return reduceMotion end }
        elseif path == '/lua/maui/group.lua' then
          return {
            Group = function(p, name)
              local g = origImport('/lua/maui/group.lua').Group(p, name)
              function g:SetNeedsFrameUpdate(need) self.needsFrame = need end
              function g:Destroy()
                self.destroyed = true
                if self.OnDestroy then self:OnDestroy() end
              end
              if name == 'launcher motion' then
                table.insert(drivers, g)
              end
              return g
            end
          }
        end
        return origImport(path)
      end
      function LoadModule(src)
        local env = setmetatable({}, { __index = _G })
        local fn, err = loadstring(src)
        assert(fn, err)
        setfenv(fn, env)
        fn()
        return env
      end
    )");

    Run("RealAnim = LoadModule(\"" + readAndEscape("anim.lua") + "\")");

    Run(R"(
      local root1 = Control()
      local root2 = Control()
      RealAnim.Attach(root1)
      local driver1 = drivers[1]
      RealAnim.Attach(root2)
      local driver2 = drivers[2]
      assert(driver1 ~= nil and driver2 ~= nil and driver1 ~= driver2)

      -- Re-firing the old driver's OnDestroy must not wipe out the newer active driver.
      driver1:Destroy()
      local key = {}
      local scroller = RealAnim.SmoothScroll(key, function() end)
      scroller:SetMax(10, true)
      scroller:ScrollTo(3)
      runningAfterOldDestroy = RealAnim.Running()
      cmdsDuringScroll = table.concat(conCmds, ',')

      driver2:Destroy()
      runningAfterNewDestroy = RealAnim.Running()
      cmdsAfterNewDestroy = table.concat(conCmds, ',')
    )");

    EXPECT_EQ(Num("return runningAfterOldDestroy"), 1.0);
    EXPECT_EQ(Str("return cmdsDuringScroll"), "ren_BackdropMotion 1");
    EXPECT_EQ(Num("return runningAfterNewDestroy"), 0.0);
    EXPECT_EQ(Str("return cmdsAfterNewDestroy"), "ren_BackdropMotion 1,ren_BackdropMotion 0");
  }
  TEST_F(
    LuaLauncherWidgets,
    PagesAreBuiltOncePerLauncherAndFailedPagesFallBack
  )
  {
    const std::string path = std::string(SCFA_LAUNCHER_LUA_DIR) + "/launcher.lua";
    std::ifstream in(path, std::ios::binary);
    ASSERT_TRUE(in.good()) << path;
    const std::string source{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    Run(source + R"(
      local built, failed, destroyed = 0, 0, 0
      local function NewMenu()
          local function Drop() destroyed = destroyed + 1 end
          return setmetatable({
              pages = { matchmaking = {}, mods = { Destroy = Drop } },
              pendingPages = { matchmaking = 'matchpage', mods = 'modspage' },
          }, Launcher)
      end
      function WARN() failed = failed + 1 end
      function import(path)
          if path == '/scfa/modules/lua/ui/launcher/matchpage.lua' then
              return { Build = function(menu, page)
                  assert(page.visible)
                  built = built + 1
                  menu.matchView = {}
              end }
          end
          return { Build = function(menu) menu.modsView = {} error('missing resource') end }
      end
      local menu, hosted = NewMenu(), NewMenu()
      assert(menu:PageView('unsupported') == nil and built == 0)
      local view = menu:PageView('matchmaking')
      assert(view and view == menu:PageView('matchmaking') and built == 1)
      assert(not menu.pages.matchmaking.visible and not hosted.matchView)
      assert(hosted:PageView('matchmaking') ~= view and built == 2)
      assert(not menu:PageView('mods') and not menu:PageView('mods'))
      assert(failed == 1 and destroyed == 1 and not menu.pages.mods and not menu.modsView)
    )");
  }

  TEST_F(
    LuaLauncherWidgets,
    PreloadingPrioritisesHoverAndSkipsPagesOpenedBetweenSteps
  )
  {
    const std::string path = std::string(SCFA_LAUNCHER_LUA_DIR) + "/launcher.lua";
    std::ifstream in(path, std::ios::binary);
    ASSERT_TRUE(in.good()) << path;
    const std::string source{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    Run(source + R"(
      local menu = setmetatable({
          page = 'online', pages = { online = { visible = true } }, pendingPages = {},
          preloadDelay = 0, preloadHint = 'mods',
      }, Launcher)
      for _, name in { 'chat', 'maps', 'mods' } do
          menu.pages[name] = { name = name }
          menu.pendingPages[name] = name .. 'page'
      end
      local built, refreshed = 0, 0
      function import(path)
          return { Build = function(launcher, page)
              built = built + 1
              launcher[page.name .. 'View'] = { Refresh = function() refreshed = refreshed + 1 end }
          end }
      end

      local connected = { signIn = 'signedin', lobby = 'signedin' }
      local received = false
      function FafOnline_GameListReady() return received end
      assert(not PendingGameList({signIn='signedout'}))
      assert(not PendingGameList({signIn='signedin', lobby='failed'}))
      assert(PendingGameList({signIn='working'}))
      assert(PendingGameList({signIn='signedin', lobby='connecting'}))
      menu.gameListPoll = PendingGameList(connected)
      assert(menu.gameListPoll and not menu.gameListPoll())
      menu:PreloadStep(1)
      assert(built == 0 and menu.preloadHint == 'mods')
      received = true
      assert(menu.gameListPoll())
      menu.gameListPoll = PendingGameList(connected)
      assert(not menu.gameListPoll)

      for _, key in { 'resume', 'hostDialog', 'screen' } do
          menu[key] = {}
          menu:PreloadStep(0.016)
          menu[key] = nil
      end
      assert(built == 0)
      menu:PreloadStep(0.016)
      local warm = menu.modsView
      assert(warm and built == 1 and not menu.pendingPages.mods and not menu.pages.mods.visible)
      menu:PreloadStep(0.016)
      assert(built == 1)

      local clicked = menu:PageView('maps')
      assert(clicked and built == 2)
      for i = 1, 100 do menu:PreloadStep(0.016) end
      assert(menu.chatView and not menu.pages.chat.visible)
      assert(menu:PageView('mods') == warm and menu:PageView('maps') == clicked)
      assert(menu.page == 'online' and menu.pages.online.visible and built == 3 and refreshed == 0)
    )");
  }

  TEST_F(
    LuaLauncherWidgets,
    OpenGamesReusesOnlyTheCurrentSnapshotAndAdvancesItsClock
  )
  {
    const std::string path = std::string(SCFA_LAUNCHER_LUA_DIR) + "/gamecards.lua";
    std::ifstream in(path, std::ios::binary);
    ASSERT_TRUE(in.good()) << path;
    Run(std::string{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()});
    Run(R"(
      local launcher, now, revision, copies = {}, 5, '1/0', 0
      function GetSystemTimeSeconds() return now end
      function FafOnline_Games(mode, known)
          assert(mode == 'open')
          if known == revision then return nil, revision end
          copies = copies + 1
          return {{uid = '1', openSeconds = 10}, {uid = '2'}}, revision
      end
      local games = OpenGames(launcher)
      now = 5.8
      assert(OpenGames(launcher) == games and games[1].openSeconds == 10)
      now = 7.3
      assert(OpenGames(launcher) == games and games[1].openSeconds == 12 and not games[2].openSeconds)
      now = 8.1
      assert(OpenGames(launcher)[1].openSeconds == 13 and copies == 1)
      revision = '1/1'
      assert(OpenGames(launcher) ~= games and copies == 2)
      revision = '2/1'
      assert(OpenGames(launcher)[1].openSeconds == 10 and copies == 3)
      function FafOnline_Games() return {} end
      assert(OpenGames(launcher) ~= OpenGames(launcher) and not launcher.openGames)
    )");
  }

  TEST_F(
    LuaLauncherWidgets,
    ChipsWrapAtTheirRightEdgeAndGrowUpFromTheirBottom
  )
  {
    // The room's spawn chips beside a large map picture, as on a tablet: four in a row passed the card's edge.
    Run(R"(
      local function Make(wrapRight)
          local chips = Chips(Control(), { { 'fixed', 'Fixed' }, { 'random', 'Random' },
              { 'balanced_flex', 'Balanced' }, { 'balanced', 'Optimal' } }, function() end, nil, wrapRight)
          for i, width in { 30, 44, 54, 46 } do
              chips.items[i].label.Width:Set(width) -- the chips are 50, 64, 74 and 66 wide
          end
          chips.Left:Set(100)
          return chips
      end
      local function Places(chips)
          local text = ''
          for _, chip in chips.items do
              text = text .. chip.Left() .. ',' .. chip.Top() .. ' '
          end
          return text .. chips.Width() .. 'x' .. chips.Height()
      end
      -- Without an edge, as the map list's filters: one row, whatever its width.
      local row = Make()
      row.Top:Set(50)
      assert(Places(row) == '100,50 156,50 226,50 306,50 272x24', Places(row))
      -- Hung from their bottom, as over Change map: room for all four.
      local edge = Var(1000)
      local spawn = Make(edge)
      spawn.Bottom:Set(200)
      spawn.Top:Set(function() return spawn.Bottom() - spawn.Height() end)
      assert(Places(spawn) == '100,176 156,176 226,176 306,176 272x24', Places(spawn))
      -- Balanced would pass the edge: it and Optimal go on a row below, and the rows grow up.
      edge:Set(290)
      assert(Places(spawn) == '100,146 156,146 100,176 180,176 146x54', Places(spawn))
      -- Room for one a row; the first stays on the first row however narrow.
      edge:Set(170)
      assert(Places(spawn) == '100,86 100,116 100,146 100,176 74x114', Places(spawn))
      -- What they need in one row, for a caller that places them by whether they fit: the same on any number of rows.
      assert(spawn:RowWidth() == 272 and row:RowWidth() == 272, spawn:RowWidth())
    )");
  }

  // `source` as a quoted Lua string.
  std::string QuotedLua(
    const std::string& source
  )
  {
    std::string out = "\"";
    for (const char c : source) {
      if (c == '\\' || c == '"') {
        out.push_back('\\');
      } else if (c == '\n') {
        out += "\\n";
        continue;
      } else if (c == '\r') {
        continue;
      }
      out.push_back(c);
    }
    return out + "\"";
  }

  // look.lua: Metal on a desktop, Modern on Android; the player's choice, then /launcherlook, decide over that.
  TEST_F(
    LuaLauncherWidgets,
    TheLauncherLookFollowsThePlatformThenThePlayersChoiceThenTheFlag
  )
  {
    const std::string path = std::string(SCFA_LAUNCHER_LUA_DIR) + "/look.lua";
    std::ifstream in(path, std::ios::binary);
    ASSERT_TRUE(in.good()) << path;
    const std::string source{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    Run("lookSource = " + QuotedLua(source));
    Run(R"(
      platform, chosenLook, args = 'windows', nil, {}
      function ScfaProfile_Platform() return platform end
      function GetCommandLineArg(name, count) return args[name] end
      function import(path)
        if path == '/lua/user/prefs.lua' then
          return { GetOption = function(key) return key == 'scfa_launcher_look' and chosenLook or nil end }
        end
        return {}
      end
      -- a module loaded afresh: it keeps the look it found first
      function Fresh()
        local env = setmetatable({}, { __index = _G })
        local fn = assert(loadstring(lookSource))
        setfenv(fn, env)
        fn()
        return env
      end
    )");
    EXPECT_EQ(Str("return Fresh().Name()"), "metal");
    EXPECT_EQ(Str("platform = 'android' return Fresh().Name()"), "modern");
    EXPECT_EQ(Str("chosenLook = 'auto' return Fresh().Name()"), "modern");
    // the Android app has the one look, whatever its profile (or one brought from a PC) holds
    EXPECT_EQ(Str("chosenLook = 'metal' return Fresh().Name()"), "modern");
    EXPECT_FALSE(Bool("local look = Fresh() return look.Choosable() or look.OnChosen('metal') or look.Metal()"));
    EXPECT_EQ(Str("platform, chosenLook = 'windows', 'modern' return Fresh().Name()"), "modern");
    EXPECT_TRUE(Bool("return Fresh().Choosable()"));
    EXPECT_EQ(Str("chosenLook = 'nonsense' return Fresh().Name()"), "metal");
    EXPECT_EQ(Str("args['/launcherlook'] = { 'MODERN' } return Fresh().Name()"), "modern");
    EXPECT_EQ(Str("args = { ['/lookplatform'] = { 'android' } } chosenLook = nil return Fresh().Name()"), "modern");
    // a choice made in the options: true when the look changes, the system's look for Auto
    EXPECT_TRUE(Bool("args = {} local look = Fresh() return look.Name() == 'metal' and look.OnChosen('modern')"));
    EXPECT_FALSE(Bool("local look = Fresh() return look.OnChosen('auto')"));
    // over a game Metal takes the interface skin's light, and nil gives the launcher's own back; Modern has one accent
    Run(R"(
      local palettes = { uef = { core = 'f2fdff', glow = '8ed3de', dim = '6a98a2' },
        seraphim = { core = 'fff8da', glow = 'eebf3a', dim = 'a88f4a' } }
      local plainImport = import
      function import(path)
        if path == '/scfa/modules/lua/ui/remaster/vector.lua' then
          return { Palette = function(skin) return palettes[skin] end }
        end
        return plainImport(path)
      end
      function Accents(platformName)
        platform, chosenLook, args = platformName, nil, {}
        local look = Fresh()
        local before = look.Colors().accent
        look.UseSkin('seraphim')
        local over, skin = look.Colors().accent, look.Skin()
        look.UseSkin(nil)
        return before .. ' ' .. over .. ' ' .. skin .. ' ' .. look.Colors().accent
      end
    )");
    EXPECT_EQ(Str("return Accents('windows')"), "ff8ed3de ffeebf3a seraphim ff8ed3de");
    EXPECT_EQ(Str("return Accents('android')"), "ff8ed3de ff8ed3de seraphim ff8ed3de");
    Run("platform, chosenLook, args = 'windows', nil, {}");
    // without a command line or the files (a host such as these tests), the system's look and Arial
    EXPECT_EQ(
      Str("GetCommandLineArg = nil local look = Fresh() return look.Name() .. ' ' .. look.BodyFont()"), "metal Arial"
    );
    // a switch to a profile that chose another look: the look follows and the menus are built again, once
    Run(R"(
      threads, applied, rebuilt = {}, 0, 0
      function ForkThread(fn) table.insert(threads, fn) end
      function WaitSeconds() end
      local baseImport = import
      function import(path)
        if path == '/scfa/modules/lua/ui/launcher/theme.lua' then
          return { ApplyLook = function() applied = applied + 1 end }
        end
        if path == '/scfa/modules/lua/ui/uiscale.lua' then
          return { CanRebuildMenus = function() return true end, RebuildMenus = function() rebuilt = rebuilt + 1 end }
        end
        return baseImport(path)
      end
    )");
    EXPECT_EQ(
      Str(
        "chosenLook = 'metal' local look = Fresh() look.Name() chosenLook = 'modern' look.FollowProfile() "
        "threads[1]() look.FollowProfile() threads[2]() return look.Name() .. ' ' .. applied .. ' ' .. rebuilt"
      ),
      "modern 1 1"
    );
  }

  // gamemenu.lua OwnOptions: ours with the remastered look on or off; the game's own Options and Key bindings only
  // where the game menu is the game's own too (Launcher-style menus) and with /fafmenu.
  TEST_F(
    LuaLauncherWidgets,
    GameOptionsAreOursUnlessTheMenusAreTheGamesOwn
  )
  {
    const std::string path = std::string(SCFA_LAUNCHER_LUA_DIR) + "/../game/gamemenu.lua";
    std::ifstream in(path, std::ios::binary);
    ASSERT_TRUE(in.good()) << path;
    const std::string source{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    Run("menuSource = " + QuotedLua(source));
    Run(R"(
      platform, remastered, fafmenu, ownMenus = 'windows', false, false, true
      function HasCommandLineArg(name) return name == '/fafmenu' and fafmenu end
      local baseImport = import
      function import(path)
        if path == '/scfa/modules/lua/ui/launcher/theme.lua' then
          local theme = baseImport(path)
          theme.Platform = function() return platform end
          return theme
        elseif path == '/scfa/modules/lua/ui/remaster/remaster.lua' then
          return { Enabled = function() return remastered end }
        elseif path == '/scfa/modules/lua/ui/fafstart.lua' then
          return { On = function(key) return key == 'scfa_launcher_menus' and ownMenus end }
        end
        return baseImport(path)
      end
      local env = setmetatable({}, { __index = _G })
      local fn = assert(loadstring(menuSource))
      setfenv(fn, env)
      fn()
      menu = env
    )");
    EXPECT_TRUE(Bool("return menu.OwnOptions()"));
    // a game FAF's client started, or Launcher-style menus off
    EXPECT_FALSE(Bool("ownMenus = false return menu.OwnOptions()"));
    EXPECT_TRUE(Bool("remastered = true return menu.OwnOptions()"));
    EXPECT_TRUE(Bool("platform, remastered = 'android', false return menu.OwnOptions()"));
    EXPECT_FALSE(Bool("fafmenu = true return menu.OwnOptions()"));
  }

  // The loader of FAF's player pictures, alone: every way a download can end.
  TEST_F(
    LuaLauncherWidgets,
    PlayerPicturesAreAskedForOnceRetriedAfterAFailureAndStopAskingWhenThereIsNone
  )
  {
    const std::string path = std::string(SCFA_LAUNCHER_LUA_DIR) + "/avatars.lua";
    std::ifstream in(path, std::ios::binary);
    ASSERT_TRUE(in.good()) << path;
    const std::string source{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    std::string escaped;
    for (const char c : source) {
      if (c == '\r') {
        continue;
      }
      if (c == '\n') {
        escaped += "\\n";
        continue;
      }
      if (c == '\\' || c == '"') {
        escaped.push_back('\\');
      }
      escaped.push_back(c);
    }
    Run(R"(
      now = 100
      function GetSystemTimeSeconds() return now end
      function WARN() end
      asked, mounts, mountWorks, nextId = {}, 0, true, 1
      onDisk, jobState, refused, notMounted = {}, {}, {}, {}
      function FafLibrary_Thumbnail(url)
        asked[url] = (asked[url] or 0) + 1
        if refused[url] then return nil end
        if onDisk[url] then return onDisk[url] end
        if notMounted[url] then return nil, 0 end
        local id = nextId
        nextId = nextId + 1
        jobState[id] = { state = 'working' }
        lastJob = id
        return nil, id
      end
      function FafLibrary_Job(id) return jobState[id] end
      function FafLibrary_MountThumbnails() mounts = mounts + 1 return mountWorks end
      local baseImport = import
      function import(path)
        if path == '/lua/maui/group.lua' then
          return { Group = function()
            local group = Control()
            function group:SetNeedsFrameUpdate(need) self.needsFrame = need end
            pictureDriver = group
            return group
          end }
        end
        return baseImport(path)
      end
      function LoadPictures(src)
        local env = setmetatable({}, { __index = _G })
        local fn, err = loadstring(src)
        assert(fn, err)
        setfenv(fn, env)
        fn()
        return env
      end
    )");
    Run("Pictures = LoadPictures(\"" + escaped + "\")");
    Run(R"(
      -- a tag as Widgets.PlayerTag: told, it asks again
      function Tag(url)
        local tag = { url = url, told = 0 }
        function tag:AvatarCame()
          self.told = self.told + 1
          self.path = Pictures.Get(self.url, self)
        end
        tag.path = Pictures.Get(url, tag)
        return tag
      end
      function Frame() if pictureDriver.needsFrame then pictureDriver:OnFrame(0.016) end end
    )");

    // A download that works: asked once however many tags want it, the folder mounted once, both tags told.
    Run("a = Tag('u/ok.png') b = Tag('u/ok.png') Frame()");
    EXPECT_TRUE(Bool("return not a.path and asked['u/ok.png'] == 1 and a.told == 0 and pictureDriver.needsFrame"));
    Run("jobState[lastJob].state = 'done' onDisk['u/ok.png'] = '/thumbnails/ok.png' Frame() Frame()");
    EXPECT_TRUE(Bool("return a.path == '/thumbnails/ok.png' and b.path == a.path and a.told == 1 and mounts == 1"));
    EXPECT_TRUE(Bool("return pictureDriver.needsFrame == false"));
    Run("c = Tag('u/ok.png')");
    EXPECT_TRUE(Bool("return c.path == '/thumbnails/ok.png' and asked['u/ok.png'] == 2 and c.told == 0"));

    // The network failed: not asked again for a minute, then asked again by the tag that still waits.
    Run("d = Tag('u/net.png') jobState[lastJob] = { state = 'failed', message = 'timed out' } Frame()");
    EXPECT_TRUE(Bool("return d.told == 1 and not d.path and asked['u/net.png'] == 1"));
    Run("for i = 1, 50 do now = now + 1 Frame() end");
    EXPECT_TRUE(Bool("return asked['u/net.png'] == 1 and pictureDriver.needsFrame"));
    Run("now = now + 11 Frame()");
    EXPECT_TRUE(Bool("return asked['u/net.png'] == 2 and d.told == 2"));
    Run("jobState[lastJob].state = 'done' onDisk['u/net.png'] = '/thumbnails/net.png' Frame() Frame()");
    EXPECT_TRUE(Bool("return d.path == '/thumbnails/net.png' and pictureDriver.needsFrame == false"));

    // No such picture on the server: remembered, never asked again, nothing left running.
    Run("e = Tag('u/gone.png') jobState[lastJob] = { state = 'failed', message = 'HTTP 404' } Frame() Frame()");
    Run("now = now + 500 f = Tag('u/gone.png') Frame()");
    EXPECT_TRUE(Bool("return asked['u/gone.png'] == 1 and not e.path and not f.path"));
    EXPECT_TRUE(Bool("return pictureDriver.needsFrame == false"));

    // An address the engine refuses is asked once.
    Run("refused['x/other.png'] = true g = Tag('x/other.png') h = Tag('x/other.png')");
    EXPECT_TRUE(Bool("return asked['x/other.png'] == 1 and not g.path and not h.path"));

    // On disk from an earlier run but not readable yet: the folder is mounted, then the picture shows.
    Run("mounts = 0 notMounted['u/old.png'] = true i = Tag('u/old.png')");
    Run("onDisk['u/old.png'] = '/thumbnails/old.png' Frame() Frame()");
    EXPECT_TRUE(Bool("return mounts == 1 and i.path == '/thumbnails/old.png' and pictureDriver.needsFrame == false"));

    // The folder can't be mounted: the picture is not asked for on every frame, and is tried again later.
    Run("mountWorks = false j = Tag('u/late.png') jobState[lastJob].state = 'done' Frame()");
    Run("before = asked['u/late.png'] for n = 1, 30 do now = now + 1 Frame() end");
    EXPECT_TRUE(Bool("return asked['u/late.png'] == before and not j.path and pictureDriver.needsFrame"));
    Run("mountWorks = true onDisk['u/late.png'] = '/thumbnails/late.png' now = now + 40 Frame() Frame()");
    EXPECT_TRUE(Bool("return j.path == '/thumbnails/late.png' and pictureDriver.needsFrame == false"));
  }
} // namespace
