// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
// Added in our engine implementation (issue #407): what the SDL3 window layer
// (src/platform/sdl/WindowSdl.cpp) needs on Windows. The engine's own Win32 calls (GetKeyState,
// GetWindowRect, ClipCursor, the clipboard) work on the SDL window's HWND as they did on wx's, so
// nothing is published here. The frame also hands the mouse wheel to the viewport under the
// cursor, so SDL never moves its mouse focus off the viewport and sets its arrow.

#include "platform/sdl/WindowSdlPlatform.h"

#include <string>

#include <SDL3/SDL.h>

#include <Windows.h>
#include <commctrl.h>

#include "platform/Window.h"

namespace
{
  constexpr UINT_PTR kSubclassId = 0x46414653u; // 'FAFS'
  constexpr wchar_t kChildWindowClass[] = L"ScfaChildWindow";

  [[nodiscard]] bool IsChildHwnd(
    HWND const hwnd
  )
  {
    return hwnd != nullptr && (::GetWindowLongPtrW(hwnd, GWL_STYLE) & WS_CHILD) != 0;
  }

  [[nodiscard]] HWND HwndOf(
    SDL_Window* const window
  )
  {
    if (window == nullptr) {
      return nullptr;
    }
    return static_cast<HWND>(
      SDL_GetPointerProperty(SDL_GetWindowProperties(window), SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr)
    );
  }

  [[nodiscard]] std::wstring Wide(
    const char* const utf8
  )
  {
    if (utf8 == nullptr || *utf8 == '\0') {
      return {};
    }
    const int length = ::MultiByteToWideChar(CP_UTF8, 0, utf8, -1, nullptr, 0);
    std::wstring wide(static_cast<std::size_t>(length > 0 ? length : 1), L'\0');
    (void)::MultiByteToWideChar(CP_UTF8, 0, utf8, -1, wide.data(), length);
    wide.resize(wide.size() - 1u);
    return wide;
  }

  LRESULT CALLBACK
  SubclassProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam, UINT_PTR subclassId, DWORD_PTR referenceData);

  // The SDL child window of ours (the viewport) at a screen point in `window`'s client area, or null. Only `window`'s
  // own children are looked at, so another program's window in front (an overlay) doesn't hide the viewport.
  [[nodiscard]] HWND OwnChildAt(
    HWND const window,
    const POINT screenPoint
  )
  {
    POINT clientPoint = screenPoint;
    if (::ScreenToClient(window, &clientPoint) == FALSE) {
      return nullptr;
    }
    HWND const child =
      ::ChildWindowFromPointEx(window, clientPoint, CWP_SKIPINVISIBLE | CWP_SKIPDISABLED | CWP_SKIPTRANSPARENT);
    if (child == nullptr || child == window || !IsChildHwnd(child)) {
      return nullptr;
    }
    DWORD_PTR reference = 0;
    return ::GetWindowSubclass(child, &SubclassProc, kSubclassId, &reference) != FALSE ? child : nullptr;
  }

  // The child windows' class procedure. SDL reports a child's wheel itself and then calls this; DefWindowProc passed
  // the wheel on to the frame, which SDL reported again for the frame.
  LRESULT CALLBACK ChildWindowProc(
    HWND const window,
    UINT const message,
    WPARAM const wParam,
    LPARAM const lParam
  )
  {
    if (message == WM_MOUSEWHEEL || message == WM_MOUSEHWHEEL) {
      return 0;
    }
    return ::DefWindowProcW(window, message, wParam, lParam);
  }

  // Full screen at a size of its own (platform::window::SetPicture): what the picture's window leaves free of `window`
  // is black. False where `window` has no such window in it.
  bool PaintBars(
    HWND const window,
    HDC const dc
  )
  {
    HWND const picture = HwndOf(platform::window::sdl::PictureWindow());
    if (picture == nullptr || picture == window || ::GetParent(picture) != window) {
      return false;
    }
    RECT client{};
    RECT shown{};
    (void)::GetClientRect(window, &client);
    (void)::GetWindowRect(picture, &shown);
    (void)::MapWindowPoints(nullptr, window, reinterpret_cast<POINT*>(&shown), 2);
    (void)::ExcludeClipRect(dc, shown.left, shown.top, shown.right, shown.bottom);
    (void)::FillRect(dc, &client, static_cast<HBRUSH>(::GetStockObject(BLACK_BRUSH)));
    return true;
  }

  LRESULT CALLBACK SubclassProc(
    HWND const window,
    UINT const message,
    WPARAM const wParam,
    LPARAM const lParam,
    UINT_PTR const subclassId,
    DWORD_PTR const referenceData
  )
  {
    // every message that reaches one of the game's windows, also inside the system's own loops (a window being
    // dragged or resized), which take messages without SDL's poll
    platform::window::NoteEventsTaken();
    (void)subclassId;
    auto* const sdlWindow = reinterpret_cast<SDL_Window*>(referenceData);
    switch (message) {
    case WM_MOUSEWHEEL:
    case WM_MOUSEHWHEEL:
      // A wheel sent to the frame (Windows' focus window at the time) goes to the viewport under
      // the cursor. SDL would report it for the frame and move its mouse focus there, and a
      // mouse-focus change makes SDL set its own cursor (the arrow) over the game's; the frame's
      // wheel never reached the map either. With the viewport taking it, SDL's mouse focus stays
      // where the cursor is.
      if (!IsChildHwnd(window)) {
        const POINT screenPoint{static_cast<short>(LOWORD(lParam)), static_cast<short>(HIWORD(lParam))};
        if (HWND const child = OwnChildAt(window, screenPoint); child != nullptr) {
          return ::SendMessageW(child, message, wParam, lParam);
        }
      }
      break;
    case WM_SETCURSOR:
      // SDL would put its own cursor back; the engine's cursor code sets the game's here, as the
      // viewport's window procedure did.
      if (LOWORD(lParam) == HTCLIENT && platform::window::sdl::CallCursorRequestHandler(sdlWindow)) {
        return TRUE;
      }
      break;
    case WM_SYSCOMMAND:
      // Items the engine added to the caption menu have ids below the system's (0xF000 and up).
      if (wParam != 0u && wParam < 0xF000u) {
        platform::window::Event event{};
        event.type = platform::window::EventType::SystemCommand;
        event.window = sdlWindow;
        event.command = static_cast<int>(wParam);
        platform::window::sdl::QueueEvent(event);
        return 0;
      }
      break;
    case WM_ERASEBKGND:
      // SDL paints a window's background only until something was drawn.
      if (PaintBars(window, reinterpret_cast<HDC>(wParam))) {
        return 1;
      }
      break;
    case WM_PAINT:
      // SDL validates the window without having it erased, so a bar uncovered since (a frame that grew or came back
      // from the task bar) would keep what was there.
      if (HDC const dc = ::GetDC(window); dc != nullptr) {
        (void)PaintBars(window, dc);
        (void)::ReleaseDC(window, dc);
      }
      break;
    case WM_NCDESTROY:
      (void)::RemoveWindowSubclass(window, &SubclassProc, kSubclassId);
      break;
    default:
      break;
    }
    return ::DefSubclassProc(window, message, wParam, lParam);
  }
} // namespace

namespace platform::window::sdl
{
  void OnInit()
  {
    // The window library's full-screen frame stayed up when another program took the keyboard, and so does the
    // borderless frame: SDL minimises only a window in a display mode of its own (full screen below the display's
    // resolution, platform::window::SetFullscreenMode), which gives the desktop its mode back on Alt+Tab and takes
    // the game's again on restore. "0" kept such a window up with the display still in the game's mode, the
    // desktop's windows partly off screen.
    (void)SDL_SetHint(SDL_HINT_VIDEO_MINIMIZE_ON_FOCUS_LOSS, "auto");
    // A borderless window is a plain popup (WS_POPUP), as the window library made the full-screen
    // frame (style 0x200800), not SDL's popup with caption bits that it hides itself (#418).
    (void)SDL_SetHint("SDL_BORDERLESS_WINDOWED_STYLE", "0");
    // Issue #478: a second press counts as a double click only inside Windows' double-click box
    // (SM_CXDOUBLECLK x SM_CYDOUBLECLK around the first press, 4 x 4 by default), as the window
    // library had it from Windows. SDL's own radius is 32, so two quick clicks on neighbouring
    // list rows made a double click.
    const int width = ::GetSystemMetrics(SM_CXDOUBLECLK);
    const int height = ::GetSystemMetrics(SM_CYDOUBLECLK);
    const int radius = (width > height ? width : height) / 2;
    if (radius > 0) {
      (void)SDL_SetHint(SDL_HINT_MOUSE_DOUBLE_CLICK_RADIUS, std::to_string(radius).c_str());
    }
  }

  void OnShutdown() {}

  void OnCreateProperties(
    const unsigned int properties
  )
  {
    // Direct3D takes the HWND; Vulkan makes a Win32 surface from it (VulkanSurface.cpp), so SDL
    // needn't load the Vulkan loader for the window.
    (void)properties;
  }

  void OnWindowCreated(
    SDL_Window* const window
  )
  {
    HWND const hwnd = HwndOf(window);
    if (hwnd == nullptr) {
      return;
    }
    (void)::SetWindowSubclass(hwnd, &SubclassProc, kSubclassId, reinterpret_cast<DWORD_PTR>(window));
    if (IsChildHwnd(hwnd)) {
      return;
    }
    // The game's icon, the named resource IDI_WIN_FAICON (MohoResources.rc), as WSupComFrame's
    // constructor put it on the main frame.
    HINSTANCE const instance = ::GetModuleHandleW(nullptr);
    if (
      auto* const big = static_cast<HICON>(::LoadImageW(
        instance, L"IDI_WIN_FAICON", IMAGE_ICON, ::GetSystemMetrics(SM_CXICON), ::GetSystemMetrics(SM_CYICON), 0
      ));
      big != nullptr
    ) {
      (void)::SendMessageW(hwnd, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(big));
    }
    if (
      auto* const small = static_cast<HICON>(::LoadImageW(
        instance, L"IDI_WIN_FAICON", IMAGE_ICON, ::GetSystemMetrics(SM_CXSMICON), ::GetSystemMetrics(SM_CYSMICON), 0
      ));
      small != nullptr
    ) {
      (void)::SendMessageW(hwnd, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(small));
    }
  }

  void OnWindowDestroyed(
    SDL_Window* const window
  )
  {
    if (HWND const hwnd = HwndOf(window); hwnd != nullptr) {
      (void)::RemoveWindowSubclass(hwnd, &SubclassProc, kSubclassId);
    }
  }

  void OnWindowRectChanged(
    SDL_Window* const window
  )
  {
    (void)window;
  }

  void OnWindowMinimized(
    SDL_Window* const window,
    const bool minimized
  )
  {
    (void)window;
    (void)minimized;
  }

  void OnFocusChanged(
    SDL_Window* const window
  )
  {
    (void)window;
  }

  void OnDisplaysChanged() {}

  void OnKey(
    const int virtualKey,
    const bool down
  )
  {
    // GetKeyState reads Windows' own keyboard state.
    (void)virtualKey;
    (void)down;
  }

  void NameNextSave(
    const char* const utf8Name
  )
  {
    (void)utf8Name; // SDL gives the dialog its name (PickFile)
  }

  void Buzz() {}

  float ScreenMillimetres()
  {
    return 0.0f; // the touch host runs where the system half takes SDL's mouse from the fingers, not on Windows
  }

  bool IsSystemShortcut(
    const int virtualKey,
    const unsigned int sdlModifiers
  )
  {
    // Windows keeps its Windows-key combinations from the game itself (and WinApp's keyboard hook
    // the Windows key alone).
    (void)virtualKey;
    (void)sdlModifiers;
    return false;
  }

  void OnCursorMoved(
    const int screenX,
    const int screenY
  )
  {
    (void)screenX;
    (void)screenY;
  }

  void* NativeHandleOf(
    SDL_Window* const window
  )
  {
    return HwndOf(window);
  }

  void CoverDisplay(
    SDL_Window* const window
  )
  {
    HWND const hwnd = HwndOf(window);
    MONITORINFO monitor{};
    monitor.cbSize = sizeof(monitor);
    RECT frame{};
    if (
      hwnd == nullptr || ::GetMonitorInfoW(::MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &monitor) == FALSE ||
      ::GetWindowRect(hwnd, &frame) == FALSE || ::EqualRect(&frame, &monitor.rcMonitor) != FALSE
    ) {
      return;
    }
    const RECT& display = monitor.rcMonitor;
    (void)::SetWindowPos(
      hwnd,
      nullptr,
      display.left,
      display.top,
      display.right - display.left,
      display.bottom - display.top,
      SWP_NOZORDER | SWP_NOACTIVATE
    );
  }

  bool GetSettingsSize(
    const std::uint32_t display,
    int& width,
    int& height
  )
  {
    auto* const handle = static_cast<HMONITOR>(
      SDL_GetPointerProperty(SDL_GetDisplayProperties(display), SDL_PROP_DISPLAY_WINDOWS_HMONITOR_POINTER, nullptr)
    );
    MONITORINFOEXW monitor{};
    monitor.cbSize = sizeof(monitor);
    DEVMODEW mode{};
    mode.dmSize = sizeof(mode);
    if (
      handle == nullptr || ::GetMonitorInfoW(handle, &monitor) == FALSE ||
      ::EnumDisplaySettingsW(monitor.szDevice, ENUM_REGISTRY_SETTINGS, &mode) == FALSE || mode.dmPelsWidth == 0 ||
      mode.dmPelsHeight == 0
    ) {
      return false;
    }
    width = static_cast<int>(mode.dmPelsWidth);
    height = static_cast<int>(mode.dmPelsHeight);
    return true;
  }

  // A Win32 child window, as the 2.4.2 window library made the engine's child windows (the viewport), handed to SDL to
  // report its input (SDL_PROP_WINDOW_CREATE_WIN32_HWND_POINTER).
  SDL_Window* CreateChild(
    SDL_Window* const parent,
    const int x,
    const int y,
    const int width,
    const int height
  )
  {
    HWND const parentHwnd = HwndOf(parent);
    if (parentHwnd == nullptr) {
      return nullptr;
    }
    HINSTANCE const instance = ::GetModuleHandleW(nullptr);
    static const bool registered = [instance]() {
      WNDCLASSEXW windowClass{};
      windowClass.cbSize = sizeof(windowClass);
      windowClass.style = CS_DBLCLKS;
      windowClass.lpfnWndProc = &ChildWindowProc;
      windowClass.hInstance = instance;
      windowClass.lpszClassName = kChildWindowClass;
      return ::RegisterClassExW(&windowClass) != 0;
    }();
    if (!registered) {
      return nullptr;
    }
    HWND const hwnd = ::CreateWindowExW(
      0,
      kChildWindowClass,
      L"",
      WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_CLIPCHILDREN,
      x,
      y,
      width > 0 ? width : 1,
      height > 0 ? height : 1,
      parentHwnd,
      nullptr,
      instance,
      nullptr
    );
    if (hwnd == nullptr) {
      return nullptr;
    }
    SDL_PropertiesID const properties = SDL_CreateProperties();
    (void)SDL_SetPointerProperty(properties, SDL_PROP_WINDOW_CREATE_WIN32_HWND_POINTER, hwnd);
    SDL_Window* const window = SDL_CreateWindowWithProperties(properties);
    SDL_DestroyProperties(properties);
    if (window == nullptr) {
      (void)::DestroyWindow(hwnd);
    }
    return window;
  }

  bool IsChild(
    SDL_Window* const window
  )
  {
    return IsChildHwnd(HwndOf(window));
  }

  SDL_Window* ParentOf(
    SDL_Window* const child
  )
  {
    HWND const hwnd = HwndOf(child);
    DWORD_PTR parent = 0; // SubclassProc's: the window's SDL_Window
    return IsChildHwnd(hwnd) && ::GetWindowSubclass(::GetParent(hwnd), &SubclassProc, kSubclassId, &parent) != FALSE
      ? reinterpret_cast<SDL_Window*>(parent)
      : nullptr;
  }

  void SetClipChildren(
    SDL_Window* const window,
    const bool clip
  )
  {
    HWND const hwnd = HwndOf(window);
    if (hwnd == nullptr || IsChildHwnd(hwnd)) {
      return;
    }
    const LONG_PTR style = ::GetWindowLongPtrW(hwnd, GWL_STYLE);
    const LONG_PTR wanted = clip ? (style | WS_CLIPCHILDREN) : (style & ~static_cast<LONG_PTR>(WS_CLIPCHILDREN));
    if (wanted != style) {
      (void)::SetWindowLongPtrW(hwnd, GWL_STYLE, wanted);
    }
  }

  void SetDialogFrame(
    SDL_Window* const window
  )
  {
    HWND const hwnd = HwndOf(window);
    if (hwnd == nullptr || IsChildHwnd(hwnd)) {
      return;
    }
    const LONG_PTR style = ::GetWindowLongPtrW(hwnd, GWL_STYLE);
    const LONG_PTR wanted = style & ~static_cast<LONG_PTR>(WS_MINIMIZEBOX | WS_MAXIMIZEBOX);
    if (wanted != style) {
      (void)::SetWindowLongPtrW(hwnd, GWL_STYLE, wanted);
      (void)::SetWindowPos(
        hwnd, nullptr, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE
      );
    }
  }

  bool SetChildBounds(
    SDL_Window* const window,
    const int x,
    const int y,
    const int width,
    const int height
  )
  {
    HWND const hwnd = HwndOf(window);
    if (!IsChildHwnd(hwnd)) {
      return false;
    }
    RECT current{};
    (void)::GetWindowRect(hwnd, &current);
    (void)::MapWindowPoints(nullptr, ::GetParent(hwnd), reinterpret_cast<POINT*>(&current), 2);
    const int newX = x != -1 ? x : current.left;
    const int newY = y != -1 ? y : current.top;
    const int newWidth = width != -1 ? width : current.right - current.left;
    const int newHeight = height != -1 ? height : current.bottom - current.top;
    const RECT wanted{newX, newY, newX + newWidth, newY + newHeight};
    if (::EqualRect(&wanted, &current) != FALSE) {
      return true;
    }
    (void)::SetWindowPos(hwnd, nullptr, newX, newY, newWidth, newHeight, SWP_NOZORDER | SWP_NOACTIVATE);
    if (window == PictureWindow()) {
      // The bars, black (WM_ERASEBKGND above), now and not with the next WM_PAINT.
      (void)::RedrawWindow(
        ::GetParent(hwnd), nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ERASENOW | RDW_NOCHILDREN
      );
    }
    return true;
  }

  bool GetChildBounds(
    SDL_Window* const window,
    int* const x,
    int* const y,
    int* const width,
    int* const height
  )
  {
    HWND const hwnd = HwndOf(window);
    if (!IsChildHwnd(hwnd)) {
      return false;
    }
    RECT client{};
    (void)::GetClientRect(hwnd, &client);
    POINT origin{0, 0};
    (void)::ClientToScreen(hwnd, &origin);
    if (x != nullptr) {
      *x = origin.x;
    }
    if (y != nullptr) {
      *y = origin.y;
    }
    if (width != nullptr) {
      *width = client.right - client.left;
    }
    if (height != nullptr) {
      *height = client.bottom - client.top;
    }
    return true;
  }

  void DestroyChildNative(
    void* const native
  )
  {
    if (native != nullptr && ::IsWindow(static_cast<HWND>(native)) != FALSE) {
      (void)::DestroyWindow(static_cast<HWND>(native));
    }
  }

  void SetKeyboardFocus(
    SDL_Window* const window
  )
  {
    // Window::SetFocus (the 2.4.2 window library src/msw/window.cpp) is ::SetFocus on the window's HWND.
    if (HWND const hwnd = HwndOf(window); hwnd != nullptr) {
      (void)::SetFocus(hwnd);
    }
  }

  void AddSystemMenuItem(
    SDL_Window* const window,
    const int command,
    const char* const utf8Label
  )
  {
    HMENU const menu = ::GetSystemMenu(HwndOf(window), FALSE);
    if (menu == nullptr) {
      return;
    }
    const std::wstring label = Wide(utf8Label);
    (void)::AppendMenuW(menu, MF_STRING, static_cast<UINT_PTR>(command), label.c_str());
  }
} // namespace platform::window::sdl
