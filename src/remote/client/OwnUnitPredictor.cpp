// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
#include "remote/client/OwnUnitPredictor.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <numbers>

namespace scfa::remote::client
{
  namespace
  {
    constexpr float kPi = std::numbers::pi_v<float>;
    /**
     * Beats a goal in the data may still steer a unit whose data doesn't show it acting on the order yet (a path
     * search, a turn starting): the prediction runs from the beat the order went in, not from the newest view.
     */
    constexpr std::int32_t kStartGraceBeats = 10;
    /**
     * The same for an approach, past the time orders take to show (ReactionBeats): its unit may not have to move at
     * all (a target in reach of another weapon, one it can't get to, an enemy near it on an attack-move), and steered
     * on for the whole grace it walked a second's way before the data took it back.
     */
    constexpr std::int32_t kApproachGraceBeats = 3;
    /** An approach is predicted for a unit at least this far out of its reach (world units). */
    constexpr float kApproachMargin = 1.0f;
    /**
     * A Stop needs no path search: the sim's tick after the beat it goes in runs it, and that tick's view shows the
     * unit two braking steps on. From then it brakes one step a beat. Drawn so, a unit lurched on by nearly two steps
     * on the tick of the click; the prediction makes one braking step a beat from the same beat on, which shows the
     * unit a beat behind the sim's while it brakes and rests it at the same place.
     */
    constexpr std::int32_t kStopReactionBeats = 1;
    constexpr std::int32_t kStopFirstBrakeSteps = 2;
    /** Steps `SteadyStep` takes the mean of, and how far apart two steps of a steady unit come off the wire. */
    constexpr std::int32_t kSteadySteps = 4;
    constexpr float kSteadyStepSpread = 2.1f / 64.0f;
    /**
     * The change in a unit's step per beat, as a part of its full-speed step, or in its facing, that shows the server
     * acting on an order.
     */
    constexpr float kReactedStep = 0.2f;
    constexpr float kReactedTurnRadians = 10.0f * (std::numbers::pi_v<float> / 180.0f);
    /** The same, for the first beat the change began at (FirstChangedStep). */
    constexpr float kChangedStep = 0.05f;
    constexpr float kChangedTurnRadians = 2.0f * (std::numbers::pi_v<float> / 180.0f);
    /** How many of the last orders ReactionBeats takes the median of. */
    constexpr std::size_t kReactionWindow = 9;
    /** A goal is dropped this long after it went in, or once the unit stands this close to it. */
    constexpr std::int32_t kGoalLifeBeats = 300;
    constexpr float kArrived = 1.0f;
    /** Most beats the prediction carries a unit on past the newest view. */
    constexpr std::int32_t kMostPredictedBeats = 32;
    // A hover aircraft's step into this many beats after an order goes in is the first the order shapes (measured on
    // gunships): the second beat from rest, the next beat when it is flying already.
    constexpr std::int32_t kHoverReactionBeats = 2;
    constexpr std::int32_t kHoverUnderWayReactionBeats = 1;
    // A Stop shapes the step into the beat after it goes in. It is led for `kHoverStopLedBeats`: what the aircraft does
    // after braking (aircraft at rest drift apart) is the server's to show. The Stop's place stands for
    // `kHoverStopBeats`, for the steps flown while the lead shrinks.
    constexpr std::int32_t kHoverStopReactionBeats = 1;
    constexpr std::int32_t kHoverStopLedBeats = 12;
    constexpr std::int32_t kHoverStopBeats = 32;
    // A stopping aircraft flies at the place this many seconds of its flight ahead of where the Stop found it.
    constexpr float kHoverStopAheadSeconds = 1.0f;
    // Under way: flying at this share of its top speed or more. Slower, an aircraft given an order may be on the
    // ground, taking off or drifting to its place at rest, where the sim holds it back for a second or more: its lead
    // starts only once it is under way.
    constexpr float kHoverSlowShare = 0.25f;
    // Slower than this (world units a second) on an order the data has held for a second, it has arrived or stopped.
    constexpr float kHoverSettledSpeed = 0.5f;
    // How fast a hover aircraft's lead grows and shrinks, in beats a tick: its drawn pace changes by that share.
    constexpr float kHoverLeadUp = 0.25f;
    constexpr float kHoverLeadDown = 0.25f;
    // A change of lead that moves the drawn place less than this (world units) is made at once: an aircraft come to
    // rest is back on the display's beat without the wait.
    constexpr float kHoverLeadFree = 0.05f;
    // A correction still fading when the lead is back at 0 is let go below this (world units), and the aircraft is
    // the data's again.
    constexpr float kHoverRestError = 0.01f;
    // An aircraft's speed is read over at most this many beats between two views that came.
    constexpr std::int32_t kHoverMostGap = 3;
    /** World units between members of a group moved together, for the radius its shape is pulled into. */
    constexpr float kGroupSpacing = 2.5f;
    /**
     * How much a correction may lengthen the step a display tick draws: this share of the prediction's own step, and
     * at least `kLeastCorrectionStep` world units or `kCorrectionErrorShare` of the correction (a unit standing still
     * settles, a large correction doesn't linger).
     */
    constexpr float kCorrectionStepShare = 0.5f;
    constexpr float kLeastCorrectionStep = 0.03f;
    constexpr float kCorrectionErrorShare = 0.1f;
    /**
     * A unit on its way slows down on screen to no less than this share of the last tick's step while its order's
     * point is more than `kFloorGoalSteps` such steps away and the server's data still shows it going that way (a
     * unit turning to an order to its side or behind walks on in an arc first); the rest is drawn later through the
     * fading correction. Steps under `kLeastFlooredStep` world units aren't held.
     */
    constexpr float kStepFloorShare = 0.5f;
    constexpr float kFloorGoalSteps = 4.0f;
    constexpr float kLeastFlooredStep = 0.01f;
    // Issue #795: a drawn step at least this share of the unit's full-speed step turns its drawn facing with it.
    constexpr float kFacingStepShare = 0.3f;
    // Issue #795: the most a drawn step on the move may point off the drawn facing (radians, 10 degrees), unless the
    // prediction's own step points further off its own facing; the server's units keep within 5 while they turn.
    constexpr float kMostSlide = 0.1745329f;
    // Issue #795: what a held step leaves in the correction stays within this many seconds of the unit's full-speed
    // travel; the rest of the step is drawn as it comes (a unit pushed far off, a correction it would take long to turn
    // to).
    constexpr float kMostHeldSeconds = 1.0f;
    // Issue #795: a unit this close to a corner of the server's route steers at the next one.
    constexpr float kCornerReached = 1.5f;
    // The most runs of beats without game time kept apart (pauses; older ones are only counted).
    constexpr std::size_t kMostStoodRuns = 64;
    // A unit this close to the end of a route stands on it (a step along the route stops there).
    constexpr float kRouteEndReached = 0.05f;
    // The most corners of a route kept (as many as the path lane carries).
    constexpr std::size_t kMostRouteCorners = 16;

    struct SQuat
    {
      float w = 1.0f;
      float x = 0.0f;
      float y = 0.0f;
      float z = 0.0f;
    };

    [[nodiscard]] SQuat QuatOf(
      const SSynthTransform& t
    ) noexcept
    {
      return {t.qw, t.qx, t.qy, t.qz};
    }

    void SetQuat(
      SSynthTransform& t,
      const SQuat& q
    ) noexcept
    {
      t.qw = q.w;
      t.qx = q.x;
      t.qy = q.y;
      t.qz = q.z;
    }

    [[nodiscard]] SQuat Multiply(
      const SQuat& a,
      const SQuat& b
    ) noexcept
    {
      return {
        a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z,
        a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
        a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
        a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w,
      };
    }

    [[nodiscard]] SQuat Conjugate(
      const SQuat& q
    ) noexcept
    {
      return {q.w, -q.x, -q.y, -q.z};
    }

    [[nodiscard]] SQuat Normalized(
      const SQuat& q
    ) noexcept
    {
      const float length = std::sqrt(q.w * q.w + q.x * q.x + q.y * q.y + q.z * q.z);
      if (!(length > 1e-6f)) {
        return {};
      }
      return {q.w / length, q.x / length, q.y / length, q.z / length};
    }

    /** `q` scaled towards no rotation: `fraction` 1 keeps it, 0 is none (normalised linear blend, short way). */
    [[nodiscard]] SQuat Fade(
      const SQuat& q,
      const float fraction
    ) noexcept
    {
      const float sign = q.w < 0.0f ? -1.0f : 1.0f;
      return Normalized(
        {1.0f - fraction + fraction * q.w * sign, fraction * q.x * sign, fraction * q.y * sign, fraction * q.z * sign}
      );
    }

    /** A turn of `radians` about the world's up axis. */
    [[nodiscard]] SQuat AboutUp(
      const float radians
    ) noexcept
    {
      return {std::cos(radians * 0.5f), 0.0f, std::sin(radians * 0.5f), 0.0f};
    }

    /** The heading of the transform's forward (+z) axis on the ground, radians from +z towards +x. */
    [[nodiscard]] float YawOf(
      const SQuat& q
    ) noexcept
    {
      // The rotated (0, 0, 1): its x and z.
      const float fx = 2.0f * (q.x * q.z + q.w * q.y);
      const float fz = 1.0f - 2.0f * (q.x * q.x + q.y * q.y);
      return std::atan2(fx, fz);
    }

    [[nodiscard]] float WrapAngle(
      float radians
    ) noexcept
    {
      while (radians > kPi) {
        radians -= 2.0f * kPi;
      }
      while (radians < -kPi) {
        radians += 2.0f * kPi;
      }
      return radians;
    }

    [[nodiscard]] float Distance(
      const SSynthTransform& a,
      const SSynthTransform& b
    ) noexcept
    {
      const float dx = a.px - b.px;
      const float dy = a.py - b.py;
      const float dz = a.pz - b.pz;
      return std::sqrt(dx * dx + dy * dy + dz * dz);
    }

    /**
     * The length of (x, z). Not std::hypot, a libm call that the simulation's gate refuses (cmake/gates/MathCalls.h);
     * the square root is one instruction.
     */
    [[nodiscard]] float PlaneLength(
      const float x,
      const float z
    ) noexcept
    {
      return std::sqrt(x * x + z * z);
    }

    [[nodiscard]] float GroundDistance(
      const float ax,
      const float az,
      const float bx,
      const float bz
    ) noexcept
    {
      return PlaneLength(ax - bx, az - bz);
    }

    /**
     * The corner ending the leg of a route (from `from` through `along`) nearest to (x, z): where a unit standing there
     * goes on to.
     */
    [[nodiscard]] std::size_t NearestLeg(
      const std::array<float, 2>& from,
      const std::span<const std::array<float, 2>> along,
      const float x,
      const float z
    )
    {
      std::size_t best = 0;
      float bestDistance = std::numeric_limits<float>::max();
      std::array<float, 2> start = from;
      for (std::size_t at = 0; at < along.size(); ++at) {
        const float lx = along[at][0] - start[0];
        const float lz = along[at][1] - start[1];
        const float length2 = lx * lx + lz * lz;
        const float t =
          length2 > 1e-9f ? std::clamp(((x - start[0]) * lx + (z - start[1]) * lz) / length2, 0.0f, 1.0f) : 0.0f;
        const float distance = GroundDistance(x, z, start[0] + lx * t, start[1] + lz * t);
        if (distance <= bestDistance) {
          bestDistance = distance;
          best = at;
        }
        start = along[at];
      }
      return best;
    }

    /** Where the prediction stands in its walk: place, speed (per second), facing and heading (radians). */
    struct SWalk
    {
      float x = 0.0f;
      float z = 0.0f;
      float speed = 0.0f;
      float facing = 0.0f;
      float heading = 0.0f;
    };

    /**
     * Issue #795: one beat along a route, steered at its next corner as the prediction steers at a point, braking by
     * the distance left along the route. `dataSpeed` (per second, or negative for none): no faster than the data shows.
     * Always inlined: its math stays in `Raw`, where the Linux libm gate lists it (tests/linux/libm_allowlist.txt).
     */
    [[gnu::always_inline]] inline void StepAlong(
      SWalk& walk,
      const SPredictMotion& motion,
      const float brake,
      const float dt,
      const float dataSpeed,
      const std::span<const std::array<float, 2>> along,
      std::size_t& at
    )
    {
      while (at + 1u < along.size() && GroundDistance(walk.x, walk.z, along[at][0], along[at][1]) < kCornerReached) {
        ++at;
      }
      const bool last = at + 1u == along.size();
      const float dx = along[at][0] - walk.x;
      const float dz = along[at][1] - walk.z;
      const float distance = PlaneLength(dx, dz);
      float left = distance;
      for (std::size_t next = at; next + 1u < along.size(); ++next) {
        left += GroundDistance(along[next][0], along[next][1], along[next + 1u][0], along[next + 1u][1]);
      }
      if (distance <= kRouteEndReached && last) {
        walk.speed = 0.0f;
        return;
      }
      const float wanted = std::atan2(dx, dz);
      const float turn = WrapAngle(wanted - walk.facing);
      const float most = motion.turnRateDegrees > 0.0f ? motion.turnRateDegrees * (kPi / 180.0f) * dt : std::abs(turn);
      walk.facing = WrapAngle(walk.facing + std::clamp(turn, -most, most));
      walk.heading = walk.facing;
      float target = dataSpeed >= 0.0f ? std::min(motion.maxSpeed, dataSpeed) : motion.maxSpeed;
      if (brake > 0.0f) {
        target = std::min(target, std::sqrt(2.0f * brake * left));
      }
      if (std::abs(WrapAngle(wanted - walk.facing)) > kPi * 0.5f) {
        target = std::min(target, motion.maxSpeed * 0.1f);
      }
      const float up = motion.acceleration > 0.0f ? motion.acceleration * dt : target;
      const float down = brake > 0.0f ? brake * dt : walk.speed;
      walk.speed = std::max(std::clamp(target, walk.speed - down, walk.speed + up), 0.0f);
      const float move = last ? std::min(walk.speed * dt, distance) : walk.speed * dt;
      walk.x += std::sin(walk.heading) * move;
      walk.z += std::cos(walk.heading) * move;
    }
  } // namespace

  std::int32_t COwnUnitPredictor::LeadFromAnswers(
    const std::span<const std::int32_t> leads
  )
  {
    // Until answers come: a round trip of about a beat and the beat the server takes (the median of a quiet link).
    constexpr std::int32_t kFirstLead = 3;
    // An answer this late (2 seconds) waited out a stalled link: it says how long the stall was, not how long an order
    // takes now. Several orders given into one stall all come back so.
    constexpr std::int32_t kStalledLead = 20;
    std::vector<std::int32_t> sorted;
    sorted.reserve(leads.size() + 1u);
    for (const std::int32_t lead : leads) {
      if (lead <= kStalledLead) {
        sorted.push_back(lead);
      }
    }
    if (sorted.size() < 3u) {
      sorted.push_back(kFirstLead);
    }
    const auto middle = sorted.begin() + static_cast<std::ptrdiff_t>((sorted.size() - 1u) / 2u);
    std::nth_element(sorted.begin(), middle, sorted.end());
    return std::max<std::int32_t>(1, *middle);
  }

  std::int32_t COwnUnitPredictor::Stood(
    const std::int32_t real
  ) const noexcept
  {
    std::int32_t count = mStoodBefore;
    for (const std::array<std::int32_t, 2>& run : mStood) {
      count += std::max(0, std::min(real, run[1]) - run[0] + 1);
    }
    return count;
  }

  std::int32_t COwnUnitPredictor::OrderTick(
    const std::int32_t real
  ) const noexcept
  {
    for (const std::array<std::int32_t, 2>& run : mStood) {
      if (real >= run[0] && real <= run[1]) {
        return Tick(real) + 1;
      }
    }
    return Tick(real);
  }

  void COwnUnitPredictor::OnServerTransform(
    const std::int32_t real,
    const std::uint32_t id,
    const SSynthTransform& at,
    const SPredictMotion& motion
  )
  {
    const std::int32_t beat = Tick(real); // a beat past the newest counts as ticking until `EndServerBeat` says
    SUnit& unit = mUnits[id];
    unit.motion = motion;
    if (const auto waiting = mWaitingPaths.find(id); waiting != mWaitingPaths.end()) {
      // Its route came before the unit did.
      unit.pathBeat = waiting->second.first;
      unit.path = std::move(waiting->second.second);
      mWaitingPaths.erase(waiting);
    }
    if (!unit.history.empty() && unit.history.back().beat >= beat) {
      // The same beat again (a catch-up of one already held): the newer data wins.
      while (!unit.history.empty() && unit.history.back().beat >= beat) {
        unit.history.pop_back();
      }
    }
    unit.history.push_back({beat, at});
  }

  void COwnUnitPredictor::EndServerBeat(
    const std::int32_t real,
    const bool ticked
  )
  {
    const bool stood = real > mNewestReal && !ticked;
    const std::int32_t newestBefore = mNewestReal;
    if (stood) {
      if (!mStood.empty() && mStood.back()[1] == mNewestReal) {
        // The newest beat held had no game time either: nor had the beats between whose views never came.
        mStood.back()[1] = real;
      } else {
        mStood.push_back({real, real});
        if (mStood.size() > kMostStoodRuns) {
          // Kept few, as every beat's lookup walks them: a pause that old lies before anything asked about.
          mStoodBefore += mStood.front()[1] - mStood.front()[0] + 1;
          mStood.erase(mStood.begin());
        }
      }
    }
    mNewestReal = std::max(mNewestReal, real);
    mNewest = Tick(mNewestReal);
    if (stood) {
      // The beat took no game time: what it brought stands for the last beat that ticked, and an order due in it or
      // later goes in that much later in game time.
      for (auto& [id, unit] : mUnits) {
        (void)id;
        if (!unit.history.empty() && unit.history.back().beat > mNewest) {
          SSample kept = unit.history.back();
          kept.beat = mNewest;
          while (!unit.history.empty() && unit.history.back().beat >= mNewest) {
            unit.history.pop_back();
          }
          unit.history.push_back(kept);
        }
        for (SGoal& goal : unit.goals) {
          if (goal.real > newestBefore) {
            goal.beat = OrderTick(goal.real);
          }
        }
      }
    }
    std::erase_if(mWaitingPaths, [this](const auto& waiting) {
      return mNewest - waiting.second.first > kGoalLifeBeats; // its unit never came
    });
    for (auto& [id, unit] : mUnits) {
      (void)id;
      // Goals the data holds: only the newest of them stays (the destination the prediction stops at).
      std::int32_t newestHeld = -1;
      std::uint64_t newestHeldCommand = 0;
      for (const SGoal& goal : unit.goals) {
        if (goal.answered && goal.beat <= mNewest && goal.command >= newestHeldCommand) {
          newestHeldCommand = goal.command;
          newestHeld = goal.beat;
        }
      }
      // The newest order in the data: once the unit acts on it there, how long that took (ReactionBeats).
      SGoal* held = nullptr;
      for (SGoal& goal : unit.goals) {
        if (goal.answered && goal.beat <= mNewest && (held == nullptr || goal.command > held->command)) {
          held = &goal;
        }
      }
      if (
        held != nullptr && held->kind == EGoal::Move && !held->reactionSeen && unit.motion.maxSpeed > 0.0f &&
        !unit.motion.hover && // (an aircraft's start is its own: kHoverReactionBeats)
        mNewest - held->beat < kStartGraceBeats && ReactedSince(unit, held->beat)
      ) {
        held->reactionSeen = true;
        ++mStats.reactionsMeasured;
        mReactions.push_back(std::max(0, FirstChangedStep(unit, held->beat) - held->beat));
        if (mReactions.size() > kReactionWindow) {
          mReactions.pop_front();
        }
        std::vector<std::int32_t> sorted(mReactions.begin(), mReactions.end());
        std::nth_element(
          sorted.begin(), sorted.begin() + static_cast<std::ptrdiff_t>(sorted.size() / 2u), sorted.end()
        );
        mReactionBeats = sorted[sorted.size() / 2u];
      }
      SSynthTransform now;
      const bool known = AuthAt(unit, mNewest, now);
      // A Stop the data shows braking ends when the data's unit speeds up again: an order the client doesn't predict
      // (an attack, a patrol, a queued move), a script, a transport. Kept for its braking time, it held the unit at
      // the data's place without its lead and let it catch up when it ran out.
      SSynthTransform last;
      if (known && AuthAt(unit, mNewest - 1, last) && Distance(last, now) <= kMaxSynthStep) {
        const float step = PlaneLength(now.px - last.px, now.pz - last.pz);
        for (SGoal& goal : unit.goals) {
          if (goal.kind == EGoal::Stop && goal.answered && mNewest > StopShownFrom(goal)) {
            goal.slowest = std::min(goal.slowest, step);
            goal.movedOn = goal.movedOn || step > goal.slowest + kSteadyStepSpread;
          }
        }
      }
      if (unit.motion.hover) {
        // The place a Stop flies it at, while the data still holds the two beats that say it.
        for (SGoal& goal : unit.goals) {
          const std::int32_t before = goal.beat + kHoverStopReactionBeats - 1;
          SSynthTransform held;
          float vx = 0.0f;
          float vz = 0.0f;
          if (
            goal.kind == EGoal::Stop && goal.answered && !goal.anchored && before <= mNewest &&
            AuthAt(unit, before, held) && HoverStepAt(unit, before, vx, vz)
          ) {
            goal.x = held.px + vx * kHoverStopAheadSeconds;
            goal.z = held.pz + vz * kHoverStopAheadSeconds;
            goal.anchored = true;
          }
          if (
            goal.kind == EGoal::Move && goal.answered && goal.underWay == 0 && goal.beat <= mNewest &&
            HoverStepAt(unit, goal.beat, vx, vz)
          ) {
            goal.underWay = PlaneLength(vx, vz) > kHoverSettledSpeed ? 1 : -1;
          }
        }
      }
      std::erase_if(unit.goals, [&](const SGoal& goal) {
        if (!goal.answered || goal.beat > mNewest) {
          return false;
        }
        if (goal.command < newestHeldCommand) {
          return true;
        }
        if (goal.kind == EGoal::Stop && unit.motion.hover) {
          // A hover aircraft's Stop flies it at a place ahead: done once the data shows it settled, or after the
          // time that takes.
          const float speed = known && AuthAt(unit, mNewest - 1, last) && Distance(last, now) <= kMaxSynthStep
            ? PlaneLength(now.px - last.px, now.pz - last.pz) / mConfig.beatSeconds
            : 0.0f;
          return mNewest - goal.beat >= kHoverStopBeats ||
            (mNewest - goal.beat >= kStartGraceBeats && speed < kHoverSettledSpeed);
        }
        if (goal.kind == EGoal::Stop) {
          // A stop has no point to arrive at: it is done once the unit has had the time to brake from its full speed.
          // Kept longer, it would stand for the unit's order while the server moves the unit on something else.
          const float brake = unit.motion.brake > 0.0f ? unit.motion.brake : unit.motion.acceleration;
          const std::int32_t braking = brake > 0.0f && mConfig.beatSeconds > 0.0f
            ? static_cast<std::int32_t>(std::ceil(unit.motion.maxSpeed / (brake * mConfig.beatSeconds))) + 2
            : 0;
          return goal.movedOn || mNewest - goal.beat >= std::max(kStartGraceBeats, std::min(braking, kGoalLifeBeats));
        }
        if (goal.kind == EGoal::Other) {
          // Held while the data may still show the old order's motion; then the unit has no order of the client's.
          return mNewest - goal.beat >= kStartGraceBeats;
        }
        if (mNewest - goal.beat > kGoalLifeBeats) {
          return true;
        }
        return known && newestHeld >= 0 && GroundDistance(now.px, now.pz, goal.x, goal.z) < kArrived;
      });
      Trim(unit);
    }
  }

  void COwnUnitPredictor::Forget(
    const std::uint32_t id
  )
  {
    mUnits.erase(id);
    mWaitingPaths.erase(id);
  }

  void COwnUnitPredictor::OnServerPath(
    const std::int32_t real,
    const std::uint32_t id,
    const std::span<const std::array<float, 2>> corners
  )
  {
    const std::int32_t beat = Tick(real);
    ++mStats.paths;
    const std::size_t kept = std::min(corners.size(), kMostRouteCorners);
    const auto found = mUnits.find(id);
    if (found == mUnits.end()) {
      // The server sends a route once: it waits for its unit's first transform.
      ++mStats.pathsUnknown;
      if (kept == 0u) {
        mWaitingPaths.erase(id);
      } else {
        mWaitingPaths[id] = {beat, {corners.begin(), corners.begin() + static_cast<std::ptrdiff_t>(kept)}};
      }
      return;
    }
    found->second.path.assign(corners.begin(), corners.begin() + static_cast<std::ptrdiff_t>(kept));
    found->second.pathBeat = beat;
  }

  void COwnUnitPredictor::ForgetPaths()
  {
    mWaitingPaths.clear();
    for (auto& [id, unit] : mUnits) {
      (void)id;
      unit.path.clear();
      unit.pathBeat = -1;
    }
  }

  void COwnUnitPredictor::AimApproach(
    const std::uint32_t id,
    const SUnit& unit,
    const SSynthTransform& at,
    const float x,
    const float y,
    const float z,
    const float reach,
    SGoal& goal
  )
  {
    const float dx = x - at.px;
    const float dz = z - at.pz;
    const float distance = PlaneLength(dx, dz);
    // (A hover aircraft circles what it attacks: no point to fly it to.)
    if (unit.motion.hover || reach < 0.0f || distance <= reach + kApproachMargin) {
      goal.kind = EGoal::Other;
      return;
    }
    goal.kind = EGoal::Move;
    goal.x = x - dx / distance * reach;
    goal.y = y;
    goal.z = z - dz / distance * reach;
    goal.guessed = true;
    goal.approach = true;
    if (mPlanner) {
      mPlanner(id, at.px, at.pz, goal.x, goal.z, goal.route);
      goal.routeFrom = {at.px, at.pz};
      if (goal.route.size() > kMostRouteCorners) {
        goal.route.resize(kMostRouteCorners);
      }
      mStats.routesGuessed += goal.route.empty() ? 0u : 1u;
    }
  }

  void COwnUnitPredictor::OnCommandSent(
    SSentCommand command
  )
  {
    ++mStats.commands;
    const std::uint64_t sequence = ++mSent;
    if (command.move && mConfig.enabled) {
      ++mStats.moveCommands;
      // A group keeps its shape around the click (the sim forms it up there): each unit's goal is the target plus its
      // offset from the group's middle, pulled in to a radius that grows with the group.
      struct SMember
      {
        std::uint32_t id = 0;
        SUnit* unit = nullptr;
        SSynthTransform at;
        const SSentCommand::SFirstTarget* first = nullptr;
      };
      std::vector<SMember> group;
      float cx = 0.0f;
      float cz = 0.0f;
      for (std::size_t member = 0; member < command.ids.size(); ++member) {
        const std::uint32_t id = command.ids[member];
        const auto found = mUnits.find(id);
        SSynthTransform at;
        if (found == mUnits.end() || !found->second.motion.leads || !AuthAt(found->second, mNewest, at)) {
          continue;
        }
        if (command.queued && !found->second.goals.empty()) {
          continue; // it has an order of ours the views may not show yet: this one waits behind it
        }
        const bool hasFirst = member < command.first.size() && command.first[member].has_value();
        group.push_back({id, &found->second, at, hasFirst ? &*command.first[member] : nullptr});
        cx += at.px;
        cz += at.pz;
      }
      if (!group.empty()) {
        cx /= static_cast<float>(group.size());
        cz /= static_cast<float>(group.size());
      }
      const float radius = kGroupSpacing * std::sqrt(static_cast<float>(group.size()));
      for (auto& [id, unit, at, first] : group) {
        float ox = group.size() > 1u ? at.px - cx : 0.0f;
        float oz = group.size() > 1u ? at.pz - cz : 0.0f;
        const float length = PlaneLength(ox, oz);
        if (length > radius && length > 1e-6f) {
          ox *= radius / length;
          oz *= radius / length;
        }
        SGoal goal;
        goal.command = sequence;
        goal.x = command.x + ox;
        goal.y = command.y;
        goal.z = command.z + oz;
        goal.real = command.expectedBeat;
        goal.beat = OrderTick(goal.real);
        goal.guessed = group.size() > 1u || command.guess;
        goal.approach = command.guess || command.engages;
        if (unit->motion.hover && (command.guess || command.engages || command.inFormation)) {
          // An aircraft on patrol turns back before its point, one on an attack-move circles what it meets, and one
          // in a formation follows its place in it: the data shows all three.
          goal.kind = EGoal::Other;
        } else if (first != nullptr) {
          // It goes for that first, and stands where it is when that is in reach (an engineer among trees, which was
          // drawn driving off towards the point for a second and then back).
          AimApproach(id, *unit, at, first->x, first->y, first->z, first->reach, goal);
        } else if (mPlanner && !unit->motion.hover) {
          mPlanner(id, at.px, at.pz, goal.x, goal.z, goal.route);
          goal.routeFrom = {at.px, at.pz};
          if (goal.route.size() > kMostRouteCorners) {
            goal.route.resize(kMostRouteCorners);
          }
          mStats.routesGuessed += goal.route.empty() ? 0u : 1u;
        }
        unit->goals.push_back(std::move(goal));
      }
    } else if ((command.approach || command.other) && mConfig.enabled) {
      // An order towards a target (an attack, a build, a reclaim) starts as a move does: the unit turns to the target
      // and gets going. Where it ends is the sim's to say (in range, at its place around a building), so the point is
      // only steered at until the data shows the unit on its way. A unit in reach already, and any other order that
      // replaces a unit's orders, takes the unit off what it was shown doing: it goes by the data's motion.
      mStats.approachCommands += command.approach ? 1u : 0u;
      mStats.otherCommands += command.other ? 1u : 0u;
      for (std::size_t member = 0; member < command.ids.size(); ++member) {
        const std::uint32_t id = command.ids[member];
        const auto found = mUnits.find(id);
        SSynthTransform at;
        if (found == mUnits.end() || !found->second.motion.leads || !AuthAt(found->second, mNewest, at)) {
          continue;
        }
        if (command.queued && !found->second.goals.empty()) {
          continue;
        }
        SGoal goal;
        goal.command = sequence;
        goal.real = command.expectedBeat;
        goal.beat = OrderTick(goal.real);
        const float reach = command.approach && member < command.reach.size() ? command.reach[member] : -1.0f;
        AimApproach(id, found->second, at, command.x, command.y, command.z, reach, goal);
        found->second.goals.push_back(std::move(goal));
      }
    } else if (command.stop && mConfig.enabled) {
      // A stop brakes the unit where it goes: carried on instead, it ran past where the server rests it for a round
      // trip and then crept back.
      ++mStats.stopCommands;
      for (const std::uint32_t id : command.ids) {
        const auto found = mUnits.find(id);
        if (found == mUnits.end() || !found->second.motion.leads) {
          continue;
        }
        SGoal goal;
        goal.kind = EGoal::Stop;
        goal.command = sequence;
        goal.real = command.expectedBeat;
        goal.beat = OrderTick(goal.real);
        found->second.goals.push_back(std::move(goal));
      }
    }
    mPending.push_back(
      {sequence, command.move || command.stop || command.approach || command.other, std::move(command.ids)}
    );
  }

  void COwnUnitPredictor::OnCommandAnswered(
    const std::optional<std::int32_t> beat
  )
  {
    ++mStats.answered;
    if (mPending.empty()) {
      ++mStats.answerOrderLost;
      return;
    }
    const SPending pending = std::move(mPending.front());
    mPending.pop_front();
    if (!beat) {
      ++mStats.refused;
    }
    if (!pending.tracked) {
      return;
    }
    for (const std::uint32_t id : pending.ids) {
      const auto found = mUnits.find(id);
      if (found == mUnits.end()) {
        continue;
      }
      std::vector<SGoal>& goals = found->second.goals;
      if (!beat) {
        std::erase_if(goals, [&](const SGoal& goal) {
          return goal.command == pending.sequence;
        });
        continue;
      }
      for (SGoal& goal : goals) {
        if (goal.command == pending.sequence) {
          goal.real = *beat;
          goal.beat = OrderTick(goal.real);
          goal.answered = true;
        }
      }
    }
  }

  void COwnUnitPredictor::BeginDisplay(
    const std::int32_t displayBeat,
    const std::int32_t leadBeats,
    const bool advanced
  )
  {
    const std::int32_t lead = mConfig.enabled ? std::clamp(leadBeats, 0, std::max(0, mConfig.maxLeadBeats)) : 0;
    mLedReal = displayBeat + lead;
    mLowestReal = displayBeat;
    mDisplayBeat = Tick(mLedReal);
    mLowestDisplay = Tick(displayBeat);
    // Nothing moves on this tick when the beat own units are shown at went through beats without game time since the
    // last one, or lies past the newest view while the game stands there. The second holds a tick whose view is late
    // or lost too: counted as game time, each such tick in a pause drew the units a step on.
    const std::int32_t stood = Stood(mLedReal);
    mHeld = stood > mLedStood || (Standing() && mLedReal >= mNewestReal);
    mLedStood = stood;
    mAdvanced = advanced;
  }

  void COwnUnitPredictor::FaceDrawnStep(
    SUnit& unit,
    const std::int32_t beat,
    const SSynthTransform& raw,
    SSynthTransform& shown
  )
  {
    // Issue #795: a correction fades as an offset of the place alone, so while it faded the unit was drawn moving
    // across its facing, sliding sideways. On the move, the drawn facing keeps to the drawn step the angle the
    // prediction's own facing keeps to its own step (none going forward, half a turn reversing), within the unit's turn
    // rate. The turn joins the rotation correction, so it fades with it once the unit stops or slows, never snapping
    // back. A tick that doesn't follow on from the last (the lead changed) has no step of the unit's own to go by.
    const float least = kFacingStepShare * unit.motion.maxSpeed * mConfig.beatSeconds;
    const float sx = shown.px - unit.shownAt.px;
    const float sz = shown.pz - unit.shownAt.pz;
    if (least <= 0.0f || PlaneLength(sx, sz) < least || beat != unit.rawBeat + 1) {
      return;
    }
    // The prediction's facing against its own step, both from what the client holds now (the last tick's place as
    // shown then can hold data since corrected, a step that isn't the unit's).
    float offset = 0.0f;
    float slideMost = kMostSlide; // the data's own slide, when it shows more (a unit pushed in a crowd)
    bool moving = false;          // the prediction moves the unit this tick: only then is its step held
    SSynthTransform before;
    if (Raw(unit, unit.rawBeat, before)) {
      const float rx = raw.px - before.px;
      const float rz = raw.pz - before.pz;
      if (PlaneLength(rx, rz) >= least) {
        // A step against the unit's own motion is a correction drawing it back: it doesn't turn the unit around.
        if (sx * rx + sz * rz < 0.0f) {
          return;
        }
        // A land unit drives forward or reverses: an angle in between is data that jumped, not the unit's motion.
        moving = true;
        const float off = std::abs(WrapAngle(YawOf(QuatOf(raw)) - std::atan2(rx, rz)));
        offset = off > kPi * 0.5f ? kPi : 0.0f;
        slideMost = std::max(slideMost, off > kPi * 0.5f ? kPi - off : off);
      }
    }
    const float drawnYaw = YawOf(QuatOf(unit.shownAt));
    float turn = WrapAngle(std::atan2(sx, sz) + offset - drawnYaw);
    if (unit.motion.turnRateDegrees > 0.0f) {
      const float most = unit.motion.turnRateDegrees * (kPi / 180.0f) * mConfig.beatSeconds;
      turn = std::clamp(turn, -most, most);
    }
    const float wanted = WrapAngle(drawnYaw + turn);
    // The step keeps to the facing as the unit turns: a new view can turn the drawn path faster than the unit turns,
    // and it then moved across its facing, sliding sideways. What it may not draw yet stays in the correction, drawn
    // once it faces that way.
    const float travel = wanted - offset;
    const float fx = std::sin(travel);
    const float fz = std::cos(travel);
    const float along = sx * fx + sz * fz;
    const float side = sx * fz - sz * fx; // across the facing, to its right
    // A step that goes back past the unit's side is left alone: held, the unit stood turning on the spot while what it
    // held grew, then went the whole way at once.
    const float sideMost = along * std::tan(std::min(slideMost, kPi * 0.49f));
    if (mConfig.stepKeepsFacing && moving && along > 0.0f && std::abs(side) > sideMost) {
      // The share of the side past `sideMost` held back: all of it, or what keeps the correction within its most.
      const float excess = side - std::clamp(side, -sideMost, sideMost);
      const float heldMost = kMostHeldSeconds * unit.motion.maxSpeed;
      const auto heldWith = [&](const float share) {
        return PlaneLength(unit.ex - share * excess * fz, unit.ez + share * excess * fx);
      };
      float share = 1.0f;
      if (heldWith(1.0f) > heldMost) {
        float low = 0.0f;
        float high = 1.0f;
        for (int i = 0; i < 12; ++i) {
          const float mid = 0.5f * (low + high);
          (heldWith(mid) > heldMost ? high : low) = mid;
        }
        share = heldWith(low) <= heldMost ? low : 0.0f;
      }
      if (share > 0.0f) {
        // The step loses that much of its side; the correction keeps it (the place is the data's plus the correction).
        unit.ex -= share * excess * fz;
        unit.ez += share * excess * fx;
        shown.px -= share * excess * fz;
        shown.pz += share * excess * fx;
        ++mStats.slidesHeld;
      }
    }
    SetQuat(shown, Normalized(Multiply(AboutUp(WrapAngle(wanted - YawOf(QuatOf(shown)))), QuatOf(shown))));
    SetQuat(unit.eq, Normalized(Multiply(QuatOf(shown), Conjugate(QuatOf(raw)))));
  }

  bool COwnUnitPredictor::Display(
    const std::uint32_t id,
    SSynthTransform& last,
    SSynthTransform& cur
  )
  {
    const auto found = mUnits.find(id);
    if (found == mUnits.end()) {
      return false;
    }
    SUnit& unit = found->second;
    if (!unit.motion.leads || !mConfig.enabled) {
      unit.shown = false; // shown with everything else from here on
      return false;
    }
    if (unit.motion.hover) {
      return DisplayHover(unit, last, cur);
    }
    if (!mAdvanced || mHeld) {
      // A beat with no display time, or beats that come without game time (a pause, the game over): hold what the
      // screen shows. Carried on from a unit the data holds still, a led unit rolled back to the server's place when
      // the game paused and ran to catch up when it went on.
      if (!unit.shown) {
        return false;
      }
      mStats.heldUnticked += mAdvanced ? 1u : 0u;
      last = unit.shownAt;
      cur = unit.shownAt;
      return true;
    }
    const std::int32_t beat = mDisplayBeat;
    SSynthTransform raw;
    if (!Raw(unit, beat, raw)) {
      return false;
    }
    if (unit.shown) {
      // What the client learned since the last tick, as a correction of that tick's place.
      SSynthTransform again;
      if (Raw(unit, unit.rawBeat, again)) {
        const float dx = unit.rawAt.px - again.px;
        const float dy = unit.rawAt.py - again.py;
        const float dz = unit.rawAt.pz - again.pz;
        const float length = std::sqrt(dx * dx + dy * dy + dz * dz);
        if (length > 1e-4f) {
          ++mStats.corrections;
          mStats.correctionSum += length;
          mStats.correctionMost = std::max(mStats.correctionMost, static_cast<double>(length));
        }
        unit.ex += dx;
        unit.ey += dy;
        unit.ez += dz;
        SetQuat(unit.eq, Normalized(Multiply(Multiply(QuatOf(unit.rawAt), Conjugate(QuatOf(again))), QuatOf(unit.eq))));
      }
      // A tick that doesn't follow on from the last (the lead changed): the screen keeps going from where it was.
      if (beat != unit.rawBeat + 1) {
        SSynthTransform next;
        if (Raw(unit, unit.rawBeat + 1, next)) {
          unit.ex += next.px - raw.px;
          unit.ey += next.py - raw.py;
          unit.ez += next.pz - raw.pz;
          SetQuat(unit.eq, Normalized(Multiply(Multiply(QuatOf(next), Conjugate(QuatOf(raw))), QuatOf(unit.eq))));
        }
      }
      const float error = std::sqrt(unit.ex * unit.ex + unit.ey * unit.ey + unit.ez * unit.ez);
      if (error > mConfig.snapDistance) {
        ++mStats.snaps;
        unit.ex = unit.ey = unit.ez = 0.0f;
        unit.eq = SSynthTransform{};
      } else {
        const float keep = mConfig.smoothSeconds > 0.0f ? std::exp(-mConfig.beatSeconds / mConfig.smoothSeconds) : 0.0f;
        // A large correction faded this way drew half of itself in one tick: where it went the way the unit moves (the
        // prediction switching from an order's start to the data's motion, two views in one) that tick showed as a
        // jump. The share that lengthens the drawn step is held to half of the step the prediction takes (and a little
        // more, so a unit standing still settles); a share that shortens it is drawn as before, as holding that back
        // too stopped units that were getting going or braking.
        float release = 1.0f - keep; // the share of the correction this tick draws
        if (release > 0.0f) {
          const float sx = raw.px + unit.ex - unit.shownAt.px; // the step drawn with none of it
          const float sz = raw.pz + unit.ez - unit.shownAt.pz;
          const float step = PlaneLength(sx, sz);
          const float errorFlat = PlaneLength(unit.ex, unit.ez);
          const float most = std::max(
            (1.0f + kCorrectionStepShare) * step,
            step + std::max(kLeastCorrectionStep, kCorrectionErrorShare * errorFlat)
          );
          const float dx = sx - release * unit.ex;
          const float dz = sz - release * unit.ez;
          if (errorFlat > 1e-6f && PlaneLength(dx, dz) > most) {
            // The largest share whose drawn step stays within `most`: |s - t e| = most, the root above 0.
            const float ee = errorFlat * errorFlat;
            const float se = sx * unit.ex + sz * unit.ez;
            const float rest = step * step - most * most; // <= 0
            const float t = (se + std::sqrt(std::max(0.0f, se * se - ee * rest))) / ee;
            release = std::clamp(t, 0.0f, release);
          }
        }
        const float keepPlace = 1.0f - release;
        unit.ex *= keepPlace;
        unit.ey *= keepPlace;
        unit.ez *= keepPlace;
        SetQuat(unit.eq, Fade(QuatOf(unit.eq), keep));
        // Running ahead of the newest view, the prediction carries the data's last change of pace on: a unit the server
        // slows for a few beats on a new order (0.175 a beat down to 0.015 and back) was drawn stopping dead, stepping
        // back and then rushing on, a stall on screen where the server's own motion showed none.
        // The step held is no longer than the unit's own at full speed: a snap or a fast correction drew more.
        const float drawnStep = PlaneLength(unit.stepX, unit.stepZ);
        const float lastStep = std::min(drawnStep, unit.motion.maxSpeed * mConfig.beatSeconds);
        if (lastStep > kLeastFlooredStep && !unit.goals.empty() && unit.goals.back().kind == EGoal::Move) {
          const SGoal& goal = unit.goals.back();
          const float ux = unit.stepX / drawnStep;
          const float uz = unit.stepZ / drawnStep;
          const float goalAway = PlaneLength(goal.x - unit.shownAt.px, goal.z - unit.shownAt.pz);
          SSynthTransform newest;
          SSynthTransform beforeNewest;
          const bool serverGoesOn = AuthAt(unit, mNewest, newest) && AuthAt(unit, mNewest - 1, beforeNewest) &&
            (newest.px - beforeNewest.px) * ux + (newest.pz - beforeNewest.pz) * uz > 0.0f;
          if (goalAway > kFloorGoalSteps * lastStep && serverGoesOn) {
            const float along = (raw.px + unit.ex - unit.shownAt.px) * ux + (raw.pz + unit.ez - unit.shownAt.pz) * uz;
            const float least = kStepFloorShare * lastStep;
            if (along < least) {
              unit.ex += (least - along) * ux;
              unit.ez += (least - along) * uz;
            }
          }
        }
      }
    }
    SSynthTransform shown = raw;
    shown.px += unit.ex;
    shown.py += unit.ey;
    shown.pz += unit.ez;
    SetQuat(shown, Normalized(Multiply(QuatOf(unit.eq), QuatOf(raw))));
    if (unit.shown) {
      FaceDrawnStep(unit, beat, raw, shown);
    }

    last = unit.shown ? unit.shownAt : shown;
    unit.stepX = shown.px - last.px;
    unit.stepZ = shown.pz - last.pz;
    cur = shown;
    unit.shown = true;
    unit.shownAt = shown;
    unit.rawAt = raw;
    unit.rawBeat = beat;
    ++mStats.displayed;
    mStats.ledDisplayed += beat > mLowestDisplay ? 1u : 0u;
    mStats.predictedDisplayed += beat > mNewest ? 1u : 0u;
    return true;
  }

  void COwnUnitPredictor::ForEachUnit(
    const std::function<void(std::uint32_t)>& visit
  ) const
  {
    for (const auto& [id, unit] : mUnits) {
      (void)unit;
      visit(id);
    }
  }

  bool COwnUnitPredictor::RawAt(
    const std::uint32_t id,
    const std::int32_t real,
    SSynthTransform& out
  ) const
  {
    const auto found = mUnits.find(id);
    return found != mUnits.end() && Raw(found->second, Tick(real), out);
  }

  float COwnUnitPredictor::ShownLeadOf(
    const std::uint32_t id
  ) const
  {
    const auto found = mUnits.find(id);
    if (found != mUnits.end() && found->second.motion.hover) {
      return found->second.hoverLead;
    }
    return static_cast<float>(ShownLead());
  }

  bool COwnUnitPredictor::LeadAt(
    const std::uint32_t id,
    const std::int32_t real,
    SSynthTransform& out
  ) const
  {
    const std::int32_t beat = Tick(real);
    const auto found = mUnits.find(id);
    if (found == mUnits.end() || !mConfig.enabled) {
      return false;
    }
    const SUnit& unit = found->second;
    if (!unit.motion.leads || !unit.shown) {
      return false;
    }
    // `unit.ex/ey/ez` and `unit.eq` are the correction on `mDisplayBeat`; for a future beat they will have faded over
    // the ticks until that beat is displayed.
    const std::int32_t ticksAhead = std::max(0, beat - mDisplayBeat);
    const float decay = ticksAhead == 0
      ? 1.0f
      : (mConfig.smoothSeconds > 0.0f
           ? std::exp(-static_cast<float>(ticksAhead) * mConfig.beatSeconds / mConfig.smoothSeconds)
           : 0.0f);
    // Hold `unit.shownAt` only while the display itself is held at the pause holding `mLedReal` and `real` is at or
    // past that pause's start; when the display lags behind a new pause (`mHeld == false`), fall through to `Raw`.
    bool held = mHeld;
    if (held) {
      for (auto it = mStood.rbegin(); it != mStood.rend(); ++it) {
        if ((*it)[0] <= mLedReal) {
          held = real >= (*it)[0];
          break;
        }
      }
    }
    if (unit.motion.hover) {
      // Match `DisplayHover`: while held in a pause with a non-zero hover lead, keep `unit.shownAt` even if `full ==
      // 0`.
      if (held && unit.hoverLead > 0.0f) {
        out = unit.shownAt;
        return true;
      }
      // Where it is drawn with the lead it has now (a part of the full one while that grows or shrinks).
      // Remove the real-beat lead before converting to game time so a pause inside the lead window doesn't shift `at`.
      const std::int32_t baseReal = real - (mLedReal - mLowestReal);
      const std::int32_t baseTick = Tick(baseReal);
      const float full = static_cast<float>(std::max(beat - baseTick, 0));
      const float lead = std::min(unit.hoverLead, full);
      if (lead <= 0.0f) {
        return false;
      }
      const float at = static_cast<float>(baseTick) + lead;
      const float whole = std::floor(at);
      if (!RawBetween(unit, static_cast<std::int32_t>(whole), at - whole, out)) {
        return false;
      }
      out.px += unit.ex * decay;
      out.py += unit.ey * decay;
      out.pz += unit.ez * decay;
      return true;
    }
    if (held) {
      out = unit.shownAt; // the screen holds it there for as long as the game stands
      return true;
    }
    SSynthTransform raw;
    if (!Raw(unit, beat, raw)) {
      return false;
    }
    out = raw;
    out.px += unit.ex * decay;
    out.py += unit.ey * decay;
    out.pz += unit.ez * decay;
    SetQuat(out, Normalized(Multiply(Fade(QuatOf(unit.eq), decay), QuatOf(raw))));
    return true;
  }

  bool COwnUnitPredictor::AuthAt(
    const SUnit& unit,
    const std::int32_t beat,
    SSynthTransform& out
  )
  {
    const SSample* best = nullptr;
    for (auto it = unit.history.rbegin(); it != unit.history.rend(); ++it) {
      if (it->beat <= beat) {
        best = &*it;
        break;
      }
    }
    if (best == nullptr) {
      // Older than anything held: the oldest is the best guess (a unit first seen after that beat).
      if (unit.history.empty()) {
        return false;
      }
      best = &unit.history.front();
    }
    out = best->at;
    return true;
  }

  std::int32_t COwnUnitPredictor::AuthBefore(
    const SUnit& unit,
    const std::int32_t beat,
    SSynthTransform& out
  )
  {
    for (auto it = unit.history.rbegin(); it != unit.history.rend(); ++it) {
      if (it->beat < beat) {
        out = it->at;
        return beat - it->beat;
      }
    }
    return 0;
  }

  bool COwnUnitPredictor::HoverStepAt(
    const SUnit& unit,
    const std::int32_t beat,
    float& vx,
    float& vz
  ) const
  {
    // Views can be missing (lost, or a link cut for seconds): the way between two that came is flown over the beats
    // between them, and over more than a few the data doesn't say how fast it flies now.
    SSynthTransform at;
    SSynthTransform earlier;
    const std::int32_t stale = AuthBefore(unit, beat + 1, at);
    const std::int32_t back = stale == 1 ? AuthBefore(unit, beat, earlier) : 0;
    if (back < 1 || back > kHoverMostGap || Distance(earlier, at) > kMaxSynthStep * static_cast<float>(back)) {
      return false;
    }
    const float time = mConfig.beatSeconds * static_cast<float>(back);
    vx = (at.px - earlier.px) / time;
    vz = (at.pz - earlier.pz) / time;
    return true;
  }

  const COwnUnitPredictor::SGoal* COwnUnitPredictor::GoalAt(
    const SUnit& unit,
    const std::int32_t beat
  ) const
  {
    const SGoal* best = nullptr;
    for (const SGoal& goal : unit.goals) {
      // The unit acts on an order `reaction` beats after it goes in, as the server's data shows it does; a goal the
      // server hasn't answered isn't in the data at any beat the client holds.
      const std::int32_t reaction = goal.kind == EGoal::Stop ? kStopReactionBeats : mReactionBeats;
      const std::int32_t from = goal.answered ? goal.beat + reaction : std::max(goal.beat + reaction, mNewest + 1);
      if (from <= beat && (best == nullptr || goal.command > best->command)) {
        best = &goal;
      }
    }
    return best;
  }

  std::int32_t COwnUnitPredictor::StopShownFrom(
    const SGoal& stop
  ) const noexcept
  {
    const std::int32_t from = stop.beat + kStopReactionBeats;
    return stop.answered ? from : std::max(from, mNewest + 1);
  }

  float COwnUnitPredictor::SteadyStep(
    const SUnit& unit,
    const std::int32_t beat
  ) const
  {
    SSynthTransform later;
    if (!AuthAt(unit, beat, later)) {
      return 0.0f;
    }
    float newest = 0.0f;
    float sum = 0.0f;
    std::int32_t count = 0;
    for (std::int32_t back = 1; back <= kSteadySteps; ++back) {
      SSynthTransform earlier;
      if (!AuthAt(unit, beat - back, earlier) || Distance(earlier, later) > kMaxSynthStep) {
        break;
      }
      const float length = PlaneLength(later.px - earlier.px, later.pz - earlier.pz);
      if (count == 0) {
        newest = length;
      } else if (std::abs(length - newest) > kSteadyStepSpread) {
        break; // a change of pace, not the wire's rounding
      }
      sum += length;
      ++count;
      later = earlier;
    }
    return count > 0 ? sum / static_cast<float>(count) : 0.0f;
  }

  bool COwnUnitPredictor::ReactedSince(
    const SUnit& unit,
    const std::int32_t beat
  ) const
  {
    SSynthTransform a0;
    SSynthTransform a1;
    SSynthTransform n0;
    SSynthTransform n1;
    if (
      !AuthAt(unit, beat - 2, a0) || !AuthAt(unit, beat - 1, a1) || !AuthAt(unit, mNewest - 1, n0) ||
      !AuthAt(unit, mNewest, n1)
    ) {
      return true;
    }
    const float dx = (n1.px - n0.px) - (a1.px - a0.px);
    const float dz = (n1.pz - n0.pz) - (a1.pz - a0.pz);
    const float fullStep = unit.motion.maxSpeed * mConfig.beatSeconds;
    if (PlaneLength(dx, dz) > kReactedStep * fullStep) {
      return true;
    }
    return std::abs(WrapAngle(YawOf(QuatOf(n1)) - YawOf(QuatOf(a1)))) > kReactedTurnRadians;
  }

  std::int32_t COwnUnitPredictor::FirstChangedStep(
    const SUnit& unit,
    const std::int32_t beat
  ) const
  {
    SSynthTransform a0;
    SSynthTransform a1;
    if (!AuthAt(unit, beat - 2, a0) || !AuthAt(unit, beat - 1, a1)) {
      return mNewest;
    }
    const float fullStep = unit.motion.maxSpeed * mConfig.beatSeconds;
    const float yaw = YawOf(QuatOf(a1));
    SSynthTransform previous = a1;
    for (std::int32_t at = beat; at <= mNewest; ++at) {
      SSynthTransform here;
      if (!AuthAt(unit, at, here)) {
        return mNewest;
      }
      const float dx = (here.px - previous.px) - (a1.px - a0.px);
      const float dz = (here.pz - previous.pz) - (a1.pz - a0.pz);
      if (
        PlaneLength(dx, dz) > kChangedStep * fullStep ||
        std::abs(WrapAngle(YawOf(QuatOf(here)) - yaw)) > kChangedTurnRadians
      ) {
        return at;
      }
      previous = here;
    }
    return mNewest;
  }

  bool COwnUnitPredictor::Raw(
    const SUnit& unit,
    const std::int32_t beat,
    SSynthTransform& out
  ) const
  {
    if (mNewest < 0) {
      return AuthAt(unit, beat, out);
    }
    if (unit.motion.hover) {
      return RawHover(unit, beat, out);
    }
    // The destination the data's last order goes to: carrying on stops there.
    const SGoal* destination = nullptr;
    for (const SGoal& goal : unit.goals) {
      if (goal.answered && goal.beat <= mNewest && (destination == nullptr || goal.command > destination->command)) {
        destination = &goal;
      }
    }
    // The server took the order, but its data doesn't show the unit acting on it yet (the sim starts a move a few
    // beats after the order goes in): the prediction runs on from the beat before it, as the unit stood then, instead
    // of carrying the unit straight on from the newest view. Carried on, a unit already walking showed its turn only
    // once the server's came, as late as with no prediction at all.
    std::int32_t from = mNewest;
    // A group's unit turns into its formation slowly, and its data's small changes of pace and heading crossed the
    // reaction thresholds one beat and not the next: the prediction switched between running from the order's beat and
    // carrying the data on every few ticks. For it, the first beat the data showed it acting (`reactionSeen`) holds.
    const bool reacted = destination != nullptr &&
      (destination->guessed ? destination->reactionSeen : ReactedSince(unit, destination->beat));
    // Whether the data's last order has a point the unit goes to.
    const bool toPoint = destination != nullptr && destination->kind == EGoal::Move;
    const std::int32_t grace = toPoint && destination->approach
      ? std::min(kStartGraceBeats, mReactionBeats + kApproachGraceBeats)
      : kStartGraceBeats;
    const bool sinceOrder = toPoint && unit.motion.maxSpeed > 0.0f && mNewest - destination->beat < grace && !reacted;
    if (sinceOrder) {
      from = destination->beat - 1;
    }
    if (beat <= from) {
      return AuthAt(unit, beat, out);
    }
    SSynthTransform now;
    if (!AuthAt(unit, from, now)) {
      return false;
    }
    SSynthTransform before = now;
    (void)AuthAt(unit, from - 1, before);
    if (Distance(before, now) > kMaxSynthStep) {
      before = now; // a teleport: no motion to carry on
    }

    const float dt = mConfig.beatSeconds;
    const SPredictMotion& motion = unit.motion;
    // A blueprint without MaxBrake brakes at MaxAcceleration, as the engine's steering does (SteeringParams,
    // else the acceleration stays). Without this the commanders, which have none, stopped dead in the
    // prediction when sent the other way.
    const float brake = motion.brake > 0.0f ? motion.brake : motion.acceleration;
    float x = now.px;
    float y = now.py;
    float z = now.pz;
    const float vx = now.px - before.px; // per beat
    const float vy = now.py - before.py;
    const float vz = now.pz - before.pz;
    float speed = PlaneLength(vx, vz) / dt; // per second
    const float baseYaw = YawOf(QuatOf(now));
    const float turnPerBeat = WrapAngle(baseYaw - YawOf(QuatOf(before)));
    float heading = speed > 0.05f ? std::atan2(vx, vz) : baseYaw;
    float facing = baseYaw; // where the model points (moving backwards it differs from the heading)
    // Carrying on keeps the last beat's turn of the step and change of its length too (constant turn rate and
    // acceleration), held to the blueprint's turn rate and speed: a unit turning round on an order the data holds
    // keeps turning instead of going straight on until the next view.
    float stepTurn = 0.0f;
    float stepGain = 0.0f;
    {
      SSynthTransform before2 = before;
      (void)AuthAt(unit, from - 2, before2);
      const float ux = before.px - before2.px;
      const float uz = before.pz - before2.pz;
      const float stepLength = PlaneLength(vx, vz);
      const float lastLength = PlaneLength(ux, uz);
      if (Distance(before2, before) <= kMaxSynthStep && stepLength > 1e-3f && lastLength > 1e-3f) {
        const float most = motion.turnRateDegrees > 0.0f ? motion.turnRateDegrees * (kPi / 180.0f) * dt : kPi;
        stepTurn = std::clamp(WrapAngle(std::atan2(vx, vz) - std::atan2(ux, uz)), -most, most);
        stepGain = stepLength - lastLength;
        if (destination != nullptr && destination->guessed) {
          // A unit moving in a formation changes its pace a little from beat to beat to keep its place: carried on
          // every beat ahead, one beat's change moved the prediction back and forth by several steps. A change counts
          // when the beat before changed the pace the same way (braking, getting going).
          SSynthTransform before3 = before2;
          (void)AuthAt(unit, from - 3, before3);
          const float earlierLength = PlaneLength(before2.px - before3.px, before2.pz - before3.pz);
          if (Distance(before3, before2) > kMaxSynthStep || stepGain * (lastLength - earlierLength) <= 0.0f) {
            stepGain = 0.0f;
          }
        }
      }
    }
    float carryX = vx;
    float carryZ = vz;
    bool stopShown = false;  // the data shows the unit braking on a Stop
    float stopBrake = brake; // what a Stop brakes the unit at
    {
      // A unit with a Stop brakes from its pace before it, which one step off the wire gives only roughly (SteadyStep).
      const SGoal* stop = nullptr;
      for (const SGoal& goal : unit.goals) {
        if (goal.kind == EGoal::Stop && (stop == nullptr || goal.command > stop->command)) {
          stop = &goal;
        }
      }
      const float stepLength = PlaneLength(vx, vz);
      if (stop != nullptr && stop == destination && mNewest >= StopShownFrom(*stop)) {
        // The data shows the stop: the unit is as many braking steps on as the sim made since, from where the data
        // has it, and is shown a beat behind (kStopReactionBeats). A unit the data rests has stopped, whatever
        // stopped it.
        stopShown = true;
        const std::int32_t shownFrom = StopShownFrom(*stop);
        const float before = SteadyStep(unit, shownFrom - 1) / dt;
        float steps = static_cast<float>(mNewest - shownFrom + kStopFirstBrakeSteps);
        // A unit with another in its way when the Stop comes (a group's, mostly) is braked twice as hard by the sim,
        // and comes to rest in half the way. The first view after the Stop tells the two apart: it holds one step of
        // the hard braking, shorter than the pace before, where the usual stop's holds two steps.
        SSynthTransform first;
        SSynthTransform start;
        // (Only from the two views themselves: with one of them missing, the step between the places held is not the
        // stop's first.)
        const auto heldAt = [&unit](const std::int32_t at) {
          for (auto it = unit.history.rbegin(); it != unit.history.rend() && it->beat >= at; ++it) {
            if (it->beat == at) {
              return true;
            }
          }
          return false;
        };
        if (
          brake > 0.0f && heldAt(shownFrom) && heldAt(shownFrom - 1) && AuthAt(unit, shownFrom, first) &&
          AuthAt(unit, shownFrom - 1, start)
        ) {
          const float pace = before * dt;
          const float slowed = brake * dt * dt;
          const float hard = std::max(pace - 2.0f * slowed, 0.0f);
          if (PlaneLength(first.px - start.px, first.pz - start.pz) < hard + 0.5f * std::max(pace - slowed, 0.0f)) {
            stopBrake = 2.0f * brake;
            steps = static_cast<float>(mNewest - shownFrom + 1);
          }
        }
        speed = stepLength > 1e-3f && brake > 0.0f ? std::max(before - stopBrake * dt * steps, 0.0f) : 0.0f;
        carryX = std::sin(heading) * speed * dt;
        carryZ = std::cos(heading) * speed * dt;
      } else if (stop != nullptr && stepLength > 1e-3f) {
        const float steady = SteadyStep(unit, from);
        speed = steady / dt;
        carryX = vx * (steady / stepLength);
        carryZ = vz * (steady / stepLength);
      }
    }
    // Whether the data shows the unit going for its order's target: slow (getting going, for a while after the order),
    // heading within 45 degrees of it, or turning towards it. Then the model steers it there, as the sim's steering
    // does; a unit the data shows going elsewhere (a path around something) is carried on instead.
    bool forDestination = false;
    // Heading at it at a steady speed: what holds it below its blueprint's speed (a slope, a crowd) goes on.
    bool cruising = false;
    if (toPoint) {
      const float stepLength = PlaneLength(vx, vz);
      if (stepLength > 1e-3f) {
        const float off = WrapAngle(std::atan2(destination->x - now.px, destination->z - now.pz) - std::atan2(vx, vz));
        forDestination = std::abs(off) < kPi * 0.25f || off * stepTurn > 0.0f;
        cruising = stepLength >= 0.3f * motion.maxSpeed * dt && std::abs(off) < kPi * 0.25f &&
          stepGain <= 0.01f * motion.maxSpeed * dt;
      }
      if (stepLength < 0.3f * motion.maxSpeed * dt && mNewest - destination->beat < grace) {
        forDestination = true; // getting going: a path search, a turn on the spot
      }
    }

    // Issue #795: the server's route for the order the data holds (a route it sent after that order went in), or for
    // whatever moves the unit when no order of this client's does. Then the unit steers from corner to corner, as the
    // server's navigator does, instead of straight at the order's point through what stands in the way; a route cut
    // short ends at the order's point.
    std::array<std::array<float, 2>, kMostRouteCorners + 1u> routeAt{};
    std::size_t routeSize = 0;
    // An order the client doesn't predict has the route the server sent after it, with no point of the client's.
    const bool routeForOrder =
      destination != nullptr && (toPoint || destination->kind == EGoal::Other) && unit.pathBeat >= destination->beat;
    if (motion.maxSpeed > 0.0f && !unit.path.empty() && (destination == nullptr ? unit.goals.empty() : routeForOrder)) {
      for (const std::array<float, 2>& point : unit.path) {
        routeAt[routeSize++] = point; // `OnServerPath` keeps at most kMostRouteCorners
      }
      const std::array<float, 2>& end = routeAt[routeSize - 1u];
      // (A guessed point isn't where the unit ends: the server's route is.)
      if (
        toPoint && !destination->guessed && GroundDistance(end[0], end[1], destination->x, destination->z) > kArrived
      ) {
        routeAt[routeSize++] = {destination->x, destination->z};
      }
    }
    const std::span<const std::array<float, 2>> route(routeAt.data(), routeSize);
    std::size_t corner = 0;
    bool routeCruising = false; // as `cruising`, towards its first corner
    bool forRoute = true;       // as `forDestination`, towards its next corner (with `routeWhileFollowed`)
    if (!route.empty()) {
      while (corner + 1u < route.size() && GroundDistance(x, z, route[corner][0], route[corner][1]) < kCornerReached) {
        ++corner;
      }
      const float stepLength = PlaneLength(vx, vz);
      float off = 0.0f;
      if (stepLength > 1e-3f) {
        off = WrapAngle(std::atan2(route[corner][0] - now.px, route[corner][1] - now.pz) - std::atan2(vx, vz));
        routeCruising = stepLength >= 0.3f * motion.maxSpeed * dt && std::abs(off) < kPi * 0.25f &&
          stepGain <= 0.01f * motion.maxSpeed * dt;
      }
      // Not judged before the data shows the unit acting on its order (its motion is the old one), while it gets going,
      // nor just past a corner whose next leg bends away before the unit has turned. A unit the data holds still gets
      // going only on a fresh order of ours or a fresh route; on an older one it is held (blocked, waiting in a crowd)
      // and isn't walked along the route.
      if (mConfig.routeWhileFollowed && !sinceOrder) {
        const bool still = stepLength <= 1e-3f;
        const bool slow = stepLength < 0.3f * motion.maxSpeed * dt;
        const bool freshOrder = destination != nullptr && mNewest - destination->beat < kStartGraceBeats;
        const bool freshRoute = mNewest - unit.pathBeat < kStartGraceBeats;
        const bool gettingGoing = still ? (freshOrder || freshRoute) : slow && (destination == nullptr || freshOrder);
        const bool atCorner =
          corner > 0u && GroundDistance(x, z, route[corner - 1u][0], route[corner - 1u][1]) < 2.0f * kCornerReached;
        const bool heading = !still && (std::abs(off) < kPi * 0.25f || off * stepTurn > 0.0f);
        // Standing on the route's end there is no way to it to judge the heading by: the unit has arrived, and carried
        // on it went past the end by the beats it is led.
        const bool atEnd =
          corner + 1u == route.size() && GroundDistance(x, z, route[corner][0], route[corner][1]) <= kRouteEndReached;
        forRoute = gettingGoing || atCorner || heading || atEnd;
      }
    }

    // Issue #795: a goal steered at goes by the route the client guessed for it round what it knows stands in the way
    // (PredictRoute.h), until the server's route for the order takes over above.
    const SGoal* guessGoal = nullptr;
    std::size_t guessCorner = 0;
    bool carried = false; // the last step was carried on: `speed` and `heading` are behind `carryX`, `carryZ`

    const std::int32_t steps = std::min(beat - from - (stopShown ? 1 : 0), kMostPredictedBeats);
    for (std::int32_t step = 1; step <= steps; ++step) {
      const std::int32_t at = from + step;
      const SGoal* goal = GoalAt(unit, at);
      // On the route: the order it is for is the one the unit follows at this beat (none: no order of ours).
      const bool alongRoute = !route.empty() && goal == destination && forRoute;
      if (alongRoute) {
        SWalk walk{x, z, speed, facing, heading};
        StepAlong(walk, motion, brake, dt, routeCruising ? PlaneLength(vx, vz) / dt : -1.0f, route, corner);
        x = walk.x;
        z = walk.z;
        speed = walk.speed;
        facing = walk.facing;
        heading = walk.heading;
        continue;
      }
      if (goal != nullptr && goal->kind == EGoal::Stop) {
        // A Stop: the unit brakes along the way it goes, as the sim's steering does once its order is gone, in the
        // data's view of it too. The data's own steps aren't carried on: the first one after a stop is two braking
        // steps long, which read as the unit speeding up.
        if (carried) {
          const float length = PlaneLength(carryX, carryZ);
          speed = length / dt;
          heading = length > 1e-6f ? std::atan2(carryX, carryZ) : heading;
          carried = false;
        }
        speed = std::max(speed - (stopBrake > 0.0f ? stopBrake * dt : speed), 0.0f);
        carryX = std::sin(heading) * speed * dt;
        carryZ = std::cos(heading) * speed * dt;
        stepTurn = 0.0f;
        stepGain = 0.0f;
        x += carryX;
        z += carryZ;
        continue;
      }
      bool steer = false;
      bool following = false; // an order the data holds, and shows the unit acting on
      if (goal != nullptr && goal->kind == EGoal::Move && motion.maxSpeed > 0.0f) {
        const bool inData = goal->answered && goal->beat <= mNewest;
        const float distance = GroundDistance(x, z, goal->x, goal->z);
        // An order the data doesn't hold yet, one it holds that the unit doesn't act on in it yet, or one it holds
        // that the data shows the unit going for.
        // A group's guessed point isn't steered at once the data shows the unit on its way: the sim sends it to its
        // own place in the formation, and the data's motion goes there.
        following = inData && !(sinceOrder && goal == destination) && goal == destination && forDestination &&
          distance > kArrived && !goal->guessed;
        steer = !inData || (sinceOrder && goal == destination) || following;
        if (!route.empty() && goal == destination && !forRoute) {
          steer =
            false; // off the server's route by the data: carried on, not back to the guess or straight at the point
        }
      }
      if (steer && !goal->route.empty()) {
        if (guessGoal != goal) {
          // Where the prediction starts the unit may be past a corner already (the data's unit went on): it goes on
          // from the leg of the route nearest to it, not back to the first corner.
          guessGoal = goal;
          guessCorner = NearestLeg(goal->routeFrom, goal->route, x, z);
        }
        SWalk walk{x, z, speed, facing, heading};
        StepAlong(
          walk, motion, brake, dt, following && cruising ? PlaneLength(vx, vz) / dt : -1.0f, goal->route, guessCorner
        );
        x = walk.x;
        z = walk.z;
        speed = walk.speed;
        facing = walk.facing;
        heading = walk.heading;
        continue;
      }
      if (steer) {
        const float dx = goal->x - x;
        const float dz = goal->z - z;
        const float distance = PlaneLength(dx, dz);
        if (distance > 0.05f) {
          const float wanted = std::atan2(dx, dz);
          const float turn = WrapAngle(wanted - facing);
          const float most =
            motion.turnRateDegrees > 0.0f ? motion.turnRateDegrees * (kPi / 180.0f) * dt : std::abs(turn);
          facing = WrapAngle(facing + std::clamp(turn, -most, most));
          heading = facing;
          // Slow enough to stop at the target; barely moving while facing away from it. Following an order the data
          // holds, no faster than the data shows unless it shows the unit speeding up (a slope or a crowd holds a unit
          // below its blueprint's speed).
          float target = motion.maxSpeed;
          if (following && cruising) {
            target = std::min(target, PlaneLength(vx, vz) / dt);
          }
          if (brake > 0.0f) {
            target = std::min(target, std::sqrt(2.0f * brake * distance));
          }
          const float off = std::abs(WrapAngle(wanted - facing));
          if (off > kPi * 0.5f) {
            target = std::min(target, motion.maxSpeed * 0.1f);
          }
          const float up = motion.acceleration > 0.0f ? motion.acceleration * dt : target;
          const float down = brake > 0.0f ? brake * dt : speed;
          speed = std::clamp(target, speed - down, speed + up);
          speed = std::max(speed, 0.0f);
          const float move = std::min(speed * dt, distance);
          x += std::sin(heading) * move;
          z += std::cos(heading) * move;
        } else {
          speed = 0.0f;
        }
      } else {
        // Carried on by the last beat's motion, stopping at the data's destination when that is a move's point.
        const bool atPoint = toPoint && !destination->guessed;
        carried = true;
        const float carriedLength = PlaneLength(carryX, carryZ);
        if (carriedLength > 1e-6f) {
          const float current = std::atan2(carryX, carryZ);
          float turned = current + stepTurn;
          if (atPoint) {
            // A turn towards the destination ends once the step points at it (the end of a turn on an order).
            const float toward = WrapAngle(std::atan2(destination->x - x, destination->z - z) - current);
            if (toward * stepTurn > 0.0f && std::abs(stepTurn) > std::abs(toward)) {
              turned = current + toward;
            }
          }
          const float length =
            std::clamp(carriedLength + stepGain, 0.0f, std::max(motion.maxSpeed * dt, carriedLength));
          carryX = std::sin(turned) * length;
          carryZ = std::cos(turned) * length;
        }
        float sx = carryX;
        float sz = carryZ;
        if (atPoint) {
          const float distance = GroundDistance(x, z, destination->x, destination->z);
          const float stepLength = PlaneLength(sx, sz);
          if (stepLength > distance && stepLength > 1e-6f) {
            sx *= distance / stepLength;
            sz *= distance / stepLength;
          }
          if (distance < 0.05f) {
            sx = 0.0f;
            sz = 0.0f;
          }
        }
        x += sx;
        z += sz;
        y += motion.groundFollow ? 0.0f : vy;
        facing = WrapAngle(facing + turnPerBeat);
      }
    }

    out = now;
    out.px = x;
    out.pz = z;
    out.py = motion.groundFollow && mHeights ? mHeights(x, z) : y;
    SetQuat(out, Normalized(Multiply(AboutUp(WrapAngle(facing - baseYaw)), QuatOf(now))));
    return true;
  }

  bool COwnUnitPredictor::RawHover(
    const SUnit& unit,
    const std::int32_t beat,
    SSynthTransform& out
  ) const
  {
    SSynthTransform now;
    if (beat <= mNewest || !AuthAt(unit, mNewest, now)) {
      return AuthAt(unit, beat, out);
    }
    const SPredictMotion& motion = unit.motion;
    const float dt = mConfig.beatSeconds;
    const float top = motion.maxSpeed;
    // The sim flies an aircraft that isn't winged at a point: it wants the velocity towards the point whose length is
    // the distance, at most its top speed, and accelerates by `KMove` times that less the velocity times a damping
    // (`KMove` at top speed, more as the wanted speed drops, at most `KMoveDamping`). The place moves by the mean of
    // the beat's two velocities.
    struct STarget
    {
      bool has = false;
      float x = 0.0f;
      float z = 0.0f;
    };
    // (Whether it flies now stands for an order the data doesn't hold yet.)
    float stepX = 0.0f; // the velocity of its last step
    float stepZ = 0.0f;
    if (!HoverStepAt(unit, mNewest, stepX, stepZ)) {
      // The data doesn't say how it flies now (its views were missing for more than a few beats): where the newest
      // has it, until the next view tells.
      out = now;
      return true;
    }
    const bool fliesNow = PlaneLength(stepX, stepZ) > kHoverSettledSpeed;
    const auto actsFrom = [this, fliesNow](const SGoal& goal) {
      const bool underWay = goal.underWay != 0 ? goal.underWay > 0 : fliesNow;
      const std::int32_t from = goal.beat +
        (goal.kind == EGoal::Stop ? kHoverStopReactionBeats
           : underWay             ? kHoverUnderWayReactionBeats
                                  : kHoverReactionBeats);
      return goal.answered ? from : std::max(from, mNewest + 1);
    };
    // A Stop flies the aircraft at the place a second of its flight ahead of where it was when the Stop went in.
    // (`sx`, `sz`: the velocity of its last step.)
    std::uint64_t anchorOf = 0;
    bool anchorKnown = false;
    float anchorX = 0.0f;
    float anchorZ = 0.0f;
    const auto targetAt = [&](const std::int32_t at, const float x, const float z, const float sx, const float sz) {
      const SGoal* goal = nullptr;
      for (const SGoal& candidate : unit.goals) {
        if (actsFrom(candidate) <= at && (goal == nullptr || candidate.command > goal->command)) {
          goal = &candidate;
        }
      }
      STarget target;
      if (goal != nullptr && goal->kind == EGoal::Move) {
        target = {true, goal->x, goal->z};
      } else if (goal != nullptr && goal->kind == EGoal::Stop && goal->anchored) {
        target = {true, goal->x, goal->z};
      } else if (goal != nullptr && goal->kind == EGoal::Stop) {
        // Not in the data yet (or the data of that beat is gone): from the flight as predicted so far.
        if (anchorOf != goal->command) {
          anchorOf = goal->command;
          SSynthTransform held;
          float hx = 0.0f;
          float hz = 0.0f;
          const std::int32_t before = actsFrom(*goal) - 1;
          const bool inData = before <= mNewest && AuthAt(unit, before, held) && HoverStepAt(unit, before, hx, hz);
          anchorKnown = inData || before > mNewest;
          anchorX = inData ? held.px + hx * kHoverStopAheadSeconds : x + sx * kHoverStopAheadSeconds;
          anchorZ = inData ? held.pz + hz * kHoverStopAheadSeconds : z + sz * kHoverStopAheadSeconds;
        }
        target = {anchorKnown, anchorX, anchorZ};
      }
      return target;
    };
    const auto fly = [&](const STarget& target, const float x, const float z, float& vx, float& vz, const float time) {
      if (!target.has) {
        return; // no order of ours: as it goes
      }
      const float dx = target.x - x;
      const float dz = target.z - z;
      const float distance = PlaneLength(dx, dz);
      const float wanted = std::min(distance, top);
      const float over = std::max(wanted, 1.0f);
      const float damping = top <= over ? motion.airMove : std::min(top / over, motion.airDamping);
      const float scale = distance > 1e-6f ? wanted / distance : 0.0f;
      const float ax = dx * scale * motion.airMove - vx * damping;
      const float az = dz * scale * motion.airMove - vz * damping;
      vx += ax * time;
      vz += az * time;
    };

    // Its velocity at the newest view. A step is the mean of the velocities at its ends, and places come rounded to
    // the wire's 1/64 unit: the last two steps give the velocity a beat ago, flown on one beat.
    // With a view missing among the last three, its last step's velocity stands for it.
    SSynthTransform before;
    SSynthTransform before2;
    float vx = stepX;
    float vz = stepZ;
    float sx = stepX;
    float sz = stepZ;
    float px = 0.0f;
    float pz = 0.0f;
    if (
      AuthBefore(unit, mNewest, before) == 1 && AuthBefore(unit, mNewest - 1, before2) == 1 &&
      HoverStepAt(unit, mNewest - 1, px, pz)
    ) {
      vx = (now.px - before2.px) / (2.0f * dt);
      vz = (now.pz - before2.pz) / (2.0f * dt);
      fly(targetAt(mNewest, before.px, before.pz, px, pz), before.px, before.pz, vx, vz, dt);
    }
    float x = now.px;
    float z = now.pz;
    const std::int32_t steps = std::min(beat - mNewest, kMostPredictedBeats);
    for (std::int32_t step = 1; step <= steps; ++step) {
      const float ux = vx;
      const float uz = vz;
      fly(targetAt(mNewest + step, x, z, sx, sz), x, z, vx, vz, dt);
      sx = (ux + vx) * 0.5f;
      sz = (uz + vz) * 0.5f;
      x += sx * dt;
      z += sz * dt;
    }
    out = now; // its height and the way it points: the newest the data has
    out.px = x;
    out.pz = z;
    return true;
  }

  bool COwnUnitPredictor::RawBetween(
    const SUnit& unit,
    const std::int32_t beat,
    const float part,
    SSynthTransform& out
  ) const
  {
    if (!Raw(unit, beat, out)) {
      return false;
    }
    SSynthTransform next;
    if (part > 1e-3f && Raw(unit, beat + 1, next)) {
      out.px += (next.px - out.px) * part;
      out.py += (next.py - out.py) * part;
      out.pz += (next.pz - out.pz) * part;
    }
    return true;
  }

  bool COwnUnitPredictor::HoverLed(
    const SUnit& unit
  ) const
  {
    if (!mConfig.leadAircraft || !unit.motion.airborne || unit.goals.empty() || mNewest < 0) {
      return false;
    }
    float vx = 0.0f;
    float vz = 0.0f;
    if (!HoverStepAt(unit, mNewest, vx, vz)) {
      return unit.hoverLead > 0.0f; // views missing: as it was, until the data says how it flies
    }
    const float speed = PlaneLength(vx, vz);
    const SGoal* newest = nullptr;
    for (const SGoal& goal : unit.goals) {
      if (newest == nullptr || goal.command > newest->command) {
        newest = &goal;
      }
    }
    if (newest->kind == EGoal::Other) {
      return false;
    }
    if (newest->kind == EGoal::Stop && newest->answered && mNewest - newest->beat >= kHoverStopLedBeats) {
      return false;
    }
    if (unit.hoverLead <= 0.0f) {
      // Its lead starts once it is under way on a move (a braking aircraft isn't sped up to be led).
      return newest->kind == EGoal::Move && speed >= kHoverSlowShare * unit.motion.maxSpeed;
    }
    // Arrived, or come to rest on a Stop: led or not it is drawn at the same place, and the next order starts fresh.
    return !(newest->answered && mNewest - newest->beat >= kStartGraceBeats && speed < kHoverSettledSpeed);
  }

  bool COwnUnitPredictor::DisplayHover(
    SUnit& unit,
    SSynthTransform& last,
    SSynthTransform& cur
  )
  {
    // Held as every led unit is through beats without game time, while it is shown ahead; shown on the display's beat
    // it stands with the data.
    if (!mAdvanced || (mHeld && unit.hoverLead > 0.0f)) {
      if (!unit.shown) {
        return false;
      }
      mStats.heldUnticked += mAdvanced ? 1u : 0u;
      last = unit.shownAt;
      cur = unit.shownAt;
      return true;
    }
    const float full = static_cast<float>(std::max(mDisplayBeat - mLowestDisplay, 0));
    const float wanted = HoverLed(unit) ? full : 0.0f;
    float lead = wanted;
    // As beats without game time come between the display's beat and the one shown ahead (a pause begins or ends), the
    // beat the aircraft is drawn at still goes on one a tick: its share of the lead changes by as many at once.
    const std::int32_t gap = (mLedReal - mLowestReal) - (mDisplayBeat - mLowestDisplay);
    const float before = unit.shown ? std::max(unit.hoverLead - static_cast<float>(gap - unit.hoverGap), 0.0f) : 0.0f;
    if (wanted != before) {
      SSynthTransform kept;
      SSynthTransform changed;
      const float keptWhole = std::floor(before);
      const float wantedWhole = std::floor(wanted);
      const bool free =
        RawBetween(unit, mLowestDisplay + static_cast<std::int32_t>(keptWhole), before - keptWhole, kept) &&
        RawBetween(unit, mLowestDisplay + static_cast<std::int32_t>(wantedWhole), wanted - wantedWhole, changed) &&
        Distance(kept, changed) <= kHoverLeadFree;
      if (!free) {
        lead = std::clamp(wanted, before - kHoverLeadDown, before + kHoverLeadUp);
      }
    }
    if (lead <= 0.0f && wanted <= 0.0f) {
      // On the display's beat since the tick before, with nothing left to fade, it is the data's unit, drawn as one
      // that is never led.
      const float left = std::sqrt(unit.ex * unit.ex + unit.ey * unit.ey + unit.ez * unit.ez);
      if (!unit.shown || (unit.hoverLead <= 0.0f && left < kHoverRestError)) {
        unit.shown = false;
        unit.hoverLead = 0.0f;
        unit.ex = unit.ey = unit.ez = 0.0f;
        return false;
      }
    }
    const float wholeLead = std::floor(lead);
    const std::int32_t beat = mLowestDisplay + static_cast<std::int32_t>(wholeLead);
    SSynthTransform raw;
    if (!RawBetween(unit, beat, lead - wholeLead, raw)) {
      return false;
    }
    if (unit.shown) {
      // What the client learned since the last tick, as a correction of that tick's place, faded as any other.
      SSynthTransform again;
      const float lastWhole = std::floor(unit.hoverLead);
      if (RawBetween(unit, unit.rawBeat, unit.hoverLead - lastWhole, again)) {
        const float dx = unit.rawAt.px - again.px;
        const float dy = unit.rawAt.py - again.py;
        const float dz = unit.rawAt.pz - again.pz;
        const float length = std::sqrt(dx * dx + dy * dy + dz * dz);
        if (length > 1e-4f) {
          ++mStats.corrections;
          mStats.correctionSum += length;
          mStats.correctionMost = std::max(mStats.correctionMost, static_cast<double>(length));
        }
        unit.ex += dx;
        unit.ey += dy;
        unit.ez += dz;
      }
      const float error = std::sqrt(unit.ex * unit.ex + unit.ey * unit.ey + unit.ez * unit.ez);
      if (error > mConfig.snapDistance) {
        ++mStats.snaps;
        unit.ex = unit.ey = unit.ez = 0.0f;
      } else {
        const float keep = mConfig.smoothSeconds > 0.0f ? std::exp(-mConfig.beatSeconds / mConfig.smoothSeconds) : 0.0f;
        unit.ex *= keep;
        unit.ey *= keep;
        unit.ez *= keep;
      }
    }
    SSynthTransform shown = raw;
    shown.px += unit.ex;
    shown.py += unit.ey;
    shown.pz += unit.ez;
    // Its first tick ahead starts where the data had it a beat ago, as it was drawn until now.
    SSynthTransform dataBefore;
    last = unit.shown ? unit.shownAt : AuthAt(unit, mLowestDisplay - 1, dataBefore) ? dataBefore : shown;
    unit.stepX = shown.px - last.px;
    unit.stepZ = shown.pz - last.pz;
    cur = shown;
    unit.shown = true;
    unit.shownAt = shown;
    unit.rawAt = raw;
    unit.rawBeat = beat;
    unit.hoverLead = lead;
    unit.hoverGap = gap;
    unit.eq = SSynthTransform{};
    ++mStats.displayed;
    ++mStats.hoverDisplayed;
    mStats.ledDisplayed += lead > 0.0f ? 1u : 0u;
    mStats.hoverLedDisplayed += lead > 0.0f ? 1u : 0u;
    mStats.predictedDisplayed += static_cast<float>(mLowestDisplay) + lead > static_cast<float>(mNewest) ? 1u : 0u;
    return true;
  }

  void COwnUnitPredictor::Trim(
    SUnit& unit
  ) const
  {
    // Keep what the display may still ask for: from just before the lowest display beat on, and at least two; and
    // what an order may still be predicted from (ReactedSince, Raw: the two beats before it went in).
    const std::int32_t keepFrom = std::min(mLowestDisplay, mNewest - kStartGraceBeats) - 3;
    while (unit.history.size() > 2u && unit.history[1].beat <= keepFrom) {
      unit.history.pop_front();
    }
  }
} // namespace scfa::remote::client
