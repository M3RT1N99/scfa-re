// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
#include "moho/render/tess/CTesselator.h"

#include <algorithm>
#include <bit>
#include <array>
#include <cstddef>
#include <limits>

#include "moho/console/CConCommand.h"
#include "moho/render/Shadow.h"
#include "moho/sim/CWldMap.h"
#include "moho/sim/STIMap.h"

#include <utility>
#include <vector>

namespace moho
{
  extern bool ren_ClipDecals;
  extern int ren_ClipDecalLevel;
  extern float ren_ShoreErrorCoeff;
  extern float ren_maxViewError;

  // FAF: how much of the view error a terrain node near the water level may keep, as a factor (the shipped game only
  // refines nodes that cross the water level, by ren_ShoreErrorCoeff = 0.4). Zoomed out, a coarse node of a canyon or
  // of a shallow, broken shore can bridge over the water (or sink under it) by the error the view allows (about a unit
  // at 1000 units), and the water mask then cuts a square, straight-edged hole in the sea.
  float ren_ShoreTessCoeff = 0.1f;
  // The vertex shader of the terrain flattens every submerged vertex to the water level, so a coarse triangle with one
  // dry and two submerged vertices is a ramp that stays above the water over its whole width: the water mask then cuts
  // a band as wide as the node out of the sea. The error test cannot see it (it measures the real height error, not the
  // flattened one), so a node that crosses the water level is refined until it is only this share of its view depth
  // wide (0.002: two or three pixels).
  float ren_ShoreTessCell = 0.002f;
  static TConVar<float> gTConVar_ren_ShoreTessCell(
    "ren_ShoreTessCell",
    "Terrain tessellation at the shore: a node that crosses the water level is split until its width is at most this "
    "share of its view depth (default 0.002, "
    "two or three pixels; 0 turns it off). Larger shows bands of water cut away by the coarse terrain when zoomed out; "
    "smaller costs triangles along shores.",
    &ren_ShoreTessCell
  );
  static TConVar<float> gTConVar_ren_ShoreTessCoeff(
    "ren_ShoreTessCoeff",
    "Terrain tessellation near the water: the share of the screen error that a terrain node whose height range lies "
    "within its own error of the water "
    "level may keep (default 0.1; 0.4 is the shipped value for nodes that cross the water, 1 turns the extra detail "
    "off). Smaller shows fewer square holes "
    "in the water when zoomed out and costs triangles along broken shores.",
    &ren_ShoreTessCoeff
  );
} // namespace moho
namespace moho
{
  extern bool ren_ErrorCache;

  namespace
  {
    enum IntersectionResult : int
    {
      kSplit = 1,
      kAccept = 2,
      kReject = 3,
    };

    constexpr std::size_t kRectLookupMask = 0x1FFu;
    constexpr std::size_t kRectLimit = 65000u;

    /// Added in our engine implementation (water bodies): the map the last `Rebuild`
    /// tessellated, for its bodies.
    const STIMap* sTesselatorMap = nullptr;

    // Added in our engine implementation (shore tessellation vertex budget): active shore-refinement parameters held
    // uniformly across one Rebuild pass (both terrain TesselateTile and skirt TesselateData) so CollectDataInRect
    // neighbor queries always match TesselateTile without T-junction cracks. Only scfa-re's extra shore refinement
    // relaxes, and only when the current pass actually triggered extra shore splits; stock shore settings
    // (ren_ShoreTessCell <= 0, ren_ShoreTessCoeff >= 1) and dry/inland views run unmodified in one pass.
    constexpr float kCoarseShoreTessCell = 0.008f;

    struct ActiveShoreTessState
    {
      bool active = false;
      bool abortPass = false;
      bool usedShoreCell = false;
      bool usedShoreCoeff = false;
      float shoreCell = 0.0f;
      float shoreCoeff = 1.0f;

      [[nodiscard]] bool CanRelaxCurrentPass() const noexcept
      {
        return (usedShoreCell && shoreCell > 0.0f) || (usedShoreCoeff && shoreCoeff < 1.0f);
      }

      void BeginPass() noexcept
      {
        abortPass = false;
        usedShoreCell = false;
        usedShoreCoeff = false;
      }

      void StepBack() noexcept
      {
        if (usedShoreCell && shoreCell > 0.0f) {
          shoreCell = (shoreCell < kCoarseShoreTessCell) ? kCoarseShoreTessCell : 0.0f;
          return;
        }

        if (usedShoreCoeff && shoreCoeff < 1.0f) {
          if (ren_ShoreErrorCoeff > 0.0f && ren_ShoreErrorCoeff < 1.0f && shoreCoeff < ren_ShoreErrorCoeff) {
            shoreCoeff = ren_ShoreErrorCoeff;
          } else {
            shoreCoeff = 1.0f;
          }
        }
      }
    };

    thread_local ActiveShoreTessState sActiveShoreTess{};
    thread_local std::int32_t sLastRebuildPassCount = 0;

    struct ScopedActiveShoreTess
    {
      ActiveShoreTessState saved;

      explicit ScopedActiveShoreTess(
        const bool enabled
      ) noexcept
        : saved(sActiveShoreTess)
      {
        sActiveShoreTess = ActiveShoreTessState{};
        sActiveShoreTess.active = enabled;
        sActiveShoreTess.shoreCell = ren_ShoreTessCell;
        sActiveShoreTess.shoreCoeff = ren_ShoreTessCoeff;
      }

      ~ScopedActiveShoreTess() noexcept
      {
        sActiveShoreTess = saved;
      }
    };

    /**
     * Added in our engine implementation (water bodies): whether a water body's surface crosses the tile
     * `[x0, x1) x [z0, z1)` with terrain in `[minY, maxY]`, and the highest such level in `*highest`.
     */
    [[nodiscard]] bool WaterBodyCrossesTile(
      const std::int32_t x0,
      const std::int32_t z0,
      const std::int32_t x1,
      const std::int32_t z1,
      const float minY,
      const float maxY,
      const float margin,
      float* const highest,
      bool* const nearWater
    ) noexcept
    {
      if (sTesselatorMap == nullptr || !sTesselatorMap->HasWaterBodies()) {
        return false;
      }
      const CWaterBodies& bodies = *sTesselatorMap->mWaterBodies;
      bool crosses = false;
      for (std::size_t number = 1; number <= bodies.BodyCount(); ++number) {
        const SWaterBody& body = bodies.Body(static_cast<std::uint8_t>(number));
        if (body.elevation == kWaterBodyNoWater || body.x1 <= x0 || body.x0 >= x1 || body.z1 <= z0 || body.z0 >= z1) {
          continue;
        }
        // A river's surface spans [levelMin, levelMax]; every other body has one level.
        if (body.levelMax >= minY && maxY >= body.levelMin) {
          crosses = true;
        }
        if (body.levelMax >= minY - margin && maxY + margin >= body.levelMin) {
          *nearWater = true;
        }
        *highest = std::max(*highest, body.levelMax);
      }
      return crosses;
    }

    [[nodiscard]] std::size_t LookupIndex(
      const std::int32_t x,
      const std::int32_t z
    ) noexcept
    {
      const std::size_t maskedX = static_cast<std::size_t>(x) & kRectLookupMask;
      const std::size_t maskedZ = static_cast<std::size_t>(z) & kRectLookupMask;
      return maskedZ | (maskedX << 9u);
    }

    /**
     * Selects one AABB corner from `{Min, Max}` using a three-bit axis mask.
     */
    [[nodiscard]]
    moho::math::Vector3f SelectAabbCornerByMask(
      const moho::math::AxisAlignedBox3f& bounds,
      const std::uint32_t axisMask
    )
    {
      const moho::math::Vector3f* const extrema[2] = {&bounds.Min, &bounds.Max};

      moho::math::Vector3f out{};
      out.x = extrema[(axisMask >> 0u) & 1u]->x;
      out.y = extrema[(axisMask >> 1u) & 1u]->y;
      out.z = extrema[(axisMask >> 2u) & 1u]->z;
      return out;
    }

    [[nodiscard]] int MostSignificantBitIndexOrMinusOne(
      const std::uint32_t value
    ) noexcept
    {
      if (value == 0u) {
        return -1;
      }
      return static_cast<int>(std::bit_width(value) - 1u);
    }

    [[nodiscard]] int AbsoluteValue(
      const int value
    ) noexcept
    {
      return (value < 0) ? -value : value;
    }

    [[nodiscard]] int HeightFieldTierCount(
      const CHeightField& field
    ) noexcept
    {
      if (field.mGrids.begin() == nullptr) {
        return 0;
      }
      return static_cast<int>(field.mGrids.end() - field.mGrids.begin());
    }

    /**
     * Recursively resolves one query rectangle against one split-work node and returns matching range/min-max lanes for
     * either full-tile coverage or exact tile match.
     */
    [[nodiscard]] bool FindSplitWorkRange(
      const CTesselator& tesselator,
      const std::int32_t nodeIndex,
      const std::int32_t tileX,
      const std::int32_t tileZ,
      const std::int32_t level,
      const std::int32_t queryX,
      const std::int32_t queryZ,
      const std::int32_t querySize,
      std::int32_t* const outRangeStart,
      std::int32_t* const outRangeCount,
      std::int32_t* const outMinValue,
      std::int32_t* const outMaxValue
    )
    {
      if (tesselator.mSplitWorkQueue.start_ == nullptr) {
        return false;
      }

      const CTesselator::SplitWorkNode& node = tesselator.mSplitWorkQueue.start_[nodeIndex];
      const std::int32_t shift = level & 0x1F;
      const std::int32_t tileOriginX = tileX << shift;
      const std::int32_t tileOriginZ = tileZ << shift;
      const std::int32_t tileSpan = 1 << shift;

      if (tileSpan < querySize) {
        if (
          queryX <= tileOriginX && (queryX + querySize) >= (tileOriginX + tileSpan) && queryZ <= tileOriginZ &&
          (queryZ + querySize) >= (tileOriginZ + tileSpan)
        ) {
          *outRangeStart = node.rangeStart;
          *outRangeCount = node.rangeCount;
          *outMinValue = node.minValue;
          *outMaxValue = node.maxValue;
          return true;
        }
        return false;
      }

      if (tileSpan == querySize && tileOriginX == queryX && tileOriginZ == queryZ) {
        *outRangeStart = node.rangeStart;
        *outRangeCount = node.rangeCount;
        *outMinValue = node.minValue;
        *outMaxValue = node.maxValue;
        return true;
      }

      if (
        node.childTopLeftIndex != -1 &&
        FindSplitWorkRange(
          tesselator,
          node.childTopLeftIndex,
          2 * tileX,
          2 * tileZ,
          level - 1,
          queryX,
          queryZ,
          querySize,
          outRangeStart,
          outRangeCount,
          outMinValue,
          outMaxValue
        )
      ) {
        return true;
      }

      if (
        node.childTopRightIndex != -1 &&
        FindSplitWorkRange(
          tesselator,
          node.childTopRightIndex,
          2 * tileX + 1,
          2 * tileZ,
          level - 1,
          queryX,
          queryZ,
          querySize,
          outRangeStart,
          outRangeCount,
          outMinValue,
          outMaxValue
        )
      ) {
        return true;
      }

      if (
        node.childBottomLeftIndex != -1 &&
        FindSplitWorkRange(
          tesselator,
          node.childBottomLeftIndex,
          2 * tileX,
          2 * tileZ + 1,
          level - 1,
          queryX,
          queryZ,
          querySize,
          outRangeStart,
          outRangeCount,
          outMinValue,
          outMaxValue
        )
      ) {
        return true;
      }

      return (
        node.childBottomRightIndex != -1 &&
        FindSplitWorkRange(
          tesselator,
          node.childBottomRightIndex,
          2 * tileX + 1,
          2 * tileZ + 1,
          level - 1,
          queryX,
          queryZ,
          querySize,
          outRangeStart,
          outRangeCount,
          outMinValue,
          outMaxValue
        )
      );
    }

    /**
     * Emits the eight-triangle fan that fills one tier-1 quadtree cell's four children directly, instead of recursing
     * `TesselateTile` one level further.
     */
    void EmitTileSubdivisionFan(
      CTesselator& tesselator,
      const std::int32_t x,
      const std::int32_t z
    )
    {
      const std::uint16_t p00 = tesselator.GetIndexAt(0, x, z);
      const std::uint16_t p10 = tesselator.GetIndexAt(0, x + 1, z);
      const std::uint16_t p20 = tesselator.GetIndexAt(0, x + 2, z);
      const std::uint16_t p01 = tesselator.GetIndexAt(0, x, z + 1);
      const std::uint16_t p11 = tesselator.GetIndexAt(0, x + 1, z + 1);
      const std::uint16_t p21 = tesselator.GetIndexAt(0, x + 2, z + 1);
      const std::uint16_t p02 = tesselator.GetIndexAt(0, x, z + 2);
      const std::uint16_t p12 = tesselator.GetIndexAt(0, x + 1, z + 2);
      const std::uint16_t p22 = tesselator.GetIndexAt(0, x + 2, z + 2);

      tesselator.AppendCollisionTriangleIndices(p00, p10, p11);
      tesselator.AppendCollisionTriangleIndices(p00, p11, p01);
      tesselator.AppendCollisionTriangleIndices(p10, p20, p21);
      tesselator.AppendCollisionTriangleIndices(p10, p21, p11);
      tesselator.AppendCollisionTriangleIndices(p01, p11, p12);
      tesselator.AppendCollisionTriangleIndices(p01, p12, p02);
      tesselator.AppendCollisionTriangleIndices(p11, p21, p22);
      tesselator.AppendCollisionTriangleIndices(p11, p22, p12);
    }

    // Tighter than AddRect's own 65000-entry cap: leaves headroom so a skirt
    // pass never itself pushes the cache to the hard limit mid-tile.
    constexpr std::uint32_t kSkirtRectCountLimit = 0xFDE8u;

    /** Builds one "skirt" rect per index in `sourceIndices`: same (x, z) as the sampled rect-cache entry. */
    void AppendSkirtSampleRects(
      CTesselator& tesselator,
      const scfa::core::FastVectorN<std::uint16_t, 25>& sourceIndices,
      scfa::core::FastVectorN<std::uint16_t, 25>& outSkirtIndices
    )
    {
      const auto skirtHeight = static_cast<std::uint16_t>(tesselator.mMinY * 128.0f);

      for (std::size_t i = 0; i < sourceIndices.Size(); ++i) {
        const CTesselator::Rect16& sourceRect = tesselator.GetRectCacheData()[sourceIndices[i]];

        if (tesselator.GetRectCacheCount() < static_cast<std::int32_t>(kSkirtRectCountLimit)) {
          CTesselator::Rect16 skirtRect{};
          skirtRect.xPos = sourceRect.xPos;
          skirtRect.xSize = skirtHeight;
          skirtRect.zPos = sourceRect.zPos;
          skirtRect.zSize = sourceRect.zSize;
          tesselator.mRectCache.PushBack(skirtRect);
        }

        outSkirtIndices.PushBack(static_cast<std::uint16_t>(tesselator.GetRectCacheCount() - 1));
      }
    }

    /**
     * Quantizes one world-space clip-polygon corner into a `Rect16`, rounding every lane up (`ceil`, not the truncating
     * quantization `AddRect`'s other callers use).
     */
    [[nodiscard]] CTesselator::Rect16 QuantizeClipCornerToRect(
      const moho::math::Vector3f& corner
    ) noexcept
    {
      CTesselator::Rect16 rect{};
      rect.xPos = static_cast<std::uint16_t>(static_cast<std::int32_t>(std::ceil(corner.x)));
      rect.xSize = static_cast<std::uint16_t>(static_cast<std::int32_t>(std::ceil(corner.y)));
      rect.zPos = static_cast<std::uint16_t>(static_cast<std::int32_t>(std::ceil(corner.z)));
      rect.zSize = 1u;
      return rect;
    }

    /**
     * Standard Sutherland-Hodgman single-edge clip of segment `pointA -> pointB` against `plane` (inside iff
     * `dot(point, plane.dir) - plane.dist < 0`): both inside appends `pointB` verbatim.
     */
    void ClipEdgeAgainstPlane(
      const moho::math::Vector3f& pointA,
      const moho::math::Vector3f& pointB,
      const moho::VecDist& plane,
      scfa::core::FastVectorN<moho::math::Vector3f, 6>& output
    )
    {
      const auto signedDistance = [&plane](const moho::math::Vector3f& p) noexcept {
        return (p.x * plane.dir.x) + (p.y * plane.dir.y) + (p.z * plane.dir.z) - plane.dist;
      };

      const bool insideA = signedDistance(pointA) < 0.0f;
      const bool insideB = signedDistance(pointB) < 0.0f;

      const auto intersect = [&]() {
        moho::GeomLine3 edge{};
        edge.pos = pointA;
        moho::math::Vector3f dir{pointB.x - pointA.x, pointB.y - pointA.y, pointB.z - pointA.z};
        moho::math::Vector3f::Normalize(dir);
        edge.dir = dir;
        edge.closest = scfa::nInf;
        edge.farthest = scfa::pInf;
        return moho::PlaneIntersection(edge, plane, nullptr);
      };

      if (insideA) {
        if (insideB) {
          output.PushBack(pointB);
        } else {
          output.PushBack(intersect());
        }
      } else if (insideB) {
        output.PushBack(intersect());
        output.PushBack(pointB);
      }
    }

    /**
     * Clips the closed polygon in `tesselator.mClipPolygonScratch` against one plane: walks every consecutive edge
     * (including the wraparound edge from the last point back to the first) through `ClipEdgeAgainstPlane`.
     */
    void ClipPolygonAgainstPlane(
      CTesselator& tesselator,
      const moho::VecDist& plane
    )
    {
      const std::size_t pointCount = tesselator.mClipPolygonScratch.Size();
      if (pointCount == 0u) {
        return;
      }

      scfa::core::FastVectorN<moho::math::Vector3f, 6> clippedPolygon;
      for (std::size_t i = 1; i < pointCount; ++i) {
        ClipEdgeAgainstPlane(
          tesselator.mClipPolygonScratch[i - 1], tesselator.mClipPolygonScratch[i], plane, clippedPolygon
        );
      }
      ClipEdgeAgainstPlane(
        tesselator.mClipPolygonScratch[pointCount - 1], tesselator.mClipPolygonScratch[0], plane, clippedPolygon
      );

      tesselator.mClipPolygonScratch.ResetStorageToInline();
      for (std::size_t i = 0; i < clippedPolygon.Size(); ++i) {
        tesselator.mClipPolygonScratch.PushBack(clippedPolygon[i]);
      }
    }

    /**
     * Scans `tesselator.mClipPolygonScratch` and, for each of the 4 axis- aligned edges of the box
     * `[boxXMin, boxXMax+1] x [boxZMin, boxZMax+1]` that at least one point violates.
     */
    void ClipPolygonAgainstRectEdges(
      CTesselator& tesselator,
      const float boxZMax,
      const float boxXMin,
      const float boxZMin,
      const float boxXMax
    )
    {
      const float zMaxPlusOne = boxZMax + 1.0f;
      const float xMaxPlusOne = boxXMax + 1.0f;

      std::uint8_t violationMask = 0u;
      for (std::size_t i = 0; i < tesselator.mClipPolygonScratch.Size(); ++i) {
        const moho::math::Vector3f& point = tesselator.mClipPolygonScratch[i];
        if (point.z > zMaxPlusOne) {
          violationMask |= 0x1u;
        }
        if (boxZMin > point.z) {
          violationMask |= 0x2u;
        }
        if (point.x > xMaxPlusOne) {
          violationMask |= 0x4u;
        }
        if (boxXMin > point.x) {
          violationMask |= 0x8u;
        }
      }

      if (violationMask == 0u) {
        return;
      }

      if (violationMask & 0x1u) {
        ClipPolygonAgainstPlane(tesselator, moho::VecDist{moho::math::Vector3f{0.0f, 0.0f, 1.0f}, zMaxPlusOne});
      }
      if (violationMask & 0x2u) {
        ClipPolygonAgainstPlane(tesselator, moho::VecDist{moho::math::Vector3f{0.0f, 0.0f, -1.0f}, -boxZMin});
      }
      if (violationMask & 0x4u) {
        ClipPolygonAgainstPlane(tesselator, moho::VecDist{moho::math::Vector3f{1.0f, 0.0f, 0.0f}, xMaxPlusOne});
      }
      if (violationMask & 0x8u) {
        ClipPolygonAgainstPlane(tesselator, moho::VecDist{moho::math::Vector3f{-1.0f, 0.0f, 0.0f}, -boxXMin});
      }
    }

    /**
     * Walks a range of `indexCountInOut/3` cached triangles (3 uint16 indices per triangle in `mCollisionRectLut`,
     * corners looked up in `mRectCache`) starting at `indexRangeStartInOut`.
     */
    void ClipDecalTrianglesInRect(
      std::int32_t& indexRangeStartInOut,
      CTesselator& tesselator,
      const std::int32_t queryXMin,
      const std::int32_t queryZMin,
      const std::int32_t queryXMax,
      const std::int32_t queryZMax,
      std::uint32_t& indexCountInOut
    )
    {
      const std::int32_t initialRangeStart = indexRangeStartInOut;
      indexRangeStartInOut = static_cast<std::int32_t>(tesselator.mCollisionRectLut.Size());

      const std::uint32_t triangleCount = indexCountInOut / 3u;
      std::uint32_t emittedTriangleCount = 0u;
      if (triangleCount == 0u) {
        indexCountInOut = 0u;
        return;
      }

      std::size_t indexBase = static_cast<std::size_t>(initialRangeStart);
      for (std::uint32_t t = 0; t < triangleCount; ++t, indexBase += 3u) {
        const std::uint16_t i0 = tesselator.mCollisionRectLut[indexBase + 0];
        const std::uint16_t i1 = tesselator.mCollisionRectLut[indexBase + 1];
        const std::uint16_t i2 = tesselator.mCollisionRectLut[indexBase + 2];

        const CTesselator::Rect16& c0 = tesselator.GetRectCacheData()[i0];
        const CTesselator::Rect16& c1 = tesselator.GetRectCacheData()[i1];
        const CTesselator::Rect16& c2 = tesselator.GetRectCacheData()[i2];

        const std::uint16_t maxX = std::max({c0.xPos, c1.xPos, c2.xPos});
        if (static_cast<std::int32_t>(maxX) < queryXMin) {
          continue;
        }
        const std::uint16_t minX = std::min({c0.xPos, c1.xPos, c2.xPos});
        if (static_cast<std::int32_t>(minX) > queryXMax) {
          continue;
        }
        const std::uint16_t maxZ = std::max({c0.zPos, c1.zPos, c2.zPos});
        if (static_cast<std::int32_t>(maxZ) < queryZMin) {
          continue;
        }
        const std::uint16_t minZ = std::min({c0.zPos, c1.zPos, c2.zPos});
        if (static_cast<std::int32_t>(minZ) > queryZMax) {
          continue;
        }

        tesselator.mClipPolygonScratch.ResetStorageToInline();
        for (const CTesselator::Rect16* corner : {&c0, &c1, &c2}) {
          tesselator.mClipPolygonScratch.PushBack(
            moho::math::Vector3f{
              static_cast<float>(corner->xPos), static_cast<float>(corner->xSize), static_cast<float>(corner->zPos)
            }
          );
        }

        ClipPolygonAgainstRectEdges(
          tesselator,
          static_cast<float>(queryZMax),
          static_cast<float>(queryXMin),
          static_cast<float>(queryZMin),
          static_cast<float>(queryXMax)
        );

        const std::size_t clippedCount = tesselator.mClipPolygonScratch.Size();
        if (clippedCount <= 2u) {
          continue;
        }

        for (std::size_t v = 1; v < clippedCount - 1u; ++v) {
          // Cap check: `if ((mRectCache.finish - .start) < 0xFDE5)`, i.e. stop
          // three short of the 65000-entry cache so the three pushes below
          // cannot take it past the limit. Without it the cache grows
          // unbounded, `Size() - 1` wraps past 0xFFFF, and the unclamped
          // `Lock(0, rectCacheCount)` in the fidelity classes runs off the end
          // of a 0xFFFF-vertex sheet.
          constexpr std::size_t kClipRectCacheHeadroom = 0xFDE5u;
          if (tesselator.GetRectCacheCount() >= static_cast<std::int32_t>(kClipRectCacheHeadroom)) {
            continue;
          }

          const CTesselator::Rect16 rectA = QuantizeClipCornerToRect(tesselator.mClipPolygonScratch[0]);
          const CTesselator::Rect16 rectB = QuantizeClipCornerToRect(tesselator.mClipPolygonScratch[v]);
          const CTesselator::Rect16 rectC = QuantizeClipCornerToRect(tesselator.mClipPolygonScratch[v + 1]);

          // Raw push, not AddRect: clip-generated corners are not grid-
          // aligned, so caching them into mLookup (a grid-indexed cache)
          // would be wrong - same reasoning as AppendSkirtSampleRects.
          tesselator.mRectCache.PushBack(rectA);
          const auto idxA = static_cast<std::uint16_t>(tesselator.mRectCache.Size() - 1);
          tesselator.mRectCache.PushBack(rectB);
          const auto idxB = static_cast<std::uint16_t>(tesselator.mRectCache.Size() - 1);
          tesselator.mRectCache.PushBack(rectC);
          const auto idxC = static_cast<std::uint16_t>(tesselator.mRectCache.Size() - 1);

          // Emitting (A, B, C) reverses the winding of every clipped decal
          // triangle, so back-face culling drops them.
          tesselator.AppendCollisionTriangleIndices(idxC, idxB, idxA);
          ++emittedTriangleCount;
        }
      }

      indexCountInOut = 3u * emittedTriangleCount;
    }

    /**
     * Recursively descends one `mSplitWorkQueue` node, testing its tile bounds against the query rect. Recurses into
     * every populated child slot.
     */
    void CollectSplitWorkRangeInRect(
      CTesselator& tesselator,
      const std::int32_t nodeIndex,
      const std::int32_t tileX,
      const std::int32_t tileZ,
      const std::int32_t level,
      const std::int32_t queryXMin,
      const std::int32_t queryZMin,
      const std::int32_t queryXMax,
      const std::int32_t queryZMax,
      std::int32_t* const outMinRectIndex,
      std::int32_t* const outMaxRectIndex
    )
    {
      const std::int32_t shift = level & 0x1F;
      const std::int32_t tileOriginX = tileX << shift;
      const std::int32_t tileOriginZ = tileZ << shift;
      const std::int32_t tileSpan = 1 << shift;

      const bool overlapsX = queryXMax >= tileOriginX && queryXMin < tileOriginX + tileSpan;
      const bool overlapsZ = queryZMax >= tileOriginZ && queryZMin < tileOriginZ + tileSpan;
      if (!overlapsX || !overlapsZ) {
        return;
      }

      const CTesselator::SplitWorkNode& node = tesselator.mSplitWorkQueue.start_[nodeIndex];
      bool recursedIntoChild = false;

      if (level > 1) {
        if (node.childTopLeftIndex != -1) {
          CollectSplitWorkRangeInRect(
            tesselator,
            node.childTopLeftIndex,
            2 * tileX,
            2 * tileZ,
            level - 1,
            queryXMin,
            queryZMin,
            queryXMax,
            queryZMax,
            outMinRectIndex,
            outMaxRectIndex
          );
          recursedIntoChild = true;
        }
        if (node.childTopRightIndex != -1) {
          CollectSplitWorkRangeInRect(
            tesselator,
            node.childTopRightIndex,
            (2 * tileX) + 1,
            2 * tileZ,
            level - 1,
            queryXMin,
            queryZMin,
            queryXMax,
            queryZMax,
            outMinRectIndex,
            outMaxRectIndex
          );
          recursedIntoChild = true;
        }
        if (node.childBottomLeftIndex != -1) {
          CollectSplitWorkRangeInRect(
            tesselator,
            node.childBottomLeftIndex,
            2 * tileX,
            (2 * tileZ) + 1,
            level - 1,
            queryXMin,
            queryZMin,
            queryXMax,
            queryZMax,
            outMinRectIndex,
            outMaxRectIndex
          );
          recursedIntoChild = true;
        }
        if (node.childBottomRightIndex != -1) {
          CollectSplitWorkRangeInRect(
            tesselator,
            node.childBottomRightIndex,
            (2 * tileX) + 1,
            (2 * tileZ) + 1,
            level - 1,
            queryXMin,
            queryZMin,
            queryXMax,
            queryZMax,
            outMinRectIndex,
            outMaxRectIndex
          );
          recursedIntoChild = true;
        }
      }

      if (recursedIntoChild) {
        return;
      }

      if (ren_ClipDecals && level > ren_ClipDecalLevel) {
        *outMinRectIndex = std::min(*outMinRectIndex, static_cast<std::int32_t>(tesselator.mRectCache.Size()));

        std::int32_t rangeStart = node.rangeStart;
        std::uint32_t rangeCount = static_cast<std::uint32_t>(node.rangeCount);
        ClipDecalTrianglesInRect(rangeStart, tesselator, queryXMin, queryZMin, queryXMax, queryZMax, rangeCount);

        *outMaxRectIndex = std::max(*outMaxRectIndex, static_cast<std::int32_t>(tesselator.mRectCache.Size()) - 1);
      } else {
        for (std::int32_t i = 0; i < node.rangeCount; ++i) {
          tesselator.mCollisionRectLut.PushBack(tesselator.mCollisionRectLut[node.rangeStart + i]);
        }
        *outMinRectIndex = std::min(*outMinRectIndex, node.minValue);
        *outMaxRectIndex = std::max(*outMaxRectIndex, node.maxValue);
      }
    }
  } // namespace

  /**
   * Binds the source heightfield and initializes all inline fastvector
   * storage lanes used by terrain tessellation.
   */
  CTesselator::CTesselator(
    CHeightField* const field
  )
    : mField(field)
  {}

  /**
   * Returns the fixed 1/128 terrain height quantization scale.
   */
  float CTesselator::GetHeightScale() const
  {
    return 0.0078125F;
  }

  /**
   * Returns the base of the quantized terrain-vertex rect cache.
   */
  CTesselator::Rect16* CTesselator::GetRectCacheData() const
  {
    return const_cast<Rect16*>(mRectCache.data());
  }

  /**
   * Returns the base of the triangle-index lane that indexes the rect cache.
   */
  std::uint16_t* CTesselator::GetCollisionIndexData() const
  {
    return const_cast<std::uint16_t*>(mCollisionRectLut.data());
  }

  /**
   * Rect-cache element count.
   */
  std::int32_t CTesselator::GetRectCacheCount() const
  {
    return static_cast<std::int32_t>(mRectCache.size());
  }

  /**
   * Triangle-index element count.
   */
  std::int32_t CTesselator::GetCollisionIndexCount() const
  {
    return static_cast<std::int32_t>(mCollisionRectLut.size());
  }

  /**
   * Index at which the terrain skirt's triangle indices begin.
   */
  std::int32_t CTesselator::GetSkirtIndexStart() const
  {
    return mSkirtIndexStart;
  }

  /**
   * Rect-cache index at which the terrain skirt's vertices begin.
   */
  std::int32_t CTesselator::GetSkirtVertexStart() const
  {
    return mSkirtVertexStart;
  }

  ITesselator::~ITesselator() = default;

  /**
   * Releases heap-backed storage for all FastVectorN lanes and rebinds each
   * lane to inline storage metadata.
   */
  CTesselator::~CTesselator()
  {
    mClipPolygonScratch.ResetStorageToInline();
    mRectIndices.ResetStorageToInline();
    mSplitWorkQueue.ResetStorageToInline();
    mCollisionRectLut.ResetStorageToInline();
    mRectCache.ResetStorageToInline();
    mGeomSolid.planes_.ResetStorageToInline();
  }

  /**
   * Builds one tier-cell AABB, optionally clips it against active frustum
   * planes, then compares tier max error against view-scaled threshold.
   */
  int CTesselator::GetIntersectionResult(
    const int x,
    const int z,
    const int tier,
    std::uint32_t* const activePlaneMask
  )
  {
    const int cellX = x << tier;
    const int cellZ = z << tier;
    if (cellX < 0 || cellZ < 0) {
      return kReject;
    }

    if (cellX >= (mField->width - 1) || cellZ >= (mField->height - 1)) {
      return kReject;
    }

    const moho::math::Vector2f tierBounds = mField->GetTierBounds(x, z, tier);

    moho::math::AxisAlignedBox3f bounds{};
    bounds.Min.x = static_cast<float>(cellX);
    bounds.Min.y = tierBounds.x;
    bounds.Min.z = static_cast<float>(cellZ);
    bounds.Max.x = static_cast<float>(cellX + (1 << tier));
    bounds.Max.y = tierBounds.y;
    bounds.Max.z = static_cast<float>(cellZ + (1 << tier));

    const float tierMaxError = mField->GetTierMaxError(tier, x, z);
    float waterElevation = mWaterElevation;
    bool crossesWaterSurface = (waterElevation >= tierBounds.x) && (tierBounds.y >= waterElevation);
    // FAF: the shore of a node is near when a water level is within its error of its height range (the sea's or a
    // body's, in the same test)
    bool nearWaterSurface =
      (waterElevation >= tierBounds.x - tierMaxError) && (tierBounds.y + tierMaxError >= waterElevation);
    // Added in our engine implementation (water bodies): a lake's shore is refined as the sea's, and a tile
    // under a lake is kept by the frustum test up to the lake's surface. (`waterElevation` is the highest
    // level of the tile's bodies after this call: it is for the frustum test below, not for the shore tests.)
    if (
      WaterBodyCrossesTile(
        cellX,
        cellZ,
        cellX + (1 << tier),
        cellZ + (1 << tier),
        tierBounds.x,
        tierBounds.y,
        tierMaxError,
        &waterElevation,
        &nearWaterSurface
      )
    ) {
      crossesWaterSurface = true;
    }

    bool inView = true;
    if (*activePlaneMask != 0u) {
      float clippedMaxY = tierBounds.y;
      if (waterElevation > clippedMaxY) {
        clippedMaxY = waterElevation;
      }
      bounds.Max.y = clippedMaxY;

      inView = mGeomSolid.Intersects(bounds, activePlaneMask);
      bounds.Max.y = tierBounds.y;
      // Added in our engine implementation (ren_ShadowGround): a hill outside the view stays while it can shade it.
      if (!inView && !(mShadowGround.active && mShadowGround.MayShadow(bounds))) {
        return kReject;
      }
    }

    const float activeShoreTessCoeff = sActiveShoreTess.active ? sActiveShoreTess.shoreCoeff : ren_ShoreTessCoeff;
    const float activeShoreTessCell = sActiveShoreTess.active ? sActiveShoreTess.shoreCell : ren_ShoreTessCell;

    const moho::math::Vector3f testCorner = SelectAabbCornerByMask(bounds, mCornerSelectionMask);
    const float baseShoreErrorCoeff = crossesWaterSurface ? ren_ShoreErrorCoeff : 1.0f;
    float shoreErrorCoeff = baseShoreErrorCoeff;
    if (nearWaterSurface) {
      shoreErrorCoeff = std::min(shoreErrorCoeff, activeShoreTessCoeff);
    }

    const Vector4f& row1 = mCam->viewport.r[1];
    const float projectedDepth = (row1.z * testCorner.z) + (row1.y * testCorner.y) + (row1.x * testCorner.x) + row1.w;
    const float depthError = projectedDepth * ren_maxViewError;

    // Added in our engine implementation (ren_ShadowGround): of ground outside the view only the shadow is seen, so its
    // shores need no finer cells, and behind the camera, where the error allowed by distance goes to nothing, this
    // height does.
    if (!inView) {
      constexpr float kShadowGroundError = 0.25f;
      return tierMaxError < std::max(depthError, kShadowGroundError) ? kAccept : kSplit;
    }

    // FAF: see ren_ShoreTessCell
    if (
      crossesWaterSurface && activeShoreTessCell > 0.0f &&
      static_cast<float>(1 << tier) > std::max(1.0f, projectedDepth * activeShoreTessCell)
    ) {
      if (sActiveShoreTess.active && tierMaxError < (baseShoreErrorCoeff * depthError)) {
        sActiveShoreTess.usedShoreCell = true;
      }
      return kSplit;
    }

    const float maxAllowedError = shoreErrorCoeff * depthError;
    if (tierMaxError < maxAllowedError) {
      return kAccept;
    }
    if (
      sActiveShoreTess.active && shoreErrorCoeff < baseShoreErrorCoeff &&
      tierMaxError < (baseShoreErrorCoeff * depthError)
    ) {
      sActiveShoreTess.usedShoreCoeff = true;
    }
    return kSplit;
  }

  /**
   * Searches split-work quadtree lanes for query coverage and accumulates
   * matching range/min-max outputs.
   */
  bool CTesselator::Tesselate(
    const std::int32_t queryX,
    const std::int32_t queryZ,
    const std::int32_t querySize,
    std::int32_t* const outRangeStart,
    std::uint32_t* const outRangeCount,
    std::int32_t* const outMinValue,
    std::int32_t* const outMaxValue
  )
  {
    *outRangeStart = 0;
    *outRangeCount = 0;

    if (mRectIndices.start_ == mRectIndices.end_) {
      return false;
    }

    const std::int32_t widthMinusOne = mField->width - 1;
    const std::int32_t heightMinusOne = mField->height - 1;
    const std::int32_t widthBit = MostSignificantBitIndexOrMinusOne(static_cast<std::uint32_t>(widthMinusOne));
    const std::int32_t heightBit = MostSignificantBitIndexOrMinusOne(static_cast<std::uint32_t>(heightMinusOne));
    const std::int32_t tierBias = AbsoluteValue(widthBit - heightBit);

    std::int32_t gridColumns = widthMinusOne / heightMinusOne;
    if (gridColumns < 1) {
      gridColumns = 1;
    }

    std::int32_t gridRows = heightMinusOne / widthMinusOne;
    if (gridRows < 1) {
      gridRows = 1;
    }

    std::int32_t tileX = 0;
    std::int32_t outerToken = 0;
    while (outerToken < gridColumns) {
      std::int32_t tileZ = 0;
      if (gridRows > 0) {
        std::int32_t rectIndexOffset = tileX;
        do {
          const std::int32_t rootNodeIndex = mRectIndices.start_[rectIndexOffset];
          if (rootNodeIndex != -1) {
            std::int32_t foundRangeStart = widthMinusOne;
            std::int32_t foundRangeCount = 0;
            std::int32_t foundMin = 0;
            std::int32_t foundMax = 0;

            const std::int32_t tierCount = HeightFieldTierCount(*mField);
            if (
              FindSplitWorkRange(
                *this,
                rootNodeIndex,
                tileX,
                tileZ,
                tierCount - tierBias,
                queryX,
                queryZ,
                querySize,
                &foundRangeStart,
                &foundRangeCount,
                &foundMin,
                &foundMax
              )
            ) {
              if (*outRangeCount == 0u) {
                *outRangeStart = foundRangeStart;
                *outRangeCount = static_cast<std::uint32_t>(foundRangeCount);
                *outMinValue = foundMin;
                *outMaxValue = foundMax;
              } else {
                std::int32_t ignoredRangeStart = foundRangeStart;
                std::int32_t appendedRangeCount = foundRangeCount;
                std::int32_t appendedMin = foundMin;
                std::int32_t appendedMax = foundMax;

                (void)FindSplitWorkRange(
                  *this,
                  rootNodeIndex,
                  tileX,
                  tileZ,
                  tierCount - tierBias,
                  queryX,
                  queryZ,
                  querySize,
                  &ignoredRangeStart,
                  &appendedRangeCount,
                  &appendedMin,
                  &appendedMax
                );

                *outRangeCount += static_cast<std::uint32_t>(appendedRangeCount);
                if (*outMinValue >= appendedMin) {
                  *outMinValue = appendedMin;
                }
                if (*outMaxValue < appendedMax) {
                  *outMaxValue = appendedMax;
                }
              }
            }
          }

          ++tileZ;
          ++rectIndexOffset;
        } while (tileZ < gridRows);
      }

      tileX = ++outerToken;
    }

    return *outRangeCount > 0u;
  }

  /**
   * Reads one cached index from the 512x512 lookup ring and validates that the
   * pointed rect still matches `(x,z)`.
   */
  std::int16_t CTesselator::GetData(
    const std::int32_t z,
    const std::int32_t x
  ) const
  {
    if (mRectCache.start_ == nullptr) {
      return -1;
    }

    const std::uint16_t index = mLookup[LookupIndex(x, z)];
    const Rect16& rect = mRectCache.start_[index];
    if (static_cast<std::int32_t>(rect.xPos) != x || static_cast<std::int32_t>(rect.zPos) != z) {
      return -1;
    }

    return static_cast<std::int16_t>(index);
  }

  /**
   * Appends three 16-bit collision-triangle indices `{i0, i1, i2}` to the tesselator's `mCollisionRectLut` FastVectorN
   * lane in a single helper.
   */
  void CTesselator::AppendCollisionTriangleIndices(
    const std::uint16_t i0,
    const std::uint16_t i1,
    const std::uint16_t i2
  )
  {
    mCollisionRectLut.PushBack(i0);
    mCollisionRectLut.PushBack(i1);
    mCollisionRectLut.PushBack(i2);
  }

  /**
   * Emits one collision-triangle fan from a polyline of vertex indices `[indexRange.begin(), indexRange.end())` rooted
   * at `baseIndex`.
   */
  std::uint16_t* EmitCollisionTriangleFanFromIndexRange(
    CTesselator* const tesselator,
    const std::uint16_t baseIndex,
    scfa::core::FastVector<std::uint16_t>* const indexRange,
    const bool forwardWinding
  )
  {
    if (tesselator == nullptr || indexRange == nullptr) {
      return nullptr;
    }

    std::uint16_t* const begin = indexRange->begin();
    const std::size_t indexCount = static_cast<std::size_t>(indexRange->end() - begin);
    if (indexCount <= 1u) {
      return begin;
    }

    if (forwardWinding) {
      for (std::size_t i = 1u; i < indexCount; ++i) {
        tesselator->AppendCollisionTriangleIndices(baseIndex, begin[i], begin[i - 1u]);
      }
    } else {
      for (std::size_t i = 1u; i < indexCount; ++i) {
        tesselator->AppendCollisionTriangleIndices(baseIndex, begin[i - 1u], begin[i]);
      }
    }

    return begin;
  }

  /**
   * Quantizes four corner points into rect-cache entries and emits one
   * two-triangle winding into the collision index lane.
   */
  std::uint16_t* CTesselator::EmitCollisionQuad(
    const moho::math::Vector3f* const corners,
    std::int32_t* const outIndexStart,
    std::uint32_t* const outIndexCount,
    std::int32_t* const outRectStart,
    std::int32_t* const outLastRectIndex
  )
  {
    static constexpr float kHeightScale = 128.0f;
    std::array<std::uint16_t, 4> cornerIndices{};

    *outRectStart = static_cast<std::int32_t>(mRectCache.Size());
    for (std::size_t i = 0; i < cornerIndices.size(); ++i) {
      const moho::math::Vector3f& corner = corners[i];
      Rect16 rect{};
      rect.xPos = static_cast<std::uint16_t>(static_cast<std::int32_t>(corner.x));
      rect.xSize = static_cast<std::uint16_t>(static_cast<std::int32_t>(corner.y * kHeightScale));
      rect.zPos = static_cast<std::uint16_t>(static_cast<std::int32_t>(corner.z));
      rect.zSize = 1u;
      cornerIndices[i] = AddRect(rect);
    }

    *outIndexStart = static_cast<std::int32_t>(mCollisionRectLut.Size());
    *outIndexCount = 6u;
    *outLastRectIndex = cornerIndices[3];

    // Publish the two-triangle winding `{c2, c1, c0}` + `{c1, c2, c3}` via the
    // shared triple-append helper.
    AppendCollisionTriangleIndices(cornerIndices[2], cornerIndices[1], cornerIndices[0]);
    AppendCollisionTriangleIndices(cornerIndices[1], cornerIndices[2], cornerIndices[3]);

    return (mCollisionRectLut.end_ != nullptr) ? (mCollisionRectLut.end_ - 1) : nullptr;
  }

  /**
   * Appends one quantized height rect to the cache vector (bounded to 65000
   * entries) and updates the lookup map index for its `(x,z)` key.
   */
  namespace
  {
    /**
     * Added in our engine implementation (ren_TerrainDecalRefresh): the end of a tesselator's terrain mesh and the
     * lookup entries the decals overwrote since. Kept beside the class. Render thread only.
     */
    struct TerrainEndMark
    {
      const CTesselator* owner = nullptr;
      std::uint64_t revision = 0;
      std::size_t rects = 0;
      std::size_t indices = 0;
      std::vector<std::pair<std::uint32_t, std::uint16_t>> undo;
    };

    std::vector<TerrainEndMark>& TerrainEndMarks()
    {
      static std::vector<TerrainEndMark> sMarks;
      return sMarks;
    }

    TerrainEndMark* FindTerrainEndMark(
      const CTesselator* const owner
    )
    {
      for (TerrainEndMark& mark : TerrainEndMarks()) {
        if (mark.owner == owner) {
          return &mark;
        }
      }
      return nullptr;
    }

    void DropTerrainEndMark(
      const CTesselator* const owner
    )
    {
      std::vector<TerrainEndMark>& marks = TerrainEndMarks();
      std::erase_if(marks, [owner](const TerrainEndMark& mark) {
        return mark.owner == owner;
      });
    }
  } // namespace

  std::int32_t CTesselator::LastRebuildPassCount() noexcept
  {
    return sLastRebuildPassCount;
  }

  void CTesselator::MarkTerrainEnd(
    const std::uint64_t revision
  )
  {
    TerrainEndMark* mark = FindTerrainEndMark(this);
    if (mark == nullptr) {
      mark = &TerrainEndMarks().emplace_back();
      mark->owner = this;
    }
    mark->revision = revision;
    mark->rects = mRectCache.Size();
    mark->indices = mCollisionRectLut.Size();
    mark->undo.clear();
  }

  bool CTesselator::ReturnToTerrainEnd(
    const std::uint64_t revision
  )
  {
    TerrainEndMark* const mark = FindTerrainEndMark(this);
    if (
      mark == nullptr || mark->revision != revision || mark->rects > mRectCache.Size() ||
      mark->indices > mCollisionRectLut.Size()
    ) {
      return false;
    }
    for (auto it = mark->undo.rbegin(); it != mark->undo.rend(); ++it) {
      mLookup[it->first] = it->second;
    }
    mark->undo.clear();
    mRectCache.resize(mark->rects, CTesselator::Rect16{});
    mCollisionRectLut.resize(mark->indices, std::uint16_t{0});
    return true;
  }

  std::uint16_t CTesselator::AddRect(
    const Rect16& rect
  )
  {
    const std::size_t count = mRectCache.Size();
    if (count >= kRectLimit) {
      return static_cast<std::uint16_t>(count - 1u);
    }

    mRectCache.PushBack(rect);
    const std::uint16_t result = static_cast<std::uint16_t>(count);
    const std::size_t slot = LookupIndex(rect.xPos, rect.zPos);
    if (!TerrainEndMarks().empty()) {
      if (TerrainEndMark* const mark = FindTerrainEndMark(this); mark != nullptr) {
        mark->undo.emplace_back(static_cast<std::uint32_t>(slot), mLookup[slot]);
      }
    }
    mLookup[slot] = result;
    return result;
  }

  /**
   * Computes scaled terrain coordinates for one tessellation cell, uses the cache when enabled, and inserts a new rect
   * from clamped heightfield sample when the lookup misses.
   */
  std::uint16_t CTesselator::GetIndexAt(
    const std::int32_t size,
    const std::int32_t x,
    const std::int32_t z
  )
  {
    const std::int32_t scale = 1 << size;
    const std::int32_t gx = x * scale;
    const std::int32_t gz = z * scale;

    if (ren_ErrorCache) {
      const std::int16_t cached = GetData(gz, gx);
      if (cached != -1) {
        return static_cast<std::uint16_t>(cached);
      }
    }

    const std::int32_t width = mField->width;
    std::int32_t clampedX = width - 1;
    if (gx < clampedX) {
      clampedX = gx;
    }
    if (clampedX < 0) {
      clampedX = 0;
    }

    std::int32_t clampedZ = mField->height - 1;
    if (gz < clampedZ) {
      clampedZ = gz;
    }
    if (clampedZ < 0) {
      clampedZ = 0;
    }

    const std::uint16_t terrainWord = mField->data[clampedX + (clampedZ * width)];
    const float quantizedHeight = static_cast<float>(terrainWord) * 0.0078125f * 128.0f;

    Rect16 rect{};
    rect.xPos = static_cast<std::uint16_t>(gx);
    rect.xSize = static_cast<std::uint16_t>(static_cast<std::int32_t>(quantizedHeight));
    rect.zPos = static_cast<std::uint16_t>(gz);
    rect.zSize = 1u;
    return AddRect(rect);
  }

  /**
   * Descends one adaptive tessellation lane while split criteria are met and
   * appends leaf index ids into `outIndices`.
   */
  std::uint16_t* CTesselator::CollectDataInRect(
    scfa::fastvector_n<std::uint16_t, 25>* const outIndices,
    const std::int32_t tier,
    std::uint32_t* const activePlaneMask,
    const std::int32_t x,
    const std::int32_t z,
    const std::int32_t w,
    const std::int32_t h,
    const std::int32_t xsize,
    const std::int32_t zsize,
    const std::int32_t xoff,
    const std::int32_t zoff
  )
  {
    const std::uint8_t tierByte = static_cast<std::uint8_t>(tier);
    if (tier > 0 && GetIntersectionResult(x, z, tier, activePlaneMask) == kSplit) {
      std::uint32_t childPlaneMask = *activePlaneMask;
      const std::int32_t doubledXSize = 2 * xsize;
      const std::int32_t doubledZSize = 2 * zsize;

      CollectDataInRect(
        outIndices, tier - 1, &childPlaneMask, w + (2 * x), h + (2 * z), w, h, doubledXSize, doubledZSize, xoff, zoff
      );

      childPlaneMask = *activePlaneMask;
      return CollectDataInRect(
        outIndices,
        tier - 1,
        &childPlaneMask,
        w + (2 * x) + xoff,
        h + (2 * z) + zoff,
        w,
        h,
        xoff + doubledXSize,
        zoff + doubledZSize,
        xoff,
        zoff
      );
    }

    const std::uint16_t index = GetIndexAt(static_cast<std::int32_t>(tierByte), xsize + xoff, zoff + zsize);
    outIndices->PushBack(index);
    return outIndices->end_ - 1;
  }

  /**
   * Shared leaf body for `TesselateTile` (see `TesselateTile`'s own address block for the two entry points that jump
   * here).
   */
  void CTesselator::TesselateLeafCell(
    const std::int32_t x,
    const std::int32_t z,
    const std::int32_t tier
  )
  {
    const std::uint16_t centerIndex = GetIndexAt(tier, x, z);

    scfa::core::FastVectorN<std::uint16_t, 25> north;
    north.PushBack(centerIndex);
    std::uint32_t northMask = mActivePlaneMask;
    CollectDataInRect(&north, tier, &northMask, x, z - 1, 0, 1, x, z, 1, 0);

    scfa::core::FastVectorN<std::uint16_t, 25> west;
    west.PushBack(centerIndex);
    std::uint32_t westMask = mActivePlaneMask;
    CollectDataInRect(&west, tier, &westMask, x - 1, z, 1, 0, x, z, 0, 1);

    scfa::core::FastVectorN<std::uint16_t, 25> south;
    south.PushBack(west[west.Size() - 1]);
    std::uint32_t southMask = mActivePlaneMask;
    CollectDataInRect(&south, tier, &southMask, x, z + 1, 0, 0, x, z + 1, 1, 0);

    scfa::core::FastVectorN<std::uint16_t, 25> east;
    east.PushBack(north[north.Size() - 1]);
    std::uint32_t eastMask = mActivePlaneMask;
    CollectDataInRect(&east, tier, &eastMask, x + 1, z, 0, 0, x + 1, z, 0, 1);

    if (north.Size() > 2 || west.Size() > 2 || east.Size() > 2 || south.Size() > 2) {
      const std::uint16_t fanCenter = GetIndexAt(tier - 1, (2 * x) + 1, (2 * z) + 1);

      for (std::size_t i = 1; i < north.Size(); ++i) {
        AppendCollisionTriangleIndices(fanCenter, north[i - 1], north[i]);
      }
      for (std::size_t i = 1; i < east.Size(); ++i) {
        AppendCollisionTriangleIndices(fanCenter, east[i - 1], east[i]);
      }

      EmitCollisionTriangleFanFromIndexRange(this, fanCenter, &south, true);
      EmitCollisionTriangleFanFromIndexRange(this, fanCenter, &west, true);
    } else {
      AppendCollisionTriangleIndices(north[0], north[1], south[1]);
      AppendCollisionTriangleIndices(north[0], south[1], south[0]);
    }
  }

  /** Rejected cells return -1 immediately. */
  std::int32_t CTesselator::TesselateTile(
    const std::int32_t x,
    const std::int32_t z,
    const std::int32_t tier,
    std::uint32_t* const activePlaneMask
  )
  {
    if (sActiveShoreTess.abortPass) {
      return -1;
    }

    SplitWorkNode node{};
    node.childTopLeftIndex = -1;
    node.childTopRightIndex = -1;
    node.childBottomLeftIndex = -1;
    node.childBottomRightIndex = -1;

    if (tier > 0) {
      const int intersection = GetIntersectionResult(x, z, tier, activePlaneMask);
      if (intersection == kReject) {
        return -1;
      }

      if (intersection == kSplit) {
        if (tier != 1) {
          std::uint32_t childMask = *activePlaneMask;
          node.childTopLeftIndex = TesselateTile(2 * x, 2 * z, tier - 1, &childMask);

          childMask = *activePlaneMask;
          node.childTopRightIndex = TesselateTile((2 * x) + 1, 2 * z, tier - 1, &childMask);

          childMask = *activePlaneMask;
          node.childBottomLeftIndex = TesselateTile(2 * x, (2 * z) + 1, tier - 1, &childMask);

          childMask = *activePlaneMask;
          node.childBottomRightIndex = TesselateTile((2 * x) + 1, (2 * z) + 1, tier - 1, &childMask);

          if (sActiveShoreTess.abortPass) {
            return -1;
          }

          const std::int32_t children[4] = {
            node.childTopLeftIndex, node.childTopRightIndex, node.childBottomLeftIndex, node.childBottomRightIndex
          };

          node.rangeStart = -1;
          node.rangeCount = 0;
          for (const std::int32_t child : children) {
            if (child != -1) {
              if (node.rangeStart == -1) {
                node.rangeStart = mSplitWorkQueue[child].rangeStart;
              }
              node.rangeCount += mSplitWorkQueue[child].rangeCount;
            }
          }

          if (node.rangeStart == -1) {
            return -1;
          }
        } else {
          node.rangeStart = static_cast<std::int32_t>(mCollisionRectLut.Size());
          EmitTileSubdivisionFan(*this, 2 * x, 2 * z);
          node.rangeCount = static_cast<std::int32_t>(mCollisionRectLut.Size()) - node.rangeStart;
        }
      } else {
        node.rangeStart = static_cast<std::int32_t>(mCollisionRectLut.Size());
        TesselateLeafCell(x, z, tier);
        node.rangeCount = static_cast<std::int32_t>(mCollisionRectLut.Size()) - node.rangeStart;
      }
    } else {
      node.rangeStart = static_cast<std::int32_t>(mCollisionRectLut.Size());
      TesselateLeafCell(x, z, tier);
      node.rangeCount = static_cast<std::int32_t>(mCollisionRectLut.Size()) - node.rangeStart;
    }

    if (
      sActiveShoreTess.active && sActiveShoreTess.CanRelaxCurrentPass() &&
      GetRectCacheCount() > kTerrainShoreVertexBudget
    ) {
      sActiveShoreTess.abortPass = true;
      return -1;
    }

    std::int32_t minValue = std::numeric_limits<std::int32_t>::max();
    std::int32_t maxValue = 0;
    const std::uint16_t* const collisionData = GetCollisionIndexData();
    for (std::int32_t i = node.rangeStart; i < node.rangeStart + node.rangeCount; ++i) {
      const std::int32_t value = collisionData[i];
      if (minValue >= value) {
        minValue = value;
      }
      if (maxValue < value) {
        maxValue = value;
      }
    }
    node.minValue = minValue;
    node.maxValue = maxValue;

    mSplitWorkQueue.PushBack(node);
    return static_cast<std::int32_t>(mSplitWorkQueue.Size()) - 1;
  }

  /**
   * Emits one skirt strip along a tile-block edge: seeds a local index chain with the edge's center vertex, collects
   * the edge's boundary indices, builds a matching height-clamped skirt chain via `AppendSkirtSampleRects`.
   */
  void CTesselator::TesselateData(
    const std::int32_t tier,
    const std::int32_t x,
    const std::int32_t z,
    const std::int32_t w,
    const std::int32_t h,
    const std::int32_t xsize,
    const std::int32_t zsize,
    const std::int32_t xoff,
    const std::int32_t zoff
  )
  {
    const std::uint16_t centerIndex = GetIndexAt(tier, xsize, zsize);

    scfa::core::FastVectorN<std::uint16_t, 25> edgeIndices;
    edgeIndices.PushBack(centerIndex);
    std::uint32_t planeMask = mActivePlaneMask;
    CollectDataInRect(&edgeIndices, tier, &planeMask, x, z, w, h, xsize, zsize, xoff, zoff);

    scfa::core::FastVectorN<std::uint16_t, 25> skirtIndices;
    AppendSkirtSampleRects(*this, edgeIndices, skirtIndices);

    for (std::size_t i = 1; i < edgeIndices.Size(); ++i) {
      AppendCollisionTriangleIndices(skirtIndices[i - 1], skirtIndices[i], edgeIndices[i]);
      AppendCollisionTriangleIndices(skirtIndices[i - 1], edgeIndices[i], edgeIndices[i - 1]);
    }
  }

  /**
   * Per-frame tessellation rebuild - see the header for the full summary. Field-offset citations: corner-selection mask
   * write, active-plane mask write (immediately after it, computed from the now-refreshed plane count).
   */
  void CTesselator::Rebuild(
    GeomCamera3* const camera,
    IWldTerrainRes* const terrainResource
  )
  {
    DropTerrainEndMark(this); // Added in our engine implementation (ren_TerrainDecalRefresh): the mesh is made again

    CHeightField* const field = terrainResource->GetHeightField();
    mWaterElevation = terrainResource->IsWaterEnabled() ? terrainResource->GetWaterElevation() : -10000.0f;
    sTesselatorMap = terrainResource->mMap;

    const std::int32_t tierCount = HeightFieldTierCount(*field);
    const moho::math::AxisAlignedBox3f terrainBounds = field->GetTierBox(0, 0, tierCount);
    mMinY = terrainBounds.Min.y;

    mCam = camera;

    const float inverseViewZX = -0.0f - camera->inverseView.r[2].x;
    const float inverseViewZY = -0.0f - camera->inverseView.r[2].y;
    const float inverseViewZZ = -0.0f - camera->inverseView.r[2].z;
    mCornerSelectionMask = (std::bit_cast<std::uint32_t>(inverseViewZX) >> 31) |
      (2u *
       ((std::bit_cast<std::uint32_t>(inverseViewZY) >> 31) |
        (2u * (std::bit_cast<std::uint32_t>(inverseViewZZ) >> 31))));

    mGeomSolid = camera->solid2;
    mActivePlaneMask = (1u << mGeomSolid.planes_.Size()) - 1u;
    mShadowGround = ShadowGroundRegion(*camera, *field, terrainResource->GetSunDirection());

    // the heightfield's own (0, 0) corner, not a clamped far corner.
    const float baselineHeight = static_cast<float>(mField->data[0]) * 0.0078125f;

    Rect16 baselineRect{};
    baselineRect.xPos = 0;
    baselineRect.xSize = static_cast<std::uint16_t>(static_cast<std::int32_t>(baselineHeight * 128.0f));
    baselineRect.zPos = 0;
    baselineRect.zSize = 1;

    const std::int32_t widthMinusOne = mField->width - 1;
    const std::int32_t heightMinusOne = mField->height - 1;
    const std::int32_t widthBit = MostSignificantBitIndexOrMinusOne(static_cast<std::uint32_t>(widthMinusOne));
    const std::int32_t heightBit = MostSignificantBitIndexOrMinusOne(static_cast<std::uint32_t>(heightMinusOne));
    const std::int32_t tierBias = AbsoluteValue(widthBit - heightBit);

    std::int32_t gridColumns = widthMinusOne / heightMinusOne;
    if (gridColumns < 1) {
      gridColumns = 1;
    }
    std::int32_t gridRows = heightMinusOne / widthMinusOne;
    if (gridRows < 1) {
      gridRows = 1;
    }

    mRectCache.ResetStorageToInline();
    mCollisionRectLut.ResetStorageToInline();
    mSplitWorkQueue.ResetStorageToInline();
    mRectIndices.ResetStorageToInline();

    const bool hasWater =
      terrainResource->IsWaterEnabled() || (sTesselatorMap != nullptr && sTesselatorMap->HasWaterBodies());
    const bool trackShoreBudget = hasWater && (ren_ShoreTessCell > 0.0f || ren_ShoreTessCoeff < 1.0f);
    const ScopedActiveShoreTess activeShoreGuard(trackShoreBudget);
    sLastRebuildPassCount = 0;

    for (;;) {
      ++sLastRebuildPassCount;
      std::fill(std::begin(mLookup), std::end(mLookup), std::uint16_t{0});
      mRectCache.PushBack(baselineRect);
      sActiveShoreTess.BeginPass();

      for (std::int32_t blockX = 0; blockX < gridColumns && !sActiveShoreTess.abortPass; ++blockX) {
        for (std::int32_t blockZ = 0; blockZ < gridRows && !sActiveShoreTess.abortPass; ++blockZ) {
          std::uint32_t planeMask = mActivePlaneMask;
          const std::int32_t tier = HeightFieldTierCount(*mField) - tierBias;
          const std::int32_t nodeIndex = TesselateTile(blockX, blockZ, tier, &planeMask);
          mRectIndices.PushBack(nodeIndex);
        }
      }

      // Added in our engine implementation (ren_ShadowGround): the ground in view comes first where there's no room for
      // what only shades it.
      if (mShadowGround.active && (sActiveShoreTess.abortPass || mRectCache.Size() >= kRectLimit)) {
        mShadowGround.active = false;
      } else if (!sActiveShoreTess.abortPass) {
        break;
      } else {
        sActiveShoreTess.StepBack();
      }
      mRectCache.Clear();
      mCollisionRectLut.Clear();
      mSplitWorkQueue.Clear();
      mRectIndices.Clear();
    }

    mSkirtIndexStart = GetCollisionIndexCount();
    mSkirtVertexStart = GetRectCacheCount();

    for (std::int32_t blockX = 0; blockX < gridColumns; ++blockX) {
      for (std::int32_t blockZ = 0; blockZ < gridRows; ++blockZ) {
        const std::int32_t tier = HeightFieldTierCount(*mField) - tierBias;

        if (blockZ == 0) {
          TesselateData(tier, blockX, 0, 0, 0, blockX, 0, 1, 0);
        }
        if (blockX == 0) {
          TesselateData(tier, 0, blockZ, 0, 0, 0, blockZ, 0, 1);
        }
        if (blockX == gridColumns - 1) {
          TesselateData(tier, blockX, blockZ, 1, 0, blockX + 1, blockZ, 0, 1);
        }
        if (blockZ == gridRows - 1) {
          TesselateData(tier, blockX, blockZ, 0, 1, blockX, blockZ + 1, 1, 0);
        }
      }
    }
  }

  /**
   * Walks the same width/height-ratio tile grid as `Tesselate()` (matching its `gridColumns`/`gridRows`/`tierBias`
   * derivation exactly).
   */
  bool CTesselator::CollectClippedCollisionIndicesInRect(
    const std::int32_t queryXMin,
    const std::int32_t queryZMin,
    const std::int32_t queryXMax,
    const std::int32_t queryZMax,
    std::int32_t* const outBaselineIndexCount,
    std::uint32_t* const outAddedIndexCount,
    std::int32_t* const outMinRectIndex,
    std::int32_t* const outMaxRectIndex
  )
  {
    const std::int32_t widthMinusOne = mField->width - 1;
    const std::int32_t heightMinusOne = mField->height - 1;
    const std::int32_t widthBit = MostSignificantBitIndexOrMinusOne(static_cast<std::uint32_t>(widthMinusOne));
    const std::int32_t heightBit = MostSignificantBitIndexOrMinusOne(static_cast<std::uint32_t>(heightMinusOne));
    const std::int32_t tierBias = AbsoluteValue(widthBit - heightBit);

    *outBaselineIndexCount = static_cast<std::int32_t>(mCollisionRectLut.Size());
    *outMinRectIndex = std::numeric_limits<std::int32_t>::max();
    *outMaxRectIndex = 0;

    std::int32_t gridColumns = widthMinusOne / heightMinusOne;
    if (gridColumns < 1) {
      gridColumns = 1;
    }
    std::int32_t gridRows = heightMinusOne / widthMinusOne;
    if (gridRows < 1) {
      gridRows = 1;
    }

    const std::int32_t tierCount = HeightFieldTierCount(*mField);

    for (std::int32_t tileX = 0; tileX < gridColumns; ++tileX) {
      for (std::int32_t tileZ = 0; tileZ < gridRows; ++tileZ) {
        const std::int32_t rootNodeIndex = mRectIndices[tileX + tileZ];
        if (rootNodeIndex != -1) {
          CollectSplitWorkRangeInRect(
            *this,
            rootNodeIndex,
            tileX,
            tileZ,
            tierCount - tierBias,
            queryXMin,
            queryZMin,
            queryXMax,
            queryZMax,
            outMinRectIndex,
            outMaxRectIndex
          );
        }
      }
    }

    *outAddedIndexCount =
      static_cast<std::uint32_t>(mCollisionRectLut.Size()) - static_cast<std::uint32_t>(*outBaselineIndexCount);
    if (*outMinRectIndex == std::numeric_limits<std::int32_t>::max()) {
      *outMinRectIndex = 0;
    }
    return *outAddedIndexCount > 0u;
  }
} // namespace moho
