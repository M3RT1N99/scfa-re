// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
// Full screen below the display's resolution on Windows, with the game's real windows (src/platform/sdl/WindowSdl.cpp,
// src/platform/shell/Shell.cpp) and SDL's real code: with a picture scaled to the display (issue #879), and with a mode
// of the display's own (dependencies/patches/sdl3_3_4_18_scfa_leave_own_mode.patch).
//
// Nothing here reaches the player's screen. The windows are on a desktop of the test's own, which is never shown, and
// the program's imports of the calls that read and change the display's mode are replaced by a display that is only a
// size. The tests don't start when one of them could not be replaced.

#include <gtest/gtest.h>

#include <Windows.h>

#include <SDL3/SDL.h>

#include <cstdint>
#include <cstring>
#include <cwchar>
#include <iterator>
#include <memory>

#include "moho/app/CScApp.h"
#include "moho/ui/UiDisplayScale.h"
#include "platform/Window.h"
#include "platform/sdl/ToolWindow.h"
#include "platform/shell/Shell.h"
#include "platform/shell/app.h"
#include "platform/shell/toplevel.h"
#include "scfa/gal/DeviceContext.hpp"
#include "scfa/gal/Head.hpp"

namespace
{
  constexpr int kDesktopWidth = 3840;
  constexpr int kDesktopHeight = 2160;

  struct StandInDisplay
  {
    int width = kDesktopWidth;
    int height = kDesktopHeight;
    int switches = 0;
    HWND foreground = nullptr;
    bool second = false; // another one, 1920x1080, right of it
  } gDisplay;

  HMONITOR const kSecondDisplay = reinterpret_cast<HMONITOR>(static_cast<std::uintptr_t>(0x7E570002));
  constexpr const wchar_t* kSecondName = L"\\\\.\\SECOND";
  constexpr int kSecondWidth = 1920;
  constexpr int kSecondHeight = 1080;

  decltype(&::EnumDisplaySettingsW) gRealEnumDisplaySettings = nullptr;
  decltype(&::GetMonitorInfoW) gRealGetMonitorInfo = nullptr;

  BOOL CALLBACK TellDisplayChange(
    HWND const window,
    LPARAM
  )
  {
    (void)::SendMessageW(window, WM_DISPLAYCHANGE, 32, MAKELPARAM(gDisplay.width, gDisplay.height));
    return TRUE;
  }

  void ReportDisplayChange()
  {
    (void)::EnumThreadWindows(::GetCurrentThreadId(), &TellDisplayChange, 0);
  }

  LONG WINAPI ChangeDisplay(
    LPCWSTR,
    DEVMODEW* const mode,
    HWND,
    DWORD,
    LPVOID
  )
  {
    gDisplay.width = mode != nullptr ? static_cast<int>(mode->dmPelsWidth) : kDesktopWidth;
    gDisplay.height = mode != nullptr ? static_cast<int>(mode->dmPelsHeight) : kDesktopHeight;
    ++gDisplay.switches;
    ReportDisplayChange();
    return DISP_CHANGE_SUCCESSFUL;
  }

  // Three modes, whatever the monitor of the PC the test runs on has.
  BOOL WINAPI EnumDisplaySettings(
    LPCWSTR const device,
    const DWORD index,
    DEVMODEW* const mode
  )
  {
    if (device != nullptr && std::wcscmp(device, kSecondName) == 0) {
      if (index != 0 && index != ENUM_CURRENT_SETTINGS && index != ENUM_REGISTRY_SETTINGS) {
        return FALSE;
      }
      *mode = DEVMODEW{};
      mode->dmSize = sizeof(*mode);
      mode->dmFields = DM_BITSPERPEL | DM_PELSWIDTH | DM_PELSHEIGHT | DM_DISPLAYFREQUENCY | DM_DISPLAYFLAGS;
      mode->dmBitsPerPel = 32;
      mode->dmPelsWidth = kSecondWidth;
      mode->dmPelsHeight = kSecondHeight;
      mode->dmDisplayFrequency = 60;
      return TRUE;
    }
    constexpr int kModes[][2] = {{kDesktopWidth, kDesktopHeight}, {2560, 1440}, {1024, 768}};
    if (index != ENUM_CURRENT_SETTINGS && index != ENUM_REGISTRY_SETTINGS && index >= std::size(kModes)) {
      return FALSE;
    }
    if (gRealEnumDisplaySettings(device, ENUM_CURRENT_SETTINGS, mode) == FALSE) {
      return FALSE;
    }
    const bool listed = index < std::size(kModes);
    const bool current = index == ENUM_CURRENT_SETTINGS;
    mode->dmPelsWidth = static_cast<DWORD>(listed ? kModes[index][0] : (current ? gDisplay.width : kDesktopWidth));
    mode->dmPelsHeight = static_cast<DWORD>(listed ? kModes[index][1] : (current ? gDisplay.height : kDesktopHeight));
    mode->dmDisplayFrequency = 120;
    return TRUE;
  }

  BOOL WINAPI GetMonitorInfo(
    HMONITOR const monitor,
    LPMONITORINFO const info
  )
  {
    if (monitor == kSecondDisplay) {
      info->rcMonitor = RECT{kDesktopWidth, 0, kDesktopWidth + kSecondWidth, kSecondHeight};
      info->rcWork = info->rcMonitor;
      info->dwFlags = 0;
      if (info->cbSize == sizeof(MONITORINFOEXW)) {
        (void)::wcscpy_s(reinterpret_cast<MONITORINFOEXW*>(info)->szDevice, kSecondName);
      }
      return gDisplay.second ? TRUE : FALSE;
    }
    const BOOL known = gRealGetMonitorInfo(monitor, info);
    info->rcMonitor = RECT{0, 0, gDisplay.width, gDisplay.height};
    info->rcWork = info->rcMonitor;
    return known;
  }

  [[nodiscard]] HMONITOR FirstDisplay()
  {
    return ::MonitorFromPoint(POINT{}, MONITOR_DEFAULTTOPRIMARY);
  }

  BOOL WINAPI EnumMonitors(
    HDC,
    LPCRECT,
    MONITORENUMPROC const tell,
    const LPARAM data
  )
  {
    RECT area{0, 0, gDisplay.width, gDisplay.height};
    if (tell(FirstDisplay(), nullptr, &area, data) == FALSE) {
      return FALSE;
    }
    area = RECT{kDesktopWidth, 0, kDesktopWidth + kSecondWidth, kSecondHeight};
    return gDisplay.second ? tell(kSecondDisplay, nullptr, &area, data) : TRUE;
  }

  HMONITOR WINAPI MonitorOfWindow(
    HWND const window,
    DWORD
  )
  {
    RECT area{};
    (void)::GetWindowRect(window, &area);
    return gDisplay.second && area.left >= kDesktopWidth ? kSecondDisplay : FirstDisplay();
  }

  HWND WINAPI GetForeground()
  {
    return gDisplay.foreground;
  }

  // Replaces the program's import of `name`; false when it has none.
  bool ReplaceImport(
    const char* const name,
    void* const replacement,
    void** const original
  )
  {
    auto* const base = reinterpret_cast<std::uint8_t*>(::GetModuleHandleW(nullptr));
    const auto* const headers =
      reinterpret_cast<IMAGE_NT_HEADERS*>(base + reinterpret_cast<IMAGE_DOS_HEADER*>(base)->e_lfanew);
    const auto* library = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(
      base + headers->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress
    );
    bool replaced = false;
    for (; library->Name != 0; ++library) {
      const auto* entry = reinterpret_cast<IMAGE_THUNK_DATA*>(base + library->OriginalFirstThunk);
      auto* slot = reinterpret_cast<IMAGE_THUNK_DATA*>(base + library->FirstThunk);
      for (; entry->u1.AddressOfData != 0; ++entry, ++slot) {
        if (
          IMAGE_SNAP_BY_ORDINAL(entry->u1.Ordinal) ||
          std::strcmp(reinterpret_cast<IMAGE_IMPORT_BY_NAME*>(base + entry->u1.AddressOfData)->Name, name) != 0
        ) {
          continue;
        }
        DWORD access = 0;
        if (::VirtualProtect(&slot->u1.Function, sizeof(void*), PAGE_READWRITE, &access) == FALSE) {
          return false;
        }
        if (original != nullptr && *original == nullptr) {
          *original = reinterpret_cast<void*>(slot->u1.Function);
        }
        slot->u1.Function = reinterpret_cast<ULONG_PTR>(replacement);
        (void)::VirtualProtect(&slot->u1.Function, sizeof(void*), access, &access);
        replaced = true;
      }
    }
    return replaced;
  }

  // False for a service or a program started over SSH: its windows are kept, but none counts as visible.
  [[nodiscard]] bool SessionHasScreen()
  {
    USEROBJECTFLAGS flags{};
    const BOOL known =
      ::GetUserObjectInformationW(::GetProcessWindowStation(), UOI_FLAGS, &flags, sizeof(flags), nullptr);
    return known != FALSE && (flags.dwFlags & WSF_VISIBLE) != 0U;
  }

  // Once for the program: the windows go on a desktop nobody sees. False where the system gives none.
  [[nodiscard]] bool TakeUnseenDesktop()
  {
    HDESK const desktop = ::CreateDesktopW(L"scfa_fullscreen_tests", nullptr, nullptr, 0, GENERIC_ALL, nullptr);
    return desktop != nullptr && ::SetThreadDesktop(desktop) != FALSE;
  }

  // Once for the program: the display is only a size. What went wrong, or null.
  [[nodiscard]] const char* TakeStandInDisplay()
  {
    const auto replaceTo = [](const char* const name, auto* const replacement, void** const original = nullptr) {
      return ReplaceImport(name, reinterpret_cast<void*>(replacement), original);
    };
    if (
      !replaceTo("ChangeDisplaySettingsExW", &ChangeDisplay) ||
      !replaceTo("EnumDisplaySettingsW", &EnumDisplaySettings, reinterpret_cast<void**>(&gRealEnumDisplaySettings)) ||
      !replaceTo("GetMonitorInfoW", &GetMonitorInfo, reinterpret_cast<void**>(&gRealGetMonitorInfo)) ||
      !replaceTo("EnumDisplayMonitors", &EnumMonitors) || !replaceTo("MonitorFromWindow", &MonitorOfWindow) ||
      !replaceTo("GetForegroundWindow", &GetForeground)
    ) {
      return "a call that reads or changes the display could not be replaced";
    }
    // SDL changes the mode through ChangeDisplaySettingsExW alone; another way in the program would not be watched.
    for (const char* const other : {"ChangeDisplaySettingsW", "ChangeDisplaySettingsA", "ChangeDisplaySettingsExA"}) {
      if (replaceTo(other, &ChangeDisplay)) {
        return "the program has another way to change the display";
      }
    }
    return nullptr;
  }

  // The log window's kind, without its content.
  class EmptyToolWindow final : public platform::tools::ToolWindow
  {
  public:
    EmptyToolWindow()
      : ToolWindow("Full screen test log", 200, 100)
    {}

    [[nodiscard]] HWND Handle() const
    {
      return static_cast<HWND>(platform::window::NativeHandle(SdlWindow()));
    }

  private:
    void Draw() override {}
  };

  class FullscreenWindow : public ::testing::Test
  {
  protected:
    static void SetUpTestSuite()
    {
      sUnseen = TakeUnseenDesktop();
      sRefusal = TakeStandInDisplay();
    }

    void SetUp() override
    {
      ASSERT_EQ(sRefusal, nullptr) << sRefusal;
      if (!sUnseen) {
        GTEST_SKIP() << "no desktop of its own for the windows";
      }
      gDisplay = StandInDisplay{};
      ASSERT_TRUE(platform::window::Init());
      mApp = std::make_unique<ShellApp>();
      mFrame = std::make_unique<ShellTopLevelWindow>(
        nullptr, -1, L"Full screen test", ShellPoint(0, 0), ShellSize(1600, 900), SHELL_NO_BORDER
      );
      mViewport = std::make_unique<ShellWindow>(mFrame.get(), -1, kShellDefaultPosition, ShellSize(1600, 900));
      ASSERT_TRUE(mViewport->IsNativeChild());
      (void)mFrame->Show(true);
      Activate(Handle(*mFrame));
    }

    void TearDown() override
    {
      mViewport.reset();
      mFrame.reset();
      mApp.reset();
      if (platform::window::IsInitialized()) {
        platform::window::Shutdown();
      }
    }

    [[nodiscard]] static HWND Handle(
      const ShellWindow& window
    )
    {
      return reinterpret_cast<HWND>(static_cast<std::uintptr_t>(window.GetHandle()));
    }

    void Dispatch() const
    {
      for (int pass = 0; pass < 10; ++pass) {
        while (mApp->Pending()) {
          mApp->Dispatch();
        }
      }
    }

    // What Windows tells a window as the player goes to it, or from it to another program.
    void Activate(
      HWND const window
    ) const
    {
      gDisplay.foreground = window;
      (void)::SendMessageW(window, WM_NCACTIVATE, TRUE, 0);
      (void)::SendMessageW(window, WM_ACTIVATE, WA_ACTIVE, 0);
      Dispatch();
    }

    void LeaveTo(
      HWND const other
    ) const
    {
      gDisplay.foreground = other;
      (void)::SendMessageW(Handle(*mFrame), WM_NCACTIVATE, FALSE, 0);
      (void)::SendMessageW(Handle(*mFrame), WM_ACTIVATE, WA_INACTIVE, 0);
      Dispatch();
    }

    void ComeBack() const
    {
      if (::IsIconic(Handle(*mFrame)) != FALSE) {
        (void)::ShowWindow(Handle(*mFrame), SW_RESTORE);
      }
      Activate(Handle(*mFrame));
    }

    void ShowPicture(
      const int width,
      const int height
    ) const
    {
      ASSERT_TRUE(platform::window::SetDesktopFullscreen(mFrame->GetPlatformWindow()));
      mViewport->SetPicture(width, height);
      Dispatch();
    }

    // Another program, or the player, gives the display another size, and the game hears of it.
    void SwitchDisplay(
      const int width,
      const int height
    ) const
    {
      gDisplay.width = width;
      gDisplay.height = height;
      ReportDisplayChange();
      Dispatch();
    }

    // What the engine does then (WSupComFrame::FollowDisplay), without a device.
    void Follow() const
    {
      EXPECT_TRUE(platform::window::TakeScreenChange());
      platform::window::CoverDisplay(mFrame->GetPlatformWindow());
      Dispatch();
      (void)platform::window::TakeScreenChange();
    }

    [[nodiscard]] bool Scales(
      const std::uint32_t width,
      const std::uint32_t height,
      const scfa::gal::DeviceApi api = scfa::gal::DeviceApi::Direct3D12
    ) const
    {
      scfa::gal::DeviceContext context(api);
      context.AddHead(scfa::gal::Head(nullptr, nullptr, true, width, height, 120));
      return moho::APP_ScalesFullscreen(context, mFrame->GetPlatformWindow());
    }

    // Where the frame is in full screen without a mode of its own; empty in any other state.
    [[nodiscard]] RECT CoveredArea() const
    {
      int x = 0;
      int y = 0;
      int width = 0;
      int height = 0;
      if (!platform::window::GetFullscreenArea(mFrame->GetPlatformWindow(), x, y, width, height)) {
        return RECT{};
      }
      return RECT{x, y, x + width, y + height};
    }

    [[nodiscard]] bool CoversDisplay() const
    {
      const RECT area = CoveredArea();
      return ::IsRectEmpty(&area) == FALSE;
    }

    // The viewport's place in the frame.
    [[nodiscard]] RECT ViewportArea() const
    {
      RECT area{};
      (void)::GetWindowRect(Handle(*mViewport), &area);
      (void)::MapWindowPoints(nullptr, Handle(*mFrame), reinterpret_cast<POINT*>(&area), 2);
      return area;
    }

    static void ExpectArea(
      const RECT& area,
      const int left,
      const int top,
      const int right,
      const int bottom
    )
    {
      EXPECT_EQ(area.left, left);
      EXPECT_EQ(area.top, top);
      EXPECT_EQ(area.right, right);
      EXPECT_EQ(area.bottom, bottom);
    }

    static bool sUnseen;
    static const char* sRefusal;
    std::unique_ptr<ShellApp> mApp;
    std::unique_ptr<ShellTopLevelWindow> mFrame;
    std::unique_ptr<ShellWindow> mViewport;
  };
  bool FullscreenWindow::sUnseen = false;
  const char* FullscreenWindow::sRefusal = nullptr;
} // namespace

TEST_F(
  FullscreenWindow,
  AScaledPictureLeavesTheDisplayInItsMode
)
{
  ShowPicture(2560, 1440);
  ExpectArea(ViewportArea(), 0, 0, 3840, 2160);
  EXPECT_EQ(mViewport->GetClientSize().x, 2560);
  EXPECT_EQ(mViewport->GetClientSize().y, 1440);
  EXPECT_FLOAT_EQ(platform::window::PictureScale(), 1.5f);
  // An interface that follows the display's scale (150 % on many) is not enlarged once more.
  EXPECT_FLOAT_EQ(moho::UI_GetDisplayScale(), 1.0f);

  for (int turn = 0; turn < 3; ++turn) {
    LeaveTo(::GetDesktopWindow());
    EXPECT_EQ(::IsIconic(Handle(*mFrame)), FALSE) << "the game stays where it is, behind the other program";
    ComeBack();
  }
  EXPECT_EQ(gDisplay.switches, 0);
  ExpectArea(ViewportArea(), 0, 0, 3840, 2160);
  EXPECT_EQ(mViewport->GetClientSize().x, 2560);
}

TEST_F(
  FullscreenWindow,
  AScaledPictureComesBackFromTheTaskBarAsItWas
)
{
  ShowPicture(2560, 1440);
  (void)::ShowWindow(Handle(*mFrame), SW_MINIMIZE);
  Dispatch();
  (void)::ShowWindow(Handle(*mFrame), SW_RESTORE);
  Dispatch();
  EXPECT_EQ(gDisplay.switches, 0);
  ExpectArea(ViewportArea(), 0, 0, 3840, 2160);
  EXPECT_EQ(mViewport->GetClientSize().x, 2560);
  EXPECT_EQ(mViewport->GetClientSize().y, 1440);
}

TEST_F(
  FullscreenWindow,
  AnotherShapeStandsBetweenBarsAndTheMouseFitsIt
)
{
  ShowPicture(1024, 768);
  ExpectArea(ViewportArea(), 480, 0, 3360, 2160);
  EXPECT_EQ(mViewport->GetClientSize().x, 1024);

  const ShellPoint middle = mViewport->ScreenToClient(ShellPoint(1920, 1080));
  EXPECT_EQ(middle.x, 512);
  EXPECT_EQ(middle.y, 384);
  int x = 1023;
  int y = 767;
  mViewport->ClientToScreen(&x, &y);
  EXPECT_GE(x, 3357);
  EXPECT_LT(x, 3360);
  mViewport->ScreenToClient(&x, &y);
  EXPECT_EQ(x, 1023);
  EXPECT_EQ(y, 767);

  // The edge scroll: a bar belongs to the picture's edge, another display's cursor to none.
  void* const window = mViewport->GetPlatformWindow();
  x = 3;
  y = 1080;
  EXPECT_TRUE(platform::window::ScreenToNearestPicturePixel(window, x, y));
  EXPECT_EQ(x, 0);
  EXPECT_EQ(y, 384);
  x = 3839;
  y = 0;
  EXPECT_TRUE(platform::window::ScreenToNearestPicturePixel(window, x, y));
  EXPECT_EQ(x, 1023);
  EXPECT_EQ(y, 0);
  x = 3840;
  y = 0;
  EXPECT_FALSE(platform::window::ScreenToNearestPicturePixel(window, x, y));
}

TEST_F(
  FullscreenWindow,
  MouseEventsCountThePicturesPixels
)
{
  ShowPicture(2560, 1440);
  const auto press = [](const ShellWindow& window, const float x, const float y) {
    SDL_Event event{};
    event.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
    event.button.windowID = SDL_GetWindowID(static_cast<SDL_Window*>(window.GetPlatformWindow()));
    event.button.button = SDL_BUTTON_LEFT;
    event.button.down = true;
    event.button.clicks = 1;
    event.button.x = x;
    event.button.y = y;
    (void)SDL_PushEvent(&event);
  };
  const auto nextPress = [](platform::window::Event& event) {
    while (platform::window::HasEvents()) { // PollEvent alone stops at what was queued since SDL's last look
      if (platform::window::PollEvent(event) && event.type == platform::window::EventType::MouseDown) {
        return true;
      }
    }
    return false;
  };
  platform::window::Event event;
  press(*mViewport, 3839.0f, 2159.0f);
  ASSERT_TRUE(nextPress(event));
  EXPECT_EQ(event.x, 2559);
  EXPECT_EQ(event.y, 1439);

  // A click on a bar is no click on the picture.
  mViewport->SetPicture(1024, 768);
  press(*mFrame, 100.0f, 100.0f);
  EXPECT_FALSE(nextPress(event));

  // Without a picture the window's own pixels count again, over all of the frame.
  mViewport->SetPicture(0, 0);
  ExpectArea(ViewportArea(), 0, 0, 3840, 2160);
  EXPECT_EQ(mViewport->GetClientSize().x, 3840);
  press(*mViewport, 3839.0f, 2159.0f);
  ASSERT_TRUE(nextPress(event));
  EXPECT_EQ(event.x, 3839);
}

TEST_F(
  FullscreenWindow,
  TheGameTakesItsPlaceAgainWhenTheDisplayChanges
)
{
  // Another game holds the display in a small mode as this one starts, with that very resolution chosen, and ends.
  SwitchDisplay(2560, 1440);
  ASSERT_TRUE(platform::window::SetDesktopFullscreen(mFrame->GetPlatformWindow()));
  Dispatch();
  (void)platform::window::TakeScreenChange();
  ExpectArea(CoveredArea(), 0, 0, 2560, 1440);
  EXPECT_FALSE(Scales(2560, 1440)) << "the display as it is";
  EXPECT_TRUE(Scales(3840, 2160)) << "the desktop's own resolution, which comes back by itself";
  EXPECT_FALSE(platform::window::TakeScreenChange()) << "nothing changed";

  SwitchDisplay(3840, 2160);
  Follow();
  ExpectArea(CoveredArea(), 0, 0, 3840, 2160);
  EXPECT_TRUE(Scales(2560, 1440));
  EXPECT_FALSE(Scales(3840, 2160));

  // And with a picture, which keeps its size and finds its place in each mode.
  ShowPicture(2560, 1440);
  SwitchDisplay(1920, 1200);
  Follow();
  ExpectArea(ViewportArea(), 0, 60, 1920, 1140);
  EXPECT_EQ(mViewport->GetClientSize().x, 2560);
  EXPECT_EQ(mViewport->GetClientSize().y, 1440);
  SwitchDisplay(3840, 2160);
  Follow();
  ExpectArea(ViewportArea(), 0, 0, 3840, 2160);
  EXPECT_EQ(mViewport->GetClientSize().x, 2560);
  EXPECT_EQ(gDisplay.switches, 0) << "the game changed no mode";
}

TEST_F(
  FullscreenWindow,
  TheGameGoesToTheDisplayThatIsLeft
)
{
  gDisplay.second = true;
  ReportDisplayChange();
  Dispatch();
  platform::window::MoveToDisplay(mFrame->GetPlatformWindow(), 2);
  Dispatch();
  ShowPicture(1280, 720);
  ExpectArea(CoveredArea(), 3840, 0, 5760, 1080);
  ExpectArea(ViewportArea(), 0, 0, 1920, 1080);
  (void)platform::window::TakeScreenChange();

  gDisplay.second = false;
  ReportDisplayChange();
  Dispatch();
  Follow();
  ExpectArea(CoveredArea(), 0, 0, 3840, 2160);
  ExpectArea(ViewportArea(), 0, 0, 3840, 2160);
  EXPECT_EQ(mViewport->GetClientSize().x, 1280);
}

TEST_F(
  FullscreenWindow,
  AFrameWithAnotherPlaceStaysWhereItIsWhenTheDisplayChanges
)
{
  void* const window = mFrame->GetPlatformWindow();
  const auto frameArea = [this] {
    RECT area{};
    (void)::GetWindowRect(Handle(*mFrame), &area);
    return area;
  };
  const RECT windowed = frameArea();
  platform::window::CoverDisplay(window);
  Dispatch();
  const RECT after = frameArea();
  EXPECT_NE(::EqualRect(&after, &windowed), FALSE) << "a window";
  EXPECT_FALSE(CoversDisplay());

  // The old way: the change of the display's mode is the game's own, and starts nothing.
  ASSERT_TRUE(platform::window::SetFullscreenMode(window, 2560, 1440, 120));
  Dispatch();
  const int switches = gDisplay.switches;
  EXPECT_TRUE(platform::window::TakeScreenChange());
  platform::window::CoverDisplay(window);
  Dispatch();
  EXPECT_EQ(gDisplay.switches, switches);
  EXPECT_EQ(gDisplay.width, 2560);
  EXPECT_FALSE(CoversDisplay());

  // In the task bar it waits, and is told of its return.
  ASSERT_TRUE(platform::window::SetDesktopFullscreen(window));
  Dispatch();
  (void)::ShowWindow(Handle(*mFrame), SW_MINIMIZE);
  Dispatch();
  (void)platform::window::TakeScreenChange();
  EXPECT_FALSE(CoversDisplay());
  platform::window::CoverDisplay(window);
  EXPECT_NE(::IsIconic(Handle(*mFrame)), FALSE);
  (void)::ShowWindow(Handle(*mFrame), SW_RESTORE);
  Dispatch();
  Follow();
  ExpectArea(CoveredArea(), 0, 0, 3840, 2160);
}

TEST_F(
  FullscreenWindow,
  ThePictureNeedsNoSizeEventToStandRight
)
{
  static int sMoves = 0;
  sMoves = 0;
  platform::window::SetPictureMovedHandler([] {
    ++sMoves;
  });
  const auto sizeFrame = [this](const int height) {
    (void)::SetWindowPos(Handle(*mFrame), nullptr, 0, 0, 3840, height, SWP_NOZORDER | SWP_NOACTIVATE);
  };
  const auto expectPictureArea = [](const int left, const int top, const int right, const int bottom) {
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;
    EXPECT_TRUE(platform::window::GetPictureArea(x, y, width, height));
    ExpectArea(RECT{x, y, x + width, y + height}, left, top, right, bottom);
  };
  ShowPicture(2560, 1440);
  EXPECT_EQ(sMoves, 1);

  // For a moment the frame has the size of the desktop beside the task bar. It stands right as soon as Windows'
  // messages are read, whenever the game comes to SDL's events.
  sizeFrame(2100);
  (void)platform::window::HasEvents();
  ExpectArea(ViewportArea(), 53, 0, 3786, 2100);
  expectPictureArea(53, 0, 3786, 2100);
  EXPECT_EQ(sMoves, 2);
  Dispatch();

  // The full size again, and nobody tells the game.
  SDL_SetEventEnabled(SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED, false);
  sizeFrame(2160);
  Dispatch();
  SDL_SetEventEnabled(SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED, true);
  ExpectArea(ViewportArea(), 0, 0, 3840, 2160);
  expectPictureArea(0, 0, 3840, 2160);
  EXPECT_EQ(sMoves, 3);

  // The picture's window itself, moved by somebody else.
  (void)::SetWindowPos(Handle(*mViewport), nullptr, 53, 0, 3733, 2100, SWP_NOZORDER | SWP_NOACTIVATE);
  Dispatch();
  ExpectArea(ViewportArea(), 0, 0, 3840, 2160);
  EXPECT_EQ(sMoves, 3) << "its area is where it was";
  platform::window::SetPictureMovedHandler(nullptr);
}

TEST_F(
  FullscreenWindow,
  TheBarsAreBlack
)
{
  ShowPicture(1024, 768);
  const HWND frame = Handle(*mFrame);
  HDC const dc = ::GetDC(frame);
  ASSERT_NE(dc, nullptr);
  const RECT bar{0, 0, 480, 2160};
  (void)::FillRect(dc, &bar, static_cast<HBRUSH>(::GetStockObject(WHITE_BRUSH)));
  if (::GetPixel(dc, 100, 100) != RGB(255, 255, 255)) {
    (void)::ReleaseDC(frame, dc);
    GTEST_SKIP() << "the desktop keeps no pixels of its windows";
  }
  // As for a frame that comes back from the task bar.
  (void)::InvalidateRect(frame, nullptr, FALSE);
  Dispatch();
  EXPECT_EQ(::GetPixel(dc, 100, 100), RGB(0, 0, 0));
  EXPECT_EQ(::GetPixel(dc, 479, 2159), RGB(0, 0, 0));
  (void)::ReleaseDC(frame, dc);
}

TEST_F(
  FullscreenWindow,
  OnlyAResolutionBelowTheDisplaysIsScaledAndOnlyWhereTheRendererCan
)
{
  using scfa::gal::DeviceApi;
  EXPECT_TRUE(Scales(2560, 1440, DeviceApi::Direct3D11));
  EXPECT_TRUE(Scales(2560, 1440, DeviceApi::Direct3D12));
  EXPECT_TRUE(Scales(2560, 1440, DeviceApi::Vulkan));
  EXPECT_FALSE(Scales(2560, 1440, DeviceApi::Direct3D9)) << "it takes the display for itself";
  EXPECT_FALSE(Scales(2560, 1440, DeviceApi::Direct3D10));
  EXPECT_FALSE(Scales(3840, 2160)) << "the display's own";
  EXPECT_FALSE(Scales(4096, 2160)) << "only a mode of the display's shows it";

  scfa::gal::DeviceContext window(DeviceApi::Direct3D12);
  window.AddHead(scfa::gal::Head(nullptr, nullptr, false, 1600, 900, 0));
  EXPECT_FALSE(moho::APP_ScalesFullscreen(window, mFrame->GetPlatformWindow())) << "not full screen";
  scfa::gal::DeviceContext two(DeviceApi::Direct3D12);
  two.AddHead(scfa::gal::Head(nullptr, nullptr, true, 2560, 1440, 120));
  two.AddHead(scfa::gal::Head(nullptr, nullptr, true, 2560, 1440, 120));
  EXPECT_FALSE(moho::APP_ScalesFullscreen(two, mFrame->GetPlatformWindow())) << "two heads keep their frames";
}

TEST_F(
  FullscreenWindow,
  TheDesktopIsAsLargeAsItsDisplays
)
{
  int width = 0;
  int height = 0;
  ASSERT_TRUE(platform::window::GetDesktopSize(&width, &height));
  EXPECT_EQ(width, kDesktopWidth);
  EXPECT_EQ(height, kDesktopHeight);

  int windowWidth = 4000;
  int windowHeight = 5000;
  moho::APP_CheckProfileWindowSize(&windowWidth, &windowHeight);
  EXPECT_EQ(windowWidth, 1600);
  EXPECT_EQ(windowHeight, 900);
  windowWidth = 1280;
  windowHeight = 1024;
  moho::APP_CheckProfileWindowSize(&windowWidth, &windowHeight);
  EXPECT_EQ(windowWidth, 1280);
  EXPECT_EQ(windowHeight, 1024);
}

TEST_F(
  FullscreenWindow,
  TheLogWindowStaysWhenTheGameIsMinimizedForIt
)
{
  if (!SessionHasScreen()) {
    GTEST_SKIP() << "a session without a screen shows no window";
  }

  EmptyToolWindow log;
  ASSERT_TRUE(log.IsValid());
  log.SetOwner(mFrame->GetPlatformWindow());
  ASSERT_TRUE(platform::window::SetFullscreenMode(mFrame->GetPlatformWindow(), 2560, 1440, 120));
  Dispatch();

  log.Show(true);
  LeaveTo(log.Handle());
  EXPECT_NE(::IsIconic(Handle(*mFrame)), FALSE);
  EXPECT_NE(::IsWindowVisible(log.Handle()), FALSE) << "the log window went with the game";
  EXPECT_EQ(gDisplay.width, kDesktopWidth);

  // In a frame that stays up the log window stands above the game again.
  ComeBack();
  ASSERT_TRUE(platform::window::SetDesktopFullscreen(mFrame->GetPlatformWindow()));
  platform::tools::RenderAll();
  EXPECT_EQ(::GetWindow(log.Handle(), GW_OWNER), Handle(*mFrame));
}

TEST_F(
  FullscreenWindow,
  AModeOfItsOwnIsLeftEachTimeThePlayerLeaves
)
{
  // The old way (wnd_ScaledFullscreen 0, Direct3D 9): the display switches to the game's resolution.
  ASSERT_TRUE(platform::window::SetFullscreenMode(mFrame->GetPlatformWindow(), 2560, 1440, 120));
  Dispatch();
  EXPECT_EQ(gDisplay.width, 2560);
  // The game makes its log window right after it went full screen, and SDL looks at the displays as it makes it.
  SDL_Window* const log = SDL_CreateWindow("Log", 400, 300, SDL_WINDOW_HIDDEN);
  ASSERT_NE(log, nullptr);

  for (int turn = 0; turn < 2; ++turn) {
    LeaveTo(::GetDesktopWindow());
    EXPECT_EQ(gDisplay.width, kDesktopWidth) << "time " << turn + 1 << ": the desktop has the game's resolution";
    ComeBack();
    EXPECT_EQ(gDisplay.width, 2560) << "time " << turn + 1;
  }
  // Windows reports a display change more than once when a screen takes its time with a new mode.
  ReportDisplayChange();
  LeaveTo(::GetDesktopWindow());
  EXPECT_EQ(gDisplay.width, kDesktopWidth);
  SDL_DestroyWindow(log);
}
