// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
// Added in our engine implementation (issues #256, #407): platform::window (src/platform/Window.h)
// on SDL3, for every platform. Windows are SDL windows; their events become platform::window
// events. What one system alone needs is behind platform/sdl/WindowSdlPlatform.h.

#include "platform/Window.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <SDL3/SDL.h>

#include <Windows.h>

#include "scfa/core/utils/Logging.h"
#include "platform/PictureFit.h"
#include "platform/sdl/MouseButtonState.h"
#include "platform/sdl/TestInput.h"
#include "platform/sdl/TouchSdl.h"
#include "platform/sdl/WindowSdlPlatform.h"

namespace
{
  bool gInitialized = false;
  // The windows made here, the first being the main one.
  std::vector<SDL_Window*> gWindows;
  // Events PollEvent returns before SDL's: typed text, one character each, and what the system
  // file queued (WindowSdlPlatform.h).
  std::deque<platform::window::Event> gQueued;
  platform::window::EventFilter gEventFilter = nullptr;
  platform::window::sdl::ToolEventHook gToolEventHook = nullptr;
  // Added in our engine implementation: platform::window::EventsTakenCount.
  std::atomic<std::uint64_t> gEventsTaken{0U};
  platform::window::CursorRequestHandler gCursorRequestHandler = nullptr;

  struct RelativeMouse
  {
    SDL_Window* window = nullptr;
    float anchorX = 0.0f;
    float anchorY = 0.0f;
    float deltaX = 0.0f;
    float deltaY = 0.0f;
    bool finger = false; // a finger's motion (the touch host), with SDL's own mode off: no mouse to hold
  } gRelativeMouse;

  [[nodiscard]] SDL_Window* AsWindow(
    void* const handle
  )
  {
    return static_cast<SDL_Window*>(handle);
  }

  // Where the player types on a keyboard on the screen (a phone's), starting text input shows it:
  // there typed text waits for an edit box (SetTyping). Elsewhere every window takes it from the start.
  [[nodiscard]] bool TypesOnScreenKeyboard()
  {
    return SDL_HasScreenKeyboardSupport();
  }

  // --- Keys: SDL's key codes (the layout's) to Windows virtual-key codes ----------------------

  [[nodiscard]] int VirtualKeyOf(
    const SDL_Keycode key
  )
  {
    if (key >= SDLK_A && key <= SDLK_Z) {
      return 'A' + static_cast<int>(key - SDLK_A);
    }
    if (key >= SDLK_0 && key <= SDLK_9) {
      return '0' + static_cast<int>(key - SDLK_0);
    }
    if (key >= SDLK_F1 && key <= SDLK_F12) {
      return VK_F1 + static_cast<int>(key - SDLK_F1);
    }
    if (key >= SDLK_F13 && key <= SDLK_F24) {
      return VK_F13 + static_cast<int>(key - SDLK_F13);
    }
    switch (key) {
    case SDLK_BACKSPACE:
      return VK_BACK;
    case SDLK_TAB:
      return VK_TAB;
    case SDLK_CLEAR:
      return VK_CLEAR;
    case SDLK_RETURN:
      return VK_RETURN;
    case SDLK_PAUSE:
      return VK_PAUSE;
    case SDLK_CAPSLOCK:
      return VK_CAPITAL;
    case SDLK_ESCAPE:
      return VK_ESCAPE;
    case SDLK_SPACE:
      return VK_SPACE;
    case SDLK_PAGEUP:
      return VK_PRIOR;
    case SDLK_PAGEDOWN:
      return VK_NEXT;
    case SDLK_END:
      return VK_END;
    case SDLK_HOME:
      return VK_HOME;
    case SDLK_LEFT:
      return VK_LEFT;
    case SDLK_UP:
      return VK_UP;
    case SDLK_RIGHT:
      return VK_RIGHT;
    case SDLK_DOWN:
      return VK_DOWN;
    case SDLK_SELECT:
      return VK_SELECT;
    case SDLK_EXECUTE:
      return VK_EXECUTE;
    case SDLK_PRINTSCREEN:
      return VK_SNAPSHOT;
    case SDLK_INSERT:
      return VK_INSERT;
    case SDLK_DELETE:
      return VK_DELETE;
    case SDLK_HELP:
      return VK_HELP;
    case SDLK_LGUI:
      return VK_LWIN;
    case SDLK_RGUI:
      return VK_RWIN;
    case SDLK_APPLICATION:
      return VK_APPS;
    case SDLK_KP_0:
      return VK_NUMPAD0;
    case SDLK_KP_1:
      return VK_NUMPAD1;
    case SDLK_KP_2:
      return VK_NUMPAD2;
    case SDLK_KP_3:
      return VK_NUMPAD3;
    case SDLK_KP_4:
      return VK_NUMPAD4;
    case SDLK_KP_5:
      return VK_NUMPAD5;
    case SDLK_KP_6:
      return VK_NUMPAD6;
    case SDLK_KP_7:
      return VK_NUMPAD7;
    case SDLK_KP_8:
      return VK_NUMPAD8;
    case SDLK_KP_9:
      return VK_NUMPAD9;
    case SDLK_KP_MULTIPLY:
      return VK_MULTIPLY;
    case SDLK_KP_PLUS:
      return VK_ADD;
    case SDLK_KP_MINUS:
      return VK_SUBTRACT;
    case SDLK_KP_PERIOD:
      return VK_DECIMAL;
    case SDLK_KP_DIVIDE:
      return VK_DIVIDE;
    case SDLK_KP_ENTER:
      return VK_RETURN;
    case SDLK_NUMLOCKCLEAR:
      return VK_NUMLOCK;
    case SDLK_SCROLLLOCK:
      return VK_SCROLL;
    case SDLK_LSHIFT:
    case SDLK_RSHIFT:
      return VK_SHIFT;
    case SDLK_LCTRL:
    case SDLK_RCTRL:
      return VK_CONTROL;
    case SDLK_LALT:
    case SDLK_RALT:
      return VK_MENU;
    case SDLK_SEMICOLON:
      return VK_OEM_1;
    case SDLK_EQUALS:
    case SDLK_PLUS:
      return VK_OEM_PLUS;
    case SDLK_COMMA:
      return VK_OEM_COMMA;
    case SDLK_MINUS:
      return VK_OEM_MINUS;
    case SDLK_PERIOD:
      return VK_OEM_PERIOD;
    case SDLK_SLASH:
      return VK_OEM_2;
    case SDLK_GRAVE:
      return VK_OEM_3;
    case SDLK_LEFTBRACKET:
      return VK_OEM_4;
    case SDLK_BACKSLASH:
      return VK_OEM_5;
    case SDLK_RIGHTBRACKET:
      return VK_OEM_6;
    case SDLK_APOSTROPHE:
      return VK_OEM_7;
    default:
      return 0;
    }
  }

  // The left/right virtual key GetKeyState also answers for a modifier (Windows keeps both).
  [[nodiscard]] int SidedVirtualKeyOf(
    const SDL_Keycode key
  )
  {
    switch (key) {
    case SDLK_LSHIFT:
      return VK_LSHIFT;
    case SDLK_RSHIFT:
      return VK_RSHIFT;
    case SDLK_LCTRL:
      return VK_LCONTROL;
    case SDLK_RCTRL:
      return VK_RCONTROL;
    case SDLK_LALT:
      return VK_LMENU;
    case SDLK_RALT:
      return VK_RMENU;
    default:
      return 0;
    }
  }

  [[nodiscard]] std::uint32_t ModifiersOf(
    const SDL_Keymod mod
  )
  {
    std::uint32_t modifiers = 0;
    if ((mod & SDL_KMOD_SHIFT) != 0) {
      modifiers |= platform::window::kModifierShift;
    }
    if ((mod & SDL_KMOD_CTRL) != 0) {
      modifiers |= platform::window::kModifierControl;
    }
    if ((mod & SDL_KMOD_ALT) != 0) {
      modifiers |= platform::window::kModifierAlt;
    }
    if ((mod & SDL_KMOD_GUI) != 0) {
      modifiers |= platform::window::kModifierMeta;
    }
    return modifiers;
  }

  [[nodiscard]] std::uint32_t ButtonsDownOf(
    const SDL_MouseButtonFlags flags
  )
  {
    std::uint32_t buttons = 0;
    if ((flags & SDL_BUTTON_LMASK) != 0) {
      buttons |= platform::window::kLeftDown;
    }
    if ((flags & SDL_BUTTON_MMASK) != 0) {
      buttons |= platform::window::kMiddleDown;
    }
    if ((flags & SDL_BUTTON_RMASK) != 0) {
      buttons |= platform::window::kRightDown;
    }
    return buttons;
  }

  [[nodiscard]] float DensityOf(
    SDL_Window* const window
  )
  {
    const float density = window != nullptr ? SDL_GetWindowPixelDensity(window) : 1.0f;
    return density > 0.0f ? density : 1.0f;
  }

  // Added in our engine implementation (issue #879): the window that shows a picture (SetPicture) and the picture's
  // size; the area the picture was last seen on (KeepPictureInPlace), in a top-level window of that size.
  struct ShownPicture
  {
    SDL_Window* window = nullptr;
    int width = 0;
    int height = 0;
    platform::window::PictureFit area{};
    int windowWidth = 0;
    int windowHeight = 0;
  } gPicture;
  platform::window::PictureMovedHandler gPictureMovedHandler = nullptr;

  // Where the window shows its picture, in its own pixels; no value for a window without one.
  [[nodiscard]] std::optional<platform::window::PictureFit> PictureOf(
    SDL_Window* const window
  )
  {
    if (window == nullptr || window != gPicture.window) {
      return std::nullopt;
    }
    int width = 0;
    int height = 0;
    platform::window::sdl::OwnBounds(window, nullptr, nullptr, &width, &height);
    if (width <= 0 || height <= 0) {
      return std::nullopt;
    }
    return platform::window::FitPicture(width, height, gPicture.width, gPicture.height);
  }

  // The top-level window the picture is seen in: the window that shows it, or the one its child window is in.
  [[nodiscard]] SDL_Window* PictureTopLevel()
  {
    return platform::window::sdl::IsChild(gPicture.window) ? platform::window::sdl::ParentOf(gPicture.window)
                                                           : gPicture.window;
  }

  // The picture seen in a top-level window, in that window's own pixels.
  [[nodiscard]] std::optional<platform::window::PictureFit> PictureIn(
    SDL_Window* const topLevel
  )
  {
    if (gPicture.window == nullptr || topLevel == nullptr || topLevel != PictureTopLevel()) {
      return std::nullopt;
    }
    std::optional<platform::window::PictureFit> fit = PictureOf(gPicture.window);
    if (fit && topLevel != gPicture.window) {
      int x = 0;
      int y = 0;
      int left = 0;
      int top = 0;
      platform::window::sdl::OwnBounds(gPicture.window, &x, &y, nullptr, nullptr);
      platform::window::sdl::OwnBounds(topLevel, &left, &top, nullptr, nullptr);
      fit->x += x - left;
      fit->y += y - top;
    }
    return fit;
  }

  // The picture on the area its top-level window has for it now, and a child window that shows it on that area. Asked
  // of the window system after every look at its messages, not on a size event: one that comes late, or not at all,
  // would leave the picture on the area of an earlier size. Costs a few calls where nothing changed.
  void KeepPictureInPlace()
  {
    if (gPicture.window == nullptr) {
      return;
    }
    int width = 0;
    int height = 0;
    platform::window::sdl::OwnBounds(PictureTopLevel(), nullptr, nullptr, &width, &height);
    if (width <= 0 || height <= 0) {
      return;
    }
    const platform::window::PictureFit area =
      platform::window::FitPicture(width, height, gPicture.width, gPicture.height);
    (void)platform::window::sdl::SetChildBounds(gPicture.window, area.x, area.y, area.width, area.height);
    if (area == gPicture.area && width == gPicture.windowWidth && height == gPicture.windowHeight) {
      return;
    }
    gPicture.area = area;
    gPicture.windowWidth = width;
    gPicture.windowHeight = height;
    scfa::Logf(
      "display: a picture of %dx%d stands at %d,%d %dx%d in the window of %dx%d; the display keeps its mode",
      gPicture.width,
      gPicture.height,
      area.x,
      area.y,
      area.width,
      area.height,
      width,
      height
    );
    if (gPictureMovedHandler != nullptr) {
      gPictureMovedHandler();
    }
  }

  // An event of another arrangement of the screen since the last TakeScreenChange.
  bool gScreenChanged = false;

  void NoteScreenChange(
    const SDL_Event& event
  )
  {
    switch (event.type) {
    case SDL_EVENT_DISPLAY_ADDED:
    case SDL_EVENT_DISPLAY_REMOVED:
    case SDL_EVENT_DISPLAY_MOVED:
    case SDL_EVENT_DISPLAY_ORIENTATION:
    case SDL_EVENT_DISPLAY_DESKTOP_MODE_CHANGED:
    case SDL_EVENT_DISPLAY_CURRENT_MODE_CHANGED:
    case SDL_EVENT_DISPLAY_CONTENT_SCALE_CHANGED:
    case SDL_EVENT_WINDOW_MOVED:
    case SDL_EVENT_WINDOW_RESIZED:
    case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
    case SDL_EVENT_WINDOW_DISPLAY_CHANGED:
    case SDL_EVENT_WINDOW_RESTORED:
      gScreenChanged = true;
      break;
    default:
      break;
    }
  }

  // After each look at the window system's messages: the keyboard's state can differ, and the window's size.
  void OnMessagesTaken()
  {
    gEventsTaken.fetch_add(1U, std::memory_order_relaxed);
    KeepPictureInPlace();
  }

  // The mouse on a black bar beside a picture in a child window: the bar is the parent's, which has no use for it.
  [[nodiscard]] bool IsOnBar(
    SDL_Window* const window
  )
  {
    return gPicture.window != nullptr && window != gPicture.window && window != nullptr && window == PictureTopLevel();
  }

  // The same where the window that shows the picture has the bars itself. Only a press or a turn of the wheel is
  // nothing there: a drag that began on the picture may move and end beside it.
  [[nodiscard]] bool IsBesidePicture(SDL_Window* window, float x, float y);

  // SDL reports the mouse in window points; the engine works in pixels, a picture's where the window shows one.
  void ToPixels(
    SDL_Window* const window,
    const float x,
    const float y,
    int& outX,
    int& outY
  )
  {
    const float scale = DensityOf(window);
    outX = static_cast<int>(std::lround(x * scale));
    outY = static_cast<int>(std::lround(y * scale));
    if (const auto fit = PictureOf(window); fit) {
      const platform::window::PicturePoint point = platform::window::WindowToPicture(*fit, outX, outY);
      outX = point.x;
      outY = point.y;
    }
  }

  bool IsBesidePicture(
    SDL_Window* const window,
    const float x,
    const float y
  )
  {
    if (window == nullptr || window != gPicture.window || platform::window::sdl::IsChild(window)) {
      return false;
    }
    int pictureX = 0;
    int pictureY = 0;
    ToPixels(window, x, y, pictureX, pictureY);
    return pictureX < 0 || pictureY < 0 || pictureX >= gPicture.width || pictureY >= gPicture.height;
  }

  void SetModifierKeyState(
    const SDL_Keycode key,
    const bool down
  )
  {
    if (const int sided = SidedVirtualKeyOf(key); sided != 0) {
      platform::window::sdl::OnKey(sided, down);
    }
  }

  // A window's newest size change in SDL's queue stands for the ones before it: a drag of the
  // window's edge queues many, and each costs the renderer a new swap chain.
  [[nodiscard]] bool LaterResizeQueued(
    const SDL_WindowID windowId
  )
  {
    SDL_Event queued[64];
    const int count = SDL_PeepEvents(
      queued, 64, SDL_PEEKEVENT, SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED, SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED
    );
    for (int index = 0; index < count; ++index) {
      if (queued[index].window.windowID == windowId) {
        return true;
      }
    }
    return false;
  }

  // The virtual keys of the mouse buttons, by the engine's button numbers (platform::window::MouseButton).
  constexpr int kButtonKeys[] = {0, VK_LBUTTON, VK_MBUTTON, VK_RBUTTON};

  // Where the system half takes SDL's own mouse from the fingers (WindowSdlPlatform.h's OnInit), the
  // touch host (src/platform/sdl/TouchSdl.h) and its layer make them the mouse or the touch scheme
  // Griff. While a finger moved the pointer last, GetMousePosition reports none, so the edge scroll
  // doesn't follow where a finger lifted.
  bool gTranslateTouch = false;
  bool gFingerPointer = false;

  // Where the fingers last put the pointer (QueueFingerMove), in the window's pixels.
  struct FingerPointer
  {
    SDL_Window* window = nullptr;
    float x = 0.0f;
    float y = 0.0f;
  } gFinger;

  [[nodiscard]] bool Translate(
    const SDL_Event& source,
    platform::window::Event& out
  )
  {
    using platform::window::EventType;
    namespace system = platform::window::sdl;
    out = platform::window::Event{};
    switch (source.type) {
    case SDL_EVENT_QUIT:
      out.type = EventType::Quit;
      return true;
    case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
      out.type = EventType::CloseRequested;
      out.window = SDL_GetWindowFromID(source.window.windowID);
      return true;
    case SDL_EVENT_WINDOW_MOVED:
      out.type = EventType::Moved;
      out.window = SDL_GetWindowFromID(source.window.windowID);
      out.x = source.window.data1;
      out.y = source.window.data2;
      system::OnWindowRectChanged(AsWindow(out.window));
      if (PictureOf(AsWindow(out.window))) {
        platform::window::GetBounds(out.window, &out.x, &out.y, nullptr, nullptr);
      }
      return true;
    case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
      if (LaterResizeQueued(source.window.windowID)) {
        return false;
      }
      out.type = EventType::Resized;
      out.window = SDL_GetWindowFromID(source.window.windowID);
      out.width = source.window.data1;
      out.height = source.window.data2;
      system::OnWindowRectChanged(AsWindow(out.window));
      if (PictureOf(AsWindow(out.window))) {
        out.width = gPicture.width;
        out.height = gPicture.height;
      }
      return true;
    case SDL_EVENT_WINDOW_MINIMIZED:
      out.type = EventType::Minimized;
      out.window = SDL_GetWindowFromID(source.window.windowID);
      system::OnWindowMinimized(AsWindow(out.window), true);
      return true;
    case SDL_EVENT_WINDOW_RESTORED:
      out.type = EventType::Restored;
      out.window = SDL_GetWindowFromID(source.window.windowID);
      system::OnWindowMinimized(AsWindow(out.window), false);
      return true;
    case SDL_EVENT_WINDOW_MAXIMIZED:
      out.type = EventType::Maximized;
      out.window = SDL_GetWindowFromID(source.window.windowID);
      system::OnWindowMinimized(AsWindow(out.window), false);
      return true;
    case SDL_EVENT_WINDOW_FOCUS_GAINED:
      out.type = EventType::FocusGained;
      out.window = SDL_GetWindowFromID(source.window.windowID);
      system::OnFocusChanged(AsWindow(out.window));
      return true;
    case SDL_EVENT_WINDOW_FOCUS_LOST:
      out.type = EventType::FocusLost;
      out.window = SDL_GetWindowFromID(source.window.windowID);
      system::OnFocusChanged(nullptr);
      return true;
    case SDL_EVENT_WINDOW_EXPOSED:
      out.type = EventType::Exposed;
      out.window = SDL_GetWindowFromID(source.window.windowID);
      return true;
    case SDL_EVENT_WINDOW_MOUSE_ENTER:
      out.type = EventType::MouseEnter;
      out.window = SDL_GetWindowFromID(source.window.windowID);
      return true;
    case SDL_EVENT_WINDOW_MOUSE_LEAVE:
      out.type = EventType::MouseLeave;
      out.window = SDL_GetWindowFromID(source.window.windowID);
      return true;
    case SDL_EVENT_DISPLAY_ADDED:
    case SDL_EVENT_DISPLAY_REMOVED:
    case SDL_EVENT_DISPLAY_MOVED:
    case SDL_EVENT_DISPLAY_ORIENTATION:
    case SDL_EVENT_DISPLAY_DESKTOP_MODE_CHANGED:
      system::OnDisplaysChanged();
      out.type = EventType::DisplaysChanged;
      return true;
    case SDL_EVENT_MOUSE_MOTION: {
      SDL_Window* const window = SDL_GetWindowFromID(source.motion.windowID);
      gFingerPointer = false;
      if (IsOnBar(window)) {
        return false;
      }
      out.type = EventType::MouseMove;
      out.window = window;
      ToPixels(window, source.motion.x, source.motion.y, out.x, out.y);
      if (window != nullptr && window == gRelativeMouse.window) {
        const float density = SDL_GetWindowPixelDensity(window);
        const float scale = density > 0.0f ? density : 1.0f;
        gRelativeMouse.deltaX += source.motion.xrel * scale;
        gRelativeMouse.deltaY += source.motion.yrel * scale;
        // Keep UI hit testing on the dragged control while the hidden cursor moves freely.
        ToPixels(window, gRelativeMouse.anchorX, gRelativeMouse.anchorY, out.x, out.y);
      }
      out.buttonsDown = ButtonsDownOf(source.motion.state);
      out.modifiers = ModifiersOf(SDL_GetModState());
      float globalX = 0.0f;
      float globalY = 0.0f;
      (void)SDL_GetGlobalMouseState(&globalX, &globalY);
      system::OnCursorMoved(static_cast<int>(globalX), static_cast<int>(globalY));
      return true;
    }
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP: {
      const bool down = source.type == SDL_EVENT_MOUSE_BUTTON_DOWN;
      SDL_Window* const window = SDL_GetWindowFromID(source.button.windowID);
      if (IsOnBar(window) || (down && IsBesidePicture(window, source.button.x, source.button.y))) {
        return false;
      }
      int button = 0;
      switch (source.button.button) {
      case SDL_BUTTON_LEFT:
        button = platform::window::kButtonLeft;
        break;
      case SDL_BUTTON_MIDDLE:
        button = platform::window::kButtonMiddle;
        break;
      case SDL_BUTTON_RIGHT:
        button = platform::window::kButtonRight;
        break;
      case SDL_BUTTON_X1:
      case SDL_BUTTON_X2: {
        const int virtualKey = source.button.button == SDL_BUTTON_X1 ? VK_XBUTTON1 : VK_XBUTTON2;
        system::OnKey(virtualKey, down);
        out.type = down ? EventType::KeyDown : EventType::KeyUp;
        out.window = window;
        out.virtualKey = virtualKey;
        out.modifiers = ModifiersOf(SDL_GetModState());
        return true;
      }
      default:
        return false;
      }
      out.type = down ? EventType::MouseDown : EventType::MouseUp;
      out.window = window;
      out.button = button;
      // Issue #478: as Windows counts them, a press after a double click starts over, so only every
      // second press of a run is a double click (SDL counts on: 3 for a triple click).
      out.clicks = source.button.clicks >= 2 && source.button.clicks % 2 == 0 ? 2 : (source.button.clicks > 0 ? 1 : 0);
      ToPixels(window, source.button.x, source.button.y, out.x, out.y);
      out.buttonsDown = ButtonsDownOf(
        platform::window::sdl::ButtonsHeldAt(
          SDL_GetMouseState(nullptr, nullptr), SDL_BUTTON_MASK(source.button.button), down
        )
      );
      out.modifiers = ModifiersOf(SDL_GetModState());
      system::OnKey(kButtonKeys[button], down);
      return true;
    }
    case SDL_EVENT_MOUSE_WHEEL: {
      SDL_Window* const window = SDL_GetWindowFromID(source.wheel.windowID);
      if (IsOnBar(window) || IsBesidePicture(window, source.wheel.mouse_x, source.wheel.mouse_y)) {
        return false;
      }
      out.type = EventType::MouseWheel;
      out.window = window;
      out.wheel = source.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -source.wheel.y : source.wheel.y;
      ToPixels(window, source.wheel.mouse_x, source.wheel.mouse_y, out.x, out.y);
      out.buttonsDown = ButtonsDownOf(SDL_GetMouseState(nullptr, nullptr));
      out.modifiers = ModifiersOf(SDL_GetModState());
      return true;
    }
    case SDL_EVENT_KEY_DOWN:
    case SDL_EVENT_KEY_UP: {
      const bool down = source.type == SDL_EVENT_KEY_DOWN;
      const int virtualKey = VirtualKeyOf(source.key.key);
      SetModifierKeyState(source.key.key, down);
      if (virtualKey == 0) {
        return false;
      }
      if (down && system::IsSystemShortcut(virtualKey, source.key.mod)) {
        return false;
      }
      system::OnKey(virtualKey, down);
      out.type = down ? EventType::KeyDown : EventType::KeyUp;
      out.window = SDL_GetWindowFromID(source.key.windowID);
      out.virtualKey = virtualKey;
      out.repeat = source.key.repeat;
      out.modifiers = ModifiersOf(source.key.mod);
      return true;
    }
    default:
      return false;
    }
  }

  // Typed text arrives as UTF-8 strings; the engine takes one character per event.
  void QueueText(
    const SDL_TextInputEvent& text
  )
  {
    const auto* bytes = reinterpret_cast<const unsigned char*>(text.text);
    SDL_Window* const window = SDL_GetWindowFromID(text.windowID);
    const std::uint32_t modifiers = ModifiersOf(SDL_GetModState());
    while (bytes != nullptr && *bytes != 0) {
      std::uint32_t codepoint = 0;
      int length = 1;
      if (*bytes < 0x80u) {
        codepoint = *bytes;
      } else if ((*bytes & 0xE0u) == 0xC0u) {
        codepoint = *bytes & 0x1Fu;
        length = 2;
      } else if ((*bytes & 0xF0u) == 0xE0u) {
        codepoint = *bytes & 0x0Fu;
        length = 3;
      } else {
        codepoint = *bytes & 0x07u;
        length = 4;
      }
      for (int index = 1; index < length; ++index) {
        if ((bytes[index] & 0xC0u) != 0x80u) {
          return; // broken UTF-8: drop the rest
        }
        codepoint = (codepoint << 6) | (bytes[index] & 0x3Fu);
      }
      bytes += length;
      platform::window::Event event{};
      event.type = platform::window::EventType::Text;
      event.window = window;
      event.codepoint = codepoint;
      event.modifiers = modifiers;
      gQueued.push_back(event);
    }
  }

  [[nodiscard]] bool PopQueued(
    platform::window::Event& event
  )
  {
    if (gQueued.empty()) {
      return false;
    }
    event = gQueued.front();
    gQueued.pop_front();
    return true;
  }

  // The next event for the engine, before the filter sees it.
  [[nodiscard]] bool NextEvent(
    platform::window::Event& event
  )
  {
    if (PopQueued(event)) {
      return true;
    }
    SDL_Event source{};
    // each poll may take messages from the window system
    const auto poll = [&source] {
      const bool got = SDL_PollEvent(&source);
      if (got) {
        NoteScreenChange(source);
      }
      OnMessagesTaken();
      return got;
    };
    while (poll()) {
      if (gToolEventHook != nullptr && gToolEventHook(&source)) {
        continue;
      }
      if (gTranslateTouch && platform::window::touch::OnEvent(&source)) {
        if (PopQueued(event)) {
          return true;
        }
        continue;
      }
      if (source.type == SDL_EVENT_TEXT_INPUT) {
        QueueText(source.text);
        if (PopQueued(event)) {
          return true;
        }
        continue;
      }
      if (Translate(source, event)) {
        return true;
      }
    }
    return PopQueued(event);
  }
} // namespace

namespace platform::window::sdl
{
  void SetToolEventHook(
    const ToolEventHook hook
  )
  {
    gToolEventHook = hook;
  }

  void QueueEvent(
    const Event& event
  )
  {
    gQueued.push_back(event);
  }

  bool TouchHosted()
  {
    return gTranslateTouch;
  }

  void QueueFingerMove(
    SDL_Window* const window,
    const int x,
    const int y,
    const std::uint32_t buttonsDown,
    const std::uint32_t modifiers
  )
  {
    gFingerPointer = true;
    Event event{};
    event.type = EventType::MouseMove;
    event.window = window;
    event.buttonsDown = buttonsDown;
    event.modifiers = modifiers;
    const float density = window != nullptr ? SDL_GetWindowPixelDensity(window) : 1.0f;
    const float scale = density > 0.0f ? density : 1.0f;
    if (gRelativeMouse.finger && gRelativeMouse.window == window) {
      // The engine drags the camera by the motion (SetRelativeMouseMode); hit testing stays on the dragged control,
      // as for a mouse (Translate).
      gRelativeMouse.deltaX += static_cast<float>(x) - gFinger.x;
      gRelativeMouse.deltaY += static_cast<float>(y) - gFinger.y;
      gFinger = {window, static_cast<float>(x), static_cast<float>(y)};
      event.x = static_cast<int>(std::lround(gRelativeMouse.anchorX * scale));
      event.y = static_cast<int>(std::lround(gRelativeMouse.anchorY * scale));
      gQueued.push_back(event);
      return;
    }
    gFinger = {window, static_cast<float>(x), static_cast<float>(y)};
    event.x = x;
    event.y = y;
    gQueued.push_back(event);
    // The cursor's screen position, as a mouse's motion sets it (Translate), in window units.
    int windowX = 0;
    int windowY = 0;
    if (window != nullptr) {
      (void)SDL_GetWindowPosition(window, &windowX, &windowY);
    }
    OnCursorMoved(
      windowX + static_cast<int>(std::lround(static_cast<float>(x) / scale)),
      windowY + static_cast<int>(std::lround(static_cast<float>(y) / scale))
    );
  }

  bool CallCursorRequestHandler(
    SDL_Window* const window
  )
  {
    return gCursorRequestHandler != nullptr && gCursorRequestHandler(window);
  }

  int PixelsToWindowUnits(
    SDL_Window* const window,
    const int pixels
  )
  {
    return static_cast<int>(std::lround(static_cast<float>(pixels) / DensityOf(window)));
  }

  void OwnBounds(
    SDL_Window* const window,
    int* const x,
    int* const y,
    int* const width,
    int* const height
  )
  {
    if (window != nullptr && GetChildBounds(window, x, y, width, height)) {
      return;
    }
    int positionX = 0;
    int positionY = 0;
    int pixelWidth = 0;
    int pixelHeight = 0;
    if (window != nullptr) {
      (void)SDL_GetWindowPosition(window, &positionX, &positionY);
      (void)SDL_GetWindowSizeInPixels(window, &pixelWidth, &pixelHeight);
    }
    if (x != nullptr) {
      *x = positionX;
    }
    if (y != nullptr) {
      *y = positionY;
    }
    if (width != nullptr) {
      *width = pixelWidth;
    }
    if (height != nullptr) {
      *height = pixelHeight;
    }
  }

  SDL_Window* PictureWindow()
  {
    return gPicture.window;
  }

  void ToOwnPixels(
    SDL_Window* const window,
    int& x,
    int& y
  )
  {
    if (const auto fit = PictureOf(window); fit) {
      const PicturePoint point = PictureToWindow(*fit, x, y);
      x = point.x;
      y = point.y;
    }
  }

  bool KeyOfVirtualKey(
    const int virtualKey,
    unsigned int& keycode,
    int& scancode
  )
  {
    for (int code = 0; code < SDL_SCANCODE_COUNT; ++code) {
      const SDL_Keycode key = SDL_GetKeyFromScancode(static_cast<SDL_Scancode>(code), SDL_KMOD_NONE, true);
      if (key != SDLK_UNKNOWN && VirtualKeyOf(key) == virtualKey) {
        keycode = key;
        scancode = code;
        return true;
      }
    }
    return false;
  }
} // namespace platform::window::sdl

namespace platform::window
{
  bool Init()
  {
    if (gInitialized) {
      return true;
    }
    // Closing the last window asks the engine (the main frame's close shows the escape dialog);
    // it isn't a request to quit.
    (void)SDL_SetHint(SDL_HINT_QUIT_ON_LAST_WINDOW_CLOSE, "0");
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS)) {
      scfa::Warnf("Window system: %s", SDL_GetError());
      return false;
    }
    gInitialized = true;
    scfa::Logf(
      "Window system: SDL %d.%d.%d on %s",
      SDL_MAJOR_VERSION,
      SDL_MINOR_VERSION,
      SDL_MICRO_VERSION,
      SDL_GetCurrentVideoDriver()
    );
    sdl::OnInit();
    // No pointer hovers on a touch screen until a mouse moves.
    gTranslateTouch = !SDL_GetHintBoolean(SDL_HINT_TOUCH_MOUSE_EVENTS, true);
    gFingerPointer = gTranslateTouch;
    sdl::OnDisplaysChanged();
    return true;
  }

  void Shutdown()
  {
    if (!gInitialized) {
      return;
    }
    (void)SetRelativeMouseMode(false);
    for (SDL_Window* const window : gWindows) {
      sdl::OnWindowDestroyed(window);
      SDL_DestroyWindow(window);
    }
    gWindows.clear();
    gQueued.clear();
    gPicture = ShownPicture{};
    gFinger = FingerPointer{};
    HideSplash();
    sdl::OnShutdown();
    SDL_Quit();
    gInitialized = false;
  }

  bool IsInitialized()
  {
    return gInitialized;
  }

  Handle CreateTopLevel(
    const char* const utf8Title,
    const int x,
    const int y,
    const int width,
    const int height,
    const bool resizable,
    const bool bordered
  )
  {
    if (!gInitialized) {
      return nullptr;
    }
    SDL_PropertiesID properties = SDL_CreateProperties();
    (void)SDL_SetBooleanProperty(properties, SDL_PROP_WINDOW_CREATE_BORDERLESS_BOOLEAN, !bordered);
    (void)SDL_SetStringProperty(properties, SDL_PROP_WINDOW_CREATE_TITLE_STRING, utf8Title != nullptr ? utf8Title : "");
    (void)SDL_SetNumberProperty(properties, SDL_PROP_WINDOW_CREATE_X_NUMBER, x < 0 ? SDL_WINDOWPOS_CENTERED : x);
    (void)SDL_SetNumberProperty(properties, SDL_PROP_WINDOW_CREATE_Y_NUMBER, y < 0 ? SDL_WINDOWPOS_CENTERED : y);
    (void)SDL_SetNumberProperty(properties, SDL_PROP_WINDOW_CREATE_WIDTH_NUMBER, width > 0 ? width : 1024);
    (void)SDL_SetNumberProperty(properties, SDL_PROP_WINDOW_CREATE_HEIGHT_NUMBER, height > 0 ? height : 768);
    (void)SDL_SetBooleanProperty(properties, SDL_PROP_WINDOW_CREATE_RESIZABLE_BOOLEAN, resizable);
    (void)SDL_SetBooleanProperty(properties, SDL_PROP_WINDOW_CREATE_HIDDEN_BOOLEAN, true);
    (void)SDL_SetBooleanProperty(properties, SDL_PROP_WINDOW_CREATE_HIGH_PIXEL_DENSITY_BOOLEAN, true);
    sdl::OnCreateProperties(properties);
    SDL_Window* const window = SDL_CreateWindowWithProperties(properties);
    SDL_DestroyProperties(properties);
    if (window == nullptr) {
      scfa::Warnf("Window system: can't create a window: %s", SDL_GetError());
      return nullptr;
    }
    // Typed text for the chat, the console and the edit boxes, through the input method.
    if (!TypesOnScreenKeyboard()) {
      (void)SDL_StartTextInput(window);
    }
    gWindows.push_back(window);
    sdl::OnWindowCreated(window);
    if (x >= 0 && y >= 0) {
      SetFramePosition(window, x, y);
    }
    sdl::OnWindowRectChanged(window);
    return window;
  }

  void GetFramePosition(
    const Handle window,
    int* const x,
    int* const y
  )
  {
    int clientX = 0;
    int clientY = 0;
    int top = 0;
    int left = 0;
    if (window != nullptr) {
      (void)SDL_GetWindowPosition(AsWindow(window), &clientX, &clientY);
      (void)SDL_GetWindowBordersSize(AsWindow(window), &top, &left, nullptr, nullptr);
    }
    if (x != nullptr) {
      *x = clientX - left;
    }
    if (y != nullptr) {
      *y = clientY - top;
    }
  }

  void SetFramePosition(
    const Handle window,
    const int x,
    const int y
  )
  {
    if (window == nullptr) {
      return;
    }
    int top = 0;
    int left = 0;
    (void)SDL_GetWindowBordersSize(AsWindow(window), &top, &left, nullptr, nullptr);
    (void)SDL_SetWindowPosition(AsWindow(window), x + left, y + top);
    (void)SDL_SyncWindow(AsWindow(window));
    sdl::OnWindowRectChanged(AsWindow(window));
  }

  Handle CreateChild(
    const Handle parent,
    const int x,
    const int y,
    const int width,
    const int height
  )
  {
    if (!gInitialized || parent == nullptr) {
      return nullptr;
    }
    SDL_Window* const window = sdl::CreateChild(AsWindow(parent), x, y, width, height);
    if (window == nullptr) {
      return nullptr;
    }
    if (!TypesOnScreenKeyboard()) {
      (void)SDL_StartTextInput(window);
    }
    gWindows.push_back(window);
    sdl::OnWindowCreated(window);
    sdl::OnWindowRectChanged(window);
    return window;
  }

  void Destroy(
    const Handle window
  )
  {
    if (window == nullptr) {
      return;
    }
    if (window == gRelativeMouse.window) {
      (void)SetRelativeMouseMode(false);
    }
    if (window == gPicture.window) {
      gPicture = ShownPicture{};
    }
    void* const native = sdl::IsChild(AsWindow(window)) ? sdl::NativeHandleOf(AsWindow(window)) : nullptr;
    for (auto it = gWindows.begin(); it != gWindows.end(); ++it) {
      if (*it == window) {
        gWindows.erase(it);
        break;
      }
    }
    // Events still queued for it name a window that is gone.
    for (auto it = gQueued.begin(); it != gQueued.end();) {
      it = it->window == window ? gQueued.erase(it) : it + 1;
    }
    // SDL destroys the windows it owns with it, but a tool window's maker destroys it
    // (ToolWindow::SetOwner): they are let go and hidden, as Windows takes owned windows down
    // with their owner.
    int count = 0;
    if (SDL_Window** const windows = SDL_GetWindows(&count); windows != nullptr) {
      for (int index = 0; index < count; ++index) {
        if (SDL_GetWindowParent(windows[index]) == AsWindow(window)) {
          (void)SDL_HideWindow(windows[index]);
          (void)SDL_SetWindowParent(windows[index], nullptr);
        }
      }
      SDL_free(windows);
    }
    sdl::OnWindowDestroyed(AsWindow(window));
    SDL_DestroyWindow(AsWindow(window));
    if (native != nullptr) {
      sdl::DestroyChildNative(native);
    }
  }

  void Show(
    const Handle window,
    const bool show
  )
  {
    if (window != nullptr) {
      (void)(show ? SDL_ShowWindow(AsWindow(window)) : SDL_HideWindow(AsWindow(window)));
    }
  }

  bool SetRelativeMouseMode(
    const bool enabled
  )
  {
    if (!enabled) {
      if (gRelativeMouse.finger) {
        gRelativeMouse = {};
        return true;
      }
      if (gRelativeMouse.window != nullptr) {
        // SDL accepts a window-local warp in relative mode, including on Wayland.
        SDL_WarpMouseInWindow(gRelativeMouse.window, gRelativeMouse.anchorX, gRelativeMouse.anchorY);
        const bool released = SDL_SetWindowRelativeMouseMode(gRelativeMouse.window, false);
        gRelativeMouse = {};
        return released;
      }
      return true;
    }
    if (gRelativeMouse.window != nullptr) {
      return true;
    }
    if (gFingerPointer && gFinger.window != nullptr) {
      // A finger drags: no mouse to hold, the touch host hands on its motion (QueueFingerMove).
      const float density = SDL_GetWindowPixelDensity(gFinger.window);
      const float scale = density > 0.0f ? density : 1.0f;
      gRelativeMouse = {gFinger.window, gFinger.x / scale, gFinger.y / scale, 0.0f, 0.0f, true};
      return true;
    }
    SDL_Window* const window = SDL_GetMouseFocus();
    if (window == nullptr || SDL_GetKeyboardFocus() != window) {
      return false;
    }
    float x = 0.0f;
    float y = 0.0f;
    (void)SDL_GetMouseState(&x, &y);
    if (!SDL_SetWindowRelativeMouseMode(window, true)) {
      scfa::Warnf("Relative mouse mode: %s", SDL_GetError());
      return false;
    }
    gRelativeMouse = {window, x, y, 0.0f, 0.0f};
    return true;
  }

  bool GetRelativeMouseDelta(
    int& x,
    int& y
  )
  {
    x = y = 0;
    if (
      gRelativeMouse.window == nullptr ||
      (!gRelativeMouse.finger &&
       (SDL_GetMouseFocus() != gRelativeMouse.window || SDL_GetKeyboardFocus() != gRelativeMouse.window))
    ) {
      return false;
    }
    x = static_cast<int>(std::trunc(gRelativeMouse.deltaX));
    y = static_cast<int>(std::trunc(gRelativeMouse.deltaY));
    gRelativeMouse.deltaX -= static_cast<float>(x);
    gRelativeMouse.deltaY -= static_cast<float>(y);
    return true;
  }

  bool GetMousePosition(
    const Handle window,
    int& x,
    int& y
  )
  {
    SDL_Window* const native = AsWindow(window);
    if (native == nullptr || gFingerPointer || SDL_GetMouseFocus() != native || SDL_GetKeyboardFocus() != native) {
      return false;
    }
    float mouseX = 0.0f;
    float mouseY = 0.0f;
    (void)SDL_GetMouseState(&mouseX, &mouseY);
    // Cursor coordinates identify a point inside a pixel, not its nearest pixel boundary.
    // Rounding makes the penultimate row/column scroll and rejects part of the last one.
    const float density = SDL_GetWindowPixelDensity(native);
    const float scale = density > 0.0f ? density : 1.0f;
    x = static_cast<int>(std::floor(mouseX * scale));
    y = static_cast<int>(std::floor(mouseY * scale));
    int width = 0;
    int height = 0;
    if (!SDL_GetWindowSizeInPixels(native, &width, &height)) {
      return false;
    }
    const bool inside = x >= 0 && y >= 0 && x < width && y < height;
    if (const auto fit = PictureOf(native); fit) {
      const PicturePoint point = NearestPicturePixel(*fit, WindowToPicture(*fit, x, y));
      x = point.x;
      y = point.y;
    }
    return inside;
  }

  void SetTitle(
    const Handle window,
    const char* const utf8Title
  )
  {
    if (window != nullptr) {
      (void)SDL_SetWindowTitle(AsWindow(window), utf8Title != nullptr ? utf8Title : "");
    }
  }

  void SetBounds(
    const Handle window,
    const int x,
    const int y,
    const int width,
    const int height
  )
  {
    if (window == nullptr) {
      return;
    }
    if (window == gPicture.window && sdl::IsChild(AsWindow(window))) {
      KeepPictureInPlace();
      return;
    }
    if (sdl::SetChildBounds(AsWindow(window), x, y, width, height)) {
      sdl::OnWindowRectChanged(AsWindow(window));
      return;
    }
    if (x != -1 || y != -1) {
      int currentX = 0;
      int currentY = 0;
      (void)SDL_GetWindowPosition(AsWindow(window), &currentX, &currentY);
      (void)SDL_SetWindowPosition(AsWindow(window), x != -1 ? x : currentX, y != -1 ? y : currentY);
    }
    if (width != -1 || height != -1) {
      int currentWidth = 0;
      int currentHeight = 0;
      (void)SDL_GetWindowSize(AsWindow(window), &currentWidth, &currentHeight);
      (void)SDL_SetWindowSize(
        AsWindow(window),
        width != -1 ? sdl::PixelsToWindowUnits(AsWindow(window), width) : currentWidth,
        height != -1 ? sdl::PixelsToWindowUnits(AsWindow(window), height) : currentHeight
      );
    }
    (void)SDL_SyncWindow(AsWindow(window));
    sdl::OnWindowRectChanged(AsWindow(window));
  }

  void Maximize(
    const Handle window
  )
  {
    if (window != nullptr) {
      (void)SDL_MaximizeWindow(AsWindow(window));
    }
  }

  void Minimize(
    const Handle window
  )
  {
    if (window != nullptr) {
      (void)SDL_MinimizeWindow(AsWindow(window));
    }
  }

  void Restore(
    const Handle window
  )
  {
    if (window != nullptr) {
      (void)SDL_RestoreWindow(AsWindow(window));
    }
  }

  void SetFrameStyle(
    const Handle window,
    const bool bordered,
    const bool resizable,
    const bool clipChildren
  )
  {
    if (window == nullptr || sdl::IsChild(AsWindow(window))) {
      return;
    }
    (void)SDL_SetWindowBordered(AsWindow(window), bordered);
    (void)SDL_SetWindowResizable(AsWindow(window), resizable);
    sdl::SetClipChildren(AsWindow(window), clipChildren);
    (void)SDL_SyncWindow(AsWindow(window));
    sdl::OnWindowRectChanged(AsWindow(window));
  }

  void SetFullscreen(
    const Handle window,
    const bool fullscreen
  )
  {
    if (window != nullptr) {
      (void)SDL_SetWindowFullscreen(AsWindow(window), fullscreen);
    }
  }

  bool SetFullscreenMode(
    const Handle window,
    const int width,
    const int height,
    const int refreshHz
  )
  {
    if (window == nullptr || sdl::IsChild(AsWindow(window))) {
      return false;
    }
    SDL_Window* const sdlWindow = AsWindow(window);
    // Borderless full screen (SetDesktopFullscreen) has no mode of its own: SDL gives it a null mode.
    const bool wasOwnMode =
      (SDL_GetWindowFlags(sdlWindow) & SDL_WINDOW_FULLSCREEN) != 0 && SDL_GetWindowFullscreenMode(sdlWindow) != nullptr;

    const SDL_DisplayID display = SDL_GetDisplayForWindow(sdlWindow);
    const SDL_DisplayMode* const desktop = display != 0 ? SDL_GetDesktopDisplayMode(display) : nullptr;
    SDL_DisplayMode mode{};
    const bool found = desktop != nullptr && width > 0 && height > 0 &&
      SDL_GetClosestFullscreenDisplayMode(
                         display, width, height, refreshHz > 0 ? static_cast<float>(refreshHz) : 0.0f, false, &mode
      );
    // Only a size of its own changes the mode: at the desktop's size the window covers the display
    // as it is, so a refresh rate alone never costs the player a mode switch on every Alt+Tab.
    const bool ownMode = found && (mode.w != desktop->w || mode.h != desktop->h);
    if (width > 0 && height > 0 && !found) {
      scfa::Warnf("display: no mode near %dx%d on the window's display (%s)", width, height, SDL_GetError());
    }

    if (!ownMode) {
      if (wasOwnMode) {
        (void)SDL_SetWindowFullscreen(sdlWindow, false);
        (void)SDL_SyncWindow(sdlWindow);
        sdl::OnWindowRectChanged(sdlWindow);
        scfa::Logf(
          "display: back to the desktop mode %dx%d",
          desktop != nullptr ? desktop->w : 0,
          desktop != nullptr ? desktop->h : 0
        );
      }
      return false;
    }

    if (!SDL_SetWindowFullscreenMode(sdlWindow, &mode) || !SDL_SetWindowFullscreen(sdlWindow, true)) {
      scfa::Warnf("display: switching to %dx%d failed (%s)", mode.w, mode.h, SDL_GetError());
      return false;
    }
    (void)SDL_SyncWindow(sdlWindow);
    sdl::OnWindowRectChanged(sdlWindow);
    const bool holds = (SDL_GetWindowFlags(sdlWindow) & SDL_WINDOW_FULLSCREEN) != 0;
    scfa::Logf(
      "display: %dx%d at %.0f Hz for %dx%d asked (desktop %dx%d)%s",
      mode.w,
      mode.h,
      static_cast<double>(mode.refresh_rate),
      width,
      height,
      desktop->w,
      desktop->h,
      holds ? "" : ", not taken"
    );
    return holds;
  }

  void Raise(
    const Handle window
  )
  {
    if (window != nullptr) {
      (void)SDL_RaiseWindow(AsWindow(window));
    }
  }

  void GetBounds(
    const Handle window,
    int* const x,
    int* const y,
    int* const width,
    int* const height
  )
  {
    sdl::OwnBounds(AsWindow(window), x, y, width, height);
    const auto fit = PictureOf(AsWindow(window));
    if (!fit) {
      return;
    }
    if (x != nullptr) {
      *x += sdl::PixelsToWindowUnits(AsWindow(window), fit->x);
    }
    if (y != nullptr) {
      *y += sdl::PixelsToWindowUnits(AsWindow(window), fit->y);
    }
    if (width != nullptr) {
      *width = fit->pictureWidth;
    }
    if (height != nullptr) {
      *height = fit->pictureHeight;
    }
  }

  void SetPicture(
    const Handle window,
    const int width,
    const int height
  )
  {
    SDL_Window* const native = AsWindow(window);
    const bool shown = width > 0 && height > 0;
    if (native == nullptr || (!shown && native != gPicture.window)) {
      return;
    }
    if (native != gPicture.window || width != gPicture.width || height != gPicture.height) {
      gPicture = shown ? ShownPicture{native, width, height} : ShownPicture{};
    }
    if (shown) {
      KeepPictureInPlace();
    } else if (SDL_Window* const parent = sdl::ParentOf(native); parent != nullptr) {
      int parentWidth = 0;
      int parentHeight = 0;
      sdl::OwnBounds(parent, nullptr, nullptr, &parentWidth, &parentHeight);
      (void)sdl::SetChildBounds(native, 0, 0, parentWidth, parentHeight);
    }
  }

  bool GetPictureArea(
    int& x,
    int& y,
    int& width,
    int& height
  )
  {
    const auto fit = PictureOf(gPicture.window);
    if (!fit) {
      return false;
    }
    int left = 0;
    int top = 0;
    sdl::OwnBounds(gPicture.window, &left, &top, nullptr, nullptr);
    x = left + sdl::PixelsToWindowUnits(gPicture.window, fit->x);
    y = top + sdl::PixelsToWindowUnits(gPicture.window, fit->y);
    width = sdl::PixelsToWindowUnits(gPicture.window, fit->width);
    height = sdl::PixelsToWindowUnits(gPicture.window, fit->height);
    return true;
  }

  void SetPictureMovedHandler(
    const PictureMovedHandler handler
  )
  {
    gPictureMovedHandler = handler;
  }

  bool ScreenToPicture(
    const Handle window,
    int& x,
    int& y
  )
  {
    const auto fit = PictureOf(AsWindow(window));
    if (!fit) {
      return false;
    }
    int left = 0;
    int top = 0;
    sdl::OwnBounds(AsWindow(window), &left, &top, nullptr, nullptr);
    const float density = DensityOf(AsWindow(window));
    const PicturePoint point = WindowToPicture(
      *fit,
      static_cast<int>(std::lround(static_cast<float>(x - left) * density)),
      static_cast<int>(std::lround(static_cast<float>(y - top) * density))
    );
    x = point.x;
    y = point.y;
    return true;
  }

  bool PictureToScreen(
    const Handle window,
    int& x,
    int& y
  )
  {
    const auto fit = PictureOf(AsWindow(window));
    if (!fit) {
      return false;
    }
    int left = 0;
    int top = 0;
    sdl::OwnBounds(AsWindow(window), &left, &top, nullptr, nullptr);
    const PicturePoint point = PictureToWindow(*fit, x, y);
    x = left + sdl::PixelsToWindowUnits(AsWindow(window), point.x);
    y = top + sdl::PixelsToWindowUnits(AsWindow(window), point.y);
    return true;
  }

  bool ScreenToNearestPicturePixel(
    const Handle window,
    int& x,
    int& y
  )
  {
    const auto fit = PictureOf(AsWindow(window));
    if (!fit) {
      return false;
    }
    SDL_Window* const topLevel = PictureTopLevel();
    int left = 0;
    int top = 0;
    int width = 0;
    int height = 0;
    sdl::OwnBounds(topLevel, &left, &top, &width, &height);
    if (
      x < left || y < top || x >= left + sdl::PixelsToWindowUnits(topLevel, width) ||
      y >= top + sdl::PixelsToWindowUnits(topLevel, height)
    ) {
      return false;
    }
    (void)ScreenToPicture(window, x, y);
    const PicturePoint point = NearestPicturePixel(*fit, {x, y});
    x = point.x;
    y = point.y;
    return true;
  }

  bool ShowsPicture()
  {
    return gPicture.window != nullptr;
  }

  float PictureScale()
  {
    const auto fit = PictureOf(gPicture.window);
    return fit ? static_cast<float>(fit->width) / (static_cast<float>(fit->pictureWidth) * DensityOf(gPicture.window))
               : 1.0f;
  }

  void SetKeyboardFocus(
    const Handle window
  )
  {
    if (window != nullptr) {
      sdl::SetKeyboardFocus(AsWindow(window));
    }
  }

  bool HasKeyboardFocus()
  {
    return gInitialized && SDL_GetKeyboardFocus() != nullptr;
  }

  void* NativeHandle(
    const Handle window
  )
  {
    return window != nullptr ? sdl::NativeHandleOf(AsWindow(window)) : nullptr;
  }

  Handle FromNativeHandle(
    void* const native
  )
  {
    if (native == nullptr) {
      return nullptr;
    }
    for (SDL_Window* const window : gWindows) {
      if (sdl::NativeHandleOf(window) == native) {
        return window;
      }
    }
    return nullptr;
  }

  void AddSystemMenuItem(
    const Handle window,
    const int command,
    const char* const utf8Label
  )
  {
    if (window != nullptr) {
      sdl::AddSystemMenuItem(AsWindow(window), command, utf8Label);
    }
  }

  bool HasEvents()
  {
    if (!gInitialized) {
      return false;
    }
    if (!gQueued.empty()) {
      return true;
    }
    SDL_PumpEvents();
    OnMessagesTaken();
    return SDL_HasEvents(SDL_EVENT_FIRST, SDL_EVENT_LAST) || !gQueued.empty();
  }

  std::uint64_t EventsTakenCount() noexcept
  {
    return gEventsTaken.load(std::memory_order_relaxed);
  }

  void NoteEventsTaken() noexcept
  {
    gEventsTaken.fetch_add(1U, std::memory_order_relaxed);
  }

  bool PollEvent(
    Event& event
  )
  {
    if (!gInitialized) {
      return false;
    }
    while (NextEvent(event)) {
      if (gEventFilter == nullptr || !gEventFilter(event)) {
        return true;
      }
    }
    return false;
  }

  void SetEventFilter(
    const EventFilter filter
  )
  {
    gEventFilter = filter;
  }

  void SetCursorRequestHandler(
    const CursorRequestHandler handler
  )
  {
    gCursorRequestHandler = handler;
  }

  namespace
  {
    // One folder pick in flight: what SDL's dialog is given and what its callback answers.
    struct FolderPick
    {
      std::string title;
      std::string location;
      std::mutex mutex;
      std::condition_variable answered;
      bool done = false;
      bool chosen = false;
      std::string path;
    };

    void SDLCALL OnFolderPicked(
      void* const userdata,
      const char* const* const fileList,
      const int filter
    )
    {
      (void)filter;
      auto& pick = *static_cast<FolderPick*>(userdata);
      std::lock_guard<std::mutex> lock(pick.mutex);
      if (fileList != nullptr && fileList[0] != nullptr) {
        pick.chosen = true;
        pick.path = fileList[0];
      } else if (fileList == nullptr) {
        scfa::Warnf("Folder picker: %s", SDL_GetError());
      }
      pick.done = true;
      pick.answered.notify_all();
    }

    // On the main thread, as SDL's dialogs require.
    void SDLCALL StartFolderPick(
      void* const userdata
    )
    {
      auto& pick = *static_cast<FolderPick*>(userdata);
      const SDL_PropertiesID properties = SDL_CreateProperties();
      (void)SDL_SetStringProperty(properties, SDL_PROP_FILE_DIALOG_TITLE_STRING, pick.title.c_str());
      // The dialog opens in the folder asked for, or the nearest one above it that exists (the frame dump's
      // default, Desktop/SC_CAPTURE, often doesn't). Windows' folder dialog takes only backslashes: given a
      // path with `/` (the engine writes them), SDL's modern dialog fails and its old fallback ignores it.
      std::string location = pick.location;
#if SCFA_PLATFORM_WINDOWS
      for (char& c : location) {
        if (c == '/') {
          c = '\\';
        }
      }
#endif
      while (!location.empty()) {
        SDL_PathInfo info{};
        if (SDL_GetPathInfo(location.c_str(), &info) && info.type == SDL_PATHTYPE_DIRECTORY) {
          break;
        }
        const std::size_t cut = location.find_last_of("/\\");
        location.resize(cut == std::string::npos ? 0u : cut);
      }
      if (!location.empty()) {
        (void)SDL_SetStringProperty(properties, SDL_PROP_FILE_DIALOG_LOCATION_STRING, location.c_str());
      }
      (void)SDL_SetBooleanProperty(properties, SDL_PROP_FILE_DIALOG_MANY_BOOLEAN, false);
      SDL_ShowFileDialogWithProperties(SDL_FILEDIALOG_OPENFOLDER, &OnFolderPicked, &pick, properties);
      SDL_DestroyProperties(properties);
    }

    // A test script's answer for the next pick (platform/sdl/TestInput.h), in place of the dialog.
    struct FolderPickAnswer
    {
      bool pending = false;
      bool chosen = false;
      std::string path;
    };
    std::mutex gFolderPickAnswerMutex;
    FolderPickAnswer gFolderPickAnswer;

    // The test script's answer, once: the path, or nothing for a cancel. No value: the dialog is to ask.
    std::optional<std::string> TakeTestAnswer(
      const char* const dialog
    )
    {
      std::lock_guard<std::mutex> lock(gFolderPickAnswerMutex);
      if (!gFolderPickAnswer.pending) {
        return std::nullopt;
      }
      gFolderPickAnswer.pending = false;
      const std::string path = gFolderPickAnswer.chosen ? gFolderPickAnswer.path : std::string();
      scfa::Logf("%s answered by the test script: %s", dialog, path.empty() ? "cancel" : path.c_str());
      return path;
    }

    // One file dialog in flight: SDL reads the filter until it answers.
    struct FilePick
    {
      std::string filterName;
      std::string extension;
      SDL_DialogFileFilter filter{};
      FileAnswered answered;
    };

    void SDLCALL OnFilePicked(
      void* const userdata,
      const char* const* const fileList,
      const int filter
    )
    {
      (void)filter;
      const std::unique_ptr<FilePick> pick(static_cast<FilePick*>(userdata));
      if (fileList == nullptr) {
        pick->answered(std::unexpected(std::string(SDL_GetError())));
      } else {
        pick->answered(std::string(fileList[0] != nullptr ? fileList[0] : ""));
      }
    }

    SDL_Window* gSplashWindow = nullptr;
    SDL_Renderer* gSplashRenderer = nullptr;
  } // namespace

  bool PickFile(
    const FileDialog dialog,
    const char* const utf8Name,
    const char* const utf8FilterName,
    const char* const extension,
    FileAnswered answered
  )
  {
    if (!gInitialized) {
      return false;
    }
    if (const auto file = TakeTestAnswer("File dialog"); file) {
      answered(*file);
      return true;
    }
    auto pick = std::make_unique<FilePick>();
    pick->filterName = utf8FilterName;
    pick->extension = extension;
    pick->filter = {pick->filterName.c_str(), pick->extension.c_str()};
    pick->answered = std::move(answered);
    const SDL_PropertiesID properties = SDL_CreateProperties();
    // Over the window the player pressed the button in, which waits for it: a click there doesn't hide the dialog.
    (void)SDL_SetPointerProperty(properties, SDL_PROP_FILE_DIALOG_WINDOW_POINTER, SDL_GetKeyboardFocus());
    const bool save = dialog == FileDialog::kSave;
    // An open on Android shows every file: phones name the types of files in many ways.
    if (save || !SCFA_PLATFORM_ANDROID) {
      (void)SDL_SetPointerProperty(properties, SDL_PROP_FILE_DIALOG_FILTERS_POINTER, &pick->filter);
      (void)SDL_SetNumberProperty(properties, SDL_PROP_FILE_DIALOG_NFILTERS_NUMBER, 1);
    }
    if (save) {
      const char* const documents = SDL_GetUserFolder(SDL_FOLDER_DOCUMENTS); // ends with a separator
      const std::string location = std::string(documents != nullptr ? documents : "") + utf8Name;
      (void)SDL_SetStringProperty(properties, SDL_PROP_FILE_DIALOG_LOCATION_STRING, location.c_str());
      sdl::NameNextSave(utf8Name);
    }
    SDL_ShowFileDialogWithProperties(
      save ? SDL_FILEDIALOG_SAVEFILE : SDL_FILEDIALOG_OPENFILE, &OnFilePicked, pick.release(), properties
    );
    SDL_DestroyProperties(properties);
    return true;
  }

  std::expected<std::string, std::string> ReadPickedFile(
    const std::string& file,
    const std::size_t most
  )
  {
    SDL_IOStream* const stream = SDL_IOFromFile(file.c_str(), "rb");
    if (stream == nullptr) {
      return std::unexpected(std::string(SDL_GetError()));
    }
    // By parts: a document from another app may not say its size.
    std::string text;
    std::vector<char> part(64 * 1024);
    while (const std::size_t got = SDL_ReadIO(stream, part.data(), part.size())) {
      text.append(part.data(), got);
      if (text.size() > most) {
        break;
      }
    }
    const bool whole = SDL_GetIOStatus(stream) == SDL_IO_STATUS_EOF;
    const std::string why = whole ? std::string() : std::string(SDL_GetError());
    (void)SDL_CloseIO(stream);
    if (text.size() > most) {
      return std::unexpected(std::string("the file is too large"));
    }
    if (!whole) {
      return std::unexpected("the file couldn't be read: " + why);
    }
    return text;
  }

  std::expected<void, std::string> WritePickedFile(
    const std::string& file,
    const std::string& text
  )
  {
    if (!SDL_SaveFile(file.c_str(), text.data(), text.size())) {
      return std::unexpected(std::string(SDL_GetError()));
    }
    return {};
  }

  bool PickFolder(
    const char* const utf8Title,
    std::string& utf8Path
  )
  {
    if (!gInitialized) {
      return false; // headless: no dialog, the path stays as it is
    }
    if (const auto folder = TakeTestAnswer("Folder picker"); folder) {
      if (folder->empty()) {
        return false;
      }
      utf8Path = *folder;
      return true;
    }
    FolderPick pick;
    pick.title = utf8Title != nullptr ? utf8Title : "";
    pick.location = utf8Path;
    if (SDL_IsMainThread()) {
      StartFolderPick(&pick);
      // The window system keeps running (the game's events wait in SDL's queue) until it answers.
      for (;;) {
        {
          std::lock_guard<std::mutex> lock(pick.mutex);
          if (pick.done) {
            break;
          }
        }
        SDL_PumpEvents();
        OnMessagesTaken();
        SDL_Delay(10);
      }
    } else {
      // The main thread opens it when it next reads events; this thread waits.
      if (!SDL_RunOnMainThread(&StartFolderPick, &pick, false)) {
        return false;
      }
      std::unique_lock<std::mutex> lock(pick.mutex);
      pick.answered.wait(lock, [&pick]() {
        return pick.done;
      });
    }
    std::lock_guard<std::mutex> lock(pick.mutex);
    if (!pick.chosen) {
      return false;
    }
    utf8Path = pick.path;
    return true;
  }

  bool SetClipboardText(
    const char* const utf8Text
  )
  {
    return gInitialized && utf8Text != nullptr && SDL_SetClipboardText(utf8Text);
  }

  std::string GetClipboardText()
  {
    if (!gInitialized || !SDL_HasClipboardText()) {
      return {};
    }
    char* const text = SDL_GetClipboardText();
    std::string result = text != nullptr ? text : "";
    SDL_free(text);
    return result;
  }

  bool ShowMessageBox(
    const Handle window,
    const char* const utf8Caption,
    const char* const utf8Text,
    const bool yesNo
  )
  {
    const char* const caption = utf8Caption != nullptr ? utf8Caption : "";
    const char* const text = utf8Text != nullptr ? utf8Text : "";
    if (test::IsActive()) {
      scfa::Logf("Message box '%s' answered by the test script (%s): %s", caption, yesNo ? "No" : "OK", text);
      return false;
    }
    SDL_MessageBoxButtonData buttons[2]{};
    int buttonCount = 0;
    if (yesNo) {
      buttons[buttonCount++] = {SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, "No"};
      buttons[buttonCount++] = {SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 1, "Yes"};
    } else {
      buttons[buttonCount++] = {
        SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT | SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 1, "OK"
      };
    }
    SDL_MessageBoxData data{};
    data.flags = SDL_MESSAGEBOX_INFORMATION;
    data.window = gInitialized ? AsWindow(window) : nullptr;
    data.title = caption;
    data.message = text;
    data.numbuttons = buttonCount;
    data.buttons = buttons;
    int chosen = 0;
    const bool shown = SDL_ShowMessageBox(&data, &chosen);
    // the box took messages in its own loop
    NoteEventsTaken();
    return shown && chosen == 1;
  }

  void sdl::AnswerNextFolderPick(
    const bool chosen,
    const char* const utf8Path
  )
  {
    std::lock_guard<std::mutex> lock(gFolderPickAnswerMutex);
    gFolderPickAnswer.pending = true;
    gFolderPickAnswer.chosen = chosen;
    gFolderPickAnswer.path = utf8Path != nullptr ? utf8Path : "";
  }

  bool GetSecondaryDisplayBounds(
    int* const x,
    int* const y,
    int* const width,
    int* const height
  )
  {
    const SDL_DisplayID primary = SDL_GetPrimaryDisplay();
    int count = 0;
    SDL_DisplayID* const displays = SDL_GetDisplays(&count);
    bool found = false;
    for (int index = 0; displays != nullptr && index < count && !found; ++index) {
      SDL_Rect bounds{};
      if (displays[index] != primary && SDL_GetDisplayBounds(displays[index], &bounds)) {
        *x = bounds.x;
        *y = bounds.y;
        *width = bounds.w;
        *height = bounds.h;
        found = true;
      }
    }
    SDL_free(displays);
    return found;
  }

  bool GetPrimaryUsableSize(
    int* const width,
    int* const height
  )
  {
    SDL_Rect bounds{};
    const SDL_DisplayID primary = SDL_GetPrimaryDisplay();
    if (primary == 0 || !SDL_GetDisplayUsableBounds(primary, &bounds) || bounds.w <= 0 || bounds.h <= 0) {
      return false;
    }
    *width = bounds.w;
    *height = bounds.h;
    return true;
  }

  bool GetDesktopSize(
    int* const width,
    int* const height
  )
  {
    const std::vector<DisplayInfo> displays = ListDisplays();
    if (displays.empty()) {
      return false;
    }
    int left = displays.front().x;
    int top = displays.front().y;
    int right = left;
    int bottom = top;
    for (const DisplayInfo& display : displays) {
      left = std::min(left, display.x);
      top = std::min(top, display.y);
      right = std::max(right, display.x + std::max(display.width, display.pixelWidth));
      bottom = std::max(bottom, display.y + std::max(display.height, display.pixelHeight));
    }
    *width = right - left;
    *height = bottom - top;
    return true;
  }

  std::vector<DisplayInfo> ListDisplays()
  {
    std::vector<DisplayInfo> result;
    if (!gInitialized) {
      return result;
    }
    const SDL_DisplayID primary = SDL_GetPrimaryDisplay();
    int count = 0;
    SDL_DisplayID* const displays = SDL_GetDisplays(&count);
    for (int index = 0; displays != nullptr && index < count; ++index) {
      DisplayInfo info;
      const char* const name = SDL_GetDisplayName(displays[index]);
      info.name = name != nullptr ? name : "";
      SDL_Rect bounds{};
      if (SDL_GetDisplayBounds(displays[index], &bounds)) {
        info.x = bounds.x;
        info.y = bounds.y;
        info.width = bounds.w;
        info.height = bounds.h;
      }
      if (const SDL_DisplayMode* const desktop = SDL_GetDesktopDisplayMode(displays[index])) {
        const float density = desktop->pixel_density > 0.0f ? desktop->pixel_density : 1.0f;
        info.pixelWidth = static_cast<int>(std::lround(static_cast<float>(desktop->w) * density));
        info.pixelHeight = static_cast<int>(std::lround(static_cast<float>(desktop->h) * density));
        info.modeWidth = desktop->w;
        info.modeHeight = desktop->h;
        info.refreshHz = static_cast<int>(std::lround(desktop->refresh_rate));
      } else {
        info.pixelWidth = info.modeWidth = info.width;
        info.pixelHeight = info.modeHeight = info.height;
      }
      if (!sdl::GetSettingsSize(displays[index], info.settingsWidth, info.settingsHeight)) {
        info.settingsWidth = info.pixelWidth;
        info.settingsHeight = info.pixelHeight;
      }
      info.primary = displays[index] == primary;
      result.push_back(std::move(info));
    }
    SDL_free(displays);
    return result;
  }

  namespace
  {
    // The SDL display numbered `number` (from 1); the primary display for 0 or a number past the last.
    [[nodiscard]] SDL_DisplayID DisplayIdOf(
      const int number
    )
    {
      int count = 0;
      SDL_DisplayID* const displays = SDL_GetDisplays(&count);
      SDL_DisplayID id = 0;
      if (displays != nullptr && number >= 1 && number <= count) {
        id = displays[number - 1];
      }
      SDL_free(displays);
      return id != 0 ? id : SDL_GetPrimaryDisplay();
    }

    [[nodiscard]] int NumberOfDisplay(
      const SDL_DisplayID id
    )
    {
      int count = 0;
      SDL_DisplayID* const displays = SDL_GetDisplays(&count);
      int number = 0;
      for (int index = 0; displays != nullptr && index < count; ++index) {
        if (displays[index] == id) {
          number = index + 1;
          break;
        }
      }
      SDL_free(displays);
      return number;
    }
  } // namespace

  int ResolveDisplay(
    const int number
  )
  {
    return gInitialized ? NumberOfDisplay(DisplayIdOf(number)) : 0;
  }

  int DisplayAtPoint(
    const int x,
    const int y
  )
  {
    if (!gInitialized) {
      return 0;
    }
    const SDL_Point point{x, y};
    const SDL_DisplayID id = SDL_GetDisplayForPoint(&point);
    return NumberOfDisplay(id != 0 ? id : SDL_GetPrimaryDisplay());
  }

  int DisplayOfWindow(
    const Handle window
  )
  {
    if (!gInitialized || window == nullptr) {
      return 0;
    }
    return NumberOfDisplay(SDL_GetDisplayForWindow(AsWindow(window)));
  }

  std::vector<DisplayMode> ListDisplayModes(
    const int number
  )
  {
    std::vector<DisplayMode> result;
    if (!gInitialized) {
      return result;
    }
    int count = 0;
    SDL_DisplayMode** const modes = SDL_GetFullscreenDisplayModes(DisplayIdOf(number), &count);
    for (int index = 0; modes != nullptr && index < count; ++index) {
      result.push_back(
        DisplayMode{modes[index]->w, modes[index]->h, static_cast<int>(std::lround(modes[index]->refresh_rate))}
      );
    }
    SDL_free(modes);
    return result;
  }

  void MoveToDisplay(
    const Handle window,
    const int number
  )
  {
    if (!gInitialized || window == nullptr || sdl::IsChild(AsWindow(window))) {
      return;
    }
    const SDL_DisplayID id = DisplayIdOf(number);
    if (id == 0 || SDL_GetDisplayForWindow(AsWindow(window)) == id) {
      return;
    }
    (void)SDL_SetWindowPosition(
      AsWindow(window),
      static_cast<int>(SDL_WINDOWPOS_CENTERED_DISPLAY(id)),
      static_cast<int>(SDL_WINDOWPOS_CENTERED_DISPLAY(id))
    );
    (void)SDL_SyncWindow(AsWindow(window));
    sdl::OnWindowRectChanged(AsWindow(window));
  }

  bool SetDesktopFullscreen(
    const Handle window
  )
  {
    if (!gInitialized || window == nullptr || sdl::IsChild(AsWindow(window))) {
      return false;
    }
    SDL_Window* const sdlWindow = AsWindow(window);
    // A null mode is SDL's borderless full screen at the desktop mode; it also gives back a mode of the game's own.
    if (!SDL_SetWindowFullscreenMode(sdlWindow, nullptr) || !SDL_SetWindowFullscreen(sdlWindow, true)) {
      scfa::Warnf("display: borderless full screen refused (%s)", SDL_GetError());
      return false;
    }
    (void)SDL_SyncWindow(sdlWindow);
    sdl::OnWindowRectChanged(sdlWindow);
    const bool holds = (SDL_GetWindowFlags(sdlWindow) & SDL_WINDOW_FULLSCREEN) != 0;
    int pixelWidth = 0;
    int pixelHeight = 0;
    (void)SDL_GetWindowSizeInPixels(sdlWindow, &pixelWidth, &pixelHeight);
    scfa::Logf(
      "display: borderless full screen on display %d, %dx%d%s",
      NumberOfDisplay(SDL_GetDisplayForWindow(sdlWindow)),
      pixelWidth,
      pixelHeight,
      holds ? "" : ", not taken"
    );
    return holds;
  }

  bool GetFullscreenArea(
    const Handle window,
    int& x,
    int& y,
    int& width,
    int& height
  )
  {
    if (!gInitialized || window == nullptr || sdl::IsChild(AsWindow(window))) {
      return false;
    }
    constexpr SDL_WindowFlags kShown = SDL_WINDOW_FULLSCREEN;
    constexpr SDL_WindowFlags kAll = kShown | SDL_WINDOW_MINIMIZED | SDL_WINDOW_HIDDEN;
    if (
      (SDL_GetWindowFlags(AsWindow(window)) & kAll) != kShown ||
      SDL_GetWindowFullscreenMode(AsWindow(window)) != nullptr
    ) {
      return false;
    }
    int area[4]{};
    sdl::OwnBounds(AsWindow(window), &area[0], &area[1], &area[2], &area[3]);
    if (area[2] <= 0 || area[3] <= 0) {
      return false;
    }
    x = area[0];
    y = area[1];
    width = area[2];
    height = area[3];
    return true;
  }

  void CoverDisplay(
    const Handle window
  )
  {
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;
    if (GetFullscreenArea(window, x, y, width, height)) {
      sdl::CoverDisplay(AsWindow(window));
    }
  }

  bool TakeScreenChange()
  {
    return std::exchange(gScreenChanged, false);
  }

  float DisplayScale(
    Handle const window
  )
  {
    if (!gInitialized) {
      return 1.0f;
    }
    const float scale = window != nullptr ? SDL_GetWindowDisplayScale(static_cast<SDL_Window*>(window))
                                          : SDL_GetDisplayContentScale(SDL_GetPrimaryDisplay());
    return scale > 0.0f ? scale : 1.0f;
  }

  bool ShowSplash(
    const char* const utf8PngPath,
    const int width,
    const int height
  )
  {
    HideSplash();
    if (!gInitialized || utf8PngPath == nullptr || width <= 0 || height <= 0) {
      return false;
    }
    SDL_Surface* const image = SDL_LoadPNG(utf8PngPath);
    if (image == nullptr) {
      return false;
    }
    gSplashWindow = SDL_CreateWindow(
      "", width, height, SDL_WINDOW_BORDERLESS | SDL_WINDOW_ALWAYS_ON_TOP | SDL_WINDOW_UTILITY | SDL_WINDOW_HIDDEN
    );
    if (gSplashWindow != nullptr) {
      (void)SDL_SetWindowPosition(gSplashWindow, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
      // Software, like the tool windows: no second graphics device next to the game's (#418).
      gSplashRenderer = SDL_CreateRenderer(gSplashWindow, SDL_SOFTWARE_RENDERER);
    }
    if (gSplashRenderer != nullptr) {
      SDL_Texture* const texture = SDL_CreateTextureFromSurface(gSplashRenderer, image);
      (void)SDL_ShowWindow(gSplashWindow);
      (void)SDL_RenderClear(gSplashRenderer);
      if (texture != nullptr) {
        (void)SDL_RenderTexture(gSplashRenderer, texture, nullptr, nullptr);
      }
      (void)SDL_RenderPresent(gSplashRenderer);
      SDL_DestroyTexture(texture);
    }
    SDL_DestroySurface(image);
    if (gSplashRenderer == nullptr) {
      HideSplash();
      return false;
    }
    return true;
  }

  void HideSplash()
  {
    if (gSplashRenderer != nullptr) {
      SDL_DestroyRenderer(gSplashRenderer);
      gSplashRenderer = nullptr;
    }
    if (gSplashWindow != nullptr) {
      SDL_DestroyWindow(gSplashWindow);
      gSplashWindow = nullptr;
    }
  }

  void SetTextInputArea(
    const Handle window,
    const int x,
    const int y,
    const int width,
    const int height
  )
  {
    if (!gInitialized || window == nullptr) {
      return;
    }
    SDL_Window* const sdlWindow = AsWindow(window);
    // The keyboard's window is the top-level one, also where a child of it shows the picture.
    PicturePoint first{x, y};
    PicturePoint last{x + width, y + height};
    if (const auto fit = PictureIn(sdlWindow); fit) {
      first = PictureToWindow(*fit, first.x, first.y);
      last = PictureToWindow(*fit, last.x, last.y);
    }
    const SDL_Rect area{
      sdl::PixelsToWindowUnits(sdlWindow, first.x),
      sdl::PixelsToWindowUnits(sdlWindow, first.y),
      sdl::PixelsToWindowUnits(sdlWindow, last.x - first.x),
      sdl::PixelsToWindowUnits(sdlWindow, last.y - first.y)
    };
    (void)SDL_SetTextInputArea(sdlWindow, &area, 0);
    if (!TypesOnScreenKeyboard()) {
      (void)SDL_StartTextInput(sdlWindow);
    }
  }

  void SetTyping(
    const Handle window,
    const bool typing,
    const bool picked
  )
  {
    if (!gInitialized || window == nullptr || !TypesOnScreenKeyboard()) {
      return;
    }
    SDL_Window* const sdlWindow = AsWindow(window);
    if (!typing) {
      if (SDL_TextInputActive(sdlWindow)) {
        (void)SDL_StopTextInput(sdlWindow);
      }
    } else if (picked) {
      (void)SDL_StartTextInput(sdlWindow);
    } else if (!SDL_TextInputActive(sdlWindow)) {
      // SDL shows the keyboard on the screen when text input starts, unless told otherwise.
      (void)SDL_SetHint(SDL_HINT_ENABLE_SCREEN_KEYBOARD, "0");
      (void)SDL_StartTextInput(sdlWindow);
      (void)SDL_ResetHint(SDL_HINT_ENABLE_SCREEN_KEYBOARD);
    }
  }
} // namespace platform::window
