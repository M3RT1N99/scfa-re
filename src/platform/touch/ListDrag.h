// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
#pragma once

// Engine addition (issue #480): a finger that scrolls in a menu moves the list under it (docs/TOUCH_CONTROLS.md,
// "Menus"): a list that says where it is, as FAF's do, one to one on the glass by whole lines, and one that only a
// wheel scrolls, as the launcher's, by the wheel's notches; the rest of either is carried. The lists come by way of
// src/moho/ui/TouchMenus.cpp.

namespace platform::touch::list_drag
{
  /// What FAF's GetScrollValues says of a list: all of it in lines, and the lines it shows.
  struct Position
  {
    float rangeMin;
    float rangeMax;
    float visibleMin;
    float visibleMax;

    /// Lines to go towards the list's start.
    [[nodiscard]] float RoomUp() const
    {
      return visibleMin - rangeMin;
    }

    /// Lines to go towards the list's end.
    [[nodiscard]] float RoomDown() const
    {
      return rangeMax - visibleMax;
    }
  };

  /// One finger's drag on one list.
  class ListDrag
  {
  public:
    /**
     * `drag`: pixels the finger went, positive downwards, which brings the list's earlier lines. `scrollBy` moves the
     * list by a number of lines, positive towards its end, and says how many it really went. What comes back is what
     * the list could not take: at its end all of it, and otherwise nothing, as what is less than a line waits for the
     * next move.
     */
    template <typename ScrollBy>
    [[nodiscard]] float Take(
      const float drag,
      const Position& list,
      const float pixelsPerLine,
      ScrollBy&& scrollBy
    )
    {
      mCarried += drag;
      const bool towardsEnd = mCarried < 0;
      const float room = towardsEnd ? list.RoomDown() : list.RoomUp();
      const int wanted = static_cast<int>(-mCarried / pixelsPerLine);
      int lines = wanted;
      if (lines > 0 && static_cast<float>(lines) > room) {
        lines = room > 0 ? static_cast<int>(room) : 0;
      } else if (lines < 0 && static_cast<float>(-lines) > room) {
        lines = room > 0 ? -static_cast<int>(room) : 0;
      }
      const int moved = lines != 0 ? scrollBy(lines) : 0;
      mCarried += static_cast<float>(moved) * pixelsPerLine;
      if (moved != wanted || room < 1) {
        const float rest = mCarried;
        mCarried = 0;
        return rest;
      }
      return 0;
    }

  private:
    float mCarried = 0;
  };

  /// One finger's drag on a list that only a wheel scrolls: how far the list goes for a notch is the list's own, so the
  /// finger turns the wheel a notch for each `notch` pixels it goes.
  class WheelDrag
  {
  public:
    /// `drag` as ListDrag::Take's. What comes back is the notches to turn, positive away from the user, which brings
    /// the list's earlier lines as a downward drag does; what is less than a notch waits for the next move.
    [[nodiscard]] int Take(
      const float drag,
      const float notch
    )
    {
      mCarried += drag;
      const int notches = static_cast<int>(mCarried / notch);
      mCarried -= static_cast<float>(notches) * notch;
      return notches;
    }

  private:
    float mCarried = 0;
  };
} // namespace platform::touch::list_drag
