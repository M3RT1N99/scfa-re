// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

namespace LuaPlus
{
  class LuaState;
}

namespace moho
{
  /**
   * Added in our engine implementation (UI scaling and DPI, issues #455 and #409): the scale of the display the game's
   * main window is on; 1 in full screen below the display's resolution, whose picture is scaled already.
   */
  [[nodiscard]] float UI_GetDisplayScale();

  /** Added in our engine implementation: called once per UI frame. */
  void UI_NoteDisplayScale(LuaPlus::LuaState* state);
} // namespace moho
