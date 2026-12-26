// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "moho/core/PartSlab.h"
#include "moho/lua/CScrLuaBinderFwd.h"

#include <cstddef>
#include <cstdint>
#include <list>
#include <string>
#include <string_view>

#include <memory>
#include "scfa/core/containers/DList.h"
#include "scfa/core/containers/FastVector.h"
#include "scfa/core/containers/Rect2.h"
#include "scfa/core/containers/String.h"
#include "IUnit.h"
#include "UnitAttributes.h"
#include "legacy/containers/Map.h"
#include "legacy/containers/String.h"
#include "lua/LuaObject.h"
#include "moho/ai/CAiSiloBuildImpl.h"
#include "moho/command/CmdDefs.h"
#include "moho/ai/IAiFormationDB.h"
#include "moho/containers/TDatList.h"
#include "moho/entity/Entity.h"
#include "moho/entity/EntityCategoryReflection.h"
#include "moho/lua/CScrLuaObjectFactory.h"
#include "moho/misc/WeakPtr.h"
#include "moho/math/Vector3.h"

namespace moho
{
  struct SSyncWalkResult;
  enum EUnitState : std::int32_t;
  struct CEconRequest;
  struct SEconValue;
  class CEconStorage;
  class CIntel;
  struct RUnitBlueprint;
  struct SUnitConstructionParams;
  class ReconBlip;
  class StatItem;
  class UserUnit;
  class VTransform;
  struct SExtraUnitData;
  template <class T>
  class Stats;
} // namespace moho
namespace moho
{
  class CUnitCommand;
  class CUnitCommandQueue;
  class CUnitAssistMoveTask;
  class CUnitMotion;
  class CAniActor;
  class CFormationInstance;
  class IFormationInstance;
  class Unit;
  template <class T>
  class EntitySetTemplate;
  class IAiBuilder;
  class IAiNavigator;
  class IAiSteering;
  class IAiTransport;
} // namespace moho

namespace scfa
{
  class ReadArchive;
  class WriteArchive;
  class RRef;
  class RType;
  class SerConstructResult;
} // namespace scfa

namespace moho
{
  /**
   * Returns true when `unit` cannot place its footprint at `worldPosition`
   * due to map bounds or occupancy-cap fit checks.
   */
  [[nodiscard]] bool UnitWontFitAt(const moho::math::Vector3f& worldPosition, const Unit* unit);

  /**
   * Returns true when the grid reports `unit` blocked at the footprint-origin
   * cell for `worldPosition`, under the supplied occupancy mode.
   */
  [[nodiscard]] bool UnitIsBlockedAt(const moho::math::Vector3f& worldPosition, Unit* unit, int mode);

  /** The engine's collision "mass" proxy for a unit: blueprint average density folded over the bounding-box volume. */
  [[nodiscard]] float BlueprintCollisionMass(const RUnitBlueprint& blueprint) noexcept;

  /**
   * The footprint-flag gate the collision resolver applies before handing a separation impulse to `pushed`: the
   * receiving unit either carries no footprint flags at all, or it and `against` both ignore structures.
   */
  [[nodiscard]] bool CollisionImpulseAllowed(const Unit& pushed, const Unit& against) noexcept;

  /**
   * True when `mover` can shove `obstacle` out of its way instead of having to path around it: the obstacle is mobile,
   * not pinned, eligible to receive a separation impulse.
   */
  [[nodiscard]] bool UnitCanShoveAside(const Unit& mover, const Unit& obstacle) noexcept;

  /**
   * FAF divergence switch.
   *
   * The two orderings disagree, and the disagreement is worst for exactly the
   * unit the mass rule favours most: a commander treats its own T1 screen as a
   * wall and detours around it, while each T1 treats the commander as passable
   * and walks into it.
   */
  inline constexpr bool kBumpThroughSpamEnabled = false;

  /**
   * How many times an obstacle's collision mass `mover` must exceed before the
   * planner stops treating it as a wall.
   *
   * 1.0 would mean "any advantage at all counts", which would make near-peers
   * flicker between avoiding and charging each other as blueprint masses drift.
   * The margin keeps peers - two T2 tanks, two commanders - avoiding one
   * another exactly as they do today, while a commander walks through T1/T2
   * spam it can trivially displace.
   *
   * Compiled in rather than exposed as a con-var on purpose: the simulation is
   * lockstep, so every client must evaluate this identically.
   */
  inline constexpr float kBumpThroughMassRatio = 2.0f;

  /**
   * Returns cached `Unit` metatable object from Lua object-factory storage.
   */
  LuaPlus::LuaObject* func_GetUnitFactory(LuaPlus::LuaObject* object, LuaPlus::LuaState* state);

  /**
   * Packed pair emitted by Unit::GetExtraData during sync-filter serialization.
   */
  struct SExtraUnitDataPair
  {
    // For an attacker unit, one pair per weapon: `key` is that weapon's
    // `UnitWeapon::mBone` and `value` is its target entity's id, or
    // `EEntityIdSentinel::Invalid` when it has none. For a transport carrying a
    // teleport beacon, a single pair of `{-1, beacon id}`. See
    // `Unit::GetExtraData`, which is what fills these.
    std::int32_t key;
    std::int32_t value;
  };

  /**
   * Sync-filter extra data record owned by Sim::AdvanceBeat scratch vector.
   */
  struct SExtraUnitData
  {
    /**
     * Inline-storage pair vector.
     */
    scfa::core::FastVectorN<SExtraUnitDataPair, 1> pairs;
    EntId unitEntityId;
  };

  /**
   * Reflected as moho::SInfoCache. `Unit::IsHigherPriorityThan` reads the
   * formation-layer pointer, the weak owner link and the formation ordering
   * word; `SInfoCacheSerializer::Serialize` writes the bool, the two floats and
   * the cached vector.
   */
  struct SInfoCache
  {
    /**
     * Saves this object's members.
     */
    void MemberSerialize(scfa::WriteArchive* archive, int version, const scfa::RRef& ownerRef) const;

    /**
     * Loads this object's members.
     */
    void MemberDeserialize(scfa::ReadArchive* archive, int version, const scfa::RRef& ownerRef);

    // `SInfoCacheSerializer::Init`; see
    // `moho/unit/core/SInfoCacheReflection.cpp`.
    static scfa::RType* sType;

    CFormationInstance* mFormationLayer;
    WeakPtr<Unit> mFormationLeadRef;
    float mFormationTopSpeed;
    float mFormationDistanceMetric;
    std::int32_t mFormationPriorityOrder;
    bool mHasFormationSpeedData;
    moho::math::Vector3f mFormationHeadingHint;
  };

  /**
   * Reflection type in RTTI: moho::SSTIUnitConstantData Size evidence:
   * - SSTIUnitConstantDataTypeInfo::Init sets sizeof(type)=16.
   */
  struct SSTIUnitConstantData
  {
    /**
     * Initializes one unit constant-data payload and seeds a default
     * `Stats<StatItem>` shared root.
     */
    SSTIUnitConstantData();

    /// Added in our engine implementation: holds the given fields and allocates no stats root,
    /// for saving and loading another type's copy of them.
    SSTIUnitConstantData(std::uint8_t buildStateTag, std::shared_ptr<Stats<StatItem>> statsRoot, std::uint8_t fake);

    /**
     * Loads build-state tag, stats root shared-pointer lane, and fake flag from
     * archive payload.
     */
    void MemberDeserialize(scfa::ReadArchive* archive, int version);

    /**
     * Saves build-state tag, stats root shared-pointer lane, and fake flag to
     * archive payload.
     */
    void MemberSerialize(scfa::WriteArchive* archive, int version) const;

    static scfa::RType* sType;

    std::uint8_t mBuildStateTag;
    std::shared_ptr<Stats<StatItem>> mStatsRoot;
    std::uint8_t mFake;
  };

  struct SSTIUnitEconomyPair
  {
    float ENERGY;
    float MASS;
  };

  struct UnitWeaponInfo
  {
    /**
     * Initializes category-set lanes to inline empty state and seeds default
     * layer/radius/UI range-id values.
     */
    UnitWeaponInfo();

    /**
     * Releases UI range-id strings and restores both category bitset lanes to
     * inline storage ownership.
     */
    ~UnitWeaponInfo();

    /**
     * Copy-constructs one `UnitWeaponInfo` from `other`: clones both `EntityCategorySet` lanes (mUniverse +
     * mFirstWordIndex header + fastvector words), copies scalar layer/radius lanes.
     */
    UnitWeaponInfo(const UnitWeaponInfo& other);

    /**
     * Copy-assigns one already-constructed `UnitWeaponInfo`: both category lanes are updated header-first and their
     * word lists copy-assigned in place, scalars are plain stores.
     */
    UnitWeaponInfo& operator=(const UnitWeaponInfo& other);

    /**
     * Loads weapon category masks, layer/radius lanes, and UI visual-id strings
     * from one archive payload.
     */
    void MemberDeserialize(scfa::ReadArchive* archive);

    /**
     * Saves weapon category masks, layer/radius lanes, and UI visual-id strings
     * into one archive payload.
     */
    void MemberSerialize(scfa::WriteArchive* archive) const;

    EntityCategorySet mCat1;
    EntityCategorySet mCat2;
    ELayer mLayer;
    float mMinRadius;
    float mMaxRadius;
    float mEffectiveRadius;
    fa::string mUIMinRangeVisualId;
    fa::string mUIMaxRangeVisualId;
  };

  /**
   * Constructs/preregisters RTTI metadata for `UnitWeaponInfo`.
   */
  [[nodiscard]] scfa::RType* preregister_UnitWeaponInfoTypeInfo();

  /**
   * Reflected as moho::SSTIUnitVariableData.
   */
  struct SSTIUnitVariableData
  {
    /// Added in our engine implementation: asks for a payload whose plain fields are left for
    /// the caller to write.
    struct SUnfilled
    {};
    explicit SSTIUnitVariableData(SUnfilled);

    /**
     * Initializes one unit variable-data payload to default sim-sync values.
     */
    SSTIUnitVariableData();

    /**
     * Releases dynamic sync lanes (string/shared refs/inline vectors) and
     * resets inline storage ownership.
     */
    ~SSTIUnitVariableData();

    SSTIUnitVariableData(const SSTIUnitVariableData& other);
    SSTIUnitVariableData& operator=(const SSTIUnitVariableData& other);

    /**
     * Copies one unit variable-data payload, including intrusive/shared
     * ownership lanes and command/build queue snapshots.
     */
    SSTIUnitVariableData& AssignFrom(const SSTIUnitVariableData& other);

    /**
     * Added in our engine implementation: the members `AssignFrom` copies that may allocate (custom name, command and
     * build-queue snapshots, weapon infos, restriction-category words), in `AssignFrom`'s order.
     */
    void AssignHeapMembersFrom(const SSTIUnitVariableData& other);

    /**
     * Added in our engine implementation: every other member `AssignFrom` copies: plain fields and the two pose
     * handles.
     */
    void AssignInlineMembersFrom(const SSTIUnitVariableData& other);

    /**
     * Deserializes the reflected unit variable-data payload (creator id, econ/silo counts, custom name, econ pairs,
     * focus/guard/target ids, shared animation poses, weapon-info vector, unit attributes, and script/state flags).
     */
    void MemberDeserialize(scfa::ReadArchive* archive);

    /**
     * Write mirror of `MemberDeserialize`: stores the reflected unit variable-data payload (creator id, econ/silo
     * counts, custom name, econ pairs, focus/guard/target ids, shared animation poses, weapon-info vector, unit.
     */
    void MemberSerialize(scfa::WriteArchive* archive);

    // Changed in our engine implementation: states and flags first.
    fa::string mCustomName;
    std::uint64_t mUnitStates;
    std::uint32_t mScriptbits;
    bool mDidRefresh;
    bool mOverchargePaused;
    EntId mCreator;
    std::int32_t mCreationTick;
    bool mAutoMode;
    bool mAutoSurfaceMode;
    bool mIsBusy;
    float mFuelRatio;
    float mShieldRatio;
    std::int32_t mStunTicks; // whoever starts a stun on a sim unit calls AI_WakeSteering after it
    bool mIsPaused;
    bool mIsValidTarget;
    bool mRepeatQueue;
    std::int32_t mJobType;   // EJobType storage lane
    std::int32_t mFireState; // EFireState storage lane
    float mWorkProgress;
    std::int32_t mTacticalSiloBuildCount;
    std::int32_t mNukeSiloBuildCount;
    std::int32_t mTacticalSiloStorageCount;
    std::int32_t mNukeSiloStorageCount;
    std::int32_t mTacticalSiloMaxStorageCount;
    std::int32_t mNukeSiloMaxStorageCount;
    /// Id of the entity that takes this unit's selection over when it dies, or
    /// the `0xF0000000` sentinel when there is none. `~UserUnit` (reading this
    /// field) is its only known consumer: it resolves the id,
    /// adds that entity to the current selection and hands it this unit's
    /// selection-set names. Points the opposite way from `mCreator`.
    EntId mSelectionInheritorId;
    SSTIUnitEconomyPair mProduced;
    SSTIUnitEconomyPair mResourcesSpent;
    SSTIUnitEconomyPair mMaintainenceCost;
    // Changed in our engine implementation: both pose handles ahead of the three ids,
    // so in a unit they share a cache line the step reads anyway; the sync step read the next line for mSharedPose
    // alone (field x phase 109-mfp).
    std::shared_ptr<CAniPose> mPriorSharedPose;
    std::shared_ptr<CAniPose> mSharedPose;
    EntId mFocusUnit;
    EntId mGuardedUnit;
    EntId mTargetBlip;
    // Inline storage for eight commands.
    scfa::fastvector_n<CmdId, 8> mCommands;
    scfa::fastvector_n<CmdId, 8> mBuildQueue;
    scfa::fastvector_n<UnitWeaponInfo, 1> mWeaponInfo;
    UnitAttributes mAttributes;
  };

  /**
   * One replicated unit-variable update record, queued onto
   * `SSyncData::mUnitUpdates` by the `Unit` / `ReconBlip` overrides of
   * `SyncInterface` and drained by `CWldSession::DoBeat`, which hands the
   * payload and the recon flags to `UserUnit::UpdateUnitData`. It lives here
   * rather than in SimDriver.h because it embeds a whole `SSTIUnitVariableData`
   * by value.
   */
  struct SUnitVariableUpdateEntry
  {
    SUnitVariableUpdateEntry() = default;

    /// Added in our engine implementation (`sim_SyncBuildOnce`): the record of `entityId`
    /// with a copy of `data`.
    SUnitVariableUpdateEntry(
      const EntId entityId,
      const SSTIUnitVariableData& data
    )
      : mEntityId(entityId)
      , mVariableData(data)
    {}

    /// Added in our engine implementation (`sim_SyncBuildOnce`): the record of `entityId` whose
    /// payload is written later.
    SUnitVariableUpdateEntry(
      const EntId entityId,
      const SSTIUnitVariableData::SUnfilled unfilled
    )
      : mEntityId(entityId)
      , mVariableData(unfilled)
    {}

    EntId mEntityId = 0;
    SSTIUnitVariableData mVariableData{};
    std::int32_t mReconFlags = 0;
  };

#if SCFA_ARCH_64BIT
  /**
   * Added in our engine implementation (sim_SyncUnitDelta, 64-bit): the members of `SSTIUnitVariableData`
   * that a unit's record carries when the rest has not changed since its last whole record. The rest
   * (custom name, command and build-queue snapshots, weapon infos, attributes, silo counts, creator, focus,
   * guarded and target ids) changes only through the paths that clear `Unit::mSyncColdSent`. Applied over
   * the client's copy, it leaves the same bytes a whole record would; `mDidRefresh` is false, as no queue
   * snapshot was rebuilt.
   */
  struct SSTIUnitHotData
  {
    std::uint64_t mUnitStates = 0;
    std::uint32_t mScriptbits = 0;
    std::int32_t mCreationTick = 0;
    float mFuelRatio = 0.0f;
    float mShieldRatio = 0.0f;
    std::int32_t mStunTicks = 0;
    std::int32_t mJobType = 0;
    std::int32_t mFireState = 0;
    float mWorkProgress = 0.0f;
    EntId mSelectionInheritorId = 0;
    SSTIUnitEconomyPair mProduced{};
    SSTIUnitEconomyPair mResourcesSpent{};
    SSTIUnitEconomyPair mMaintainenceCost{};
    bool mAutoMode = false;
    bool mAutoSurfaceMode = false;
    bool mIsBusy = false;
    bool mIsPaused = false;
    bool mIsValidTarget = false;
    bool mRepeatQueue = false;
    bool mOverchargePaused = false;
    std::shared_ptr<CAniPose> mPriorSharedPose;
    std::shared_ptr<CAniPose> mSharedPose;

    void CaptureFrom(const SSTIUnitVariableData& data);
    void ApplyTo(SSTIUnitVariableData& data) const;
  };

  /// Added in our engine implementation (sim_SyncUnitDelta, 64-bit): one record of
  /// `SSyncData::mUnitHotUpdates`.
  struct SUnitHotUpdateEntry
  {
    EntId mEntityId = 0;
    std::int32_t mReconFlags = 0;
    SSTIUnitHotData mData;
  };

  /// Added in our engine implementation (sim_SyncUnitDelta): a unit whose large sync members are unchanged
  /// since its last whole record sends `SUnitHotUpdateEntry` instead. Tools that read packets turn it off
  /// with BlockSyncUnitDelta.
  extern bool sim_SyncUnitDelta;
  /// Added in our engine implementation: logs every hot record whose unsent members differ from the
  /// unit's last whole record.
  extern bool sim_SyncUnitDeltaCheck;
  /// Added in our engine implementation (sim_QueueHint): the unit's queue hint byte decides whether its queues
  /// are read (Unit.cpp).
  extern bool sim_QueueHint;
  /// Added in our engine implementation (sim_PoseLaneMirror): units keep a copy of their actor's
  /// pose-lane flag (Unit.cpp).
  extern bool sim_PoseLaneMirror;
  /// For packet readers other than the game's own session (headless tools, the dedicated server).
  void BlockSyncUnitDelta() noexcept;
  [[nodiscard]] bool SyncUnitDeltaBlocked() noexcept;
#endif
  /**
   * Constructs/preregisters RTTI metadata for `SSTIUnitVariableData`.
   */
  [[nodiscard]] scfa::RType* preregister_SSTIUnitVariableDataTypeInfo();

#if defined(__clang__)
#pragma clang diagnostic push
#if __has_warning("-Wunnecessary-virtual-specifier")
#pragma clang diagnostic ignored "-Wunnecessary-virtual-specifier"
#endif
#endif
  // `final` was added in our engine implementation: nothing derives from it, and calls through a
  // `Unit*` need no vtable.
  class Unit final : public IUnit, public Entity, public InstanceCounter<Unit>
  {
#if SCFA_ARCH_64BIT
  public:
    /// Added in our engine implementation (`sim_UnitParts`): the block behind every unit that its
    /// parts are placed in.
    static constexpr std::size_t kPartBytes = 4096u;
    /// Added in our engine implementation (`sim_UnitLineAlign`, 64-bit): units start on a cache line, and their
    /// part block starts on the first line after the unit. Read once, at the first unit allocation, so every unit
    /// is freed the way it was allocated.
    static constexpr std::size_t kLineBytes = 64u;
    [[nodiscard]] static bool LineAligned() noexcept;
    [[nodiscard]] static std::size_t PartOffset() noexcept
    {
      return LineAligned() ? (sizeof(Unit) + kLineBytes - 1u) & ~(kLineBytes - 1u)
                           : (sizeof(Unit) + 15u) & ~std::size_t{15u};
    }
    /// Bytes of one unit with its part block (`size` is `sizeof(Unit)`).
    [[nodiscard]] static std::size_t BlockBytes(
      const std::size_t size
    ) noexcept
    {
      return LineAligned() ? PartOffset() + kPartBytes : size + kPartBytes;
    }
    /// Added in our engine implementation (`sim_UnitParts`): where the next part goes in that block (null: none).
    /// Parts made after the constructor for this unit (weapons, AI parts, bone manipulators) open it with
    /// `SUnitPartScope`.
    char* mPartNext = nullptr;
    [[nodiscard]] char* PartEnd() noexcept
    {
      return reinterpret_cast<char*>(this) + BlockBytes(sizeof(Unit));
    }
    static void* operator new(
      const std::size_t size
    )
    {
      if (LineAligned()) {
        return ::operator new(BlockBytes(size), std::align_val_t{kLineBytes});
      }
      return Entity::operator new(size + kPartBytes);
    }
    static void* operator new(
      const std::size_t size,
      const std::nothrow_t tag
    ) noexcept
    {
      if (LineAligned()) {
        return ::operator new(BlockBytes(size), std::align_val_t{kLineBytes}, tag);
      }
      return Entity::operator new(size + kPartBytes, tag);
    }
    static void operator delete(
      void* const block,
      const std::size_t size
    ) noexcept
    {
      if (LineAligned()) {
        ::operator delete(block, BlockBytes(size), std::align_val_t{kLineBytes});
        return;
      }
      Entity::operator delete(block, size + kPartBytes);
    }
#endif
  public:
    /**
     * A unit carries two `WeakObject`s (one through `IUnit`, one through
     * `Entity`'s `CScriptObject`); weak references to it use `IUnit`'s,
     * so `WeakPtr<Unit>` goes through that base and shares its chain with
     * `WeakPtr<IUnit>`.
     */
    using WeakBase = IUnit;

    /**
     * Returns cached reflection descriptor for `Unit`.
     */
    [[nodiscard]] static scfa::RType* StaticGetClass();

    /**
     * Returns cached reflection descriptor for `Unit`.
     */
    [[nodiscard]] scfa::RType* GetClass() const override;

    /**
     * Packs `{this, GetClass()}` as a reflection reference handle.
     */
    [[nodiscard]] scfa::RRef GetDerivedObjectRef() override;

    /**
     * Releases unit-owned AI, command, guard, economy, occupancy, recon, and
     * weak-link runtime lanes before base/member teardown.
     */
    ~Unit() override;

  private:
    /**
     * Private deserialization-construct constructor. Zero-initializes every
     * runtime lane on `sim`; invoked only by Unit::MemberConstruct.
     */
    explicit Unit(Sim* sim);

    /**
     * Private gameplay constructor - the one `Sim::CreateUnit` uses, and the only way a unit is built outside a
     * savegame load.
     */
    explicit Unit(const SUnitConstructionParams& params);

    friend class Sim;
    // CUnitCommand::CreateFerryBeacon constructs its beacon with this same
    // private constructor - `operator new` followed by a direct call,
    // not through Sim::CreateUnit.
    friend class CUnitCommand;
    // CUnitUpgradeTask does the same for the upgraded unit, bypassing
    // Sim::CreateUnit's unit-cap gate.
    friend class CUnitUpgradeTask;

  public:
    /**
     * Deserializes construct-time owner lanes and returns a newly constructed
     * `Unit` via `SerConstructResult`.
     */
    static void MemberConstruct(
      scfa::ReadArchive& archive,
      int version,
      const scfa::RRef& ownerRef,
      scfa::SerConstructResult& result
    );

    /**
     * Deserializes runtime `Unit` state lanes for the given archive version.
     */
    void MemberDeserialize(scfa::ReadArchive* archive, int version);

    /**
     * Serializes runtime `Unit` state lanes for the given archive version.
     */
    void MemberSerialize(scfa::WriteArchive* archive, int version);

    /**
     * Reads tracked owned economy-event pointers until a null terminator and
     * re-links each loaded event node into this unit's economy-event list.
     */
    void SerEconomyEvents(scfa::ReadArchive& archive, int version);

    /**
     * Serializes unit-owned economy-event pointer lanes as tracked owned
     * pointers, then writes a null terminator pointer lane.
     */
    void SerEconomyEvents(scfa::WriteArchive& archive, int version) const;

    /**
     * Returns this unit pointer through the const RTTI/downcast lane.
     */
    Unit const* IsUnit() const override;

    /**
     * Returns this unit pointer through the mutable RTTI/downcast lane.
     */
    Unit* IsUnit() override;

    UserUnit const* IsUserUnit() const override;

    UserUnit* IsUserUnit() override;

    EntId GetEntityId() const override;

    moho::math::Vector3f const& GetPosition() const override;

    VTransform const& GetTransform() const override;

    RUnitBlueprint const* GetBlueprint() const override;

    LuaPlus::LuaObject GetLuaObject() override;

    float CalcTransportLoadFactor() const override;

    bool IsDead() const override
    {
      return mVarDat.mIsDead != 0;
    }

    bool DestroyQueued() const override
    {
      return DestroyQueuedFlag != 0;
    }

    bool IsMobile() const override;

    bool IsBeingBuilt() const override
    {
      return mVarDat.mIsBeingBuilt != 0;
    }

    /**
     * Returns display uniform scale from the unit blueprint lane.
     */
    float GetUniformScale() const override;

    /**
     * Returns motion velocity when a unit-motion lane is active on non-air layers; otherwise computes per-tick position
     * delta scaled by `mVelocityScale`.
     */
    moho::math::Vector3f GetVelocity() const override;

    /**
     * Forwards unit health adjustments to the shared `Entity` health mutation
     * path.
     */
    void AdjustHealth(Entity* instigator, float delta) override;

    /**
     * Applies unit death gating and teardown, notifies adjacency/transport and
     * script lanes, then updates army/platoon kill-value statistics.
     */
    void Kill(Entity* instigator, scfa::StrArg reason, float excessDamageRatio) override;

    /**
     * Dispatches unit destruction-side adjacency/transport cleanup and then
     * forwards to the base entity destroy-dispatch path.
     */
    void OnDestroy() override;

    /**
     * Samples terrain type under this unit's footprint-centered cell, updates `CurrentTerrainType`, and dispatches
     * terrain-change script data when it changes.
     */
    void UpdateTerrainType(const moho::math::Vector3f& position);

    /**
     * Recomputes base entity visibility lanes, then keeps unit visibility
     * enabled only for the focused army or when no army is focused.
     */
    void UpdateVisibility() override;

    /**
     * Updates the collision transform and relinks the grid using a temporary box expanded to include the blueprint
     * skirt. Refreshes the entity's bounds from its actual collision primitive.
     */
    void UpdateCollision() override;

    /**
     * Forwards to `Entity::AttachTo`, then (for mobile units) notifies unit motion and sets the attached-state bit;
     * finally invalidates transport load-factor cache.
     */
    bool AttachTo(const SEntAttachInfo& attachInfo) override;

    /**
     * Forwards to `Entity::DetachFrom`, then (for mobile units) notifies unit motion and clears the attached-state bit;
     * finally invalidates transport load-factor cache and unlinks the transport weak-pointer chain.
     */
    bool DetachFrom(Entity* parent, bool skipBallistic) override;

    /**
     * Predicts short-horizon XZ movement by iteratively rotating current
     * velocity with impulse-derived roll and integrating over `precision*10`.
     */
    moho::math::Vector3f* PredictAheadBomb(moho::math::Vector3f* out, float precision) const;

    /**
     * Scales current velocity by ten ticks and solves one ballistic drop-point
     * lane against the target position using sim gravity.
     */
    moho::math::Vector3f* CalcBombDrop(moho::math::Vector3f* out, const moho::math::Vector3f& targetPosition) const;

    /**
     * Loads armor-type multipliers from Lua armor definitions and seeds
     * `ArmorMultipliers` with parsed `<damageType multiplier>` lanes.
     */
    void InitializeArmor();

    /**
     * Looks up one armor multiplier by damage-type token and returns scaled
     * damage when a matching lane exists.
     */
    [[nodiscard]] float ProcessArmorOnDamage(float amount, fa::string damageType) const;

    /**
     * Returns this unit's armor multiplier for one damage type, or 1.0 when
     * the type has no entry - i.e. an unlisted damage type is unmodified.
     */
    [[nodiscard]] float GetArmorMult(const fa::string& damageType) const;

    /**
     * Advances (or reverses) construction by one fraction step and scales health to match. Reaching fully-built clears
     * the being-built flag, fires OnStopBeingBuilt, books the unit into the army's stats, and.
     */
    float Materialize(float delta) override;

    /**
     * Gathers nearby non-mobile same-army same-layer structures and appends
     * those whose skirt rectangles overlap `unit`.
     */
    static EntitySetTemplate<Unit>* CollectAllOverlapping(EntitySetTemplate<Unit>* outSet, Unit* unit);

    /**
     * Scans same-army REBUILDER units for guard commands matching this structure blueprint/position and queues one
     * rebuild entry on the first matching builder.
     */
    void LookForStructureRebuilder();

    bool IsNavigatorIdle() const override;

    /**
     * Returns true when either movement navigation is active or builder state
     * reports busy.
     */
    [[nodiscard]] bool IsBusy() const;

    /**
     * Estimates whether assisting `task->mUnit` should switch to pickup by
     * comparing this unit's goal ETA against assisted-unit interception ETA.
     */
    [[nodiscard]] bool NeedsPickup(const CUnitAssistMoveTask* task) const;

    /**
     * Returns true when the command queue has no valid front command.
     */
    [[nodiscard]] bool IsIdleState() const;

    /**
     * When this air unit needs refuel/repair (fuel below the NeedRefuel sim-var threshold, or max/health ratio above
     * the NeedRepair threshold) and is not its own formation lead.
     */
    [[nodiscard]] Unit* FindPlatform();

    /**
     * Recomputes navigator "speed-through-goal" mode from current command
     * queue state, formation-lead ownership, and escort-specific air rules.
     */
    void UpdateSpeedThroughStatus();

    /**
     * Warps unit movement transform, updates layer/elevation lanes, and refreshes
     * post-warp terrain type classification.
     */
    void Warp(const VTransform& transform) override;

    /**
     * Republishes the parts of `VarDat()` that only change on demand, then chains into `Entity::Sync`. The expensive
     * half runs only while `NeedSyncGameData` is set.
     */
    void Sync(SSyncData* syncData) override;

    /**
     * Added in our engine implementation: the part of `Sync` before `Entity::Sync`. It writes only this unit's own sync
     * block and `NeedSyncGameData`.
     */
    void RefreshSyncBlock(
      std::shared_ptr<CAniPose>* releasedPose = nullptr,
      std::shared_ptr<CAniPose>* releasedPriorPose = nullptr
    );

    /**
     * Queues one `SCreateUnitParams` packet into `SSyncData::mNewUnits` and marks
     * this entity interface as created.
     */
    void CreateInterface(SSyncData* syncData) override;

    /**
     * Refreshes the per-sim command / build-queue CmdId snapshots when their source queues are dirty, then queues a
     * `{ id_, mUnitVarDat }` record onto `SSyncData::mUnitUpdates` with the recon-flag word set to 28.
     */
    void SyncInterface(SSyncData* syncData) override;

    /// Added in our engine implementation (`sim_ParallelSyncWalk`, on a sim worker): what `Sync` does after
    /// `RefreshSyncBlock` up to queueing the records, for a unit whose `Sync` touches nothing but itself.
    void PrepareSyncWalk(SSyncWalkResult& result);

    bool IsUnitState(EUnitState) const override;

    UnitAttributes& GetAttributes() override;

    UnitAttributes const& GetAttributes() const override;

    StatItem*
    GetStat(scfa::StrArg, std::basic_string<char, std::char_traits<char>, std::allocator<char>> const&) override;

    StatItem* GetStat(scfa::StrArg, float const&) override;

    StatItem* GetStat(scfa::StrArg, int const&) override;

    StatItem* GetStat(scfa::StrArg) override;

    /**
     * Stores the auto-mode flag and dispatches the matching script callback.
     */
    virtual void SetAutoMode(bool);

    /**
     * Stores the auto-surface-mode flag.
     */
    virtual void SetAutoSurfaceMode(bool);

    /**
     * Returns the current auto-mode flag.
     */
    virtual bool IsAutoMode() const;

    /**
     * Returns the current auto-surface-mode flag.
     */
    virtual bool IsAutoSurfaceMode() const;

    /**
     * Copies a caller-provided name into the unit custom-name lane.
     */
    virtual void SetCustomName(std::basic_string<char, std::char_traits<char>, std::allocator<char>>);

    /**
     * Returns the current custom name string from unit runtime variable data.
     */
    virtual std::basic_string<char, std::char_traits<char>, std::allocator<char>> GetCustomName() const;

  public:
    /**
     * Releases AI/command sidecar objects and clears the kill-cleanup latch.
     */
    void KillCleanup();

    /**
     * Appends unit-side sync extra-data records into the provided output buffer.
     */
    void GetExtraData(SExtraUnitData* out) const;

    /**
     * Decrements the non-negative captor reference count at `CaptorCount`, clamped at zero. Called by
     * `CUnitCaptureTask::DoCallback` when one capture task releases its claim on this unit.
     */
    std::int32_t DecrementCapturers();

    /**
     * Rebinds this unit's focus-entity weak reference, fires the `OnAssignedFocusEntity` Lua script when the
     * new target is a live (non-sentinel) entity, and marks the unit dirty for sync replication.
     */
    void SetFocusEntity(Entity* focusEntity);

    /**
     * Rebinds this unit's target-blip weak-reference lane and marks unit sync
     * state dirty.
     */
    void SetTargetBlipEntity(Entity* blipEntity);

    /**
     * Updates paused state when pause toggling is allowed by command/toggle
     * caps, emits OnPaused/OnUnpaused callbacks, and marks sync game-data dirty.
     */
    void SetPaused(bool paused);

    /**
     * Sets repeat-queue mode, marks the dirty-sync lane, and emits
     * OnStartRepeatQueue/OnStopRepeatQueue callbacks.
     */
    void SetRepeatQueue(bool enabled);

    /**
     * Projects this unit position to XZ and resolves world-space skirt bounds
     * through the owning unit blueprint.
     */
    [[nodiscard]] scfa::Rect2f GetSkirtRect() const;

    /**
     * Returns `max(GetFootprint().mSizeX, GetFootprint().mSizeZ)`.
     */
    [[nodiscard]] int GetMaxFootprintSize() const;

    /**
     * Compares this unit's footprint-aligned grid anchor against one candidate
     * world position using the same half-footprint cell projection.
     */
    [[nodiscard]] bool IsAtPosition(const moho::math::Vector3f& position) const;

    /**
     * Forwards one recoil impulse to active unit motion when present.
     */
    void AddRecoilImpulse(const moho::math::Vector3f& impulse);

    /**
     * Forwards one world impulse into active unit motion as
     * `CUnitMotion::AddImpulse(impulse, false)` when motion exists.
     */
    void AddImpulse(const moho::math::Vector3f& impulse);

    /**
     * Applies one local-space impulse into the active motion lane: air units forward to physics-body local impulse,
     * non-air units route through `CUnitMotion::AddImpulse(..., false)`.
     */
    void AddLocalImpulse(const moho::math::Vector3f& localImpulse, const moho::math::Vector3f& localPoint);

    /**
     * Rebuilds unit upkeep request lanes for active/inactive economy
     * consumption and dispatches matching Lua script callbacks.
     */
    void SetConsumptionActive(bool isActive);

    /**
     * Writes one production-active flag lane and dispatches matching
     * `OnProductionActive` / `OnProductionInActive` script callbacks.
     */
    void SetProductionActive(bool isActive);

    /**
     * Resolves this unit's `AIDebug_<UniqueName>` stat path and clears it from
     * owning army stats.
     */
    void ShowAIDebugInfo(bool isEnabled);

    /**
     * Evaluates raised-platform quad height at `samplePoint` and returns one
     * additional local occupancy offset used by motion ground-snap paths.
     */
    [[nodiscard]] float DistanceToOccupiedRect(const moho::math::Vector3f* samplePoint);

    /**
     * Toggles a script bit and dispatches OnScriptBitSet/OnScriptBitClear.
     */
    void ToggleScriptBit(int bitIndex);

    /**
     * Updates fire-state storage and marks the dirty-sync lane for replication.
     */
    void SetFireState(std::int32_t fireState);

    /**
     * Picks a random index in `Blueprint->AI.TargetBones`; writes `-1` when
     * the list is empty. Returns true on all paths.
     */
    bool PickTargetPoint(std::int32_t& outTargetPoint) const;

    /**
     * Picks one target-bone index above current water elevation, or falls back
     * to unit centerline elevation when no target-bone lanes are present.
     */
    bool PickTargetPointAboveWater(std::int32_t& outTargetPoint) const;

    /**
     * Picks one target-bone index below current water elevation, or falls back
     * to unit centerline elevation when no target-bone lanes are present.
     */
    bool PickTargetPointBelowWater(std::int32_t& outTargetPoint) const;

    /**
     * Resolves one target-bone index to world position, clamping index lanes to blueprint target-bone bounds and
     * falling back to root bone when the requested lane is negative.
     */
    [[nodiscard]] moho::math::Vector3f GetTargetPoint(std::int32_t targetPoint) const;

    /**
     * Resolves one unit bone world transform from animation-pose composite
     * lanes, with fallback to unit transform + center-height anchor for `-1`.
     */
    [[nodiscard]] VTransform GetBoneWorldTransform(int boneIndex) const override;

    /**
     * Resolves one unit bone local transform from animation pose composite
     * lanes, with `-1` fallback to blueprint center-height anchor.
     */
    [[nodiscard]] VTransform GetBoneLocalTransform(int boneIndex) const override;

    /**
     * Forwards to `Entity::SetMesh` with the provided mesh id/blueprint and always-true placeholder fallback. When
     * `rebuildAniActor` is set.
     */
    void SetMesh(const RResId& meshResId, RMeshBlueprint* meshBlueprint, bool rebuildAniActor) override;

    /**
     * Copies prior/current shared animation poses into variable-data lanes and
     * mirrors them into `AniActor::{mPose,mPriorPose}`.
     */
    void SetPoses(const std::shared_ptr<CAniPose>& priorSharedPose, const std::shared_ptr<CAniPose>& sharedPose);

    /**
     * Tests whether `blueprint` is present in this unit's effective build
     * category set after army and per-unit build restrictions are applied.
     */
    [[nodiscard]]
    bool CanBuild(const RUnitBlueprint* blueprint) const;

    /**
     * Checks whether this unit's army economy can start a build lane given
     * requested energy/mass startup costs.
     */
    [[nodiscard]]
    bool CanStartBuilding(float energyCost, float massCost) const;

    /**
     * Resolves `GuardedUnitRef` intrusive weak-link slot to a `Unit*`.
     */
    [[nodiscard]]
    Unit* GetGuardedUnit() const;

    /**
     * Rebuilds `mBlipsInRange`: computes an effective scan radius from the unit's guard-scan blueprint value and its
     * attacker's max weapon range, gathers enemy units in range (respecting the army no-rush radius).
     */
    void UpdateBlipsInRange();

    /**
     * Returns the cached in-range blip list, refreshing it via `UpdateBlipsInRange()` first when it is at least
     * `maxAgeTicks` ticks stale (current sim tick minus `mBlipLastUpdateTick`).
     */
    [[nodiscard]]
    scfa::core::FastVectorN<WeakPtr<Entity>, 20>& GetBlipsInRange(unsigned int maxAgeTicks);

    /**
     * Rebinds guarded-unit weak-link ownership, updates guarded-by lane membership, clears stale guard-formation
     * ownership, and marks sync-dirty runtime state.
     */
    void SetGuardedUnit(Unit* guarded);

    /**
     * Resolves `FocusEntityRef` intrusive weak-link slot to an `Entity*`.
     */
    [[nodiscard]]
    Entity* GetFocusEntity() const;

    /**
     * Resolves `TransportedByRef` and returns the parent transport unit when
     * it is alive and flagged as an air-staging platform.
     */
    [[nodiscard]]
    Unit* GetStagingPlatform() const;

    /**
     * Resolves `TransportedByRef` intrusive weak-link slot to a `Unit*`.
     */
    [[nodiscard]]
    Unit* GetTransportedBy() const;

    /**
     * Resolves the `AssignedTransportRef` intrusive weak-link slot to a `Unit*` for ferry-task lookups.
     * Returns null when the slot is empty or holds the weak-pointer sentinel.
     */
    [[nodiscard]]
    Unit* GetFerryUnit() const;

    /**
     * Returns ferry-beacon unit ownership from the current head command when
     * the command lane carries a valid beacon weak reference.
     */
    [[nodiscard]]
    Unit* GetTransportFerryBeacon() const;

    /**
     * Resolves `CreatorRef` intrusive weak-link slot to a `Unit*`.
     */
    [[nodiscard]]
    Unit* GetCreator() const;

    /**
     * Returns true when this unit skirt rectangle overlaps `other` using the
     * original 1.0f edge-contact tolerance checks.
     */
    [[nodiscard]]
    bool OverlapsWith(Unit* other) const;

    /**
     * Refreshes formation-cache lanes and recomputes cached top speed for this
     * mobile unit.
     */
    void UpdateInfoCache();

    /**
     * Resolves one unit movement vector from formation runtime lanes, with
     * air-leader fallback to leader forward heading when applicable.
     */
    [[nodiscard]]
    moho::math::Vector3f GetFormationVector() const;

    /**
     * Resolves active formation ownership either from guarded-unit formation
     * lane or from the current command queue head command.
     */
    [[nodiscard]]
    IFormationInstance* GetFormation() const;

    /**
     * Returns true when both units are not attacking and share the same
     * non-null formation-layer pointer in `SInfoCache`.
     */
    [[nodiscard]]
    bool IsSameFormationLayerWith(const Unit* other) const;

    /**
     * Compares steering/collision priority against `other` using unit state,
     * formation metadata, footprint size, and forward-alignment tie-breakers.
     */
    [[nodiscard]]
    bool IsHigherPriorityThan(const Unit* other) const;

    /**
     * Frees previous unit occupancy reservation, stores `ogridRect`, and marks
     * the O-grid occupation bit-array region as occupied.
     */
    void ReserveOgridRect(const scfa::Rect2i& ogridRect);

    /**
     * Coerces one world-space move destination into the nearest valid move
     * cell for this unit, honoring occupancy/pathability and skirt exclusion.
     */
    [[nodiscard]]
    bool PrepareMove(int moveFlags, moho::math::Vector3f* inOutPos, scfa::Rect2f* skirtRect, bool useWholeMap);

    /**
     * Added in our engine implementation (flow-field pathing): `PrepareMove`'s spot search for a builder, from the
     * outside in.
     */
    [[nodiscard]]
    bool PrepareMoveWithinReach(
      moho::math::Vector3f* inOutPos,
      const scfa::Rect2f& skirtRect,
      float reach,
      bool useWholeMap
    );

    /**
     * Added in our engine implementation (`EScfaSimFix::BuildFromReach`): whether this unit can stand with its corner
     * in `cell`, by the checks of `PrepareMove`, and walk from there to (`toX`, `toZ`) as far as the ground goes: no
     * cliff or shore between. What stands on the ground doesn't count.
     */
    [[nodiscard]]
    bool CanBuildFromCell(const SOCellPos& cell, float toX, float toZ, bool useWholeMap);

    /**
     * Scans perimeter candidate cells around `target` using this unit footprint, filters by occupancy/pathability
     * checks, and writes nearest valid melee destination into `inOutCell`.
     */
    [[nodiscard]]
    bool HasMeleeSpaceAroundSmallTarget(Unit* target, SOCellPos* inOutCell);

    /**
     * Scans a collision-bounds search window around `target`, applies shell collision probes plus occupancy/pathability
     * checks, and writes nearest valid melee destination into `inOutCell`.
     */
    [[nodiscard]]
    bool HasMeleeSpaceAroundLargeTarget(Unit* target, SOCellPos* inOutCell, int targetSize);

    /**
     * Clears this unit's current O-grid occupation reservation rectangle and
     * unmarks the occupied bit-array region when a non-empty reservation exists.
     */
    void FreeOgridRect();

    /**
     * Temporarily clears this unit's own reservation marks, tests whether
     * `ogridRect` intersects occupied cells, then restores prior reservation.
     */
    [[nodiscard]]
    bool CanReserveOgridRect(const scfa::Rect2i& ogridRect);

    /**
     * Applies blueprint occupy-rect lanes (or footprint fallback rect) into
     * O-grid terrain/water occupancy masks and dirties path clusters.
     */
    void ExecuteOccupyGround();

    /**
     * Mirrors `ExecuteOccupyGround` by clearing the footprint occupancy lane
     * from the O-grid and resetting the unit's occupied-ground flag.
     */
    void ReleaseOccupyGround();

  public:
    [[nodiscard]] bool NeedsKillCleanup() const noexcept;
    void ClearBeatResourceAccumulators() noexcept;
    [[nodiscard]] CIntel* GetIntelManager() noexcept;
    [[nodiscard]] CIntel const* GetIntelManager() const noexcept;
    [[nodiscard]] SSTIUnitVariableData& VarDat() noexcept;
    [[nodiscard]] SSTIUnitVariableData const& VarDat() const noexcept;

    /**
     * Replaces `mExtraStorage` with `newStorage`. If a prior storage lane was owned, rolls back its max-storage
     * contribution (`CEconStorage::Chng(-1)`) when it still has an owning economy, then deletes it.
     */
    void SetExtraStorage(CEconStorage* newStorage);

    /**
     * Per-tick economy step invoked from `MotionTick`. Consumes this unit's request lane (throttling its own production
     * by the consumption fulfillment ratio when it is not a natural producer), then - while alive.
     */
    void HandleResourceManagement();

    /**
     * When this unit has no guard formation yet but has guarded units and a blueprint-defined guard-formation script.
     */
    void UpdateGuardFormation();

    /**
     * Primary vtable slot 20 (Entity subobject). Per-tick motion driver: refreshes animation manipulators, updates the
     * guard formation and resource-management economy step.
     */
    int MotionTick() override;

  public:
    // Changed in our engine implementation: the members every tick reads, side by side.
    CUnitCommandQueue* CommandQueue;
    CAiSiloBuildImpl* AiSiloBuild;
    CEconStorage* mExtraStorage;
    CEconRequest* mConsumptionData;
    CAniActor* AniActor;
    CUnitMotion* UnitMotion;
    IAiBuilder* AiBuilder;
    IFormationInstance* GuardFormation;
    bool ConsumptionActive;
    bool ProductionActive;
#if SCFA_ARCH_64BIT
    /// Added in our engine implementation (sim_PoseLaneMirror): `AniActor->mPoseInBinaryLane`, kept beside
    /// `AniActor` (padding before ResourceConsumed) so the sync and the recon refresh decide whether to hold client
    /// pose handles without reading the actor. Only a new actor, SetPoses and a load change the actor's value (a
    /// pose update copies the pose it replaces), and each of them calls NotePoseLane.
    bool mPoseInBinaryLane = false;
    /// Added in our engine implementation (sim_QueueHint), in the same padding: bit 1, the command queue may need a
    /// sync refresh; bit 2, the factory queue may be dirty; bit 4, the command queue may hold commands. Every write
    /// of the queue's refresh flag (which follows every change of its commands) sets bit 1 and sets bit 4 exactly as
    /// the queue then is; every write of the factory flag sets bit 2; the sync clears bits 1 and 2 once it has seen
    /// both flags clear. Bit 8 (sim_EconomyEventHint): the economy-event list may hold events; every link of an event
    /// sets it, the motion tick clears it when it finds the list empty. A new unit and a load start with all four
    /// set.
    std::uint8_t mQueueHint = 15u;
#endif
    float ResourceConsumed;
    bool mIsNotPod;
    bool mIsEngineer;
    bool mIsNaval;
    bool mIsAir;
    bool mUsesGridBasedMotion;
    bool mIsMelee;
    bool NeedSyncGameData;
    bool mNeedsKillCleanup;
#if SCFA_ARCH_64BIT
    /// Added in our engine implementation (sim_UnitFlagLists): this unit is in Sim::mBeatAccumulated (it added
    /// to mProduced or mResourcesSpent since the last start of a tick). Kept beside the flags above (resource
    /// management and the sync read it every tick), in what was padding before mCreationTick.
    bool mInBeatAccumulated = false;
    /// Added in our engine implementation (sim_SyncUnitDelta): 1 once a whole record of this unit went out and
    /// its large sync members have not been reachable for writing since. Cleared by the non-const GetAttributes,
    /// the custom name, the sync-block refresh, queue snapshot rebuilds and interface creation.
    std::uint8_t mSyncColdSent = 0;
#endif
    std::int32_t mCreationTick;
    SSTIUnitVariableData mUnitVarDat;
    WeakPtr<Entity> FocusEntityRef;
    WeakPtr<Unit> GuardedUnitRef;
    EntitySetTemplate<Unit> GuardedByList;
    class CAiAttackerImpl* AiAttacker;
    scfa::DList<CEconomyEvent> mEconomyEventListHead;
    // The formation cache in one line: every mobile unit's PreMotion reads and writes it, and the two plain
    // pointers that sat before the event list fill the rest of that line.
    SInfoCache mInfoCache;
    IAiNavigator* AiNavigator;
    IAiSteering* AiSteering;
    scfa::core::FastVectorN<WeakPtr<Entity>, 20> mBlipsInRange;

    SSTIUnitConstantData mConstDat;
    /**
     * The replicated variable-data block, copied whole into every
     * `SSyncData::mUnitUpdates` record by `SyncInterface`. It used to be spelled
     * out here field by field with x86-sized padding, and `VarDat()` recast the
     * first bytes as the struct -- which only lines up on x86. Its members keep
     * the struct's names; the ones the sim writes directly:
     * - `mIsBusy`: attached to something
     *  - `mProduced` / `mResourcesSpent`: the per-beat economy accumulators
     *    `Sim::AdvanceBeat` clears for living units;
     *  - `mMaintainenceCost`: the per-tick rate the economy events, silo build
     *    and repair lanes publish;
     *  - `mSelectionInheritorId`: the unit an upgrade hands its selection to.
     */
    WeakPtr<Unit> CreatorRef;
    WeakPtr<Unit> TransportedByRef;
    WeakPtr<Unit> AssignedTransportRef;
    WeakPtr<Entity> TargetBlipEntityRef;
    moho::math::Vector3f GuardedPos;
    /// The units guarding this one: an `EntitySetTemplate<Unit>` (the serializer's type), kept
    /// in entity-id order by the set's `Add` / `Remove`.
    // Tested in Sim::AdvanceBeat, cleared by Unit::KillCleanup
    std::int32_t PriorityBoost;
    class IAiCommandDispatchImpl* AiCommandDispatch;
    IAiTransport* AiTransport;
    bool FootprintDown;
    float TransportLoadFactor;
    /**
     * Per-unit damage-type armor multiplier lookup (modeled here as `fa::map`,
     * the project's MSVC8-ABI-exact `std::map` reimplementation).
     */
    fa::map<fa::string, float> ArmorMultipliers;
    std::uint8_t CurrentTerrainType;
    bool mDebugAIStates;
    scfa::Rect2i mReservedOgridRect; // serialized as one Rect2i
    /**
     * Initializes the `mBlipsInRange` small-buffer vector to its inline
     * storage window and leaves the lane empty for range updates.
     */
    std::int32_t mBlipLastUpdateTick;
    // Returned by Unit::GetReconBlipList.
    scfa::core::FastVectorN<ReconBlip*, 2> mReconBlips;
    std::int32_t CaptorCount;
#if SCFA_ARCH_64BIT
  public:
    /// Added in our engine implementation (sim_PoseLaneMirror): copies `AniActor->mPoseInBinaryLane`
    /// (false without an actor).
    void NotePoseLane() noexcept;
    /// `POSE_HoldClientHandles(*AniActor)` (AniActor not null) from the unit's own copy of the actor's lane flag.
    [[nodiscard]] bool HoldsClientPoseHandles() const noexcept;
    /// Added in our engine implementation (sim_QueueHint): the command queue wrote its refresh flag; `hasCommands`
    /// is what it holds now.
    void NoteQueueChanged(bool hasCommands) noexcept;
    /// Added in our engine implementation (sim_EconomyEventHint, 64-bit): an event was linked into
    /// mEconomyEventListHead.
    void NoteEconomyEvent() noexcept
    {
#if SCFA_ARCH_64BIT
      std::atomic_ref<std::uint8_t>(mQueueHint).fetch_or(8u, std::memory_order_relaxed);
#endif
    }
    /// Added in our engine implementation (sim_QueueHint): the factory queue
    /// wrote its dirty flag.
    void NoteFactoryQueueDirty() noexcept;
    /// Added in our engine implementation (sim_QueueHint): false only when the command queue
    /// is known to be empty.
    [[nodiscard]] bool QueueMayHaveCommands() const noexcept;
    /// Added in our engine implementation (sim_QueueHint): the command or factory queue
    /// needs a sync refresh.
    [[nodiscard]] bool QueueNeedsSyncRefresh() const noexcept;
    /// Added in our engine implementation (sim_QueueHint): the sync has handled
    /// both queues' flags.
    void ClearQueueSyncHint() noexcept;
    void NoteSyncColdChanged() noexcept
    {
      mSyncColdSent = 0;
    }

  private:
#endif

  public:
    /// Added in our engine implementation (sim_UnitFlagLists): call after adding to mProduced or mResourcesSpent; the
    /// next tick then clears this unit's accumulators instead of walking every unit to clear them.
    void NoteBeatAccumulated() noexcept;
    /// Added in our engine implementation (sim_UnitFlagLists): call after setting mNeedsKillCleanup; the next
    /// kill-cleanup pass then visits this unit's id instead of walking every unit for the flag.
    void NoteKillCleanup() noexcept;
  };

#if defined(__clang__)
#pragma clang diagnostic pop
#endif

  using UnitTransportDetachAllUnits_LuaFuncDef = ::moho::CScrLuaBinder;

  using UnitGetUnitId_LuaFuncDef = ::moho::CScrLuaBinder;

  using UnitSetCreator_LuaFuncDef = ::moho::CScrLuaBinder;

  using UnitGetCargo_LuaFuncDef = ::moho::CScrLuaBinder;

  using UnitAlterArmor_LuaFuncDef = ::moho::CScrLuaBinder;

  using UnitGetArmorMult_LuaFuncDef = ::moho::CScrLuaBinder;

  using UnitClearFocusEntity_LuaFuncDef = ::moho::CScrLuaBinder;

  using UnitSetFocusEntity_LuaFuncDef = ::moho::CScrLuaBinder;

  using UnitGetFocusUnit_LuaFuncDef = ::moho::CScrLuaBinder;

  using UnitGetWeapon_LuaFuncDef = ::moho::CScrLuaBinder;

  /**
   * Loads `/lua/armordefinition.lua`, resolves the row that matches
   * `armorTypeName`, and returns all `<damageType multiplier>` string lanes.
   */
  [[nodiscard]] fa::list<fa::string> ARMOR_GetArmorDefinations(LuaPlus::LuaState* state, scfa::StrArg armorTypeName);

  /**
   * Unwraps raw Lua callback context and forwards to `cfunc_UnitGetUnitIdL`.
   */
  int cfunc_UnitGetUnitId(lua_State* luaContext);

  /**
   * Publishes the `Unit:GetUnitId()` Lua binder definition.
   */
  CScrLuaInitForm* func_UnitGetUnitId_LuaFuncDef();

  /**
   * Returns this unit's blueprint-id token string.
   */
  int cfunc_UnitGetUnitIdL(LuaPlus::LuaState* state);

  /**
   * Unwraps raw Lua callback context and forwards to `cfunc_UnitSetCreatorL`.
   */
  int cfunc_UnitSetCreator(lua_State* luaContext);

  /**
   * Publishes the `Unit:SetCreator(creator)` Lua binder definition.
   */
  CScrLuaInitForm* func_UnitSetCreator_LuaFuncDef();

  /**
   * Writes arg #2 into arg #1 unit creator weak lane and marks sync dirty.
   */
  int cfunc_UnitSetCreatorL(LuaPlus::LuaState* state);

  /**
   * Unwraps raw Lua callback context and forwards to `cfunc_UnitAlterArmorL`.
   */
  int cfunc_UnitAlterArmor(lua_State* luaContext);

  /**
   * Publishes the `Unit:AlterArmor(damageTypeName, multiplier)` Lua binder
   * definition.
   */
  CScrLuaInitForm* func_UnitAlterArmor_LuaFuncDef();

  /**
   * Writes or creates one damage-type armor multiplier entry in this unit's
   * runtime armor map.
   */
  int cfunc_UnitAlterArmorL(LuaPlus::LuaState* state);

  /**
   * Unwraps raw Lua callback context and forwards to `cfunc_NotifyUpgradeL`.
   */
  int cfunc_NotifyUpgrade(lua_State* luaContext);

  /**
   * Global `NotifyUpgrade(from,to)` worker: transfers unit state from the source
   * unit to the destination unit during an upgrade.
   */
  int cfunc_NotifyUpgradeL(LuaPlus::LuaState* state);

  /**
   * Unwraps raw Lua callback context and forwards to `cfunc_CreateUnit2L`.
   */
  int cfunc_CreateUnit2(lua_State* luaContext);

  /**
   * Global `CreateUnit2(blueprint, army, layer, x, z, heading)` worker: resolves the blueprint + owning army, builds a
   * construction payload at (x,0,z) with a heading yaw, spawns the unit via the sim, and returns its script object.
   */
  int cfunc_CreateUnit2L(LuaPlus::LuaState* state);

  /**
   * Unwraps raw Lua callback context and forwards to `cfunc_CreateUnitL`.
   */
  int cfunc_CreateUnit(lua_State* luaContext);

  /**
   * Global `CreateUnit(blueprint, army, tx, ty, tz, qx, qy, qz, qw, [layer])` worker: resolves the blueprint + owning
   * army, spawns the unit at an explicit position and orientation quaternion (with an optional movement layer).
   */
  int cfunc_CreateUnitL(LuaPlus::LuaState* state);

  /**
   * Unwraps raw Lua callback context and forwards to `cfunc_CreateUnitHPRL`.
   */
  int cfunc_CreateUnitHPR(lua_State* luaContext);

  /**
   * Global `CreateUnitHPR(blueprint, army, x, y, z, pitch, yaw, roll)` worker: resolves the blueprint + owning army,
   * converts the heading/pitch/roll Euler angles into an orientation quaternion, spawns the unit at (x, y, z).
   */
  int cfunc_CreateUnitHPRL(LuaPlus::LuaState* state);

  /**
   * Unwraps raw Lua callback context and forwards to
   * `cfunc_UnitGetArmorMultL`.
   */
  int cfunc_UnitGetArmorMult(lua_State* luaContext);

  /**
   * Publishes the `Unit:GetArmorMult(damageTypeName)` Lua binder definition.
   */
  CScrLuaInitForm* func_UnitGetArmorMult_LuaFuncDef();

  /**
   * Returns this unit's damage-type armor multiplier, defaulting to `1.0` when
   * the armor map has no matching entry.
   */
  int cfunc_UnitGetArmorMultL(LuaPlus::LuaState* state);

  /**
   * Unwraps raw Lua callback context and forwards to
   * `cfunc_UnitClearFocusEntityL`.
   */
  int cfunc_UnitClearFocusEntity(lua_State* luaContext);

  /**
   * Publishes the `Unit:ClearFocusEntity(self)` Lua binder definition.
   */
  CScrLuaInitForm* func_UnitClearFocusEntity_LuaFuncDef();

  /**
   * Clears the focused-entity weak lane and marks focus state as assigned for
   * script-side follow-up.
   */
  int cfunc_UnitClearFocusEntityL(LuaPlus::LuaState* state);

  /**
   * Unwraps raw Lua callback context and forwards to
   * `cfunc_UnitSetFocusEntityL`.
   */
  int cfunc_UnitSetFocusEntity(lua_State* luaContext);

  /**
   * Publishes the `Unit:SetFocusEntity(self, focus)` Lua binder definition.
   */
  CScrLuaInitForm* func_UnitSetFocusEntity_LuaFuncDef();

  /**
   * Resolves optional focus entity from Lua arg #2, writes it into unit focus
   * weak lane, dispatches `OnAssignedFocusEntity`, and marks focus assigned.
   */
  int cfunc_UnitSetFocusEntityL(LuaPlus::LuaState* state);

  /**
   * Unwraps raw Lua callback context and forwards to
   * `cfunc_UnitGetFocusUnitL`.
   */
  int cfunc_UnitGetFocusUnit(lua_State* luaContext);

  /**
   * Publishes the `Unit:GetFocusUnit(self)` Lua binder definition.
   */
  CScrLuaInitForm* func_UnitGetFocusUnit_LuaFuncDef();

  /**
   * Returns focused unit Lua object when the current focused entity resolves to
   * one unit; otherwise returns `nil`.
   */
  int cfunc_UnitGetFocusUnitL(LuaPlus::LuaState* state);

  using UnitGetWeaponCount_LuaFuncDef = ::moho::CScrLuaBinder;

  /**
   * Unwraps raw Lua callback context and forwards to `cfunc_UnitGetWeaponL`.
   */
  int cfunc_UnitGetWeapon(lua_State* luaContext);

  /**
   * Publishes the `Unit:GetWeapon(self,index)` Lua binder definition.
   */
  CScrLuaInitForm* func_UnitGetWeapon_LuaFuncDef();

  /**
   * Returns one unit weapon Lua object for arg #2 index (1-based), or nil
   * when no weapon object is available at that lane.
   */
  int cfunc_UnitGetWeaponL(LuaPlus::LuaState* state);

  /**
   * Unwraps raw Lua callback context and forwards to `cfunc_UnitGetWeaponCountL`.
   */
  int cfunc_UnitGetWeaponCount(lua_State* luaContext);

  /**
   * Publishes the `Unit:GetWeaponCount(self)` Lua binder definition.
   */
  CScrLuaInitForm* func_UnitGetWeaponCount_LuaFuncDef();

  /**
   * Returns the attacker-side runtime weapon count for this unit.
   */
  int cfunc_UnitGetWeaponCountL(LuaPlus::LuaState* state);

  using UnitGetTargetEntity_LuaFuncDef = ::moho::CScrLuaBinder;

  /**
   * Unwraps raw Lua callback context and forwards to
   * `cfunc_UnitGetTargetEntityL`.
   */
  int cfunc_UnitGetTargetEntity(lua_State* luaContext);

  /**
   * Publishes the `Unit:GetTargetEntity(self)` Lua binder definition.
   */
  CScrLuaInitForm* func_UnitGetTargetEntity_LuaFuncDef();

  /**
   * Returns the current desired target entity Lua object from the unit attacker
   * manager, or `nil` when no desired target is available.
   */
  int cfunc_UnitGetTargetEntityL(LuaPlus::LuaState* state);

  using UnitGetHealth_LuaFuncDef = ::moho::CScrLuaBinder;

  /**
   * Unwraps raw Lua callback context and forwards to `cfunc_UnitGetHealthL`.
   */
  int cfunc_UnitGetHealth(lua_State* luaContext);

  /**
   * Publishes the `Unit:GetHealth(self)` Lua binder definition.
   */
  CScrLuaInitForm* func_UnitGetHealth_LuaFuncDef();

  /**
   * Returns this unit's current health scalar.
   */
  int cfunc_UnitGetHealthL(LuaPlus::LuaState* state);

  using UnitGetAttacker_LuaFuncDef = ::moho::CScrLuaBinder;

  /**
   * Unwraps raw Lua callback context and forwards to `cfunc_UnitGetAttackerL`.
   */
  int cfunc_UnitGetAttacker(lua_State* luaContext);

  /**
   * Publishes the `Unit:GetAttacker()` Lua binder definition.
   */
  CScrLuaInitForm* func_UnitGetAttacker_LuaFuncDef();

  /**
   * Returns this unit's tactical attacker manager object, or nil when absent.
   */
  int cfunc_UnitGetAttackerL(LuaPlus::LuaState* state);

  using UnitEnableManipulators_LuaFuncDef = ::moho::CScrLuaBinder;

  using UnitKillManipulator_LuaFuncDef = ::moho::CScrLuaBinder;

  using UnitKillManipulators_LuaFuncDef = ::moho::CScrLuaBinder;

  /**
   * Unwraps raw Lua callback context and forwards to
   * `cfunc_UnitKillManipulatorL`.
   */
  int cfunc_UnitKillManipulator(lua_State* luaContext);

  /**
   * Publishes the `Unit:KillManipulator(manipulator)` Lua binder definition.
   */
  CScrLuaInitForm* func_UnitKillManipulator_LuaFuncDef();

  /**
   * Resolves `(unit, manipulator)` from Lua and destroys that exact
   * manipulator when linked on the unit actor.
   */
  int cfunc_UnitKillManipulatorL(LuaPlus::LuaState* state);

  /**
   * Unwraps raw Lua callback context and forwards to
   * `cfunc_UnitKillManipulatorsL`.
   */
  int cfunc_UnitKillManipulators(lua_State* luaContext);

  /**
   * Publishes the `Unit:KillManipulators([boneName|boneIndex])` Lua binder
   * definition.
   */
  CScrLuaInitForm* func_UnitKillManipulators_LuaFuncDef();

  /**
   * Kills each unit manipulator that matches arg #2 by bone index (`number`) or
   * bone name wildcard (`string`).
   */
  int cfunc_UnitKillManipulatorsL(LuaPlus::LuaState* state);

  using UnitScaleGetBuiltEmitter_LuaFuncDef = ::moho::CScrLuaBinder;

  /**
   * Unwraps raw Lua callback context and forwards to
   * `cfunc_UnitScaleGetBuiltEmitterL`.
   */
  int cfunc_UnitScaleGetBuiltEmitter(lua_State* luaContext);

  /**
   * Publishes the `Unit:ScaleGetBuiltEmitter(self, emitter)` Lua binder
   * definition.
   */
  CScrLuaInitForm* func_UnitScaleGetBuiltEmitter_LuaFuncDef();

  /**
   * Reads one unit footprint and writes scale curves into emitter lanes
   * `(10, 4, 3)`.
   */
  int cfunc_UnitScaleGetBuiltEmitterL(LuaPlus::LuaState* state);

  using UnitSetStrategicUnderlay_LuaFuncDef = ::moho::CScrLuaBinder;

  /**
   * Unwraps raw Lua callback context and forwards to
   * `cfunc_UnitSetStrategicUnderlayL`.
   */
  int cfunc_UnitSetStrategicUnderlay(lua_State* luaContext);

  /**
   * Publishes the `Unit:SetStrategicUnderlay(icon)` Lua binder definition.
   */
  CScrLuaInitForm* func_UnitSetStrategicUnderlay_LuaFuncDef();

  /**
   * Resolves `(self, icon)` and applies one strategic underlay icon id on the
   * unit entity.
   */
  int cfunc_UnitSetStrategicUnderlayL(LuaPlus::LuaState* state);

  using UnitIsUnitState_LuaFuncDef = ::moho::CScrLuaBinder;

  /**
   * Unwraps raw Lua callback context and forwards to `cfunc_UnitIsUnitStateL`.
   */
  int cfunc_UnitIsUnitState(lua_State* luaContext);

  /**
   * Publishes the `Unit:IsUnitState(unit, stateName)` Lua binder definition.
   */
  CScrLuaInitForm* func_UnitIsUnitState_LuaFuncDef();

  /**
   * Resolves `(unit, stateName)` and returns whether that runtime unit-state
   * bit is currently set.
   */
  int cfunc_UnitIsUnitStateL(LuaPlus::LuaState* state);

  using UnitIsIdleState_LuaFuncDef = ::moho::CScrLuaBinder;

  /**
   * Unwraps raw Lua callback context and forwards to `cfunc_UnitIsIdleStateL`.
   */
  int cfunc_UnitIsIdleState(lua_State* luaContext);

  /**
   * Publishes the `Unit:IsIdleState(unit)` Lua binder definition.
   */
  CScrLuaInitForm* func_UnitIsIdleState_LuaFuncDef();

  /**
   * Returns whether a unit has no live front command in its current queue.
   */
  int cfunc_UnitIsIdleStateL(LuaPlus::LuaState* state);

  using UnitIsStunned_LuaFuncDef = ::moho::CScrLuaBinder;

  /**
   * Unwraps raw Lua callback context and forwards to `cfunc_UnitIsStunnedL`.
   */
  int cfunc_UnitIsStunned(lua_State* luaContext);

  /**
   * Publishes the `Unit:IsStunned(unit)` Lua binder definition.
   */
  CScrLuaInitForm* func_UnitIsStunned_LuaFuncDef();

  /**
   * Returns true when arg#1 does not resolve to a unit or the unit has active
   * stun ticks.
   */
  int cfunc_UnitIsStunnedL(LuaPlus::LuaState* state);

  using UnitIsBeingBuilt_LuaFuncDef = ::moho::CScrLuaBinder;

  /**
   * Unwraps raw Lua callback context and forwards to `cfunc_UnitIsBeingBuiltL`.
   */
  int cfunc_UnitIsBeingBuilt(lua_State* luaContext);

  /**
   * Publishes the `Unit:IsBeingBuilt()` Lua binder definition.
   */
  CScrLuaInitForm* func_UnitIsBeingBuilt_LuaFuncDef();

  /**
   * Returns true when arg#1 resolves to a unit currently in being-built state.
   */
  int cfunc_UnitIsBeingBuiltL(LuaPlus::LuaState* state);

  using UnitIsPaused_LuaFuncDef = ::moho::CScrLuaBinder;

  /**
   * Unwraps raw Lua callback context and forwards to `cfunc_UnitIsPausedL`.
   */
  int cfunc_UnitIsPaused(lua_State* luaContext);

  /**
   * Publishes the `Unit:IsPaused()` Lua binder definition.
   */
  CScrLuaInitForm* func_UnitIsPaused_LuaFuncDef();

  /**
   * Returns true when arg#1 resolves to a currently paused unit.
   */
  int cfunc_UnitIsPausedL(LuaPlus::LuaState* state);

  using UnitSetPaused_LuaFuncDef = ::moho::CScrLuaBinder;

  /**
   * Unwraps raw Lua callback context and forwards to `cfunc_UnitSetPausedL`.
   */
  int cfunc_UnitSetPaused(lua_State* luaContext);

  /**
   * Publishes the `Unit:SetPaused()` Lua binder definition.
   */
  CScrLuaInitForm* func_UnitSetPaused_LuaFuncDef();

  /**
   * Applies paused state from arg#2 to the unit resolved from arg#1.
   */
  int cfunc_UnitSetPausedL(LuaPlus::LuaState* state);

  using UnitSetConsumptionActive_LuaFuncDef = ::moho::CScrLuaBinder;

  /**
   * Unwraps raw Lua callback context and forwards to
   * `cfunc_UnitSetConsumptionActiveL`.
   */
  int cfunc_UnitSetConsumptionActive(lua_State* luaContext);

  /**
   * Publishes the `Unit:SetConsumptionActive(flag)` Lua binder definition.
   */
  CScrLuaInitForm* func_UnitSetConsumptionActive_LuaFuncDef();

  /**
   * Applies consumption-active flag from arg#2 to the unit resolved from arg#1.
   */
  int cfunc_UnitSetConsumptionActiveL(LuaPlus::LuaState* state);

  /**
   * Unwraps raw Lua callback context and forwards to
   * `cfunc_UnitSetConsumptionPerSecondEnergyL`.
   */
  int cfunc_UnitSetConsumptionPerSecondEnergy(lua_State* luaContext);

  /**
   * Publishes `Unit:SetConsumptionPerSecondEnergy(value)` Lua binder definition.
   */
  CScrLuaInitForm* func_UnitSetConsumptionPerSecondEnergy_LuaFuncDef();

  /**
   * Writes a clamped non-negative energy consumption-per-second value from arg#2
   * into the unit attributes resolved from arg#1.
   */
  int cfunc_UnitSetConsumptionPerSecondEnergyL(LuaPlus::LuaState* state);

  /**
   * Unwraps raw Lua callback context and forwards to
   * `cfunc_UnitSetConsumptionPerSecondMassL`.
   */
  int cfunc_UnitSetConsumptionPerSecondMass(lua_State* luaContext);

  /**
   * Publishes `Unit:SetConsumptionPerSecondMass(value)` Lua binder definition.
   */
  CScrLuaInitForm* func_UnitSetConsumptionPerSecondMass_LuaFuncDef();

  /**
   * Writes a clamped non-negative mass consumption-per-second value from arg#2
   * into the unit attributes resolved from arg#1.
   */
  int cfunc_UnitSetConsumptionPerSecondMassL(LuaPlus::LuaState* state);

  using UnitSetProductionActive_LuaFuncDef = ::moho::CScrLuaBinder;

  /**
   * Unwraps raw Lua callback context and forwards to
   * `cfunc_UnitSetProductionActiveL`.
   */
  int cfunc_UnitSetProductionActive(lua_State* luaContext);

  /**
   * Publishes the `Unit:SetProductionActive(flag)` Lua binder definition.
   */
  CScrLuaInitForm* func_UnitSetProductionActive_LuaFuncDef();

  /**
   * Writes `Unit::ProductionActive` from arg #2 and dispatches
   * `OnProductionActive` / `OnProductionInActive` script callbacks.
   */
  int cfunc_UnitSetProductionActiveL(LuaPlus::LuaState* state);

  using UnitSetBusy_LuaFuncDef = ::moho::CScrLuaBinder;

  /**
   * Unwraps raw Lua callback context and forwards to `cfunc_UnitSetBusyL`.
   */
  int cfunc_UnitSetBusy(lua_State* luaContext);

  /**
   * Publishes `SetBusy(unit, flag)` Lua binder definition.
   */
  CScrLuaInitForm* func_UnitSetBusy_LuaFuncDef();

  /**
   * Sets or clears `UNITSTATE_Busy` bit from arg#2 on unit arg#1.
   */
  int cfunc_UnitSetBusyL(LuaPlus::LuaState* state);

  using UnitSetBlockCommandQueue_LuaFuncDef = ::moho::CScrLuaBinder;

  /**
   * Unwraps raw Lua callback context and forwards to
   * `cfunc_UnitSetBlockCommandQueueL`.
   */
  int cfunc_UnitSetBlockCommandQueue(lua_State* luaContext);

  /**
   * Publishes the `SetBlockCommandQueue(unit, flag)` Lua binder definition.
   */
  CScrLuaInitForm* func_UnitSetBlockCommandQueue_LuaFuncDef();

  /**
   * Sets or clears `UNITSTATE_BlockCommandQueue` bit from arg#2 on unit arg#1.
   */
  int cfunc_UnitSetBlockCommandQueueL(LuaPlus::LuaState* state);

  using UnitSetImmobile_LuaFuncDef = ::moho::CScrLuaBinder;

  /**
   * Unwraps raw Lua callback context and forwards to `cfunc_UnitSetImmobileL`.
   */
  int cfunc_UnitSetImmobile(lua_State* luaContext);

  /**
   * Publishes the `SetImmobile(unit, flag)` Lua binder definition.
   */
  CScrLuaInitForm* func_UnitSetImmobile_LuaFuncDef();

  /**
   * Sets or clears `UNITSTATE_Immobile` bit from arg#2 on unit arg#1.
   */
  int cfunc_UnitSetImmobileL(LuaPlus::LuaState* state);

  using UnitSetStunned_LuaFuncDef = ::moho::CScrLuaBinder;

  /**
   * Unwraps raw Lua callback context and forwards to `cfunc_UnitSetStunnedL`.
   */
  int cfunc_UnitSetStunned(lua_State* luaContext);

  /**
   * Publishes the `Unit:SetStunned(unit, time)` Lua binder definition.
   */
  CScrLuaInitForm* func_UnitSetStunned_LuaFuncDef();

  /**
   * Sets stunned ticks from `time` seconds (arg #2) using a `*10` simulation
   * tick scale.
   */
  int cfunc_UnitSetStunnedL(LuaPlus::LuaState* state);

  using UnitSetUnSelectable_LuaFuncDef = ::moho::CScrLuaBinder;

  /**
   * Unwraps raw Lua callback context and forwards to
   * `cfunc_UnitSetUnSelectableL`.
   */
  int cfunc_UnitSetUnSelectable(lua_State* luaContext);

  /**
   * Publishes the `SetUnSelectable(unit, flag)` Lua binder definition.
   */
  CScrLuaInitForm* func_UnitSetUnSelectable_LuaFuncDef();

  /**
   * Sets or clears `UNITSTATE_UnSelectable` bit from arg#2 on unit arg#1.
   */
  int cfunc_UnitSetUnSelectableL(LuaPlus::LuaState* state);

  using UnitSetDoNotTarget_LuaFuncDef = ::moho::CScrLuaBinder;

  /**
   * Unwraps raw Lua callback context and forwards to
   * `cfunc_UnitSetDoNotTargetL`.
   */
  int cfunc_UnitSetDoNotTarget(lua_State* luaContext);

  /**
   * Publishes the `SetDoNotTarget(unit, flag)` Lua binder definition.
   */
  CScrLuaInitForm* func_UnitSetDoNotTarget_LuaFuncDef();

  /**
   * Sets or clears `UNITSTATE_DoNotTarget` bit from arg#2 on unit arg#1.
   */
  int cfunc_UnitSetDoNotTargetL(LuaPlus::LuaState* state);

  using UnitSetUnitState_LuaFuncDef = ::moho::CScrLuaBinder;

  /**
   * Unwraps raw Lua callback context and forwards to `cfunc_UnitSetUnitStateL`.
   */
  int cfunc_UnitSetUnitState(lua_State* luaContext);

  /**
   * Publishes the `SetUnitState(name, bool)` Lua binder definition.
   */
  CScrLuaInitForm* func_UnitSetUnitState_LuaFuncDef();

  /**
   * Resolves `(unit, stateName, enabled)` and sets/clears the corresponding
   * state bit in `Unit::UnitStateMask` when lexical enum parsing succeeds.
   */
  int cfunc_UnitSetUnitStateL(LuaPlus::LuaState* state);

  using UnitStopSiloBuild_LuaFuncDef = ::moho::CScrLuaBinder;

  /**
   * Unwraps raw Lua callback context and forwards to
   * `cfunc_UnitStopSiloBuildL`.
   */
  int cfunc_UnitStopSiloBuild(lua_State* luaContext);

  /**
   * Publishes the `StopSiloBuild(unit)` Lua binder definition.
   */
  CScrLuaInitForm* func_UnitStopSiloBuild_LuaFuncDef();

  /**
   * Stops active silo build on the unit when a silo-build AI lane exists.
   */
  int cfunc_UnitStopSiloBuildL(LuaPlus::LuaState* state);

  using UnitSetIsValidTarget_LuaFuncDef = ::moho::CScrLuaBinder;

  /**
   * Unwraps raw Lua callback context and forwards to
   * `cfunc_UnitSetIsValidTargetL`.
   */
  int cfunc_UnitSetIsValidTarget(lua_State* luaContext);

  /**
   * Publishes the `SetIsValidTarget(self,bool)` Lua binder definition.
   */
  CScrLuaInitForm* func_UnitSetIsValidTarget_LuaFuncDef();

  /**
   * Writes one boolean into `Unit::IsValidTarget`.
   */
  int cfunc_UnitSetIsValidTargetL(LuaPlus::LuaState* state);

  using UnitIsValidTarget_LuaFuncDef = ::moho::CScrLuaBinder;

  /**
   * Unwraps raw Lua callback context and forwards to `cfunc_UnitIsValidTargetL`.
   */
  int cfunc_UnitIsValidTarget(lua_State* luaContext);

  /**
   * Publishes the `bool = IsValidTarget(self)` Lua binder definition.
   */
  CScrLuaInitForm* func_UnitIsValidTarget_LuaFuncDef();

  /**
   * Returns the current `Unit::IsValidTarget` lane.
   */
  int cfunc_UnitIsValidTargetL(LuaPlus::LuaState* state);

  using UnitGetNumBuildOrders_LuaFuncDef = ::moho::CScrLuaBinder;

  /**
   * Unwraps raw Lua callback context and forwards to
   * `cfunc_UnitGetNumBuildOrdersL`.
   */
  int cfunc_UnitGetNumBuildOrders(lua_State* luaContext);

  /**
   * Publishes the `GetNumBuildOrders(self, category)` Lua binder definition.
   */
  CScrLuaInitForm* func_UnitGetNumBuildOrders_LuaFuncDef();

  /**
   * Counts queued build orders for one builder unit that match a category.
   */
  int cfunc_UnitGetNumBuildOrdersL(LuaPlus::LuaState* state);

  using UnitCalculateWorldPositionFromRelative_LuaFuncDef = ::moho::CScrLuaBinder;

  /**
   * Unwraps raw Lua callback context and forwards to
   * `cfunc_UnitCalculateWorldPositionFromRelativeL`.
   */
  int cfunc_UnitCalculateWorldPositionFromRelative(lua_State* luaContext);

  /**
   * Publishes the `CalculateWorldPositionFromRelative(self, relPos)` binder.
   */
  CScrLuaInitForm* func_UnitCalculateWorldPositionFromRelative_LuaFuncDef();

  /**
   * Rotates one relative vector by unit orientation and offsets it by the
   * unit world position.
   */
  int cfunc_UnitCalculateWorldPositionFromRelativeL(LuaPlus::LuaState* state);

  using UnitGetScriptBit_LuaFuncDef = ::moho::CScrLuaBinder;

  /**
   * Unwraps raw Lua callback context and forwards to `cfunc_UnitGetScriptBitL`.
   */
  int cfunc_UnitGetScriptBit(lua_State* luaContext);

  /**
   * Publishes the `Unit:GetScriptBit(toggleName)` Lua binder definition.
   */
  CScrLuaInitForm* func_UnitGetScriptBit_LuaFuncDef();

  /**
   * Resolves one toggle-cap lexical name and returns whether the matching
   * script bit is currently set.
   */
  int cfunc_UnitGetScriptBitL(LuaPlus::LuaState* state);

  using UnitSetScriptBit_LuaFuncDef = ::moho::CScrLuaBinder;

  /**
   * Unwraps raw Lua callback context and forwards to `cfunc_UnitSetScriptBitL`.
   */
  int cfunc_UnitSetScriptBit(lua_State* luaContext);

  /**
   * Publishes the `Unit:SetScriptBit(...)` Lua binder definition.
   */
  CScrLuaInitForm* func_UnitSetScriptBit_LuaFuncDef();

  /**
   * Resolves `(unit, toggleCapName, enabled)` and toggles the matching script bit lane through `Unit::ToggleScriptBit`
   * when desired/current states differ.
   */
  int cfunc_UnitSetScriptBitL(LuaPlus::LuaState* state);

  using UnitToggleScriptBit_LuaFuncDef = ::moho::CScrLuaBinder;

  /**
   * Unwraps raw Lua callback context and forwards to
   * `cfunc_UnitToggleScriptBitL`.
   */
  int cfunc_UnitToggleScriptBit(lua_State* luaContext);

  /**
   * Publishes the `Unit:ToggleScriptBit(toggleName)` Lua binder definition.
   */
  CScrLuaInitForm* func_UnitToggleScriptBit_LuaFuncDef();

  /**
   * Resolves one toggle-cap lexical name and toggles the matching script bit.
   */
  int cfunc_UnitToggleScriptBitL(LuaPlus::LuaState* state);

  using UnitToggleFireState_LuaFuncDef = ::moho::CScrLuaBinder;

  /**
   * Unwraps raw Lua callback context and forwards to
   * `cfunc_UnitToggleFireStateL`.
   */
  int cfunc_UnitToggleFireState(lua_State* luaContext);

  /**
   * Publishes the `Unit:ToggleFireState()` Lua binder definition.
   */
  CScrLuaInitForm* func_UnitToggleFireState_LuaFuncDef();

  /**
   * Rotates one unit fire-state lane through `[0, 1, 2]`.
   */
  int cfunc_UnitToggleFireStateL(LuaPlus::LuaState* state);

  using UnitSetFireState_LuaFuncDef = ::moho::CScrLuaBinder;

  /**
   * Unwraps raw Lua callback context and forwards to `cfunc_UnitSetFireStateL`.
   */
  int cfunc_UnitSetFireState(lua_State* luaContext);

  /**
   * Publishes the `Unit:SetFireState(stateName)` Lua binder definition.
   */
  CScrLuaInitForm* func_UnitSetFireState_LuaFuncDef();

  /**
   * Parses arg #2 lexical fire-state and applies it to one unit when changed.
   */
  int cfunc_UnitSetFireStateL(LuaPlus::LuaState* state);

  using UnitGetFireState_LuaFuncDef = ::moho::CScrLuaBinder;

  /**
   * Unwraps raw Lua callback context and forwards to `cfunc_UnitGetFireStateL`.
   */
  int cfunc_UnitGetFireState(lua_State* luaContext);

  /**
   * Publishes the `Unit:GetFireState()` Lua binder definition.
   */
  CScrLuaInitForm* func_UnitGetFireState_LuaFuncDef();

  /**
   * Pushes one unit fire-state value as Lua number.
   */
  int cfunc_UnitGetFireStateL(LuaPlus::LuaState* state);

  using UnitSetAutoMode_LuaFuncDef = ::moho::CScrLuaBinder;

  /**
   * Unwraps raw Lua callback context and forwards to `cfunc_UnitSetAutoModeL`.
   */
  int cfunc_UnitSetAutoMode(lua_State* luaContext);

  /**
   * Publishes the `Unit:SetAutoMode(enabled)` Lua binder definition.
   */
  CScrLuaInitForm* func_UnitSetAutoMode_LuaFuncDef();

  /**
   * Resolves `(unit, enabled)` and dispatches to `Unit::SetAutoMode`.
   */
  int cfunc_UnitSetAutoModeL(LuaPlus::LuaState* state);

  using UnitAddBuildRestriction_LuaFuncDef = ::moho::CScrLuaBinder;

  /**
   * Unwraps raw Lua callback context and forwards to
   * `cfunc_UnitAddBuildRestrictionL`.
   */
  int cfunc_UnitAddBuildRestriction(lua_State* luaContext);

  /**
   * Publishes the `Unit:AddBuildRestriction(categorySet)` Lua binder definition.
   */
  CScrLuaInitForm* func_UnitAddBuildRestriction_LuaFuncDef();

  /**
   * Adds category bits from Lua category object into unit build restrictions.
   */
  int cfunc_UnitAddBuildRestrictionL(LuaPlus::LuaState* state);

  using UnitRemoveBuildRestriction_LuaFuncDef = ::moho::CScrLuaBinder;

  /**
   * Unwraps raw Lua callback context and forwards to
   * `cfunc_UnitRemoveBuildRestrictionL`.
   */
  int cfunc_UnitRemoveBuildRestriction(lua_State* luaContext);

  /**
   * Publishes the `Unit:RemoveBuildRestriction(categorySet)` Lua binder
   * definition.
   */
  CScrLuaInitForm* func_UnitRemoveBuildRestriction_LuaFuncDef();

  /**
   * Removes category bits from unit build restrictions.
   */
  int cfunc_UnitRemoveBuildRestrictionL(LuaPlus::LuaState* state);

  using UnitRestoreBuildRestrictions_LuaFuncDef = ::moho::CScrLuaBinder;

  /**
   * Unwraps raw Lua callback context and forwards to
   * `cfunc_UnitRestoreBuildRestrictionsL`.
   */
  int cfunc_UnitRestoreBuildRestrictions(lua_State* luaContext);

  /**
   * Publishes the `Unit:RestoreBuildRestrictions()` Lua binder definition.
   */
  CScrLuaInitForm* func_UnitRestoreBuildRestrictions_LuaFuncDef();

  /**
   * Clears per-unit build restriction category bits.
   */
  int cfunc_UnitRestoreBuildRestrictionsL(LuaPlus::LuaState* state);

  using UnitAddCommandCap_LuaFuncDef = ::moho::CScrLuaBinder;

  /**
   * Unwraps raw Lua callback context and forwards to `cfunc_UnitAddCommandCapL`.
   */
  int cfunc_UnitAddCommandCap(lua_State* luaContext);

  /**
   * Publishes the `Unit:AddCommandCap(capName)` Lua binder definition.
   */
  CScrLuaInitForm* func_UnitAddCommandCap_LuaFuncDef();

  /**
   * Resolves command-cap lexical arg and ORs it into unit command-cap mask.
   */
  int cfunc_UnitAddCommandCapL(LuaPlus::LuaState* state);

  using UnitRemoveCommandCap_LuaFuncDef = ::moho::CScrLuaBinder;

  /**
   * Unwraps raw Lua callback context and forwards to
   * `cfunc_UnitRemoveCommandCapL`.
   */
  int cfunc_UnitRemoveCommandCap(lua_State* luaContext);

  /**
   * Publishes the `Unit:RemoveCommandCap(capName)` Lua binder definition.
   */
  CScrLuaInitForm* func_UnitRemoveCommandCap_LuaFuncDef();

  /**
   * Resolves command-cap lexical arg and clears it from unit command-cap mask.
   */
  int cfunc_UnitRemoveCommandCapL(LuaPlus::LuaState* state);

  using UnitRestoreCommandCaps_LuaFuncDef = ::moho::CScrLuaBinder;

  /**
   * Unwraps raw Lua callback context and forwards to
   * `cfunc_UnitRestoreCommandCapsL`.
   */
  int cfunc_UnitRestoreCommandCaps(lua_State* luaContext);

  /**
   * Publishes the `Unit:RestoreCommandCaps()` Lua binder definition.
   */
  CScrLuaInitForm* func_UnitRestoreCommandCaps_LuaFuncDef();

  /**
   * Restores the runtime command-cap mask from the owning unit blueprint.
   */
  int cfunc_UnitRestoreCommandCapsL(LuaPlus::LuaState* state);

  using UnitTestCommandCaps_LuaFuncDef = ::moho::CScrLuaBinder;

  /**
   * Unwraps raw Lua callback context and forwards to
   * `cfunc_UnitTestCommandCapsL`.
   */
  int cfunc_UnitTestCommandCaps(lua_State* luaContext);

  /**
   * Publishes the `Unit:TestCommandCaps(...)` Lua binder definition.
   */
  CScrLuaInitForm* func_UnitTestCommandCaps_LuaFuncDef();

  /**
   * Resolves `(unit, commandCapName)` and returns whether the corresponding
   * blueprint capability bit is present.
   */
  int cfunc_UnitTestCommandCapsL(LuaPlus::LuaState* state);

  using UnitAddToggleCap_LuaFuncDef = ::moho::CScrLuaBinder;

  /**
   * Unwraps raw Lua callback context and forwards to `cfunc_UnitAddToggleCapL`.
   */
  int cfunc_UnitAddToggleCap(lua_State* luaContext);

  /**
   * Publishes the `Unit:AddToggleCap(capName)` Lua binder definition.
   */
  CScrLuaInitForm* func_UnitAddToggleCap_LuaFuncDef();

  /**
   * Resolves toggle-cap lexical arg and ORs it into unit toggle-cap mask.
   */
  int cfunc_UnitAddToggleCapL(LuaPlus::LuaState* state);

  using UnitRemoveToggleCap_LuaFuncDef = ::moho::CScrLuaBinder;

  /**
   * Unwraps raw Lua callback context and forwards to
   * `cfunc_UnitRemoveToggleCapL`.
   */
  int cfunc_UnitRemoveToggleCap(lua_State* luaContext);

  /**
   * Publishes the `Unit:RemoveToggleCap(capName)` Lua binder definition.
   */
  CScrLuaInitForm* func_UnitRemoveToggleCap_LuaFuncDef();

  /**
   * Resolves toggle-cap lexical arg and clears it from unit toggle-cap mask.
   */
  int cfunc_UnitRemoveToggleCapL(LuaPlus::LuaState* state);

  using UnitRestoreToggleCaps_LuaFuncDef = ::moho::CScrLuaBinder;

  /**
   * Unwraps raw Lua callback context and forwards to
   * `cfunc_UnitRestoreToggleCapsL`.
   */
  int cfunc_UnitRestoreToggleCaps(lua_State* luaContext);

  /**
   * Publishes the `Unit:RestoreToggleCaps()` Lua binder definition.
   */
  CScrLuaInitForm* func_UnitRestoreToggleCaps_LuaFuncDef();

  /**
   * Restores the runtime toggle-cap mask from the owning unit blueprint.
   */
  int cfunc_UnitRestoreToggleCapsL(LuaPlus::LuaState* state);

  using UnitTestToggleCaps_LuaFuncDef = ::moho::CScrLuaBinder;

  /**
   * Unwraps raw Lua callback context and forwards to `cfunc_UnitTestToggleCapsL`.
   */
  int cfunc_UnitTestToggleCaps(lua_State* luaContext);

  /**
   * Publishes the `Unit:TestToggleCaps(...)` Lua binder definition.
   */
  CScrLuaInitForm* func_UnitTestToggleCaps_LuaFuncDef();

  /**
   * Resolves `(unit, toggleCapName)` and returns whether that toggle capability
   * bit is present in the owning blueprint.
   */
  int cfunc_UnitTestToggleCapsL(LuaPlus::LuaState* state);

  using UnitSetRegenRate_LuaFuncDef = ::moho::CScrLuaBinder;

  /**
   * Unwraps raw Lua callback context and forwards to `cfunc_UnitSetRegenRateL`.
   */
  int cfunc_UnitSetRegenRate(lua_State* luaContext);

  /**
   * Publishes `Unit:SetRegenRate(rate)` Lua binder definition.
   */
  CScrLuaInitForm* func_UnitSetRegenRate_LuaFuncDef();

  /**
   * Writes a clamped non-negative regen rate from arg #2 into arg #1 unit
   * attributes.
   */
  int cfunc_UnitSetRegenRateL(LuaPlus::LuaState* state);

  using UnitRevertRegenRate_LuaFuncDef = ::moho::CScrLuaBinder;

  /**
   * Unwraps raw Lua callback context and forwards to `cfunc_UnitRevertRegenRateL`.
   */
  int cfunc_UnitRevertRegenRate(lua_State* luaContext);

  /**
   * Publishes `Unit:RevertRegenRate()` Lua binder definition.
   */
  CScrLuaInitForm* func_UnitRevertRegenRate_LuaFuncDef();

  /**
   * Restores `UnitAttributes::regenRate` from blueprint defense regen data.
   */
  int cfunc_UnitRevertRegenRateL(LuaPlus::LuaState* state);

  using UnitSetReclaimable_LuaFuncDef = ::moho::CScrLuaBinder;

  using UnitSetCapturable_LuaFuncDef = ::moho::CScrLuaBinder;

  using UnitIsCapturable_LuaFuncDef = ::moho::CScrLuaBinder;

  using UnitSetOverchargePaused_LuaFuncDef = ::moho::CScrLuaBinder;

  using UnitIsOverchargePaused_LuaFuncDef = ::moho::CScrLuaBinder;

  using UnitSetBuildRate_LuaFuncDef = ::moho::CScrLuaBinder;

  /**
   * Unwraps raw Lua callback context and forwards to `cfunc_UnitSetBuildRateL`.
   */
  int cfunc_UnitSetBuildRate(lua_State* luaContext);

  /**
   * Publishes `Unit:SetBuildRate(frac)` Lua binder definition.
   */
  CScrLuaInitForm* func_UnitSetBuildRate_LuaFuncDef();

  /**
   * Writes a clamped non-negative build-rate scalar from arg #2 into arg #1
   * unit attributes.
   */
  int cfunc_UnitSetBuildRateL(LuaPlus::LuaState* state);

  using UnitGetBuildRate_LuaFuncDef = ::moho::CScrLuaBinder;

  /**
   * Unwraps raw Lua callback context and forwards to `cfunc_UnitGetBuildRateL`.
   */
  int cfunc_UnitGetBuildRate(lua_State* luaContext);

  /**
   * Publishes `Unit:GetBuildRate()` Lua binder definition.
   */
  CScrLuaInitForm* func_UnitGetBuildRate_LuaFuncDef();

  /**
   * Returns `UnitAttributes::buildRate` for arg #1.
   */
  int cfunc_UnitGetBuildRateL(LuaPlus::LuaState* state);

  using UnitSetConsumptionPerSecondEnergy_LuaFuncDef = ::moho::CScrLuaBinder;

  using UnitSetConsumptionPerSecondMass_LuaFuncDef = ::moho::CScrLuaBinder;

  using UnitSetProductionPerSecondEnergy_LuaFuncDef = ::moho::CScrLuaBinder;

  /**
   * Unwraps raw Lua callback context and forwards to
   * `cfunc_UnitSetProductionPerSecondEnergyL`.
   */
  int cfunc_UnitSetProductionPerSecondEnergy(lua_State* luaContext);

  /**
   * Publishes `Unit:SetProductionPerSecondEnergy(value)` Lua binder definition.
   */
  CScrLuaInitForm* func_UnitSetProductionPerSecondEnergy_LuaFuncDef();

  /**
   * Writes a clamped non-negative energy production-per-second scalar from
   * arg #2 into arg #1 unit attributes.
   */
  int cfunc_UnitSetProductionPerSecondEnergyL(LuaPlus::LuaState* state);

  using UnitSetProductionPerSecondMass_LuaFuncDef = ::moho::CScrLuaBinder;

  /**
   * Unwraps raw Lua callback context and forwards to
   * `cfunc_UnitSetProductionPerSecondMassL`.
   */
  int cfunc_UnitSetProductionPerSecondMass(lua_State* luaContext);

  /**
   * Publishes `Unit:SetProductionPerSecondMass(value)` Lua binder definition.
   */
  CScrLuaInitForm* func_UnitSetProductionPerSecondMass_LuaFuncDef();

  /**
   * Writes a clamped non-negative mass production-per-second scalar from arg #2
   * into arg #1 unit attributes.
   */
  int cfunc_UnitSetProductionPerSecondMassL(LuaPlus::LuaState* state);

  using UnitGetConsumptionPerSecondEnergy_LuaFuncDef = ::moho::CScrLuaBinder;

  /**
   * Unwraps raw Lua callback context and forwards to
   * `cfunc_UnitGetConsumptionPerSecondEnergyL`.
   */
  int cfunc_UnitGetConsumptionPerSecondEnergy(lua_State* luaContext);

  /**
   * Publishes `Unit:GetConsumptionPerSecondEnergy()` Lua binder definition.
   */
  CScrLuaInitForm* func_UnitGetConsumptionPerSecondEnergy_LuaFuncDef();

  /**
   * Returns `UnitAttributes::consumptionPerSecondEnergy` for arg #1.
   */
  int cfunc_UnitGetConsumptionPerSecondEnergyL(LuaPlus::LuaState* state);

  using UnitGetConsumptionPerSecondMass_LuaFuncDef = ::moho::CScrLuaBinder;

  /**
   * Unwraps raw Lua callback context and forwards to
   * `cfunc_UnitGetConsumptionPerSecondMassL`.
   */
  int cfunc_UnitGetConsumptionPerSecondMass(lua_State* luaContext);

  /**
   * Publishes `Unit:GetConsumptionPerSecondMass()` Lua binder definition.
   */
  CScrLuaInitForm* func_UnitGetConsumptionPerSecondMass_LuaFuncDef();

  /**
   * Returns `UnitAttributes::consumptionPerSecondMass` for arg #1.
   */
  int cfunc_UnitGetConsumptionPerSecondMassL(LuaPlus::LuaState* state);

  using UnitGetProductionPerSecondEnergy_LuaFuncDef = ::moho::CScrLuaBinder;

  /**
   * Unwraps raw Lua callback context and forwards to
   * `cfunc_UnitGetProductionPerSecondEnergyL`.
   */
  int cfunc_UnitGetProductionPerSecondEnergy(lua_State* luaContext);

  /**
   * Publishes `Unit:GetProductionPerSecondEnergy()` Lua binder definition.
   */
  CScrLuaInitForm* func_UnitGetProductionPerSecondEnergy_LuaFuncDef();

  /**
   * Returns `UnitAttributes::productionPerSecondEnergy` for arg #1.
   */
  int cfunc_UnitGetProductionPerSecondEnergyL(LuaPlus::LuaState* state);

  using UnitGetProductionPerSecondMass_LuaFuncDef = ::moho::CScrLuaBinder;

  /**
   * Unwraps raw Lua callback context and forwards to
   * `cfunc_UnitGetProductionPerSecondMassL`.
   */
  int cfunc_UnitGetProductionPerSecondMass(lua_State* luaContext);

  /**
   * Publishes `Unit:GetProductionPerSecondMass()` Lua binder definition.
   */
  CScrLuaInitForm* func_UnitGetProductionPerSecondMass_LuaFuncDef();

  /**
   * Returns `UnitAttributes::productionPerSecondMass` for arg #1.
   */
  int cfunc_UnitGetProductionPerSecondMassL(LuaPlus::LuaState* state);

  using UnitGetResourceConsumed_LuaFuncDef = ::moho::CScrLuaBinder;

  /**
   * Unwraps raw Lua callback context and forwards to `cfunc_UnitGetResourceConsumedL`.
   */
  int cfunc_UnitGetResourceConsumed(lua_State* luaContext);

  /**
   * Publishes `Unit:GetResourceConsumed()` Lua binder definition.
   */
  CScrLuaInitForm* func_UnitGetResourceConsumed_LuaFuncDef();

  /**
   * Returns `Unit::ResourceConsumed` for arg #1.
   */
  int cfunc_UnitGetResourceConsumedL(LuaPlus::LuaState* state);

  using UnitSetElevation_LuaFuncDef = ::moho::CScrLuaBinder;

  /**
   * Unwraps raw Lua callback context and forwards to `cfunc_UnitSetElevationL`.
   */
  int cfunc_UnitSetElevation(lua_State* luaContext);

  /**
   * Publishes `Unit:SetElevation(value)` Lua binder definition.
   */
  CScrLuaInitForm* func_UnitSetElevation_LuaFuncDef();

  /**
   * Writes arg #2 into arg #1 unit elevation offset attribute.
   */
  int cfunc_UnitSetElevationL(LuaPlus::LuaState* state);

  using UnitRevertElevation_LuaFuncDef = ::moho::CScrLuaBinder;

  /**
   * Unwraps raw Lua callback context and forwards to `cfunc_UnitRevertElevationL`.
   */
  int cfunc_UnitRevertElevation(lua_State* luaContext);

  /**
   * Publishes `Unit:RevertElevation()` Lua binder definition.
   */
  CScrLuaInitForm* func_UnitRevertElevation_LuaFuncDef();

  /**
   * Restores `UnitAttributes::spawnElevationOffset` from blueprint physics
   * elevation data.
   */
  int cfunc_UnitRevertElevationL(LuaPlus::LuaState* state);

  using UnitSetSpeedMult_LuaFuncDef = ::moho::CScrLuaBinder;

  /**
   * Unwraps raw Lua callback context and forwards to `cfunc_UnitSetSpeedMultL`.
   */
  int cfunc_UnitSetSpeedMult(lua_State* luaContext);

  /**
   * Publishes `Unit:SetSpeedMult(value)` Lua binder definition.
   */
  CScrLuaInitForm* func_UnitSetSpeedMult_LuaFuncDef();

  /**
   * Writes arg #2 into arg #1 unit speed-multiplier attribute.
   */
  int cfunc_UnitSetSpeedMultL(LuaPlus::LuaState* state);

  using UnitSetAccMult_LuaFuncDef = ::moho::CScrLuaBinder;

  /**
   * Unwraps raw Lua callback context and forwards to `cfunc_UnitSetAccMultL`.
   */
  int cfunc_UnitSetAccMult(lua_State* luaContext);

  /**
   * Publishes `Unit:SetAccMult(value)` Lua binder definition.
   */
  CScrLuaInitForm* func_UnitSetAccMult_LuaFuncDef();

  /**
   * Writes arg #2 into arg #1 unit acceleration-multiplier attribute.
   */
  int cfunc_UnitSetAccMultL(LuaPlus::LuaState* state);

  using UnitSetTurnMult_LuaFuncDef = ::moho::CScrLuaBinder;

  /**
   * Unwraps raw Lua callback context and forwards to `cfunc_UnitSetTurnMultL`.
   */
  int cfunc_UnitSetTurnMult(lua_State* luaContext);

  /**
   * Publishes `Unit:SetTurnMult(value)` Lua binder definition.
   */
  CScrLuaInitForm* func_UnitSetTurnMult_LuaFuncDef();

  /**
   * Writes arg #2 into arg #1 unit turn-multiplier attribute.
   */
  int cfunc_UnitSetTurnMultL(LuaPlus::LuaState* state);

  using UnitSetBreakOffTriggerMult_LuaFuncDef = ::moho::CScrLuaBinder;

  /**
   * Unwraps raw Lua callback context and forwards to
   * `cfunc_UnitSetBreakOffTriggerMultL`.
   */
  int cfunc_UnitSetBreakOffTriggerMult(lua_State* luaContext);

  /**
   * Publishes `Unit:SetBreakOffTriggerMult(value)` Lua binder definition.
   */
  CScrLuaInitForm* func_UnitSetBreakOffTriggerMult_LuaFuncDef();

  /**
   * Writes arg #2 into arg #1 unit break-off-trigger multiplier attribute.
   */
  int cfunc_UnitSetBreakOffTriggerMultL(LuaPlus::LuaState* state);

  using UnitSetBreakOffDistanceMult_LuaFuncDef = ::moho::CScrLuaBinder;

  /**
   * Unwraps raw Lua callback context and forwards to
   * `cfunc_UnitSetBreakOffDistanceMultL`.
   */
  int cfunc_UnitSetBreakOffDistanceMult(lua_State* luaContext);

  /**
   * Publishes `Unit:SetBreakOffDistanceMult(value)` Lua binder definition.
   */
  CScrLuaInitForm* func_UnitSetBreakOffDistanceMult_LuaFuncDef();

  /**
   * Writes arg #2 into arg #1 unit break-off-distance multiplier attribute.
   */
  int cfunc_UnitSetBreakOffDistanceMultL(LuaPlus::LuaState* state);

  using UnitRevertCollisionShape_LuaFuncDef = ::moho::CScrLuaBinder;

  using UnitRecoilImpulse_LuaFuncDef = ::moho::CScrLuaBinder;

  using UnitGetCurrentLayer_LuaFuncDef = ::moho::CScrLuaBinder;

  using UnitCanPathTo_LuaFuncDef = ::moho::CScrLuaBinder;

  using UnitCanPathToRect_LuaFuncDef = ::moho::CScrLuaBinder;

  using UnitIsMobile_LuaFuncDef = ::moho::CScrLuaBinder;

  using UnitIsMoving_LuaFuncDef = ::moho::CScrLuaBinder;

  using UnitGetNavigator_LuaFuncDef = ::moho::CScrLuaBinder;

  using UnitGetVelocity_LuaFuncDef = ::moho::CScrLuaBinder;

  using UnitGetStat_LuaFuncDef = ::moho::CScrLuaBinder;

  using UnitSetStat_LuaFuncDef = ::moho::CScrLuaBinder;

  using UnitSetWorkProgress_LuaFuncDef = ::moho::CScrLuaBinder;

  /**
   * Unwraps raw Lua callback context and forwards to `cfunc_UnitSetWorkProgressL`.
   */
  int cfunc_UnitSetWorkProgress(lua_State* luaContext);

  /**
   * Publishes `Unit:SetWorkProgress(progress)` Lua binder definition.
   */
  CScrLuaInitForm* func_UnitSetWorkProgress_LuaFuncDef();

  /**
   * Writes arg #2 into arg #1 unit work-progress runtime lane.
   */
  int cfunc_UnitSetWorkProgressL(LuaPlus::LuaState* state);

  using UnitGetWorkProgress_LuaFuncDef = ::moho::CScrLuaBinder;

  using UnitGetGuardedUnit_LuaFuncDef = ::moho::CScrLuaBinder;

  using UnitGetGuards_LuaFuncDef = ::moho::CScrLuaBinder;

  using UnitGetTransportFerryBeacon_LuaFuncDef = ::moho::CScrLuaBinder;

  using UnitHasValidTeleportDest_LuaFuncDef = ::moho::CScrLuaBinder;

  using UnitAddUnitToStorage_LuaFuncDef = ::moho::CScrLuaBinder;

  using UnitSetCustomName_LuaFuncDef = ::moho::CScrLuaBinder;

  /**
   * Unwraps raw Lua callback context and forwards to `cfunc_UnitSetCustomNameL`.
   */
  int cfunc_UnitSetCustomName(lua_State* luaContext);

  /**
   * Publishes `Unit:SetCustomName(name)` Lua binder definition.
   */
  CScrLuaInitForm* func_UnitSetCustomName_LuaFuncDef();

  /**
   * Resolves `(self, name)` and dispatches `Unit::SetCustomName`.
   */
  int cfunc_UnitSetCustomNameL(LuaPlus::LuaState* state);

  using UnitHasMeleeSpaceAroundTarget_LuaFuncDef = ::moho::CScrLuaBinder;

  using UnitMeleeWarpAdjacentToTarget_LuaFuncDef = ::moho::CScrLuaBinder;

  using UnitGetCommandQueue_LuaFuncDef = ::moho::CScrLuaBinder;

  using UnitPrintCommandQueue_LuaFuncDef = ::moho::CScrLuaBinder;

  using UnitGetCurrentMoveLocation_LuaFuncDef = ::moho::CScrLuaBinder;

  using UnitGiveNukeSiloAmmo_LuaFuncDef = ::moho::CScrLuaBinder;

  using UnitRemoveNukeSiloAmmo_LuaFuncDef = ::moho::CScrLuaBinder;

  using UnitGetNukeSiloAmmoCount_LuaFuncDef = ::moho::CScrLuaBinder;

  using UnitGiveTacticalSiloAmmo_LuaFuncDef = ::moho::CScrLuaBinder;

  using UnitRemoveTacticalSiloAmmo_LuaFuncDef = ::moho::CScrLuaBinder;

  using UnitGetTacticalSiloAmmoCount_LuaFuncDef = ::moho::CScrLuaBinder;

  using UnitCanBuild_LuaFuncDef = ::moho::CScrLuaBinder;

  using UnitGetRallyPoint_LuaFuncDef = ::moho::CScrLuaBinder;

  using UnitGetFuelUseTime_LuaFuncDef = ::moho::CScrLuaBinder;

  using UnitSetFuelUseTime_LuaFuncDef = ::moho::CScrLuaBinder;

  using UnitGetFuelRatio_LuaFuncDef = ::moho::CScrLuaBinder;

  using UnitSetFuelRatio_LuaFuncDef = ::moho::CScrLuaBinder;

  using UnitSetShieldRatio_LuaFuncDef = ::moho::CScrLuaBinder;

  /**
   * Publishes `Unit:CanBuild(blueprint)` Lua binder definition.
   */
  CScrLuaInitForm* func_UnitCanBuild_LuaFuncDef();

  /**
   * Publishes `Unit:SetFuelUseTime(value)` Lua binder definition.
   */
  CScrLuaInitForm* func_UnitSetFuelUseTime_LuaFuncDef();

  /**
   * Publishes `Unit:SetFuelRatio(value)` Lua binder definition.
   */
  CScrLuaInitForm* func_UnitSetFuelRatio_LuaFuncDef();

  /**
   * Unwraps raw Lua callback context and forwards to `cfunc_UnitSetShieldRatioL`.
   */
  int cfunc_UnitSetShieldRatio(lua_State* luaContext);

  /**
   * Publishes `Unit:SetShieldRatio(value)` Lua binder definition.
   */
  CScrLuaInitForm* func_UnitSetShieldRatio_LuaFuncDef();

  /**
   * Resolves `(self, value)` and writes `Unit::ShieldRatio`.
   */
  int cfunc_UnitSetShieldRatioL(LuaPlus::LuaState* state);

  using UnitGetShieldRatio_LuaFuncDef = ::moho::CScrLuaBinder;

  using UnitGetBlip_LuaFuncDef = ::moho::CScrLuaBinder;

  using UnitTransportHasSpaceFor_LuaFuncDef = ::moho::CScrLuaBinder;

  using UnitTransportHasAvailableStorage_LuaFuncDef = ::moho::CScrLuaBinder;

  using UnitShowBone_LuaFuncDef = ::moho::CScrLuaBinder;

  using UnitHideBone_LuaFuncDef = ::moho::CScrLuaBinder;

  /**
   * Blocker-scan "source unit" filter: returns true when `candidate` should be ignored relative to `owner`. Shared by
   * AI steering collision scans (mode 2) and COGrid unit-occupation tests (mode passthrough).
   */
  [[nodiscard]] bool func_IsSourceUnit(int mode, const Unit& owner, Unit* candidate) noexcept;

  /**
   * Unit metatable factory. The specialization lives beside `Unit` so every
   * translation unit that names `CScrLuaMetatableFactory<Unit>` sees it;
   * a unit that did not would instantiate the primary template instead and
   * build a second factory object with its own cache index.
   */
  template <>
  class CScrLuaMetatableFactory<Unit> final : public CScrLuaObjectFactory
  {
  public:
    CScrLuaMetatableFactory();

    [[nodiscard]] static CScrLuaMetatableFactory& Instance();

  protected:
    LuaPlus::LuaObject Create(LuaPlus::LuaState* state) override;

  private:
    static CScrLuaMetatableFactory sInstance;
  };

#if SCFA_ARCH_64BIT
  /// Added in our engine implementation (`sim_UnitParts`, 64-bit): while alive, the classes marked
  /// SCFA_PART_SLAB_ALLOCATED that are made take their memory from the block behind `unit` (no unit, or a full block:
  /// the heap).
  struct SUnitPartScope
  {
    explicit SUnitPartScope(
      Unit* const unit
    ) noexcept
      : mScope(unit != nullptr ? unit->mPartNext : mNone, unit != nullptr ? unit->PartEnd() : nullptr)
    {}
    SUnitPartScope(const SUnitPartScope&) = delete;
    SUnitPartScope& operator=(const SUnitPartScope&) = delete;

  private:
    char* mNone = nullptr;
    CPartSlab::CScope mScope;
  };
#else
  struct SUnitPartScope
  {
    explicit SUnitPartScope(
      Unit*
    ) noexcept
    {}
  };
#endif
} // namespace moho
