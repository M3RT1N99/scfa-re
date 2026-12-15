// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
// Engine addition (issue #480): the sharing out of a finger's drag between a list and the page
// (src/platform/touch/ListDrag.h).

#include "platform/touch/ListDrag.h"

#include <gtest/gtest.h>

#include <algorithm>

namespace
{
  constexpr float kPixelsPerLine = 40;

  /// A list of `lines` lines that shows `shown`, as FAF's Grid answers.
  struct List
  {
    int lines;
    int shown;
    int top = 0;
    int calls = 0;

    [[nodiscard]] platform::touch::list_drag::Position Position() const
    {
      return {0, static_cast<float>(lines), static_cast<float>(top), static_cast<float>(top + shown)};
    }

    int ScrollBy(
      const int by
    )
    {
      ++calls;
      const int before = top;
      top = (std::max)(0, (std::min)(lines - shown, top + by));
      return top - before;
    }
  };

  float Drag(
    platform::touch::list_drag::ListDrag& drag,
    List& list,
    const float pixels
  )
  {
    return drag.Take(pixels, list.Position(), kPixelsPerLine, [&list](const int by) {
      return list.ScrollBy(by);
    });
  }
} // namespace

TEST(
  ListDrag,
  LessThanALineWaitsForTheNextMove
)
{
  platform::touch::list_drag::ListDrag drag;
  List list{10, 4, 3};
  EXPECT_EQ(Drag(drag, list, -30), 0.0f);
  EXPECT_EQ(list.top, 3);
  EXPECT_EQ(list.calls, 0);
  EXPECT_EQ(Drag(drag, list, -30), 0.0f);
  EXPECT_EQ(list.top, 4);
  // 20 are left over, which count for the next line.
  EXPECT_EQ(Drag(drag, list, -20), 0.0f);
  EXPECT_EQ(list.top, 5);
}

TEST(
  ListDrag,
  AFingerGoingDownBringsTheEarlierLines
)
{
  platform::touch::list_drag::ListDrag drag;
  List list{10, 4, 5};
  EXPECT_EQ(Drag(drag, list, 85), 0.0f);
  EXPECT_EQ(list.top, 3);
}

TEST(
  ListDrag,
  WhatTheListCannotTakeGoesToThePage
)
{
  platform::touch::list_drag::ListDrag drag;
  List list{10, 4, 5};
  // One line is left to go: 40 of the 100 pixels.
  EXPECT_EQ(Drag(drag, list, -100), -60.0f);
  EXPECT_EQ(list.top, 6);
}

TEST(
  ListDrag,
  AtItsEndAllOfItGoesToThePageAtOnce
)
{
  platform::touch::list_drag::ListDrag drag;
  List list{10, 4, 6};
  EXPECT_EQ(Drag(drag, list, -3), -3.0f);
  EXPECT_EQ(Drag(drag, list, -3), -3.0f);
  EXPECT_EQ(list.calls, 0);
  // Back the other way the list goes first.
  EXPECT_EQ(Drag(drag, list, 45), 0.0f);
  EXPECT_EQ(list.top, 5);
}

TEST(
  ListDrag,
  TheCarriedPartIsLostToNoDirection
)
{
  platform::touch::list_drag::ListDrag drag;
  List list{10, 4, 3};
  EXPECT_EQ(Drag(drag, list, -30), 0.0f);
  // 30 up and then 30 down come to nothing.
  EXPECT_EQ(Drag(drag, list, 30), 0.0f);
  EXPECT_EQ(list.top, 3);
  EXPECT_EQ(Drag(drag, list, -39), 0.0f);
  EXPECT_EQ(list.top, 3);
}

TEST(
  ListDrag,
  RoomForPartOfALineGoesToThePage
)
{
  // FAF's numbers need not be whole: two and a half lines to go, of a list that shows four.
  platform::touch::list_drag::ListDrag drag;
  int lastBy = 0;
  const auto towardsEnd = [&](const float pixels, const float room) {
    lastBy = 0;
    const platform::touch::list_drag::Position position{0, 10, 6 - room, 10 - room};
    return drag.Take(pixels, position, kPixelsPerLine, [&lastBy](const int by) {
      lastBy = by;
      return by;
    });
  };
  // Three and a half lines' worth: the whole lines there is room for, and the rest for the page.
  EXPECT_EQ(towardsEnd(-140, 2.5f), -60.0f);
  EXPECT_EQ(lastBy, 2);
  // By line, with what is less than a line carried, as long as there is room for one.
  EXPECT_EQ(towardsEnd(-50, 2.5f), 0.0f);
  EXPECT_EQ(lastBy, 1);
  EXPECT_EQ(towardsEnd(-35, 1.5f), 0.0f);
  EXPECT_EQ(lastBy, 1);
  // Less than a line of room: no line, and what is carried goes as well.
  EXPECT_EQ(towardsEnd(-20, 0.5f), -25.0f);
  EXPECT_EQ(lastBy, 0);
}

TEST(
  ListDrag,
  RoomForPartOfALineTowardsItsStart
)
{
  platform::touch::list_drag::ListDrag drag;
  const platform::touch::list_drag::Position position{0, 10, 0.5f, 4.5f};
  int asked = 0;
  const float rest = drag.Take(50, position, kPixelsPerLine, [&asked](int) {
    ++asked;
    return 0;
  });
  EXPECT_EQ(rest, 50.0f);
  EXPECT_EQ(asked, 0);
}

TEST(
  ListDrag,
  AListThatRefusesCountsAsAtItsEnd
)
{
  // A list's own idea of its end can differ from its numbers: lobby.lua's chat.
  platform::touch::list_drag::ListDrag drag;
  const platform::touch::list_drag::Position position{0, 10, 3, 7};
  const float rest = drag.Take(-80, position, kPixelsPerLine, [](int) {
    return 0;
  });
  EXPECT_EQ(rest, -80.0f);
}

TEST(
  ListDrag,
  AListThatTakesAPartLeavesTheRest
)
{
  platform::touch::list_drag::ListDrag drag;
  const platform::touch::list_drag::Position position{0, 10, 3, 7};
  const float rest = drag.Take(-120, position, kPixelsPerLine, [](int) {
    return 1;
  });
  EXPECT_EQ(rest, -80.0f);
}

TEST(
  WheelDrag,
  TurnsANotchForEachNotchOfTheWayAndCarriesTheRest
)
{
  platform::touch::list_drag::WheelDrag drag;
  EXPECT_EQ(drag.Take(25, 10), 2);
  EXPECT_EQ(drag.Take(4, 10), 0);
  EXPECT_EQ(drag.Take(1, 10), 1);
}

TEST(
  WheelDrag,
  AnUpwardDragTurnsTowardsTheUser
)
{
  platform::touch::list_drag::WheelDrag drag;
  EXPECT_EQ(drag.Take(-25, 10), -2);
  EXPECT_EQ(drag.Take(-5, 10), -1);
}

TEST(
  WheelDrag,
  ATurnBackSpendsWhatWasCarriedFirst
)
{
  platform::touch::list_drag::WheelDrag drag;
  EXPECT_EQ(drag.Take(8, 10), 0);
  EXPECT_EQ(drag.Take(-8, 10), 0);
  EXPECT_EQ(drag.Take(-9, 10), 0);
  EXPECT_EQ(drag.Take(-1, 10), -1);
}
