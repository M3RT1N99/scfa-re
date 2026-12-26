// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <cstdint>
#include <span>
#include <vector>

#include "remote/client/OwnUnitPredictor.h"
#include "remote/client/PredictMotion.h"

// Added in our engine implementation, server mode (docs/servers/CLIENT_SERVER.md "Own units on the client"): what a
// unit goes for first on an attack-move or a patrol. The sim's patrol task has an engineer reclaim the nearest thing on
// its way before it drives on, so one standing among trees stays there. The game client's driver and the server probe
// (tools/server-probe, `--predict`) both tell the predictor with it.

namespace moho
{
  class STIMap;
  enum class EUnitCommandType : std::int32_t;
} // namespace moho

namespace scfa::remote
{
  namespace wire
  {
    struct SArmyRecord;
  } // namespace wire
} // namespace scfa::remote

namespace scfa::remote::client
{
  class CSyncRebuilder;

  /**
   * Everything `rebuilder` holds that a unit of army `army` may reclaim on its way: every reclaimable prop, and the
   * reclaimable units of its enemies (`armies`) that stand still. Only inside the playable area of `map` (null: not
   * asked), and during a no-rush time inside the army's circle.
   */
  [[nodiscard]] std::vector<SReclaimable> ReclaimableHeld(
    const CSyncRebuilder& rebuilder,
    const moho::STIMap* map,
    std::span<const wire::SArmyRecord> armies,
    std::int32_t army
  );

  /**
   * Fills `command.first` for its units (`command.ids`, of army `army`), given an order of `type` to its point: what
   * the units that search on the way go for first. Left empty for any other order.
   */
  void FillFirstTargets(
    const CSyncRebuilder& rebuilder,
    const moho::STIMap* map,
    std::span<const wire::SArmyRecord> armies,
    std::int32_t army,
    moho::EUnitCommandType type,
    COwnUnitPredictor::SSentCommand& command
  );
} // namespace scfa::remote::client
