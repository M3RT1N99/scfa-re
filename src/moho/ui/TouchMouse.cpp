// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
// Added in our engine implementation (issue #480): a finger's input for the engine (TouchMouse.h), what the touch
// layer gives as a mouse's. All of it comes to the main thread as tasks (src/platform/sdl/TouchSdl.h), as a tap has to
// (it looks at the controls there): so all of it stays in the order it was given, and the cursor moves on that thread
// alone.
//
// While Griff's own clicks run (the draft's tick's, the undo's), a finger's input does nothing: it would come between
// them in their mode, with their selection and Shift, or move the cursor they aim with. The touch layer holds a finger
// back once it knows of them (TouchInput), a moment after they began here; this is what it gave in that moment.

#include "moho/ui/TouchMouse.h"

#include <atomic>
#include <cstdint>

#include "moho/ui/GriffTap.h"
#include "moho/ui/TouchClicks.h"
#include "moho/ui/TouchMenus.h"
#include "moho/ui/TouchTaskPlaces.h"
#include "moho/ui/TouchWorldView.h"
#include "platform/sdl/TouchSdl.h"
#include "platform/touch/HeldTip.h"

// The window system's touch host (src/platform/sdl/TouchSdl.h).
namespace host = platform::window::touch;

namespace
{
  using moho::touch::task::Argument;
  using moho::touch::task::Coordinate;
  using moho::touch::task::Places;

  void MoveMouse(
    const Argument place
  )
  {
    if (moho::touch::clicks::GriffClicking()) {
      return;
    }
    host::MouseMove(Coordinate(place, 0), Coordinate(place, 1));
  }

  void PressMouseButton(
    const Argument press
  )
  {
    if (moho::touch::clicks::GriffClicking()) {
      return;
    }
    host::MouseButton(Coordinate(press, 2), Coordinate(press, 3) != 0, Coordinate(press, 0), Coordinate(press, 1));
  }

  /// A hover tip that a finger held on the screen, which keeps the pointer where it is until the next finger, and whose
  /// reading clicks nothing (on the game's thread).
  platform::touch::HeldTip gTip;

  void PressTouchButton(
    const Argument press
  )
  {
    if (moho::touch::clicks::GriffClicking()) {
      return;
    }
    const int button = Coordinate(press, 2);
    const bool down = Coordinate(press, 3) != 0;
    if (button != host::kButtonRight || gTip.RightButtonGoes(down)) {
      host::TouchButton(button, down, Coordinate(press, 0), Coordinate(press, 1));
    }
  }

  void PressRested(
    const Argument place
  )
  {
    if (moho::touch::clicks::GriffClicking()) {
      return;
    }
    if (gTip.RestPresses()) {
      host::TouchButton(host::kButtonRight, true, Coordinate(place, 0), Coordinate(place, 1));
    }
  }

  void TurnWheel(
    const Argument turn
  )
  {
    if (moho::touch::clicks::GriffClicking()) {
      return;
    }
    host::MouseWheel(moho::touch::task::SignedCoordinate(turn, 2), Coordinate(turn, 0), Coordinate(turn, 1));
  }

  /// On the game's thread, which knows what is under the finger and the ghost: a tap on the UI is the UI's, and a ghost
  /// under the UI is not there to be tapped. A mouse's click places the building, and a finger's only puts the ghost.
  void TapNearGhost(
    const Argument places
  )
  {
    if (moho::touch::clicks::GriffClicking()) {
      return;
    }
    const int fingerX = Coordinate(places, 0);
    const int fingerY = Coordinate(places, 1);
    const int ghostX = Coordinate(places, 2);
    const int ghostY = Coordinate(places, 3);
    if (
      moho::UI_WorldViewAt(static_cast<float>(fingerX), static_cast<float>(fingerY)) &&
      moho::UI_WorldViewAt(static_cast<float>(ghostX), static_cast<float>(ghostY))
    ) {
      host::MouseButton(host::kButtonLeft, true, ghostX, ghostY);
      host::MouseButton(host::kButtonLeft, false, ghostX, ghostY);
    } else {
      host::TouchButton(host::kButtonLeft, true, fingerX, fingerY);
      host::TouchButton(host::kButtonLeft, false, fingerX, fingerY);
    }
  }

  void CancelLine(
    Argument
  )
  {
    moho::UI_CancelBuildDrag();
  }

  /// Press and release in one task, so that they stay together.
  void ClickNear(
    const Argument places,
    const int button
  )
  {
    if (moho::touch::clicks::GriffClicking()) {
      return;
    }
    moho::touch::clicks::ClickNear(
      static_cast<float>(Coordinate(places, 0)),
      static_cast<float>(Coordinate(places, 1)),
      static_cast<float>(Coordinate(places, 2)),
      static_cast<float>(Coordinate(places, 3)),
      button
    );
  }

  void Tap(
    const Argument places
  )
  {
    ClickNear(places, host::kButtonLeft);
  }

  void MenuTap(
    const Argument places
  )
  {
    if (!moho::touch::menus::FingerStoppedList()) {
      ClickNear(places, host::kButtonLeft);
    }
  }

  void RightClickNear(
    const Argument places
  )
  {
    if (!gTip.ReadsTip() && !moho::touch::menus::FingerStoppedList()) {
      ClickNear(places, host::kButtonRight);
    }
  }

  /// On the game's thread: a finger's press that starts a drag goes where a tap's click would. Where a tap would click
  /// nothing, a window's title, it stays where it landed: the title takes a drag.
  void PressNear(
    const Argument places
  )
  {
    if (moho::touch::clicks::GriffClicking()) {
      return;
    }
    float targetX = 0;
    float targetY = 0;
    const float x = static_cast<float>(Coordinate(places, 0));
    const float y = static_cast<float>(Coordinate(places, 1));
    if (
      moho::touch::menus::OnScrollBar(x, y) ||
      !moho::UI_TapTarget(
        x, y, static_cast<float>(Coordinate(places, 2)), static_cast<float>(Coordinate(places, 3)), &targetX, &targetY
      )
    ) {
      targetX = x;
      targetY = y;
    }
    host::TouchButton(host::kButtonLeft, true, static_cast<int>(targetX), static_cast<int>(targetY));
  }

  /// Off every control, where the pointer goes when no finger is on the glass.
  constexpr int kPointerAway = -1000;

  /// How many fingers have come down: a leave that was given before the last of them has come too late.
  std::atomic<Argument> gFingersDown{0};

  /// Whether the pointer's leave comes, and the one that waits while Griff holds the cursor (on the game's thread).
  moho::griff::tap::Leave gLeave;

  /// The pointer leaves what it is over, as a mouse that leaves the window does, so that rollovers and tooltips go. A
  /// building's ghost follows the pointer over the world, and stays with it.
  void LeaveNow()
  {
    int x = 0;
    int y = 0;
    host::CursorPos(x, y);
    if (!moho::UI_GhostWaitsAt(static_cast<float>(x), static_cast<float>(y))) {
      host::MouseMove(kPointerAway, kPointerAway);
    }
  }

  /// On the game's thread, unless a finger has come since: whether the pointer leaves. It stays with the cursor Griff's
  /// own clicks aim with while they run, which a finger lifted before they began would take away.
  [[nodiscard]] bool LeaveAsked(
    const Argument fingersDownThen
  )
  {
    return gLeave.Asked(
      fingersDownThen,
      gFingersDown.load(),
      moho::touch::clicks::GriffClicking(),
      moho::touch::clicks::GriffHoldsCursor()
    );
  }

  void PointerLeave(
    const Argument fingersDownThen
  )
  {
    if (LeaveAsked(fingersDownThen)) {
      LeaveNow();
    }
  }

  /// When the last finger lifted, for the leave that its lift asked for.
  std::atomic<platform::touch::Millis> gLiftedAt{0};

  /// The leave the last finger's lift asked for (PointerLeave), which a tip the finger held keeps back.
  void PointerLeaveAfterLift(
    const Argument fingersDownThen
  )
  {
    if (LeaveAsked(fingersDownThen) && !gTip.KeepsPointer(gLiftedAt.load())) {
      LeaveNow();
    }
  }

  /// A finger came: the pointer that stayed for a tip leaves first, ahead of what the finger sends. Griff's own clicks
  /// move it themselves.
  void LetTipGo(
    const Argument /*unused*/
  )
  {
    if (gTip.FingerCame() && !moho::touch::clicks::GriffClicking()) {
      LeaveNow();
    }
  }
} // namespace

void moho::touch::clicks::CursorFreed()
{
  if (gLeave.Freed(gFingersDown.load(), moho::touch::clicks::GriffClicking())) {
    LeaveNow();
  }
}

/// On the game's thread, which knows the controls around the place.
void moho::touch::clicks::ClickNear(
  const float x,
  const float y,
  const float reach,
  const float smallSide,
  const int button
)
{
  float targetX = 0;
  float targetY = 0;
  if (moho::UI_TapTarget(x, y, reach, smallSide, &targetX, &targetY)) {
    host::TouchButton(button, true, static_cast<int>(targetX), static_cast<int>(targetY));
    host::TouchButton(button, false, static_cast<int>(targetX), static_cast<int>(targetY));
  }
}

void moho::touch::mouse::MouseMove(
  const int x,
  const int y
)
{
  host::RunNewestOnGameThread(&MoveMouse, Places(x, y));
}

void moho::touch::mouse::MouseButton(
  const int button,
  const bool down,
  const int x,
  const int y
)
{
  host::RunOnGameThread(&PressMouseButton, Places(x, y, button, down ? 1 : 0));
}

void moho::touch::mouse::TouchButton(
  const int button,
  const bool down,
  const int x,
  const int y
)
{
  host::RunOnGameThread(&PressTouchButton, Places(x, y, button, down ? 1 : 0));
}

void moho::touch::mouse::RestPress(
  const int x,
  const int y
)
{
  host::RunOnGameThread(&PressRested, Places(x, y));
}

void moho::touch::mouse::MouseWheel(
  const int delta,
  const int x,
  const int y
)
{
  host::RunOnGameThread(&TurnWheel, Places(x, y, delta));
}

bool moho::touch::mouse::PlacingBuilding()
{
  return moho::UI_PlacingBuilding();
}

void moho::touch::mouse::TapNearGhost(
  const int fingerX,
  const int fingerY,
  const int ghostX,
  const int ghostY
)
{
  host::RunOnGameThread(&::TapNearGhost, Places(fingerX, fingerY, ghostX, ghostY));
}

void moho::touch::mouse::CancelLine()
{
  host::RunOnGameThread(&::CancelLine, 0);
}

void moho::touch::mouse::Tap(
  const int x,
  const int y,
  const int reach,
  const int smallSide
)
{
  host::RunOnGameThread(&::Tap, Places(x, y, reach, smallSide));
}

void moho::touch::mouse::MenuTap(
  const int x,
  const int y,
  const int reach,
  const int smallSide
)
{
  host::RunOnGameThread(&::MenuTap, Places(x, y, reach, smallSide));
}

void moho::touch::mouse::PressNear(
  const int x,
  const int y,
  const int reach,
  const int smallSide
)
{
  host::RunOnGameThread(&::PressNear, Places(x, y, reach, smallSide));
}

void moho::touch::mouse::RightClickNear(
  const int x,
  const int y,
  const int reach,
  const int smallSide
)
{
  host::RunOnGameThread(&::RightClickNear, Places(x, y, reach, smallSide));
}

void moho::touch::mouse::PointerLeave()
{
  host::RunOnGameThread(&::PointerLeave, gFingersDown.load());
}

void moho::touch::mouse::PointerLeaveAfterLift(
  const platform::touch::Millis lift
)
{
  gLiftedAt.store(lift);
  host::RunOnGameThread(&::PointerLeaveAfterLift, gFingersDown.load());
}

void moho::touch::mouse::PointerStay()
{
  gFingersDown.fetch_add(1);
  host::RunOnGameThread(&::LetTipGo, 0);
}

void moho::touch::mouse::TipShown(
  const bool shown,
  const bool rightClicks,
  const platform::touch::Millis time
)
{
  if (gTip.Shown(shown, rightClicks, time) && !moho::touch::clicks::GriffClicking()) {
    LeaveNow();
  }
}

bool moho::touch::mouse::RestReadsTip()
{
  return gTip.ReadsTip();
}
