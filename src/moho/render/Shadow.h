// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
#pragma once

#include <cstddef>
#include <cstdint>

#include <memory>

#include "moho/render/ShadowCasterRegion.h"
#include "moho/render/camera/GeomCamera3.h"

namespace moho
{
  class CHeightField;
  class TerrainCommon;

  class CD3DDepthStencil;
  class CD3DRenderTarget;
  class ID3DVertexSheet;

  /**
   * One viewport's shadow-map renderer: the render targets the shadow depth is
   * drawn into, the light-space camera it is drawn with, and the fullscreen
   * quad used by the blur passes.
   *
   * 8-byte aligned through mCamera: GeomCamera3's CGeomSolid3 planes are an
   * 8-aligned fastvector_n.
   */
  /**
   * Added in our engine implementation (the map editor's mesh terrain): a height range the shadow map must also hold,
   * besides the height field's. Ground drawn as models (a mesh map's patches) can lie below or above the height
   * field, and the light camera fitted to the height field alone leaves it past its far plane, all in shadow. Empty
   * (min > max) when nothing asks for it.
   */
  extern float ren_ShadowExtraMinY;
  extern float ren_ShadowExtraMaxY;

  /**
   * Added in our engine implementation (ren_ShadowGround): for the tesselator's mesh of the ground as `camera` sees it,
   * which the shadow map draws too: the region the ground outside the view is kept for while its shadow can reach it.
   * Inactive while the ground casts no shadow, as with the shipped lookup or with none at all.
   */
  [[nodiscard]] ShadowCasterRegion ShadowGroundRegion(
    const GeomCamera3& camera,
    const CHeightField& heightField,
    const moho::math::Vector3f& sunDirection
  );

  class Shadow
  {
  public:
    Shadow();

    /**
     * Releases every held render resource through the shared reset path.
     */
    virtual ~Shadow();

    /**
     * Rebuilds the shadow render resources for one fidelity level. Latches the current
     * `ren_ShadowSize`/`ren_ShadowBlur` tuning, releases whatever was held before, and - when fidelity is non-zero.
     */
    int Init(int fidelity);

    /**
     * Builds the light-space camera the shadow map is rendered with, and reports whether there is anything to render.
     * Clips the view frustum against the terrain, fits an orthographic light volume to whatever survives.
     */
    bool PrepareLightCamera(const GeomCamera3& viewCamera, const moho::math::Vector3f& sunDirection, float zoom);

    /**
     * Draws the shadow map: terrain depth then meshes, from the light
     * camera, followed by the separable variance blur when it is enabled.
     */
    void RenderShadowMap(TerrainCommon* terrain, const GeomCamera3& viewCamera);

    /**
     * The frame's shadow pass: rebuild on a tuning change, derive the light
     * camera, draw the map.
     */
    void RenderFrameShadows(TerrainCommon* terrain, const GeomCamera3& viewCamera, float zoom);

    /**
     * Clears the cached fidelity/blur/size settings and releases every render resource the shadow renderer holds.
     * Reached from the destructor, from `Init`, and from `WRenViewport::D3DWindowOnDeviceExit`.
     */
    int ReleaseRenderResources() noexcept;

    /**
     * Returns a retained copy of the shadow-map render target so a shader
     * variable can sample it.
     */
    std::shared_ptr<CD3DRenderTarget>& GetShadowMap(std::shared_ptr<CD3DRenderTarget>& outShadowMap) const;

    /**
     * The texture the terrain lighting passes sample: the second blur target
     * when blur is on, otherwise the raw shadow map, as a retained copy.
     */
    [[nodiscard]] std::shared_ptr<CD3DRenderTarget> GetShadowTexture() const;

  public:
    // Is the hole MSVC leaves after the vfptr of an 8-aligned class
    // (see the class comment): the constructor never writes it.
    std::int32_t mShadowFidelity;
    bool mShadowBlurEnabled;
    std::int32_t mShadowSize;

    // Set to 1 by the light/camera setup immediately after GeomCamera3::Init
    // succeeds, and cleared at its entry. The render pass branches on it: set
    // means draw the shadow map, clear means only clear the targets for this
    // frame.
    bool mShadowCameraValid;

    GeomCamera3 mCamera;

    // Drawn into by the render pass and sampled by the mesh/terrain shaders
    // through GetShadowMap.
    std::shared_ptr<CD3DRenderTarget> mShadowMap;

    // Blur ping-pong targets; only allocated when mShadowBlurEnabled.
    std::shared_ptr<CD3DRenderTarget> mBlurTargetA;
    std::shared_ptr<CD3DRenderTarget> mBlurTargetB;

    std::shared_ptr<CD3DDepthStencil> mDepthStencil;

    // Unit quad the blur passes draw; built once by Init.
    std::shared_ptr<ID3DVertexSheet> mQuadVertexSheet;

    // Two further reference-counted slots. The constructor null-clears them and
    // the reset helper releases them exactly like the five above, so they are
    // handles of the same shape - but no function in this binary reads or
    // writes either one, so their pointee type cannot be named yet.
    std::shared_ptr<void> mUnreferencedResources[2];
  };

  static_assert(alignof(Shadow) == 8, "Shadow must be 8-aligned");

  /**
   * Added in our engine implementation (`ren_ShadowCascades`): the shadow textures' width in texels. With cascades on
   * it is the 2x2 atlas of `mShadowSize` tiles (scfa/gal/effects/ShadowCascades.h), otherwise `mShadowSize`.
   */
  [[nodiscard]] int ShadowTextureSize(const Shadow& shadow);

  /**
   * Added in our engine implementation (`ren_ShadowCascades`): texels across the whole-view shadow map, the space the
   * effects' shadow coordinates are in: its atlas tile's viewport with cascades on.
   */
  [[nodiscard]] int ShadowMapTexels(const Shadow& shadow);
} // namespace moho
