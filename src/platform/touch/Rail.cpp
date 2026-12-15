// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
// Engine addition (issue #480): the touch scheme Griff's rail (Rail.h).

#include "platform/touch/Rail.h"

#include <bit>

platform::touch::Rail::Button& platform::touch::Rail::ButtonOf(
  const int bit
)
{
  return mButtons[static_cast<std::size_t>(std::countr_zero(static_cast<unsigned>(bit)))];
}

const platform::touch::Rail::Button& platform::touch::Rail::ButtonOf(
  const int bit
) const
{
  return mButtons[static_cast<std::size_t>(std::countr_zero(static_cast<unsigned>(bit)))];
}

void platform::touch::Rail::Press(
  const int bit,
  const Millis time
)
{
  Button& button = ButtonOf(bit);
  button.held = true;
  button.pressedAt = time;
  button.litBefore = button.lit;
  button.lit = false;
  button.used = false;
}

void platform::touch::Rail::Release(
  const int bit,
  const Millis time,
  const bool stayed
)
{
  Button& button = ButtonOf(bit);
  if (!button.held) {
    return;
  }
  button.held = false;
  if (stayed && !button.used && time - button.pressedAt < kTapMilliseconds) {
    // A tap: it held nothing, so no moment after it counts.
    button.lit = !button.litBefore;
    button.upAt = kLongAgo;
  } else {
    button.lit = button.litBefore && !button.used;
    button.upAt = time;
  }
}

void platform::touch::Rail::Cancel(
  const int bit
)
{
  Button& button = ButtonOf(bit);
  if (!button.held) {
    return;
  }
  button.held = false;
  button.lit = button.litBefore && !button.used;
  button.upAt = kLongAgo;
}

int platform::touch::Rail::Counting(
  const Millis time
) const
{
  int bits = 0;
  for (int at = 0; at < kButtons; ++at) {
    const Button& button = mButtons[at];
    if (button.held || button.lit || time - button.upAt < kLiftMilliseconds) {
      bits |= 1 << at;
    }
  }
  return bits;
}

int platform::touch::Rail::Shown() const
{
  int bits = 0;
  for (int at = 0; at < kButtons; ++at) {
    if (mButtons[at].held || mButtons[at].lit) {
      bits |= 1 << at;
    }
  }
  return bits;
}

int platform::touch::Rail::Look(
  const int bit
) const
{
  const Button& button = ButtonOf(bit);
  return button.held ? kHeld : button.lit ? kLit : kIdle;
}

bool platform::touch::Rail::Held(
  const int bit
) const
{
  return ButtonOf(bit).held;
}

void platform::touch::Rail::Clear()
{
  mButtons = {};
}

void platform::touch::Rail::Used(
  const int bits
)
{
  for (int at = 0; at < kButtons; ++at) {
    if ((bits & 1 << at) == 0) {
      continue;
    }
    Button& button = mButtons[at];
    if (button.held) {
      button.used = true;
    }
    button.lit = false;
    button.upAt = kLongAgo;
  }
}
