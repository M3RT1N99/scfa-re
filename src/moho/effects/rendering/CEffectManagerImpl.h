// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
#pragma once

#include <cstddef>

#include "moho/containers/TDatList.h"
#include "moho/effects/rendering/IEffectManager.h"

namespace scfa
{
  class ReadArchive;
  class RRef;
  class SerConstructResult;
  class SerSaveConstructArgsResult;
  class WriteArchive;
} // namespace scfa

namespace moho
{
  class CEffectSteps;
  /**
   * Added in our engine implementation (plan WPR.35): whether effects only run out their lifetime. A program that draws
   * nothing turns this on before any effect exists: emitters build no curves and spawn no particles.
   */
  void EFFECT_SetLifetimeOnly(bool lifetimeOnly) noexcept;
  [[nodiscard]] bool EFFECT_LifetimeOnly() noexcept;

  struct REffectBlueprint;

  /// The graphics levels (`graphics_Fidelity`) an effect of `blueprint` is drawn at, a bit for each; all without one.
  [[nodiscard]] std::uint8_t EFFECT_Fidelities(const REffectBlueprint* blueprint) noexcept;
  /**
   * Whether the current graphics level is one of `fidelities`. Changed in our engine implementation: an effect the
   * level leaves out lives and ends as it does at every other level and only isn't drawn, where the shipped game
   * destroyed it as it was made. FAF's sim Lua holds effects in weak tables (TrashBag), and the first free place there
   * decides where the next entry goes, so effects that only some players have are a desync.
   */
  [[nodiscard]] bool EFFECT_DrawnAt(std::uint8_t fidelities) noexcept;

  class CEffectManagerImpl : public IEffectManager
  {
  public:
    /**
     * Saves this object's members.
     */
    void MemberSerialize(scfa::WriteArchive* archive) const;

    /**
     * Loads this object's members.
     */
    void MemberDeserialize(scfa::ReadArchive* archive);

    static scfa::RType* sType;

    [[nodiscard]]
    static scfa::RType* StaticGetClass();

  public:
    /**
     * Initializes one effect-manager implementation object by binding the
     * owning `Sim` lane and self-linking both intrusive effect lists.
     */
    explicit CEffectManagerImpl(Sim* sim);

    /**
     * Reads the owning `Sim` and builds a new `CEffectManagerImpl` for an archive load and hands it back unowned; its
     * members are loaded over it afterwards. Inlined into `SerConstructHelper<CEffectManagerImpl>::Construct`.
     */
    static void MemberConstruct(
      scfa::ReadArchive& archive,
      int version,
      const scfa::RRef& ownerRef,
      scfa::SerConstructResult& result
    );

    /**
     * Saves `GetSim()` unowned for `MemberConstruct` to read back.
     */
    void MemberSaveConstructArgs(
      scfa::WriteArchive& archive,
      int version,
      const scfa::RRef& ownerRef,
      scfa::SerSaveConstructArgsResult& result
    );

    ~CEffectManagerImpl() override;

    [[nodiscard]]
    Sim* GetSim() const override;

    /**
     * Spawns one emitter-style effect at one world-space position and links it
     * into the active manager list.
     */
    IEffect* CreateEmitter(moho::math::Vector3<float> position, const char* blueprintName, int armyIndex) override;

    /**
     * Spawns one emitter-style effect attached to an entity bone and links it
     * into the active manager list.
     */
    IEffect* CreateAttachedEmitter(Entity* entity, int boneIndex, const char* blueprintName, int armyIndex) override;

    /**
     * Spawns one emitter-style effect at one entity bone world transform and
     * links it into the active manager list.
     */
    IEffect* CreateEmitterAtBone(Entity* entity, int boneIndex, const char* blueprintName, int armyIndex) override;

    /**
     * Spawns one emitter-style effect at one entity world position and links it
     * into the active manager list.
     */
    IEffect* CreateEmitterAtEntity(Entity* entity, const char* blueprintName, int armyIndex) override;

    /**
     * Spawns one emitter-style effect attached to one entity root and links it
     * into the active manager list.
     */
    IEffect* CreateEmitterOnEntity(Entity* entity, const char* blueprintName, int armyIndex) override;

    /**
     * Spawns one trail-style effect attached to an entity bone and links it
     * into the active manager list.
     */
    IEffect* CreateTrail(Entity* entity, int boneIndex, const char* blueprintName, int armyIndex) override;

    /**
     * Moves one effect instance from its current manager list to the pending-destroy list.
     */
    void DestroyEffect(IEffect* effect) override;

    /**
     * Runs per-frame update for all active effect objects.
     */
    void Tick() override;

    /**
     * Added in our engine implementation (`sim_ParallelEffects`): `Tick`'s walk with the effects' `OnTick`s on sim
     * workers, in chunks of consecutive effects.
     */
    [[nodiscard]] bool TickParallel();

    /// Added in our engine implementation (sim_EffectSteps, 64-bit): Tick over the dense step
    /// records (EffectSteps.h).
    void TickSteps(CEffectSteps& steps);

    /**
     * Deletes and removes all effects that were queued for destruction.
     */
    void PurgeDestroyedEffects() override;

    /**
     * Builds one light-particle payload, binds the primary and ramp particle textures,
     * and appends the payload into the sim particle submit buffer when a ramp texture is present.
     */
    void CreateLightParticle(
      moho::math::Vector3<float> position,
      const fa::string& texturePrimary,
      const fa::string& textureSecondary,
      float size,
      float lifetime,
      int armyIndex
    ) override;

    /**
     * Spawns one beam effect from blueprint + army lane and links it into the
     * active manager list.
     */
    IEffect* CreateBeam(const RBeamBlueprint* beamBlueprint, int armyIndex) override;

    /**
     * Spawns one beam effect from packed create params and links it into the
     * active manager list.
     */
    IEffect* CreateBeam(const SCreateBeamParams& params) override;

    /**
     * Spawns one beam effect, writes source/target world-point params from two
     * entity bones, and links it into the active manager list.
     */
    IEffect* CreateBeamEntityToEntity(
      Entity* sourceEntity,
      int sourceBoneIndex,
      Entity* targetEntity,
      int targetBoneIndex,
      const RBeamBlueprint* beamBlueprint,
      int armyIndex
    ) override;

    /**
     * Spawns one beam effect attached to source and target entity-bone lanes
     * and links it into the active manager list.
     */
    IEffect* AttachBeamEntityToEntity(
      Entity* sourceEntity,
      int sourceBoneIndex,
      Entity* targetEntity,
      int targetBoneIndex,
      const RBeamBlueprint* beamBlueprint,
      int armyIndex
    ) override;

  public:
    Sim* mSim;
    TDatList<IEffect, void> mActiveEffects;
    TDatList<IEffect, void> mDestroyedEffects;
  };

  struct SParticleBuffer;

  /// Added in our engine implementation: the effect tick on sim workers, and the fewest active
  /// effects it is used for.
  extern bool sim_ParallelEffects;
  extern int sim_ParallelEffectsMin;

  /**
   * Added in our engine implementation (`sim_ParallelEffects`): the particle buffer of the effect-tick chunk this
   * thread is running, or null outside one. `Sim::GetParticleBuffer` returns it when set.
   */
  [[nodiscard]] SParticleBuffer* EffectTickChunkParticleBuffer() noexcept;

  /**
   * Added in our engine implementation (`sim_ParallelEffects`): true while this thread ticks a chunk of effects on a
   * sim worker.
   */
  [[nodiscard]] bool EffectTickOnWorker() noexcept;
} // namespace moho
