// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
#include "moho/effects/rendering/CEfxEmitter.h"
#include "moho/effects/rendering/EffectSteps.h"
#include "platform/Interlocked.h"
#include "legacy/math/X87Math.h"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <typeinfo>

#include "scfa/core/containers/ArchiveSerialization.h"
#include "scfa/core/containers/ReadArchive.h"
#include "scfa/gal/Matrix.h"
#include "scfa/core/reflection/Reflection.h"
#include "moho/ai/CAiReconDBImpl.h"
#include "moho/effects/rendering/CEffectManagerImpl.h"
#include "moho/effects/rendering/EffectHost.h"
#include "moho/effects/rendering/EffectTickObserver.h"
#include "moho/effects/rendering/IEffectManager.h"
#include "moho/entity/Entity.h"
#include "moho/math/QuaternionMath.h"
#include "moho/render/EEmitterCurve.h"
#include "moho/render/EEmitterParam.h"
#include "moho/resource/blueprints/REmitterBlueprint.h"
#include "moho/render/camera/GeomCamera3.h"
#include "moho/render/camera/VTransform.h"
#include "moho/sim/CArmyImpl.h"
#include "moho/sim/Sim.h"
#include "moho/math/Sphere3.h"

#include <intrin.h>

#include "moho/misc/Stats.h"
#include "moho/misc/StatItem.h"
#include "moho/math/MathReflection.h"
#include "moho/particles/BeamRenderHelpers.h"
#include "moho/particles/SParticleBuffer.h"
#include "moho/resource/CParticleTexture.h"
#include "moho/sim/CDebugCanvas.h"
#include "moho/sim/STIMap.h"
#include "moho/ui/SDebugLine.h"

namespace moho
{
  // Debug console flags defined in EffectLuaStartupRegistrations.cpp / CWorldParticles.cpp.
  extern bool dbg_Emitter;
  extern float efx_WaterOffset;

  // Added in our engine implementation (dedicated-server plan WPL.4): defined here,
  // beside the emitters that read it, rather than in moho/particles/CWorldParticles.cpp
  // (particle drawing), which registers its console variable. Constant-initialised.
  // Buckets at or below it draw in the pass before the water surface, buckets at or
  // above it in the pass after. The stock ship-wake emitters use SortOrder -101, so they
  // draw in both passes.
  float efx_ParticleWaterSurface = -101.0F;
} // namespace moho

namespace
{
  // Engine-stat handle for "Render_ActiveEmitters", resolved once on first tick.
  moho::StatItem* sEngineStatRenderActiveEmitters = nullptr;

  [[nodiscard]] int CeilByRint(
    const float value
  ) noexcept
  {
    const float rounded = std::nearbyint(value);
    return static_cast<int>(rounded) + (value > rounded ? 1 : 0);
  }

  [[nodiscard]] int FloorByRint(
    const float value
  ) noexcept
  {
    const float rounded = std::nearbyint(value);
    return static_cast<int>(rounded) - (value < rounded ? 1 : 0);
  }

  [[nodiscard]] float ProjectViewportDepthRow1(
    const moho::VMatrix4& viewport,
    const moho::math::Vector3f& point
  ) noexcept
  {
    return (point.x * viewport.r[1].x) + (point.y * viewport.r[1].y) + (point.z * viewport.r[1].z) + viewport.r[1].w;
  }

  /**
   * Returns whether emitter LOD depth check passes for the provided camera
   * viewport row (`lodCutoff <= 0 || projectedDepth <= lodCutoff`).
   */
  [[nodiscard]] bool PassesEmitterLodDepthCutoffForViewport(
    const float lodCutoff,
    const moho::math::Vector3f& emitterPosition,
    const moho::VMatrix4& viewport
  ) noexcept
  {
    return lodCutoff <= 0.0f || ProjectViewportDepthRow1(viewport, emitterPosition) <= lodCutoff;
  }

} // namespace

namespace moho
{
  scfa::RType* CEfxEmitter::sType = nullptr;

  /**
   * Lazily resolves the concrete emitter RTTI descriptor.
   */
  scfa::RType* CEfxEmitter::GetClass() const
  {
    if (!sType) {
      sType = scfa::LookupRType(typeid(CEfxEmitter));
    }
    return sType;
  }

  /**
   * Default-constructs one emitter on top of the freshly-constructed `CEffectImpl` base. - zeros `mEmitterType`; - arms
   * `mCurves` empty on its own inline window; - resets blueprint pointer, lifetime.
   */
  CEfxEmitter::CEfxEmitter()
    : CEffectImpl()
    , mEmitterType(static_cast<EmitterType>(0))
    , mCurves{}
    , mBlueprint(nullptr)
    , mTotalEmissions(0.0f)
    , mLife(0u)
    , mParticle()
    , mValid(false)
    , mZCurveMask(0u)
    , mMaxLifetime(0)
    , mVisible(false)
    , mLastUpdate(0u)
    , mPos{0.0f, 0.0f, 0.0f}
  {}

  /**
   * Blueprint-driven emitter constructor. Chains the manager-bound `CEffectImpl` base ctor, fills `mCurves` with 21
   * default curves, sizes the param/texture/string lanes, seeds the emit position plus three fixed defaults.
   */
  CEfxEmitter::CEfxEmitter(
    CEffectManagerImpl* const manager,
    const moho::math::Vector3<float>& position,
    const int scriptObjectToken,
    const REmitterBlueprint* const blueprint
  )
    : CEffectImpl(manager, scriptObjectToken)
    , mEmitterType(static_cast<EmitterType>(0))
    , mCurves{}
    , mBlueprint(nullptr)
    , mTotalEmissions(0.0f)
    , mLife(0u)
    , mParticle()
    , mValid(false)
    , mZCurveMask(0u)
    , mMaxLifetime(0)
    , mVisible(false)
    , mLastUpdate(0u)
    , mPos{0.0f, 0.0f, 0.0f}
  {
    // 21 default curves, one per EEmitterCurve lane. The temporary is
    // default-initialized, not value-initialized, so all 21 curves start with
    // indeterminate bounds and get them from the blueprint below. Capacity is
    // exactly 21, so the fill never leaves the inline window.
    const SEfxCurve defaultCurve;
    mCurves.resize(kEmitterCurveCount, defaultCurve);

    // Size the effect runtime lanes.
    mParams.resize(EFFECT_LASTPARAM, 0.0f); // 26 param floats
    mParticleTextures.resize(2, nullptr);
    {
      const fa::string emptyString;
      mStrings.resize(2, emptyString);
    }

    // Seed emit position and the three fixed defaults.
    SetNParam(EFFECT_POSITION, position.data(), 3);
    SetFloatParam(EFFECT_TICKINCREMENT, 1.0f);
    SetFloatParam(EFFECT_TICKCOUNT, 0.0f);
    SetFloatParam(EFFECT_SCALE, 1.0f);

    mBlueprint = const_cast<REmitterBlueprint*>(blueprint);
    mFidelities = EFFECT_Fidelities(blueprint);
    if (blueprint != nullptr) {
      if (!EFFECT_LifetimeOnly()) {
        scfa::fastvector_n<SEfxCurve, kEmitterCurveCount>& curves = mCurves;
        BuildEmitterCurveFromBlueprint(curves[EMITTER_XDIR_CURVE], blueprint->XDirectionCurve);
        BuildEmitterCurveFromBlueprint(curves[EMITTER_YDIR_CURVE], blueprint->YDirectionCurve);
        BuildEmitterCurveFromBlueprint(curves[EMITTER_ZDIR_CURVE], blueprint->ZDirectionCurve);
        BuildEmitterCurveFromBlueprint(curves[EMITTER_EMITRATE_CURVE], blueprint->EmitRateCurve);
        BuildEmitterCurveFromBlueprint(curves[EMITTER_LIFETIME_CURVE], blueprint->LifetimeCurve);
        BuildEmitterCurveFromBlueprint(curves[EMITTER_VELOCITY_CURVE], blueprint->VelocityCurve);
        BuildEmitterCurveFromBlueprint(curves[EMITTER_X_ACCEL_CURVE], blueprint->XAccelCurve);
        BuildEmitterCurveFromBlueprint(curves[EMITTER_Y_ACCEL_CURVE], blueprint->YAccelCurve);
        BuildEmitterCurveFromBlueprint(curves[EMITTER_Z_ACCEL_CURVE], blueprint->ZAccelCurve);
        BuildEmitterCurveFromBlueprint(curves[EMITTER_RESISTANCE_CURVE], blueprint->ResistanceCurve);
        BuildEmitterCurveFromBlueprint(curves[EMITTER_SIZE_CURVE], blueprint->SizeCurve);
        BuildEmitterCurveFromBlueprint(curves[EMITTER_X_POSITION_CURVE], blueprint->XPosCurve);
        BuildEmitterCurveFromBlueprint(curves[EMITTER_Y_POSITION_CURVE], blueprint->YPosCurve);
        BuildEmitterCurveFromBlueprint(curves[EMITTER_Z_POSITION_CURVE], blueprint->ZPosCurve);
        BuildEmitterCurveFromBlueprint(curves[EMITTER_BEGINSIZE_CURVE], blueprint->StartSizeCurve);
        BuildEmitterCurveFromBlueprint(curves[EMITTER_ENDSIZE_CURVE], blueprint->EndSizeCurve);
        BuildEmitterCurveFromBlueprint(curves[EMITTER_ROTATION_CURVE], blueprint->InitialRotationCurve);
        BuildEmitterCurveFromBlueprint(curves[EMITTER_ROTATION_RATE_CURVE], blueprint->RotationRateCurve);
        BuildEmitterCurveFromBlueprint(curves[EMITTER_FRAMERATE_CURVE], blueprint->FrameRateCurve);
        BuildEmitterCurveFromBlueprint(curves[EMITTER_TEXTURESELECTION_CURVE], blueprint->TextureSelectionCurve);
        BuildEmitterCurveFromBlueprint(curves[EMITTER_RAMPSELECTION_CURVE], blueprint->RampSelectionCurve);
      }

      SetFloatParam(EFFECT_LIFETIME, blueprint->Lifetime);
      SetFloatParam(EFFECT_REPEATTIME, blueprint->RepeatTime);
      SetFloatParam(EFFECT_FRAMECOUNT, blueprint->TextureFrameCount);
      SetFloatParam(EFFECT_BLENDMODE, static_cast<float>(blueprint->BlendMode));
      SetFloatParam(EFFECT_LODCUTOFF, blueprint->LODCutoff);
      SetFloatParam(EFFECT_USE_LOCAL_VELOCITY, blueprint->LocalVelocity ? 1.0f : 0.0f);
      SetFloatParam(EFFECT_USE_LOCAL_ACCELERATION, blueprint->LocalAcceleration ? 1.0f : 0.0f);
      SetFloatParam(EFFECT_USE_GRAVITY, blueprint->Gravity ? 1.0f : 0.0f);
      SetFloatParam(EFFECT_ALIGN_ROTATION, blueprint->AlignRotation ? 1.0f : 0.0f);
      SetFloatParam(EFFECT_INTERPOLATE_EMISSION, blueprint->InterpolateEmission ? 1.0f : 0.0f);
      SetFloatParam(EFFECT_TEXTURE_STRIPCOUNT, blueprint->TextureStripCount);
      SetFloatParam(EFFECT_ALIGN_TO_BONE, blueprint->AlignToBone ? 1.0f : 0.0f);
      SetFloatParam(EFFECT_SORTORDER, blueprint->SortOrder);
      SetFloatParam(EFFECT_FLAT, static_cast<float>(blueprint->Flat));
      SetFloatParam(EFFECT_EMITIFVISIBLE, blueprint->EmitIfVisible ? 1.0f : 0.0f);
      SetFloatParam(EFFECT_CATCHUPEMIT, blueprint->CatchupEmit ? 1.0f : 0.0f);
      SetFloatParam(EFFECT_CREATEIFVISIBLE, blueprint->CreateIfVisible ? 1.0f : 0.0f);
      SetFloatParam(EFFECT_SNAPTOWATERLINE, blueprint->SnapToWaterline ? 1.0f : 0.0f);
      SetFloatParam(EFFECT_ONLYEMITONWATER, blueprint->OnlyEmitOnWater ? 1.0f : 0.0f);
      SetFloatParam(EFFECT_PARTICLERESISTANCE, blueprint->ParticleResistance ? 1.0f : 0.0f);

      OnInit(0, blueprint->TextureName.c_str());
      OnInit(1, blueprint->RampTextureName.c_str());
    }

    mValid = false;
    mZCurveMask = 0u;
    Interpolate();
  }

  /**
   * Nothing of its own. The body is the member and base teardown MSVC emits, in reverse declaration order and exactly
   * as declared: There is no source line here.
   */
  CEfxEmitter::~CEfxEmitter() = default;

  /**
   * Resolves entity transform history for one effect attachment lane, blends orientation/position at `tick` + `interp`,
   * and writes the resulting world matrix (optionally composed with one parent-bone local transform).
   */
  bool CEfxEmitter::InterpolatePosition(
    const CEffectImpl* const effect,
    VMatrix4* const outMatrix,
    const int tick,
    float interp
  )
  {
    // The attached entity: the sim's `Entity`, or a hosted effect's target (EffectHost.h), read the same way.
    const CEffectFollow attached(*effect, effect->mEntityInfo, false);

    if (!attached) {
      *outMatrix = effect->mMatrix;
      return true;
    }

    moho::math::Quaternionf previousOrientation{};
    moho::math::Vector3f previousPosition{};
    VTransform currentTransform{};

    if (tick <= 0) {
      interp *= attached.PendingVelocityScale();
      if (interp > 1.0f) {
        interp = 1.0f;
      }

      // Both entity lanes are `moho::math::Quaternionf` now, so these are plain copies. They
      // were written lane by lane while the entity spelled its orientation
      // `moho::Vector4f` -- naming (x,y,z,w) over the quaternion's (w,x,y,z)
      // words -- where copying by field name would have rotated all four lanes.
      currentTransform.orient_ = attached.Current().orient_;
      currentTransform.pos_ = attached.Current().pos_;

      previousOrientation = attached.Pending().orient_;
      previousPosition = attached.Pending().pos_;
    } else {
      const VTransform& previousHistory = attached.History(tick - 1);
      previousOrientation = previousHistory.orient_;
      previousPosition = previousHistory.pos_;
      currentTransform = attached.History(tick);
    }

    moho::math::Quaternionf interpolatedOrientation{};
    (void)QuatLERP(&previousOrientation, &currentTransform.orient_, &interpolatedOrientation, interp);

    moho::math::Vector3f interpolatedPosition{};
    interpolatedPosition.x = ((previousPosition.x - currentTransform.pos_.x) * interp) + currentTransform.pos_.x;
    interpolatedPosition.y = ((previousPosition.y - currentTransform.pos_.y) * interp) + currentTransform.pos_.y;
    interpolatedPosition.z = ((previousPosition.z - currentTransform.pos_.z) * interp) + currentTransform.pos_.z;

    outMatrix->Set(interpolatedOrientation, interpolatedPosition);

    const int boneIndex = effect->mEntityInfo.mParentBoneIndex;
    if (boneIndex != -1) {
      const VTransform boneLocalTransform = attached.BoneLocal(boneIndex);
      VMatrix4 boneLocalMatrix{};
      boneLocalMatrix.Set(boneLocalTransform.orient_, boneLocalTransform.pos_);

      VMatrix4 composed{};
      (void)scfa::gal::Math::mul(&composed, &boneLocalMatrix, outMatrix);
      *outMatrix = composed;
    }

    return true;
  }

  /**
   * Samples interpolated attachment matrix at `(tick=0, interp=0.0)` and
   * transforms one emitter start-vector lane into world-space `mPos`.
   */
  void CEfxEmitter::Interpolate()
  {
    VMatrix4 interpolatedMatrix{};
    (void)InterpolatePosition(this, &interpolatedMatrix, 0, 0.0f);

    const float* const start = mParams.start_;
    const float startX = start[0];
    const float startY = start[1];
    const float startZ = start[2];

    const float worldY = ((interpolatedMatrix.r[0].y * startX) + (interpolatedMatrix.r[1].y * startY) +
                          (interpolatedMatrix.r[2].y * startZ)) +
      interpolatedMatrix.r[3].y;

    const float worldZ = ((interpolatedMatrix.r[0].z * startX) + (interpolatedMatrix.r[1].z * startY) +
                          (interpolatedMatrix.r[2].z * startZ)) +
      interpolatedMatrix.r[3].z;

    mPos.x = ((interpolatedMatrix.r[0].x * startX) + (interpolatedMatrix.r[1].x * startY) +
              (interpolatedMatrix.r[2].x * startZ)) +
      interpolatedMatrix.r[3].x;
    mPos.y = worldY;
    mPos.z = worldZ;
  }

  /**
   * Rebuilds packed Z-curve mask bits by scanning all 21 emitter curve lanes and setting one bit when the lane has
   * exactly one key and near-zero Z.
   */
  void CEfxEmitter::UpdateCurveMask()
  {
    mZCurveMask = 0u;

    for (std::uint32_t bitIndex = 0u; bitIndex < kEmitterCurveCount; ++bitIndex) {
      const SEfxCurve& curve = mCurves[bitIndex];
      if ((curve.mKeys.end() - curve.mKeys.begin()) != 1) {
        continue;
      }

      if (std::fabs(curve.mKeys.begin()->z) < std::fabs(0.001f)) {
        mZCurveMask |= (1u << bitIndex);
      }
    }
  }

  /**
   * `mCurves[paramIndex] = *curve`, then `Invalidate2`. The copy is SEfxCurve's own assignment: the four
   * bound floats, then the key vector through fastvector assignment.
   */
  void CEfxEmitter::SetCurveParam(
    const std::int32_t paramIndex,
    const SEfxCurve* const curve
  )
  {
    EFFECT_StepTouched(this); // sim_EffectSteps: the record is written back first
    mCurves[static_cast<std::size_t>(paramIndex)] = *curve;
    Invalidate2(paramIndex);
  }

  /**
   * Returns curve `paramIndex` in place (`mCurves.start_ + paramIndex * 0x38`). Reached through IEffect slot 10
   * by the emitter editor's LoadFromEffect and cfunc_IEffectResizeEmitterCurveL.
   */
  SEfxCurve* CEfxEmitter::GetCurveParam(
    const std::int32_t paramIndex
  )
  {
    EFFECT_StepTouched(this); // sim_EffectSteps: the record is written back first
    return &mCurves[static_cast<std::size_t>(paramIndex)];
  }

  void CEfxEmitter::Invalidate(
    const std::int32_t,
    const std::int32_t
  )
  {
    mValid = false;
  }

  void CEfxEmitter::Invalidate2(
    const std::int32_t
  )
  {
    mValid = false;
  }

  /**
   * Applies depth/frustum visibility checks and focused-army recon probes for
   * one camera.
   */
  bool CEfxEmitter::CanSeeCam(
    const GeomCamera3* const camera
  )
  {
    if (!camera) {
      mLastUpdate = 0u;
      return false;
    }

    if (!PassesEmitterLodDepthCutoffForViewport(mParams.start_[EFFECT_LODCUTOFF], mPos, camera->viewport)) {
      mLastUpdate = 0u;
      return false;
    }

    moho::math::Sphere3f visibilitySphere{};
    visibilitySphere.Center = mPos;
    visibilitySphere.Radius = 5.0f;
    if (!camera->solid2.Intersects(visibilitySphere)) {
      mLastUpdate = 0u;
      return false;
    }

    // The sim's focus army (its army list, the focus index in it, a non-null army), or a hosted effect's host's
    // (EffectHost.h). No sim or host, or no focus army: seen.
    CEffectWorld world(*mManager);
    if (!world || !world.HasFocusArmy()) {
      return true;
    }

    if (mLastUpdate != 0u) {
      if (((world.CurTick() - mLastUpdate) % 5u) != 0u) {
        return mVisible;
      }
    } else {
      mLastUpdate = world.CurTick();
    }

    mVisible = world.FocusArmyDetects(mPos);
    return mVisible;
  }

  /**
   * Scans sync cameras and returns whether this emitter should be processed
   * for the current tick.
   */
  bool CEfxEmitter::IsVisible()
  {
    if (mParams.start_[EFFECT_EMITIFVISIBLE] > 0.0f) {
      const fa::vector<GeomCamera3>& cameras = CEffectWorld(*mManager).Cameras();
      const GeomCamera3* const camerasEnd = cameras.end();
      const GeomCamera3* camera = cameras.begin();

      if (camera == camerasEnd) {
        ++mLife;
        return false;
      }

      for (; camera != camerasEnd; ++camera) {
        if (!CanSeeCam(camera)) {
          continue;
        }

        if (!mNewAttachment) {
          break;
        }

        if (PassesEmitterLodDepthCutoffForViewport(mParams.start_[EFFECT_LODCUTOFF], mPos, camera->viewport)) {
          break;
        }
      }

      if (camera == camerasEnd) {
        ++mLife;
        return false;
      }
    }

    return true;
  }

  /**
   * Applies lifetime/attachment visibility gates and destroys the effect
   * when one terminal condition is met.
   */
  bool CEfxEmitter::ProcessLifetime()
  {
    IEffectManager* const effectManager = mManager;
    const float* const params = mParams.start_;

    if (
      params[EFFECT_LIFETIME] >= 0.0f &&
      (static_cast<float>(static_cast<int>(mLife)) + params[EFFECT_TICKCOUNT]) >= params[EFFECT_LIFETIME]
    ) {
      EFFECT_Ending(*this, EEffectEnd::Lifetime); // plan WPR.10: null in the game
      effectManager->DestroyEffect(this);
      return true;
    }

    if (mNewAttachment != 0u) {
      const CEffectFollow attached(*this, mEntityInfo, false);
      if (!attached || attached.Dying()) {
        EFFECT_Ending(*this, EEffectEnd::EntityGone);
        effectManager->DestroyEffect(this);
        return true;
      }
    }

    if (mParams.start_[EFFECT_CREATEIFVISIBLE] > 0.0f) {
      const fa::vector<GeomCamera3>& cameras = CEffectWorld(*effectManager).Cameras();
      for (const GeomCamera3* camera = cameras.begin(); camera != cameras.end(); ++camera) {
        if (!CanSeeCam(camera)) {
          continue;
        }

        mParams.start_[EFFECT_CREATEIFVISIBLE] = 0.0f;
        return false;
      }

      EFFECT_Ending(*this, EEffectEnd::NotVisible);
      effectManager->DestroyEffect(this);
      return true;
    }

    return false;
  }

  /**
   * Inverse of `CEfxEmitter::MemberSerialize`: reads base `CEffectImpl` payload, emitter metadata, curves vector,
   * blueprint pointer, lifetime, particle payload, and visibility/lifetime state from one read archive lane.
   */
  void CEfxEmitter::MemberDeserialize(
    scfa::ReadArchive* const archive
  )
  {
    const scfa::RRef nullOwner{};

    archive->Read(scfa::RTypeOf<moho::CEffectImpl>(), static_cast<CEffectImpl*>(this), nullOwner);
    archive->Read(scfa::RTypeOf<moho::EmitterType>(), &mEmitterType, nullOwner);
    archive->Read(scfa::RTypeOf<scfa::fastvector<moho::SEfxCurve>>(), &mCurves, nullOwner);

    const scfa::RRef blueprintOwner{};
    (void)archive->ReadPointer(&mBlueprint, &blueprintOwner);
    mFidelities = EFFECT_Fidelities(mBlueprint);

    archive->ReadFloat(&mTotalEmissions);
    {
      int value{};
      archive->ReadInt(&value);
      mLife = static_cast<decltype(mLife)>(value);
    }
    archive->Read(scfa::RTypeOf<moho::SWorldParticle>(), &mParticle, nullOwner);
    archive->ReadBool(&mValid);
    {
      int value{};
      archive->ReadInt(&value);
      mZCurveMask = static_cast<decltype(mZCurveMask)>(value);
    }
    archive->ReadInt(&mMaxLifetime);
    archive->ReadBool(&mVisible);
    archive->ReadUInt(&mLastUpdate);
    archive->Read(scfa::RTypeOf<moho::math::Vector3f>(), &mPos, nullOwner);
  }

  /**
   * Serializes base effect lanes, emitter metadata, blueprint pointer,
   * particle payload, and visibility/lifetime state.
   */
  void CEfxEmitter::MemberSerialize(
    scfa::WriteArchive* const archive
  ) const
  {
    EFFECT_StepTouched(this); // sim_EffectSteps: the record is written back first
    scfa::RRef nullOwner{};

    archive->Write(scfa::RTypeOf<moho::CEffectImpl>(), static_cast<const CEffectImpl*>(this), nullOwner);
    archive->Write(scfa::RTypeOf<moho::EmitterType>(), &mEmitterType, nullOwner);
    archive->Write(scfa::RTypeOf<scfa::fastvector<moho::SEfxCurve>>(), &mCurves, nullOwner);

    archive->WritePointer<moho::REmitterBlueprint>(mBlueprint, scfa::TrackedPointerState::Unowned, nullOwner);

    archive->WriteFloat(mTotalEmissions);
    archive->WriteInt(static_cast<int>(mLife));
    archive->Write(scfa::RTypeOf<moho::SWorldParticle>(), &mParticle, nullOwner);
    archive->WriteBool(mValid);
    archive->WriteInt(static_cast<int>(mZCurveMask));
    archive->WriteInt(mMaxLifetime);
    archive->WriteBool(mVisible);
    archive->WriteUInt(mLastUpdate);
    archive->Write(scfa::RTypeOf<moho::math::Vector3f>(), &mPos, nullOwner);
  }

  /**
   * Rebuilds the cached `mParticle` template from the current curve lanes and scalar params: refreshes the Z-curve
   * mask, derives the integer peak lifetime bound.
   */
  void CEfxEmitter::UpdateCurve()
  {
    UpdateCurveMask();

    scfa::fastvector_n<SEfxCurve, kEmitterCurveCount>& curves = mCurves;
    const float* const params = mParams.start_;
    const float scale = params[EFFECT_SCALE];

    // Peak lifetime envelope: max over lifetime-curve keys of (z*0.5 + y),
    // seeded with -infinity.
    float lifetimePeak = -scfa::pInf;
    {
      const SEfxCurve& lifetimeCurve = curves[EMITTER_LIFETIME_CURVE];
      for (const moho::math::Vector3f* key = lifetimeCurve.mKeys.begin(); key != lifetimeCurve.mKeys.end(); ++key) {
        const float sample = (key->z * 0.5f) + key->y;
        if (sample > lifetimePeak) {
          lifetimePeak = sample;
        }
      }
    }
    mMaxLifetime = CeilByRint(lifetimePeak);

    // The drag flag comes from the blueprint's resistance switch
    // -- not `mResistance`, which is the resistance curve's value below.
    mParticle.mDragEnabled = (mBlueprint != nullptr) && (mBlueprint->ParticleResistance != 0);

    // mResistance comes from the resistance curve only when masked.
    if ((mZCurveMask & (1u << EMITTER_RESISTANCE_CURVE)) != 0u) {
      mParticle.mResistance = curves[EMITTER_RESISTANCE_CURVE].GetValue(0.0f);
    }

    if (
      (mZCurveMask & (1u << EMITTER_X_POSITION_CURVE)) != 0u &&
      (mZCurveMask & (1u << EMITTER_Y_POSITION_CURVE)) != 0u && (mZCurveMask & (1u << EMITTER_Z_POSITION_CURVE)) != 0u
    ) {
      mParticle.mPos.x = curves[EMITTER_X_POSITION_CURVE].GetValue(0.0f) * scale;
      mParticle.mPos.y = curves[EMITTER_Y_POSITION_CURVE].GetValue(0.0f) * scale;
      mParticle.mPos.z = curves[EMITTER_Z_POSITION_CURVE].GetValue(0.0f) * scale;
    }

    if (
      (mZCurveMask & (1u << EMITTER_X_ACCEL_CURVE)) != 0u && (mZCurveMask & (1u << EMITTER_Y_ACCEL_CURVE)) != 0u &&
      (mZCurveMask & (1u << EMITTER_Z_ACCEL_CURVE)) != 0u
    ) {
      mParticle.mAccel.x = curves[EMITTER_X_ACCEL_CURVE].GetValue(0.0f) * scale;
      mParticle.mAccel.y = curves[EMITTER_Y_ACCEL_CURVE].GetValue(0.0f) * scale;
      mParticle.mAccel.z = curves[EMITTER_Z_ACCEL_CURVE].GetValue(0.0f) * scale;
    }

    if (
      (mZCurveMask & (1u << EMITTER_XDIR_CURVE)) != 0u && (mZCurveMask & (1u << EMITTER_YDIR_CURVE)) != 0u &&
      (mZCurveMask & (1u << EMITTER_ZDIR_CURVE)) != 0u
    ) {
      mParticle.mDir.x = curves[EMITTER_XDIR_CURVE].GetValue(0.0f) * scale;
      mParticle.mDir.y = curves[EMITTER_YDIR_CURVE].GetValue(0.0f) * scale;
      mParticle.mDir.z = curves[EMITTER_ZDIR_CURVE].GetValue(0.0f) * scale;
    }

    if ((mZCurveMask & (1u << EMITTER_LIFETIME_CURVE)) != 0u) {
      const float lifetime = curves[EMITTER_LIFETIME_CURVE].GetValue(0.0f);
      mParticle.mLifetime = (lifetime > 0.0f) ? lifetime : 0.0f;
    }

    if ((mZCurveMask & (1u << EMITTER_BEGINSIZE_CURVE)) != 0u) {
      mParticle.mBeginSize = curves[EMITTER_BEGINSIZE_CURVE].GetValue(0.0f) * scale;
    }
    if ((mZCurveMask & (1u << EMITTER_ENDSIZE_CURVE)) != 0u) {
      mParticle.mEndSize = curves[EMITTER_ENDSIZE_CURVE].GetValue(0.0f) * scale;
    }
    if ((mZCurveMask & (1u << EMITTER_RAMPSELECTION_CURVE)) != 0u) {
      mParticle.mRampSelection = curves[EMITTER_RAMPSELECTION_CURVE].GetValue(0.0f);
    }

    // Sort-order cache + per-frame reciprocals (all unconditional).
    mParticle.mSortOrder = params[EFFECT_SORTORDER];
    mParticle.mValue1 = 1.0f / params[EFFECT_FRAMECOUNT];
    mParticle.mValue3 = 1.0f / params[EFFECT_TEXTURE_STRIPCOUNT];

    // Framerate is sampled unconditionally; texture-selection only when masked.
    mParticle.mFramerate = curves[EMITTER_FRAMERATE_CURVE].GetValue(0.0f);
    if ((mZCurveMask & (1u << EMITTER_FRAMERATE_CURVE)) != 0u) {
      const float texSel = curves[EMITTER_TEXTURESELECTION_CURVE].GetValue(0.0f);
      mParticle.mTextureSelection = std::floor(texSel) * mParticle.mValue3;
    }

    // Ramp type-tag selection.
    if (params[EFFECT_FRAMECOUNT] <= 1.0f && params[EFFECT_TEXTURE_STRIPCOUNT] <= 1.0f) {
      if (params[EFFECT_ALIGN_ROTATION] > 0.0f) {
        mParticle.mTypeTag = "TRampAlign";
      } else if (params[EFFECT_ALIGN_TO_BONE] <= 0.0f) {
        mParticle.mTypeTag = (params[EFFECT_FLAT] <= 0.0f) ? "TRamp" : "TRampFlat";
      } else {
        mParticle.mTypeTag = (params[EFFECT_FLAT] <= 0.0f) ? "TRampAlignToBone" : "TRampFlat";
      }
      mParticle.mTextureSelection = 0.0f;
    } else if (params[EFFECT_ALIGN_ROTATION] > 0.0f) {
      mParticle.mTypeTag = "TRampAnimateAlign";
    } else if (params[EFFECT_ALIGN_TO_BONE] <= 0.0f) {
      mParticle.mTypeTag = (params[EFFECT_FLAT] > 0.0f) ? "TRampAnimateFlat" : "TRampAnimate";
    } else {
      mParticle.mTypeTag = (params[EFFECT_FLAT] > 0.0f) ? "TRampAnimateFlat" : "TRampAnimateAlignToBone";
    }

    if ((mZCurveMask & (1u << EMITTER_ROTATION_RATE_CURVE)) != 0u) {
      mParticle.mRotationCurve = curves[EMITTER_ROTATION_RATE_CURVE].GetValue(0.0f) * 0.017453292f;
    }

    AssignCountedParticleTexturePtr(&mParticle.mTexture, mParticleTextures.start_[0]);
    AssignCountedParticleTexturePtr(&mParticle.mRampTexture, mParticleTextures.start_[1]);

    mParticle.mBlendMode = static_cast<SWorldParticle::BlendMode>(static_cast<int>(params[EFFECT_BLENDMODE]));
    mValid = true;
  }

  /**
   * Emits the accumulated whole+fractional particle count for one sub-tick, attachment matrix, water clamp, and random
   * scatter, then pushing each into the sim particle buffer.
   */
  bool CEfxEmitter::Tick(
    const std::int32_t tick
  )
  {
    float* const paramsBase = mParams.start_;
    const float repeatTime = paramsBase[EFFECT_REPEATTIME];
    const float tickFloat = static_cast<float>(tick);

    float ratePhase = static_cast<float>(fa::fmod(paramsBase[EFFECT_TICKCOUNT] - tickFloat, repeatTime));
    if ((ratePhase < 0.0f) != (repeatTime < 0.0f)) {
      ratePhase += repeatTime;
    }

    mTotalEmissions = mCurves[EMITTER_EMITRATE_CURVE].GetValue(ratePhase) + mTotalEmissions;
    const int newEfx = FloorByRint(mTotalEmissions);
    mTotalEmissions = mTotalEmissions - static_cast<float>(newEfx);

    float emissionCursor = 0.0f;
    float emissionStep = 0.0f;
    bool result = false;
    VMatrix4 attachMatrix{};

    if (paramsBase[EFFECT_INTERPOLATE_EMISSION] <= 0.0f) {
      result = InterpolatePosition(this, &attachMatrix, tick, 0.0f);
    } else {
      emissionStep = 1.0f / static_cast<float>(newEfx);
    }

    const float scale = paramsBase[EFFECT_SCALE];
    if (newEfx <= 0) {
      return result;
    }

    for (int emitted = 0;; ++emitted) {
      const float* const params = mParams.start_;
      const float repeat = params[EFFECT_REPEATTIME];
      float phase = static_cast<float>(fa::fmod(params[EFFECT_TICKCOUNT] - tickFloat + emissionCursor, repeat));
      if ((phase < 0.0f) != (repeat < 0.0f)) {
        phase += repeat;
      }
      const float curvePhase = phase;

      moho::math::Vector3f localOffset{};
      if ((mZCurveMask & 0x3800u) == 0x3800u) {
        localOffset = mParticle.mPos;
      } else {
        localOffset.x = mCurves[EMITTER_X_POSITION_CURVE].GetValue(curvePhase) * scale;
        localOffset.y = mCurves[EMITTER_Y_POSITION_CURVE].GetValue(curvePhase) * scale;
        localOffset.z = mCurves[EMITTER_Z_POSITION_CURVE].GetValue(curvePhase) * scale;
      }

      if (params[EFFECT_INTERPOLATE_EMISSION] > 0.0f) {
        result = InterpolatePosition(this, &attachMatrix, tick, emissionCursor);
        if (!result) {
          return result;
        }
      }

      SWorldParticle particle(mParticle);
      const float* const p = mParams.start_;
      const float ox = p[EFFECT_POSITION_X] + localOffset.x;
      const float oy = localOffset.y + p[EFFECT_POSITION_Y];
      const float oz = localOffset.z + p[EFFECT_POSITION_Z];

      const float worldX =
        (((attachMatrix.r[2].x * oz) + (attachMatrix.r[1].x * oy)) + (attachMatrix.r[0].x * ox)) + attachMatrix.r[3].x;
      const float worldY =
        (((attachMatrix.r[2].y * oz) + (attachMatrix.r[1].y * oy)) + (attachMatrix.r[0].y * ox)) + attachMatrix.r[3].y;
      const float worldZ =
        (((attachMatrix.r[2].z * oz) + (attachMatrix.r[1].z * oy)) + (attachMatrix.r[0].z * ox)) + attachMatrix.r[3].z;

      float emitY = worldY;
      if (p[EFFECT_SNAPTOWATERLINE] > 0.0f) {
        // Added in our engine implementation (water bodies): the level of the water under the particle. The
        // sim's map, or a hosted effect's host's (EffectHost.h).
        const float waterElevation = CEffectWorld(*mManager).WaterElevationAt(worldX, worldZ);
        if (efx_ParticleWaterSurface <= mParams.start_[EFFECT_SORTORDER]) {
          const float above = waterElevation + efx_WaterOffset;
          emitY = (above > worldY) ? above : worldY;
        } else {
          const float below = waterElevation - efx_WaterOffset;
          emitY = (below <= worldY) ? below : worldY;
        }
      }

      bool skipEmission = false;
      if (mParams.start_[EFFECT_ONLYEMITONWATER] > 0.0f) {
        const CEffectWorld world(*mManager);
        const float elevation = world.TerrainElevationAt(worldX, worldZ);
        const float waterElevation = world.WaterElevationAt(worldX, worldZ); // per position (water bodies)
        if (elevation > waterElevation) {
          skipEmission = true;
        } else {
          emitY = efx_WaterOffset + waterElevation;
        }
      }

      if (!skipEmission) {
        const float sizeSample = mCurves[EMITTER_SIZE_CURVE].GetValue(curvePhase) * scale;

        const float rand0 = static_cast<float>(MathGlobalRandomUnitSafe());
        const float rand1 = static_cast<float>(MathGlobalRandomUnitSafe());
        moho::math::Vector3f scatter{};
        scatter.y = 0.0f;
        scatter.x = rand1 - 0.5f;
        scatter.z = rand0 - 0.5f;
        (void)moho::math::Vector3f::Normalize(&scatter);
        const float rand2 = static_cast<float>(MathGlobalRandomUnitSafe());
        const float scatterMag = (rand2 - 0.5f) * sizeSample;

        particle.mPos.x = (scatterMag * scatter.x) + worldX;
        particle.mPos.y = emitY + (scatter.y * scatterMag);
        particle.mPos.z = (scatter.z * scatterMag) + worldZ;

        if ((mZCurveMask & 0x1C0u) != 0x1C0u) {
          particle.mAccel.x = mCurves[EMITTER_X_ACCEL_CURVE].GetValue(curvePhase) * scale;
          particle.mAccel.y = mCurves[EMITTER_Y_ACCEL_CURVE].GetValue(curvePhase) * scale;
          particle.mAccel.z = mCurves[EMITTER_Z_ACCEL_CURVE].GetValue(curvePhase) * scale;
        }

        float accelY = particle.mAccel.y;
        if (mParams.start_[EFFECT_USE_LOCAL_ACCELERATION] > 0.0f) {
          accelY = ((particle.mAccel.y * attachMatrix.r[1].y) + (particle.mAccel.z * attachMatrix.r[2].y)) +
            (attachMatrix.r[0].y * particle.mAccel.x);
          const float accelZ = ((particle.mAccel.y * attachMatrix.r[1].z) + (particle.mAccel.z * attachMatrix.r[2].z)) +
            (attachMatrix.r[0].z * particle.mAccel.x);
          particle.mAccel.x = ((particle.mAccel.y * attachMatrix.r[1].x) + (particle.mAccel.z * attachMatrix.r[2].x)) +
            (particle.mAccel.x * attachMatrix.r[0].x);
          particle.mAccel.y = accelY;
          particle.mAccel.z = accelZ;
        }
        particle.mAccel.y = accelY - (mParams.start_[EFFECT_USE_GRAVITY] * 0.02f);

        if ((mZCurveMask & 0x7u) != 0x7u) {
          particle.mDir.x = mCurves[EMITTER_XDIR_CURVE].GetValue(curvePhase) * scale;
          particle.mDir.y = mCurves[EMITTER_YDIR_CURVE].GetValue(curvePhase) * scale;
          particle.mDir.z = mCurves[EMITTER_ZDIR_CURVE].GetValue(curvePhase) * scale;
        }
        if (mParams.start_[EFFECT_USE_LOCAL_VELOCITY] > 0.0f) {
          const float dirY = ((particle.mDir.y * attachMatrix.r[1].y) + (particle.mDir.z * attachMatrix.r[2].y)) +
            (attachMatrix.r[0].y * particle.mDir.x);
          const float dirZ = ((particle.mDir.y * attachMatrix.r[1].z) + (particle.mDir.z * attachMatrix.r[2].z)) +
            (attachMatrix.r[0].z * particle.mDir.x);
          particle.mDir.x = ((particle.mDir.y * attachMatrix.r[1].x) + (particle.mDir.z * attachMatrix.r[2].x)) +
            (particle.mDir.x * attachMatrix.r[0].x);
          particle.mDir.y = dirY;
          particle.mDir.z = dirZ;
        }
        const float velocity = mCurves[EMITTER_VELOCITY_CURVE].GetValue(curvePhase);
        particle.mDir.x *= velocity;
        particle.mDir.y *= velocity;
        particle.mDir.z *= velocity;

        particle.mResistance = mCurves[EMITTER_RESISTANCE_CURVE].GetValue(curvePhase);
        particle.mInterop = emissionCursor - tickFloat;

        if ((mZCurveMask & 0x10u) == 0u) {
          const float lifetime = mCurves[EMITTER_LIFETIME_CURVE].GetValue(curvePhase);
          particle.mLifetime = (lifetime > 0.0f) ? lifetime : 0.0f;
        }
        if ((mZCurveMask & 0x4000u) == 0u) {
          particle.mBeginSize = mCurves[EMITTER_BEGINSIZE_CURVE].GetValue(curvePhase) * scale;
        }
        if ((mZCurveMask & 0x8000u) == 0u) {
          particle.mEndSize = mCurves[EMITTER_ENDSIZE_CURVE].GetValue(curvePhase) * scale;
        }
        if ((mZCurveMask & 0x100000u) == 0u) {
          particle.mRampSelection = mCurves[EMITTER_RAMPSELECTION_CURVE].GetValue(curvePhase);
        }
        if ((mZCurveMask & 0x40000u) == 0u) {
          particle.mFramerate = mCurves[EMITTER_FRAMERATE_CURVE].GetValue(curvePhase);
        }
        if ((mZCurveMask & 0x80000u) == 0u) {
          const float texSel = mCurves[EMITTER_TEXTURESELECTION_CURVE].GetValue(curvePhase);
          particle.mTextureSelection = std::floor(texSel) * particle.mValue3;
        }

        if (mParams.start_[EFFECT_ALIGN_TO_BONE] <= 0.0f) {
          particle.mAngle = mCurves[EMITTER_ROTATION_CURVE].GetValue(curvePhase) * 0.017453292f;
        } else {
          moho::math::Vector3f boneAxis{attachMatrix.r[2].x, attachMatrix.r[2].y, attachMatrix.r[2].z};
          if (mParams.start_[EFFECT_FLAT] > 0.0f) {
            (void)moho::math::Vector3f::Normalize(&boneAxis);
            particle.mAngle = std::atan2(-boneAxis.x, boneAxis.z);
          } else {
            particle.mDir.x = attachMatrix.r[2].x;
            particle.mDir.y = attachMatrix.r[2].y;
            particle.mDir.z = attachMatrix.r[2].z;
          }
        }

        if ((mZCurveMask & 0x20000u) == 0u) {
          particle.mRotationCurve = mCurves[EMITTER_ROTATION_RATE_CURVE].GetValue(curvePhase) * 0.017453292f;
        }

        CEffectWorld(*mManager).ParticleBuffer()->mParticles.push_back(particle);
      }

      emissionCursor += emissionStep;
      result = ((emitted + 1) & 0xFF) != 0;
      if (emitted + 1 >= newEfx) {
        return result;
      }
    }
  }

  /**
   * Per-frame emitter tick: refreshes the cached position every third tick (for emit/create-if-visible blueprints),
   * gates on lifetime/visibility, bumps the active-emitter engine stat, rebuilds curves when invalid.
   */
  void CEfxEmitter::OnTick()
  {
    if (EFFECT_LifetimeOnly()) {
      if (!ProcessLifetime()) {
        ++mLife;
      }
      return;
    }
    // Plan WPR.10 (EffectTickObserver.h): with an observer, the tick's particles and the emitter's place are reported.
    CEffectTickScope observed(*this);
    if (observed.Observing()) {
      VMatrix4 placed{};
      (void)InterpolatePosition(this, &placed, 0, 0.0f);
      const float* const p = mParams.start_;
      observed.SetPosition(
        (placed.r[0].x * p[EFFECT_POSITION_X]) + (placed.r[1].x * p[EFFECT_POSITION_Y]) +
          (placed.r[2].x * p[EFFECT_POSITION_Z]) + placed.r[3].x,
        (placed.r[0].y * p[EFFECT_POSITION_X]) + (placed.r[1].y * p[EFFECT_POSITION_Y]) +
          (placed.r[2].y * p[EFFECT_POSITION_Z]) + placed.r[3].y,
        (placed.r[0].z * p[EFFECT_POSITION_X]) + (placed.r[1].z * p[EFFECT_POSITION_Y]) +
          (placed.r[2].z * p[EFFECT_POSITION_Z]) + placed.r[3].z
      );
    }
    const float* const start = mParams.start_;
    if (
      (start[EFFECT_EMITIFVISIBLE] > 0.0f || start[EFFECT_CREATEIFVISIBLE] > 0.0f) &&
      (CEffectWorld(*mManager).CurTick() % 3u) == 0u
    ) {
      VMatrix4 attachMatrix{};
      (void)InterpolatePosition(this, &attachMatrix, 0, 0.0f);
      const float* const p = mParams.start_;
      const float sx = p[EFFECT_POSITION_X];
      const float sy = p[EFFECT_POSITION_Y];
      const float sz = p[EFFECT_POSITION_Z];
      const float worldY =
        (((attachMatrix.r[0].y * sx) + (attachMatrix.r[1].y * sy)) + (attachMatrix.r[2].y * sz)) + attachMatrix.r[3].y;
      const float worldZ =
        (((attachMatrix.r[0].z * sx) + (attachMatrix.r[1].z * sy)) + (attachMatrix.r[2].z * sz)) + attachMatrix.r[3].z;
      mPos.x =
        (((attachMatrix.r[2].x * sz) + (attachMatrix.r[1].x * sy)) + (attachMatrix.r[0].x * sx)) + attachMatrix.r[3].x;
      mPos.y = worldY;
      mPos.z = worldZ;
    }

    if (ProcessLifetime()) {
      return;
    }
    if (!IsVisible()) {
      observed.SetHidden();
      return;
    }
    if (!EFFECT_DrawnAt(mFidelities)) {
      // The graphics level leaves it out: its life goes on as a drawn one's below, only without particles. As one no
      // camera sees, it would gather ticks that a camera seeing it again drops past 24, so a level raised during the
      // game would make it live longer than at the other players.
      observed.SetHidden();
      mLife = 0u;
      mParams.start_[EFFECT_TICKCOUNT] = mParams.start_[EFFECT_TICKINCREMENT] + mParams.start_[EFFECT_TICKCOUNT];
      return;
    }

    PrepareTickStats();
    sEngineStatRenderActiveEmitters->AddPrimaryBits(1);

    if (!mValid) {
      UpdateCurve();
    }

    int life = static_cast<int>(mLife);
    if (life >= 24) {
      life = 24;
    }
    int subTicks = mMaxLifetime;
    mLife = static_cast<std::uint32_t>(life);
    if (life < subTicks) {
      subTicks = life;
    }

    for (mLife = static_cast<std::uint32_t>(subTicks); subTicks > 0; --subTicks) {
      (void)Tick(subTicks);
    }
    mLife = 0u;
    (void)Tick(0);

    mParams.start_[EFFECT_TICKCOUNT] = mParams.start_[EFFECT_TICKINCREMENT] + mParams.start_[EFFECT_TICKCOUNT];

    CDebugCanvas* const debugCanvas =
      dbg_Emitter && !EffectTickOnWorker() ? CEffectWorld(*mManager).DebugCanvas() : nullptr;
    if (debugCanvas != nullptr) {
      VMatrix4 startMatrix{};
      VMatrix4 endMatrix{};
      (void)InterpolatePosition(this, &startMatrix, 0, 0.0f);
      (void)InterpolatePosition(this, &endMatrix, 0, 1.0f);
      SDebugLine line{};
      line.p0.x = startMatrix.r[3].x;
      line.p0.y = startMatrix.r[3].y;
      line.p0.z = startMatrix.r[3].z;
      line.p1.x = endMatrix.r[3].x;
      line.p1.y = endMatrix.r[3].y;
      line.p1.z = endMatrix.r[3].z;
      line.depth0 = static_cast<std::int32_t>(0xFF0000FFu);
      line.depth1 = static_cast<std::int32_t>(0xFFFF0000u);
      debugCanvas->DebugDrawLine(line);
    }
  }

  void CEfxEmitter::PrepareTickStats()
  {
    if (sEngineStatRenderActiveEmitters == nullptr) {
      EngineStats* const engineStats = GetEngineStats();
      sEngineStatRenderActiveEmitters = engineStats->GetItem("Render_ActiveEmitters", true);
      (void)sEngineStatRenderActiveEmitters->Release(0);
    }
  }
} // namespace moho

namespace moho
{
  struct CEfxEmitterSerializer : scfa::SerSaveLoadHelper<CEfxEmitter>
  {};
} // namespace moho

namespace
{
  moho::CEfxEmitterSerializer gCEfxEmitterSerializer;
} // namespace
