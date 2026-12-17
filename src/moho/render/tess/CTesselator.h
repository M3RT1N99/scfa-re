// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
#pragma once

#include <cstddef>
#include <cstdint>

#include "scfa/core/containers/FastVector.h"
#include "moho/collision/CGeomSolid3.h"
#include "moho/render/ShadowCasterRegion.h"
#include "moho/render/camera/GeomCamera3.h"
#include "moho/sim/STIMap.h"

namespace moho
{
  class IWldTerrainRes;

  // Soft vertex budget for CTesselator shore tessellation so skirt and decals retain headroom below kRectLimit
  // (65000).
  inline constexpr std::int32_t kTerrainShoreVertexBudget = 58000;

  /**
   * The tesselator interface: its destructor in slot 0 and `_purecall` in the other
   * 11. It has no fields, so `CTesselator`'s start right behind the vfptr
   * although the whole object is 8-aligned (through its `CGeomSolid3`).
   */
  class ITesselator
  {
  public:
    struct Rect16
    {
      std::uint16_t xPos;
      std::uint16_t xSize;
      std::uint16_t zPos;
      std::uint16_t zSize;
    };

    virtual ~ITesselator();

    virtual void Rebuild(GeomCamera3* camera, IWldTerrainRes* terrainResource) = 0;
    [[nodiscard]] virtual Rect16* GetRectCacheData() const = 0;
    [[nodiscard]] virtual std::uint16_t* GetCollisionIndexData() const = 0;
    [[nodiscard]] virtual std::int32_t GetRectCacheCount() const = 0;
    [[nodiscard]] virtual std::int32_t GetCollisionIndexCount() const = 0;
    [[nodiscard]] virtual std::int32_t GetSkirtIndexStart() const = 0;
    [[nodiscard]] virtual std::int32_t GetSkirtVertexStart() const = 0;
    virtual bool CollectClippedCollisionIndicesInRect(
      std::int32_t queryXMin,
      std::int32_t queryZMin,
      std::int32_t queryXMax,
      std::int32_t queryZMax,
      std::int32_t* outBaselineIndexCount,
      std::uint32_t* outAddedIndexCount,
      std::int32_t* outMinRectIndex,
      std::int32_t* outMaxRectIndex
    ) = 0;
    [[nodiscard]] virtual float GetHeightScale() const = 0;
    [[nodiscard]] virtual bool Tesselate(
      std::int32_t queryX,
      std::int32_t queryZ,
      std::int32_t querySize,
      std::int32_t* outRangeStart,
      std::uint32_t* outRangeCount,
      std::int32_t* outMinValue,
      std::int32_t* outMaxValue
    ) = 0;
    virtual std::uint16_t* EmitCollisionQuad(
      const moho::math::Vector3f* corners,
      std::int32_t* outIndexStart,
      std::uint32_t* outIndexCount,
      std::int32_t* outRectStart,
      std::int32_t* outLastRectIndex
    ) = 0;
  };

  class CTesselator : public ITesselator
  {
  public:
    struct SplitWorkNode
    {
      std::int32_t rangeStart;
      std::int32_t rangeCount;
      std::int32_t minValue;
      std::int32_t maxValue;
      std::int32_t childTopLeftIndex;
      std::int32_t childTopRightIndex;
      std::int32_t childBottomLeftIndex;
      std::int32_t childBottomRightIndex;
    };

    /**
     * Releases heap-backed storage for all FastVectorN lanes and rebinds them
     * to their inline buffers before unwinding base object state.
     */
    ~CTesselator() override;

    /**
     * Primary vtable slot 1. Per-frame tessellation rebuild. Resets every cache lane to empty, derives the
     * view-relative corner-selection mask and the frustum active-plane-clip mask from the camera.
     */
    void Rebuild(GeomCamera3* camera, IWldTerrainRes* terrainResource) override;

    /**
     * Hands back the quantized terrain-vertex rect cache. The terrain renderers memcpy it straight into the terrain
     * vertex stream.
     */
    [[nodiscard]] Rect16* GetRectCacheData() const override;

    /**
     * Hands back the triangle-index lane that indexes the rect cache; copied into the terrain index sheet and scanned
     * for the skirt's base vertex.
     */
    [[nodiscard]] std::uint16_t* GetCollisionIndexData() const override;

    /**
     * Primary vtable slot 4.
     *
     * Element count of the rect cache.
     */
    [[nodiscard]] std::int32_t GetRectCacheCount() const override;

    /**
     * Primary vtable slot 5.
     *
     * Element count of the triangle-index lane (16-bit elements).
     */
    [[nodiscard]] std::int32_t GetCollisionIndexCount() const override;

    /**
     * Primary vtable slot 6.
     *
     * Index at which the terrain skirt's triangle indices start.
     */
    [[nodiscard]] std::int32_t GetSkirtIndexStart() const override;

    /**
     * Primary vtable slot 7.
     *
     * Rect-cache index at which the terrain skirt's vertices start.
     */
    [[nodiscard]] std::int32_t GetSkirtVertexStart() const override;

    /**
     * Primary vtable slot 8.
     *
     * Walks the same width/height-ratio tile grid as `Tesselate()`, and for
     * every occupied tile descends `mSplitWorkQueue` to gather every
     * split-work leaf overlapping the query rect
     * `[queryXMin,queryXMax] x [queryZMin,queryZMax]` into
     * `mCollisionRectLut` - either verbatim (cached leaf indices) or clipped
     * against the rect when `ren_ClipDecals` requests it - reporting the
     * touched `mCollisionRectLut` index delta plus the touched `mRectCache`
     * vertex-index range.
     */
    /**
     * Added in our engine implementation (ren_TerrainDecalRefresh): remembers the end of the terrain's own mesh after
     * Rebuild and its skirt.
     */
    void MarkTerrainEnd(std::uint64_t revision);

    /**
     * Added in our engine implementation: cuts the buffers back to that mark and undoes the decals' lookup changes, so
     * the decals can be added again over the same terrain mesh.
     */
    [[nodiscard]] bool ReturnToTerrainEnd(std::uint64_t revision);

    /**
     * Added in our engine implementation (shore tessellation vertex budget): number of tile passes the last `Rebuild`
     * ran on this thread.
     */
    [[nodiscard]] static std::int32_t LastRebuildPassCount() noexcept;

    bool CollectClippedCollisionIndicesInRect(
      std::int32_t queryXMin,
      std::int32_t queryZMin,
      std::int32_t queryXMax,
      std::int32_t queryZMax,
      std::int32_t* outBaselineIndexCount,
      std::uint32_t* outAddedIndexCount,
      std::int32_t* outMinRectIndex,
      std::int32_t* outMaxRectIndex
    ) override;

    /**
     * Returns the fixed terrain height quantization scale (1/128) bound into the
     * terrain effect's `HeightScale` shader var by the terrain renderers.
     */
    [[nodiscard]] float GetHeightScale() const override;

    /**
     * Resolves one query rectangle against split-work quadtree lanes and
     * accumulates matching output ranges/min-max lanes.
     */
    [[nodiscard]] bool Tesselate(
      std::int32_t queryX,
      std::int32_t queryZ,
      std::int32_t querySize,
      std::int32_t* outRangeStart,
      std::uint32_t* outRangeCount,
      std::int32_t* outMinValue,
      std::int32_t* outMaxValue
    ) override;

    /**
     * Emits four quantized rect-cache entries from one quad corner array and
     * appends six triangle-index words to the collision index lane.
     */
    std::uint16_t* EmitCollisionQuad(
      const moho::math::Vector3f* corners,
      std::int32_t* outIndexStart,
      std::uint32_t* outIndexCount,
      std::int32_t* outRectStart,
      std::int32_t* outLastRectIndex
    ) override;

    /**
     * Binds the source heightfield and initializes all inline fastvector
     * storage lanes used by terrain tessellation.
     */
    explicit CTesselator(CHeightField* field);

    /**
     * Classifies one terrain-tier cell as reject/split/accept for adaptive
     * tesselation by combining frustum intersection and projected error.
     */
    [[nodiscard]] int GetIntersectionResult(int x, int z, int tier, std::uint32_t* activePlaneMask);

    /**
     * Reads one 16-bit cache index from the 512x512 ring map and validates
     * that the pointed rect still belongs to `(x,z)`.
     */
    [[nodiscard]] std::int16_t GetData(std::int32_t z, std::int32_t x) const;

    /**
     * Returns one rect-cache index for `(x,z)` at `size` scale, inserting a
     * new quantized terrain-height rect when the cache misses.
     */
    [[nodiscard]] std::uint16_t GetIndexAt(std::int32_t size, std::int32_t x, std::int32_t z);

    /**
     * Recursively subdivides one tier cell while frustum/error tests request splitting, and appends the leaf rect
     * indices into `outIndices`.
     */
    std::uint16_t* CollectDataInRect(
      scfa::fastvector_n<std::uint16_t, 25>* outIndices,
      std::int32_t tier,
      std::uint32_t* activePlaneMask,
      std::int32_t x,
      std::int32_t z,
      std::int32_t w,
      std::int32_t h,
      std::int32_t xsize,
      std::int32_t zsize,
      std::int32_t xoff,
      std::int32_t zoff
    );

    /**
     * Appends one rect to the cache vector (bounded to 65000 entries) and
     * updates the 512x512 lookup map with the new index.
     */
    [[nodiscard]] std::uint16_t AddRect(const Rect16& rect);

    /**
     * Appends three 16-bit collision-triangle indices to `mCollisionRectLut` in one shared helper; used by
     * `EmitCollisionQuad` to publish the two triangles of a quad winding.
     */
    void AppendCollisionTriangleIndices(std::uint16_t i0, std::uint16_t i1, std::uint16_t i2);

    /** Recursive quadtree tile step. */
    [[nodiscard]] std::int32_t
    TesselateTile(std::int32_t x, std::int32_t z, std::int32_t tier, std::uint32_t* activePlaneMask);

    /**
     * Shared leaf body for `TesselateTile`'s accept and depth-exhausted paths (inlined at both entry points rather than
     * split out as its own binary function).
     */
    void TesselateLeafCell(std::int32_t x, std::int32_t z, std::int32_t tier);

    /**
     * Emits one skirt strip along one edge of a heightfield tile block: seeds a local index chain with the edge's
     * center vertex, collects the edge's boundary indices via `CollectDataInRect`.
     */
    void TesselateData(
      std::int32_t tier,
      std::int32_t x,
      std::int32_t z,
      std::int32_t w,
      std::int32_t h,
      std::int32_t xsize,
      std::int32_t zsize,
      std::int32_t xoff,
      std::int32_t zoff
    );

    CHeightField* mField;
    GeomCamera3* mCam;
    std::uint32_t mWorkFlags;
    CGeomSolid3 mGeomSolid;
    std::uint32_t mActivePlaneMask;
    /** Added in our engine implementation (ren_ShadowGround): the ground outside the view that shades it is kept. */
    ShadowCasterRegion mShadowGround;
    std::uint32_t mCornerSelectionMask;
    float mWaterElevation;
    float mMinY;
    scfa::core::FastVectorN<Rect16, 65000> mRectCache;
    scfa::core::FastVectorN<std::uint16_t, 25> mCollisionRectLut;

    /**
     * Index into `mCollisionRectLut` at which the terrain skirt's indices
     * begin, and the matching `mRectCache` vertex index.
     *
     * Both are snapshots taken by `Tesselate` once the main terrain surface has
     * been emitted and before the skirt goes in:
     *
     * The terrain renderers read them back through GetSkirtIndexStart() /
     * GetSkirtVertexStart() to derive the skirt draw range.
     */
    std::int32_t mSkirtIndexStart = 0;
    std::int32_t mSkirtVertexStart = 0;
    scfa::core::FastVectorN<SplitWorkNode, 10000> mSplitWorkQueue;
    scfa::core::FastVectorN<std::int32_t, 32> mRectIndices;

    /**
     * Scratch polygon buffer for the decal/collision clip pipeline
     * (`CollectClippedCollisionIndicesInRect`'s callees): reused every
     * clipped triangle to accumulate the Sutherland-Hodgman clip result
     * before it is fanned back into `mRectCache`/`mCollisionRectLut`.
     *
     * Was previously modelled as `FastVectorN<int32_t, 18>` ("mScratch") - same
     * total byte size (0x48 inline), but the wrong element type.
     */
    scfa::core::FastVectorN<moho::math::Vector3f, 6> mClipPolygonScratch;
    std::uint16_t mLookup[0x40000];
  };
} // namespace moho
