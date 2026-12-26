// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <cmath>
#include <cstdint>
#include <limits>
#include <span>

#include "remote/client/OwnUnitPredictor.h"

// Added in our engine implementation, server mode (docs/servers/CLIENT_SERVER.md "Own units on the client"): how an own
// unit moves and whether it may be shown ahead, from its blueprint and its data as the client holds them. One rule for
// the game's driver and the probe that measures the prediction.

namespace moho
{
  struct REntityBlueprint;
  struct SSTIEntityVariableData;
  enum class EUnitCommandType : std::int32_t;
} // namespace moho

namespace scfa::remote::client
{
  /** One of `army`'s units (the unit family, the id's source bits the army's). */
  [[nodiscard]] bool IsArmyUnitId(std::uint32_t id, std::int32_t army) noexcept;

  /** A unit's multipliers of its blueprint's motion, as its attributes hold them (`CSyncRebuilder::SHeldView`). */
  struct SMotionMults
  {
    float speed = 1.0f;
    float acceleration = 1.0f; // of the brake too
    float turn = 1.0f;
  };

  /**
   * `motion` scaled as the sim's steering scales a unit's blueprint values (the brake by the acceleration's
   * multiplier). A multiplier that isn't a positive number (one the view never gave) counts as 1.
   */
  [[nodiscard]] inline SPredictMotion ScaleMotion(
    SPredictMotion motion,
    const SMotionMults& mults
  ) noexcept
  {
    const auto scale = [](const float mult) {
      return mult > 0.0f && mult < 1.0e6f ? mult : 1.0f;
    };
    motion.maxSpeed *= scale(mults.speed);
    motion.acceleration *= scale(mults.acceleration);
    motion.brake *= scale(mults.acceleration);
    motion.turnRateDegrees *= scale(mults.turn);
    return motion;
  }

  /**
   * The unit's motion from its blueprint (`Physics`, or `Air` for a hover aircraft), scaled by its multipliers; `leads`
   * only for a free mobile unit that isn't a winged aircraft or a transport. A null blueprint or a non-unit: none.
   */
  [[nodiscard]] SPredictMotion PredictMotionOf(
    const moho::REntityBlueprint* blueprint,
    bool isUnit,
    const moho::SSTIEntityVariableData& data,
    const SMotionMults& mults = {}
  );

  /** Whether an order of `type` sends its units towards its target and no nearer than they need (an approach). */
  [[nodiscard]] bool IsApproachOrder(moho::EUnitCommandType type) noexcept;

  /**
   * How near to its target's middle an approach order of `type` has to bring a unit, and no nearer than the sim asks:
   * for an attack its longest weapon range (any weapon in range holds the unit); for the others its build distance
   * plus its own size and `targetExtent`, as the sim's range gates add them. Negative: not predicted for that unit
   * (no weapon, or a unit the sim refuses the order for: one that can't build, reclaim, repair or capture).
   */
  [[nodiscard]] float
  PredictReachOf(const moho::REntityBlueprint* blueprint, bool isUnit, moho::EUnitCommandType type, float targetExtent);

  /**
   * Whether (x, z) lies in the area a unit at (fromX, fromZ) searches on an attack-move or a patrol to (toX, toZ): a
   * box along its way, `radius` wide to each side and as long past both ends, as the sim's patrol task lays it.
   */
  [[nodiscard]] inline bool InSearchArea(
    const float fromX,
    const float fromZ,
    const float toX,
    const float toZ,
    const float radius,
    const float x,
    const float z
  ) noexcept
  {
    const float dx = toX - fromX;
    const float dz = toZ - fromZ;
    const float length = std::sqrt(dx * dx + dz * dz);
    const float ux = length > 1e-3f ? dx / length : 0.0f;
    const float uz = length > 1e-3f ? dz / length : 1.0f;
    const float along = (x - fromX) * ux + (z - fromZ) * uz;
    const float side = (x - fromX) * uz - (z - fromZ) * ux;
    return along >= -radius && along <= length + radius && std::abs(side) <= radius;
  }

  /** Something an engineer on an attack-move or a patrol may reclaim, as the client holds it. */
  struct SReclaimable
  {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float extent = 0.0f; // TargetExtentOf
    bool prop = true;    // a tree, a rock, a wreck; false: an enemy's unit that stands still
    float mass = 0.0f;   // a prop's worth
    float energy = 0.0f;
  };

  /**
   * What the sim's patrol task has a unit at (fromX, fromY, fromZ), sent to (toX, toZ), reclaim first: the nearest in
   * its search area, an enemy's unit counting half its squared distance. A prop only for a resource whose store isn't
   * over three quarters full (`energyFull`, `massFull`). Null: nothing, the unit goes on to its point.
   */
  [[nodiscard]] inline const SReclaimable* FirstToReclaim(
    const std::span<const SReclaimable> held,
    const float fromX,
    const float fromY,
    const float fromZ,
    const float toX,
    const float toZ,
    const float radius,
    const bool energyFull,
    const bool massFull
  ) noexcept
  {
    const SReclaimable* first = nullptr;
    float best = std::numeric_limits<float>::max();
    for (const SReclaimable& at : held) {
      if (at.prop && (energyFull || massFull)) {
        const bool forEnergy = !energyFull && at.energy > 0.0f;
        const bool forMass = !massFull && at.mass > 0.0f;
        if (!forEnergy && !forMass) {
          continue;
        }
      }
      const float dx = at.x - fromX;
      const float dy = at.y - fromY;
      const float dz = at.z - fromZ;
      const float distance2 = (dx * dx + dy * dy + dz * dz) * (at.prop ? 1.0f : 0.5f);
      if (distance2 < best && InSearchArea(fromX, fromZ, toX, toZ, radius, at.x, at.z)) {
        best = distance2;
        first = &at;
      }
    }
    return first;
  }

  /** The size the sim's range gates count for a target: the longer side of its footprint, or of a unit's skirt. */
  [[nodiscard]] float TargetExtentOf(const moho::REntityBlueprint* blueprint, bool isUnit) noexcept;
} // namespace scfa::remote::client
