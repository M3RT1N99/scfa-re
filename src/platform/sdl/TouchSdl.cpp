// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
// Engine addition (issue #480): the touch controls' host in the window system (TouchSdl.h). Its tasks wait in a
// host_queue::Queue, one wake each in SDL's queue; the input they give goes into the window system's own queue
// (QueueEvent), which PollEvent empties before SDL's next event.

#include "platform/sdl/TouchSdl.h"

#include <SDL3/SDL.h>

#include <Windows.h>

#include <atomic>

#include "gpg/core/utils/Logging.h"
#include "platform/Window.h"
#include "platform/sdl/WindowSdlPlatform.h"

namespace
{
  using platform::window::Event;
  using platform::window::EventType;
  namespace touch = platform::window::touch;

  platform::touch::host_queue::Queue gQueue;
  touch::FingerHandler gFingerHandler = nullptr;

  // The input the host gives, on the main thread.
  platform::touch::host_queue::DoubleClicks gDoubleClicks;
  SDL_Window* gWindow = nullptr;               // the window of the fingers, where the host's input goes
  std::uint32_t gButtonsDown = 0;              // platform::window::ButtonsDown of the buttons the host holds
  std::uint32_t gModifiers = 0;                // platform::window::Modifier of the keys the host holds
  touch::Press gPress = touch::Press::kSystem; // who gave the press the engine takes next
  int gCursorX = 0;
  int gCursorY = 0;

  // The type of the host's wakes in SDL's queue.
  [[nodiscard]] Uint32 WakeType()
  {
    static const Uint32 type = SDL_RegisterEvents(1);
    return type;
  }

  // A wake in SDL's queue for the task just given; false while SDL's events are not there.
  [[nodiscard]] bool Wake()
  {
    const Uint32 type = WakeType();
    if (type == 0) {
      return false;
    }
    SDL_Event event;
    SDL_zero(event);
    event.type = type;
    return SDL_PushEvent(&event);
  }

  // The system marks its moves (touch::MarkMoveDone). Any thread.
  std::atomic<bool> gMovesMarked{false};

  // A mark of the system's into SDL's queue, behind SDL's events of the same touch event; false where SDL's events are
  // not there.
  bool PushMark(
    const int mark,
    const std::uint64_t finger
  )
  {
    const Uint32 type = touch::MarkType();
    if (type == 0) {
      return false;
    }
    SDL_Event event;
    SDL_zero(event);
    event.type = type;
    event.user.code = mark;
    event.user.data1 = reinterpret_cast<void*>(static_cast<std::uintptr_t>(finger));
    return SDL_PushEvent(&event);
  }

  // The keys a keyboard holds and the host's, as the engine's events name them.
  [[nodiscard]] std::uint32_t Modifiers()
  {
    const SDL_Keymod keyboard = SDL_GetModState();
    std::uint32_t modifiers = gModifiers;
    if ((keyboard & SDL_KMOD_SHIFT) != 0) {
      modifiers |= platform::window::kModifierShift;
    }
    if ((keyboard & SDL_KMOD_CTRL) != 0) {
      modifiers |= platform::window::kModifierControl;
    }
    if ((keyboard & SDL_KMOD_ALT) != 0) {
      modifiers |= platform::window::kModifierAlt;
    }
    if ((keyboard & SDL_KMOD_GUI) != 0) {
      modifiers |= platform::window::kModifierMeta;
    }
    return modifiers;
  }

  // To the engine, next.
  void Deliver(
    Event event
  )
  {
    event.window = gWindow;
    event.modifiers = Modifiers();
    platform::window::sdl::QueueEvent(event);
  }

  [[nodiscard]] int EngineButton(
    const int button
  )
  {
    switch (button) {
    case touch::kButtonRight:
      return platform::window::kButtonRight;
    case touch::kButtonMiddle:
      return platform::window::kButtonMiddle;
    default:
      return platform::window::kButtonLeft;
    }
  }

  [[nodiscard]] std::uint32_t DownBit(
    const int button
  )
  {
    switch (button) {
    case touch::kButtonRight:
      return platform::window::kRightDown;
    case touch::kButtonMiddle:
      return platform::window::kMiddleDown;
    default:
      return platform::window::kLeftDown;
    }
  }

  // The virtual key of a button, which the engine's key state holds while it is down (GetKeyState).
  [[nodiscard]] int ButtonKey(
    const int button
  )
  {
    switch (button) {
    case touch::kButtonRight:
      return VK_RBUTTON;
    case touch::kButtonMiddle:
      return VK_MBUTTON;
    default:
      return VK_LBUTTON;
    }
  }

  void GiveButton(
    const int button,
    const bool down,
    const int x,
    const int y,
    const bool finger
  )
  {
    if (x != gCursorX || y != gCursorY) {
      touch::MouseMove(x, y);
    }
    Event event;
    event.type = down ? EventType::MouseDown : EventType::MouseUp;
    event.button = EngineButton(button);
    event.x = x;
    event.y = y;
    if (down) {
      event.clicks = gDoubleClicks.Press(button, x, y, static_cast<std::uint32_t>(SDL_GetTicks()));
      gButtonsDown |= DownBit(button);
      gPress = finger ? touch::Press::kFinger : touch::Press::kHost;
    } else {
      gButtonsDown &= ~DownBit(button);
    }
    platform::window::sdl::OnKey(ButtonKey(button), down);
    event.buttonsDown = gButtonsDown;
    Deliver(event);
  }

  // The modifier a key holds, as the engine's events name them (0: none).
  [[nodiscard]] std::uint32_t ModifierOf(
    const unsigned virtualKey
  )
  {
    switch (virtualKey) {
    case VK_SHIFT:
      return platform::window::kModifierShift;
    case VK_CONTROL:
      return platform::window::kModifierControl;
    case VK_MENU:
      return platform::window::kModifierAlt;
    default:
      return 0;
    }
  }

  // The key of the left side for a modifier, which the engine's key state has beside it, as a keyboard's gives it.
  [[nodiscard]] unsigned SidedKeyOf(
    const unsigned virtualKey
  )
  {
    switch (virtualKey) {
    case VK_SHIFT:
      return VK_LSHIFT;
    case VK_CONTROL:
      return VK_LCONTROL;
    case VK_MENU:
      return VK_LMENU;
    default:
      return 0;
    }
  }
} // namespace

namespace platform::window::touch
{
  void RunOnGameThread(
    const Task task,
    const std::uint64_t argument
  )
  {
    if (!gQueue.Push(task, argument, &Wake)) {
      gpg::Warnf("Touch: a task was given before SDL's events, and is dropped");
    }
  }

  void RunNewestOnGameThread(
    const Task task,
    const std::uint64_t argument
  )
  {
    if (!gQueue.PushNewest(task, argument, &Wake)) {
      gpg::Warnf("Touch: a task was given before SDL's events, and is dropped");
    }
  }

  void RunWhenIdle(
    const Task task,
    const std::uint64_t argument
  )
  {
    if (!gQueue.PushIdle(task, argument, &Wake)) {
      gpg::Warnf("Touch: an idle task was given before SDL's events, and is dropped");
    }
  }

  void MouseMove(
    const int x,
    const int y
  )
  {
    gCursorX = x;
    gCursorY = y;
    platform::window::sdl::QueueFingerMove(gWindow, x, y, gButtonsDown, Modifiers());
  }

  void MouseButton(
    const int button,
    const bool down,
    const int x,
    const int y
  )
  {
    GiveButton(button, down, x, y, false);
  }

  void TouchButton(
    const int button,
    const bool down,
    const int x,
    const int y
  )
  {
    GiveButton(button, down, x, y, true);
  }

  void MouseWheel(
    const int delta,
    const int x,
    const int y
  )
  {
    if (x != gCursorX || y != gCursorY) {
      MouseMove(x, y);
    }
    Event event;
    event.type = EventType::MouseWheel;
    event.wheel = static_cast<float>(delta) / 120.0f;
    event.x = x;
    event.y = y;
    event.buttonsDown = gButtonsDown;
    Deliver(event);
  }

  void Key(
    const unsigned virtualKey,
    const bool down
  )
  {
    if (const unsigned sided = SidedKeyOf(virtualKey); sided != 0) {
      platform::window::sdl::OnKey(static_cast<int>(sided), down);
    }
    platform::window::sdl::OnKey(static_cast<int>(virtualKey), down);
    if (const std::uint32_t modifier = ModifierOf(virtualKey); modifier != 0) {
      gModifiers = down ? gModifiers | modifier : gModifiers & ~modifier;
    }
    Event event;
    event.type = down ? EventType::KeyDown : EventType::KeyUp;
    event.virtualKey = static_cast<int>(virtualKey);
    Deliver(event);
  }

  std::uint32_t DoubleClickWait(
    const int button,
    const int x,
    const int y
  )
  {
    return gDoubleClicks.Wait(button, x, y, static_cast<std::uint32_t>(SDL_GetTicks()));
  }

  void CursorPos(
    int& x,
    int& y
  )
  {
    x = gCursorX;
    y = gCursorY;
  }

  Press PressNow()
  {
    return gPress;
  }

  void SetFingerHandler(
    const FingerHandler handler
  )
  {
    gFingerHandler = handler;
  }

  bool OnEvent(
    const void* const sdlEvent
  )
  {
    const SDL_Event& event = *static_cast<const SDL_Event*>(sdlEvent);
    if (event.type == WakeType()) {
      platform::touch::host_queue::Entry entry;
      if (gQueue.Take(entry, &Wake)) {
        entry.task(entry.argument);
      }
      return true;
    }
    if (event.type >= SDL_EVENT_FINGER_DOWN && event.type <= SDL_EVENT_FINGER_CANCELED) {
      gWindow = SDL_GetWindowFromID(event.tfinger.windowID);
    } else if (event.type >= SDL_EVENT_WINDOW_FIRST && event.type <= SDL_EVENT_WINDOW_LAST && gWindow == nullptr) {
      gWindow = SDL_GetWindowFromID(event.window.windowID);
    }
    if (gFingerHandler != nullptr && gFingerHandler(&event)) {
      return true;
    }
    if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN) {
      gPress = Press::kSystem; // a mouse's own, which SDL translates
    }
    return false;
  }

  void MarkMoveDone()
  {
    if (PushMark(kMarkMoveDone, 0)) {
      gMovesMarked.store(true, std::memory_order_relaxed);
    }
  }

  void MarkPalm(
    const std::uint64_t finger
  )
  {
    (void)PushMark(kMarkPalm, finger);
  }

  std::uint32_t MarkType()
  {
    static const Uint32 type = SDL_RegisterEvents(1);
    return type;
  }

  bool MovesMarked()
  {
    return gMovesMarked.load(std::memory_order_relaxed);
  }

  bool TakesFingers()
  {
    return platform::window::sdl::TouchHosted();
  }

  void Buzz()
  {
    platform::window::sdl::Buzz();
  }

  float ScreenMillimetres()
  {
    return platform::window::sdl::ScreenMillimetres();
  }
} // namespace platform::window::touch
