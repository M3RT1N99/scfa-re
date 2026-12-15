// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
// Engine addition (issue #480): what a tap of the touch scheme Griff uses (src/moho/ui/GriffTap.h): the rail's buttons
// by what the tap turned out to be, FAF's reach for a unit beside it as the console's text, what the cross puts away,
// where a drag on FAF's UI presses nothing and how a rest's ring shows what its drag gives, and when the pointer leaves
// while Griff's Distribute orders holds the cursor.

#include <cstdlib>
#include <string>

#include "moho/ui/GriffTap.h"

#include <gtest/gtest.h>

namespace
{
  using moho::griff::tap::FloatText;
  using moho::griff::tap::Outcome;
  using moho::griff::tap::Used;

  constexpr int kBox = moho::griff::tap::kRailBox;
  constexpr int kPlus = moho::griff::tap::kRailQueue;

  /// As FAF's console reads a float (ParseFloatToken).
  float Read(
    const std::string& text
  )
  {
    return static_cast<float>(std::atof(text.c_str()));
  }

  /// A control of FAF's UI as the game walks it for a drag's press: its parent, and whether it is a Checkbox.
  struct Control
  {
    const Control* parent;
    bool checkbox;
  };

  bool PressesNothing(
    const Control* const control
  )
  {
    return moho::griff::tap::DragPressesNothing(control, [](const Control* const at) {
      return at->parent;
    }, [](const Control* const at) {
      return at->checkbox;
    });
  }
} // namespace

TEST(
  GriffTap,
  BoxTakingAUnitUsesAllThatCounted
)
{
  EXPECT_EQ(Used(kBox | kPlus, Outcome::kBoxToggled), kBox | kPlus);
  EXPECT_EQ(Used(kBox, Outcome::kBoxToggled), kBox);
}

TEST(
  GriffTap,
  BoxsTapOnNothingUsesNone
)
{
  // Nothing was clicked, and Box stays lit for the next try, with what else counted.
  EXPECT_EQ(Used(kBox | kPlus, Outcome::kBoxFoundNothing), 0);
  EXPECT_EQ(Used(kBox, Outcome::kBoxFoundNothing), 0);
}

TEST(
  GriffTap,
  WithBoxOnTheUiPutsPlusOutAndLeavesBoxLit
)
{
  // As without Box: a tap on FAF's UI, a command mode's or a rest's on a panel is the next action for Plus.
  EXPECT_EQ(Used(kBox | kPlus, Outcome::kOther), kPlus);
  EXPECT_EQ(Used(kBox, Outcome::kOther), 0);
}

TEST(
  GriffTap,
  WithoutBoxUsesAllThatCounted
)
{
  // The touch layer's own rule for a tap without Box, which the game's agrees with.
  EXPECT_EQ(Used(kPlus, Outcome::kOther), kPlus);
  EXPECT_EQ(Used(0, Outcome::kOther), 0);
}

TEST(
  GriffTap,
  GriffEscapePutsAwayTheDraftThenTheModeThenTheSelection
)
{
  // FAF's HandleEsc in its order, the draft first: one tap of the cross puts away one of them.
  using moho::griff::tap::Escape;
  using moho::griff::tap::EscapeFor;
  EXPECT_EQ(EscapeFor(true, true, true), Escape::kDropDraft);
  EXPECT_EQ(EscapeFor(true, false, false), Escape::kDropDraft);
  EXPECT_EQ(EscapeFor(false, true, true), Escape::kEndCommandMode);
  EXPECT_EQ(EscapeFor(false, true, false), Escape::kEndCommandMode);
  EXPECT_EQ(EscapeFor(false, false, true), Escape::kDeselect);
  // With none of them the cross does not show.
  EXPECT_EQ(EscapeFor(false, false, false), Escape::kNothing);
}

TEST(
  GriffTap,
  ADragPressesNothingWhereItsPressComesToACheckbox
)
{
  // The orders panel's grid of Checkboxes (orders.lua AddOrder), one a toggle with its ring over it, which takes hit
  // tests, and the construction panel's grid of FAF's buttons beside it.
  const Control root{nullptr, false};
  const Control orders{&root, false};
  const Control stop{&orders, true};
  const Control toggle{&orders, true};
  const Control ring{&toggle, false};
  const Control construction{&root, false};
  const Control queued{&construction, false};
  EXPECT_TRUE(PressesNothing(&stop));
  // The press on the ring goes on to the toggle, which acts on it.
  EXPECT_TRUE(PressesNothing(&ring));
  // A factory queue's item keeps its press, which its drag to reorder starts with; so does the panel between the
  // buttons.
  EXPECT_FALSE(PressesNothing(&queued));
  EXPECT_FALSE(PressesNothing(&orders));
  EXPECT_FALSE(PressesNothing(&root));
  // Where no control takes the press, a mouse's drag presses as ever.
  EXPECT_FALSE(PressesNothing(nullptr));
}

TEST(
  GriffTap,
  ARestsRingShowsWhatItsDragGives
)
{
  using moho::griff::tap::RestLook;
  using moho::griff::tap::RestLookOf;
  // On the ground for FAF's formation; elsewhere the left button's drag: a box, an armed mode's drag, a panel's.
  EXPECT_EQ(RestLookOf(false, false, true), RestLook::kFormation);
  EXPECT_EQ(RestLookOf(false, false, false), RestLook::kLeftDrag);
  // Nothing on a marked waypoint, and on a Checkbox of FAF's, whose press a drag leaves alone: its lift is the right
  // click.
  EXPECT_EQ(RestLookOf(false, true, false), RestLook::kNothing);
  EXPECT_EQ(RestLookOf(true, false, false), RestLook::kNothing);
  // griffmap.lua's rings by number: the move ping's, the alert ping's, the attack ping's.
  EXPECT_EQ(static_cast<int>(RestLook::kFormation), 1);
  EXPECT_EQ(static_cast<int>(RestLook::kLeftDrag), 2);
  EXPECT_EQ(static_cast<int>(RestLook::kNothing), 3);
}

TEST(
  GriffTap,
  ThePointersLeaveWaitsWhileDistributeOrdersHoldsTheCursor
)
{
  // The touch layer asks for the leave 300 ms after the last finger lifted, with the count of fingers that had come
  // down then.
  moho::griff::tap::Leave leave;
  EXPECT_TRUE(leave.Asked(3, 3, false, false));
  // A finger came since: the pointer is its own. Griff's clicks run: their end has it leave anew. Neither waits.
  EXPECT_FALSE(leave.Asked(3, 4, false, false));
  EXPECT_FALSE(leave.Asked(3, 3, true, false));
  EXPECT_FALSE(leave.Asked(3, 3, true, true));
  EXPECT_FALSE(leave.Freed(4, false));
  // The handle's lift that distributes: the frame came after the leave, which waits until Griff frees the cursor.
  EXPECT_FALSE(leave.Asked(5, 5, false, true));
  EXPECT_TRUE(leave.Freed(5, false));
  // Once: the next free has nothing that waits.
  EXPECT_FALSE(leave.Freed(5, false));
  // A finger that came while the leave waited keeps the pointer, as do Griff's clicks that run when it is freed.
  EXPECT_FALSE(leave.Asked(6, 6, false, true));
  EXPECT_FALSE(leave.Freed(7, false));
  EXPECT_FALSE(leave.Asked(8, 8, false, true));
  EXPECT_FALSE(leave.Freed(8, true));
  EXPECT_FALSE(leave.Freed(8, false));
  // Of two leaves asked while the cursor is held, the later counts: the fingers that came between have lifted again.
  EXPECT_FALSE(leave.Asked(9, 9, false, true));
  EXPECT_FALSE(leave.Asked(10, 10, false, true));
  EXPECT_TRUE(leave.Freed(10, false));
}

TEST(
  GriffTap,
  ReachIsReadBackAsTheSameFloat
)
{
  // FAF's reach for a unit beside a tap, 3.5 mm and 2 mm at 5 to 30 of the picture's pixels a mm, as the touch layer
  // works them out (a double's product, made a float): the console reads each back to the float it was, so that the
  // game knows its own value again and puts the player's back as it was. %g's six digits miss 37.0588226 (3.5 mm at
  // 10.588235), for one, and 96 % of these.
  EXPECT_EQ(Read(FloatText(37.0588226f)), 37.0588226f);
  int missed = 0;
  int tried = 0;
  for (int step = 0; step <= 10007; ++step) {
    // Densities as screens give them, no tidy decimals: 25 / 10007 a step.
    const double pixels = 5 + step * 25.0 / 10007;
    for (const double mm : {3.5, 2.0}) {
      const float reach = static_cast<float>(mm * pixels);
      ++tried;
      if (Read(FloatText(reach)) != reach) {
        ++missed;
      }
    }
  }
  EXPECT_EQ(tried, 20016);
  EXPECT_EQ(missed, 0);
  // And what FAF's options give a player, whole and fractional.
  for (const float player : {0.0f, 4.0f, 7.0f, 10.5f, 0.1f, 123.456f}) {
    EXPECT_EQ(Read(FloatText(player)), player);
  }
}
