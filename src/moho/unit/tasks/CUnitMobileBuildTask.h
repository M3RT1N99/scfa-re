// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "moho/core/TypePool.h"
#include <cstddef>
#include <cstdint>

#include "scfa/core/containers/Rect2.h"
#include "moho/misc/Listener.h"
#include "moho/misc/WeakPtr.h"
#include "moho/task/CCommandTask.h"
#include "moho/unit/ECommandEvent.h"
#include "moho/unit/tasks/CBuildTaskHelper.h"
#include "moho/math/Quaternion.h"
#include "moho/math/Vector3.h"

namespace moho
{
  class CCommandTask;
  class CUnitCommand;
  class Entity;
  struct RUnitBlueprint;
  class Unit;

  /**
   * Runtime owner for mobile-build task command/listener lanes.
   */
  class CUnitMobileBuildTask : public CCommandTask, public Listener<ECommandEvent>
  {
  public:
    SCFA_TYPE_POOLED(
      CUnitMobileBuildTask
    ) // Added in our engine implementation (sim_TypePools): its own dense pool

    /**
     * Initializes detached mobile-build-task storage for reflection lanes: command/listener subobjects, build-helper
     * defaults, and build target placement/runtime weak-link state.
     */
    CUnitMobileBuildTask();

    /**
     * Initializes one dispatch-bound mobile-build task, binds command-listener lanes, resolves build placement from
     * footprint/cell coordinates, and primes runtime build-area/skirt caches.
     */
    CUnitMobileBuildTask(
      CCommandTask* dispatchTask,
      const RUnitBlueprint* blueprint,
      const moho::math::Vector3f& buildPosition,
      const moho::math::Quaternionf& buildOrientation,
      const moho::math::Vector3f& buildDirection
    );

    /**
     * Clears owner/build-unit state bits, commits dispatch result lane for
     * failed/interrupted completion, and tears down helper + weak-link lanes.
     */
    ~CUnitMobileBuildTask() override;

    /**
     * Allocates one mobile-build task object and forwards arguments into
     * dispatch-bound in-place construction.
     */
    [[nodiscard]] static CUnitMobileBuildTask* Create(
      CCommandTask* dispatchTask,
      const RUnitBlueprint* blueprint,
      const moho::math::Vector3f& buildPosition,
      const moho::math::Quaternionf& buildOrientation,
      const moho::math::Vector3f& buildDirection
    );

    // `CUnitMobileBuildTaskSerializer::Init`; see
    // `moho/unit/tasks/CUnitMobileBuildTaskSerializer.cpp`.
    static scfa::RType* sType;

    /**
     * Loads mobile-build-task state from an archive in binary lane order: the base `CCommandTask` sub-object and the
     * embedded `CBuildTaskHelper` by reflected type.
     */
    void MemberDeserialize(scfa::ReadArchive* archive);

    /**
     * MemberDeserialize` over the identical field set and order: the base sub-object and the build helper via reflected
     * `Write`; the command / blueprint pointer lanes via `RRef_*` + `WriteRawPointer(...
     */
    void MemberSerialize(scfa::WriteArchive* archive) const;

    /**
     * Mobile engineer build-task state machine (Preparing/Waiting/Starting/ Processing/Complete): clears obstructing
     * props, moves the builder into range, faces the target, spawns/adopts the seed unit.
     */
    int Execute() override;

    /** Re-seats the build order after the owning command was edited. */
    void OnEvent(ECommandEvent event) override;

  private:
    /**
     * Sphere-queries units on the build site for a live, being-built unit of the
     * target blueprint coincident with the build position (the "seed").
     */
    [[nodiscard]] Unit* FindExistingSeedUnitOnSite() const;

    /**
     * Box-queries OBSTRUCTSBUILDING props over the footprint; on a RebuildBonus id match binds the pending-build entity
     * (returns null), else returns the nearest obstructing prop to reclaim.
     */
    [[nodiscard]] Entity* FindObstructingPropToReclaim();

    /**
     * Added in our engine implementation (`EScfaSimFix::BuildFromReach`): the spot to build this building and the next
     * queued ones from (BuildReach.h). False when there is none.
     */
    [[nodiscard]] bool FindSpotInReach(moho::math::Vector3f& outSpot, bool useWholeMap) const;

    /**
     * Added in our engine implementation: whether the unit builds from the edge of its range now. Not when it flies,
     * nor when it can't for this building (kWalksUp).
     */
    [[nodiscard]] bool BuildsFromReach() const;

    /// Added in our engine implementation: a bit of mPlacementRetryCount, so that a save has it. There is no spot
    /// in reach, or something kept the engineer from it, so it walks up to the building as without BuildFromReach.
    static constexpr std::int32_t kWalksUp = 1 << 8;

  public:
    CBuildTaskHelper mBuildHelper;
    CUnitCommand* mCommand;
    const RUnitBlueprint* mBlueprint;
    moho::math::Vector3f mBuildPosition;
    moho::math::Quaternionf mBuildOrientation;
    moho::math::Vector3f mBuildDirection;
    std::int32_t mPlacementRetryCount; ///< how often it asked units to leave the place, and kWalksUp
    WeakPtr<Unit> mBuildUnit;
    WeakPtr<Entity> mPendingBuildEntity;
    scfa::Rect2i mBuildRect;
    scfa::Rect2f mBuildSkirt;
  };
} // namespace moho
