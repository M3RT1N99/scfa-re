// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
#pragma once

// Engine addition (issue #480): the touch controls' host in the window system (docs/TOUCH_CONTROLS.md). Where the
// system half takes SDL's own mouse from the fingers (WindowSdlPlatform.h's OnInit), the touch layer
// (src/moho/ui/TouchLayer.cpp) takes SDL's finger events before they are translated, and gives the engine what a mouse
// would: its moves, buttons and wheel, and the keys a mouse's player holds (Shift for queued orders). Tasks run on the
// main thread in the order they were given, each where its wake comes in SDL's queue: what was given before a task has
// been taken when it runs, and the input it gives comes next, ahead of what was given after it.

#include <cstdint>

#include "platform/touch/HostQueue.h"

namespace platform::window::touch
{
  using Task = platform::touch::host_queue::Task;

  // Any thread: runs `task` on the main thread in the queue's order. Nothing runs before SDL's events are there.
  void RunOnGameThread(Task task, std::uint64_t argument);
  // The same, in place of this task if it is still the last thing waiting, as Windows coalesces mouse moves.
  void RunNewestOnGameThread(Task task, std::uint64_t argument);
  // Runs `task` on the main thread once nothing else waits, after the frame's paint where it is given outside the
  // window's events (a frame's Lua). In place of this task if it still waits.
  void RunWhenIdle(Task task, std::uint64_t argument);

  // --- Input, on the main thread (in a task or the layer's handler) --------------------------------------------------
  // Positions are the window's pixels. A press of a button within the double-click time and distance of the last is a
  // double click (host_queue::DoubleClicks).

  enum Button : int
  {
    kButtonLeft = 0,
    kButtonRight = 1,
    kButtonMiddle = 2,
  };

  void MouseMove(int x, int y);
  // A mouse's button at x, y: the cursor moves there first.
  void MouseButton(int button, bool down, int x, int y);
  // A button as a finger gives it: its press is a finger's for the engine (PressFromFinger).
  void TouchButton(int button, bool down, int x, int y);
  // `delta` in WHEEL_DELTA units of 120 a notch, positive away from the user.
  void MouseWheel(int delta, int x, int y);
  // A key as Windows names it (VK_*) went down or up: Griff's Shift and Ctrl. A keyboard's keys and its text take
  // SDL's own way.
  void Key(unsigned virtualKey, bool down);

  // How many milliseconds a press of `button` at x, y would still make a double click with the press before it (0:
  // none, it would be a press of its own). Who wants two presses there, as a player who wants two single clicks, waits.
  [[nodiscard]] std::uint32_t DoubleClickWait(int button, int x, int y);
  // Where the host's cursor is, in the window's pixels.
  void CursorPos(int& x, int& y);

  // --- For the engine and the touch layer ----------------------------------------------------------------------------

  // Who gave the press the engine takes now: the system's mouse, as everywhere no host runs; the host for a mouse's
  // button (MouseButton), whose press after a finger's at its place may be a double click; or a finger (TouchButton),
  // whose press in build mode only puts the building's ghost (CUIWorldView::HandleEvent). Main thread.
  enum class Press
  {
    kSystem,
    kHost,
    kFinger,
  };
  [[nodiscard]] Press PressNow();

  // The touch layer's part: an SDL event (an SDL_Event*) before the engine translates it, true where the layer took it.
  // Set once the engine can take the layer's input. Main thread.
  using FingerHandler = bool (*)(const void* sdlEvent);
  void SetFingerHandler(FingerHandler handler);

  // WindowSdl.cpp: an SDL event (an SDL_Event*) before it is translated; true where the host or the layer took it, and
  // what they queued comes next. Main thread.
  [[nodiscard]] bool OnEvent(const void* sdlEvent);

  // --- The system's marks among SDL's finger events, from any thread (a phone's activity) ----------------------------
  // They come to the layer's handler in SDL's queue, as SDL user events of MarkType: `user.code` is the mark, and a
  // palm's `user.data1` the SDL finger.

  // All fingers of a move are in: SDL gives each finger's motion as an event of its own where the system gave them as
  // one, and the layer takes them together. Once one has come, every move is marked (MovesMarked).
  void MarkMoveDone();
  // The lift of this SDL finger that comes next was a palm's, which the system took back: no gesture's lift.
  void MarkPalm(std::uint64_t finger);
  constexpr int kMarkMoveDone = 0;
  constexpr int kMarkPalm = 1;
  [[nodiscard]] std::uint32_t MarkType();
  [[nodiscard]] bool MovesMarked();

  // Whether the window system gives the fingers to this host, as on a phone: elsewhere SDL makes its mouse of them, and
  // nothing of the touch layer runs.
  [[nodiscard]] bool TakesFingers();
  // A short buzz where the device can (a phone's vibration), for a finger's hold that became the right button.
  void Buzz();
  // The screen's short side in millimetres, by which the layer measures a finger; 0 where the system can't say.
  [[nodiscard]] float ScreenMillimetres();
} // namespace platform::window::touch
