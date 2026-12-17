// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2026 Draiget and contributors. Source-available; see LICENSE.
#pragma once

#include <algorithm>
#include <string_view>

namespace moho
{
  /**
   * Added in our engine implementation: the attack-move of FAF's orders panel for factories. FAF gives that script
   * order in the sim, whose Lua has none for a rally point (SimCallbacks.lua AttackMove leaves structures out). So
   * where every unit is a factory with a rally point, `issueRallyPoint` gets them and no script order goes out. Any
   * other selection gets the script order for all its units, as the original sends it.
   */
  template <typename TUnits, typename TIsRallyFactory, typename TIssueRallyPoint, typename TIssueScript>
  void RouteScriptOrder(
    const std::string_view taskName,
    const TUnits& units,
    TIsRallyFactory&& isRallyFactory,
    TIssueRallyPoint&& issueRallyPoint,
    TIssueScript&& issueScript
  )
  {
    if (taskName == "AttackMove" && !units.empty() && std::ranges::all_of(units, isRallyFactory)) {
      issueRallyPoint(units);
    } else {
      issueScript(units);
    }
  }
} // namespace moho
