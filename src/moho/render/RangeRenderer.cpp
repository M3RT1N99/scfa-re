// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
#include "moho/render/RangeRenderer.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <limits>
#include <new>
#include <stdexcept>
#include <string_view>
#include <utility>
#include <vector>

#include "scfa/gal/Effect.hpp"
#include "scfa/gal/EffectTechnique.hpp"
#include "scfa/gal/EffectVariable.hpp"
#include "scfa/gal/IndexBuffer.hpp"
#include "scfa/gal/VertexBuffer.hpp"
#include "scfa/gal/Device.hpp"
#include "scfa/gal/DeviceContext.hpp"
#include "scfa/gal/DrawIndexedContext.hpp"
#include "scfa/gal/Head.hpp"
#include "scfa/gal/RenderProfiler.h"
#include "scfa/gal/IndexBufferContext.hpp"
#include "scfa/gal/VertexBufferContext.hpp"
#include "moho/app/AppRuntimeTypes.h"
#include "moho/entity/EntityCategoryLookupResolver.h"
#include "moho/entity/EntityCategoryReflection.h"
#include "moho/entity/REntityBlueprint.h"
#include "moho/entity/UserEntity.h"
#include "moho/misc/ID3DDeviceResources.h"
#include "moho/misc/RangeExtractor.h"
#include "moho/misc/StartupHelpers.h"
#include "moho/render/camera/CameraImpl.h"
#include "moho/render/camera/GeomCamera3.h"
#include "moho/render/d3d/CD3DDevice.h"
#include "moho/render/d3d/CD3DEffectTechnique.h"
#include "moho/render/d3d/ShaderVar.h"
#include "moho/render/RangeFieldRenderer.h"
#include "moho/render/RangeGpuRenderer.h"
#include "moho/render/RangeRendererStartupRegistrations.h"
#include "moho/render/RenderScale.h"
#include "moho/render/WRenViewport.h"
#include "moho/resource/blueprints/RUnitBlueprint.h"
#include "moho/sim/CWldMap.h"
#include "moho/sim/CWldSession.h"
#include "moho/sim/SFootprint.h"
#include "moho/sim/UserArmy.h"
#include "moho/ui/GriffSkirts.h"
#include "scfa/core/containers/Rect2.h"
#include "moho/unit/core/IUnit.h"
#include "moho/unit/core/UserUnit.h"

namespace
{
  using RangeExtractionPayloadVector = fa::vector<moho::SRangeExtractionPayload>;

  constexpr std::uint32_t kRangeRingSegmentCount = 45u;
  constexpr std::uint32_t kRangeVertexCount = kRangeRingSegmentCount * 4u; // 180
  constexpr std::uint32_t kRangeIndexCount = kRangeRingSegmentCount * 24u; // 1080

  constexpr std::uint32_t kPrimaryVertexStrideBytes = 20u;
  constexpr std::uint32_t kDynamicVertexCapacity = 1000u;
  constexpr std::uint32_t kDynamicVertexStrideBytes = 16u;

  constexpr float kRangeAngleStepRadians = 0.13962634f; // 2*pi/45

  /**
   * Added in our engine implementation (`range_ViewCull`): the vertical extent
   * `RangeRenderer::Init` last gave the ring template (`patch_minMapHeight` /
   * `patch_maxMapHeight` then), so the culling below matches the volumes "Cast"
   * actually draws.
   */
  float sRingTemplateLowerHeight = 0.0f;
  float sRingTemplateUpperHeight = 0.0f;
  bool sRingTemplateHeightsKnown = false;

  /**
   * Added in our engine implementation (`ren_GpuRanges`): how many ring templates
   * `RangeRenderer::Init` has written (`RangeRenderer::TemplateGeneration`).
   */
  std::atomic<std::uint64_t> sRangeTemplateGeneration{0U};

  /**
   * Resolves one `"range"` D3D effect from device resources and returns
   * its base GAL effect handle.
   */
  [[nodiscard, maybe_unused]] std::shared_ptr<scfa::gal::Effect> AcquireRangeRingBaseEffect()
  {
    moho::ID3DDeviceResources* const resources = moho::D3D_GetDevice()->GetResources();
    moho::CD3DEffect* const effect = resources->FindEffect("range");
    return effect->GetBaseEffect();
  }

  struct RangeRingGeometryBuildState
  {
    float innerThicknessOffset;
    float outerThicknessOffset;
    RangeExtractionPayloadVector* fillPayloads;
    RangeExtractionPayloadVector* edgePayloads;
  };

  /**
   * Expands one source range entry into render payload lanes: - 1 fill ring payload - 2 edge ring payloads (inner and
   * outer edge)
   */
  void BuildRingPayloadEntry(
    RangeRingGeometryBuildState& state,
    const moho::SRangeExtractionPayload& sourcePayload
  )
  {
    moho::SRangeExtractionPayload fillPayload = sourcePayload;
    fillPayload.innerRadius =
      (sourcePayload.innerRadius <= 0.0f) ? 0.0f : (sourcePayload.innerRadius + state.innerThicknessOffset);
    fillPayload.outerRadius = sourcePayload.outerRadius - state.outerThicknessOffset;
    state.fillPayloads->push_back(fillPayload);

    moho::SRangeExtractionPayload innerEdgePayload = sourcePayload;
    innerEdgePayload.outerRadius = sourcePayload.innerRadius + state.innerThicknessOffset;
    state.edgePayloads->push_back(innerEdgePayload);

    moho::SRangeExtractionPayload outerEdgePayload = sourcePayload;
    outerEdgePayload.innerRadius = sourcePayload.outerRadius - state.outerThicknessOffset;
    outerEdgePayload.outerRadius = sourcePayload.outerRadius;
    state.edgePayloads->push_back(outerEdgePayload);
  }

  /**
   * Builds fill + edge payload vectors for one half-open input entry range.
   */
  void BuildRingPayloadBuffers(
    RangeRingGeometryBuildState& state,
    const moho::SRangeExtractionPayload* entryBegin,
    const moho::SRangeExtractionPayload* entryEnd
  )
  {
    for (const moho::SRangeExtractionPayload* entry = entryBegin; entry != entryEnd; ++entry) {
      BuildRingPayloadEntry(state, *entry);
    }
  }

  /**
   * Reserves one contiguous dynamic ring-vertex slice (16-byte stride) inside the renderer's 1000-vertex dynamic vertex
   * buffer.
   */
  bool ReserveDynamicRingVertexSlice(
    const std::uint32_t requestedVertexCount,
    void** const outVertexWriteBase,
    moho::RangeRenderer& rangeRenderer,
    std::uint32_t* const outPreviousVertexCount
  ) noexcept
  {
    scfa::gal::VertexBuffer* const vertexBuffer = rangeRenderer.mDynamicVertexBuffer.get();
    if (outVertexWriteBase == nullptr || vertexBuffer == nullptr) {
      return false;
    }

    constexpr std::uint32_t kDynamicVertexLimit = 1000u;
    constexpr std::uint32_t kDynamicVertexStrideBytes = 16u;

    const std::uint32_t used = rangeRenderer.mDynamicRingVertexCount;
    if (used + requestedVertexCount < kDynamicVertexLimit) {
      void* const writeBase = vertexBuffer->Lock(
        used * kDynamicVertexStrideBytes,
        requestedVertexCount * kDynamicVertexStrideBytes,
        scfa::gal::MohoD3DLockFlags::NoOverwrite
      );
      *outVertexWriteBase = writeBase;
      if (writeBase != nullptr) {
        if (outPreviousVertexCount != nullptr) {
          *outPreviousVertexCount = rangeRenderer.mDynamicRingVertexCount;
        }
        rangeRenderer.mDynamicRingVertexCount += requestedVertexCount;
        return true;
      }
      return false;
    }

    if (requestedVertexCount > kDynamicVertexLimit) {
      return false;
    }

    rangeRenderer.mDynamicRingVertexCount = requestedVertexCount;
    if (outPreviousVertexCount != nullptr) {
      *outPreviousVertexCount = 0u;
    }

    void* const writeBase =
      vertexBuffer->Lock(0u, requestedVertexCount * kDynamicVertexStrideBytes, scfa::gal::MohoD3DLockFlags::Discard);
    *outVertexWriteBase = writeBase;
    return writeBase != nullptr;
  }

  constexpr std::uint32_t kDynamicVertexBatchLimit = 1000u;

  /**
   * Batch size under `range_StencilFlush` (FAF FA-Binary-Patches #149, range
   * ring stencil overflow), for both the fill and the edge loop.
   *
   * "Cast" (range.fx) counts ring volumes per pixel with wrapping incr/decr
   * under `StencilWriteMask = 0x7F`, so the count is kept mod 128. Every
   * payload is one annulus volume, worth +1 inside it, so 127 is the largest
   * batch whose covered pixels can never wrap to 0.
   *
   * Fill: a pixel under exactly 128 (or 256, ...) fill rings ended at 0 and
   * "RangeMask" (frame.fx, passes on low bits != 0) left it unmarked, so dense
   * clusters showed ring outlines inside the merged area. A "RangeMask" pass
   * after each batch moves the covered pixels to bit 7, which "Cast" skips.
   *
   * Edge: the same wrap drops the outline wherever exactly 128 (or 256, ...)
   * outline bands meet outside every fill - units stacked on one spot share
   * one band. #149 left this loop alone. Bit 7 cannot hold edge pixels
   * ("RangeFill" paints every bit-7 pixel), so each edge batch is burned
   * before its pixels are moved to bit 7; that needs "RangeFill" to run
   * before the edge loop instead of after it, which draws the same image:
   * "Cast" writes no colour, "RangeFill" only touches pixels that were bit 7
   * before the edge loop, and "RangeBurn" overwrites (`one`/`zero`), so a
   * pixel burned twice is the same as once.
   */
  constexpr std::uint32_t kStencilSafeBatchLimit = 127u;

  /** The "frame" effect's shader-variable slot for the fill/burn ring color. */
  [[nodiscard]] moho::ShaderVar& GetFrameRangeColorShaderVar()
  {
    static moho::ShaderVar shaderVar{};
    static const bool registered = (moho::RegisterShaderVar("rangeColor", &shaderVar, "frame"), true);
    (void)registered;
    return shaderVar;
  }

  /** Modelled here as an explicit parameter rather than relying on caller register state. */
  void DrawRangeRingBatch(
    const moho::GeomCamera3& cameraView,
    moho::RangeRenderer& rangeRenderer,
    const std::uint32_t vertexCount,
    const int dynamicStreamStartVertex
  )
  {
    auto* const device = scfa::gal::Device::GetInstance();

    std::shared_ptr<scfa::gal::Effect> effect = AcquireRangeRingBaseEffect();
    std::shared_ptr<scfa::gal::EffectTechnique> castTechnique = effect->GetTechnique("Cast");
    std::shared_ptr<scfa::gal::EffectVariable> viewMatrixVar = effect->GetVariable("viewMatrix");
    std::shared_ptr<scfa::gal::EffectVariable> projMatrixVar = effect->GetVariable("projMatrix");

    // `range.fx` declares both `viewMatrix` and `projMatrix` as its own globals,
    // so both have to be pushed - the device's matrices are a different effect's
    // state and do not reach this one. An earlier pass read the first of those
    // as `EffectD3D9::OnReset()` and dropped the view matrix, which left
    // `viewMatrix` at whatever the effect loaded with and transformed every ring
    // out of frame.
    viewMatrixVar->SetMatrix4x4(&cameraView.view);
    projMatrixVar->SetMatrix4x4(&cameraView.projection);

    device->SetVertexDeclaration(rangeRenderer.mGeometry.mVertexFormat);
    // Stream 0 (static ring-template geometry) is bound with an indexed-data
    // frequency of `vertexCount` - this batch's instance count - matching the
    // standard D3D9 hardware-instancing idiom for a per-vertex template stream
    // shared across many instances. Stream 1 (this batch's dynamic per-instance
    // data) steps once per instance (frequency 1) starting at
    // `dynamicStreamStartVertex`.
    constexpr std::uint32_t kD3DStreamSourceIndexedData = 0x40000000u;
    device->SetVertexBuffer(
      0, rangeRenderer.mGeometry.mVertexBuffer, static_cast<int>(kD3DStreamSourceIndexedData | vertexCount), 0
    );
    device->SetVertexBuffer(1, rangeRenderer.mDynamicVertexBuffer, 1, dynamicStreamStartVertex);
    device->SetBufferIndices(rangeRenderer.mGeometry.mIndexBuffer);

    const int passCount = castTechnique->BeginTechnique();
    for (int pass = 0; pass < passCount; ++pass) {
      castTechnique->BeginPass(pass);
      scfa::gal::DrawIndexedContext drawContext(
        scfa::gal::DrawContext::TOPOLOGY_TRIANGLELIST,
        static_cast<std::uint32_t>(rangeRenderer.mVertexCount),
        static_cast<std::uint32_t>(rangeRenderer.mIndexCount),
        0,
        0
      );
      device->DrawIndexedPrimitive(&drawContext);
      castTechnique->EndPass();
    }
    castTechnique->EndTechnique();
  }

  /**
   * Added in our engine implementation (`range_ViewCull`).
   *
   * Every ring volume is a 45-sided prism between the template's two heights,
   * and "Cast" counts a pixel only where the depth buffer's surface point lies
   * inside one. So a volume can change only pixels whose surface point is both
   * in the camera frustum and between those heights. `points` is the convex
   * hull, in (x, z) and counter-clockwise, of that slab of the frustum: its
   * corners inside the slab plus its edges' crossings of the two height planes.
   */
  struct RangeViewFootprint
  {
    moho::math::Vector2f points[32];
    std::uint32_t count = 0u;
    /**
     * Every far-plane corner is below the slab, so no view ray leaves the
     * frustum before it has crossed the lower height: no volume face that
     * counts is cut off by the far plane.
     */
    bool farPlaneBelowSlab = false;
  };

  /** cos(pi/45): the 45-gon's apothem, the radius of the circle it contains, per unit radius. */
  constexpr float kRingTemplateApothem = 0.99756405f;

  [[nodiscard]] float Cross2(
    const moho::math::Vector2f& o,
    const moho::math::Vector2f& a,
    const moho::math::Vector2f& b
  ) noexcept
  {
    return ((a.x - o.x) * (b.y - o.y)) - ((a.y - o.y) * (b.x - o.x));
  }

  /** False when the camera's inverse matrix gives no usable frustum (then nothing is culled). */
  [[nodiscard]] bool BuildRangeViewFootprint(
    const moho::GeomCamera3& camera,
    const float lowerHeight,
    const float upperHeight,
    RangeViewFootprint& out
  )
  {
    // The frustum's corners: NDC x, y in {-1, 1}, z in {0, 1} (Direct3D depth), through the
    // inverse view-projection (row vectors, as the engine's matrices are).
    const scfa::gal::Matrix& m = camera.inverseViewProjection;
    moho::math::Vector3f corners[8];
    for (std::uint32_t i = 0u; i < 8u; ++i) {
      const float x = (i & 1u) != 0u ? 1.0f : -1.0f;
      const float y = (i & 2u) != 0u ? 1.0f : -1.0f;
      const float z = (i & 4u) != 0u ? 1.0f : 0.0f;
      const float w = (x * m.r[0].w) + (y * m.r[1].w) + (z * m.r[2].w) + m.r[3].w;
      if (!(w > 1.0e-6f) || !std::isfinite(w)) {
        return false;
      }
      corners[i] = moho::math::Vector3f{
        ((x * m.r[0].x) + (y * m.r[1].x) + (z * m.r[2].x) + m.r[3].x) / w,
        ((x * m.r[0].y) + (y * m.r[1].y) + (z * m.r[2].y) + m.r[3].y) / w,
        ((x * m.r[0].z) + (y * m.r[1].z) + (z * m.r[2].z) + m.r[3].z) / w,
      };
      if (!std::isfinite(corners[i].x) || !std::isfinite(corners[i].y) || !std::isfinite(corners[i].z)) {
        return false;
      }
    }

    out.farPlaneBelowSlab = true;
    for (std::uint32_t i = 4u; i < 8u; ++i) {
      out.farPlaneBelowSlab = out.farPlaneBelowSlab && corners[i].y < lowerHeight;
    }

    moho::math::Vector2f points[32];
    std::uint32_t pointCount = 0u;
    for (const moho::math::Vector3f& corner : corners) {
      if (corner.y >= lowerHeight && corner.y <= upperHeight) {
        points[pointCount++] = moho::math::Vector2f{corner.x, corner.z};
      }
    }
    // The 12 edges join corners that differ in one NDC coordinate.
    for (std::uint32_t a = 0u; a < 8u; ++a) {
      for (std::uint32_t bit = 1u; bit < 8u; bit <<= 1u) {
        if ((a & bit) != 0u) {
          continue;
        }
        const moho::math::Vector3f& from = corners[a];
        const moho::math::Vector3f& to = corners[a | bit];
        for (const float height : {lowerHeight, upperHeight}) {
          if ((from.y - height) * (to.y - height) < 0.0f) {
            const float t = (height - from.y) / (to.y - from.y);
            points[pointCount++] = moho::math::Vector2f{from.x + ((to.x - from.x) * t), from.z + ((to.z - from.z) * t)};
          }
        }
      }
    }

    // Andrew's monotone chain.
    std::sort(points, points + pointCount, [](const moho::math::Vector2f& l, const moho::math::Vector2f& r) {
      return l.x < r.x || (l.x == r.x && l.y < r.y);
    });
    out.count = 0u;
    if (pointCount < 3u) {
      for (std::uint32_t i = 0u; i < pointCount; ++i) {
        out.points[out.count++] = points[i];
      }
      return true;
    }
    moho::math::Vector2f hull[64];
    std::uint32_t hullCount = 0u;
    for (std::uint32_t i = 0u; i < pointCount; ++i) {
      while (hullCount >= 2u && Cross2(hull[hullCount - 2u], hull[hullCount - 1u], points[i]) <= 0.0f) {
        --hullCount;
      }
      hull[hullCount++] = points[i];
    }
    const std::uint32_t lowerCount = hullCount + 1u;
    for (std::uint32_t i = pointCount - 1u; i-- > 0u;) {
      while (hullCount >= lowerCount && Cross2(hull[hullCount - 2u], hull[hullCount - 1u], points[i]) <= 0.0f) {
        --hullCount;
      }
      hull[hullCount++] = points[i];
    }
    --hullCount; // the first point closed the chain
    for (std::uint32_t i = 0u; i < hullCount; ++i) {
      out.points[out.count++] = hull[i];
    }
    return true;
  }

  /** Distance from `center` to the footprint (0 inside it); infinite for an empty footprint. */
  [[nodiscard]] float DistanceToFootprint(
    const RangeViewFootprint& footprint,
    const moho::math::Vector2f& center
  ) noexcept
  {
    if (footprint.count == 0u) {
      return std::numeric_limits<float>::infinity();
    }
    bool inside = footprint.count >= 3u;
    float nearestSq = std::numeric_limits<float>::infinity();
    for (std::uint32_t i = 0u; i < footprint.count; ++i) {
      const moho::math::Vector2f& a = footprint.points[i];
      const moho::math::Vector2f& b = footprint.points[(i + 1u) % footprint.count];
      if (Cross2(a, b, center) < 0.0f) {
        inside = false;
      }
      const float dx = b.x - a.x;
      const float dy = b.y - a.y;
      const float lengthSq = (dx * dx) + (dy * dy);
      float t = lengthSq > 0.0f ? (((center.x - a.x) * dx) + ((center.y - a.y) * dy)) / lengthSq : 0.0f;
      t = std::clamp(t, 0.0f, 1.0f);
      const float px = a.x + (dx * t) - center.x;
      const float py = a.y + (dy * t) - center.y;
      nearestSq = std::min(nearestSq, (px * px) + (py * py));
    }
    return inside ? 0.0f : std::sqrt(nearestSq);
  }

  /**
   * The lowest terrain sample over the map rectangle [minX, maxX] x [minZ, maxZ], from the height field's min/max tiers
   * (a coarser tier when the rectangle is large, which only lowers the result).
   */
  [[nodiscard]] bool LowestTerrainIn(
    const moho::CHeightField& field,
    const float minX,
    const float maxX,
    const float minZ,
    const float maxZ,
    float& out
  )
  {
    if (
      field.data == nullptr || !(minX >= 0.0f) || !(minZ >= 0.0f) || !(maxX <= static_cast<float>(field.width - 1)) ||
      !(maxZ <= static_cast<float>(field.height - 1))
    ) {
      return false;
    }
    const auto x0 = static_cast<std::int32_t>(std::floor(minX));
    const auto x1 = static_cast<std::int32_t>(std::ceil(maxX));
    const auto z0 = static_cast<std::int32_t>(std::floor(minZ));
    const auto z1 = static_cast<std::int32_t>(std::ceil(maxZ));
    const auto tierCount = static_cast<std::int32_t>(field.mGrids.end() - field.mGrids.begin());
    std::int32_t tier = 0;
    while (tier < tierCount && ((x1 >> tier) - (x0 >> tier) + 1) * ((z1 >> tier) - (z0 >> tier) + 1) > 64) {
      ++tier;
    }
    std::uint16_t lowest = 0xFFFFu;
    for (std::int32_t z = z0 >> tier; z <= (z1 >> tier); ++z) {
      for (std::int32_t x = x0 >> tier; x <= (x1 >> tier); ++x) {
        lowest = std::min(lowest, field.GetTierBoundsUWord(tier, x, z).min);
      }
    }
    out = static_cast<float>(lowest) * 0.0078125f;
    return true;
  }

  /** Slack for the footprint's float error: the tests below only ever keep more than they need. */
  [[nodiscard]] float CullMargin(
    const float radius
  ) noexcept
  {
    return 0.1f + (0.001f * std::fabs(radius));
  }

  /** Below this many fill payloads in view the coverage grid costs more than it saves. */
  constexpr std::size_t kCoverageMinFills = 16u;
  /** Cells per side of the coverage grid, at most. */
  constexpr std::int32_t kCoverageGridMax = 24;

  /** An axis-aligned cell of the coverage grid, in (x, z). */
  struct CoverageCell
  {
    float minX;
    float minZ;
    float maxX;
    float maxZ;
  };

  [[nodiscard]] float DistanceToCell(
    const CoverageCell& cell,
    const float x,
    const float z
  ) noexcept
  {
    const float dx = std::max({cell.minX - x, 0.0f, x - cell.maxX});
    const float dz = std::max({cell.minZ - z, 0.0f, z - cell.maxZ});
    return std::sqrt((dx * dx) + (dz * dz));
  }

  [[nodiscard]] float FarthestCellCorner(
    const CoverageCell& cell,
    const float x,
    const float z
  ) noexcept
  {
    const float dx = std::max(std::fabs(cell.minX - x), std::fabs(cell.maxX - x));
    const float dz = std::max(std::fabs(cell.minZ - z), std::fabs(cell.maxZ - z));
    return std::sqrt((dx * dx) + (dz * dz));
  }

  /** The cell lies entirely outside the (counter-clockwise, convex) footprint. */
  [[nodiscard]] bool CellOutsideFootprint(
    const CoverageCell& cell,
    const RangeViewFootprint& footprint
  ) noexcept
  {
    const moho::math::Vector2f corners[4] = {
      {cell.minX, cell.minZ}, {cell.maxX, cell.minZ}, {cell.maxX, cell.maxZ}, {cell.minX, cell.maxZ}
    };
    for (std::uint32_t i = 0u; i < footprint.count; ++i) {
      const moho::math::Vector2f& a = footprint.points[i];
      const moho::math::Vector2f& b = footprint.points[(i + 1u) % footprint.count];
      bool allOutside = true;
      for (const moho::math::Vector2f& corner : corners) {
        allOutside = allOutside && Cross2(a, b, corner) < 0.0f;
      }
      if (allOutside) {
        return true;
      }
    }
    return false;
  }

  /** The payload's volume holds the whole cell's column: its 45-gon annulus contains the cell. */
  [[nodiscard]] bool PayloadHoldsCell(
    const moho::SRangeExtractionPayload& payload,
    const CoverageCell& cell
  ) noexcept
  {
    if (payload.innerRadius < 0.0f || payload.outerRadius <= payload.innerRadius) {
      return false;
    }
    const float margin = CullMargin(payload.outerRadius);
    if (
      FarthestCellCorner(cell, payload.centerX, payload.centerZ) > (payload.outerRadius * kRingTemplateApothem) - margin
    ) {
      return false;
    }
    // The hole's 45-gon lies inside the circle of the inner radius.
    return payload.innerRadius == 0.0f ||
      DistanceToCell(cell, payload.centerX, payload.centerZ) >= payload.innerRadius + margin;
  }

  /** The payload's volume may reach into the cell's column. */
  [[nodiscard]] bool PayloadMayTouchCell(
    const moho::SRangeExtractionPayload& payload,
    const CoverageCell& cell
  ) noexcept
  {
    if (payload.innerRadius < 0.0f || payload.outerRadius < payload.innerRadius) {
      // Not a plain annulus: the whole disc its vertices span.
      const float reach = std::max(std::fabs(payload.innerRadius), std::fabs(payload.outerRadius));
      return DistanceToCell(cell, payload.centerX, payload.centerZ) <= reach + CullMargin(reach);
    }
    if (
      DistanceToCell(cell, payload.centerX, payload.centerZ) > payload.outerRadius + CullMargin(payload.outerRadius)
    ) {
      return false;
    }
    // Inside the circle the hole's 45-gon contains, the cell is in the hole.
    return payload.innerRadius == 0.0f ||
      FarthestCellCorner(cell, payload.centerX, payload.centerZ) >=
      (payload.innerRadius * kRingTemplateApothem) - CullMargin(payload.innerRadius);
  }

  /**
   * Added in our engine implementation (`range_ViewCull`), with `range_StencilFlush` and the far plane below the slab:
   * the fill mask is then exactly the union of the fill volumes.
   */
  void CullRingPayloadsToCoverage(
    const RangeViewFootprint& footprint,
    RangeExtractionPayloadVector& fillPayloads,
    RangeExtractionPayloadVector& edgePayloads
  )
  {
    float minX = footprint.points[0].x;
    float maxX = minX;
    float minZ = footprint.points[0].y;
    float maxZ = minZ;
    for (std::uint32_t i = 1u; i < footprint.count; ++i) {
      minX = std::min(minX, footprint.points[i].x);
      maxX = std::max(maxX, footprint.points[i].x);
      minZ = std::min(minZ, footprint.points[i].y);
      maxZ = std::max(maxZ, footprint.points[i].y);
    }
    if (!(maxX > minX) || !(maxZ > minZ)) {
      return;
    }
    // Cells no wider than the smallest fill's apothem, so small rings can hold cells too.
    float smallestFill = std::numeric_limits<float>::infinity();
    for (const moho::SRangeExtractionPayload& fill : fillPayloads) {
      if (fill.outerRadius > fill.innerRadius && fill.innerRadius >= 0.0f) {
        smallestFill = std::min(smallestFill, fill.outerRadius);
      }
    }
    const float cellTarget = std::max(smallestFill * 0.6f, 0.5f);
    const auto columns =
      std::clamp(static_cast<std::int32_t>(std::ceil((maxX - minX) / cellTarget)), 1, kCoverageGridMax);
    const auto rows = std::clamp(static_cast<std::int32_t>(std::ceil((maxZ - minZ) / cellTarget)), 1, kCoverageGridMax);
    const float cellW = (maxX - minX) / static_cast<float>(columns);
    const float cellH = (maxZ - minZ) / static_cast<float>(rows);
    const auto cellAt = [&](const std::int32_t column, const std::int32_t row) {
      return CoverageCell{
        minX + (cellW * static_cast<float>(column)),
        minZ + (cellH * static_cast<float>(row)),
        minX + (cellW * static_cast<float>(column + 1)),
        minZ + (cellH * static_cast<float>(row + 1))
      };
    };

    // Per cell: -2 out of view, -1 in view and held by no fill, else the index of a fill holding it.
    static std::vector<std::int32_t> sHolder;
    sHolder.assign(static_cast<std::size_t>(columns * rows), -1);
    for (std::int32_t row = 0; row < rows; ++row) {
      for (std::int32_t column = 0; column < columns; ++column) {
        if (CellOutsideFootprint(cellAt(column, row), footprint)) {
          sHolder[static_cast<std::size_t>((row * columns) + column)] = -2;
        }
      }
    }
    // The cells under each fill's bounding box that it holds.
    const auto cellRange = [&](
                             const float center,
                             const float reach,
                             const float origin,
                             const float size,
                             const std::int32_t count,
                             std::int32_t& first,
                             std::int32_t& last
                           ) {
      first = std::clamp(static_cast<std::int32_t>(std::floor((center - reach - origin) / size)), 0, count - 1);
      last = std::clamp(static_cast<std::int32_t>(std::floor((center + reach - origin) / size)), 0, count - 1);
    };
    for (std::size_t index = 0u; index < fillPayloads.size(); ++index) {
      const moho::SRangeExtractionPayload& fill = fillPayloads[index];
      if (fill.innerRadius < 0.0f || fill.outerRadius <= fill.innerRadius) {
        continue;
      }
      std::int32_t c0, c1, r0, r1;
      cellRange(fill.centerX, fill.outerRadius, minX, cellW, columns, c0, c1);
      cellRange(fill.centerZ, fill.outerRadius, minZ, cellH, rows, r0, r1);
      for (std::int32_t row = r0; row <= r1; ++row) {
        for (std::int32_t column = c0; column <= c1; ++column) {
          std::int32_t& holder = sHolder[static_cast<std::size_t>((row * columns) + column)];
          if (holder == -1 && PayloadHoldsCell(fill, cellAt(column, row))) {
            holder = static_cast<std::int32_t>(index);
          }
        }
      }
    }

    static std::vector<CoverageCell> sOpenCells;
    static std::vector<std::uint8_t> sKeepFill;
    sOpenCells.clear();
    sKeepFill.assign(fillPayloads.size(), 0u);
    bool anyHeld = false;
    for (std::int32_t row = 0; row < rows; ++row) {
      for (std::int32_t column = 0; column < columns; ++column) {
        const std::int32_t holder = sHolder[static_cast<std::size_t>((row * columns) + column)];
        if (holder >= 0) {
          sKeepFill[static_cast<std::size_t>(holder)] = 1u;
          anyHeld = true;
        } else if (holder == -1) {
          sOpenCells.push_back(cellAt(column, row));
        }
      }
    }
    if (!anyHeld) {
      return; // every cell in view is open: the view cull above already kept just what touches one
    }
    // Through the open-cell list or the cells under the payload's bounding box, whichever is shorter.
    const auto touchesOpenCell = [&](const moho::SRangeExtractionPayload& payload) {
      const float reach = std::max(std::fabs(payload.innerRadius), std::fabs(payload.outerRadius));
      std::int32_t c0, c1, r0, r1;
      cellRange(payload.centerX, reach, minX, cellW, columns, c0, c1);
      cellRange(payload.centerZ, reach, minZ, cellH, rows, r0, r1);
      if (static_cast<std::size_t>((c1 - c0 + 1) * (r1 - r0 + 1)) < sOpenCells.size()) {
        for (std::int32_t row = r0; row <= r1; ++row) {
          for (std::int32_t column = c0; column <= c1; ++column) {
            if (
              sHolder[static_cast<std::size_t>((row * columns) + column)] == -1 &&
              PayloadMayTouchCell(payload, cellAt(column, row))
            ) {
              return true;
            }
          }
        }
        return false;
      }
      for (const CoverageCell& cell : sOpenCells) {
        if (PayloadMayTouchCell(payload, cell)) {
          return true;
        }
      }
      return false;
    };

    std::size_t kept = 0u;
    for (std::size_t index = 0u; index < fillPayloads.size(); ++index) {
      if (sKeepFill[index] != 0u || touchesOpenCell(fillPayloads[index])) {
        fillPayloads[kept++] = fillPayloads[index];
      }
    }
    fillPayloads.erase(fillPayloads.begin() + kept, fillPayloads.end());
    edgePayloads.erase(
      std::remove_if(
        edgePayloads.begin(),
        edgePayloads.end(),
        [&](const moho::SRangeExtractionPayload& edge) {
      return !touchesOpenCell(edge);
    }
      ),
      edgePayloads.end()
    );
  }

  /**
   * Added in our engine implementation (`range_ViewCull`, `ren_RangeOnePass`): the ground in view that rings reach,
   * tightened to the lowest terrain there. False when the camera or the ring template gives none.
   */
  [[nodiscard]] bool BuildGroundFootprint(
    const moho::GeomCamera3& camera,
    const moho::CHeightField* const heightField,
    RangeViewFootprint& footprint
  )
  {
    if (!sRingTemplateHeightsKnown) {
      return false;
    }
    float lowerHeight = sRingTemplateLowerHeight;
    if (!BuildRangeViewFootprint(camera, lowerHeight, sRingTemplateUpperHeight, footprint)) {
      return false;
    }
    // A visible surface point is never below the terrain under it: the camera is above the
    // terrain, so a view ray reaching a point under the ground crosses the ground first, and the
    // terrain is in the depth buffer before the rings. So the slab can start at the lowest
    // terrain under the footprint, which shrinks the footprint, which can raise that lowest
    // terrain again. Each step keeps every surface point in the slab.
    if (heightField != nullptr) {
      for (int step = 0; step < 3 && footprint.count != 0u; ++step) {
        float minX = footprint.points[0].x;
        float maxX = minX;
        float minZ = footprint.points[0].y;
        float maxZ = minZ;
        for (std::uint32_t i = 1u; i < footprint.count; ++i) {
          minX = std::min(minX, footprint.points[i].x);
          maxX = std::max(maxX, footprint.points[i].x);
          minZ = std::min(minZ, footprint.points[i].y);
          maxZ = std::max(maxZ, footprint.points[i].y);
        }
        float terrain = 0.0f;
        if (!LowestTerrainIn(*heightField, minX, maxX, minZ, maxZ, terrain)) {
          break;
        }
        // Rendered terrain interpolates between samples, so it never dips below the lowest one.
        const float raised = terrain - 0.5f;
        if (raised <= lowerHeight + 0.5f) {
          break;
        }
        RangeViewFootprint tighter{};
        if (!BuildRangeViewFootprint(camera, raised, sRingTemplateUpperHeight, tighter)) {
          break;
        }
        lowerHeight = raised;
        // The far-plane test is about the volumes' own faces, which still reach the template's
        // lower height.
        tighter.farPlaneBelowSlab = footprint.farPlaneBelowSlab;
        footprint = tighter;
      }
    }
    return true;
  }

  /**
   * Added in our engine implementation (`range_ViewCull`): drops payloads "Cast" would draw with no effect on the
   * image. - A volume whose (x, z) extent misses the footprint has no fragment in view.
   */
  void CullRingPayloadsToView(
    const moho::GeomCamera3& camera,
    const moho::CHeightField* const heightField,
    RangeExtractionPayloadVector& fillPayloads,
    RangeExtractionPayloadVector& edgePayloads
  )
  {
    RangeViewFootprint footprint{};
    if (!BuildGroundFootprint(camera, heightField, footprint)) {
      return;
    }

    const auto outOfView = [&](const moho::SRangeExtractionPayload& payload) {
      const float reach = std::max(std::fabs(payload.innerRadius), std::fabs(payload.outerRadius));
      return DistanceToFootprint(footprint, moho::math::Vector2f{payload.centerX, payload.centerZ}) >
        reach + CullMargin(reach);
    };
    fillPayloads.erase(std::remove_if(fillPayloads.begin(), fillPayloads.end(), outOfView), fillPayloads.end());
    edgePayloads.erase(std::remove_if(edgePayloads.begin(), edgePayloads.end(), outOfView), edgePayloads.end());

    if (
      !moho::range_StencilFlush || footprint.count < 3u || !footprint.farPlaneBelowSlab ||
      fillPayloads.size() < kCoverageMinFills
    ) {
      return;
    }
    CullRingPayloadsToCoverage(footprint, fillPayloads, edgePayloads);
  }

  /**
   * `ringEntries` (the stack-passed last parameter) is a pre-filled accumulator: every caller extracts candidate ranges
   * into it before this call (`func_ExtractRanges`, `func_RenderBuildRings`).
   */
  void RenderRingBatch(
    const moho::RangeRingRadiusParams& outerRingParams,
    const moho::CameraImpl& camera,
    moho::RangeRenderer& rangeRenderer,
    const unsigned int headIndex,
    const moho::RangeRingColor& ringColor,
    const moho::RangeRingRadiusParams& innerRingParams,
    const RangeExtractionPayloadVector& ringEntries,
    const bool keepShapeInStencil = false
  )
  {
    const std::uint32_t ringCount = static_cast<std::uint32_t>(ringEntries.size());
    if (ringCount == 0u) {
      return;
    }

    moho::IWldTerrainRes* const terrainRes = moho::REN_GetTerrainRes();
    if (terrainRes == nullptr) {
      return;
    }

    scfa::Rect2i playableRect{};
    (void)terrainRes->GetPlayableMapRect(playableRect);
    const std::int32_t widthSpan = playableRect.x1 - playableRect.x0;
    const std::int32_t heightSpan = playableRect.z1 - playableRect.z0;
    const float playableMapSpan = static_cast<float>(widthSpan < heightSpan ? heightSpan : widthSpan);

    auto* const device = scfa::gal::Device::GetInstance();
    scfa::gal::DeviceContext* const deviceContext = device->GetDeviceContext();
    const scfa::gal::Head& head = deviceContext->GetHead(headIndex);

    const moho::GeomCamera3& cameraView = camera.CameraGetView();
    const float zoomScale = camera.CameraGetTargetZoom() / camera.GetMaxZoom();

    float innerThicknessOffset =
      (((innerRingParams.thicknessScalar * moho::range_InnerThicknessCoeff) * playableMapSpan) -
       innerRingParams.radius) *
        zoomScale +
      innerRingParams.radius;
    float outerThicknessOffset =
      (((outerRingParams.thicknessScalar * moho::range_OuterThicknessCoeff) * playableMapSpan) -
       outerRingParams.radius) *
        zoomScale +
      outerRingParams.radius;

    // Added in our engine implementation (render scale): the world is drawn into a smaller target, so a band thinner
    // than ~1.25 source texels can drop pixels and break into dots. Lift only bands below that floor instead of
    // scaling every ring up by 1 / worldScale.
    const float worldScale = moho::REN_GetWorldDrawScale();
    if (worldScale > 0.0f && worldScale < 0.999f) {
      const moho::math::Vector3f targetPos = camera.GetTargetPosition();
      const moho::Vector4f& widthRow = cameraView.viewport.r[0];
      const float frustumWidth =
        (targetPos.x * widthRow.x) + (targetPos.y * widthRow.y) + (targetPos.z * widthRow.z) + widthRow.w;
      const float viewportWidth = cameraView.viewport.r[3].z;
      if (viewportWidth > 0.0f && frustumWidth > 0.0f) {
        constexpr float kMinScaledRingTexels = 1.25f;
        const float minSourceTexelWidth = (kMinScaledRingTexels * (frustumWidth / viewportWidth)) / worldScale;
        if (std::isfinite(minSourceTexelWidth)) {
          const auto clampFloor = [worldScale, minSourceTexelWidth](const float base) noexcept {
            return base > 0.0f ? std::max(base, std::min(minSourceTexelWidth, base / worldScale)) : base;
          };
          innerThicknessOffset = clampFloor(innerThicknessOffset);
          outerThicknessOffset = clampFloor(outerThicknessOffset);
        }
      }
    }

    RangeExtractionPayloadVector fillPayloads;
    RangeExtractionPayloadVector edgePayloads;
    RangeRingGeometryBuildState buildState{innerThicknessOffset, outerThicknessOffset, &fillPayloads, &edgePayloads};
    BuildRingPayloadBuffers(buildState, ringEntries.begin(), ringEntries.end());

    // Added in our engine implementation (`ren_RangeOnePass`): drawn with every other batch at the end (RenderInView).
    if (moho::RangeFieldRenderer& field = moho::RangeFieldRenderer::Get(); field.Collecting()) {
      field.Field().AddGroup(
        {fillPayloads.begin(), fillPayloads.end()},
        {edgePayloads.begin(), edgePayloads.end()},
        &ringColor.r,
        keepShapeInStencil
      );
      return;
    }

    if (moho::range_ViewCull) {
      CullRingPayloadsToView(cameraView, terrainRes->GetHeightField(), fillPayloads, edgePayloads);
    }

    // `ren_GpuRanges`: both payload lists in one GPU buffer, fill first, and each batch below one
    // instanced draw from it instead of a dynamic-buffer lock and the effect technique.
    bool gpuCast = false;
    if (moho::RangeGpuRenderer::Get().IsActive()) {
      static std::vector<moho::SRangeExtractionPayload> sGpuPayloads;
      sGpuPayloads.assign(fillPayloads.begin(), fillPayloads.end());
      sGpuPayloads.insert(sGpuPayloads.end(), edgePayloads.begin(), edgePayloads.end());
      gpuCast = moho::RangeGpuRenderer::Get().Upload(rangeRenderer, sGpuPayloads);
    }
    const auto edgeFirstPayload = static_cast<std::uint32_t>(fillPayloads.size());

    // Every frame pass below draws this quad. The view cull can leave edges with no fill, and then "RangeBurn"
    // runs before any "RangeMask", so the quad is built here and not by the first mask pass.
    rangeRenderer.mFrame.InitTransformedVerts(static_cast<float>(head.mWidth), static_cast<float>(head.mHeight));

    const auto runFramePass = [&](const std::string_view technique) {
      const scfa::gal::RenderProfileScope profile("RangeFrames"); // render profile: the full-screen ring passes
      rangeRenderer.mFrame.mName.assign_owned(technique);
      rangeRenderer.mFrame.Render(static_cast<int>(head.mWidth), static_cast<int>(head.mHeight));
    };

    const auto runRangeMaskPass = [&] {
      runFramePass("RangeMask");
    };

    const auto setRingColor = [&] {
      if (GetFrameRangeColorShaderVar().Exists()) {
        GetFrameRangeColorShaderVar().mEffectVariable->SetFloatArray(4u, &ringColor.r);
      }
    };

    // `afterBatch(lastBatch)` runs after every batch, including one whose
    // reserve failed: FAF #149 hooks the loop tail, which a failed reserve also
    // reaches. `gpuFirstPayload`: where `payloads` starts in the
    // `ren_GpuRanges` buffer.
    const auto drawBatched = [&](
                               const RangeExtractionPayloadVector& payloads,
                               const std::uint32_t gpuFirstPayload,
                               const std::uint32_t batchLimit,
                               auto&& afterBatch
                             ) {
      const std::uint32_t totalCount = static_cast<std::uint32_t>(payloads.size());
      std::uint32_t drawn = 0u;
      while (drawn < totalCount) {
        const std::uint32_t remaining = totalCount - drawn;
        const std::uint32_t batchCount = remaining < batchLimit ? remaining : batchLimit;

        void* lockedWritePtr = nullptr;
        std::uint32_t previousVertexCount = 0u;
        const scfa::gal::RenderProfileScope profile("RangeVolumes"); // render profile: the ring volumes
        if (gpuCast) {
          moho::RangeGpuRenderer::Get().Cast(rangeRenderer, cameraView, gpuFirstPayload + drawn, batchCount);
        } else if (ReserveDynamicRingVertexSlice(batchCount, &lockedWritePtr, rangeRenderer, &previousVertexCount)) {
          // Raw GPU upload: range payload blob into the dynamic ring buffer.
          std::copy_n(
            payloads.begin() + drawn, batchCount, static_cast<moho::SRangeExtractionPayload*>(lockedWritePtr)
          );
          rangeRenderer.mDynamicVertexBuffer->Unlock();
          DrawRangeRingBatch(cameraView, rangeRenderer, batchCount, static_cast<int>(previousVertexCount));
        }
        drawn += batchCount;
        afterBatch(drawn >= totalCount);
      }
    };

    if (moho::range_StencilFlush) {
      // See `kStencilSafeBatchLimit`. Up to 127 fill and 127 edge payloads
      // (63 rings) this is one batch each and the original sequence, with
      // "RangeFill" moved ahead of the edge loop.
      //
      // Fill, as FAF FA-Binary-Patches #149: the last batch's "RangeMask" is
      // the final one, and no fill payloads means no "RangeMask" at all.
      drawBatched(fillPayloads, 0u, kStencilSafeBatchLimit, [&](bool) {
        runRangeMaskPass();
      });

      if (moho::range_Fill) {
        runFramePass("RangeFill");
      }

      setRingColor();
      // Edge: burn each batch, then move its pixels to bit 7 so later batches
      // skip them (not needed after the last one; the clear below resets it).
      drawBatched(edgePayloads, edgeFirstPayload, kStencilSafeBatchLimit, [&](const bool lastBatch) {
        runFramePass("RangeBurn");
        if (!lastBatch || keepShapeInStencil) {
          runRangeMaskPass();
        }
      });
    } else {
      drawBatched(fillPayloads, 0u, kDynamicVertexBatchLimit, [](bool) {});
      runRangeMaskPass();

      drawBatched(edgePayloads, edgeFirstPayload, kDynamicVertexBatchLimit, [](bool) {});

      if (moho::range_Fill) {
        runFramePass("RangeFill");
      }

      setRingColor();
      runFramePass("RangeBurn");
      if (keepShapeInStencil) {
        runRangeMaskPass();
      }
    }

    if (!keepShapeInStencil) {
      const scfa::gal::RenderProfileScope profile("RangeClears"); // render profile: the stencil clears
      device->Clear(false, false, true, 0xFFFFFFFFu, 1.0f, 0);
    }
  }

  void WriteRingBandVertex(
    float* const vertexData,
    const std::uint32_t vertexIndex,
    const float x,
    const float y,
    const float z,
    const float lane0,
    const float lane1
  )
  {
    const std::uint32_t base = vertexIndex * 5u;
    vertexData[base + 0u] = x;
    vertexData[base + 1u] = y;
    vertexData[base + 2u] = z;
    vertexData[base + 3u] = lane0;
    vertexData[base + 4u] = lane1;
  }

  /**
   * Emits two triangles (six 16-bit indices) per ring segment in `[start, end)`, joining vertex `i` and its wrap-around
   * successor (`i + 1`, or `start` when that reaches `end`) to the matching vertices `ringOffset` further on.
   */
  std::uint32_t AppendRingStripIndices(
    std::uint32_t writeIndex,
    std::int16_t* const indexData,
    const std::uint16_t start,
    const std::uint16_t end,
    const std::uint16_t ringOffset,
    const bool usePrimaryWinding
  )
  {
    if (!indexData || start >= end) {
      return writeIndex;
    }

    for (std::uint16_t current = start; current < end; ++current) {
      const std::uint16_t currentOpposite = static_cast<std::uint16_t>(current + ringOffset);
      const std::int32_t candidateNextSigned =
        static_cast<std::int32_t>(currentOpposite) + (1 - static_cast<std::int32_t>(ringOffset));
      const std::uint16_t candidateNext = static_cast<std::uint16_t>(candidateNextSigned);
      const std::uint16_t next = (candidateNext != end) ? candidateNext : start;
      const std::uint16_t nextOpposite = static_cast<std::uint16_t>(next + ringOffset);

      if (usePrimaryWinding) {
        indexData[writeIndex++] = static_cast<std::int16_t>(current);
        indexData[writeIndex++] = static_cast<std::int16_t>(currentOpposite);
        indexData[writeIndex++] = static_cast<std::int16_t>(next);
        indexData[writeIndex++] = static_cast<std::int16_t>(nextOpposite);
        indexData[writeIndex++] = static_cast<std::int16_t>(next);
        indexData[writeIndex++] = static_cast<std::int16_t>(currentOpposite);
      } else {
        indexData[writeIndex++] = static_cast<std::int16_t>(next);
        indexData[writeIndex++] = static_cast<std::int16_t>(currentOpposite);
        indexData[writeIndex++] = static_cast<std::int16_t>(current);
        indexData[writeIndex++] = static_cast<std::int16_t>(currentOpposite);
        indexData[writeIndex++] = static_cast<std::int16_t>(next);
        indexData[writeIndex++] = static_cast<std::int16_t>(nextOpposite);
      }
    }

    return writeIndex;
  }

  [[nodiscard]] moho::RangeRingColor DecodePackedRgbaColor(
    const std::uint32_t packedColor
  ) noexcept
  {
    constexpr float kByteToFloat = 0.0039209998f;
    return {
      static_cast<float>((packedColor >> 16u) & 0xFFu) * kByteToFloat,
      static_cast<float>((packedColor >> 8u) & 0xFFu) * kByteToFloat,
      static_cast<float>(packedColor & 0xFFu) * kByteToFloat,
      static_cast<float>((packedColor >> 24u) & 0xFFu) * kByteToFloat,
    };
  }

  /**
   * Both binary bodies test the candidate blueprint against two named categories ("AllMilitary" then "AllIntel") ahead
   * of the profile-specific `EntityCategory::HasBlueprint(blueprint, &profile.mCategoryFilter)` check.
   */
  [[nodiscard]] bool ProfileParticipatesInPerUnitPasses(
    const moho::SRangeRenderProfile& profile
  ) noexcept
  {
    // The two combination profiles ("Combine Military" / "Combine Intel") are
    // aggregates of the other profiles' categories: they exist for the
    // frustum-wide pass and must not draw a second ring over a unit that its
    // own profile already covered.
    //
    // An earlier pass read those two as category membership tests against the
    // *blueprint* and required a unit to be in both AllMilitary and AllIntel at
    // once - which essentially nothing is, so every per-unit pass rejected
    // every unit and no selected-unit or hovered-unit ring was ever drawn.
    return profile.mExtractorName != "AllMilitary" && profile.mExtractorName != "AllIntel";
  }

  /**
   * Callsite evidence: sole caller is `RangeRenderer::Render`. Resolves the current build-placement cursor snapshot
   * (`GetLeftMouseButtonAction`); when the cursor is in build/build-anchored mode with a live preview blueprint.
   */
  void RenderBuildRingsUnderCursor(
    moho::CWldSession& session,
    RangeExtractionPayloadVector& scratchPayload,
    moho::RangeRenderer& rangeRenderer,
    const moho::CameraImpl& camera,
    const unsigned int headIndex
  )
  {
    moho::CommandModeData modeData{};
    (void)session.GetLeftMouseButtonAction(&modeData, &session.GetCursorInfo(), 0);

    if (modeData.mMode != moho::COMMOD_Build && modeData.mMode != moho::COMMOD_BuildAnchored) {
      return;
    }
    if (modeData.mBlueprint == nullptr) {
      return;
    }

    const auto* const blueprint = static_cast<const moho::RUnitBlueprint*>(modeData.mBlueprint);
    const moho::math::Vector3f& cursorWorldPos = session.GetCursorInfo().mMouseWorldPos;

    for (const auto& [extractorName, profile] : rangeRenderer.mRangeProfiles) {

      moho::RangeExtractor* const extractor = moho::GetRangeExtractor(profile.mExtractorName);
      if (extractor == nullptr) {
        continue;
      }
      if (!ProfileParticipatesInPerUnitPasses(profile)) {
        continue;
      }
      if (!moho::EntityCategory::HasBlueprint(blueprint, &profile.mCategoryFilter)) {
        continue;
      }

      moho::SRangeExtractionPayload payload{};
      if (!extractor->Range(&payload, blueprint, cursorWorldPos)) {
        continue;
      }

      scratchPayload.clear();
      scratchPayload.push_back(payload);
      RenderRingBatch(
        profile.mOuterRingParams,
        camera,
        rangeRenderer,
        headIndex,
        profile.mBuildRingColor,
        profile.mInnerRingParams,
        scratchPayload
      );
    }
  }

  /**
   * Added in our engine implementation (issue #480): the touch scheme Griff's draft ends FAF's build mode, as a tap
   * there would order the building, so the pass above draws nothing while buildings are planned. Each building the
   * draft shows (GriffSkirts.h: its plans, the line a finger draws and the plan it aims) gets the rings that pass gives
   * the building under the cursor, in the same colours, and a refused one too, as that pass draws wherever the cursor
   * is; one batch a profile, as the selection's rings.
   */
  void RenderDraftRings(
    RangeExtractionPayloadVector& scratchPayload,
    moho::RangeRenderer& rangeRenderer,
    const moho::CameraImpl& camera,
    const unsigned int headIndex
  )
  {
    moho::griff::skirts::Draft draft;
    if (moho::griff::skirts::gDraft == nullptr || !moho::griff::skirts::gDraft(draft)) {
      return;
    }

    for (const auto& [extractorName, profile] : rangeRenderer.mRangeProfiles) {
      moho::RangeExtractor* const extractor = moho::GetRangeExtractor(profile.mExtractorName);
      if (extractor == nullptr || !ProfileParticipatesInPerUnitPasses(profile)) {
        continue;
      }

      scratchPayload.clear();
      for (const moho::griff::skirts::Building& building : draft.buildings) {
        if (!moho::EntityCategory::HasBlueprint(building.blueprint, &profile.mCategoryFilter)) {
          continue;
        }
        moho::SRangeExtractionPayload payload{};
        if (extractor->Range(&payload, building.blueprint, moho::math::Vector3f{building.x, building.y, building.z})) {
          scratchPayload.push_back(payload);
        }
      }
      if (scratchPayload.empty()) {
        continue;
      }

      RenderRingBatch(
        profile.mOuterRingParams,
        camera,
        rangeRenderer,
        headIndex,
        profile.mBuildRingColor,
        profile.mInnerRingParams,
        scratchPayload
      );
    }
  }

  /**
   * The concrete weapon profiles that together make up what a player reads as "attack range". "AllMilitary" is
   * deliberately not one of them.
   */
  [[nodiscard]] bool IsAttackRangeProfile(
    const moho::SRangeRenderProfile& profile
  )
  {
    return profile.mExtractorName == "DirectFire" || profile.mExtractorName == "IndirectFire" ||
      profile.mExtractorName == "AntiAir" || profile.mExtractorName == "AntiNavy";
  }

  /**
   * The profile whose colours are the red players read as "attack range": "AllMilitary", falling back to "DirectFire".
   * Both carry the same `NormalColor` ff2c2c (`rangeoverlayparams.lua` lines 56 and 105).
   */
  [[nodiscard]] const moho::SRangeRenderProfile* FindMilitaryStyleProfile(
    const moho::RangeRenderer& rangeRenderer
  )
  {
    const moho::SRangeRenderProfile* directFire = nullptr;
    for (const auto& [extractorName, profile] : rangeRenderer.mRangeProfiles) {
      if (profile.mExtractorName == "AllMilitary") {
        return &profile;
      }
      if (profile.mExtractorName == "DirectFire") {
        directFire = &profile;
      }
    }
    return directFire;
  }

  /**
   * The reclaim gate's own footprint measure: the *whole* footprint rather than its half-extent, exactly as
   * `MaxFootprintExtent` in `CUnitReclaimTask.cpp:82` computes it.
   */
  [[nodiscard]] float MaxFootprintExtent(
    const moho::SFootprint& footprint
  ) noexcept
  {
    return static_cast<float>(
      (footprint.mSizeX >= footprint.mSizeZ) ? static_cast<int>(footprint.mSizeX) : static_cast<int>(footprint.mSizeZ)
    );
  }

  /**
   * One entity's footprint extent, read from the same place the gate reads it. `Entity::GetFootprint` returns
   * `BluePrint->mFootprint` - an `SFootprint` held **by value** on the *entity* blueprint.
   */
  [[nodiscard]] float ReclaimFootprintExtentOf(
    const moho::UserEntity& entity
  ) noexcept
  {
    const moho::REntityBlueprint* const entityBlueprint = entity.mParams.mBlueprint;
    return (entityBlueprint != nullptr) ? MaxFootprintExtent(entityBlueprint->mFootprint) : 0.0f;
  }

  /**
   * `FallbackReclaimFootprint()`'s 2x2 (`CUnitReclaimTask.cpp:87-97`): the
   * footprint the reclaim gate measures against when it has no target entity.
   */
  constexpr float kFallbackReclaimFootprintExtent = 2.0f;

  /**
   * Keeps whichever of the running best and the candidate is the better answer to "what is this unit's attack range".
   * Direct fire wins outright when the unit has any, because that is what a player means by the phrase.
   */
  void KeepWiderAttackRing(
    const moho::SRangeRenderProfile*& bestProfile,
    moho::SRangeExtractionPayload& bestPayload,
    const moho::SRangeRenderProfile& candidateProfile,
    const moho::SRangeExtractionPayload& candidatePayload
  )
  {
    const bool candidateIsDirect = candidateProfile.mExtractorName == "DirectFire";
    const bool bestIsDirect = bestProfile != nullptr && bestProfile->mExtractorName == "DirectFire";

    if (
      bestProfile == nullptr || (candidateIsDirect && !bestIsDirect) ||
      (candidateIsDirect == bestIsDirect && candidatePayload.outerRadius > bestPayload.outerRadius)
    ) {
      bestProfile = &candidateProfile;
      bestPayload = candidatePayload;
    }
  }

  /**
   * Additive extension, gated on `range_RenderSelectedAtCursor`, which the loader leaves false. The engine already
   * draws real ring geometry at the cursor.
   */
  void RenderSelectionRingsUnderCursor(
    moho::CWldSession& session,
    RangeExtractionPayloadVector& scratchPayload,
    moho::RangeRenderer& rangeRenderer,
    const moho::CameraImpl& camera,
    const float alpha,
    const unsigned int headIndex
  )
  {
    const moho::UserArmy* const focusArmy = session.GetFocusUserArmy();
    if (focusArmy == nullptr) {
      return;
    }

    fa::vector<moho::UserUnit*> selectedUnits;
    session.GetSelectionUnits(selectedUnits);
    if (selectedUnits.empty()) {
      return;
    }

    const moho::math::Vector3f& cursorWorldPos = session.GetCursorInfo().mMouseWorldPos;

    // Widest assist payload seen, with the profile whose colours and ring
    // thickness should draw it.
    const moho::SRangeRenderProfile* assistProfile = nullptr;
    moho::SRangeExtractionPayload assistPayload{};

    // Widest weapon payload seen, with the profile whose ring geometry should
    // draw it - one attack ring for the whole selection, not one per weapon
    // category.
    const moho::SRangeRenderProfile* attackProfile = nullptr;
    moho::SRangeExtractionPayload attackPayload{};

    for (const auto& [extractorName, profile] : rangeRenderer.mRangeProfiles) {
      const bool isAssistProfile = profile.mExtractorName == "Miscellaneous";
      if (!isAssistProfile && !IsAttackRangeProfile(profile)) {
        continue;
      }

      moho::RangeExtractor* const extractor = moho::GetRangeExtractor(profile.mExtractorName);
      if (extractor == nullptr) {
        continue;
      }

      for (moho::UserUnit* const unit : selectedUnits) {
        if (unit == nullptr || unit->mArmy != focusArmy) {
          continue;
        }

        const moho::RUnitBlueprint* const blueprint = static_cast<moho::IUnit*>(unit)->GetBlueprint();
        if (blueprint == nullptr) {
          continue;
        }
        if (!moho::EntityCategory::HasBlueprint(blueprint, &profile.mCategoryFilter)) {
          continue;
        }

        // `Extract` (live entity), not `Range` (blueprint). The blueprint lists
        // every weapon the unit *could* have, including unbuilt upgrades: a UEF
        // ACU's blueprint carries TacMissile and TacNukeMissile at
        // MaxRadius 256 - the full width of a 256-cell map - beside its actual
        // 22-range gun. Reading the blueprint therefore drew a ring over the
        // whole map for a commander that cannot fire a missile at all. The
        // stock per-unit passes use `Extract` for exactly this reason;
        // `Range` is only right for a building being placed, which has no live
        // weapons yet.
        //
        // The centre is then moved to the cursor, which is the whole point of
        // this pass: same radii the unit's own rings would show, drawn where
        // the unit would be standing.
        moho::SRangeExtractionPayload payload{};
        if (!extractor->Extract(&payload, unit, alpha)) {
          continue;
        }
        payload.centerX = cursorWorldPos.x;
        payload.centerZ = cursorWorldPos.z;

        // The payload's inner/outer are the ring *band*, not two independent
        // circles: `BuildRingPayloadEntry` emits the inner edge ring
        // unconditionally and only special-cases `innerRadius <= 0` for the
        // fill. Left exactly as the extractor built it.

        if (isAssistProfile) {
          if (assistProfile == nullptr || payload.outerRadius > assistPayload.outerRadius) {
            assistPayload = payload;
            assistProfile = &profile;
          }
        } else {
          KeepWiderAttackRing(attackProfile, attackPayload, profile, payload);
        }
      }
    }

    if (assistProfile != nullptr) {
      scratchPayload.clear();
      scratchPayload.push_back(assistPayload);
      RenderRingBatch(
        assistProfile->mOuterRingParams,
        camera,
        rangeRenderer,
        headIndex,
        assistProfile->mBuildRingColor,
        assistProfile->mInnerRingParams,
        scratchPayload
      );
    }

    if (attackProfile != nullptr) {
      // Geometry from the weapon profile that produced the radius, colour from
      // "AllMilitary" so the ring reads as attack range whichever weapon
      // category won - the same styling rule `RenderHoveredUnitAttackRange`
      // uses, for the same reason: the weapon categories do not share one
      // colour, and attack range is the red one.
      const moho::SRangeRenderProfile* const militaryStyle = FindMilitaryStyleProfile(rangeRenderer);
      const moho::SRangeRenderProfile& style = (militaryStyle != nullptr) ? *militaryStyle : *attackProfile;

      scratchPayload.clear();
      scratchPayload.push_back(attackPayload);
      RenderRingBatch(
        attackProfile->mOuterRingParams,
        camera,
        rangeRenderer,
        headIndex,
        style.mBuildRingColor,
        attackProfile->mInnerRingParams,
        scratchPayload
      );
    }
  }

  /**
   * Additive extension, gated on `range_RenderReclaimAtCursor`, which the loader leaves false. Draws the selection's
   * *reclaim* reach at the cursor.
   */
  void RenderReclaimRingUnderCursor(
    moho::CWldSession& session,
    RangeExtractionPayloadVector& scratchPayload,
    moho::RangeRenderer& rangeRenderer,
    const moho::CameraImpl& camera,
    const unsigned int headIndex
  )
  {
    const moho::UserArmy* const focusArmy = session.GetFocusUserArmy();
    if (focusArmy == nullptr) {
      return;
    }

    fa::vector<moho::UserUnit*> selectedUnits;
    session.GetSelectionUnits(selectedUnits);
    if (selectedUnits.empty()) {
      return;
    }

    const moho::SRangeRenderProfile* buildRangeProfile = nullptr;
    for (const auto& [extractorName, profile] : rangeRenderer.mRangeProfiles) {
      if (profile.mExtractorName == "Miscellaneous") {
        buildRangeProfile = &profile;
        break;
      }
    }
    if (buildRangeProfile == nullptr) {
      return;
    }

    // The target half of the gate's two footprint credits, held at the engine's
    // own no-target value rather than read from whatever is under the cursor.
    //
    // Reading the hovered entity made this term exact for that one target, but
    // the ring is a property of the *selection*, and sizing it from the cursor
    // made it pulse: every tree swept over has its own footprint, most of them
    // smaller than the 2x2 the gate falls back to, so crossing a forest made the
    // ring shrink and grow for reclaims nobody had asked about. Resting on the
    // very factory that was selected was worse still - it credited that
    // factory's own 5x5 for an order TASKSTATE_Preparing rejects outright
    // (`targetEntity == mUnit`, CUnitReclaimTask.cpp:517-522).
    //
    // `FallbackReclaimFootprint()` is the honest constant here: it is exactly
    // what the gate measures against for "reclaim at this position", which is
    // what a bare cursor is. A real target adds its own extent on top of this at
    // order time, so the ring never overstates a reclaim that can happen.
    const float targetExtent = kFallbackReclaimFootprintExtent;

    // Widest reach across the selection, so a mixed group shows the unit that
    // reaches furthest rather than a stack of overlapping rings - same rule the
    // selection pass above uses.
    float widestReach = 0.0f;
    for (moho::UserUnit* const unit : selectedUnits) {
      if (unit == nullptr || unit->mArmy != focusArmy) {
        continue;
      }

      const moho::RUnitBlueprint* const blueprint = static_cast<moho::IUnit*>(unit)->GetBlueprint();
      if (blueprint == nullptr) {
        continue;
      }

      // A unit with no build distance cannot reclaim at all; the task's own
      // gate would reject every target.
      const float maxBuildDistance = blueprint->Economy.MaxBuildDistance;
      if (maxBuildDistance <= 0.0f) {
        continue;
      }

      const float reach = maxBuildDistance + ReclaimFootprintExtentOf(*unit) + targetExtent;
      if (reach > widestReach) {
        widestReach = reach;
      }
    }

    if (widestReach <= 0.0f) {
      return;
    }

    const moho::math::Vector3f& cursorWorldPos = session.GetCursorInfo().mMouseWorldPos;

    moho::SRangeExtractionPayload payload{};
    payload.centerX = cursorWorldPos.x;
    payload.centerZ = cursorWorldPos.z;
    payload.innerRadius = 0.0f;
    payload.outerRadius = widestReach;

    // Geometry from the "Miscellaneous" profile, so thickness still scales with
    // zoom exactly as every other ring does - but the military red for the
    // colour, not that profile's own b09200.
    //
    // This is an Alt ring, and Alt's two rings are one answer: how far this
    // selection reaches, and how far the thing under it shoots. Drawing the
    // reach in the "Build Range" yellow made it read as the Shift ring instead,
    // and with a factory selected it is the *only* ring Alt puts up - a factory
    // carries no weapons, so the hovered-attack pass has nothing to draw
    // alongside it.
    const moho::SRangeRenderProfile* const militaryStyle = FindMilitaryStyleProfile(rangeRenderer);
    const moho::SRangeRenderProfile& style = (militaryStyle != nullptr) ? *militaryStyle : *buildRangeProfile;

    scratchPayload.clear();
    scratchPayload.push_back(payload);
    RenderRingBatch(
      buildRangeProfile->mOuterRingParams,
      camera,
      rangeRenderer,
      headIndex,
      style.mBuildRingColor,
      buildRangeProfile->mInnerRingParams,
      scratchPayload
    );
  }

  /**
   * Additive extension, gated on `range_RenderHoveredAttack`, which the loader leaves false. Draws the attack range of
   * whatever unit the cursor is over, at that unit's own position.
   */
  void RenderHoveredUnitAttackRange(
    moho::CWldSession& session,
    RangeExtractionPayloadVector& scratchPayload,
    moho::RangeRenderer& rangeRenderer,
    const moho::CameraImpl& camera,
    const float alpha,
    const unsigned int headIndex
  )
  {
    moho::UserEntity* const hoveredEntity = session.GetHoveredUserEntity();
    if (hoveredEntity == nullptr) {
      return;
    }

    moho::UserUnit* const hoveredUnit = hoveredEntity->IsUserUnit();
    if (hoveredUnit == nullptr) {
      return;
    }

    const moho::RUnitBlueprint* const blueprint = static_cast<moho::IUnit*>(hoveredUnit)->GetBlueprint();
    if (blueprint == nullptr) {
      return;
    }

    const moho::SRangeRenderProfile* attackProfile = nullptr;
    moho::SRangeExtractionPayload attackPayload{};

    for (const auto& [extractorName, profile] : rangeRenderer.mRangeProfiles) {
      if (!IsAttackRangeProfile(profile)) {
        continue;
      }

      moho::RangeExtractor* const extractor = moho::GetRangeExtractor(profile.mExtractorName);
      if (extractor == nullptr) {
        continue;
      }
      if (!moho::EntityCategory::HasBlueprint(blueprint, &profile.mCategoryFilter)) {
        continue;
      }

      // `Extract` (live entity), not `Range` (blueprint), for the same reason
      // the selection pass gives: a blueprint lists every weapon the unit
      // *could* have, upgrades included, so a UEF ACU would draw its unbuilt
      // TacNukeMissile's MaxRadius 256 - the full width of a 256-cell map -
      // instead of the 22-range gun it actually carries.
      moho::SRangeExtractionPayload payload{};
      if (!extractor->Extract(&payload, hoveredEntity, alpha)) {
        continue;
      }

      KeepWiderAttackRing(attackProfile, attackPayload, profile, payload);
    }

    if (attackProfile == nullptr) {
      return;
    }

    // Geometry from the profile that produced the radius, colour from
    // "AllMilitary" so the ring reads as attack range whichever weapon category
    // won.
    //
    // The *normal* colour lane, ff2c2c - not the rollover lane's ff6363. The
    // three lanes are not three shades of one colour to pick freely between:
    // `RangeBurn` writes `rangeColor` into the target verbatim
    // (`gamedata/effects/frame.fx`: `RangePS` returns its uniform, and the pass
    // is `SrcBlend = one; DestBlend = zero`), so the lane chosen *is* the pixel.
    // Dumped from a live "AllMilitary" profile, the two lanes decode to
    // (1.000, 0.173, 0.173) and (1.000, 0.388, 0.388) - RGB(255,44,44) against
    // RGB(255,99,99), which is the difference between a red ring and a pink one.
    // Rollover exists to brighten a ring the per-unit pass has already drawn in
    // the normal colour; this ring is on its own while a modifier is held, so
    // lightening it had nothing to lighten and only washed the red out to a
    // salmon pink. The sibling cursor pass above already draws its attack ring
    // from `mBuildRingColor` for the same reason.
    const moho::SRangeRenderProfile* const militaryStyle = FindMilitaryStyleProfile(rangeRenderer);
    const moho::SRangeRenderProfile& style = (militaryStyle != nullptr) ? *militaryStyle : *attackProfile;

    scratchPayload.clear();
    scratchPayload.push_back(attackPayload);
    RenderRingBatch(
      attackProfile->mOuterRingParams,
      camera,
      rangeRenderer,
      headIndex,
      style.mBuildRingColor,
      attackProfile->mInnerRingParams,
      scratchPayload
    );
  }

  /**
   * Callsite evidence: sole caller is `RangeRenderer::Render` (inside the `mRangeProfiles` tree walk). For the current
   * focus army's selected units.
   */
  void RenderSelectedUnitsRange(
    const moho::CWldSession& session,
    const fa::vector<moho::UserUnit*>& selectedUnits,
    RangeExtractionPayloadVector& outPayloads,
    const moho::SRangeRenderProfile& profile,
    const float alpha,
    std::vector<const moho::UserEntity*>* const outRingUnits = nullptr
  )
  {
    outPayloads.clear();
    if (!moho::range_RenderSelected) {
      return;
    }

    if (!ProfileParticipatesInPerUnitPasses(profile)) {
      return;
    }

    moho::RangeExtractor* const extractor = moho::GetRangeExtractor(profile.mExtractorName);
    if (extractor == nullptr) {
      return;
    }

    const moho::UserArmy* const focusArmy = session.GetFocusUserArmy();
    if (focusArmy == nullptr) {
      return;
    }

    for (moho::UserUnit* const unit : selectedUnits) {
      if (unit == nullptr || unit->mArmy != focusArmy) {
        continue;
      }

      auto* const iunit = static_cast<moho::IUnit*>(unit);
      const moho::RUnitBlueprint* const blueprint = iunit->GetBlueprint();
      if (blueprint == nullptr) {
        continue;
      }
      if (!moho::EntityCategory::HasBlueprint(blueprint, &profile.mCategoryFilter)) {
        continue;
      }

      moho::SRangeExtractionPayload payload{};
      if (extractor->Extract(&payload, unit, alpha)) {
        outPayloads.push_back(payload);
        if (outRingUnits != nullptr) {
          outRingUnits->push_back(unit);
        }
      }
    }
  }

  /**
   * Callsite evidence: sole caller is `RangeRenderer::Render`. Gated on `range_RenderHighlighted` per
   * `RangeRendererStartupRegistrations.h`'s reader map and re-confirmed here.
   */
  void RenderHighlightedUnitRange(
    moho::CWldSession& session,
    RangeExtractionPayloadVector& scratchPayload,
    moho::RangeRenderer& rangeRenderer,
    const moho::CameraImpl& camera,
    const float alpha,
    const unsigned int headIndex
  )
  {
    if (!moho::range_RenderHighlighted) {
      return;
    }

    moho::UserEntity* const hoveredEntity = session.GetHoveredUserEntity();
    if (hoveredEntity == nullptr) {
      return;
    }

    moho::UserUnit* const hoveredUnit = hoveredEntity->IsUserUnit();
    if (hoveredUnit == nullptr) {
      return;
    }

    if (session.GetFocusUserArmy() != hoveredEntity->mArmy) {
      return;
    }

    auto* const iunit = static_cast<moho::IUnit*>(hoveredUnit);
    const moho::RUnitBlueprint* const blueprint = iunit->GetBlueprint();
    if (blueprint == nullptr) {
      return;
    }

    for (const auto& [extractorName, profile] : rangeRenderer.mRangeProfiles) {

      moho::RangeExtractor* const extractor = moho::GetRangeExtractor(profile.mExtractorName);
      if (extractor == nullptr) {
        continue;
      }
      if (!ProfileParticipatesInPerUnitPasses(profile)) {
        continue;
      }
      if (!moho::EntityCategory::HasBlueprint(blueprint, &profile.mCategoryFilter)) {
        continue;
      }

      moho::SRangeExtractionPayload payload{};
      if (!extractor->Extract(&payload, hoveredEntity, alpha)) {
        continue;
      }

      scratchPayload.clear();
      scratchPayload.push_back(payload);
      RenderRingBatch(
        profile.mOuterRingParams,
        camera,
        rangeRenderer,
        headIndex,
        profile.mHighlightedRingColor,
        profile.mInnerRingParams,
        scratchPayload
      );
    }
  }

  /**
   * Clears `outPayloads`, then, when the session has a focus army whose no-rush timer is still running, appends that
   * army's no-rush zone as one ring: centre `mArmyStart + mNoRushOffset`, inner radius 0.
   */
  void ExtractFocusArmyNoRushRange(
    const moho::CWldSession& session,
    RangeExtractionPayloadVector& outPayloads
  )
  {
    outPayloads.clear();

    const moho::UserArmy* const focusArmy = session.GetFocusArmy();
    if (focusArmy == nullptr) {
      return;
    }

    const moho::SSTIArmyVariableData& armyData = focusArmy->mVarDat;
    if (armyData.mNoRushTimer <= 0) {
      return;
    }

    const moho::SRangeExtractionPayload noRushZone{
      armyData.mArmyStart.x + armyData.mNoRushOffset.x,
      armyData.mArmyStart.y + armyData.mNoRushOffset.y,
      0.0f,
      armyData.mNoRushRadius,
    };
    outPayloads.push_back(noRushZone);
  }

  constexpr std::string_view kAlliedIntelProfiles[] = {
    "Radar",
    "Sonar",
    "Omni",
    "CounterIntel",
    "AllIntel",
  };

  [[nodiscard]] moho::EAlliedRangeMode ResolveAlliedRangeMode(
    const int value
  ) noexcept
  {
    if (value <= 0) {
      return moho::EAlliedRangeMode::Off;
    }
    if (value == 1) {
      return moho::EAlliedRangeMode::BuildingsOnly;
    }
    return moho::EAlliedRangeMode::AllUnits;
  }

  void CollectAlliedRangeCandidates(
    const moho::CWldSession& session,
    moho::CameraImpl& camera,
    const moho::EAlliedRangeMode alliedMode,
    const fa::vector<moho::SRangeRenderProfile>& visibleProfiles,
    scfa::core::FastVectorN<moho::WeakPtr<moho::UserEntity>, 40>& outAlliedPool
  )
  {
    if (alliedMode == moho::EAlliedRangeMode::Off) {
      return;
    }
    const moho::UserArmy* const focusArmy = session.GetFocusUserArmy();
    const auto* const allUnits = camera.GetAllUnitsInFrustum();
    if (focusArmy == nullptr || allUnits == nullptr) {
      return;
    }

    for (const moho::WeakPtr<moho::UserEntity>& weakRef : *allUnits) {
      moho::UserEntity* const entity = weakRef.GetObjectPtr();
      if (entity == nullptr || entity->mArmy == nullptr || entity->mArmy == focusArmy || entity->IsBeingBuilt()) {
        continue;
      }
      // Match AlliedBlipOverrides / UserArmy intel sharing: creator army grants alliance to focus.
      if (!entity->mArmy->IsAlly(focusArmy->mArmyIndex)) {
        continue;
      }
      const moho::UserUnit* const unit = entity->IsUserUnit();
      if (unit == nullptr || unit->mUnitConstDat.mFake) {
        continue;
      }
      const moho::RUnitBlueprint* const blueprint = static_cast<const moho::IUnit*>(unit)->GetBlueprint();
      if (blueprint == nullptr || !moho::ShouldIncludeAlliedBlueprint(*blueprint, alliedMode)) {
        continue;
      }
      const bool matchesVisibleIntel =
        std::ranges::any_of(visibleProfiles, [blueprint](const moho::SRangeRenderProfile& profile) noexcept {
        return profile.mAlliedGroup == moho::EAlliedRangeGroup::Intel &&
          moho::EntityCategory::HasBlueprint(blueprint, &profile.mCategoryFilter);
      });
      if (!matchesVisibleIntel) {
        continue;
      }
      // Dead units are filtered by func_ExtractRanges.
      outAlliedPool.push_back(weakRef);
    }
  }
} // namespace

namespace moho
{
  RangeRenderer::RangeRenderer()
    : mRangeProfiles{}
    , mVisibleProfiles{}
    , mIndexCount(0u)
    , mVertexCount(0u)
    , mGeometry{}
    , mDynamicRingVertexCount(0u)
    , mDynamicVertexBuffer{}
    , mFrame{}
  {}

  RangeRenderer::~RangeRenderer()
  {
    mVisibleProfiles.clear();
    ResetRenderResources();
  }

  void RangeRenderer::ResetRenderResources() noexcept
  {
    mFrame.ResetTransientResources();
    mDynamicVertexBuffer.reset();
    mGeometry.Reset();
    mDynamicRingVertexCount = 0u;
    mIndexCount = 0u;
    mVertexCount = 0u;
  }

  void RangeRenderer::Init()
  {
    ResetRenderResources();

    auto* const device = scfa::gal::Device::GetInstance();
    if (!device) {
      return;
    }

    mGeometry.mVertexFormat = device->CreateVertexFormat(17u);

    mVertexCount = kRangeVertexCount;
    mIndexCount = kRangeIndexCount;

    scfa::gal::VertexBufferContext primaryVertexBufferContext{};
    primaryVertexBufferContext.vertexCount_ = mVertexCount;
    primaryVertexBufferContext.stride_ = kPrimaryVertexStrideBytes;
    primaryVertexBufferContext.type_ = 2u;
    primaryVertexBufferContext.usage_ = 1u;
    mGeometry.mVertexBuffer = device->CreateVertexBuffer(&primaryVertexBufferContext);

    scfa::gal::VertexBufferContext dynamicVertexBufferContext{};
    dynamicVertexBufferContext.vertexCount_ = kDynamicVertexCapacity;
    dynamicVertexBufferContext.stride_ = kDynamicVertexStrideBytes;
    dynamicVertexBufferContext.type_ = 3u;
    dynamicVertexBufferContext.usage_ = 2u;
    mDynamicVertexBuffer = device->CreateVertexBuffer(&dynamicVertexBufferContext);
    mDynamicRingVertexCount = 0u;

    scfa::gal::IndexBufferContext indexBufferContext{};
    indexBufferContext.format_ = 1u;
    indexBufferContext.size_ = mIndexCount;
    indexBufferContext.type_ = 1u;
    mGeometry.mIndexBuffer = device->CreateIndexBuffer(&indexBufferContext);

    if (mGeometry.mVertexBuffer) {
      float* const vertexData =
        static_cast<float*>(mGeometry.mVertexBuffer->Lock(0u, 0u, static_cast<scfa::gal::MohoD3DLockFlags>(0)));

      if (vertexData) {
        for (std::uint32_t i = 0u; i < kRangeRingSegmentCount; ++i) {
          const float angle = static_cast<float>(i) * kRangeAngleStepRadians;
          const float x = std::cos(angle);
          const float z = std::sin(angle);

          // Vertical extents come from the map's own height range, published by
          // Sim::Create_exxt.
          const float upperBandHeight = moho::patch_maxMapHeight;
          const float lowerBandHeight = moho::patch_minMapHeight;
          sRingTemplateLowerHeight = std::min(upperBandHeight, lowerBandHeight);
          sRingTemplateUpperHeight = std::max(upperBandHeight, lowerBandHeight);
          sRingTemplateHeightsKnown = true;

          WriteRingBandVertex(vertexData, i, x, upperBandHeight, z, 1.0f, 0.0f);
          WriteRingBandVertex(vertexData, i + kRangeRingSegmentCount, x, upperBandHeight, z, 0.0f, 1.0f);
          WriteRingBandVertex(vertexData, i + (kRangeRingSegmentCount * 2u), x, lowerBandHeight, z, 1.0f, 0.0f);
          WriteRingBandVertex(vertexData, i + (kRangeRingSegmentCount * 3u), x, lowerBandHeight, z, 0.0f, 1.0f);
        }
      }

      mGeometry.mVertexBuffer->Unlock();
    }

    if (mGeometry.mIndexBuffer) {
      std::int16_t* const indexData = mGeometry.mIndexBuffer->Lock(0u, 0u, static_cast<scfa::gal::MohoD3DLockFlags>(0));

      if (indexData) {
        std::uint32_t writeIndex = 0u;
        writeIndex = AppendRingStripIndices(writeIndex, indexData, 0u, 45u, 45u, true);
        writeIndex = AppendRingStripIndices(writeIndex, indexData, 90u, 135u, 45u, true);
        writeIndex = AppendRingStripIndices(writeIndex, indexData, 0u, 45u, 90u, false);
        writeIndex = AppendRingStripIndices(writeIndex, indexData, 45u, 90u, 90u, true);
      }

      mGeometry.mIndexBuffer->Unlock();
    }
    sRangeTemplateGeneration.fetch_add(
      1U, std::memory_order_release
    ); // Added in our engine implementation, see TemplateGeneration
  }

  std::uint64_t RangeRenderer::TemplateGeneration() noexcept
  {
    return sRangeTemplateGeneration.load(std::memory_order_acquire);
  }

  /**
   * See the declaration's own evidence block for the camera-type / callsite proof. - if `range_RenderBuild`, runs the
   * build-placement preview pass (`RenderBuildRingsUnderCursor`), and ours for the touch scheme's draft
   * (`RenderDraftRings`).
   */
  void RangeRenderer::Render(
    CWldSession* const worldSession,
    CameraImpl* const camera,
    const unsigned int viewportHeadIndex,
    const float alpha
  )
  {
    if (worldSession == nullptr || camera == nullptr) {
      return;
    }

    RangeExtractionPayloadVector scratchPayload;

    if (range_RenderBuild) {
      RenderBuildRingsUnderCursor(*worldSession, scratchPayload, *this, *camera, viewportHeadIndex);
      RenderDraftRings(scratchPayload, *this, *camera, viewportHeadIndex);
    }

    // While this is on it *replaces* the three per-unit passes below rather
    // than adding to them: the point of drawing at the cursor is to preview
    // coverage at a position, and leaving the unit's own rings up at the same
    // time gives two sets of rings for one answer.
    if (range_RenderSelectedAtCursor) {
      RenderSelectionRingsUnderCursor(*worldSession, scratchPayload, *this, *camera, alpha, viewportHeadIndex);
      return;
    }

    // Like the pass above these replace the three per-unit passes rather than
    // adding to them, so what a held modifier puts up is the only thing on
    // screen while it is held.
    //
    // The two are independent flags and compose: a mod that raises both - which
    // is what "Alt, with something selected" does - gets the selection's reclaim
    // reach at the cursor *and* the attack range of the unit under it, which are
    // answers to two different questions and are drawn in two different colours.
    if (range_RenderReclaimAtCursor || range_RenderHoveredAttack) {
      if (range_RenderReclaimAtCursor) {
        RenderReclaimRingUnderCursor(*worldSession, scratchPayload, *this, *camera, viewportHeadIndex);
      }
      if (range_RenderHoveredAttack) {
        RenderHoveredUnitAttackRange(*worldSession, scratchPayload, *this, *camera, alpha, viewportHeadIndex);
      }
      return;
    }

    fa::vector<UserUnit*> selectedUnits;
    if (range_RenderSelected) {
      worldSession->GetSelectionUnits(selectedUnits);
    }

    // Every profile's selected-unit rings, and the units that got one.
    struct SelectedRings
    {
      RangeExtractionPayloadVector payloads;
      std::vector<const UserEntity*> units; // sorted
      bool drawn = false;
    };
    std::vector<SelectedRings> selectedRings(mRangeProfiles.size());
    {
      auto rings = selectedRings.begin();
      for (const auto& [extractorName, profile] : mRangeProfiles) {
        RenderSelectedUnitsRange(*worldSession, selectedUnits, rings->payloads, profile, alpha, &rings->units);
        std::ranges::sort(rings->units);
        ++rings;
      }
    }

    // (FAF FA-Binary-Patches RangeRings.cpp drops those units from the overlay
    // instead; the overlay's shape then ends at each edge of the selection, and
    // its end arcs show as circles inside the overlay. That is not carried.)
    //
    // Changed in our engine implementation, the same image with every ring drawn
    // once: a visible profile's selected rings are drawn first and their shape
    // is kept in the stencil (`keepShapeInStencil`); the overlay then draws only
    // the units without a selected ring, and its "Cast" skips the kept shape, so
    // its merged shape and outline cover the whole group as before. On 2000
    // engineers packed one unit apart (tools/scenarios/1p-ringperf-main.yaml,
    // D3D12) the Ranges pass took 7.4 ms of GPU time with none selected, 13.5
    // with half and 15.3 with all drawn twice; this way 7.3, 7.3 and 8.0.
    // Selected rings of profiles not in the overlay are drawn afterwards, as
    // before.
    if (!mVisibleProfiles.empty()) {
      if (const auto* const frustumList = camera->GetArmyUnitsInFrustum(); frustumList != nullptr) {
        // A copy for the length of the pass.
        const scfa::core::FastVectorN<WeakPtr<UserEntity>, 40> candidatePool(*frustumList);

        const EAlliedRangeMode alliedMode = ResolveAlliedRangeMode(range_RenderAlliedIntel);
        scfa::core::FastVectorN<WeakPtr<UserEntity>, 40> alliedPool;
        if (
          alliedMode != EAlliedRangeMode::Off &&
          std::ranges::any_of(mVisibleProfiles, [](const SRangeRenderProfile& p) noexcept {
          return p.mAlliedGroup == EAlliedRangeGroup::Intel;
        })
        ) {
          CollectAlliedRangeCandidates(*worldSession, *camera, alliedMode, mVisibleProfiles, alliedPool);
        }

        for (SRangeRenderProfile& profile : mVisibleProfiles) {
          SelectedRings* selected = nullptr;
          if (const auto match = mRangeProfiles.find(profile.mExtractorName); match != mRangeProfiles.end()) {
            SelectedRings& rings = selectedRings[std::distance(mRangeProfiles.begin(), match)];
            if (!rings.payloads.empty() && !rings.drawn) {
              selected = &rings;
              const SRangeRenderProfile& registered = match->second;
              RenderRingBatch(
                registered.mOuterRingParams,
                *camera,
                *this,
                viewportHeadIndex,
                registered.mSelectedRingColor,
                registered.mInnerRingParams,
                rings.payloads,
                true
              );
              rings.drawn = true;
            }
          }

          scratchPayload.clear();
          func_ExtractRanges(
            candidatePool, alpha, profile, scratchPayload, selected != nullptr ? &selected->units : nullptr
          );
          if (profile.mAlliedGroup == EAlliedRangeGroup::Intel && !alliedPool.empty()) {
            func_ExtractRanges(alliedPool, alpha, profile, scratchPayload);
          }
          if (selected != nullptr && scratchPayload.empty()) {
            // Nothing left to draw over the kept selection shape: clear it here.
            if (RangeFieldRenderer& field = RangeFieldRenderer::Get(); field.Collecting()) {
              field.Field().DropKeptShape();
            } else {
              scfa::gal::Device::GetInstance()->Clear(false, false, true, 0xFFFFFFFFu, 1.0f, 0);
            }
            continue;
          }
          RenderRingBatch(
            profile.mOuterRingParams,
            *camera,
            *this,
            viewportHeadIndex,
            profile.mBuildRingColor,
            profile.mInnerRingParams,
            scratchPayload
          );
        }
      }
    }

    {
      auto rings = selectedRings.begin();
      for (const auto& [extractorName, profile] : mRangeProfiles) {
        if (!rings->drawn) {
          RenderRingBatch(
            profile.mOuterRingParams,
            *camera,
            *this,
            viewportHeadIndex,
            profile.mSelectedRingColor,
            profile.mInnerRingParams,
            rings->payloads
          );
        }
        ++rings;
      }
    }

    RenderHighlightedUnitRange(*worldSession, scratchPayload, *this, *camera, alpha, viewportHeadIndex);

    ExtractFocusArmyNoRushRange(*worldSession, scratchPayload);
    constexpr RangeRingRadiusParams kNoRushOuterRing{1.0f, 2.0f};
    constexpr RangeRingRadiusParams kNoRushInnerRing{0.1f, 1.0f};
    constexpr RangeRingColor kNoRushRingColor{0.2f, 0.2f, 0.2f, 0.2f};
    RenderRingBatch(
      kNoRushOuterRing, *camera, *this, viewportHeadIndex, kNoRushRingColor, kNoRushInnerRing, scratchPayload
    );
  }

  bool RangeRenderer::GatherInView(
    CWldSession* const worldSession,
    CameraImpl* const camera,
    const unsigned int viewportHeadIndex,
    const float alpha
  )
  {
    mGathered = false;
    RangeFieldRenderer& field = RangeFieldRenderer::Get();
    if (!field.IsActive() && (!range_ViewCull || mShowsFor > 0)) {
      --mShowsFor; // RenderInView gathers again here: with rings in view, look only now and then
      return true;
    }
    RangeViewFootprint footprint{};
    IWldTerrainRes* const terrain = REN_GetTerrainRes();
    if (
      camera == nullptr || terrain == nullptr || range_Fill ||
      !BuildGroundFootprint(camera->CameraGetView(), terrain->GetHeightField(), footprint)
    ) {
      return true; // not known here
    }
    if (footprint.count == 0u) {
      return !range_ViewCull; // none of the ground a ring reaches is in view
    }
    mGatheredBounds = {footprint.points[0].x, footprint.points[0].y, footprint.points[0].x, footprint.points[0].y};
    for (std::uint32_t i = 1u; i < footprint.count; ++i) {
      mGatheredBounds.minX = std::min(mGatheredBounds.minX, footprint.points[i].x);
      mGatheredBounds.maxX = std::max(mGatheredBounds.maxX, footprint.points[i].x);
      mGatheredBounds.minZ = std::min(mGatheredBounds.minZ, footprint.points[i].y);
      mGatheredBounds.maxZ = std::max(mGatheredBounds.maxZ, footprint.points[i].y);
    }
    field.Begin();
    Render(worldSession, camera, viewportHeadIndex, alpha);
    field.Keep();
    mGathered = true;
    const bool shows = field.Field().AnyEdgeIn(mGatheredBounds);
    mShowsFor = shows ? 15 : 0;
    return shows || !range_ViewCull;
  }

  void RangeRenderer::RenderInView(
    CWldSession* const worldSession,
    CameraImpl* const camera,
    const unsigned int viewportHeadIndex,
    const float alpha,
    const RangeFieldView& view
  )
  {
    // the original's optional fill (`range_Fill`) blends each batch over the ones before it
    RangeFieldRenderer& field = RangeFieldRenderer::Get();
    if (
      !std::exchange(mGathered, false) || view.camera == nullptr || !field.IsActive() ||
      !field.Worthwhile(mGatheredBounds)
    ) {
      Render(worldSession, camera, viewportHeadIndex, alpha);
      return;
    }
    // the template ends exactly at the highest ground: a point there found from the depth may round to just above it
    constexpr float kHeightRounding = 0.5f;
    field.Draw(view, mGatheredBounds, sRingTemplateLowerHeight, sRingTemplateUpperHeight + kHeightRounding);
  }

  /**
   * Rebuilds visible range profiles by resolving each category key through the
   * range-profile tree and appending matching profile values in caller order.
   */
  void RangeRenderer::MoveCategories(
    const fa::vector<fa::string>& categories
  )
  {
    mVisibleProfiles.clear();

    for (const fa::string& category : categories) {
      const SRangeRenderProfileMap::const_iterator match = mRangeProfiles.find(category);
      if (match == mRangeProfiles.end()) {
        continue;
      }

      mVisibleProfiles.push_back(match->second);
    }
  }

  /**
   * Finds-or-inserts one range-profile entry by extractor key in `RangeRenderer::mRangeProfiles`, then writes category
   * mask, packed ring colors, and inner/outer ring radius lanes into the destination payload.
   */
  void ApplyRangeProfileFilterToRenderer(
    const std::uint32_t highlightedColorPacked,
    const EntityCategorySet* const categoryFilter,
    RangeRenderer* const rangeRenderer,
    const std::string_view extractorName,
    const std::uint32_t buildColorPacked,
    const std::uint32_t selectedColorPacked,
    const RangeRingRadiusParams& innerRingParams,
    const RangeRingRadiusParams& outerRingParams
  )
  {
    if (rangeRenderer == nullptr || categoryFilter == nullptr) {
      return;
    }

    fa::string extractorKey{};
    extractorKey.assign_owned(extractorName);

    SRangeRenderProfile profile{};
    profile.mExtractorName.assign_owned(extractorKey.view());
    profile.mCategoryFilter.mUniverse = categoryFilter->mUniverse;
    profile.mCategoryFilter.mBits.mFirstWordIndex = categoryFilter->mBits.mFirstWordIndex;
    (void)scfa::FastVectorN2RebindAndCopy(&profile.mCategoryFilter.mBits.mWords, &categoryFilter->mBits.mWords);
    profile.mBuildRingColor = DecodePackedRgbaColor(buildColorPacked);
    profile.mSelectedRingColor = DecodePackedRgbaColor(selectedColorPacked);
    profile.mHighlightedRingColor = DecodePackedRgbaColor(highlightedColorPacked);
    profile.mInnerRingParams = innerRingParams;
    profile.mOuterRingParams = outerRingParams;
    profile.mAlliedGroup = AlliedRangeGroupForProfile(extractorName);

    rangeRenderer->mRangeProfiles[extractorKey] = profile;
  }

  EAlliedRangeGroup AlliedRangeGroupForProfile(
    const std::string_view extractorName
  ) noexcept
  {
    const bool isIntel =
      std::ranges::any_of(kAlliedIntelProfiles, [extractorName](const std::string_view name) noexcept {
      return name == extractorName;
    });
    return isIntel ? EAlliedRangeGroup::Intel : EAlliedRangeGroup::None;
  }

  bool ShouldIncludeAlliedBlueprint(
    const RUnitBlueprint& blueprint,
    const EAlliedRangeMode alliedMode
  ) noexcept
  {
    if (alliedMode == EAlliedRangeMode::Off) {
      return false;
    }
    if (alliedMode == EAlliedRangeMode::BuildingsOnly) {
      return blueprint.Physics.MotionType == RULEUMT_None;
    }
    return true;
  }

  /**
   * Per-visible-profile extraction pass for `RangeRenderer::Render` Phase 2. Resolves the registered range extractor by
   * the profile's extractor name, walks the pre-collected candidate selection-weak-ref pool.
   */
  void func_ExtractRanges(
    const scfa::fastvector<WeakPtr<UserEntity>>& candidatePool,
    const float interpolationAlpha,
    const SRangeRenderProfile& profile,
    SRangeExtractionPayloadVector& outRingPayloadVector,
    const std::vector<const UserEntity*>* const skippedUnits
  )
  {
    // Resolve the extractor for this profile.
    RangeExtractor* const extractor = GetRangeExtractor(profile.mExtractorName);
    if (extractor == nullptr) {
      return;
    }

    for (const WeakPtr<UserEntity>& candidate : candidatePool) {
      UserEntity* const userEntity = candidate.GetObjectPtr();
      if (userEntity == nullptr) {
        continue;
      }
      if (userEntity->IsBeingBuilt()) {
        continue;
      }

      UserUnit* const userUnit = userEntity->IsUserUnit();
      if (userUnit == nullptr) {
        continue;
      }

      IUnit* const iunitBridge = static_cast<IUnit*>(userUnit);
      if (iunitBridge->IsDead() || iunitBridge->DestroyQueued()) {
        continue;
      }

      const RUnitBlueprint* const blueprint = iunitBridge->GetBlueprint();
      if (blueprint == nullptr) {
        continue;
      }

      if (!EntityCategory::HasBlueprint(blueprint, &profile.mCategoryFilter)) {
        continue;
      }

      if (skippedUnits != nullptr && std::ranges::binary_search(*skippedUnits, userEntity)) {
        continue;
      }

      SRangeExtractionPayload payload{};
      if (extractor->Extract(&payload, userEntity, interpolationAlpha)) {
        outRingPayloadVector.push_back(payload);
      }
    }
  }
} // namespace moho
