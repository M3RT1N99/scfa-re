// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
#include "moho/effects/rendering/CEffectManagerImpl.h"
#include "moho/effects/rendering/EffectOps.h"
#include "moho/effects/rendering/EffectSteps.h"
#include "moho/effects/rendering/EffectTickObserver.h"

#include <algorithm>
#include <memory>
#include <new>
#include <typeinfo>
#include <vector>

#include "scfa/core/utils/Global.h"
#include "scfa/core/utils/Logging.h"
#include "moho/console/CConCommand.h"
#include "moho/core/WalkMemo.h"
#include "moho/effects/rendering/CEffectImpl.h"
#include "moho/effects/rendering/CEfxBeam.h"
#include "moho/effects/rendering/CEfxEmitter.h"
#include "moho/effects/rendering/CEfxTrailEmitter.h"
#include "moho/effects/rendering/EffectHost.h"
#include "moho/effects/rendering/IEffect.h"
#include "moho/entity/Entity.h"
#include "moho/misc/StartupHelpers.h"
#include "moho/misc/StatItem.h"
#include "moho/misc/Stats.h"
#include "moho/particles/BeamRenderHelpers.h"
#include "moho/particles/CParticleTextureCountedPtr.h"
#include "moho/particles/SParticleBuffer.h"
#include "moho/render/camera/VTransform.h"
#include "moho/resource/CParticleTexture.h"
#include "moho/resource/blueprints/RBeamBlueprint.h"
#include "moho/resource/blueprints/REffectBlueprint.h"
#include "moho/resource/blueprints/REmitterBlueprint.h"
#include "moho/resource/blueprints/RTrailBlueprint.h"
#include "moho/resource/RResId.h"
#include "moho/sim/RRuleGameRules.h"
#include "moho/sim/Sim.h"
#include "moho/sim/SimWorkerPool.h"
#include "scfa/core/containers/ArchiveSerialization.h"

namespace moho
{
  // Debug console flags defined in EffectLuaStartupRegistrations.cpp. Each makes its effect class
  // draw into the sim's debug canvas, which the effect tick on workers does not support.
  extern bool dbg_EfxBeams;
  extern bool dbg_Emitter;
  extern bool dbg_Trail;

  bool sim_ParallelEffects = true;
  bool sim_WalkMemo = true;
  TConVar<bool> gTConVar_sim_WalkMemo(
    "sim_WalkMemo",
    "Walks over effects and decals load what came next in the last step (same order).",
    &sim_WalkMemo
  );

  TConVar<bool> gTConVar_sim_ParallelEffects(
    "sim_ParallelEffects",
    "Tick beams, emitters and trails on sim workers (when sim_Workers > 0); same particles, same "
    "destroyed effects, in the same order.",
    &sim_ParallelEffects
  );

  int sim_ParallelEffectsMin = 64;
  TConVar<int> gTConVar_sim_ParallelEffectsMin(
    "sim_ParallelEffectsMin",
    "Fewest active effects for which sim_ParallelEffects uses the workers.",
    &sim_ParallelEffectsMin
  );

  scfa::RType* CEffectManagerImpl::sType = nullptr;

  scfa::RType* CEffectManagerImpl::StaticGetClass()
  {
    if (!sType) {
      sType = scfa::LookupRType(typeid(CEffectManagerImpl));
    }
    return sType;
  }

  namespace
  {
    /**
     * `Render_ActiveEmitters` as `CEffectManagerImpl::Tick` binds it
     * (`sEngineStat_Render_ActiveEmitters`). Tick zeroes it and every emitter
     * that runs adds one, so it counts the emitters ticked in the latest
     * effect-manager tick.
     */
    StatItem* sEngineStatRenderActiveEmitters = nullptr;

    /// sim_ParallelEffects: what one chunk of effect ticks produced, committed after the chunk.
    struct SEffectTickChunk
    {
      SParticleBuffer mParticles;       // the chunk's particle, trail and beam appends
      std::vector<IEffect*> mDestroyed; // its DestroyEffect calls, in call order
    };

    // Effects per chunk. Chunk boundaries depend only on this and the effect count.
    constexpr std::size_t kEffectTickGrain = 32;

    thread_local SEffectTickChunk* tEffectTickChunk = nullptr;
    std::uint64_t sParallelEffectTicks = 0; // logged every 5000
    std::vector<IEffect*> sEffectTickSnapshot;
    std::vector<std::unique_ptr<SEffectTickChunk>> sEffectTickChunks;

    // Added in our engine implementation (sim_WalkMemo): the order the effects were
    // walked in last time.
    CWalkMemo sEffectMemo;

    /// Asks for the lines an emitter's tick reads (a beam's are among them) of the effect 8 places ahead.
    void LoadEffectsAhead(
      const IEffect* const effect
    )
    {
      if (sim_WalkMemo) {
        static constexpr std::size_t kLines[] = {0u, 64u, 128u, 192u, 384u, 2048u};
        CWalkMemo::Load(sEffectMemo.Visit(effect, 8u), kLines);
      }
    }

    /// The classes whose OnTick is known to write only the effect itself, the particle buffer and
    /// the destroyed list (through DestroyEffect on itself).
    [[nodiscard]] bool TicksOnWorkers(
      IEffect* const effect
    )
    {
      const std::type_info& type = typeid(*effect);
      return type == typeid(CEfxEmitter) || type == typeid(CEfxTrailEmitter) || type == typeid(CEfxBeam);
    }

    /// Appends `source` to `target` one push_back at a time, as the serial walk does, and empties it.
    template <class T>
    void AppendInOrder(
      fa::vector<T>& target,
      fa::vector<T>& source
    )
    {
      for (const T& value : source) {
        target.push_back(value);
      }
      source.clear();
    }

    [[nodiscard]] fa::string BuildParticleTexturePath(
      const fa::string& textureName,
      const char* const defaultPath
    )
    {
      if (textureName.empty()) {
        if (defaultPath == nullptr) {
          return fa::string{};
        }
        return fa::string(defaultPath);
      }
      return fa::string("/textures/particles/") + textureName + ".dds";
    }

    template <class TEffect>
    [[nodiscard]] TEffect* LinkActiveEffect(
      const IEffectManager* const manager,
      TDatList<IEffect, void>& activeEffects,
      TEffect* const effect
    )
    {
      if (effect == nullptr) {
        return nullptr;
      }

      effect->ListLinkBefore(&activeEffects);
      if (CEffectSteps* const steps = CEffectSteps::Of(manager); steps != nullptr) {
        steps->Append(effect); // sim_EffectSteps: the list's order, appended
      }
      return effect;
    }

    [[nodiscard]] REmitterBlueprint* LookupEmitterBlueprint(
      Sim* const sim,
      const char* const blueprintName
    )
    {
      if (sim == nullptr || sim->mRules == nullptr || blueprintName == nullptr) {
        return nullptr;
      }

      // STR_InitFilename + GetEmitterBlueprint, remembered per name (sim_BlueprintNameCache).
      return RULE_FindEmitterBlueprintByName(sim->mRules, blueprintName);
    }

    [[nodiscard]] RTrailBlueprint* LookupTrailBlueprint(
      Sim* const sim,
      const char* const blueprintName
    )
    {
      if (sim == nullptr || sim->mRules == nullptr || blueprintName == nullptr) {
        return nullptr;
      }

      // STR_InitFilename + GetTrailBlueprint, remembered per name (sim_BlueprintNameCache).
      return RULE_FindTrailBlueprintByName(sim->mRules, blueprintName);
    }

    /**
     * Fetches one entity bone world transform (local pose bone composed with the entity's current transform) into the
     * effect's world matrix and advances interpolation once.
     */
    void ApplyBoneTransformToEffect(
      CEffectImpl& effect,
      Entity* const entity,
      const int boneIndex
    )
    {
      const VTransform boneTransform = entity->GetBoneWorldTransform(boneIndex);
      effect.mMatrix.Set(boneTransform.orient_, boneTransform.pos_);
      effect.Interpolate();
    }

    /**
     * Copies one entity transform payload into stack lanes, writes the world position lane into effect param slot `0`
     * (`SetNParam(...,3)`), then advances one interpolation step.
     */
    void ApplyEntityWorldPositionToEffect(
      CEffectImpl& effect,
      const Entity& entity
    )
    {
      // A quaternion followed by a position: that is `VTransform`,
      // which is also exactly what `entity.mVarDat.mCurTransform` already is.

      const VTransform& stackLane = entity.mVarDat.mCurTransform;
      effect.SetNParam(0, &stackLane.pos_.x, 3);
      effect.Interpolate();
    }

    // Plan WP9.1 (EffectOps.h): an op names a blueprint by its id.
    [[nodiscard]] const char* EffectOpBlueprint(
      const REffectBlueprint* const blueprint
    ) noexcept
    {
      return blueprint != nullptr ? blueprint->BlueprintId.name.c_str() : nullptr;
    }
  } // namespace

  /**
   * Initializes one effect-manager implementation object by binding the
   * owning `Sim` lane and self-linking both intrusive effect lists.
   */
  CEffectManagerImpl::CEffectManagerImpl(
    Sim* const sim
  )
    : mSim(sim)
    , mActiveEffects()
    , mDestroyedEffects()
  {}

  CEffectManagerImpl::~CEffectManagerImpl()
  {
    CEffectSteps::Drop(this);
    // Preserve dtor behavior: migrate still-active effects into the pending
    // destroy list, then purge that list.
    while (!mActiveEffects.empty()) {
      TDatListItem<IEffect, void>* const node = mActiveEffects.pop_front();
      mDestroyedEffects.push_back(node);
    }

    PurgeDestroyedEffects();
  }

  Sim* CEffectManagerImpl::GetSim() const
  {
    return mSim;
  }

  IEffect* CEffectManagerImpl::CreateEmitter(
    const moho::math::Vector3<float> position,
    const char* const blueprintName,
    const int armyIndex
  )
  {
    Sim* const sim = GetSim();
    REmitterBlueprint* const blueprint = LookupEmitterBlueprint(sim, blueprintName);
    if (blueprintName != nullptr && blueprint == nullptr) {
      scfa::Warnf("Failed to create emitter because blueprint name %s is unknown or wrong.", blueprintName);
      return nullptr;
    }

    // The blueprint emitter ctor seeds the emit position + every blueprint param
    // (21 curves + 20 scalars + textures) and interpolates; constructing through
    // the base CEffectImpl ctor here would drop all of it. armyIndex is the
    // effect's script-object token, forwarded to the base effect.
    CEffectImpl* const effect =
      LinkActiveEffect(this, mActiveEffects, new (std::nothrow) CEfxEmitter(this, position, armyIndex, blueprint));
    if (effect == nullptr) {
      return nullptr;
    }

    // Plan WP9.1: recorded once the effect exists and is attached.
    EFFECT_Op(
      EEffectOp::CreateEmitter,
      {.effect = effect,
       .army = armyIndex,
       .blueprint = EffectOpBlueprint(blueprint),
       .values = &position.x,
       .valueCount = 3}
    );

    return effect;
  }

  IEffect* CEffectManagerImpl::CreateAttachedEmitter(
    Entity* const entity,
    const int boneIndex,
    const char* const blueprintName,
    const int armyIndex
  )
  {
    Sim* const sim = GetSim();
    REmitterBlueprint* const blueprint = LookupEmitterBlueprint(sim, blueprintName);
    if (blueprintName != nullptr && blueprint == nullptr) {
      scfa::Warnf("Failed to create emitter because blueprint name %s is unknown or wrong.", blueprintName);
      return nullptr;
    }

    CEffectImpl* const effect = LinkActiveEffect(
      this,
      mActiveEffects,
      new (std::nothrow) CEfxEmitter(this, moho::math::Vector3<float>(0.0f, 0.0f, 0.0f), armyIndex, blueprint)
    );
    if (effect == nullptr) {
      return nullptr;
    }

    effect->SetBone(entity, boneIndex);

    // Plan WP9.1: recorded once the effect exists and is attached.
    EFFECT_Op(
      EEffectOp::CreateAttachedEmitter,
      {.effect = effect,
       .entity = EffectOpEntity(entity),
       .bone = boneIndex,
       .army = armyIndex,
       .blueprint = EffectOpBlueprint(blueprint)}
    );

    return effect;
  }

  IEffect* CEffectManagerImpl::CreateEmitterAtBone(
    Entity* const entity,
    const int boneIndex,
    const char* const blueprintName,
    const int armyIndex
  )
  {
    Sim* const sim = GetSim();
    REmitterBlueprint* const blueprint = LookupEmitterBlueprint(sim, blueprintName);
    if (blueprintName != nullptr && blueprint == nullptr) {
      scfa::Warnf("Failed to create emitter because blueprint name %s is unknown or wrong.", blueprintName);
      return nullptr;
    }

    CEffectImpl* const effect = LinkActiveEffect(
      this,
      mActiveEffects,
      new (std::nothrow) CEfxEmitter(this, moho::math::Vector3<float>(0.0f, 0.0f, 0.0f), armyIndex, blueprint)
    );
    if (effect == nullptr) {
      return nullptr;
    }

    ApplyBoneTransformToEffect(*effect, entity, boneIndex);

    // Plan WP9.1: recorded once the effect exists and is attached.
    EFFECT_Op(
      EEffectOp::CreateEmitterAtBone,
      {.effect = effect,
       .entity = EffectOpEntity(entity),
       .bone = boneIndex,
       .army = armyIndex,
       .blueprint = EffectOpBlueprint(blueprint)}
    );

    return effect;
  }

  IEffect* CEffectManagerImpl::CreateEmitterAtEntity(
    Entity* const entity,
    const char* const blueprintName,
    const int armyIndex
  )
  {
    Sim* const sim = GetSim();
    REmitterBlueprint* const blueprint = LookupEmitterBlueprint(sim, blueprintName);
    if (blueprintName != nullptr && blueprint == nullptr) {
      scfa::Warnf("Failed to create emitter because blueprint name %s is unknown or wrong.", blueprintName);
      return nullptr;
    }

    CEffectImpl* const effect = LinkActiveEffect(
      this,
      mActiveEffects,
      new (std::nothrow) CEfxEmitter(this, moho::math::Vector3<float>(0.0f, 0.0f, 0.0f), armyIndex, blueprint)
    );
    if (effect == nullptr) {
      return nullptr;
    }

    ApplyEntityWorldPositionToEffect(*effect, *entity);

    // Plan WP9.1: recorded once the effect exists and is attached.
    EFFECT_Op(
      EEffectOp::CreateEmitterAtEntity,
      {.effect = effect, .entity = EffectOpEntity(entity), .army = armyIndex, .blueprint = EffectOpBlueprint(blueprint)}
    );

    return effect;
  }

  IEffect* CEffectManagerImpl::CreateEmitterOnEntity(
    Entity* const entity,
    const char* const blueprintName,
    const int armyIndex
  )
  {
    Sim* const sim = GetSim();
    REmitterBlueprint* const blueprint = LookupEmitterBlueprint(sim, blueprintName);
    if (blueprintName != nullptr && blueprint == nullptr) {
      scfa::Warnf("Failed to create emitter because blueprint name %s is unknown or wrong.", blueprintName);
      return nullptr;
    }

    CEffectImpl* const effect = LinkActiveEffect(
      this,
      mActiveEffects,
      new (std::nothrow) CEfxEmitter(this, moho::math::Vector3<float>(0.0f, 0.0f, 0.0f), armyIndex, blueprint)
    );
    if (effect == nullptr) {
      return nullptr;
    }

    effect->SetEntity(entity);

    // Plan WP9.1: recorded once the effect exists and is attached.
    EFFECT_Op(
      EEffectOp::CreateEmitterOnEntity,
      {.effect = effect, .entity = EffectOpEntity(entity), .army = armyIndex, .blueprint = EffectOpBlueprint(blueprint)}
    );

    return effect;
  }

  IEffect* CEffectManagerImpl::CreateTrail(
    Entity* const entity,
    const int boneIndex,
    const char* const blueprintName,
    const int armyIndex
  )
  {
    Sim* const sim = GetSim();
    RTrailBlueprint* const blueprint = LookupTrailBlueprint(sim, blueprintName);
    if (blueprintName != nullptr && blueprint == nullptr) {
      scfa::Warnf("Failed to create trail because blueprint name %s is unknown or wrong.", blueprintName);
      return nullptr;
    }

    const float initialPosition[3] = {0.0f, 0.0f, 0.0f};
    CEfxTrailEmitter* const effect = new (std::nothrow) CEfxTrailEmitter(this, initialPosition, blueprint, armyIndex);
    if (effect == nullptr) {
      return nullptr;
    }
    (void)LinkActiveEffect(this, mActiveEffects, effect);

    effect->SetBone(entity, boneIndex);

    // Plan WP9.1: recorded once the effect exists and is attached.
    EFFECT_Op(
      EEffectOp::CreateTrail,
      {.effect = effect,
       .entity = EffectOpEntity(entity),
       .bone = boneIndex,
       .army = armyIndex,
       .blueprint = EffectOpBlueprint(blueprint)}
    );

    return effect;
  }

  void CEffectManagerImpl::DestroyEffect(
    IEffect* const effect
  )
  {
    if (effect == nullptr) {
      return;
    }

    // sim_ParallelEffects: inside a chunk the relink waits for the chunk's commit.
    if (SEffectTickChunk* const chunk = tEffectTickChunk; chunk != nullptr) {
      chunk->mDestroyed.push_back(effect);
      return;
    }

    // Plan WP9.1: after the chunk check, so a destroy on a worker records once, at its commit (which calls this
    // again on the sim thread), in list order. Only the sim's: a hosted manager's (CHostedEffectManager) are a
    // client's.
    if (mSim != nullptr) {
      EFFECT_Op(EEffectOp::Destroy, {.effect = effect});
    }
    if (CEffectSteps* const steps = CEffectSteps::Of(this); steps != nullptr) {
      steps->Remove(effect); // sim_EffectSteps: writes its record back first
    }
    if (gEffectTickObserver != nullptr) {
      gEffectTickObserver->OnEffectDestroyed(*effect); // plan WPR.10: null in the game
    }

    effect->ListLinkBefore(&mDestroyedEffects);
  }

  // Plan WP9.1 (EffectOps.h): null in the game.
  EffectOpHook gEffectOpHook = nullptr;

  const char* EffectOpName(
    const EEffectOp op
  ) noexcept
  {
    static constexpr const char* kNames[] = {
      "CreateEmitter",
      "CreateAttachedEmitter",
      "CreateEmitterAtBone",
      "CreateEmitterAtEntity",
      "CreateEmitterOnEntity",
      "CreateTrail",
      "CreateBeam",
      "CreateBeamEntityToEntity",
      "AttachBeamEntityToEntity",
      "CreateLightParticle",
      "Destroy",
      "SetFloat",
      "SetVector",
      "SetN",
      "SetCurve",
      "SetEntity",
      "SetBone",
      "DestroyByScript"
    };
    static_assert(sizeof(kNames) / sizeof(kNames[0]) == static_cast<std::size_t>(EEffectOp::Count));
    const auto index = static_cast<std::size_t>(op);
    return index < static_cast<std::size_t>(EEffectOp::Count) ? kNames[index] : "?";
  }

  namespace
  {
    bool gEffectsLifetimeOnly = false;
  } // namespace

  void EFFECT_SetLifetimeOnly(
    const bool lifetimeOnly
  ) noexcept
  {
    gEffectsLifetimeOnly = lifetimeOnly;
  }

  bool EFFECT_LifetimeOnly() noexcept
  {
    return gEffectsLifetimeOnly;
  }

  std::uint8_t EFFECT_Fidelities(
    const REffectBlueprint* const blueprint
  ) noexcept
  {
    if (blueprint == nullptr) {
      return 0x7u;
    }
    return static_cast<std::uint8_t>(
      static_cast<int>(blueprint->LowFidelity) | (static_cast<int>(blueprint->MedFidelity) << 1) |
      (static_cast<int>(blueprint->HighFidelity) << 2)
    );
  }

  bool EFFECT_DrawnAt(
    const std::uint8_t fidelities
  ) noexcept
  {
    return (fidelities & (1 << graphics_Fidelity)) != 0;
  }

  /**
   * Zeroes `Render_ActiveEmitters` (`SetInt` inlined), then ticks every active
   * effect.
   */
  void CEffectManagerImpl::Tick()
  {
    if (sEngineStatRenderActiveEmitters == nullptr) {
      sEngineStatRenderActiveEmitters = GetEngineStats()->GetItem("Render_ActiveEmitters", true);
      (void)sEngineStatRenderActiveEmitters->Release(0);
    }
    constexpr std::int32_t kNoEmitters = 0;
    (void)sEngineStatRenderActiveEmitters->SetInt(&kNoEmitters);

#if SCFA_ARCH_64BIT
    if (mSim != nullptr && sim_EffectSteps) {
      CEffectSteps* steps = CEffectSteps::Of(this);
      if (steps == nullptr) {
        steps = &CEffectSteps::Make(this);
        for (IEffect* const effect : mActiveEffects.owners()) {
          steps->Append(effect);
        }
      }
      TickSteps(*steps);
      return;
    }
    CEffectSteps::Drop(this); // switched off: every record written back
#endif

    if (TickParallel()) {
      return;
    }
    sEffectMemo.Begin();

    // The successor is read before each OnTick.
    for (IEffect* const effect : mActiveEffects.owners_safe()) {
      LoadEffectsAhead(effect);
      effect->OnTick();
    }
  }

  bool CEffectManagerImpl::TickParallel()
  {
    // A manager with no sim (CHostedEffectManager, the server-mode client) ticks serially on its own thread.
    if (
      mSim == nullptr || !sim_ParallelEffects || !CSimWorkerPool::ParallelEnabled() || dbg_EfxBeams || dbg_Emitter ||
      dbg_Trail || tEffectTickChunk != nullptr
    ) {
      return false;
    }

    // The serial walk visits exactly this list: an OnTick relinks at most itself, and only into
    // mDestroyedEffects, which the walk has already read past.
    sEffectTickSnapshot.clear();
    sEffectMemo.Begin();
    for (IEffect* const effect : mActiveEffects.owners()) {
      LoadEffectsAhead(effect);
      if (!TicksOnWorkers(effect)) {
        return false;
      }
      sEffectTickSnapshot.push_back(effect);
    }
    const std::size_t count = sEffectTickSnapshot.size();
    if (count == 0u || count < static_cast<std::size_t>(std::max(1, sim_ParallelEffectsMin))) {
      return false;
    }

    // Their OnTicks resolve a stat handle lazily; resolve it here, before two workers could.
    CEfxEmitter::PrepareTickStats();
    CEfxTrailEmitter::PrepareTickStats();

    const std::size_t chunkCount = (count + kEffectTickGrain - 1u) / kEffectTickGrain;
    while (sEffectTickChunks.size() < chunkCount) {
      sEffectTickChunks.push_back(std::make_unique<SEffectTickChunk>());
    }

    CSimWorkerPool::Get().ParallelFor(count, kEffectTickGrain, [](const std::size_t begin, const std::size_t end) {
      struct SChunkScope
      {
        explicit SChunkScope(
          SEffectTickChunk* const chunk
        ) noexcept
        {
          tEffectTickChunk = chunk;
        }
        ~SChunkScope()
        {
          tEffectTickChunk = nullptr;
        }
      } scope(sEffectTickChunks[begin / kEffectTickGrain].get());
      for (std::size_t i = begin; i < end; ++i) {
        sEffectTickSnapshot[i]->OnTick();
      }
    });

    // Chunks are consecutive runs of the list, so committing them in chunk order is list order.
    SParticleBuffer* target = nullptr;
    for (std::size_t i = 0; i < chunkCount; ++i) {
      SEffectTickChunk& chunk = *sEffectTickChunks[i];
      for (IEffect* const effect : chunk.mDestroyed) {
        DestroyEffect(effect);
      }
      chunk.mDestroyed.clear();

      SParticleBuffer& produced = chunk.mParticles;
      if (produced.mParticles.empty() && produced.mTrails.empty() && produced.mBeams.empty()) {
        continue;
      }
      if (target == nullptr) {
        target = mSim->GetParticleBuffer(); // created on first use, as the first serial append would
      }
      AppendInOrder(target->mParticles, produced.mParticles);
      AppendInOrder(target->mTrails, produced.mTrails);
      AppendInOrder(target->mBeams, produced.mBeams);
    }

    if ((++sParallelEffectTicks % 5000u) == 0u) {
      scfa::Logf(
        "sim_ParallelEffects: %llu effect ticks on workers (this one: %zu effects)",
        static_cast<unsigned long long>(sParallelEffectTicks),
        count
      );
    }
    return true;
  }

  void CEffectManagerImpl::TickSteps(
    CEffectSteps& steps
  )
  {
    steps.Compact();
    const CEffectWorld world(*this);
    const bool noCameras = world.Cameras().empty();
    const std::uint32_t curTick = world.CurTick();
    const bool lifetimeOnly = EFFECT_LifetimeOnly();
    // With an observer or a dbg_ effect switch the steps on records are off: every effect runs its own OnTick.
    const bool onRecords = gEffectTickObserver == nullptr && !dbg_EfxBeams && !dbg_Emitter && !dbg_Trail;
    const bool workers = mSim != nullptr && sim_ParallelEffects && CSimWorkerPool::ParallelEnabled() && !dbg_EfxBeams &&
      !dbg_Emitter && !dbg_Trail && tEffectTickChunk == nullptr;

    // Pass 1, in list order: the steps done on records; the rest are collected in list order. Each effect's step
    // reads and writes only itself (TicksOnWorkers), so the record steps may run before the earlier effects' OnTick.
    static std::vector<std::size_t> sSlots;
    sSlots.clear();
    sEffectTickSnapshot.clear();
    bool allOnWorkers = workers;
    steps.mWalking = true;
    const std::size_t walked = steps.Size();
    for (std::size_t i = 0; i < walked; ++i) {
      CEffectSteps::SStep& step = steps.At(i);
      if (step.mEffect == nullptr) {
        continue;
      }
      if (onRecords && steps.StepOnRecord(step, noCameras, lifetimeOnly, curTick)) {
        continue;
      }
      steps.TakeBack(step);
      if (allOnWorkers && !TicksOnWorkers(step.mEffect)) {
        allOnWorkers = false;
      }
      sEffectTickSnapshot.push_back(step.mEffect);
      sSlots.push_back(i);
    }

    const std::size_t count = sEffectTickSnapshot.size();
    if (allOnWorkers && count != 0u && count >= static_cast<std::size_t>(std::max(1, sim_ParallelEffectsMin))) {
      // As TickParallel: chunks of the collected effects on the workers, committed in chunk (list) order.
      CEfxEmitter::PrepareTickStats();
      CEfxTrailEmitter::PrepareTickStats();
      const std::size_t chunkCount = (count + kEffectTickGrain - 1u) / kEffectTickGrain;
      while (sEffectTickChunks.size() < chunkCount) {
        sEffectTickChunks.push_back(std::make_unique<SEffectTickChunk>());
      }
      CSimWorkerPool::Get().ParallelFor(count, kEffectTickGrain, [](const std::size_t begin, const std::size_t end) {
        struct SChunkScope
        {
          explicit SChunkScope(
            SEffectTickChunk* const chunk
          ) noexcept
          {
            tEffectTickChunk = chunk;
          }
          ~SChunkScope()
          {
            tEffectTickChunk = nullptr;
          }
        } scope(sEffectTickChunks[begin / kEffectTickGrain].get());
        for (std::size_t i = begin; i < end; ++i) {
          sEffectTickSnapshot[i]->OnTick();
        }
      });
      SParticleBuffer* target = nullptr;
      for (std::size_t i = 0; i < chunkCount; ++i) {
        SEffectTickChunk& chunk = *sEffectTickChunks[i];
        for (IEffect* const effect : chunk.mDestroyed) {
          DestroyEffect(effect);
        }
        chunk.mDestroyed.clear();
        SParticleBuffer& produced = chunk.mParticles;
        if (produced.mParticles.empty() && produced.mTrails.empty() && produced.mBeams.empty()) {
          continue;
        }
        if (target == nullptr) {
          target = mSim->GetParticleBuffer();
        }
        AppendInOrder(target->mParticles, produced.mParticles);
        AppendInOrder(target->mTrails, produced.mTrails);
        AppendInOrder(target->mBeams, produced.mBeams);
      }
    } else {
      for (std::size_t j = 0; j < count; ++j) {
        sEffectTickSnapshot[j]->OnTick();
      }
    }
    // Read the ticked effects again (those still active keep their slot: no compaction during the walk).
    for (std::size_t j = 0; j < count; ++j) {
      CEffectSteps::SStep& step = steps.At(sSlots[j]);
      if (step.mEffect == sEffectTickSnapshot[j]) {
        steps.Read(step, curTick);
      }
    }

    // Effects linked during those OnTicks: the serial walk reaches them at the list's end, so they run now, in order.
    for (std::size_t i = walked; i < steps.Size(); ++i) {
      IEffect* const effect = steps.At(i).mEffect;
      if (effect == nullptr) {
        continue;
      }
      effect->OnTick();
      if (CEffectSteps::SStep& step = steps.At(i); step.mEffect == effect) {
        steps.Read(step, curTick);
      }
    }
    steps.mWalking = false;
  }

  SParticleBuffer* EffectTickChunkParticleBuffer() noexcept
  {
    SEffectTickChunk* const chunk = tEffectTickChunk;
    return chunk != nullptr ? &chunk->mParticles : nullptr;
  }

  bool EffectTickOnWorker() noexcept
  {
    return tEffectTickChunk != nullptr;
  }

  void CEffectManagerImpl::PurgeDestroyedEffects()
  {
    while (!mDestroyedEffects.empty()) {
      delete mDestroyedEffects.ListGetNext();
    }
  }

  /**
   * Builds the particle texture paths, retains two counted particle-texture lanes, and appends one `TLight` payload
   * into the sim particle buffer when the ramp texture lane is present.
   */
  void CEffectManagerImpl::CreateLightParticle(
    moho::math::Vector3<float> position,
    const fa::string& texturePrimary,
    const fa::string& textureSecondary,
    const float size,
    const float lifetime,
    const int armyIndex
  )
  {
    const fa::string primaryPath = BuildParticleTexturePath(texturePrimary, "/textures/particles/beam_white_01.dds");

    if (textureSecondary.empty()) {
      return;
    }

    // Plan WP9.1: a light without a ramp texture makes nothing, so it records nothing; nor does a hosted manager's (a
    // client's light, made from the op).
    const float lightValues[5] = {position.x, position.y, position.z, size, lifetime};
    if (mSim != nullptr) {
      EFFECT_Op(
        EEffectOp::CreateLightParticle,
        {.army = armyIndex,
         .texture = texturePrimary.c_str(),
         .texture2 = textureSecondary.c_str(),
         .values = lightValues,
         .valueCount = 5,
         .armies = tEffectOpLightArmies}
      );
    }

    const fa::string rampPath = BuildParticleTexturePath(textureSecondary, nullptr);

    SWorldParticle particle{};
    particle.mPos = position;
    particle.mDir = moho::math::Vector3<float>(0.0f, 0.0f, 0.0f);
    particle.mAccel = moho::math::Vector3<float>(0.0f, 0.0f, 0.0f);
    particle.mInterop = 0.0f;
    particle.mBlendMode = SWorldParticle::BlendMode::Mode3;
    particle.mLifetime = lifetime;
    particle.mBeginSize = size;
    particle.mEndSize = size;
    particle.mTypeTag.assign_owned("TLight");
    particle.mArmyIndex = armyIndex;

    CParticleTexture* const primaryTexture = new (std::nothrow) CParticleTexture(primaryPath.c_str());
    (void)AssignCountedParticleTexturePtr(&particle.mTexture, primaryTexture);

    CParticleTexture* const rampTexture = new (std::nothrow) CParticleTexture(rampPath.c_str());
    (void)AssignCountedParticleTexturePtr(&particle.mRampTexture, rampTexture);

    // Changed in our engine implementation (plan WP9.3): the sim's buffer, or a hosted manager's
    // host's (EffectHost.h).
    const CEffectWorld world(*this);
    if (!world) {
      return;
    }

    SParticleBuffer* const submitBuffer = world.ParticleBuffer();
    if (submitBuffer == nullptr) {
      return;
    }

    submitBuffer->mParticles.push_back(particle);
  }

  IEffect* CEffectManagerImpl::CreateBeam(
    const RBeamBlueprint* const beamBlueprint,
    const int armyIndex
  )
  {
    CEfxBeam* const effect = new (std::nothrow) CEfxBeam(this, beamBlueprint, armyIndex);
    if (effect == nullptr) {
      return nullptr;
    }

    // Blend mode and every beam parameter are seeded by the blueprint ctor above.
    (void)LinkActiveEffect(this, mActiveEffects, effect);

    // Plan WP9.1: recorded once the effect exists and is attached.
    EFFECT_Op(
      EEffectOp::CreateBeam, {.effect = effect, .army = armyIndex, .blueprint = EffectOpBlueprint(beamBlueprint)}
    );

    return effect;
  }

  IEffect* CEffectManagerImpl::CreateBeam(
    const SCreateBeamParams& params
  )
  {
    // The create-params ctor applies every beam render parameter (endpoints,
    // colour, length, thickness, UV shift, repeat rate, LOD cutoff, texture, and
    // blend mode) and runs Reset(); constructing through the default ctor here
    // would silently drop all of them.
    CEfxBeam* const effect = new (std::nothrow) CEfxBeam(this, params);
    if (effect == nullptr) {
      return nullptr;
    }

    if (params.mAttachEntity != nullptr) {
      if (params.mAttachBoneIndex == -1) {
        effect->SetEntity(params.mAttachEntity);
      } else {
        effect->SetBone(params.mAttachEntity, params.mAttachBoneIndex);
      }
    }

    (void)LinkActiveEffect(this, mActiveEffects, effect);
    EFFECT_Op(EEffectOp::CreateBeam, {.effect = effect, .beam = &params}); // plan WP9.1
    return effect;
  }

  IEffect* CEffectManagerImpl::CreateBeamEntityToEntity(
    Entity* const sourceEntity,
    const int sourceBoneIndex,
    Entity* const targetEntity,
    const int targetBoneIndex,
    const RBeamBlueprint* const beamBlueprint,
    const int armyIndex
  )
  {
    CEfxBeam* const effect = new (std::nothrow) CEfxBeam(this, beamBlueprint, armyIndex);
    if (effect == nullptr) {
      return nullptr;
    }

    // Blend mode and every beam parameter are seeded by the blueprint ctor above.
    (void)LinkActiveEffect(this, mActiveEffects, effect);

    const VTransform sourceTransform = sourceEntity->GetBoneWorldTransform(sourceBoneIndex);
    const float sourceLane[3] = {sourceTransform.pos_.x, sourceTransform.pos_.y, sourceTransform.pos_.z};

    const VTransform targetTransform = targetEntity->GetBoneWorldTransform(targetBoneIndex);
    const float targetLane[3] = {targetTransform.pos_.x, targetTransform.pos_.y, targetTransform.pos_.z};

    effect->SetNParam(0, sourceLane, 3);
    effect->SetNParam(3, targetLane, 3);

    // Plan WP9.1: recorded once the effect exists and is attached.
    EFFECT_Op(
      EEffectOp::CreateBeamEntityToEntity,
      {.effect = effect,
       .entity = EffectOpEntity(sourceEntity),
       .bone = sourceBoneIndex,
       .entity2 = EffectOpEntity(targetEntity),
       .bone2 = targetBoneIndex,
       .army = armyIndex,
       .blueprint = EffectOpBlueprint(beamBlueprint)}
    );

    return effect;
  }

  IEffect* CEffectManagerImpl::AttachBeamEntityToEntity(
    Entity* const sourceEntity,
    const int sourceBoneIndex,
    Entity* const targetEntity,
    const int targetBoneIndex,
    const RBeamBlueprint* const beamBlueprint,
    const int armyIndex
  )
  {
    CEfxBeam* const effect = new (std::nothrow) CEfxBeam(this, beamBlueprint, armyIndex);
    if (effect == nullptr) {
      return nullptr;
    }

    // Blend mode and every beam parameter are seeded by the blueprint ctor above.
    (void)LinkActiveEffect(this, mActiveEffects, effect);

    effect->AttachEntityToEntity(sourceEntity, sourceBoneIndex, targetEntity, targetBoneIndex);

    // Plan WP9.1: recorded once the effect exists and is attached.
    EFFECT_Op(
      EEffectOp::AttachBeamEntityToEntity,
      {.effect = effect,
       .entity = EffectOpEntity(sourceEntity),
       .bone = sourceBoneIndex,
       .entity2 = EffectOpEntity(targetEntity),
       .bone2 = targetBoneIndex,
       .army = armyIndex,
       .blueprint = EffectOpBlueprint(beamBlueprint)}
    );

    return effect;
  }
} // namespace moho

namespace moho
{
  void CEffectManagerImpl::MemberConstruct(
    scfa::ReadArchive& archive,
    const int,
    const scfa::RRef&,
    scfa::SerConstructResult& result
  )
  {
    Sim* sim = nullptr;
    const scfa::RRef owner{};
    archive.ReadPointer(&sim, &owner);
    result.SetUnowned(scfa::MakeRRef(new CEffectManagerImpl(sim)), 0u);
  }

  void CEffectManagerImpl::MemberSaveConstructArgs(
    scfa::WriteArchive& archive,
    const int,
    const scfa::RRef&,
    scfa::SerSaveConstructArgsResult& result
  )
  {
    archive.WritePointer(GetSim(), scfa::TrackedPointerState::Unowned, scfa::RRef{});
    result.SetUnowned(0u);
  }

  struct CEffectManagerImplConstruct : scfa::SerConstructHelper<CEffectManagerImpl>
  {};

  struct CEffectManagerImplSaveConstruct : scfa::SerSaveConstructHelper<CEffectManagerImpl>
  {};
} // namespace moho

namespace
{
  moho::CEffectManagerImplConstruct gCEffectManagerImplConstruct;

  moho::CEffectManagerImplSaveConstruct gCEffectManagerImplSaveConstruct;
} // namespace
