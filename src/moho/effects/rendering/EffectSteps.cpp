// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
#include "moho/effects/rendering/EffectSteps.h"

#include <typeinfo>

#include "moho/console/CConCommand.h"
#include "moho/effects/rendering/CEffectImpl.h"
#include "moho/effects/rendering/CEffectManagerImpl.h"
#include "moho/effects/rendering/CEfxBeam.h"
#include "moho/effects/rendering/CEfxEmitter.h"
#include "moho/effects/rendering/IEffect.h"
#include "moho/entity/Entity.h"
#include "moho/render/EBeamParam.h"
#include "moho/render/EEmitterParam.h"

namespace moho
{
  bool sim_EffectSteps = true;
  TConVar<bool> gTConVar_sim_EffectSteps(
    "sim_EffectSteps",
    "64-bit: active effects as one dense array of small records; a step in which an emitter or beam only ages runs "
    "on its record, without reading the effect. Same particles, same destroyed effects, in the same order.",
    &sim_EffectSteps
  );

  bool sim_EffectStepsAttached = true;
  TConVar<bool> gTConVar_sim_EffectStepsAttached(
    "sim_EffectStepsAttached",
    "64-bit, with sim_EffectSteps: also an emitter on an entity (outside its every-third-step position refresh) and a "
    "beam following an entity step on their records when there is no camera; they read only their attachment and "
    "the entity (alive, not being destroyed). A following beam's endpoints, which only a camera draws, are worked out "
    "again by its next full step.",
    &sim_EffectStepsAttached
  );

  bool sim_EffectStepsTarget = true;
  TConVar<bool> gTConVar_sim_EffectStepsTarget(
    "sim_EffectStepsTarget",
    "64-bit, with sim_EffectStepsAttached: the record of an emitter on an entity or a beam following one keeps its own "
    "link to the entity, so its step on the record reads the entity but not the effect (same effects).",
    &sim_EffectStepsTarget
  );

  namespace
  {
    /// The record's own link to the effect's attachment entity (main thread only, as every weak link).
    void SetStepTarget(
      CEffectSteps::SStep& step,
      const IEffect* const effect
    ) noexcept
    {
      if (effect != nullptr && sim_EffectStepsTarget) {
        step.mTarget = static_cast<const CEffectImpl*>(effect)->mEntityInfo.TargetWeakLink();
      } else if (step.mTarget.ownerLinkSlot != nullptr) {
        step.mTarget.UnlinkFromOwnerChain();
      }
    }

    /// The entity a record step tests: the record's own link, or the effect's when the switch was off at its read.
    [[nodiscard]] const Entity* StepTarget(
      const CEffectSteps::SStep& step
    ) noexcept
    {
      if (step.mTarget.ownerLinkSlot != nullptr) {
        return step.mTarget.GetObjectPtr();
      }
      return static_cast<const CEffectImpl*>(step.mEffect)->mEntityInfo.GetAttachTargetEntity();
    }
  } // namespace

  namespace
  {
    struct SOwner
    {
      const IEffectManager* mManager = nullptr;
      CEffectSteps* mSteps = nullptr;
    };
    // The sim's manager, normally one; a short array, looked up by manager.
    std::vector<SOwner> sOwners;
  } // namespace

  CEffectSteps* CEffectSteps::Of(
    const IEffectManager* const manager
  ) noexcept
  {
    for (const SOwner& owner : sOwners) {
      if (owner.mManager == manager) {
        return owner.mSteps;
      }
    }
    return nullptr;
  }

  CEffectSteps& CEffectSteps::Make(
    const IEffectManager* const manager
  )
  {
    if (CEffectSteps* const steps = Of(manager); steps != nullptr) {
      return *steps;
    }
    sOwners.push_back({manager, new CEffectSteps()});
    return *sOwners.back().mSteps;
  }

  void CEffectSteps::Drop(
    const IEffectManager* const manager
  ) noexcept
  {
    for (std::size_t i = 0; i < sOwners.size(); ++i) {
      if (sOwners[i].mManager == manager) {
        sOwners[i].mSteps->Clear();
        delete sOwners[i].mSteps;
        sOwners.erase(sOwners.begin() + static_cast<std::ptrdiff_t>(i));
        return;
      }
    }
  }

  void CEffectSteps::Append(
    IEffect* const effect
  )
  {
    if (effect == nullptr || mIndex.count(effect) != 0u) {
      return;
    }
    mIndex.emplace(effect, static_cast<std::uint32_t>(mSteps.size()));
    SStep step{};
    step.mEffect = effect;
    mSteps.push_back(step);
  }

  std::size_t CEffectSteps::IndexOf(
    const IEffect* const effect
  ) const noexcept
  {
    const auto found = mIndex.find(effect);
    return found == mIndex.end() ? static_cast<std::size_t>(-1) : static_cast<std::size_t>(found->second);
  }

  void CEffectSteps::Remove(
    IEffect* const effect
  ) noexcept
  {
    const auto found = mIndex.find(effect);
    if (found == mIndex.end()) {
      return;
    }
    SStep& step = mSteps[found->second];
    TakeBack(step);
    step.mEffect = nullptr;
    step.mKind = kUnread;
    SetStepTarget(step, nullptr);
    ++mEmpty;
    mIndex.erase(found);
  }

  void CEffectSteps::Touch(
    const IEffect* const effect
  ) noexcept
  {
    if (mWalking) {
      return;
    }
    const auto found = mIndex.find(effect);
    if (found == mIndex.end()) {
      return;
    }
    SStep& step = mSteps[found->second];
    TakeBack(step);
    step.mKind = kUnread;
  }

  void CEffectSteps::Clear() noexcept
  {
    for (SStep& step : mSteps) {
      TakeBack(step);
    }
    mSteps.clear();
    mIndex.clear();
    mEmpty = 0u;
  }

  void CEffectSteps::TouchAll() noexcept
  {
    for (SStep& step : mSteps) {
      TakeBack(step);
      step.mKind = kUnread;
    }
  }

  void CEffectSteps::Compact()
  {
    if (mEmpty == 0u || mEmpty * 4u < mSteps.size()) {
      return;
    }
    std::size_t out = 0u;
    for (std::size_t in = 0u; in < mSteps.size(); ++in) {
      if (mSteps[in].mEffect == nullptr) {
        continue;
      }
      if (out != in) {
        mSteps[out] = mSteps[in];
        mIndex[mSteps[out].mEffect] = static_cast<std::uint32_t>(out);
      }
      ++out;
    }
    mSteps.resize(out);
    mEmpty = 0u;
  }

  void CEffectSteps::TakeBack(
    SStep& step
  ) noexcept
  {
    if (step.mOwned == 0u || step.mEffect == nullptr) {
      step.mOwned = 0u;
      return;
    }
    step.mOwned = 0u;
    if (step.mKind == kEmitter || step.mKind == kEmitterAttached) {
      static_cast<CEfxEmitter*>(step.mEffect)->mLife = step.mLife;
    } else if (step.mKind == kBeam) {
      static_cast<CEfxBeam*>(step.mEffect)->mParams.start_[BEAM_LIFETIME] = step.mLifetime;
    }
  }

  void CEffectSteps::Read(
    SStep& step,
    const std::uint32_t curTick
  ) noexcept
  {
    ReadKind(step, curTick);
    // A record that steps on its entity keeps its own link to it; the others hold none.
    const bool onEntity = step.mKind == kEmitterAttached || step.mKind == kBeamFollow;
    SetStepTarget(step, onEntity ? step.mEffect : nullptr);
  }

  void CEffectSteps::ReadKind(
    SStep& step,
    const std::uint32_t curTick
  ) noexcept
  {
    step.mOwned = 0u;
    IEffect* const effect = step.mEffect;
    if (effect == nullptr) {
      return;
    }
    const std::type_info& type = typeid(*effect);
    if (type == typeid(CEfxEmitter)) {
      const auto* const emitter = static_cast<const CEfxEmitter*>(effect);
      const float* const params = emitter->mParams.start_;
      step.mFidelities = emitter->mFidelities;
      if (params[EFFECT_CREATEIFVISIBLE] > 0.0f) {
        step.mKind = kOther;
        return;
      }
      if (emitter->mNewAttachment != 0u) {
        // sim_EffectStepsAttached: ProcessLifetime's attachment test is made on the record step (StepOnRecord).
        if (!sim_EffectStepsAttached) {
          step.mKind = kOther;
          return;
        }
        step.mKind = kEmitterAttached;
        step.mLifetime = params[EFFECT_LIFETIME];
        step.mTickCount = params[EFFECT_TICKCOUNT];
        step.mLife = emitter->mLife;
        step.mFlags = params[EFFECT_EMITIFVISIBLE] > 0.0f ? kEmitIfVisible : 0u;
        return;
      }
      // Only what OnTick does without a camera for an unattached emitter that neither ends nor emits: see StepOnRecord.
      if (emitter->mEntityInfo.mAttachTargetWeak.GetObjectPtr() != nullptr) {
        step.mKind = kOther;
        return;
      }
      // The full OnTick refreshed mPos if this was a third step (not in the lifetime-only tick, which returns first).
      const bool settled = (step.mKind == kEmitter && (step.mFlags & kPosSettled) != 0u) ||
        ((curTick % 3u) == 0u && !EFFECT_LifetimeOnly());
      step.mKind = kEmitter;
      step.mLifetime = params[EFFECT_LIFETIME];
      step.mTickCount = params[EFFECT_TICKCOUNT];
      step.mLife = emitter->mLife;
      step.mFlags = static_cast<std::uint8_t>(
        (params[EFFECT_EMITIFVISIBLE] > 0.0f ? kEmitIfVisible : 0u) | (settled ? kPosSettled : 0u)
      );
      return;
    }
    if (type == typeid(CEfxBeam)) {
      const auto* const beam = static_cast<const CEfxBeam*>(effect);
      step.mFidelities = beam->mFidelities;
      if (beam->mIsNew) {
        // sim_EffectStepsAttached: a new beam on an entity re-reads its endpoints every step (CEfxBeam::Update).
        step.mKind = sim_EffectStepsAttached && beam->mNewAttachment != 0u ? kBeamFollow : kOther;
        step.mFlags = 0u;
        return;
      }
      step.mKind = kBeam;
      step.mLifetime = beam->mParams.start_[BEAM_LIFETIME];
      step.mFlags = beam->mNewAttachment != 0u ? kBeamAttached : 0u;
      return;
    }
    step.mKind = kOther;
  }

  bool sim_EffectStepsBeamsLifetimeOnly = true;
  TConVar<bool> gTConVar_sim_EffectStepsBeamsLifetimeOnly(
    "sim_EffectStepsBeamsLifetimeOnly",
    "With sim_EffectSteps, beams step on their records in the lifetime-only effect mode too (headless, the server), as "
    "they already may with no camera (same effects).",
    &sim_EffectStepsBeamsLifetimeOnly
  );

  bool CEffectSteps::StepOnRecord(
    SStep& step,
    const bool noCameras,
    const bool lifetimeOnly,
    const std::uint32_t curTick
  ) noexcept
  {
    // An effect this graphics level leaves out only ages, as in its own OnTick: no camera sees it.
    const bool drawn = EFFECT_DrawnAt(step.mFidelities);
    const bool onlyAges = lifetimeOnly || !drawn;
    const bool unseen = noCameras || !drawn;
    switch (step.mKind) {
    case kEmitter: {
      // CEfxEmitter::ProcessLifetime's first test: the emitter ends this step.
      if (
        step.mLifetime >= 0.0f && (static_cast<float>(static_cast<int>(step.mLife)) + step.mTickCount) >= step.mLifetime
      ) {
        return false;
      }
      if (!onlyAges) {
        // Emits when EMITIFVISIBLE is off or a camera exists; refreshes mPos every third step until it has its value
        // (unattached: the fixed matrix and position parameters, so every later refresh gives the same value).
        if ((step.mFlags & kEmitIfVisible) == 0u || !noCameras) {
          return false;
        }
        if ((curTick % 3u) == 0u && (step.mFlags & kPosSettled) == 0u) {
          return false;
        }
      }
      // IsVisible with no camera (or the lifetime-only tick): one more step of life.
      ++step.mLife;
      step.mOwned = 1u;
      return true;
    }
    case kBeam: {
      // sim_EffectStepsBeamsLifetimeOnly: the lifetime-only mode (headless, the server) changes nothing in a beam's own
      // step, so with no camera the record step is the same there.
      if ((lifetimeOnly && !sim_EffectStepsBeamsLifetimeOnly) || !unseen) {
        return false;
      }
      if ((step.mFlags & kBeamAttached) == 0u && step.mLifetime > 0.0f) {
        const float lifetime = step.mLifetime - 1.0f;
        if (lifetime <= 0.0f) {
          return false; // the beam ends: its own OnTick decrements and destroys it
        }
        step.mLifetime = lifetime;
        step.mOwned = 1u;
      }
      return true;
    }
    case kEmitterAttached: {
      if (
        step.mLifetime >= 0.0f && (static_cast<float>(static_cast<int>(step.mLife)) + step.mTickCount) >= step.mLifetime
      ) {
        return false;
      }
      if (!onlyAges) {
        // The every-third-step position refresh reads the entity's transform and bones: that step runs in full.
        if ((step.mFlags & kEmitIfVisible) == 0u || !noCameras || (curTick % 3u) == 0u) {
          return false;
        }
      }
      // ProcessLifetime's attachment test (CEffectFollow): no entity, or one being destroyed, ends the emitter.
      const Entity* const entity = StepTarget(step);
      if (entity == nullptr || entity->DestroyQueuedFlag != 0u) {
        return false;
      }
      ++step.mLife;
      step.mOwned = 1u;
      return true;
    }
    case kBeamFollow: {
      if ((lifetimeOnly && !sim_EffectStepsBeamsLifetimeOnly) || !unseen) {
        return false;
      }
      // CEfxBeam::Update's tests: an invalid source ends the beam, and a source that does not update beams makes it
      // no longer new. Otherwise it only writes the endpoints, which nothing reads until a camera draws the beam, and
      // its next full step writes them again from the entities.
      Entity* const entity = const_cast<Entity*>(StepTarget(step)); // the type tests are non-const virtuals
      if (entity == nullptr || entity->DestroyQueuedFlag != 0u) {
        return false;
      }
      return entity->IsUnit() != nullptr || entity->IsProjectile() != nullptr || entity->IsCollisionBeam() != nullptr;
    }
    default:
      return false;
    }
  }

  void EFFECT_StepTouched(
    const IEffect* const effect
  ) noexcept
  {
    if (effect == nullptr || effect->mManager == nullptr) {
      return;
    }
    if (CEffectSteps* const steps = CEffectSteps::Of(effect->mManager); steps != nullptr) {
      steps->Touch(effect);
    }
  }
} // namespace moho
