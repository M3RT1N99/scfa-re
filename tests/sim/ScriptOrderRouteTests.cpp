// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2026 Draiget and contributors. Source-available; see LICENSE.
// Who gets which order from a script order's click (RouteScriptOrder), as IssueScriptCommandForDrag sends them.

#include <string_view>
#include <vector>
#include <gtest/gtest.h>

#include "moho/sim/ScriptOrderRoute.h"

namespace
{
  enum class EUnit
  {
    Factory,
    Tank,
    Generator,
  };

  enum class EOrder
  {
    RallyPoint,
    Script,
  };

  struct Sent
  {
    EOrder mOrder;
    std::vector<EUnit> mUnits;

    bool operator==(const Sent&) const = default;
  };

  std::vector<Sent> Click(
    const std::string_view taskName,
    const std::vector<EUnit>& selection
  )
  {
    std::vector<Sent> sent;
    const auto isRallyFactory = [](const EUnit unit) {
      return unit == EUnit::Factory;
    };
    const auto issueRallyPoint = [&](const std::vector<EUnit>& units) {
      sent.push_back({EOrder::RallyPoint, units});
    };
    const auto issueScript = [&](const std::vector<EUnit>& units) {
      sent.push_back({EOrder::Script, units});
    };
    moho::RouteScriptOrder(taskName, selection, isRallyFactory, issueRallyPoint, issueScript);
    return sent;
  }

  TEST(
    ScriptOrderRoute,
    AnAttackMoveOfFactoriesAloneIsTheirRallyPointAndNoScriptOrder
  )
  {
    for (const std::vector<EUnit>& factories :
         {std::vector{EUnit::Factory}, std::vector{EUnit::Factory, EUnit::Factory}}) {
      EXPECT_EQ(Click("AttackMove", factories), (std::vector<Sent>{{EOrder::RallyPoint, factories}}));
    }
  }

  TEST(
    ScriptOrderRoute,
    AnyOtherSelectionGetsTheScriptOrderForAllItsUnits
  )
  {
    for (const std::vector<EUnit>& selection :
         {std::vector{EUnit::Factory, EUnit::Tank},
          std::vector{EUnit::Generator, EUnit::Factory},
          std::vector{EUnit::Tank, EUnit::Tank},
          std::vector<EUnit>{}}) {
      EXPECT_EQ(Click("AttackMove", selection), (std::vector<Sent>{{EOrder::Script, selection}}));
    }
  }

  TEST(
    ScriptOrderRoute,
    AnotherTaskOfFactoriesStaysAScriptOrder
  )
  {
    const std::vector factories{EUnit::Factory, EUnit::Factory};
    for (const std::string_view taskName : {"Teleport", ""}) {
      EXPECT_EQ(Click(taskName, factories), (std::vector<Sent>{{EOrder::Script, factories}}));
    }
  }
} // namespace
