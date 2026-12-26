// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "moho/sim/SOCellPos.h"
#include "scfa/core/containers/Rect2.h"

/**
 * Added in our engine implementation (`EScfaSimFix::BuildFromReach`): where an engineer stands to build the buildings
 * it has queued. The spot reaches the first of them and as many of the next ones, in their order, as one spot can
 * that is no further away than the first building's edge, where the engineer would walk without this: it doesn't pass
 * by the first one for the others. It stands on none of their places. Plain arithmetic on what it is given: every
 * player's sim comes to the same spot.
 */
namespace moho::buildreach
{
  /// A building that is still to come, or a tree on its place that has to go first.
  struct Site
  {
    float x = 0.0f;
    float z = 0.0f;
    float reach = 0.0f;   ///< how far from (x, z) the engineer's centre may be to build or reclaim it
    scfa::Rect2f skirt{}; ///< the ground it takes
  };

  /// Orders further back than this don't move the spot.
  inline constexpr std::size_t kMaxSites = 32U;
  /// The walk ends somewhere in the spot's cell, so the spot keeps this far inside the reach.
  inline constexpr float kReachMargin = 0.75f;
  /// Cells between the engineer and the ground of a building: touching it counts as standing on it.
  inline constexpr float kSkirtGap = 1.0f;

  struct Spot
  {
    SOCellPos cell{};       ///< the cell of the engineer's corner, as its footprint has it
    std::int32_t sites = 0; ///< how many buildings from the first on it reaches
    float distanceSq = 0.0f;
  };

  /**
   * Every cell the engineer (`sizeX` x `sizeZ` cells, at `unitX`, `unitZ`) can build the first site from, the best
   * first: those no further than the first site's edge by more sites, then nearer, then the lower x and z; and after
   * them the ones further away, which count when the engineer stands on the place or the near ones are taken, the
   * nearest first.
   */
  [[nodiscard]] inline std::vector<Spot> SpotsFor(
    const std::span<const Site> sites,
    const float unitX,
    const float unitZ,
    const std::int32_t sizeX,
    const std::int32_t sizeZ
  )
  {
    std::vector<Spot> spots;
    if (sites.empty() || !(sites.front().reach > kReachMargin)) {
      return spots;
    }
    const float halfX = static_cast<float>(sizeX) * 0.5f;
    const float halfZ = static_cast<float>(sizeZ) * 0.5f;
    const Site& first = sites.front();
    const auto low = [&first](const float centre, const float half) {
      return static_cast<std::int32_t>(std::floor(centre - first.reach - half));
    };
    const std::int32_t cells = static_cast<std::int32_t>(std::ceil(first.reach * 2.0f)) + 1;
    const std::int32_t lowX = low(first.x, halfX);
    const std::int32_t lowZ = low(first.z, halfZ);
    for (std::int32_t cellX = lowX; cellX <= lowX + cells; ++cellX) {
      for (std::int32_t cellZ = lowZ; cellZ <= lowZ + cells; ++cellZ) {
        const float x = static_cast<float>(cellX) + halfX;
        const float z = static_cast<float>(cellZ) + halfZ;
        const bool onASite = std::ranges::any_of(sites, [&](const Site& site) {
          return x + halfX > site.skirt.x0 - kSkirtGap && x - halfX < site.skirt.x1 + kSkirtGap &&
            z + halfZ > site.skirt.z0 - kSkirtGap && z - halfZ < site.skirt.z1 + kSkirtGap;
        });
        if (onASite) {
          continue;
        }
        std::int32_t reached = 0;
        for (const Site& site : sites) {
          const float dx = x - site.x;
          const float dz = z - site.z;
          const float limit = site.reach - kReachMargin;
          if (!(limit > 0.0f) || (dx * dx) + (dz * dz) > limit * limit) {
            break;
          }
          ++reached;
        }
        if (reached == 0) {
          continue;
        }
        const float ux = x - unitX;
        const float uz = z - unitZ;
        spots.push_back(
          {SOCellPos{static_cast<std::int16_t>(cellX), static_cast<std::int16_t>(cellZ)},
           reached,
           (ux * ux) + (uz * uz)}
        );
      }
    }
    const float edgeX = std::max({first.skirt.x0 - unitX, unitX - first.skirt.x1, 0.0f});
    const float edgeZ = std::max({first.skirt.z0 - unitZ, unitZ - first.skirt.z1, 0.0f});
    const float edgeSq = (edgeX * edgeX) + (edgeZ * edgeZ);
    // stable: equal spots stay in the order of their cells
    std::ranges::stable_sort(spots, [edgeSq](const Spot& a, const Spot& b) {
      const bool onTheWay = a.distanceSq <= edgeSq;
      if (onTheWay != (b.distanceSq <= edgeSq)) {
        return onTheWay;
      }
      return onTheWay && a.sites != b.sites ? a.sites > b.sites : a.distanceSq < b.distanceSq;
    });
    return spots;
  }
} // namespace moho::buildreach
