// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
#pragma once

#include <algorithm>
#include <cstdint>

#include "moho/math/AxisAlignedBox3.h"
#include "moho/math/Sphere3.h"

namespace moho
{
  /**
   * Added in our engine implementation (ren_ShadowGround): how far along the light something up to `top` shades ground
   * at `floorY`. `down` is the y of the light's direction of travel (unit length). A sun lower than 6 degrees reaches
   * as one at 6: without an end, the ground of a whole map would shade each view.
   */
  [[nodiscard]] inline float ShadowReach(
    const float top,
    const float floorY,
    const float down
  ) noexcept
  {
    constexpr float kLowestSun = 0.1f;
    return std::max(top - floorY, 0.0f) / std::max(-down, kLowestSun);
  }

  /**
   * Added in our engine implementation (ren_ShadowGround): how far before the nearest corner of the shaded box (its
   * heights `low` to `high`) the light's near plane has to be for everything up to `top` that can shade the box.
   */
  [[nodiscard]] inline float ShadowNearReach(
    const float top,
    const float low,
    const float high,
    const float down
  ) noexcept
  {
    // The box's lowest ground is shaded from farthest away; its nearest corner is at its top, nearer than that ground
    // by the height between them along the light.
    return std::max(ShadowReach(top, low, down) + (down * (high - low)), 0.0f);
  }

  /**
   * Added in our engine implementation (ren_ShadowCasterCull): the part of the world the shadow map
   * shades this frame, the view frustum cut at the shadow distance (planes with outward normals,
   * `n.x - constant > 0` outside) and the lowest terrain in it. While `active`, MeshRenderer::Batch
   * drops a mesh whose bounding sphere, moved along the light down to that terrain, stays outside one
   * of the planes: its shadow can't fall on anything in view. `margin` widens every sphere so the blur
   * and the filter around a shadow's edge still see the casters just outside.
   */
  struct ShadowCasterRegion
  {
    static constexpr std::uint32_t kMaxPlanes = 8U;
    bool active = false;
    std::uint32_t planeCount = 0U;
    float planes[kMaxPlanes][4]{}; // normal x, y, z, constant
    float light[3]{};              // the direction the light travels, unit length, pointing down
    float floorY = 0.0f;
    float margin = 0.0f;

    [[nodiscard]] bool MayShadow(
      const moho::math::Sphere3f& sphere
    ) const noexcept
    {
      if (light[1] > -0.05f) {
        return true; // a light this low reaches far; keep every caster
      }
      const float radius = sphere.Radius + margin;
      const float drop = sphere.Center.y + radius - floorY;
      const float reach = (drop > 0.0f ? drop : 0.0f) / -light[1];
      for (std::uint32_t index = 0U; index < planeCount; ++index) {
        const float* const plane = planes[index];
        const float distance =
          plane[0] * sphere.Center.x + plane[1] * sphere.Center.y + plane[2] * sphere.Center.z - plane[3];
        const float along = plane[0] * light[0] + plane[1] * light[1] + plane[2] * light[2];
        const float nearest = distance + (along < 0.0f ? reach * along : 0.0f);
        if (nearest > radius) {
          return false;
        }
      }
      return true;
    }

    /** The same for the ground in a box, the tesselator's cells (ren_ShadowGround). */
    [[nodiscard]] bool MayShadow(
      const moho::math::AxisAlignedBox3f& box
    ) const noexcept
    {
      const float reach = ShadowReach(box.Max.y, floorY, light[1]);
      for (std::uint32_t index = 0U; index < planeCount; ++index) {
        const float* const plane = planes[index];
        // the corner of the box that is farthest in
        const float distance = plane[0] * (plane[0] > 0.0f ? box.Min.x : box.Max.x) +
          plane[1] * (plane[1] > 0.0f ? box.Min.y : box.Max.y) + plane[2] * (plane[2] > 0.0f ? box.Min.z : box.Max.z) -
          plane[3];
        const float along = plane[0] * light[0] + plane[1] * light[1] + plane[2] * light[2];
        if (distance + (along < 0.0f ? reach * along : 0.0f) > margin) {
          return false;
        }
      }
      return true;
    }
  };
} // namespace moho
