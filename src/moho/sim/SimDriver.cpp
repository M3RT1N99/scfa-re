// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
#include "SimDriver.h"

#include "moho/sim/ReplayTimeline.h"
#include "scfa/core/profiling/Profiler.h"
#include "platform/Interlocked.h"
#include "moho/core/PaceLog.h"
#include "moho/core/ThreadPlacement.h"
#include "legacy/math/X87Math.h"
#include "platform/X87Precision.h"

#include <chrono>
#include <algorithm>
#include <atomic>
#include <cfloat>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <exception>
#include <functional>
#include <limits>
#include <new>
#include <utility>
#include <vector>

#include "scfa/core/utils/SharedPtrUtils.h"
#include "moho/render/camera/CameraImpl.h"
#include "moho/app/WinApp.h"
#include "moho/net/CClientBase.h"
#include "moho/net/IClient.h"
#include "moho/audio/SAudioRequest.h"
#include "moho/entity/EntityId.h"
#include "moho/sim/UnitUpdateFill.h"
#include "moho/entity/SSTIEntityVariableData.h"
#include "moho/console/CConCommand.h"
#include "moho/misc/CZipFile.h"
#include "moho/misc/StartupHelpers.h"
#include "moho/misc/StatItem.h"
#include "moho/misc/Stats.h"
#include "moho/misc/TimeBar.h"
#include "moho/misc/CDecoder.h"
#include "moho/net/CClientManagerImpl.h"
#include "moho/net/LagControl.h"
#include "moho/net/NetConVars.h"
#include "moho/render/CDecalTypes.h"
#include "moho/sim/SSTIArmyConstantData.h"
#include "moho/sim/SSTIArmyVariableData.h"
#include "moho/unit/core/Unit.h"
#include "moho/misc/LaunchInfoBase.h"
#include "Sim.h"
#include "moho/sim/NumaNodeSearch.h"
#include "moho/sim/SimArchiveMode.h"
#include "moho/sim/SimKeyframe.h"
#include "legacy/thread/Mutex.h"
#include "legacy/thread/Thread.h"

using namespace moho;

namespace moho
{
  // Display-clock skew correction tuning (moho/misc/RuntimeTuningGlobals.cpp), read for the skew log.
  extern float wld_SkewRateAdjustBase;
  extern float wld_SkewRateAdjustMax;
} // namespace moho

namespace
{
  bool gSimInterlocked = false;

  // Issue-thread pacing, from CSimDriver::ThreadRun.
  constexpr unsigned int kCurrentThreadId = 0xFFFFFFFFu;
  constexpr std::uint32_t kIssueThreadTimeBarColor = 0xFF00FF00u;
  constexpr int kIssueThreadIdleWaitMs = 1000;
  constexpr std::uint32_t kMaxQueuedSyncPacketsBeforeStalling = 10u;
  constexpr int kMaxBeatsAheadOfExecuted = 98;
  // Added in our engine implementation (replay timeline): beats issued past the last one dequeued
  // while fast-forwarding.
  constexpr int kFastForwardLeadBeats = 20;
  constexpr int kMaxCatchUpBeats = 99;
  constexpr float kBlockedIssueGraceMs = 250.0f;
  // Added in our engine implementation, net_LogShownBeatMs only: when each beat was issued, by beat
  // number. Under mLock.
  constexpr int kIssuedAtSlots = 1024;
  constexpr int kIssueToShownLogBeats = 100;
  std::int64_t sIssuedAt[kIssuedAtSlots] = {};
  // Added in our engine implementation, net_AdaptiveLagMax only: what a player's own pauses add to
  // net_Lag. A pause raises it a step at once; a long quiet spell takes it back down a step at a
  // time. Under mLock.
  constexpr float kAdaptiveLagStepMs = 50.0f;
  constexpr float kAdaptivePauseOverBeatMs = 150.0f;
  constexpr float kAdaptiveLagRiseEveryMs = 5000.0f;
  constexpr float kAdaptiveLagHoldMs = 60000.0f;
  constexpr float kAdaptiveLagDecayEveryMs = 10000.0f;
  constexpr int kAdaptiveLagFirstBeat = 100;
  float sAdaptiveLagExtraMs = 0.0f;
  int sAdaptiveLastBeat = -1;
  std::int64_t sAdaptiveLastAt = 0;
  std::int64_t sAdaptiveChangedAt = 0;

  // Added in our engine implementation: set by the session before it creates its driver (see
  // SIM_SetSessionPacing). Read by that driver's issue thread.
  std::atomic<ESimSessionPacing> gDriverSessionPacing{ESimSessionPacing::Network};
  std::atomic<bool> gIssueWhilePaused{false};

  /// Added in our engine implementation: the beat lead the issue thread keeps for this session, or
  /// 0 (original pacing).
  [[nodiscard]] int SessionLeadBeats() noexcept
  {
    switch (gDriverSessionPacing.load(std::memory_order_relaxed)) {
    case ESimSessionPacing::Replay:
      return std::max(0, sim_ReplayLead);
    case ESimSessionPacing::Local:
      return std::max(0, sim_LocalLead);
    case ESimSessionPacing::Network:
      break;
    }
    return 0;
  }

  // Added in our engine implementation: the sim's own speed estimate (game seconds per real
  // second, from the median beat time) before `RATE_GameRateToSpeed` rounds it down to a whole
  // rate step.
  std::atomic<float> gLeadSimSpeedEstimate{0.0f};

  /**
   * Added in our engine implementation (wld_SkewCorrection): how far the beat on screen is behind
   * real time, for `CSimDriver::GetSimSpeed`.
   *
   * The divergence from real time is worked out for each tick taken off the sync queue. Beats
   * that do not advance a tick are a pause, and are not counted. Counting starts at the session's
   * first tick on screen; the app drops the long first frame of play before it from the frame
   * clock's window once that tick is shown (`WLD_TakeFrameClockReset`), so the ticks after it come
   * a tick apart. In a network session, with wld_PreciseSharedStart, the count is then measured
   * against the moment the last player's ready message left its sender, which every player times
   * alike (`CClientManagerImpl::EstimateSharedStartUs`): tick N is due that long after it on every
   * screen, so a player whose screen started late catches up instead of keeping the others'
   * screens that far ahead of its own, out of the input window.
   * Only the main thread touches it (`GetSyncData`, `GetSimSpeed`).
   */
  struct SkewClock
  {
    bool mStarted = false;
    bool mPausedSinceTick = false;
    std::int32_t mLastTick = 0;
    std::int64_t mLastTickCycles = 0;
    std::int64_t mNextLogCycles = 0;
    float mLagMs = 0.0f;              // clamped to +/- wld_SkewMaxLag: what the correction acts on
    float mDriftMs = 0.0f;            // unclamped: what actually happened, for the log
    bool mSharedStartPending = false; // network session: not measured against the shared start yet
    std::int32_t mFirstTick = 0;
    bool mCorrecting = false; // the display clock acts on it: wld_SkewCorrection, for every player of a network game
  };

  SkewClock gSkewClock;

  // Ticks after the first one the shared start may still be waited for (our own ready message can
  // leave after the first tick is on screen); past them the count stays on this client's own.
  constexpr std::int32_t kSharedStartWaitTicks = 50;

  /// A tick's length in ms at `simRate` (10 ticks a second at 0, x10 per 10 steps).
  [[nodiscard]] float TickMs(
    const int simRate
  )
  {
    return 100.0f / std::pow(10.0f, static_cast<float>(simRate) * 0.1f);
  }

  /// A lag within +/- wld_SkewMaxLag: what the correction acts on.
  [[nodiscard]] float ClampLag(
    const float lagMs
  )
  {
    const float maxLagMs = std::max(0.0f, wld_SkewMaxLag) * 1000.0f;
    return std::clamp(lagMs, -maxLagMs, maxLagMs);
  }

  /// The display-clock factor `WLD_GetSimRate` makes of a lag, for the log.
  [[nodiscard]] float SkewDisplayFactor(
    const float lagMs
  )
  {
    if (!gSkewClock.mCorrecting) {
      return 1.0f;
    }
    const float sample = std::pow(wld_SkewRateAdjustBase, lagMs / 100.0f);
    return std::max(1.0f / wld_SkewRateAdjustMax, std::min(wld_SkewRateAdjustMax, sample));
  }

  /// Network sessions: once the shared start is known, the tick just shown is measured against it.
  void ApplySharedStart(
    SkewClock& clock,
    const std::int32_t tick,
    const int simRate,
    CClientManagerImpl& manager
  )
  {
    if (tick - clock.mFirstTick > kSharedStartWaitTicks) {
      clock.mSharedStartPending = false;
      scfa::Logf("SkewClock: no shared start by tick %d; counting from this client's first tick", tick);
      return;
    }
    const std::int64_t sharedStartUs = manager.EstimateSharedStartUs(wld_SkewLog > 0);
    if (sharedStartUs == 0) {
      return;
    }
    clock.mSharedStartPending = false;
    const std::int64_t shownUs = NET_SteadyClockMicroseconds();
    const float tickMs = TickMs(simRate);
    const float lagMs = static_cast<float>(shownUs - sharedStartUs) * 0.001f - static_cast<float>(tick) * tickMs;
    clock.mLagMs = ClampLag(lagMs);
    clock.mDriftMs = lagMs;
    if (wld_SkewLog > 0) {
      scfa::Logf(
        "SkewClock: tick %d shown %+.3f s after the shared start, due at %+.3f s: lag %+.3f s",
        tick,
        static_cast<float>(shownUs - sharedStartUs) * 0.000001f,
        static_cast<float>(tick) * tickMs * 0.001f,
        lagMs * 0.001f
      );
    }
  }

  void LogSkewCorrection(
    const bool correcting,
    const std::int32_t tick
  )
  {
    if (wld_SkewCorrection == 0) {
      return;
    }
    scfa::Logf(
      "SkewClock: tick %d correction %s",
      tick,
      correcting ? "on, every player runs it"
                 : "waits: it needs a network game where every player announces it (net_PeerFeatures)"
    );
  }

  void UpdateSkewClock(
    const SSyncData& beat,
    const std::int64_t now,
    const int simRate,
    CClientManagerImpl* const sharedStartFrom,
    const bool correcting
  )
  {
    SkewClock& clock = gSkewClock;
    if (clock.mStarted && correcting != clock.mCorrecting) {
      LogSkewCorrection(correcting, beat.mCurTick);
      // The last player without it has left: what built up while it waited is not paid back in one go.
      if (correcting) {
        clock.mLagMs = 0.0f;
      }
    }
    clock.mCorrecting = correcting;
    if (!beat.mAdvanced) {
      clock.mPausedSinceTick = true;
      return;
    }

    if (!clock.mStarted || beat.mCurTick <= clock.mLastTick) {
      LogSkewCorrection(correcting, beat.mCurTick);
      clock = SkewClock{};
      clock.mCorrecting = correcting;
      clock.mStarted = true;
      clock.mLastTick = beat.mCurTick;
      clock.mLastTickCycles = now;
      clock.mNextLogCycles = now;
      clock.mFirstTick = beat.mCurTick;
      clock.mSharedStartPending = sharedStartFrom != nullptr;
      if (clock.mSharedStartPending) {
        ApplySharedStart(clock, beat.mCurTick, simRate, *sharedStartFrom);
      } else if (wld_SkewLog > 0) {
        scfa::Logf("SkewClock: counting from tick %d, this client's first tick on screen", beat.mCurTick);
      }
      return;
    }

    if (!clock.mPausedSinceTick) {
      const float elapsedMs = scfa::time::CyclesToMilliseconds(now - clock.mLastTickCycles);
      const float errorMs = elapsedMs - static_cast<float>(beat.mCurTick - clock.mLastTick) * TickMs(simRate);
      clock.mLagMs = ClampLag(clock.mLagMs + errorMs);
      clock.mDriftMs += errorMs;
    }
    clock.mPausedSinceTick = false;
    clock.mLastTick = beat.mCurTick;
    clock.mLastTickCycles = now;
    if (clock.mSharedStartPending && sharedStartFrom != nullptr) {
      ApplySharedStart(clock, beat.mCurTick, simRate, *sharedStartFrom);
    }

    if (wld_SkewLog > 0 && now >= clock.mNextLogCycles) {
      scfa::Logf(
        "SkewClock: tick %d lag %+.3f s (unclamped %+.3f s), display speed x%.3f, sim rate %d, correction %s",
        beat.mCurTick,
        clock.mLagMs * 0.001f,
        clock.mDriftMs * 0.001f,
        SkewDisplayFactor(clock.mLagMs),
        simRate,
        clock.mCorrecting ? "on" : "off"
      );
      clock.mNextLogCycles = now + scfa::time::MillisecondsToCycles(static_cast<float>(wld_SkewLog) * 1000.0f);
    }
  }

  // Sim bootstrap, from CSimDriver::ThreadCreateSim.
  constexpr std::uint32_t kSimThreadTimeBarColor = 0xFFFF0000u;
  constexpr unsigned int kSimCommandMessageUpperBound = 0x32u;

  /**
   * Confines the sim thread to a single NUMA node when `/NUMA` is on, so its working set stays on one memory
   * controller.
   */
  void PinThisThreadToOneNumaNodeIfRequested()
  {
    if (!moho::CFG_GetArgOption("/NUMA", 0, nullptr)) {
      return;
    }

    OSVERSIONINFOW versionInfo{};
    versionInfo.dwOSVersionInfoSize = sizeof(versionInfo);
    // Deprecated since Windows 8.1; kept so what the /NUMA pin reads doesn't change.
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
    if (!GetVersionExW(&versionInfo) || versionInfo.dwPlatformId != VER_PLATFORM_WIN32_NT) {
#pragma clang diagnostic pop
      return;
    }
    if (versionInfo.dwMajorVersion < 5) {
      return;
    }
    if (versionInfo.dwMajorVersion == 5 && versionInfo.dwMinorVersion == 0) {
      return;
    }
    if (versionInfo.dwMajorVersion == 5 && versionInfo.dwMinorVersion == 1) {
      // XP needs Service Pack 2 or later for the NUMA queries.
      const wchar_t* const servicePack = std::wcsstr(versionInfo.szCSDVersion, L"Service Pack ");
      if (servicePack == nullptr || servicePack[13] < L'2') {
        return;
      }
    }

    DWORD_PTR processAffinity = 0;
    DWORD_PTR systemAffinity = 0;
    if (!GetProcessAffinityMask(GetCurrentProcess(), &processAffinity, &systemAffinity)) {
      return;
    }

    SYSTEM_INFO systemInfo{};
    GetSystemInfo(&systemInfo);

    // Walk processors until one reports a node whose mask overlaps the first
    // core this process is allowed to use; that node is the one to sit on.
    const auto nodeOf = [](const std::uint8_t processor, std::uint8_t* const node) {
      UCHAR value = 0;
      const bool ok = GetNumaProcessorNode(processor, &value) != FALSE;
      *node = value;
      return ok;
    };
    const auto maskOf = [](const std::uint8_t node, std::uint64_t* const mask) {
      ULONGLONG value = 0;
      const bool ok = GetNumaNodeProcessorMask(node, &value) != FALSE;
      *mask = value;
      return ok;
    };
    const ULONGLONG nodeMask =
      FindNumaNodeMask(systemInfo.dwNumberOfProcessors, static_cast<std::uint64_t>(processAffinity), nodeOf, maskOf);

    ULONGLONG chosenMask = nodeMask;
    if (moho::CFG_GetArgOption("/NUMAbad", 0, nullptr)) {
      chosenMask = ~nodeMask & static_cast<ULONGLONG>(processAffinity);
    }

    // Pin to the second core of that node when it has one, which keeps the sim
    // off whichever core the main thread already owns.
    int seen = 0;
    for (int processor = 0; processor < 32; ++processor) {
      if ((chosenMask & (1ull << processor)) == 0) {
        continue;
      }
      if (seen == 1) {
        (void)SetThreadAffinityMask(GetCurrentThread(), static_cast<DWORD_PTR>(1) << processor);
        return;
      }
      ++seen;
    }
  }
  StatItem* gEngineStatSimSync = nullptr;

  /**
   * Compares two 4x4 matrices element by element. Float `==`, not a bit compare: -0.0f and +0.0f count as equal, and a
   * NaN anywhere makes the matrices unequal even against itself.
   */
  [[nodiscard]] bool AreGalMatricesEqual(
    const scfa::gal::Matrix& lhs,
    const scfa::gal::Matrix& rhs
  ) noexcept
  {
    for (int row = 0; row < 4; ++row) {
      for (int column = 0; column < 4; ++column) {
        if (lhs.r[row][column] != rhs.r[row][column]) {
          return false;
        }
      }
    }
    return true;
  }

  /**
   * Compares the camera lanes that `CSimDriver::SetGeomCams` actually tests: transform orientation and position, then
   * the projection and view matrices.
   */
  bool AreGeomCameraVectorsEqual(
    const fa::vector<GeomCamera3>& lhs,
    const fa::vector<GeomCamera3>& rhs
  )
  {
    if (lhs.size() != rhs.size()) {
      return false;
    }

    for (std::size_t i = 0; i < lhs.size(); ++i) {
      const GeomCamera3& a = lhs[i];
      const GeomCamera3& b = rhs[i];

      if (!(a.tranform.orient_ == b.tranform.orient_) || !(a.tranform.pos_ == b.tranform.pos_)) {
        return false;
      }
      if (!AreGalMatricesEqual(a.projection, b.projection) || !AreGalMatricesEqual(a.view, b.view)) {
        return false;
      }
    }

    return true;
  }

  /**
   * Converts a game-rate multiplier to the integer speed setting, `floor(10 * log10(rate))` - the inverse of
   * WLD_GetSimRate's `pow(10, speed * 0.1f)`.
   */
  int RATE_GameRateToSpeed(
    const float rate
  )
  {
    // `log(rate) / log(10.0)` with both logarithms on the x87 stack, times
    // 10.0f, stored to float.
    const float speed = fa::IntrinsicLnQuotient(rate, 10.0) * 10.0f;

    // Floor as `frndint`, then -1 when the value is below (or unordered with)
    // its nearest integer, added to the `fistp`.
    const float nearest = std::nearbyint(speed);
    const auto whole = static_cast<std::uint32_t>(fa::RoundToInt(nearest));
    const std::uint32_t borrow = (speed < nearest || std::isunordered(speed, nearest)) ? 1u : 0u;
    return static_cast<int>(whole - borrow);
  }

  /**
   * Scope timer charged to one engine stat: remembers the `StatItem`, starts a
   * cycle timer, and on scope exit adds the elapsed microseconds to the stat's
   * integer value. `FinalizeSyncDispatchLocked` scopes one around `Sim::Sync`
   * ("Sim_Sync"), the original `ExecuteDispatchStepLocked` body one around
   * `UpdateStates` ("Sim_Dispatch"); both inline the constructor and the
   * destructor, whose out-of-line copies are below.
   */
  class ScopedStatTimer
  {
  public:
    /**
     * Stores the stat item and starts the timer. Zero
     * references: both users inline it.
     */
    explicit ScopedStatTimer(
      StatItem* const stat
    )
      : mStat(stat)
      , mTimer()
    {}

    /**
     * `ElapsedCycles` -> `CyclesToMicroseconds`, then `lock xadd` of the low
     * word into `mStat->mPrimaryValueBits`; no null test on the stat.
     */
    ~ScopedStatTimer()
    {
      (void)mStat->AddPrimaryBits(scfa::time::CyclesToMicroseconds(mTimer.ElapsedCycles()));
    }

    ScopedStatTimer(const ScopedStatTimer&) = delete;
    ScopedStatTimer& operator=(const ScopedStatTimer&) = delete;

  private:
    StatItem* mStat;
    scfa::time::Timer mTimer;
  };

  bool IsZeroDigest(
    const scfa::MD5Digest& digest
  )
  {
    return digest.vals[0] == 0 && digest.vals[1] == 0 && digest.vals[2] == 0 && digest.vals[3] == 0;
  }

  // Added in our engine implementation (multiplayer saves, issue #575): a save asked for at a beat, held aside until
  // that beat (see CSimDriver::RequestSaveGameAtBeat). One driver runs a game at a time; the driver field says whose
  // it is. Read and written under that driver's `mLock`.
  struct SBeatSave
  {
    const CSimDriver* driver{nullptr};
    moho::ISaveRequest* request{nullptr};
    std::int32_t beat{0};
    // Set instead of a beat (issue #580): saved before the first dispatch it says yes to.
    std::function<bool(std::int32_t)> when;
  };
  SBeatSave sBeatSave;
  // Added in our engine implementation (issue #575): the launch the running game's driver was made with. The driver
  // drops its own once the sim is built (Sim::Create below) and a multiplayer session keeps none, so a multiplayer
  // save reads this copy. One driver runs a game at a time; main thread.
  struct SKeptLaunch
  {
    const CSimDriver* driver{nullptr};
    std::shared_ptr<LaunchInfoBase> launch;
  };
  SKeptLaunch sKeptLaunch;
  // The beat the queued request was promoted for, or -1 for an ordinary save. Under the same lock.
  std::int32_t sPromotedBeat = -1;
  // Whether it was promoted by its `when` (a save at a cut, issue #580), which can't wait for a cinematic to end.
  bool sPromotedByWhen = false;

  /// Ends a held request that will never be saved: its `Save` frees it.
  void FailBeatSave(
    moho::ISaveRequest* const request,
    const char* const why
  )
  {
    if (request == nullptr) {
      return;
    }
    moho::SSaveGameDispatchData data{};
    data.useSuggestedName = false;
    data.saveName = why;
    request->Save(data);
  }
} // namespace

/** Builds an empty sync publication packet. */
SSyncData::SSyncData() = default;

/**
 * Releases the owned stream pointer and the four shared-pointer lanes explicitly, then lets the compiler-generated
 * member teardown destroy the vectors and strings.
 */
SSyncData::~SSyncData()
{
  mBeatDebugCanvas.reset();
  mTickDebugCanvas.reset();
  mSimResources.reset();
  mTerrainUpdate.reset();
  delete mStream;
  mStream = nullptr;
}

void SSyncData::QueuePendingCommandEventRemoval(
  const CmdId commandId
)
{
  mPendingCommandEventRemovals.push_back(commandId);
}

/**
 * Appends one unit-create sync packet to `syncData->mNewUnits` and returns
 * the inserted element pointer.
 */
SCreateUnitParams* moho::QueueCreateUnitParams(
  SSyncData* const syncData,
  const SCreateUnitParams& params
)
{
  if (!syncData) {
    return nullptr;
  }

  syncData->mNewUnits.push_back(params);
  if (syncData->mNewUnits.empty()) {
    return nullptr;
  }

  return &syncData->mNewUnits.back();
}

/**
 * Appends one default `SEntityVariableUpdateEntry` to `syncData->mEntityUpdates` (header word 0xF0000000 +
 * default-constructed `SSTIEntityVariableData`).
 */
SEntityVariableUpdateEntry* moho::QueueEntityVariableUpdate(
  SSyncData* const syncData,
  const EntId entityId,
  const SSTIEntityVariableData& variableData
)
{
  if (!syncData) {
    return nullptr;
  }

  // Changed in our engine implementation (sim_SyncBuildOnce): the same record,
  // written once.
  if (sim_SyncBuildOnce) {
    return &syncData->mEntityUpdates.emplace_back(entityId, variableData);
  }

  syncData->mEntityUpdates.push_back(SEntityVariableUpdateEntry{});
  if (syncData->mEntityUpdates.empty()) {
    return nullptr;
  }

  SEntityVariableUpdateEntry& stored = syncData->mEntityUpdates.back();
  stored.mEntityId = entityId;
  stored.mVariableData = variableData;
  return &stored;
}

namespace moho
{
  /**
   * One replicated unit-variable update record queued onto
   * `SSyncData::mUnitUpdates` by the `Unit` / `ReconBlip` overrides of
   * `SyncInterface`.
   *
   * This is the named-field owner of the `SSyncData::mUnitUpdates` element
   * layout (the trailing word is `mReconFlags`, not opaque tail bytes).
   */
} // namespace moho

namespace moho
{
} // namespace moho

/**
 * Appends one default `SUnitVariableUpdateEntry` to `syncData->mUnitUpdates` (header word 0xF0000000 in `mEntityId` +
 * default-constructed `SSTIUnitVariableData`).
 */
moho::SUnitVariableUpdateEntry* moho::QueueUnitVariableUpdate(
  SSyncData* const syncData,
  const EntId entityId,
  const SSTIUnitVariableData& variableData
)
{
  if (!syncData) {
    return nullptr;
  }

  // Changed in our engine implementation (sim_SyncBuildOnce): the same record,
  // written once.
  if (sim_SyncBuildOnce) {
    return &syncData->mUnitUpdates.emplace_back(entityId, variableData);
  }

  // Changed in our engine implementation (sim_SyncInPlace): the same record without building and
  // copying a default one.
  if (sim_SyncInPlace) {
    SUnitVariableUpdateEntry& entry = syncData->mUnitUpdates.emplace_back();
    entry.mEntityId = entityId;
    entry.mVariableData = variableData;
    return &entry;
  }

  SUnitVariableUpdateEntry defaultEntry{};
  defaultEntry.mEntityId = ToRaw(EEntityIdSentinel::Invalid);
  // VC8's push-default lane is `_Insert_n(end(), 1, value)`, which is
  // fa::vector<T>::insert -- see the address block on that member.
  SUnitVariableUpdateEntry* const stored =
    syncData->mUnitUpdates.insert(syncData->mUnitUpdates.end(), 1u, defaultEntry);
  if (stored == nullptr) {
    return nullptr;
  }

  stored->mEntityId = entityId;
  stored->mVariableData = variableData;
  return stored;
}

void moho::SetUnitUpdateReconFlags(
  SUnitVariableUpdateEntry* const entry,
  const std::int32_t reconFlags
) noexcept
{
  if (entry != nullptr) {
    entry->mReconFlags = reconFlags;
  }
}

/** Drains every live sync-data payload via `DrainLiveRingBufferRange` (deleting each queued `SSyncData*`). */
SSyncDataQueue::~SSyncDataQueue()
{
  DrainLiveRingBufferRange();
}

void SSyncDataQueue::DrainLiveRingBufferRange() noexcept
{
  for (auto it = mSyncdat.begin(); it != mSyncdat.end(); ++it) {
    SSyncData*& payload = *it;
    if (payload != nullptr) {
      delete payload;
      payload = nullptr;
    }
  }
}

bool SSyncDataQueue::Empty() const
{
  return mSyncdat.empty();
}

/**
 * Appends one sync-data payload. `CSimDriver::Sync` reaches this's tail, immediately before it signals the availability
 * event. A null payload throws rather than being dropped.
 */
void SSyncDataQueue::PushBack(
  SSyncData* data
)
{
  scfa::EnsurePtrContainerPushBackInputNotNull(data);
  mSyncdat.push_back(data);
}

SSyncData* SSyncDataQueue::PopFront()
{
  if (mSyncdat.empty()) {
    return nullptr;
  }

  SSyncData* const front = mSyncdat.front();
  mSyncdat.pop_front();
  return front;
}

void SSyncDataQueue::ClearAndDelete()
{
  while (!Empty()) {
    delete PopFront();
  }
}

/**
 * Per-T named free helper that captures the engine-instantiated MSVC8 body of `boost::ptr_sequence_adapter<
 * std::deque<SSyncData*> >::pop_front`. Binary semantics, preserved 1:1: 1.
 */
SSyncData* moho::PopFrontSSyncDataPtrDeque(
  SSyncDataQueue& queue
)
{
  if (queue.Empty()) {
    throw scfa::BadPtrContainerOperation("pop_front() called on empty list");
  }

  return queue.PopFront();
}

/** `boost::scoped_ptr<CMarshaller>` as this constructor instantiates it. `mMarshaller.reset(...)` is inlined. */
CSimDriver::CSimDriver(
  fa::auto_ptr<scfa::Stream> stream,
  fa::auto_ptr<CClientManagerImpl> clientManager,
  const std::shared_ptr<LaunchInfoBase>& launchInfo,
  const uint32_t commandSourceId
)
  : mSim()
  , mClientManager(clientManager)
  , mStream(stream)
  , mLaunchInfo(launchInfo)
  , mCommandSourceId(commandSourceId)
  , mLastDequeuedBeat(-1)
  , mDispatchBeat(1)
  , mNextIssueBeat(1)
  , mMarshaller()
  , mDecoder()
  , mSimThread(nullptr)
  , mOutstandingRequests(1)
  , mConnectionEvent(nullptr)
  , mLastSyncCycleTime(0)
  , mStopSimThread(false)
  , mFirstCommandCycleTime(0)
  , mSimBusy(false)
  , mCreateSimThread(nullptr)
  , mStopCreateSimThread(false)
  , mState(EDriverState::Startup)
  , mSyncDataQueue{}
  , mSyncDataAvailableEvent(nullptr)
  , mInterlockedMode(gSimInterlocked)
  , mInterlockRefCount(0)
  , mPendingSyncFilter{}
  , mActiveSyncFilter{}
  , mSaveGameRequest(nullptr)
  , mWantsToSave(false)
  , mSaveRequestUsesSuggestedName(false)
  , mPendingSaveName{}
  , mSimSpeedSamples{}
  , mCurrentSimRate(10)
{
  // Replay sessions carry mOriginalSource = -1 (spectator); seeding with the
  // command-source id instead put 255 into the sync filter, which DoBeat then
  // stored as the session focus army and every userArmies[255] reader crashed
  // on. The active filter stays default (-1) until the first sync adopts it.
  const std::int32_t originalSource = launchInfo ? launchInfo->mCommandSources.mOriginalSource : -1;
  mPendingSyncFilter.focusArmy = originalSource;
  sKeptLaunch = SKeptLaunch{this, launchInfo}; // Added in our engine implementation (issue #575)

  mConnectionEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  mSyncDataAvailableEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);

  mClientManager->SelectEvent(mConnectionEvent);

  // Added in our engine implementation (issue #275): 0 unless this client took its
  // seat back from a save.
  mDispatchBeat += mClientManager->RejoinSkippedBeats();

  mMarshaller.reset(new CMarshaller(mClientManager.get()));
  mMarshaller->SetCommandSource(mCommandSourceId);

  mCreateSimThread = new fa::thread([this]() {
    ThreadCreateSim();
  });
}

// Added in our engine implementation (issue #575).
std::shared_ptr<LaunchInfoBase> CSimDriver::GetLaunchInfo() const
{
  return sKeptLaunch.driver == this ? sKeptLaunch.launch : mLaunchInfo;
}

/**
 * `boost::checked_delete<T>`, which `~scoped_ptr<T>` runs on the members below. Inlined here as
 * `~T(); operator delete`; the out-of-line copies are not referenced: Shuts the driver down and closes its two events.
 */
CSimDriver::~CSimDriver()
{
  ShutDown();

  if (sKeptLaunch.driver == this) {
    sKeptLaunch = SKeptLaunch{}; // Added in our engine implementation (issue #575)
  }

  // Added in our engine implementation (issue #575): a save held for a beat this
  // game never reached.
  if (sBeatSave.driver == this) {
    moho::ISaveRequest* const held = sBeatSave.request;
    sBeatSave = {};
    FailBeatSave(held, "the game ended before the save's beat");
  }

  if (mConnectionEvent) {
    CloseHandle(mConnectionEvent);
    mConnectionEvent = nullptr;
  }

  if (mSyncDataAvailableEvent) {
    CloseHandle(mSyncDataAvailableEvent);
    mSyncDataAvailableEvent = nullptr;
  }

  mSyncDataQueue.ClearAndDelete();
}

void CSimDriver::JoinAndDeleteThread(
  fa::thread*& thread
)
{
  if (!thread) {
    return;
  }

  thread->join();
  delete thread;
  thread = nullptr;
}

// Shared tail extracted from SetArmyIndex/DisconnectClients/command wrappers.
// First transition to "active" stamps the cycle timer and signals mConnectionEvent.
void CSimDriver::MarkFirstConnectionActivityLocked()
{
  if (mFirstCommandCycleTime != 0) {
    return;
  }

  mFirstCommandCycleTime = mTimer.ElapsedCycles();
  if (mConnectionEvent) {
    SetEvent(mConnectionEvent);
  }
}

/**
 * Unlocks the driver mutex, serializes Sim state into the request archive,
 * records success/failure completion payload, then relocks and signals waiters.
 */
void CSimDriver::PreparePendingSaveRequestLocked(
  fa::mutex::scoped_lock& lock
)
{
  if (!mSaveGameRequest) {
    return;
  }

  // Added in our engine implementation (issue #575): a save for a beat is only good at that beat; another save in
  // the way can make it late.
  const std::int32_t promotedBeat = std::exchange(sPromotedBeat, -1);
  if (promotedBeat >= 0 && mDispatchBeat != promotedBeat) {
    mPendingSaveName = "the save's beat had already passed";
    mSaveRequestUsesSuggestedName = false;
    mWantsToSave = true;
    if (--mOutstandingRequests == 0) {
      mLastSyncCycleTime = mTimer.ElapsedCycles();
    }
    if (mConnectionEvent) {
      SetEvent(mConnectionEvent);
    }
    return;
  }

  // Added in our engine implementation (issue #578): a campaign refuses saves while a cinematic plays. A save for a
  // beat (a multiplayer save) then waits for the first beat after it that the sim will save; every player's sim is
  // the same, so every player's game saves that same beat. It gives up after kMaxCinematicWaitBeats.
  if (promotedBeat >= 0 && !std::exchange(sPromotedByWhen, false)) {
    lock.unlock();
    const bool refused = mSim->SaveRefusedNow();
    lock.lock();
    constexpr std::int32_t kMaxCinematicWaitBeats = 6000; // ten minutes of game time
    static std::int32_t sCinematicWaitFrom = -1;
    if (refused && (sCinematicWaitFrom < 0 || mDispatchBeat - sCinematicWaitFrom < kMaxCinematicWaitBeats)) {
      if (sCinematicWaitFrom < 0) {
        sCinematicWaitFrom = mDispatchBeat;
        scfa::Logf("SAVE: a cinematic is playing at beat %d; the save waits for it to end", mDispatchBeat);
      }
      if (sBeatSave.driver != this) {
        sBeatSave = {};
        sBeatSave.driver = this;
        sBeatSave.request = mSaveGameRequest;
        sBeatSave.beat = mDispatchBeat + 1;
        mSaveGameRequest = nullptr;
        if (--mOutstandingRequests == 0) {
          mLastSyncCycleTime = mTimer.ElapsedCycles();
        }
        if (mConnectionEvent) {
          SetEvent(mConnectionEvent);
        }
        return;
      }
    }
    if (sCinematicWaitFrom >= 0 && !refused) {
      scfa::Logf("SAVE: the cinematic ended; saving at beat %d", mDispatchBeat);
    }
    sCinematicWaitFrom = -1;
  }

  lock.unlock();
  try {
    scfa::WriteArchive* const archive = mSaveGameRequest->GetArchive();
    mSim->SaveState(archive);
    gSimExactArchive.store(false); // Added in our engine implementation (replay keyframes)
    mPendingSaveName.clear();
    mSaveRequestUsesSuggestedName = true;
  } catch (const std::exception& ex) {
    mPendingSaveName = ex.what();
    mSaveRequestUsesSuggestedName = false;
  } catch (...) {
    mPendingSaveName.clear();
    mSaveRequestUsesSuggestedName = false;
  }
  gSimExactArchive.store(false); // the throwing paths above too
  lock.lock();

  mWantsToSave = true;
  if (--mOutstandingRequests == 0) {
    mLastSyncCycleTime = mTimer.ElapsedCycles();
  }
  if (mConnectionEvent) {
    SetEvent(mConnectionEvent);
  }
}

/**
 * Unlocks the driver mutex, runs one `Sim::Sync` publish pass, relocks,
 * verifies historical checksums when available, and enqueues the sync packet.
 */
void CSimDriver::FinalizeSyncDispatchLocked(
  fa::mutex::scoped_lock& lock
)
{
  mActiveSyncFilter.CopyFrom(mPendingSyncFilter);

  lock.unlock();

  // The time-bar section and the stat timer live in one scope around
  // `Sim::Sync`; both are torn down (timer first) before the driver lock is
  // re-taken.
  SSyncData* syncData = nullptr;
  {
    SCFA_PROFILE_ZONE_NAMED("SyncDispatch::SimSync");
    CTimeBarSection timebar("Sim - Sync");
    if (gEngineStatSimSync == nullptr) {
      gEngineStatSimSync = GetEngineStats()->GetItem3("Sim_Sync");
      if (gEngineStatSimSync != nullptr) {
        (void)gEngineStatSimSync->Release(1);
      }
    }

    ScopedStatTimer syncTimer(gEngineStatSimSync);
    mSim->Sync(mActiveSyncFilter, syncData);
  }

  // Added in our engine implementation (replay keyframes): the opening sync of
  // a restored sim.
  if (SIM_KeyframeRestore() != nullptr) {
    SIM_FinishKeyframeRestore(*mSim);
  }

  lock.lock();

  const int32_t currentBeat = static_cast<int32_t>(mSim->mCurBeat);
  const int32_t syncBeat = syncData->mCurBeat;

  const int32_t oldestRetainedBeat = currentBeat - 128;
  if (syncBeat >= oldestRetainedBeat && syncBeat < currentBeat) {
    SCFA_PROFILE_ZONE_NAMED("SyncDispatch::VerifyChecksum");
    const scfa::MD5Digest& expectedDigest = mSim->mSimHashes[syncBeat & 0x7F];
    if (!IsZeroDigest(expectedDigest)) {
      mMarshaller->VerifyChecksum(expectedDigest, syncBeat);
    }
  }

  const bool hasBlockingSyncState = syncData->mPausedBy != -1 || syncData->mGameOver;
  if (mSimBusy != hasBlockingSyncState) {
    mSimBusy = hasBlockingSyncState;
    if (!hasBlockingSyncState) {
      mLastSyncCycleTime = mTimer.ElapsedCycles();
    }
    SetEvent(mConnectionEvent);
  }

  mSyncDataQueue.PushBack(syncData);

  if (mSyncDataAvailableEvent) {
    SetEvent(mSyncDataAvailableEvent);
  }
}

/**
 * Runs one dispatch beat, then executes sync publication and sim-rate sampling. Game version 3835's exe jumped from
 * here into FAF's old desync fix (the same body plus tick bookkeeping for its quit handshake).
 */
void CSimDriver::ExecuteDispatchStepLocked(
  fa::mutex::scoped_lock& lock
)
{
  SCFA_PROFILE_ZONE_NAMED("SimTick");
  const int32_t beatToDispatch = mDispatchBeat;
  ++mDispatchBeat;

  scfa::time::Timer dispatchTimer;

  lock.unlock();
  {
    SCFA_PROFILE_ZONE_NAMED("SimTick::UpdateStates");
    mClientManager->UpdateStates(beatToDispatch);
  }
  lock.lock();

  {
    SCFA_PROFILE_ZONE_NAMED("SimTick::SyncDispatch");
    FinalizeSyncDispatchLocked(lock);
  }
  SCFA_PROFILE_FRAME("Sim Beat");

  if (mSimBusy) {
    return;
  }

  const float dispatchDurationMs = static_cast<float>(dispatchTimer.ElapsedMilliseconds());
  mSimSpeedSamples.Append(dispatchDurationMs);
  PACE_SimTick(dispatchDurationMs); // Added in our engine implementation

  const float medianDispatchMs = mSimSpeedSamples.Median();
  if (!(medianDispatchMs > 0.0f)) {
    return;
  }

  const float simRateEstimate = (1000.0f / medianDispatchMs) * 0.1f;
  // Added in our engine implementation (sim_ReplayLead / sim_LocalLead): the unrounded estimate, for
  // the display clock.
  gLeadSimSpeedEstimate.store(simRateEstimate, std::memory_order_relaxed);
  const int updatedSimRate = RATE_GameRateToSpeed(simRateEstimate);
  if (updatedSimRate != mCurrentSimRate) {
    mCurrentSimRate = updatedSimRate;

    // This is a measurement of how fast this client *can* run -- the debug
    // readout below calls it "max speed", and `SessionStartup` reports the same
    // lane to the lobby as `maxSP`. It is published as this client's capability
    // through `CLIMSG_IntParam`, which every peer stores in `CClientBase::
    // mSimRate`; `CClientManagerImpl::GetSimRate` then takes the min across
    // clients so the session paces to the slowest machine.
    //
    // It must NOT go through `SetSimRate`, which broadcasts
    // `CLIMSG_AdjustSimSpeed` and overwrites `mGameSpeed` -- the *requested*
    // game speed. Feeding a measurement into that request built a feedback
    // loop: a fast dispatch raised the requested speed, the higher speed made
    // dispatch faster still, and the request ran away (observed climbing
    // 2, 53, 61, 81, 94 ...). `GetSimRate` then returned
    // min(runaway mGameSpeed, mSimRate's default 50) = 50, giving
    // `simRateScale` 100000 and 0.0010 ms per beat, which is why the sim ran
    // about eleven times real time.
    mClientManager->BroadcastIntParam(updatedSimRate);
  }
}

/**
 * Returns the associated client manager instance.
 */
CClientManagerImpl* CSimDriver::GetClientManager()
{
  return mClientManager.get();
}

/**
 * Returns the manual-reset event used for sync-data availability.
 */
HANDLE CSimDriver::GetSyncDataAvailableEvent()
{
  return mSyncDataAvailableEvent;
}

/**
 * Updates the pending sync-filter focus army and marks first connection activity when it changes.
 */
void CSimDriver::SetArmyIndex(
  const int armyIndex
)
{
  fa::mutex::scoped_lock lock(mLock);
  if (mPendingSyncFilter.focusArmy == armyIndex) {
    return;
  }

  mPendingSyncFilter.focusArmy = armyIndex;
  MarkFirstConnectionActivityLocked();
}

void CSimDriver::SetPendingFocusArmyRaw(
  const std::int32_t focusArmy
) noexcept
{
  mPendingSyncFilter.focusArmy = focusArmy;
}

/**
 * Updates the pending sync-filter option flag.
 */
void CSimDriver::SetSyncFilterOptionFlag(
  const bool value
)
{
  fa::mutex::scoped_lock lock(mLock);
  mPendingSyncFilter.optionFlag = value;
}

/**
 * Replaces pending sync-filter cameras only when content differs.
 */
void CSimDriver::SetGeomCams(
  const fa::vector<GeomCamera3>& geoCams
)
{
  fa::mutex::scoped_lock lock(mLock);
  if (!AreGeomCameraVectorsEqual(mPendingSyncFilter.geoCams, geoCams)) {
    mPendingSyncFilter.geoCams = geoCams;
  }
}

void CSimDriver::SetSyncFilterMaskA(
  const SSyncFilterMaskBlock& block
)
{
  fa::mutex::scoped_lock lock(mLock);
  (void)mPendingSyncFilter.maskA.Equals(&block);
}

/**
 * Replaces pending sync-filter mask block B when the incoming block differs.
 */
void CSimDriver::SetSyncFilterMaskB(
  const SSyncFilterMaskBlock& block
)
{
  fa::mutex::scoped_lock lock(mLock);
  if (mPendingSyncFilter.maskB.Equals(&block)) {
    return;
  }

  CopySyncFilterMaskPayload(mPendingSyncFilter.maskB, block);
}

/**
 * Disconnects all clients and marks first connection activity.
 */
void CSimDriver::DisconnectClients()
{
  fa::mutex::scoped_lock lock(mLock);
  mClientManager->Disconnect();
  MarkFirstConnectionActivityLocked();
}

/**
 * Stops worker threads, shuts down the sim, and releases the live sim object.
 */
void CSimDriver::ShutDown()
{
  fa::mutex::scoped_lock lock(mLock);

  if (mSimThread) {
    mStopSimThread = true;
    if (mConnectionEvent) {
      SetEvent(mConnectionEvent);
    }

    lock.unlock();
    JoinAndDeleteThread(mSimThread);
    lock.lock();
  }

  if (mCreateSimThread) {
    mStopCreateSimThread = true;
    mStateChanged.notify_all();

    while (mState != EDriverState::Stopped && mState != EDriverState::Failed) {
      lock.unlock();
      PerformNextEvent();
      lock.lock();
    }

    lock.unlock();
    JoinAndDeleteThread(mCreateSimThread);
    lock.lock();
  }

  if (mSim) {
    // Shutdown, then one last sync pass, and only then the delete. The sync
    // pass is not bookkeeping - it is what retires the commands. Shutdown
    // destroys every unit, but a command only leaves `CCommandDB::commands`
    // when `RefreshPublishedCommandEvent` finds its live-unit set empty and
    // deletes it, and the only thing that runs that over the map is
    // `CCommandDB::PublishSyncData`, reached from `Sim::Sync`. Without it every
    // order still standing at quit outlived the map, and `~CCommandDB` met its
    // own "isn't empty" Die - so ending a game with any unit under orders
    // killed the process on the way out instead of returning to the front end.
    mSim->Shutdown();
    FinalizeSyncDispatchLocked(lock);
    mSim.reset();
  }
}

/**
 * Body of the bootstrap thread the constructor starts. Builds the simulation from the launch info, hands the command
 * stream to a fresh decoder and registers it with the client manager, starts the issue thread.
 */
void CSimDriver::ThreadCreateSim()
{
  PinThisThreadToOneNumaNodeIfRequested();
  PlaceCurrentThread(EThreadRole::Sim);
  tIsSimThread = true; // Added in our engine implementation, see SimThreadRole.h

  // The sim runs at reduced x87 precision so its arithmetic is bit-identical
  // on every machine in the game.
  platform::SetX87PrecisionControl(_PC_24);
  scfa::SetThreadName(kCurrentThreadId, "Sim");
  TIME_SetTimeBarColor(kSimThreadTimeBarColor);

  // A throwing Sim::Create is logged and leaves `mSim` empty, which parks the
  // driver in Failed below (std::exception).
  try {
    const CZipFileReadScope archives;
    mSim.reset(Sim_Create_exxt(mLaunchInfo));
  } catch (const std::exception& error) {
    scfa::Logf("Sim::Create() blew up: %s", error.what());
  }

  // The launch info was only needed to build the sim; the sim owns whatever it
  // kept from it.
  mLaunchInfo = std::shared_ptr<LaunchInfoBase>{};

  if (!mSim) {
    fa::mutex::scoped_lock lock(mLock);
    SetStateAndNotify(EDriverState::Failed);
    return;
  }

  // The decoder takes the command stream and replays it into the sim.
  mDecoder.reset(new CDecoder(mSim.get(), mStream, mSim->mRules, mSim->mLuaState));
  mClientManager->PushReceiver(0u, kSimCommandMessageUpperBound, mDecoder.get());

  fa::mutex::scoped_lock lock(mLock);

  mSimThread = new fa::thread([this]() {
    ThreadRun();
  });

  // The opening sync: the frame machine waits on it before it will leave
  // Initialize.
  FinalizeSyncDispatchLocked(lock);
  SetStateAndNotify(EDriverState::Ready);

  while (!mStopCreateSimThread) {
    if (mInterlockedMode) {
      // Interlocked mode drives beats from Dispatch() on the caller's thread.
      mStateChanged.wait(lock);
      continue;
    }

    PromoteBeatSaveLocked(); // Added in our engine implementation (issue #575)
    if (
      mSaveGameRequest != nullptr && !mWantsToSave &&
      (mState == EDriverState::Dispatching || mState == EDriverState::Ready)
    ) {
      PreparePendingSaveRequestLocked(lock);
      continue;
    }

    if (mState != EDriverState::Dispatching) {
      mStateChanged.wait(lock);
      continue;
    }

    SetStateAndNotify(EDriverState::WaitingForMainThread);
    // An exception out of a beat ends this thread with the driver Failed rather
    // than taking the process down (std::exception, try state 8). The step may
    // have released the lock; it is re-taken first.
    try {
      ExecuteDispatchStepLocked(lock);
    } catch (const std::exception& error) {
      scfa::Logf("Sim blew up hard in DoSimBeat(): %s", error.what());
      if (!lock.owns_lock()) {
        lock.lock();
      }
      SetStateAndNotify(EDriverState::Failed);
      return;
    }
    SetStateAndNotify(EDriverState::Ready);

    if (mState == EDriverState::Ready) {
      PromoteToDispatchingWhenBeatAvailable(0);
    }
  }

  SetStateAndNotify(EDriverState::Stopped);
}

/**
 * The "Issue" thread. Each pass beats the client manager, decides the last beat it may issue, hands the marshaller the
 * difference, promotes the driver to Dispatching once the clients have supplied a beat.
 */
void CSimDriver::ThreadRun()
{
  scfa::SetThreadName(kCurrentThreadId, "Issue");
  PlaceCurrentThread(EThreadRole::Issue);
  (void)SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
  TIME_SetTimeBarColor(kIssueThreadTimeBarColor);

  CTimeBarSection runningSection("IssueThread -- active.");
  fa::mutex::scoped_lock lock(mLock);

  if (sim_IssueThreadDebugLevel >= 1) {
    scfa::Debugf("ISSUE: worker running.");
  }

  sAdaptiveLagExtraMs = 0.0f;
  sAdaptiveLastBeat = -1;
  NET_LagReset(); // Added in our engine implementation (net_LagAuto)

  while (!mStopSimThread) {
    mClientManager->DoBeat();

    // Added in our engine implementation (issue #275): a client catching up
    // issues nothing, and then goes on from the beat the recording reached.
    const bool holdIssue = mClientManager->RejoinHoldsIssue(mNextIssueBeat);

    int waitMilliseconds = kIssueThreadIdleWaitMs;
    const std::int64_t now = mTimer.ElapsedCycles();

    // Nothing is issued until the sim has published at least one sync, every
    // outstanding request has been answered, and the sync queue has room.
    if (
      !holdIssue && mLastSyncCycleTime != 0 && mOutstandingRequests == 0 &&
      mSyncDataQueue.Size() < kMaxQueuedSyncPacketsBeforeStalling
    ) {
      int lastBeatToIssue = mNextIssueBeat - 1;
      const int beatCeiling = mLastDequeuedBeat + kMaxBeatsAheadOfExecuted;

      if (mSimBusy && !gIssueWhilePaused.load(std::memory_order_relaxed)) {
        int partiallyQueuedBeat = 0;
        mClientManager->GetPartiallyQueuedBeat(partiallyQueuedBeat);

        if (partiallyQueuedBeat < mNextIssueBeat) {
          // Nobody has queued the beat we are about to issue. Hold it back for
          // the grace window, then issue anyway so a quiet client cannot stall
          // everyone else indefinitely.
          if (mFirstCommandCycleTime != 0 && mNextIssueBeat <= beatCeiling) {
            const std::int64_t deadline =
              mFirstCommandCycleTime + scfa::time::MillisecondsToCycles(kBlockedIssueGraceMs);
            if (deadline >= now) {
              waitMilliseconds = static_cast<int>(scfa::time::CyclesToMilliseconds(deadline - now));
            } else {
              lastBeatToIssue = mNextIssueBeat;
            }
          }
        } else {
          lastBeatToIssue = std::min(partiallyQueuedBeat, beatCeiling);
        }
      } else if (gReplayFastForward.load(std::memory_order_relaxed)) {
        // Added in our engine implementation (replay timeline): as fast as the sim takes them; the queue cap
        // above still holds.
        lastBeatToIssue = std::max(lastBeatToIssue, mLastDequeuedBeat + kFastForwardLeadBeats);
      } else if (const int leadBeats = SessionLeadBeats(); leadBeats > 0 && sim_LeadOnSchedule == 0) {
        // Added in our engine implementation (sim_ReplayLead / sim_LocalLead): outside network
        // sessions, keep `leadBeats` beats issued past the last one the main thread dequeued, so
        // the sim works on the next beats while the frame renders. The session still runs at the
        // requested speed: the main thread drains the queue on its own clock, and the queue cap
        // above stops the sim once it is that far ahead. Each dequeue signals `mConnectionEvent`,
        // which is what wakes this thread to top it up.
        //
        // Without the rate schedule below, no frame can take more than `leadBeats` beats (plus
        // whatever the sim finishes during the drain), so at high speed the session runs at about
        // `leadBeats` x the frame rate rather than the requested rate (`sim_LeadOnSchedule`).
        lastBeatToIssue = std::max(lastBeatToIssue, mLastDequeuedBeat + leadBeats);
      } else {
        // Added in our engine implementation (sim_LeadOnSchedule): with a lead, the original rate
        // schedule below runs `leadBeats` beats ahead - it paces as if the main thread had already
        // dequeued that many more - so the sim still issues beats at the requested rate between
        // frames, and the lead only adds headroom on top. Without a lead `pacedBeat` is
        // `mLastDequeuedBeat`, the original.
        const int pacedBeat = mLastDequeuedBeat + leadBeats;
        // @note This pacing math is CORRECT and is not why the sim runs about eleven
        // times too fast. Measured on SCMP_009, our build goes from
        // `Game time 00:00:00` at 33 s of session time to 00:01:49 at 43 s -- 109
        // game-seconds in 10 real ones. Probing this branch settled where the fault
        // is, so the answer is recorded rather than the suspicion:
        //
        // `GetSimRate()` starts at 0 (`msPerBeat` 100.00, correct) and within
        // seconds reads **50**, making `simRateScale` 100000 and `msPerBeat`
        // 0.0010. The throttle is then faithfully pacing a sim asked to run
        // fifty steps fast. `net_Lag` was 0 then, `mSimBusy` is only set for a pause
        // or game-over sync, and `mLastSyncCycleTime` is stamped per dequeue by
        // `CSimDriver::GetSyncData` -- none of them contribute.
        //
        // The 50 is a ceiling being pinned, not a setting: `WLD_IncreaseSimRate`
        // (`CWldSession.cpp`) raises the requested rate by one step and stops at
        // 50, and it is being invoked about seventeen times a second with no
        // user input at all -- 1912 `CLIMSG_AdjustSimSpeed` broadcasts in a
        // 110-second run, each with `mGameSpeedClock` incremented by one and the
        // rate climbing 2, 53, 61, 81, 94 ... So the defect is upstream in
        // whatever dispatches that console command, i.e. the input/key-binding
        // path feeding `IncreaseGameSpeed`; nothing in this file needs changing.
        const float simRateScale = fa::pow(10.0f, static_cast<float>(mClientManager->GetSimRate()) * 0.1f);
        const float millisecondsPerBeat = (0.1f / simRateScale) * 1000.0f;
        // Added in our engine implementation: with net_LagAuto (off by default) the delay follows the round
        // trip (LagControl.h); otherwise net_Lag, plus what net_AdaptiveLagMax added.
        const float lagMilliseconds = net_LagAuto != 0 ? NET_LagCurrentMs() : net_Lag + sAdaptiveLagExtraMs;
        const float leadMilliseconds =
          static_cast<float>(mNextIssueBeat - pacedBeat) * millisecondsPerBeat - lagMilliseconds;
        const std::int64_t dueAt = mLastSyncCycleTime + scfa::time::MillisecondsToCycles(leadMilliseconds);

        if (dueAt >= now) {
          const float remaining = scfa::time::CyclesToMilliseconds(dueAt - now);
          waitMilliseconds = fa::CeilToIntX87(remaining);
        } else {
          // Behind schedule: issue however many whole beats have come due, but
          // never further ahead of the executed beat than two seconds' worth.
          const float lateMilliseconds = scfa::time::CyclesToMilliseconds(now - dueAt);
          const float lateBeats = (1.0f / millisecondsPerBeat) * lateMilliseconds;
          lastBeatToIssue = fa::FloorToIntX87(lateBeats) + mNextIssueBeat;

          int catchUpCeiling = fa::TruncateToInt((1.0f / millisecondsPerBeat) * 2000.0f);
          if (catchUpCeiling > kMaxCatchUpBeats) {
            catchUpCeiling = kMaxCatchUpBeats;
          }
          if (lastBeatToIssue <= pacedBeat + catchUpCeiling) {
            waitMilliseconds = 0;
          } else {
            lastBeatToIssue = pacedBeat + catchUpCeiling;
          }
        }

        if (leadBeats > 0) {
          lastBeatToIssue = std::max(lastBeatToIssue, pacedBeat);
        }
      }

      if (lastBeatToIssue >= mNextIssueBeat) {
        if (net_LogShownBeatMs > 0) {
          for (int beat = mNextIssueBeat; beat <= lastBeatToIssue; ++beat) {
            sIssuedAt[beat % kIssuedAtSlots] = now;
          }
        }
        if (net_DebugLevel >= 2) {
          // Added in our engine implementation (issue #529): when beats were issued, on the shared wall clock (see
          // CClientBase BEATIN).
          const double wallMs =
            std::chrono::duration<double, std::milli>(std::chrono::system_clock::now().time_since_epoch()).count();
          scfa::Debugf("BEATOUT beats %d..%d at %.3f", mNextIssueBeat, lastBeatToIssue, wallMs);
        }
        mMarshaller->AdvanceBeat(lastBeatToIssue - mNextIssueBeat + 1);
        mNextIssueBeat = lastBeatToIssue + 1;
        mFirstCommandCycleTime = 0;
      }
    }

    if (mState == EDriverState::Ready) {
      PromoteToDispatchingWhenBeatAvailable(0);
    }

    if (waitMilliseconds != 0) {
      lock.unlock();
      if (sim_IssueThreadDebugLevel >= 2) {
        scfa::Debugf("ISSUE: worker waiting, timeout=%d.", waitMilliseconds);
      }
      {
        CTimeBarSection waitingSection("IssueThread -- paused.");
        (void)WaitForSingleObject(mConnectionEvent, static_cast<DWORD>(waitMilliseconds));
      }
      if (sim_IssueThreadDebugLevel >= 2) {
        const std::int64_t elapsedMicroseconds = scfa::time::CyclesToMicroseconds(mTimer.ElapsedCycles() - now);
        scfa::Debugf(
          "ISSUE: worker awaking, elapsed=%d.%03dms.",
          static_cast<int>(elapsedMicroseconds / 1000),
          static_cast<int>(elapsedMicroseconds % 1000)
        );
      }
      lock.lock();
    }
  }

  if (sim_IssueThreadDebugLevel >= 1) {
    scfa::Debugf("ISSUE: worker exiting.");
  }
}

/**
 * Intentional no-op extension slot.
 */
void CSimDriver::NoOp() {}

/**
 * Handles save requests and interlocked-mode dispatch transitions.
 */
void CSimDriver::Dispatch()
{
  fa::mutex::scoped_lock lock(mLock);

  if (mWantsToSave) {
    ISaveRequest* request = mSaveGameRequest;
    SSaveGameDispatchData data{};
    data.useSuggestedName = mSaveRequestUsesSuggestedName;
    data.saveName = mPendingSaveName;

    mSaveGameRequest = nullptr;
    mWantsToSave = false;

    lock.unlock();
    request->Save(data);
    lock.lock();
  }

  const bool desiredInterlocked = gSimInterlocked || (mInterlockRefCount > 0);
  if (mInterlockedMode != desiredInterlocked) {
    mInterlockedMode = desiredInterlocked;
    mStateChanged.notify_all();
  }

  if (!mInterlockedMode) {
    return;
  }

  while (mInterlockedMode) {
    if (!mSyncDataQueue.Empty()) {
      break;
    }

    PromoteBeatSaveLocked(); // Added in our engine implementation (issue #575)
    if (mSaveGameRequest && !mWantsToSave && (mState == EDriverState::Dispatching || mState == EDriverState::Ready)) {
      PreparePendingSaveRequestLocked(lock);
      continue;
    }

    if (mState != EDriverState::Dispatching) {
      break;
    }

    ExecuteDispatchStepLocked(lock);
    mState = EDriverState::Ready;
    mStateChanged.notify_all();
  }
}

/**
 * Increments the outstanding request counter.
 */
void CSimDriver::IncrementOutstandingRequests()
{
  fa::mutex::scoped_lock lock(mLock);
  ++mOutstandingRequests;
}

/**
 * Decrements outstanding requests; timestamps when the counter reaches zero and signals the connection event.
 */
void CSimDriver::DecrementOutstandingRequestsAndSignal()
{
  fa::mutex::scoped_lock lock(mLock);
  if (--mOutstandingRequests == 0) {
    mLastSyncCycleTime = mTimer.ElapsedCycles();
  }
  if (mConnectionEvent) {
    SetEvent(mConnectionEvent);
  }
}

/**
 * Returns true when the sync-data queue is non-empty.
 */
bool CSimDriver::HasSyncData()
{
  fa::mutex::scoped_lock lock(mLock);
  return !mSyncDataQueue.Empty();
}

/**
 * Waits for, pops, and returns the next sync packet.
 */
void CSimDriver::GetSyncData(
  SSyncData*& outSyncData
)
{
  outSyncData = nullptr;

  fa::mutex::scoped_lock lock(mLock);
  while (mSyncDataQueue.Empty()) {
    lock.unlock();
    PerformNextEvent();
    lock.lock();
  }

  // Invoke the engine-instantiated `boost::ptr_sequence_adapter pop_front` body
  // by its named per-T helper so the MSVC8 out-of-line symbol shape is
  // preserved at the source-level callsite.
  outSyncData = PopFrontSSyncDataPtrDeque(mSyncDataQueue);
  if (outSyncData) {
    mLastDequeuedBeat = outSyncData->mCurBeat - gSimBeatOrigin.load(std::memory_order_relaxed);
    // Added in our engine implementation, off by default: net_Lag follows the pauses this player sees, up to
    // net_AdaptiveLagMax.
    if (net_AdaptiveLagMax > 0) {
      const std::int64_t takenAt = mTimer.ElapsedCycles();
      if (sAdaptiveLastBeat >= 0 && mLastDequeuedBeat > sAdaptiveLastBeat) {
        const float simRateScale = fa::pow(10.0f, static_cast<float>(mClientManager->GetSimRate()) * 0.1f);
        const float millisecondsPerBeat = (0.1f / simRateScale) * 1000.0f;
        const float gap = scfa::time::CyclesToMilliseconds(takenAt - sAdaptiveLastAt);
        const float room = static_cast<float>(net_AdaptiveLagMax) - net_Lag;
        const float before = sAdaptiveLagExtraMs;
        const float sinceChange = scfa::time::CyclesToMilliseconds(takenAt - sAdaptiveChangedAt);
        const bool pause =
          mLastDequeuedBeat >= kAdaptiveLagFirstBeat && gap >= millisecondsPerBeat + kAdaptivePauseOverBeatMs;
        if (pause && sAdaptiveLagExtraMs > 0.0f && sinceChange < kAdaptiveLagRiseEveryMs) {
          // A burst of pauses is one event: a spike on the machine doesn't take it to the top at once.
        } else if (pause) {
          sAdaptiveLagExtraMs = std::min(sAdaptiveLagExtraMs + kAdaptiveLagStepMs, std::max(room, 0.0f));
          sAdaptiveChangedAt = takenAt;
        } else if (sAdaptiveLagExtraMs > 0.0f && sinceChange >= kAdaptiveLagHoldMs) {
          sAdaptiveLagExtraMs = std::max(sAdaptiveLagExtraMs - kAdaptiveLagStepMs, 0.0f);
          sAdaptiveChangedAt =
            takenAt - scfa::time::MillisecondsToCycles(kAdaptiveLagHoldMs - kAdaptiveLagDecayEveryMs);
        }
        if (sAdaptiveLagExtraMs != before) {
          scfa::Logf("NET: beat %d, net_Lag follows pauses: %.0f ms", mLastDequeuedBeat, net_Lag + sAdaptiveLagExtraMs);
        }
      }
      sAdaptiveLastBeat = mLastDequeuedBeat;
      sAdaptiveLastAt = takenAt;
    }
    // Added in our engine implementation, off by default: the pause a player
    // sees between beats.
    if (net_LogShownBeatMs > 0) {
      static int sLastShownBeat = -1;
      static std::int64_t sLastShownAt = 0;
      const std::int64_t shownAt = mTimer.ElapsedCycles();
      if (sLastShownBeat >= 0 && mLastDequeuedBeat > sLastShownBeat) {
        const float shownAfter = scfa::time::CyclesToMilliseconds(shownAt - sLastShownAt);
        if (shownAfter >= static_cast<float>(net_LogShownBeatMs)) {
          scfa::Logf("NET: beat %d shown %.0f ms after beat %d", mLastDequeuedBeat, shownAfter, sLastShownBeat);
        }
      }
      sLastShownBeat = mLastDequeuedBeat;
      sLastShownAt = shownAt;

      // How long a beat, and an order placed just before it closed, took from issue to the player's screen.
      static float sIssueToShownSum = 0.0f;
      static float sIssueToShownMax = 0.0f;
      static int sIssueToShownBeats = 0;
      const std::int64_t issuedAt = mLastDequeuedBeat >= 0 ? sIssuedAt[mLastDequeuedBeat % kIssuedAtSlots] : 0;
      if (issuedAt != 0 && shownAt >= issuedAt) {
        const float issueToShown = scfa::time::CyclesToMilliseconds(shownAt - issuedAt);
        sIssueToShownSum += issueToShown;
        sIssueToShownMax = std::max(sIssueToShownMax, issueToShown);
        if (++sIssueToShownBeats >= kIssueToShownLogBeats) {
          scfa::Logf(
            "NET: beats to beat %d shown %.0f ms after issue on average, %.0f at most",
            mLastDequeuedBeat,
            sIssueToShownSum / static_cast<float>(sIssueToShownBeats),
            sIssueToShownMax
          );
          sIssueToShownSum = 0.0f;
          sIssueToShownMax = 0.0f;
          sIssueToShownBeats = 0;
        }
      }
    }
  }

  mLastSyncCycleTime = mTimer.ElapsedCycles();
  if (mConnectionEvent) {
    SetEvent(mConnectionEvent);
  }

  if (mSyncDataQueue.Empty() && mSyncDataAvailableEvent) {
    ResetEvent(mSyncDataAvailableEvent);
  }

  // Added in our engine implementation (wld_SkewCorrection): outside the driver lock, since the
  // sim rate takes the client manager's.
  const std::int64_t dequeuedAt = mLastSyncCycleTime;
  lock.unlock();
  if (wld_SkewCorrection == 0 && wld_SkewLog <= 0) {
    gSkewClock.mStarted = false;
  } else if (outSyncData) {
    // The shared start is measured against, and the display clock corrected, in network sessions
    // only: a paused replay issues no beats, so its pause would read as lag, and a lead-paced
    // session's display follows the sim's measured speed, not the rate this clock counts by. The
    // correction only pays off when every player runs it, so it asks them (docs/PEER_FEATURES.md).
    const bool network = gDriverSessionPacing.load(std::memory_order_relaxed) == ESimSessionPacing::Network;
    bool correcting = false;
    if (network && wld_SkewCorrection != 0) {
      std::scoped_lock managerLock(mClientManager->mLock);
      correcting = mClientManager->mPeerFeatures->EveryoneSupports(*mClientManager, EPeerFeature::SkewCorrection);
    }
    CClientManagerImpl* const sharedStartFrom = network && wld_PreciseSharedStart != 0 ? mClientManager.get() : nullptr;
    UpdateSkewClock(*outSyncData, dequeuedAt, mClientManager->GetSimRate(), sharedStartFrom, correcting);
  }
}

/**
 * Returns the driver sim-speed metric. Added in our engine implementation (wld_SkewCorrection): with the switch on in a
 * network game where every player announces it, the skew of the beat on screen in beats.
 */
double CSimDriver::GetSimSpeed()
{
  if (wld_SkewCorrection == 0 || !gSkewClock.mStarted || !gSkewClock.mCorrecting) {
    return 0.0;
  }
  return -static_cast<double>(gSkewClock.mLagMs) / 100.0;
}

/**
 * Stores one driver-state lane and notifies all waiters on `mStateChanged`.
 */
void CSimDriver::SetStateAndNotify(
  const EDriverState state
)
{
  mState = state;
  mStateChanged.notify_all();
}

/**
 * Queries the client-manager available beat lane and promotes `mState` to `Dispatching` when the available beat has
 * reached `mDispatchBeat`.
 */
void CSimDriver::PromoteToDispatchingWhenBeatAvailable(
  const int beatQuerySeed
)
{
  int availableBeat = beatQuerySeed;
  mClientManager->GetAvailableBeat(availableBeat);
  const bool willPromote = availableBeat >= mDispatchBeat;

  if (willPromote) {
    SetStateAndNotify(EDriverState::Dispatching);
  }
}

/**
 * Marshals CMDST_RequestPause and reports command-cookie result.
 */
void CSimDriver::RequestPause(
  std::int32_t* const outCommandCookie
)
{
  fa::mutex::scoped_lock lock(mLock);
  mMarshaller->RequestPause();
  MarkFirstConnectionActivityLocked();
  if (outCommandCookie != nullptr) {
    *outCommandCookie = mNextIssueBeat;
  }
}

/**
 * Marshals CMDST_Resume and reports command-cookie result.
 */
void CSimDriver::Resume(
  std::int32_t* const outCommandCookie
)
{
  fa::mutex::scoped_lock lock(mLock);
  mMarshaller->Resume();
  MarkFirstConnectionActivityLocked();
  if (outCommandCookie != nullptr) {
    *outCommandCookie = mNextIssueBeat;
  }
}

/**
 * Marshals CMDST_SingleStep and reports command-cookie result.
 */
CmdId CSimDriver::SingleStep()
{
  fa::mutex::scoped_lock lock(mLock);
  mMarshaller->SingleStep();
  MarkFirstConnectionActivityLocked();
  return mNextIssueBeat;
}

/**
 * Marshals CMDST_CreateUnit and reports command-cookie result.
 */
CmdId CSimDriver::CreateUnit(
  const uint32_t armyIndex,
  const RResId& id,
  const SCoordsVec2& pos,
  const float heading
)
{
  fa::mutex::scoped_lock lock(mLock);
  mMarshaller->CreateUnit(armyIndex, id, pos, heading);
  MarkFirstConnectionActivityLocked();
  return mNextIssueBeat;
}

/**
 * Marshals CMDST_CreateProp and reports command-cookie result.
 */
CmdId CSimDriver::CreateProp(
  const char* id,
  const moho::math::Vector3f& loc
)
{
  fa::mutex::scoped_lock lock(mLock);
  mMarshaller->CreateProp(id, loc);
  MarkFirstConnectionActivityLocked();
  return mNextIssueBeat;
}

/**
 * Marshals CMDST_DestroyEntity and reports command-cookie result.
 */
CmdId CSimDriver::DestroyEntity(
  const EntId entityId
)
{
  fa::mutex::scoped_lock lock(mLock);
  mMarshaller->DestroyEntity(entityId);
  MarkFirstConnectionActivityLocked();
  return mNextIssueBeat;
}

/**
 * Marshals CMDST_WarpEntity and reports command-cookie result.
 */
CmdId CSimDriver::WarpEntity(
  const EntId entityId,
  const VTransform& transform
)
{
  fa::mutex::scoped_lock lock(mLock);
  mMarshaller->WarpEntity(entityId, transform);
  MarkFirstConnectionActivityLocked();
  return mNextIssueBeat;
}

/**
 * Marshals CMDST_ProcessInfoPair and reports command-cookie result.
 */
CmdId CSimDriver::ProcessInfoPair(
  const EntId entityId,
  const scfa::StrArg key,
  const scfa::StrArg val
)
{
  fa::mutex::scoped_lock lock(mLock);
  mMarshaller->ProcessInfoPair(entityId, key, val);
  MarkFirstConnectionActivityLocked();
  return mNextIssueBeat;
}

/**
 * Marshals CMDST_IssueCommand and reports command-cookie result.
 */
CmdId CSimDriver::IssueCommand(
  const BVSet<EntId, EntIdUniverse>& entities,
  const SSTICommandIssueData& data,
  const bool clear
)
{
  fa::mutex::scoped_lock lock(mLock);
  mMarshaller->IssueCommand(entities, data, clear);
  return mNextIssueBeat;
}

/**
 * Marshals CMDST_IssueFactoryCommand and reports command-cookie result.
 */
CmdId CSimDriver::IssueFactoryCommand(
  const BVSet<EntId, EntIdUniverse>& entities,
  const SSTICommandIssueData& data,
  const bool clear
)
{
  fa::mutex::scoped_lock lock(mLock);
  mMarshaller->IssueFactoryCommand(entities, data, clear);
  MarkFirstConnectionActivityLocked();
  return mNextIssueBeat;
}

/**
 * Marshals CMDST_IncreaseCommandCount and reports command-cookie result.
 */
CmdId CSimDriver::IncreaseCommandCount(
  const CmdId id,
  const int count
)
{
  fa::mutex::scoped_lock lock(mLock);
  mMarshaller->IncreaseCommandCount(id, count);
  MarkFirstConnectionActivityLocked();
  return mNextIssueBeat;
}

/**
 * Marshals CMDST_DecreaseCommandCount and returns the resulting command cookie.
 */
CmdId CSimDriver::DecreaseCommandCount(
  const CmdId id,
  const int count
)
{
  fa::mutex::scoped_lock lock(mLock);
  mMarshaller->DecreaseCommandCount(id, count);
  MarkFirstConnectionActivityLocked();
  return mNextIssueBeat;
}

/**
 * Marshals CMDST_SetCommandTarget and reports command-cookie result.
 */
CmdId CSimDriver::SetCommandTarget(
  const CmdId id,
  const SSTITarget& target
)
{
  fa::mutex::scoped_lock lock(mLock);
  mMarshaller->SetCommandTarget(id, target);
  MarkFirstConnectionActivityLocked();
  return mNextIssueBeat;
}

/**
 * Marshals CMDST_SetCommandType and reports command-cookie result.
 */
CmdId CSimDriver::SetCommandType(
  const CmdId id,
  const EUnitCommandType type
)
{
  fa::mutex::scoped_lock lock(mLock);
  mMarshaller->SetCommandType(id, type);
  MarkFirstConnectionActivityLocked();
  return mNextIssueBeat;
}

/**
 * Marshals CMDST_SetCommandCells and reports command-cookie result.
 */
CmdId CSimDriver::SetCommandCells(
  const CmdId id,
  const scfa::core::FastVector<SOCellPos>& cells,
  const moho::math::Vector3<float>& target
)
{
  fa::mutex::scoped_lock lock(mLock);
  mMarshaller->SetCommandCells(id, cells, target);
  MarkFirstConnectionActivityLocked();
  return mNextIssueBeat;
}

/**
 * Marshals CMDST_RemoveCommandFromQueue and reports command-cookie result.
 */
CmdId CSimDriver::RemoveCommandFromUnitQueue(
  const CmdId id,
  const EntId unitId
)
{
  fa::mutex::scoped_lock lock(mLock);
  mMarshaller->RemoveCommandFromUnitQueue(id, unitId);
  MarkFirstConnectionActivityLocked();
  return mNextIssueBeat;
}

/**
 * Marshals CMDST_ExecuteLuaInSim and reports command-cookie result.
 */
CmdId CSimDriver::ExecuteLuaInSim(
  const char* lua,
  const LuaPlus::LuaObject& args
)
{
  fa::mutex::scoped_lock lock(mLock);
  mMarshaller->ExecuteLuaInSim(lua, args);
  MarkFirstConnectionActivityLocked();
  return mNextIssueBeat;
}

/**
 * Marshals CMDST_LuaSimCallback and reports command-cookie result.
 */
CmdId CSimDriver::LuaSimCallback(
  const char* fnName,
  const LuaPlus::LuaObject& args,
  const BVSet<EntId, EntIdUniverse>& entities
)
{
  fa::mutex::scoped_lock lock(mLock);
  mMarshaller->LuaSimCallback(fnName, args, entities);
  MarkFirstConnectionActivityLocked();
  return mNextIssueBeat;
}

/**
 * Marshals CMDST_DebugCommand and reports command-cookie result.
 */
CmdId CSimDriver::ExecuteDebugCommand(
  const char* command,
  const moho::math::Vector3<float>& worldPos,
  const uint32_t focusArmy,
  const BVSet<EntId, EntIdUniverse>& entities
)
{
  fa::mutex::scoped_lock lock(mLock);
  mMarshaller->ExecuteDebugCommand(command, worldPos, focusArmy, entities);
  MarkFirstConnectionActivityLocked();
  return mNextIssueBeat;
}

/**
 * Enters interlocked mode and pumps events until main-thread waiting state clears.
 */
Sim* CSimDriver::ProcessEvents()
{
  fa::mutex::scoped_lock lock(mLock);
  ++mInterlockRefCount;
  mInterlockedMode = true;

  while (mState == EDriverState::WaitingForMainThread) {
    lock.unlock();
    PerformNextEvent();
    lock.lock();
  }

  return mSim.get();
}

/**
 * Decrements the interlock reference counter.
 */
void CSimDriver::ReleaseInterlockRef()
{
  --mInterlockRefCount;
}

/**
 * Queues a save-game request and wakes dispatch waiters.
 */
void CSimDriver::RequestSaveGame(
  ISaveRequest* request
)
{
  fa::mutex::scoped_lock lock(mLock);
  mSaveGameRequest = request;
  mStateChanged.notify_all();
  ++mOutstandingRequests;
}

void CSimDriver::RequestSaveGameAtBeat(
  ISaveRequest* const request,
  const int32_t dispatchBeat
)
{
  ISaveRequest* replaced = nullptr;
  ISaveRequest* late = nullptr;
  {
    fa::mutex::scoped_lock lock(mLock);
    if (sBeatSave.driver == this) {
      replaced = sBeatSave.request;
    }
    sBeatSave = {};
    if (mDispatchBeat > dispatchBeat) {
      late = request;
    } else {
      sBeatSave.driver = this;
      sBeatSave.request = request;
      sBeatSave.beat = dispatchBeat;
      PromoteBeatSaveLocked();
      mStateChanged.notify_all();
    }
  }
  FailBeatSave(replaced, "replaced by a later save");
  FailBeatSave(late, "the save's beat had already passed");
}

void CSimDriver::RequestSaveGameWhen(
  ISaveRequest* const request,
  std::function<bool(int32_t)> when
)
{
  ISaveRequest* replaced = nullptr;
  {
    fa::mutex::scoped_lock lock(mLock);
    if (sBeatSave.driver == this) {
      replaced = sBeatSave.request;
    }
    sBeatSave = {};
    sBeatSave.driver = this;
    sBeatSave.request = request;
    sBeatSave.when = std::move(when);
    PromoteBeatSaveLocked();
    mStateChanged.notify_all();
  }
  FailBeatSave(replaced, "replaced by a later save");
}

void CSimDriver::PromoteBeatSaveLocked()
{
  if (sBeatSave.driver != this || mSaveGameRequest != nullptr) {
    return;
  }
  if (sBeatSave.when) {
    if (!sBeatSave.when(mDispatchBeat)) {
      return;
    }
    sPromotedBeat = mDispatchBeat;
    sPromotedByWhen = true;
  } else {
    if (mDispatchBeat < sBeatSave.beat) {
      return;
    }
    sPromotedBeat = sBeatSave.beat;
    sPromotedByWhen = false;
  }
  // Between beats, before the next one runs: the sim thread checks this at the top of its loop, under `mLock`, and
  // saves the queued request before it dispatches again.
  mSaveGameRequest = sBeatSave.request;
  sBeatSave = {};
  ++mOutstandingRequests;
}

namespace
{
} // namespace

SimDriverNetworkStatsDrawHook moho::sSimDriverNetworkStatsDraw = nullptr;

/**
 * Draws the network-diagnostics HUD (ren_ShowNetworkStats). Added in our engine implementation (dedicated-server plan
 * WPL.4): the body is CSimDriver::DrawNetworkStatsPanel (moho/sim/SimDriverNetworkStats.cpp, client).
 */
void CSimDriver::DrawNetworkStats(
  CD3DPrimBatcher* batcher,
  const float anchorX,
  const float anchorY,
  const float scaleX,
  const float scaleY
)
{
  if (sSimDriverNetworkStatsDraw != nullptr) {
    sSimDriverNetworkStatsDraw(*this, batcher, anchorX, anchorY, scaleX, scaleY);
  }
}

/**
 * Performs one client-manager beat, pumps wx pending/idle events, then sleeps alertably.
 */
DWORD CSimDriver::PerformNextEvent()
{
  {
    fa::mutex::scoped_lock lock(mLock);
    mClientManager->DoBeat();
  }

  // Added in our engine implementation (dedicated-server plan WPL.4): the window-library
  // pending/idle pump is the client's (WinApp.h sAppPumpEvents); without a client there is
  // none.
  if (sAppPumpEvents != nullptr) {
    sAppPumpEvents();
  }

  return SleepEx(100, TRUE);
}

/**
 * Factory that transfers stream/client ownership into a new CSimDriver instance.
 */
ISTIDriver* moho::SIM_CreateDriver(
  CClientManagerImpl* clientManager,
  scfa::Stream* stream,
  const std::shared_ptr<LaunchInfoBase>& launchInfo,
  const uint32_t commandSourceId
)
{
  fa::auto_ptr<CClientManagerImpl> clientOwner(clientManager);
  fa::auto_ptr<scfa::Stream> streamOwner(stream);
  gSkewClock = SkewClock{};
  return new CSimDriver(streamOwner, clientOwner, launchInfo, commandSourceId);
}

int moho::sim_ReplayLead = 10;
int moho::sim_LocalLead = 2;
int moho::sim_LeadOnSchedule = 1;
int moho::wld_SkewCorrection = 0;
float moho::wld_SkewMaxLag = 2.0f;
int moho::wld_SkewLog = 0;
int moho::wld_PreciseSharedStart = 1;
int moho::wld_ReadyAfterFirstFrame = 1;
float moho::wld_GraphicsWait = 60.0f;

namespace
{
  TConVar<int> gTConVar_wld_SkewCorrection(
    "wld_SkewCorrection",
    "1 feeds the beat on screen's skew from real time to the display clock's skew correction "
    "(wld_SkewRateAdjustBase per beat, capped at wld_SkewRateAdjustMax), so a session that fell "
    "behind catches up and one ahead waits; 0 = original (no correction).",
    &moho::wld_SkewCorrection
  );

  TConVar<float> gTConVar_wld_SkewMaxLag(
    "wld_SkewMaxLag",
    "Most real time, in seconds, the skew correction will try to make up (or give back when ahead).",
    &moho::wld_SkewMaxLag
  );

  TConVar<int> gTConVar_wld_SkewLog(
    "wld_SkewLog",
    "Log the session's drift from real time every this many seconds (0 = off).",
    &moho::wld_SkewLog
  );

  TConVar<int> gTConVar_wld_PreciseSharedStart(
    "wld_PreciseSharedStart",
    "Network sessions: the skew is counted from the moment the last player's ready message left its sender, the "
    "same on every screen (1, the default), or from this client's own first tick on screen (0). Read when the first "
    "tick is shown.",
    &moho::wld_PreciseSharedStart
  );

  TConVar<int> gTConVar_wld_ReadyAfterFirstFrame(
    "wld_ReadyAfterFirstFrame",
    "1 sends this client's ready message once the first frame of the game interface is drawn; 0 sends it before that "
    "frame, as the original does.",
    &moho::wld_ReadyAfterFirstFrame
  );

  TConVar<float> gTConVar_wld_GraphicsWait(
    "wld_GraphicsWait",
    "Most time, in seconds, a load waits for the driver to build the graphics the match is drawn with, so that units "
    "don't come in one after the other once it has begun (0 = never waits).",
    &moho::wld_GraphicsWait
  );

  TConVar<int> gTConVar_sim_ReplayLead(
    "sim_ReplayLead",
    "Replays only: beats the sim may compute ahead of the beat on screen (0 = original pacing, "
    "which waits for the main thread before issuing each beat).",
    &moho::sim_ReplayLead
  );

  TConVar<int> gTConVar_sim_LocalLead(
    "sim_LocalLead",
    "Single player only (one human, no network peers): beats the sim may compute ahead of the beat "
    "on screen. Orders land up to this many beats later; 0 = original pacing.",
    &moho::sim_LocalLead
  );

  TConVar<int> gTConVar_sim_LeadOnSchedule(
    "sim_LeadOnSchedule",
    "Replays and single player with a lead: 1 issues beats on the original rate schedule with the lead "
    "on top; 0 keeps only the fixed lead past the beat on screen (at most that many beats per frame).",
    &moho::sim_LeadOnSchedule
  );
} // namespace

void moho::SIM_SetIssueWhilePaused(
  const bool issue
) noexcept
{
  gIssueWhilePaused.store(issue, std::memory_order_relaxed);
}

void moho::SIM_SetSessionPacing(
  const ESimSessionPacing pacing
) noexcept
{
  gDriverSessionPacing.store(pacing, std::memory_order_relaxed);
  gLeadSimSpeedEstimate.store(0.0f, std::memory_order_relaxed);
}

moho::ESimSessionPacing moho::SIM_GetSessionPacing() noexcept
{
  return gDriverSessionPacing.load(std::memory_order_relaxed);
}

float moho::SIM_GetMeasuredGameRate() noexcept
{
  return gLeadSimSpeedEstimate.load(std::memory_order_relaxed);
}

float moho::SIM_GetLeadSimSpeedEstimate() noexcept
{
  if (SessionLeadBeats() <= 0) {
    return 0.0f;
  }
  return gLeadSimSpeedEstimate.load(std::memory_order_relaxed);
}
