// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
#include "moho/effects/rendering/CEfxTrailEmitter.h"
#include "platform/Interlocked.h"

#include <cstddef>
#include <cstdint>
#include <typeinfo>

#include "scfa/core/containers/ReadArchive.h"
#include "scfa/core/containers/WriteArchive.h"
#include "scfa/core/reflection/Reflection.h"
#include "moho/ai/CAiReconDBImpl.h"
#include "moho/effects/rendering/CEfxEmitter.h"
#include "moho/effects/rendering/CEffectManagerImpl.h"
#include "moho/effects/rendering/EffectHost.h"
#include "moho/effects/rendering/EffectTickObserver.h"
#include "moho/effects/rendering/IEffectManager.h"
#include "moho/entity/Entity.h"
#include "moho/render/ETrailParam.h"
#include "moho/render/camera/GeomCamera3.h"
#include "moho/resource/blueprints/RTrailBlueprint.h"
#include "moho/sim/CArmyImpl.h"
#include "moho/sim/Sim.h"
#include "moho/math/Sphere3.h"

#include <cstring>
#include <intrin.h>

#include "moho/misc/Stats.h"
#include "moho/misc/StatItem.h"
#include "moho/particles/BeamRenderHelpers.h"
#include "moho/particles/SParticleBuffer.h"
#include "moho/sim/CDebugCanvas.h"
#include "moho/ui/SDebugLine.h"
#include "moho/resource/CParticleTexture.h"

namespace moho
{
  // Debug console flag defined in EffectLuaStartupRegistrations.cpp; when set,
  // Tick draws a debug line per segment.
  extern bool dbg_Trail;
} // namespace moho

namespace
{
  // Engine-stat handle for "Render_ActiveEmitters", resolved once on first
  // tick.
  moho::StatItem* sEngineStatRenderActiveEmitters = nullptr;

  [[nodiscard]] float ProjectViewportDepthRow1(
    const moho::VMatrix4& viewport,
    const moho::math::Vector3f& point
  ) noexcept
  {
    return (point.x * viewport.r[1].x) + (point.y * viewport.r[1].y) + (point.z * viewport.r[1].z) + viewport.r[1].w;
  }

  /**
   * Computes one interpolated trail-start world position and returns whether
   * the camera depth-row projection stays within the blueprint LOD cutoff.
   */
  [[nodiscard]] bool TrailEmitterPassesLodCutoffForCamera(
    const moho::GeomCamera3* const camera,
    moho::CEfxTrailEmitter* const emitter
  )
  {
    const float lodCutoff = emitter->mTrailBlueprint->LODCutoff;
    if (!(lodCutoff > 0.0f)) {
      return true;
    }

    moho::VMatrix4 interpolatedMatrix{};
    (void)moho::CEfxEmitter::InterpolatePosition(emitter, &interpolatedMatrix, 0, 0.0f);

    const float* const start = emitter->mParams.start_;
    moho::math::Vector3f trailPosition{};
    trailPosition.x = ((interpolatedMatrix.r[0].x * start[0]) + (interpolatedMatrix.r[1].x * start[1]) +
                       (interpolatedMatrix.r[2].x * start[2])) +
      interpolatedMatrix.r[3].x;
    trailPosition.y = ((interpolatedMatrix.r[0].y * start[0]) + (interpolatedMatrix.r[1].y * start[1]) +
                       (interpolatedMatrix.r[2].y * start[2])) +
      interpolatedMatrix.r[3].y;
    trailPosition.z = ((interpolatedMatrix.r[0].z * start[0]) + (interpolatedMatrix.r[1].z * start[1]) +
                       (interpolatedMatrix.r[2].z * start[2])) +
      interpolatedMatrix.r[3].z;

    return ProjectViewportDepthRow1(camera->viewport, trailPosition) <= lodCutoff;
  }
} // namespace

namespace moho
{
  scfa::RType* CEfxTrailEmitter::sType = nullptr;

  /**
   * Lazily resolves the concrete trail-emitter RTTI descriptor.
   */
  scfa::RType* CEfxTrailEmitter::GetClass() const
  {
    if (!sType) {
      sType = scfa::LookupRType(typeid(CEfxTrailEmitter));
    }
    return sType;
  }

  /**
   * Default-constructs one trail-emitter: chains to `CEffectImpl::CEffectImpl()` (which publishes the base vtable) and
   * then zero-initializes the trail payload lanes.
   */
  CEfxTrailEmitter::CEfxTrailEmitter()
    : CEffectImpl()
    , mTrailBlueprint(nullptr)
    , mTrailLength(0)
    , mTotalTicks(0.0f)
    , mLife(0.0f)
    , mLength(0.0f)
    , mSerializedTrailPosition()
    , mCreated(false)
    , mVisible(false)
    , mLastUpdate(0u)
  {}

  /**
   * Blueprint-driven trail ctor. Chains the manager-bound CEffectImpl base ctor, stores the trail blueprint, zero-inits
   * the trail payload lanes, sizes the effect param/texture/string lanes, then seeds the emit position.
   */
  CEfxTrailEmitter::CEfxTrailEmitter(
    CEffectManagerImpl* const manager,
    const float* const position,
    RTrailBlueprint* const blueprint,
    const int armyIndex
  )
    : CEffectImpl(manager, armyIndex)
    , mTrailBlueprint(blueprint)
    , mTrailLength(0)
    , mTotalTicks(0.0f)
    , mLife(0.0f)
    , mLength(0.0f)
    , mSerializedTrailPosition()
    , mCreated(false)
    , mVisible(false)
    , mLastUpdate(0u)
  {
    mFidelities = EFFECT_Fidelities(blueprint);
    // Size the effect parameter lanes: params -> 6 floats, textures -> 2 null
    // slots, strings -> 2 empty.
    mParams.resize(TRAIL_LASTPARAM, 0.0f);
    mParticleTextures.resize(2, nullptr);
    {
      const fa::string emptyString;
      mStrings.resize(2, emptyString);
    }

    // Seed the emit position and blueprint-derived trail parameters.
    SetNParam(TRAIL_POSITION, position, 3);
    SetFloatParam(TRAIL_SCALE, 1.0f);
    SetFloatParam(TRAIL_LIFETIME, blueprint->Lifetime);
    SetFloatParam(TRAIL_LENGTH, blueprint->TrailLength);
    OnInit(0, blueprint->RepeatTexture.c_str());
    OnInit(1, blueprint->RampTexture.c_str());
  }

  /**
   * No-op invalidation lane used by the trail-emitter vtable.
   */
  void CEfxTrailEmitter::Invalidate(
    const std::int32_t,
    const std::int32_t
  )
  {}

  /**
   * Applies trail LOD/frustum checks and focused-army recon visibility probe
   * for one camera.
   */
  bool CEfxTrailEmitter::CanSeeCam(
    const GeomCamera3* const camera
  )
  {
    VMatrix4 interpolatedMatrix{};
    (void)CEfxEmitter::InterpolatePosition(this, &interpolatedMatrix, 0, 0.0f);

    const float* const start = mParams.start_;
    const float startX = start[0];
    const float startY = start[1];
    const float startZ = start[2];

    moho::math::Vector3f trailPosition{};
    trailPosition.x = ((interpolatedMatrix.r[0].x * startX) + (interpolatedMatrix.r[1].x * startY) +
                       (interpolatedMatrix.r[2].x * startZ)) +
      interpolatedMatrix.r[3].x;
    trailPosition.y = ((interpolatedMatrix.r[0].y * startX) + (interpolatedMatrix.r[1].y * startY) +
                       (interpolatedMatrix.r[2].y * startZ)) +
      interpolatedMatrix.r[3].y;
    trailPosition.z = ((interpolatedMatrix.r[0].z * startX) + (interpolatedMatrix.r[1].z * startY) +
                       (interpolatedMatrix.r[2].z * startZ)) +
      interpolatedMatrix.r[3].z;

    const float lodCutoff = mTrailBlueprint->LODCutoff;
    moho::math::Sphere3f trailSphere{};
    trailSphere.Center = trailPosition;
    trailSphere.Radius = 5.0f;
    if (
      (lodCutoff > 0.0f && ProjectViewportDepthRow1(camera->viewport, trailPosition) > lodCutoff) ||
      !camera->solid2.Intersects(trailSphere)
    ) {
      mLastUpdate = 0u;
      return false;
    }

    // The sim's focus army, or a hosted effect's host's (EffectHost.h). None: seen.
    CEffectWorld world(*mManager);
    if (!world.HasFocusArmy()) {
      return true;
    }

    if (mLastUpdate != 0u) {
      if (((world.CurTick() - mLastUpdate) % 5u) != 0u) {
        return mVisible;
      }
    } else {
      mLastUpdate = world.CurTick();
    }

    mVisible = world.FocusArmyDetects(trailPosition);
    return mVisible;
  }

  /**
   * Destroys the trail effect when lifetime expires, or when an attached
   * parent entity is required and has been detached/destroyed.
   */
  bool CEfxTrailEmitter::ProcessLifetime()
  {
    const float lifetime = mParams.start_[TRAIL_LIFETIME];
    if (!(lifetime < 0.0f || (static_cast<float>(mTrailLength) + mTotalTicks) < lifetime)) {
      EFFECT_Ending(*this, EEffectEnd::Lifetime); // plan WPR.10: null in the game
      mManager->DestroyEffect(this);
      return true;
    }

    if (mNewAttachment == 0u) {
      return false;
    }

    const CEffectFollow attached(*this, mEntityInfo, false);
    if (attached && !attached.Dying()) {
      return false;
    }

    EFFECT_Ending(*this, EEffectEnd::EntityGone);
    mManager->DestroyEffect(this);
    return true;
  }

  /**
   * Inverse of `MemberSerialize`: reads base `CEffectImpl` state, trail blueprint pointer, timing lanes, one Vector3
   * lane, and live flags, in the same field order `MemberSerialize` writes them.
   */
  void CEfxTrailEmitter::MemberDeserialize(
    scfa::ReadArchive* const archive
  )
  {
    if (!archive) {
      return;
    }

    const scfa::RRef nullOwner{};
    archive->Read(CEffectImpl::StaticGetClass(), static_cast<CEffectImpl*>(this), nullOwner);
    (void)archive->ReadPointer(&mTrailBlueprint, &nullOwner);
    mFidelities = EFFECT_Fidelities(mTrailBlueprint);

    archive->ReadInt(&mTrailLength);
    archive->ReadFloat(&mTotalTicks);
    archive->ReadFloat(&mLife);
    archive->ReadFloat(&mLength);
    archive->Read(scfa::RTypeOf<moho::math::Vector3f>(), &mSerializedTrailPosition, nullOwner);
    archive->ReadBool(&mCreated);
    archive->ReadBool(&mVisible);
    archive->ReadUInt(&mLastUpdate);
  }

  /**
   * Serializes trail-emitter payload after base `CEffectImpl` state:
   * blueprint pointer, timing lanes, one Vector3 lane, and live flags.
   */
  void CEfxTrailEmitter::MemberSerialize(
    scfa::WriteArchive* const archive
  ) const
  {
    if (!archive) {
      return;
    }

    const scfa::RRef nullOwner{};
    archive->Write(CEffectImpl::StaticGetClass(), static_cast<const CEffectImpl*>(this), nullOwner);

    archive->WritePointer<moho::RTrailBlueprint>(mTrailBlueprint, scfa::TrackedPointerState::Unowned, nullOwner);

    archive->WriteInt(mTrailLength);
    archive->WriteFloat(mTotalTicks);
    archive->WriteFloat(mLife);
    archive->WriteFloat(mLength);
    archive->Write(scfa::RTypeOf<moho::math::Vector3f>(), &mSerializedTrailPosition, nullOwner);
    archive->WriteBool(mCreated);
    archive->WriteBool(mVisible);
    archive->WriteUInt(mLastUpdate);
  }

  /**
   * Blueprints that always emit return true. Otherwise scans the sim sync-filter cameras and returns true on the first
   * camera that can see this trail (and, for freshly-attached trails, still passes the LOD depth cutoff).
   */
  bool CEfxTrailEmitter::CalculateVisible()
  {
    if (!mTrailBlueprint->EmitIfVisible) {
      return true;
    }

    const fa::vector<GeomCamera3>& cameras = CEffectWorld(*mManager).Cameras();

    for (const GeomCamera3& camera : cameras) {
      if (CanSeeCam(&camera) && !(mNewAttachment && !TrailEmitterPassesLodCutoffForCamera(&camera, this))) {
        return true;
      }
    }

    ++mTrailLength;
    return false;
  }

  /** Builds one STrail payload for tick index `tick` and pushes it into the sim particle buffer's trail lane. */
  void CEfxTrailEmitter::Tick(
    const std::int32_t tick
  )
  {
    // interpScale: 1.0, or 1 / (attached entity pending-velocity scale) on the
    // final (tick == 0) sub-frame when an entity is attached.
    float interpScale = 1.0f;
    if (tick == 0) {
      const CEffectFollow attached(*this, mEntityInfo, false);
      if (attached) {
        interpScale = 1.0f / attached.PendingVelocityScale();
      }
    }

    VMatrix4 prevMatrix{}; // first interp (tick, 0.0)
    VMatrix4 curMatrix{};  // second interp (tick, interpScale)
    (void)CEfxEmitter::InterpolatePosition(this, &prevMatrix, tick, 0.0f);
    (void)CEfxEmitter::InterpolatePosition(this, &curMatrix, tick, interpScale);

    const float* const start = mParams.start_;
    const float sx = start[TRAIL_POSITION_X];
    const float sy = start[TRAIL_POSITION_Y];
    const float sz = start[TRAIL_POSITION_Z];

    // Trail-start point transformed through each interpolated matrix.
    const float curX =
      (((curMatrix.r[1].x * sy) + (curMatrix.r[2].x * sz)) + (curMatrix.r[0].x * sx)) + curMatrix.r[3].x;
    const float prevX =
      (((prevMatrix.r[1].x * sy) + (prevMatrix.r[2].x * sz)) + (prevMatrix.r[0].x * sx)) + prevMatrix.r[3].x;
    const float prevY =
      (((prevMatrix.r[0].y * sx) + (prevMatrix.r[2].y * sz)) + (prevMatrix.r[1].y * sy)) + prevMatrix.r[3].y;
    const float prevZ =
      (((prevMatrix.r[0].z * sx) + (prevMatrix.r[1].z * sy)) + (prevMatrix.r[2].z * sz)) + prevMatrix.r[3].z;
    const float curY =
      (((curMatrix.r[0].y * sx) + (curMatrix.r[1].y * sy)) + (curMatrix.r[2].y * sz)) + curMatrix.r[3].y;
    const float curZ =
      (((curMatrix.r[0].z * sx) + (curMatrix.r[1].z * sy)) + (curMatrix.r[2].z * sz)) + curMatrix.r[3].z;

    moho::math::Vector3f direction{};
    direction.x = curX - prevX;
    direction.y = curY - prevY;
    direction.z = curZ - prevZ;
    const float newLength = moho::math::Vector3f::Normalize(&direction) + mLength;

    SWorldTrail trail{};
    trail.mSortOrder = mTrailBlueprint->SortOrder;

    // Retain the repeat texture (mParticleTextures[0]) and the ramp texture
    // (mParticleTextures[1]): the counted handles' release-old / retain-new
    // assignment (both are empty here, so only the retains fire).
    (void)AssignCountedParticleTexturePtr(&trail.mTexture, mParticleTextures.start_[0]);
    (void)AssignCountedParticleTexturePtr(&trail.mRampTexture, mParticleTextures.start_[1]);

    // The ribbon's two ends, and the tangent at each: the start end carries the
    // previous segment's direction, which on the emitter's first tick is this
    // segment's own.
    const bool firstTick = !mCreated;
    const moho::math::Vector3f& startTangent = firstTick ? direction : mSerializedTrailPosition;
    trail.mStartPos.x = prevX;
    trail.mStartPos.y = prevY;
    trail.mStartPos.z = prevZ;
    trail.mEndPos.x = curX;
    trail.mEndPos.y = curY;
    trail.mEndPos.z = curZ;
    trail.mStartTangent = startTangent;
    trail.mEndTangent = direction;

    // Advance running trail state to the new segment endpoint.
    const float previousLength = mLength;
    mLength = newLength;
    mSerializedTrailPosition = direction;
    mCreated = true;

    const RTrailBlueprint* const bp = mTrailBlueprint;
    trail.mTexCoordStart = bp->TextureRepeatRate * previousLength;
    trail.mTexCoordEnd = bp->TextureRepeatRate * newLength;
    trail.mStartAge = static_cast<float>(-1 - tick);
    trail.mEndAge = trail.mStartAge + interpScale;
    trail.mLifetime = bp->TrailLength;

    const float life = mLife;
    trail.mEmitterAge = -life;
    trail.mSize = bp->StartSize;
    trail.mTypeTag = "TPolyTrail";
    trail.mBlendMode = bp->BlendMode;
    mLife = life + 1.0f;

    const CEffectWorld world(*mManager);
    SParticleBuffer* const particleBuffer = world.ParticleBuffer();
    particleBuffer->mTrails.push_back(trail);

    CDebugCanvas* const debugCanvas = dbg_Trail && !EffectTickOnWorker() ? world.DebugCanvas() : nullptr;
    if (debugCanvas != nullptr) {
      SDebugLine line{};
      line.p0.x = direction.y;
      line.p0.y = direction.x;
      line.p0.z = prevX;
      line.p1.x = curY;
      line.p1.y = prevY;
      line.p1.z = prevZ;
      line.depth0 = static_cast<std::int32_t>(0xFF0000FFu);
      line.depth1 = static_cast<std::int32_t>(0xFFFF0000u);
      debugCanvas->DebugDrawLine(line);
    }
  }

  /**
   * Per-frame trail tick: unless lifetime expired and while visible, bumps the active-emitter engine stat, folds
   * accumulated catch-up ticks into mTotalTicks, clamps the pending trail-segment count to min(bp->TrailLength, 24).
   */
  void CEfxTrailEmitter::OnTick()
  {
    if (EFFECT_LifetimeOnly() || !EFFECT_DrawnAt(mFidelities)) {
      if (!ProcessLifetime()) {
        ++mTrailLength; // what `CalculateVisible` does for a trail no camera sees
      }
      return;
    }
    CEffectTickScope observed(*this); // plan WPR.10 (EffectTickObserver.h): the tick's segments, with an observer
    if (observed.Observing()) {
      // Where `CanSeeCam` tests it: the attachment at tick 0 on the start lane.
      VMatrix4 placed{};
      (void)CEfxEmitter::InterpolatePosition(this, &placed, 0, 0.0f);
      const float* const p = mParams.start_;
      observed.SetPosition(
        (placed.r[0].x * p[0]) + (placed.r[1].x * p[1]) + (placed.r[2].x * p[2]) + placed.r[3].x,
        (placed.r[0].y * p[0]) + (placed.r[1].y * p[1]) + (placed.r[2].y * p[2]) + placed.r[3].y,
        (placed.r[0].z * p[0]) + (placed.r[1].z * p[1]) + (placed.r[2].z * p[2]) + placed.r[3].z
      );
    }
    if (ProcessLifetime()) {
      return;
    }
    if (!CalculateVisible()) {
      observed.SetHidden();
      return;
    }

    PrepareTickStats();
    sEngineStatRenderActiveEmitters->AddPrimaryBits(1);

    const std::int32_t pendingTicks = mTrailLength;
    const RTrailBlueprint* const bp = mTrailBlueprint;
    mTotalTicks = static_cast<float>(pendingTicks) + mTotalTicks;

    std::int32_t clampedMax = static_cast<std::int32_t>(bp->TrailLength);
    if (clampedMax > 24) {
      clampedMax = 24;
    }
    if (pendingTicks > clampedMax) {
      mTrailLength = clampedMax;
      mCreated = false;
    }

    std::int32_t remaining = mTrailLength;
    if (remaining != 0) {
      mLife = 0.0f;
      for (; remaining > 0; --remaining) {
        Tick(remaining);
      }
    }

    mTrailLength = 0;
    Tick(0);
    mTotalTicks = mTotalTicks + 1.0f;
  }

  void CEfxTrailEmitter::PrepareTickStats()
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
  /**
   * Confirmed empty derived class -- NOT a `using` alias. Both vtables carry the
   * *same* Init() address: `CEfxTrailEmitterSerializer` overrides nothing from the
   * base template.
   *
   * - The real ctor's tail is a plain `return atexit;` -- the compiler's own
   *   registration for this global's non-trivial destructor, inherited unchanged
   *   from `SerSaveLoadHelper<T>::~SerSaveLoadHelper()` -- so no destructor is
   *   declared here.
   */
  class CEfxTrailEmitterSerializer : public scfa::SerSaveLoadHelper<CEfxTrailEmitter>
  {};
} // namespace moho

namespace
{
  // singleton.
  moho::CEfxTrailEmitterSerializer gCEfxTrailEmitterSerializer;
} // namespace
