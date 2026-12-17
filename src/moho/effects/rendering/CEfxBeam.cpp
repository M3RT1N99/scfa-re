// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
#include "moho/effects/rendering/CEfxBeam.h"
#include "moho/effects/rendering/EffectSteps.h"

#include <cmath>
#include <cstdint>
#include <typeinfo>

#include "scfa/core/containers/ReadArchive.h"
#include "scfa/core/containers/WriteArchive.h"
#include "scfa/core/utils/Global.h"
#include "moho/ai/CAiReconDBImpl.h"
#include "moho/effects/rendering/CEffectImpl.h"
#include "moho/effects/rendering/EffectHost.h"
#include "moho/effects/rendering/EffectTickObserver.h"
#include "moho/effects/rendering/IEffectManager.h"
#include "moho/entity/Entity.h"
#include "moho/math/QuaternionMath.h"
#include "moho/particles/CParticleTextureCountedPtr.h"
#include "moho/render/EBeamParam.h"
#include "moho/render/camera/GeomCamera3.h"
#include "moho/resource/CParticleTexture.h"
#include "moho/resource/blueprints/RBeamBlueprint.h"
#include "moho/sim/CArmyImpl.h"
#include "moho/sim/Sim.h"
#include "moho/math/Sphere3.h"

#include "moho/particles/SParticleBuffer.h"
#include "moho/effects/rendering/CEffectManagerImpl.h"
#include "moho/sim/CDebugCanvas.h"
#include "moho/ui/SDebugLine.h"
#include "scfa/core/reflection/Reflection.h"

namespace moho
{
  // Debug console flag defined in EffectLuaStartupRegistrations.cpp; when set,
  // OnTick draws the beam cap segments.
  extern bool dbg_EfxBeams;
} // namespace moho

namespace
{
  template <typename TType>
  [[nodiscard]] scfa::RType* ResolveCachedType(
    scfa::RType*& cached
  )
  {
    if (!cached) {
      cached = scfa::LookupRType(typeid(TType));
    }

    SCFA_ASSERT(cached != nullptr);
    return cached;
  }

  [[nodiscard]] float ProjectViewportDepthRow1(
    const moho::VMatrix4& viewport,
    const moho::math::Vector3f& point
  ) noexcept
  {
    return (point.x * viewport.r[1].x) + (point.y * viewport.r[1].y) + (point.z * viewport.r[1].z) + viewport.r[1].w;
  }

  [[nodiscard]] moho::math::Sphere3f MakeSphere(
    const moho::math::Vector3f& center,
    const float radius
  ) noexcept
  {
    moho::math::Sphere3f sphere{};
    sphere.Center = center;
    sphere.Radius = radius;
    return sphere;
  }

  [[nodiscard]] moho::math::Vector3f Midpoint(
    const moho::math::Vector3f& a,
    const moho::math::Vector3f& b
  ) noexcept
  {
    return {
      (a.x + b.x) * 0.5f,
      (a.y + b.y) * 0.5f,
      (a.z + b.z) * 0.5f,
    };
  }

  [[nodiscard]] moho::math::Sphere3f BuildSegmentMidpointSphere(
    const moho::math::Vector3f& start,
    const moho::math::Vector3f& end
  ) noexcept
  {
    const moho::math::Vector3f center = Midpoint(start, end);
    const float dx = end.x - center.x;
    const float dy = end.y - center.y;
    const float dz = end.z - center.z;
    return MakeSphere(center, std::sqrt((dx * dx) + (dy * dy) + (dz * dz)));
  }

  [[nodiscard]] bool IsAttachmentInvalid(
    const moho::CEffectFollow& attached
  )
  {
    return !attached || attached.Dying();
  }

  [[nodiscard]] moho::math::Vector3f FetchVectorParam(
    moho::CEfxBeam& beam,
    const std::int32_t paramIndex
  )
  {
    moho::math::Vector3f value{};
    beam.GetVectorParam(&value, paramIndex);
    return value;
  }

  [[nodiscard]] moho::math::Vector3f ApplyPoint(
    const moho::VTransform& transform,
    const moho::math::Vector3f& point
  )
  {
    moho::math::Vector3f out{};
    transform.Apply(point, &out);
    return out;
  }

  void SetIdentityTransform(
    moho::VTransform& transform
  ) noexcept
  {
    transform.orient_.w = 1.0f;
    transform.orient_.x = 0.0f;
    transform.orient_.y = 0.0f;
    transform.orient_.z = 0.0f;
    transform.pos_.x = 0.0f;
    transform.pos_.y = 0.0f;
    transform.pos_.z = 0.0f;
  }

} // namespace

namespace moho
{
  scfa::RType* CEfxBeam::sType = nullptr;

  /**
   * Reads one `CEffectImpl` base object through archive RTTI dispatch,
   * resolving and caching the `CEffectImpl` reflection type on first use.
   */
  void ReadCEfxBeamBaseEffectImplAdapter(
    scfa::ReadArchive* const archive,
    void* const object,
    const scfa::RRef& owner
  )
  {
    scfa::RType* type = CEffectImpl::sType;
    if (!type) {
      type = scfa::LookupRType(typeid(CEffectImpl));
      CEffectImpl::sType = type;
    }
    archive->Read(type, object, owner);
  }

  /**
   * Writes one `CEffectImpl` base object through archive RTTI dispatch,
   * resolving and caching the `CEffectImpl` reflection type on first use.
   */
  void WriteCEfxBeamBaseEffectImplAdapter(
    scfa::WriteArchive* const archive,
    const void* const object,
    const scfa::RRef& owner
  )
  {
    scfa::RType* type = CEffectImpl::sType;
    if (!type) {
      type = scfa::LookupRType(typeid(CEffectImpl));
      CEffectImpl::sType = type;
    }
    archive->Write(type, object, owner);
  }

  /**
   * Reads one `SEntAttachInfo` payload through archive RTTI dispatch,
   * resolving and caching the attach-info reflection type on first use.
   */
  void ReadCEfxBeamAttachInfoAdapter(
    scfa::ReadArchive* const archive,
    void* const object,
    const scfa::RRef& owner
  )
  {
    archive->Read(scfa::CachedLookup<moho::SEntAttachInfo>(moho::SEntAttachInfo::sType), object, owner);
  }

  /**
   * Writes one `SEntAttachInfo` payload through archive RTTI dispatch,
   * resolving and caching the attach-info reflection type on first use.
   */
  void WriteCEfxBeamAttachInfoAdapter(
    scfa::WriteArchive* const archive,
    const void* const object,
    const scfa::RRef& owner
  )
  {
    archive->Write(scfa::CachedLookup<moho::SEntAttachInfo>(moho::SEntAttachInfo::sType), object, owner);
  }

  /**
   * Reads one `SWorldBeam` payload through archive RTTI dispatch, resolving and
   * caching the beam-payload reflection type on first use.
   */
  void ReadCEfxBeamWorldBeamAdapter(
    scfa::ReadArchive* const archive,
    void* const object,
    const scfa::RRef& owner
  )
  {
    scfa::RType* type = SWorldBeam::sType;
    if (!type) {
      type = scfa::LookupRType(typeid(SWorldBeam));
      SWorldBeam::sType = type;
    }
    archive->Read(type, object, owner);
  }

  /**
   * Writes one `SWorldBeam` payload through archive RTTI dispatch, resolving and
   * caching the beam-payload reflection type on first use.
   */
  void WriteCEfxBeamWorldBeamAdapter(
    scfa::WriteArchive* const archive,
    const void* const object,
    const scfa::RRef& owner
  )
  {
    scfa::RType* type = SWorldBeam::sType;
    if (!type) {
      type = scfa::LookupRType(typeid(SWorldBeam));
      SWorldBeam::sType = type;
    }
    archive->Write(type, object, owner);
  }

  CEfxBeam::CEfxBeam()
    : CEffectImpl()
    , mBlendMode(0)
    , mVisible(false)
    , mLastUpdate(0)
    , mBeam{}
    , mIsNew(true)
  {}

  /**
   * Create-params beam ctor. Chains the manager-bound CEffectImpl base ctor, seeds the detached beam-end attach-info,
   * sizes the param/texture/string lanes.
   */
  CEfxBeam::CEfxBeam(
    CEffectManagerImpl* const manager,
    const SCreateBeamParams& params
  )
    : CEffectImpl(manager, params.mAttachArmyIndex)
    , mBlendMode(0)
    , mVisible(false)
    , mLastUpdate(0)
    , mBeam{}
    , mIsNew(true)
  {
    // Size the effect parameter lanes (params -> 21 floats, textures -> 2 null
    // slots, strings -> 2 empty), matching the blueprint ctor.
    mParams.resize(BEAM_LASTPARAM, 0.0f);
    mParticleTextures.resize(2, nullptr);
    {
      const fa::string emptyString;
      mStrings.resize(2, emptyString);
    }

    // Apply beam parameters from the create-params payload (binary order). The start/end colour both read the single
    // mSpawnTransform.mOrientation lane, and the mSpawnTransform.mPosition lane carries UV-shift / repeat-rate.
    SetFloatParam(BEAM_LODCUTOFF, 150.0f);
    SetNParam(BEAM_POSITION, params.mStart.data(), 3);
    SetNParam(BEAM_ENDPOSITION, params.mEnd.data(), 3);
    SetFloatParam(BEAM_LENGTH, params.mTextureScale);
    SetNParam(BEAM_STARTCOLOR, params.mSpawnTransform.mOrientation.data(), 4);
    SetNParam(BEAM_ENDCOLOR, params.mSpawnTransform.mOrientation.data(), 4);
    OnInit(0, params.mTexture.c_str());
    OnInit(1, nullptr);
    SetFloatParam(BEAM_THICKNESS, params.mWidth);
    SetFloatParam(BEAM_USHIFT, params.mSpawnTransform.mPosition[0]);
    SetFloatParam(BEAM_VSHIFT, params.mSpawnTransform.mPosition[1]);
    SetFloatParam(BEAM_REPEATRATE, params.mSpawnTransform.mPosition[2]);
    mBlendMode = params.mBlendMode;
    Reset();
  }

  /**
   * Blueprint-driven beam ctor. Chains the manager-bound CEffectImpl base ctor, default-constructs the endpoint
   * attach-info (detached, identity relative transform), sizes the effect param/texture/string lanes.
   */
  CEfxBeam::CEfxBeam(
    CEffectManagerImpl* const manager,
    const RBeamBlueprint* const blueprint,
    const int armyIndex
  )
    : CEffectImpl(manager, armyIndex)
    , mBlendMode(0)
    , mVisible(false)
    , mLastUpdate(0)
    , mBeam{}
    , mIsNew(true)
  {
    mFidelities = EFFECT_Fidelities(blueprint);
    // Size the effect parameter lanes: params -> 21 floats, textures -> 2 null
    // slots, strings -> 2 empty.
    mParams.resize(BEAM_LASTPARAM, 0.0f);
    mParticleTextures.resize(2, nullptr);
    {
      const fa::string emptyString;
      mStrings.resize(2, emptyString);
    }

    // Seed scalar and colour beam parameters from the blueprint.
    SetFloatParam(BEAM_LODCUTOFF, blueprint->LODCutoff);
    SetFloatParam(BEAM_LENGTH, blueprint->Length);
    SetFloatParam(BEAM_LIFETIME, blueprint->Lifetime);
    SetFloatParam(BEAM_USHIFT, blueprint->UShift);
    SetFloatParam(BEAM_VSHIFT, blueprint->VShift);
    SetFloatParam(BEAM_THICKNESS, blueprint->Thickness);
    SetNParam(BEAM_STARTCOLOR, &blueprint->StartColor.x, 4);
    SetNParam(BEAM_ENDCOLOR, &blueprint->EndColor.x, 4);
    OnInit(0, blueprint->TextureName.c_str());
    OnInit(1, nullptr);
    SetFloatParam(BEAM_REPEATRATE, blueprint->RepeatRate);
    mBlendMode = blueprint->BlendMode;
    Reset();
  }

  CEfxBeam::~CEfxBeam()
  {
    ResetCountedParticleTexturePtr(mBeam.mTexture1);
    ResetCountedParticleTexturePtr(mBeam.mTexture2);
    mEnd.TargetWeakLink().UnlinkFromOwnerChain();
  }

  void CEfxBeam::MemberDeserialize(
    scfa::ReadArchive* const archive
  )
  {
    if (!archive) {
      return;
    }

    const scfa::RRef nullOwner{};
    ReadCEfxBeamBaseEffectImplAdapter(archive, static_cast<CEffectImpl*>(this), nullOwner);
    archive->ReadInt(&mBlendMode);
    archive->ReadBool(&mVisible);
    archive->ReadUInt(&mLastUpdate);
    ReadCEfxBeamAttachInfoAdapter(archive, &mEnd, nullOwner);
    ReadCEfxBeamWorldBeamAdapter(archive, &mBeam, nullOwner);
    archive->ReadBool(&mIsNew);
  }

  void CEfxBeam::MemberSerialize(
    scfa::WriteArchive* const archive
  ) const
  {
    EFFECT_StepTouched(this); // sim_EffectSteps: the record is written back first
    if (!archive) {
      return;
    }

    const scfa::RRef nullOwner{};
    WriteCEfxBeamBaseEffectImplAdapter(archive, static_cast<const CEffectImpl*>(this), nullOwner);
    archive->WriteInt(mBlendMode);
    archive->WriteBool(mVisible);
    archive->WriteUInt(mLastUpdate);
    WriteCEfxBeamAttachInfoAdapter(archive, &mEnd, nullOwner);
    WriteCEfxBeamWorldBeamAdapter(archive, &mBeam, nullOwner);
    archive->WriteBool(mIsNew);
  }

  /**
   * Performs frustum/depth rejection for beam endpoints and resolves focused
   * army LOS visibility through recon DB probes.
   */
  bool CEfxBeam::CanSeeCam(
    const GeomCamera3* const camera
  )
  {
    const float maxDepth = mParams.start_[20];

    if (!mNewAttachment) {
      if (maxDepth > 0.0f) {
        float projectedDepth = ProjectViewportDepthRow1(camera->viewport, mBeam.mEnd);
        const float startDepth = ProjectViewportDepthRow1(camera->viewport, mBeam.mStart);
        if (projectedDepth > startDepth) {
          projectedDepth = startDepth;
        }
        if (projectedDepth > maxDepth) {
          mLastUpdate = 0u;
          return false;
        }
      }

      if (
        !camera->solid2.Intersects(MakeSphere(mBeam.mStart, 15.0f)) &&
        !camera->solid2.Intersects(MakeSphere(mBeam.mEnd, 15.0f))
      ) {
        mLastUpdate = 0u;
        return false;
      }
    } else {
      if (maxDepth > 0.0f) {
        float projectedDepth = ProjectViewportDepthRow1(camera->viewport, mBeam.mCurEnd.pos_);
        const float startDepth = ProjectViewportDepthRow1(camera->viewport, mBeam.mCurStart.pos_);
        if (projectedDepth > startDepth) {
          projectedDepth = startDepth;
        }
        if (projectedDepth > maxDepth) {
          mLastUpdate = 0u;
          return false;
        }
      }

      const moho::math::Sphere3f currentBeamSphere =
        BuildSegmentMidpointSphere(mBeam.mCurStart.pos_, mBeam.mCurEnd.pos_);
      if (!camera->solid2.Intersects(currentBeamSphere)) {
        const moho::math::Sphere3f lastBeamSphere =
          BuildSegmentMidpointSphere(mBeam.mLastStart.pos_, mBeam.mLastEnd.pos_);
        if (!camera->solid2.Intersects(lastBeamSphere)) {
          mLastUpdate = 0u;
          return false;
        }
      }
    }

    // The sim's focus army, or a hosted beam's host's (EffectHost.h). No sim or host, or no focus army: seen.
    CEffectWorld world(*mManager);
    if (!world || !world.HasFocusArmy()) {
      return true;
    }

    if (mLastUpdate != 0u) {
      const std::uint32_t tickDelta = world.CurTick() - mLastUpdate;
      if ((tickDelta % 5u) != 0u) {
        return mVisible;
      }
    } else {
      mLastUpdate = world.CurTick();
    }

    const bool startVisible = world.FocusArmyDetects(mBeam.mCurStart.pos_);
    mVisible = startVisible || world.FocusArmySeesBeam(mBeam);

    return mVisible;
  }

  /**
   * Rebuilds beam render parameters from effect params, rebinding beam
   * textures and width/scroll/repeat lanes.
   */
  void CEfxBeam::Reset()
  {
    Vector4f quatValue{};
    mBeam.mStartColor = *GetQuatParam(&quatValue, BEAM_STARTCOLOR);
    mBeam.mEndColor = *GetQuatParam(&quatValue, BEAM_ENDCOLOR);

    CParticleTexture* texture = nullptr;
    (void)GetTextureParam(&texture, 0);
    (void)AssignCountedParticleTexturePtr(&mBeam.mTexture1, texture);
    if (texture != nullptr) {
      (void)texture->ReleaseReferenceAtomic();
    }

    texture = nullptr;
    (void)GetTextureParam(&texture, 1);
    (void)AssignCountedParticleTexturePtr(&mBeam.mTexture2, texture);
    if (texture != nullptr) {
      (void)texture->ReleaseReferenceAtomic();
    }

    mBeam.mWidth = GetFloatParam(BEAM_THICKNESS);
    mBeam.mBlendMode = static_cast<SWorldBeam::BlendMode>(mBlendMode);
    mBeam.mRepeatRate = GetFloatParam(BEAM_REPEATRATE);
    mBeam.mUShift = GetFloatParam(BEAM_USHIFT);
    mBeam.mVShift = GetFloatParam(BEAM_VSHIFT);
  }

  /**
   * Updates beam endpoint transforms from current attachment state and
   * handles detach/destroy paths for invalid source attachments.
   */
  bool CEfxBeam::Update()
  {
    if (mNewAttachment) {
      // The sim's entities, or a hosted beam's targets (EffectHost.h), read the same way.
      const CEffectFollow sourceEntity(*this, mEntityInfo, false);
      if (IsAttachmentInvalid(sourceEntity)) {
        EFFECT_Ending(*this, EEffectEnd::EntityGone); // plan WPR.10: null in the game
        mManager->DestroyEffect(this);
        return false;
      }

      const CEffectFollow endEntity(*this, mEnd, true);
      if (!endEntity) {
        mBeam.mFromStart = false;
        // Effects tick before AdvanceCoords: retain current/pending samples.
        // SWorldBeam's legacy mLast* names denote the second (pending) sample.
        mBeam.mCurStart = sourceEntity.Current();
        mBeam.mLastStart = sourceEntity.Pending();
        mBeam.mStart = FetchVectorParam(*this, 0);

        const float beamLength = GetFloatParam(6);
        mBeam.mEnd.x = beamLength * 0.0f;
        mBeam.mEnd.y = beamLength * 0.0f;
        mBeam.mEnd.z = beamLength;
        // `mVelocityScale` is a different field, so the beam was
        // interpolating between its two endpoint transforms with a scalar that
        // has nothing to do with them.
        mBeam.mLastInterpolation = sourceEntity.PendingVelocityScale();

        if (mEntityInfo.mParentBoneIndex != -1) {
          const VTransform sourceBoneTransform = sourceEntity.BoneLocal(mEntityInfo.mParentBoneIndex);
          mBeam.mStart = ApplyPoint(sourceBoneTransform, mBeam.mStart);
          mBeam.mEnd = ApplyPoint(sourceBoneTransform, mBeam.mEnd);
        }

        mBeam.mCurEnd.pos_ = ApplyPoint(mBeam.mCurStart, mBeam.mEnd);
        mBeam.mLastEnd.pos_ = ApplyPoint(mBeam.mLastStart, mBeam.mEnd);
      } else {
        mBeam.mFromStart = true;
        // Effects tick before AdvanceCoords: retain current/pending samples.
        // SWorldBeam's legacy mLast* names denote the second (pending) sample.
        mBeam.mCurStart = sourceEntity.Current();
        mBeam.mLastStart = sourceEntity.Pending();
        mBeam.mCurEnd = endEntity.Current();
        mBeam.mLastEnd = endEntity.Pending();

        const VTransform sourceBoneTransform = sourceEntity.BoneLocal(mEntityInfo.mParentBoneIndex);
        const moho::math::Vector3f localStart = FetchVectorParam(*this, 0);
        mBeam.mStart = ApplyPoint(sourceBoneTransform, localStart);

        const VTransform endBoneTransform = endEntity.BoneLocal(mEnd.mParentBoneIndex);
        const moho::math::Vector3f localEnd = FetchVectorParam(*this, 3);
        mBeam.mEnd = ApplyPoint(endBoneTransform, localEnd);

        mBeam.mLastInterpolation = sourceEntity.PendingVelocityScale();
      }

      if (mIsNew) {
        // The source again (it is the one checked above: nothing between detaches it).
        if (!sourceEntity.UpdatesBeams()) {
          mIsNew = false;
          return true;
        }
      }
    } else {
      mBeam.mFromStart = false;
      SetIdentityTransform(mBeam.mCurStart);
      SetIdentityTransform(mBeam.mLastStart);
      mBeam.mLastInterpolation = 1.0f;
      mBeam.mStart = FetchVectorParam(*this, 0);
      mBeam.mEnd = FetchVectorParam(*this, 3);
      mIsNew = false;
    }

    return true;
  }

  /**
   * Sets source attachment lanes, stores one weak end-target entity pointer,
   * and clamps negative target-bone indices to zero.
   */
  void CEfxBeam::AttachEntityToEntity(
    Entity* const sourceEntity,
    const std::int32_t sourceBoneIndex,
    Entity* const targetEntity,
    const std::int32_t targetBoneIndex
  )
  {
    SetBone(sourceEntity, sourceBoneIndex);
    mEnd.mAttachTargetWeak.ResetFromObject(targetEntity);
    mEnd.mParentBoneIndex = targetBoneIndex < 0 ? 0 : targetBoneIndex;
  }

  /**
   * Returns the cached reflection descriptor for `CEfxBeam`.
   */
  scfa::RType* CEfxBeam::StaticGetClass()
  {
    return ResolveCachedType<CEfxBeam>(sType);
  }

  /**
   * Per-frame beam update (IEffect::OnTick vtable slot). Established beams whose lifetime runs out are destroyed;
   * otherwise the beam endpoint transforms are refreshed (Update) and, if any sync-filter camera can see the beam.
   */
  void CEfxBeam::OnTick()
  {
    const CEffectTickScope observed(*this); // plan WPR.10 (EffectTickObserver.h): the tick's beam, with an observer
    // Established (non-newly-attached) beams age one tick; when their lifetime
    // reaches zero after the decrement, the beam is destroyed instead of ticked.
    if (!mNewAttachment) {
      const float lifetime = GetFloatParam(BEAM_LIFETIME);
      if (lifetime > 0.0f) {
        SetFloatParam(BEAM_LIFETIME, lifetime - 1.0f);
        if (GetFloatParam(BEAM_LIFETIME) <= 0.0f) {
          EFFECT_Ending(*this, EEffectEnd::Lifetime);
          mManager->DestroyEffect(this);
          return;
        }
      }
    }

    // Refresh endpoint transforms only while the beam is new; stop this tick
    // when the attachment update rejects the current endpoints.
    if (mIsNew && !Update()) {
      return;
    }

    // The sim's cameras and particle buffer, or a hosted beam's host's (EffectHost.h).
    const CEffectWorld world(*mManager);
    const fa::vector<GeomCamera3>& cameras = world.Cameras();
    const std::size_t cameraCount = EFFECT_DrawnAt(mFidelities) ? cameras.size() : 0u;
    for (std::size_t cameraIndex = 0; cameraIndex < cameraCount; ++cameraIndex) {
      if (CanSeeCam(&cameras[cameraIndex])) {
        world.ParticleBuffer()->mBeams.push_back(mBeam);
        break;
      }
    }

    // Changed in our engine implementation: not from a sim worker (EffectTickOnWorker,
    // CEffectManagerImpl.h).
    if (!dbg_EfxBeams || EffectTickOnWorker()) {
      return;
    }

    CDebugCanvas* const debugCanvas = world.DebugCanvas();
    if (debugCanvas == nullptr) {
      return; // a hosted beam: the debug lines are the sim's
    }
    constexpr auto kDebugColor0 = static_cast<std::int32_t>(0xFF0000FFu);
    constexpr auto kDebugColor1 = static_cast<std::int32_t>(0xFFFF0000u);

    // Start-cap segment: current vs last start-cap world points, each computed
    // as transform.pos + rotate(mStart, transform.orient).
    moho::math::Vector3f lastStartOffset{};
    (void)MultQuadVec(&lastStartOffset, &mBeam.mStart, &mBeam.mLastStart.orient_);
    moho::math::Vector3f curStartOffset{};
    (void)MultQuadVec(&curStartOffset, &mBeam.mStart, &mBeam.mCurStart.orient_);
    SDebugLine startLine{};
    startLine.p0.x = mBeam.mCurStart.pos_.x + curStartOffset.x;
    startLine.p0.y = mBeam.mCurStart.pos_.y + curStartOffset.y;
    startLine.p0.z = mBeam.mCurStart.pos_.z + curStartOffset.z;
    startLine.p1.x = mBeam.mLastStart.pos_.x + lastStartOffset.x;
    startLine.p1.y = mBeam.mLastStart.pos_.y + lastStartOffset.y;
    startLine.p1.z = mBeam.mLastStart.pos_.z + lastStartOffset.z;
    startLine.depth0 = kDebugColor0;
    startLine.depth1 = kDebugColor1;
    debugCanvas->DebugDrawLine(startLine);

    // End-cap segment: which transform lane feeds the end cap depends on whether
    // the beam grows from its start or its own end transforms.
    const VTransform& lastEndTransform = mBeam.mFromStart ? mBeam.mLastEnd : mBeam.mLastStart;
    const VTransform& curEndTransform = mBeam.mFromStart ? mBeam.mCurEnd : mBeam.mCurStart;
    moho::math::Vector3f lastEndOffset{};
    (void)MultQuadVec(&lastEndOffset, &mBeam.mEnd, &lastEndTransform.orient_);
    moho::math::Vector3f curEndOffset{};
    (void)MultQuadVec(&curEndOffset, &mBeam.mEnd, &curEndTransform.orient_);
    SDebugLine endLine{};
    endLine.p0.x = curEndTransform.pos_.x + curEndOffset.x;
    endLine.p0.y = curEndTransform.pos_.y + curEndOffset.y;
    endLine.p0.z = curEndTransform.pos_.z + curEndOffset.z;
    endLine.p1.x = lastEndTransform.pos_.x + lastEndOffset.x;
    endLine.p1.y = lastEndTransform.pos_.y + lastEndOffset.y;
    endLine.p1.z = lastEndTransform.pos_.z + lastEndOffset.z;
    endLine.depth0 = kDebugColor0;
    endLine.depth1 = kDebugColor1;
    debugCanvas->DebugDrawLine(endLine);
  }
} // namespace moho

namespace moho
{
  struct CEfxBeamSerializer : scfa::SerSaveLoadHelper<CEfxBeam>
  {};
} // namespace moho

namespace
{
  moho::CEfxBeamSerializer gCEfxBeamSerializer;
} // namespace
