// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

// Added in our engine implementation (issue #480): the menus' fingers on the main thread
// (docs/playing/TOUCH_CONTROLS.md "Fingers as a mouse"): what FAF's Lua declares for the fingers, which the touch layer
// reads (TouchLayer.cpp), and a list's share of a finger's drag.

namespace moho::touch::menus
{
  // Who hears that something is new for the fingers (a game's say, a list's answer): called on the main thread, in a
  // task of its own. Set once, before the first finger.
  void SetListener(void (*heard)());

  // Whether a game's fingers act as in the menus: each game's UI says so as it is made (Touch_SetFingers), as one shown
  // behind the menus wants. Outside a game the fingers are the menus' whatever this says. Any thread.
  [[nodiscard]] bool MenuFingers();
  // The session's UI factor (Touch_SetHud); 0: nothing has said yet. Any thread.
  [[nodiscard]] float HudFactor();

  // What list a finger that came down here would scroll: ListAnswer says, for the last finger that asked. kList: one
  // that says where it is, as FAF's do (ScrollList); kWheel: no such list, but what is there may take a wheel.
  void LookForList(int x, int y);
  constexpr int kNotKnownYet = 0;
  constexpr int kNoList = 1;
  constexpr int kList = 2;
  constexpr int kWheel = 3;
  [[nodiscard]] int ListAnswer();
  // This much of a finger's drag, in the picture's pixels positive downwards, for the last finger's list.
  void ScrollList(float drag);
  // The scroll ended at `velocity` picture pixels per second positive downwards (0 when paused/cancelled).
  void FlingList(float velocity);
  // Whether the last finger that came down stopped a list that was gliding: its tap clicks nothing. Main thread.
  [[nodiscard]] bool FingerStoppedList();

  // Whether a press here lands on a scroll bar itself, not on one of its arrows. Main thread.
  [[nodiscard]] bool OnScrollBar(float x, float y);

  // Whether `(x, y)` (in picture pixels) lies inside an open in-game dialog/panel whose touches should use menu
  // fingers (`PageInput`) rather than game fingers (`TouchInput`). Any thread.
  [[nodiscard]] bool InMenuBox(float x, float y);
} // namespace moho::touch::menus
