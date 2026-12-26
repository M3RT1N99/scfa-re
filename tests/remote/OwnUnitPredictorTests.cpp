// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
// Added in our engine implementation, server mode (docs/servers/CLIENT_SERVER.md "Own units on the client"): the
// server-mode client's prediction of its own units (src/remote/client/OwnUnitPredictor.h) against a scripted server: an
// order given at a click moves the unit at once, the server's data then takes over without a jump, a wrong guess fades
// out, a refused order puts the unit back, and units that must not lead are left alone.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <iterator>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include "remote/client/OwnUnitPredictor.h"
#include "remote/client/PredictMotion.h"

namespace
{
  using scfa::remote::client::COwnUnitPredictor;
  using scfa::remote::client::SPredictConfig;
  using scfa::remote::client::SPredictMotion;
  using scfa::remote::client::SSynthTransform;

  constexpr std::uint32_t kTank = 0x00100001u;
  constexpr float kSpeed = 3.0f; // per second

  [[nodiscard]] SPredictMotion Tank()
  {
    SPredictMotion motion;
    motion.maxSpeed = kSpeed;
    motion.acceleration = 30.0f; // reaches full speed within a beat
    motion.brake = 30.0f;
    motion.turnRateDegrees = 0.0f; // turns at once
    motion.groundFollow = false;
    motion.leads = true;
    return motion;
  }

  [[nodiscard]] SSynthTransform At(
    const float x,
    const float z
  )
  {
    SSynthTransform t;
    t.px = x;
    t.pz = z;
    return t;
  }

  [[nodiscard]] float Gap(
    const SSynthTransform& a,
    const SSynthTransform& b
  )
  {
    return std::hypot(a.px - b.px, a.pz - b.pz);
  }

  [[nodiscard]] float YawOf(
    const SSynthTransform& t
  )
  {
    const float fx = 2.0f * (t.qx * t.qz + t.qw * t.qy);
    const float fz = 1.0f - 2.0f * (t.qx * t.qx + t.qy * t.qy);
    return std::atan2(fx, fz);
  }

  /**
   * A scripted game: the server holds the unit's place per beat (`place`), views reach the client `latency` beats
   * after their beat, the display stands `depth` beats behind the newest view, and the lead is `lead` beats, plus the
   * predictor's measured reaction with `leadsReaction` (as the driver adds it).
   */
  struct SRig
  {
    COwnUnitPredictor predictor;
    std::function<SSynthTransform(std::int32_t)> place;
    std::int32_t latency = 2;
    std::int32_t depth = 2;
    std::int32_t lead = 6;
    bool leadsReaction = false;
    std::int32_t fed = -1;      // the newest beat fed
    bool dataWhenUnled = false; // a unit the predictor doesn't draw is shown from the data (an aircraft not ahead)
    std::uint64_t unled = 0;    // ticks it was
    SPredictMotion motion = Tank();
    std::vector<SSynthTransform> shown;       // every tick's `cur`
    std::function<bool(std::int32_t)> ticks;  // whether the sim ticked in a beat; none: in every beat
    std::function<bool(std::int32_t)> lost;   // whether a beat's view never comes; none: every view comes
    std::function<void(std::int32_t)> onBeat; // what else a beat's view brings (a route), before the beat ends

    /** The client at wall beat `now`: views up to `now - latency` came; the display ticks once. */
    void Tick(
      const std::int32_t now
    )
    {
      const std::int32_t newest = now - latency;
      while (fed < newest) {
        ++fed;
        if (lost && lost(fed)) {
          continue;
        }
        predictor.OnServerTransform(fed, kTank, place(fed), motion);
        if (onBeat) {
          onBeat(fed);
        }
        predictor.EndServerBeat(fed, !ticks || ticks(fed));
      }
      predictor.BeginDisplay(newest - depth, lead + (leadsReaction ? predictor.ReactionBeats() : 0), true);
      SSynthTransform last;
      SSynthTransform cur;
      const bool led = predictor.Display(kTank, last, cur);
      if (!led && dataWhenUnled) {
        // Drawn from the data, as the game draws a unit the predictor leaves alone.
        last = place(newest - depth - 1);
        cur = place(newest - depth);
        ++unled;
      } else {
        ASSERT_TRUE(led);
      }
      if (!shown.empty() && dataWhenUnled) {
        // Handed back to the data, a fading correction may be let go a hundredth of a unit early.
        EXPECT_NEAR(last.px, shown.back().px, 0.011f);
        EXPECT_NEAR(last.pz, shown.back().pz, 0.011f);
      } else if (!shown.empty()) {
        EXPECT_FLOAT_EQ(last.px, shown.back().px);
        EXPECT_FLOAT_EQ(last.pz, shown.back().pz);
      }
      shown.push_back(cur);
    }
  };

  /** The server moves the unit from (0, 0) along +x at full speed from beat `start` on. */
  [[nodiscard]] std::function<SSynthTransform(std::int32_t)> MovesFrom(
    const std::int32_t start,
    const float speedPerSecond = kSpeed
  )
  {
    return [=](const std::int32_t beat) {
      const float x = beat <= start ? 0.0f : speedPerSecond * 0.1f * static_cast<float>(beat - start);
      SSynthTransform t = At(x, 0.0f);
      const float yaw = 3.14159265f * 0.5f; // facing +x
      t.qw = std::cos(yaw * 0.5f);
      t.qy = std::sin(yaw * 0.5f);
      return beat <= start ? At(0.0f, 0.0f) : t;
    };
  }
} // namespace

TEST(
  OwnUnitPredictor,
  ShowsTheServersDataUpToTheNewestView
)
{
  SRig rig;
  rig.place = MovesFrom(0);
  rig.lead = 0;
  for (std::int32_t now = 3; now < 30; ++now) {
    rig.Tick(now);
    const std::int32_t displayBeat = now - rig.latency - rig.depth;
    EXPECT_NEAR(rig.shown.back().px, rig.place(displayBeat).px, 1e-4f) << "beat " << displayBeat;
  }
  EXPECT_EQ(rig.predictor.Stats().predictedDisplayed, 0u);
}

// A commander (no MaxBrake in its blueprint) walking at full speed and sent the other way slows down at its
// acceleration, as the engine's steering brakes it, and doesn't stop dead on the click's tick.
TEST(
  OwnUnitPredictor,
  AUnitWithoutMaxBrakeSlowsAtItsAccelerationWhenSentBack
)
{
  constexpr float kCommanderSpeed = 1.7f;
  SRig rig;
  rig.motion.maxSpeed = kCommanderSpeed;
  rig.motion.acceleration = 1.7f;
  rig.motion.brake = 0.0f;
  rig.motion.turnRateDegrees = 90.0f;
  rig.place = MovesFrom(0, kCommanderSpeed); // the server keeps it going: only the prediction turns it
  constexpr std::int32_t kClick = 40;
  for (std::int32_t now = 3; now < kClick; ++now) {
    rig.Tick(now);
  }
  COwnUnitPredictor::SSentCommand command;
  command.move = true;
  command.ids = {kTank};
  command.x = -100.0f; // behind it
  command.expectedBeat = kClick + 2;
  rig.predictor.OnCommandSent(command);
  for (std::int32_t now = kClick; now < kClick + 4; ++now) {
    rig.Tick(now);
  }
  const float fullStep = kCommanderSpeed * 0.1f;
  // Braking at 1.7 per second squared takes 0.017 off a beat's step each beat.
  for (std::size_t i = rig.shown.size() - 4; i < rig.shown.size(); ++i) {
    const float step = Gap(rig.shown[i - 1], rig.shown[i]);
    EXPECT_GT(step, fullStep * 0.6f) << "tick " << i;
  }
}

TEST(
  OwnUnitPredictor,
  AClickMovesTheUnitAtOnceAndTheServerTakesOverWithoutAJump
)
{
  // The click at wall beat 20; the command reaches the server 2 beats later and goes in there (beat 22); its view
  // reaches the client at 24. The display shows beat now - 4 and leads 6: the server's beat 22 shows at wall beat 20.
  constexpr std::int32_t kClick = 20;
  constexpr std::int32_t kApplied = 22;
  SRig rig;
  rig.leadsReaction = true;
  rig.place = MovesFrom(kApplied);
  for (std::int32_t now = 3; now < kClick; ++now) {
    rig.Tick(now);
  }
  const float before = rig.shown.back().px;
  EXPECT_NEAR(before, 0.0f, 1e-5f);
  COwnUnitPredictor::SSentCommand command;
  command.move = true;
  command.ids = {kTank};
  command.x = 100.0f;
  command.expectedBeat = kApplied;
  rig.predictor.OnCommandSent(command);

  float largestStep = 0.0f;
  for (std::int32_t now = kClick; now < kClick + 40; ++now) {
    if (now == kClick + 2) {
      rig.predictor.OnCommandAnswered(kApplied); // the answer comes a round trip after the click
    }
    rig.Tick(now);
    largestStep = std::max(largestStep, Gap(rig.shown[rig.shown.size() - 2], rig.shown.back()));
  }
  // It moved on the click's own tick.
  const std::size_t clickTick = static_cast<std::size_t>(kClick - 3);
  EXPECT_GT(rig.shown[clickTick].px, 0.05f);
  // Never faster than a beat at full speed plus a little of a fading correction.
  EXPECT_LE(largestStep, kSpeed * 0.1f * 1.5f);
  // In the end it stands where the server has it at the led beat.
  const std::int32_t lastNow = kClick + 39;
  const float expected = rig.place(lastNow - rig.latency - rig.depth + rig.lead + rig.predictor.ReactionBeats()).px;
  EXPECT_NEAR(rig.shown.back().px, expected, 0.05f);
  // The server's first step came a beat after the order's: the predictor measured that.
  EXPECT_EQ(rig.predictor.ReactionBeats(), 1);
  EXPECT_EQ(rig.predictor.Stats().answerOrderLost, 0u);
}

TEST(
  OwnUnitPredictor,
  AWrongGuessFadesInsteadOfJumping
)
{
  // The server applies the order 3 beats later than the client expected and moves at half the speed the blueprint
  // says (a slope, a crowd): the prediction is wrong for a while and must ease onto the server's track.
  constexpr std::int32_t kClick = 20;
  SRig rig;
  rig.place = MovesFrom(25, kSpeed * 0.5f);
  for (std::int32_t now = 3; now < kClick; ++now) {
    rig.Tick(now);
  }
  COwnUnitPredictor::SSentCommand command;
  command.move = true;
  command.ids = {kTank};
  command.x = 100.0f;
  command.expectedBeat = 22;
  rig.predictor.OnCommandSent(command);
  float largestStep = 0.0f;
  for (std::int32_t now = kClick; now < kClick + 60; ++now) {
    if (now == kClick + 5) {
      rig.predictor.OnCommandAnswered(25);
    }
    rig.Tick(now);
    largestStep = std::max(largestStep, Gap(rig.shown[rig.shown.size() - 2], rig.shown.back()));
  }
  EXPECT_LE(largestStep, kSpeed * 0.1f * 2.0f) << "a correction jumped";
  const std::int32_t lastNow = kClick + 59;
  EXPECT_NEAR(rig.shown.back().px, rig.place(lastNow - rig.latency - rig.depth + rig.lead).px, 0.1f);
  EXPECT_GT(rig.predictor.Stats().corrections, 0u);
  EXPECT_EQ(rig.predictor.Stats().snaps, 0u);
}

TEST(
  OwnUnitPredictor,
  ARefusedOrderPutsTheUnitBack
)
{
  SRig rig;
  rig.leadsReaction = true;
  rig.place = [](std::int32_t) {
    return At(0.0f, 0.0f);
  };
  for (std::int32_t now = 3; now < 20; ++now) {
    rig.Tick(now);
  }
  COwnUnitPredictor::SSentCommand command;
  command.move = true;
  command.ids = {kTank};
  command.x = 100.0f;
  command.expectedBeat = 22;
  rig.predictor.OnCommandSent(command);
  rig.Tick(20);
  rig.Tick(21);
  EXPECT_GT(rig.shown.back().px, 0.1f);
  rig.predictor.OnCommandAnswered(std::nullopt);
  for (std::int32_t now = 22; now < 40; ++now) {
    rig.Tick(now);
  }
  EXPECT_NEAR(rig.shown.back().px, 0.0f, 0.02f);
  EXPECT_EQ(rig.predictor.Stats().refused, 1u);
}

TEST(
  OwnUnitPredictor,
  ALeadChangeDoesNotJump
)
{
  SRig rig;
  rig.place = MovesFrom(0);
  rig.lead = 2;
  for (std::int32_t now = 3; now < 20; ++now) {
    rig.Tick(now);
  }
  rig.lead = 8; // six beats more: 1.8 units at once without smoothing
  for (std::int32_t now = 20; now < 40; ++now) {
    rig.Tick(now);
    EXPECT_LE(Gap(rig.shown[rig.shown.size() - 2], rig.shown.back()), 0.3f + 1.8f * 0.5f) << "tick " << now;
  }
  const std::int32_t lastNow = 39;
  EXPECT_NEAR(rig.shown.back().px, rig.place(lastNow - rig.latency - rig.depth + rig.lead).px, 0.1f);
}

TEST(
  OwnUnitPredictor,
  ATeleportSnaps
)
{
  SRig rig;
  rig.place = [](const std::int32_t beat) {
    return beat < 15 ? At(0.0f, 0.0f) : At(0.0f, 200.0f);
  };
  rig.lead = 0;
  for (std::int32_t now = 3; now < 30; ++now) {
    rig.Tick(now);
  }
  EXPECT_NEAR(rig.shown.back().pz, 200.0f, 1e-3f);
}

TEST(
  OwnUnitPredictor,
  ACatchUpTickHoldsTheUnit
)
{
  SRig rig;
  rig.place = MovesFrom(0);
  for (std::int32_t now = 3; now < 10; ++now) {
    rig.Tick(now);
  }
  rig.predictor.BeginDisplay(4, rig.lead, false);
  SSynthTransform last;
  SSynthTransform cur;
  ASSERT_TRUE(rig.predictor.Display(kTank, last, cur));
  EXPECT_FLOAT_EQ(last.px, rig.shown.back().px);
  EXPECT_FLOAT_EQ(cur.px, rig.shown.back().px);
}

TEST(
  OwnUnitPredictor,
  UnitsThatMustNotLeadAreLeftAlone
)
{
  COwnUnitPredictor predictor;
  SPredictMotion air = Tank();
  air.leads = false;
  predictor.OnServerTransform(1, kTank, At(1.0f, 1.0f), air);
  predictor.EndServerBeat(1);
  predictor.BeginDisplay(1, 5, true);
  SSynthTransform last;
  SSynthTransform cur;
  EXPECT_FALSE(predictor.Display(kTank, last, cur));
  EXPECT_FALSE(predictor.Display(0x00100099u, last, cur)); // not known at all
  EXPECT_FALSE(predictor.LeadAt(kTank, 6, cur));
}

namespace
{
  /** How far the effects' place for each view's beat lands from the unit drawn when that beat is shown. */
  struct SEffectGaps
  {
    float leadMean = 0.0f; // asking `LeadAt` when the view arrives, as the effects do
    float leadMost = 0.0f;
    float dataMean = 0.0f; // the view's own place, as the effects read it before
    float dataMost = 0.0f;
  };

  /**
   * The client from wall beat 3 to `end`: when a view arrives its effects ask `LeadAt` for the beat it will be shown
   * at (its beat plus the lead shown), as `CNetworkSimDriver::EffectLead` does; `depth` ticks later the display draws
   * that beat. Gaps are taken from `from` on.
   */
  [[nodiscard]] SEffectGaps EffectGaps(
    SRig& rig,
    const std::int32_t from,
    const std::int32_t end
  )
  {
    std::vector<std::pair<std::int32_t, SSynthTransform>> asked; // view beat, where its effects went
    SEffectGaps gaps;
    std::int32_t measured = 0;
    for (std::int32_t now = 3; now < end; ++now) {
      const std::int32_t newest = now - rig.latency;
      while (rig.fed < newest) {
        ++rig.fed;
        rig.predictor.OnServerTransform(rig.fed, kTank, rig.place(rig.fed), rig.motion);
        rig.predictor.EndServerBeat(rig.fed);
        SSynthTransform ahead;
        if (rig.predictor.LeadAt(kTank, rig.fed + rig.predictor.ShownLead(), ahead)) {
          asked.emplace_back(rig.fed, ahead);
        }
      }
      rig.Tick(now);
      const std::int32_t shownBeat = newest - rig.depth;
      for (const auto& [beat, at] : asked) {
        if (beat != shownBeat || now < from) {
          continue;
        }
        const float lead = Gap(at, rig.shown.back());
        const float data = Gap(rig.place(beat), rig.shown.back());
        gaps.leadMean += lead;
        gaps.dataMean += data;
        gaps.leadMost = std::max(gaps.leadMost, lead);
        gaps.dataMost = std::max(gaps.dataMost, data);
        ++measured;
      }
    }
    if (measured > 0) {
      gaps.leadMean /= static_cast<float>(measured);
      gaps.dataMean /= static_cast<float>(measured);
    }
    return gaps;
  }

  /** The server moves the unit along +x from beat 0 and turns it to +z at beat `turn` (a re-order the data shows). */
  [[nodiscard]] std::function<SSynthTransform(std::int32_t)> MovesThenTurns(
    const std::int32_t turn
  )
  {
    return [=](const std::int32_t beat) {
      const float step = kSpeed * 0.1f;
      const float x = step * static_cast<float>(std::min(std::max(beat, 0), turn));
      const float z = step * static_cast<float>(std::max(0, beat - turn));
      SSynthTransform t = At(x, z);
      const float yaw = beat > turn ? 0.0f : 3.14159265f * 0.5f;
      t.qw = std::cos(yaw * 0.5f);
      t.qy = std::sin(yaw * 0.5f);
      return t;
    };
  }
} // namespace

// The effects that follow an own unit ask, when a view arrives, where the screen will draw the unit when that view's
// beat is shown: on a steady move that is the place drawn then, where the view's own place stands the lead behind.
TEST(
  OwnUnitPredictor,
  WhereAViewsBeatWillBeDrawnIsWhereTheDisplayDrawsIt
)
{
  SRig rig;
  rig.place = MovesFrom(0);
  SSynthTransform ahead;
  EXPECT_FALSE(rig.predictor.LeadAt(kTank, 5, ahead)); // nothing drawn yet
  const SEffectGaps gaps = EffectGaps(rig, 20, 40);
  EXPECT_EQ(rig.predictor.ShownLead(), rig.lead);
  EXPECT_LT(gaps.leadMost, 1e-3f);
  // The view's place stands the lead's distance behind: before, the effects trailed the unit by that much.
  EXPECT_NEAR(gaps.dataMean, kSpeed * 0.1f * static_cast<float>(rig.lead), 1e-3f);
  EXPECT_FALSE(rig.predictor.LeadAt(0x00100099u, 25, ahead)); // not known at all
}

// When the unit turns, the place asked for when a view arrived misses what is drawn later by the correction the
// newer views bring, far less than the view's own place misses it.
TEST(
  OwnUnitPredictor,
  AViewsEffectsStayCloseToTheUnitDrawnThroughATurn
)
{
  SRig rig;
  rig.place = MovesThenTurns(30);
  const SEffectGaps gaps = EffectGaps(rig, 20, 60);
  RecordProperty("leadMean", std::to_string(gaps.leadMean));
  RecordProperty("leadMost", std::to_string(gaps.leadMost));
  RecordProperty("dataMean", std::to_string(gaps.dataMean));
  RecordProperty("dataMost", std::to_string(gaps.dataMost));
  EXPECT_LT(gaps.leadMean, 0.25f * gaps.dataMean) << "lead " << gaps.leadMean << ", data " << gaps.dataMean;
  EXPECT_LT(gaps.leadMost, gaps.dataMost) << "lead " << gaps.leadMost << ", data " << gaps.dataMost;
}

// A correction offset on the currently displayed tick decays by `smoothSeconds` over the ticks until a newly arrived
// view is shown; `LeadAt` must apply that decayed offset to the future beat rather than baking 100% of the stale
// offset.
TEST(
  OwnUnitPredictor,
  LeadAtDecaysCorrectionForFutureBeat
)
{
  SRig rig;
  rig.place = MovesFrom(0);
  // Warm up on a steady straight run so the predictor holds the unit on screen.
  for (std::int32_t now = 3; now <= 15; ++now) {
    const std::int32_t newest = now - rig.latency;
    while (rig.fed < newest) {
      ++rig.fed;
      rig.predictor.OnServerTransform(rig.fed, kTank, rig.place(rig.fed), rig.motion);
      rig.predictor.EndServerBeat(rig.fed);
    }
    rig.Tick(now);
  }
  // Shift the server's reported position sideways and rotate yaw so the display tick carries both position and
  // orientation corrections.
  ++rig.fed;
  SSynthTransform shifted = rig.place(rig.fed);
  shifted.pz += 2.0f;
  const float yawShift = 0.6f;
  shifted.qw = std::cos(yawShift * 0.5f);
  shifted.qy = std::sin(yawShift * 0.5f);
  rig.predictor.OnServerTransform(rig.fed, kTank, shifted, rig.motion);
  rig.predictor.EndServerBeat(rig.fed);
  rig.Tick(16);

  const std::int32_t ledNow = rig.predictor.LedBeat();
  SSynthTransform atNow;
  SSynthTransform rawNow;
  ASSERT_TRUE(rig.predictor.LeadAt(kTank, ledNow, atNow));
  ASSERT_TRUE(rig.predictor.RawAt(kTank, ledNow, rawNow));
  const float errNow = std::abs(atNow.pz - rawNow.pz);
  ASSERT_GT(errNow, 0.1f); // sanity: a non-trivial correction is active right now
  const auto yawDiff = [](const SSynthTransform& a, const SSynthTransform& b) {
    const float ya = std::atan2(2.0f * (a.qx * a.qz + a.qw * a.qy), 1.0f - 2.0f * (a.qx * a.qx + a.qy * a.qy));
    const float yb = std::atan2(2.0f * (b.qx * b.qz + b.qw * b.qy), 1.0f - 2.0f * (b.qx * b.qx + b.qy * b.qy));
    float d = ya - yb;
    while (d > 3.14159265f) {
      d -= 6.2831853f;
    }
    while (d < -3.14159265f) {
      d += 6.2831853f;
    }
    return std::abs(d);
  };
  const float yawErrNow = yawDiff(atNow, rawNow);
  ASSERT_GT(yawErrNow, 0.05f);

  // `depth` ticks further ahead, both position and orientation corrections should have faded by exp(-depth * dt /
  // smoothSeconds).
  const std::int32_t ahead = 3;
  SSynthTransform atFuture;
  SSynthTransform rawFuture;
  ASSERT_TRUE(rig.predictor.LeadAt(kTank, ledNow + ahead, atFuture));
  ASSERT_TRUE(rig.predictor.RawAt(kTank, ledNow + ahead, rawFuture));
  const float errFuture = std::abs(atFuture.pz - rawFuture.pz);
  const float expectedDecay =
    std::exp(-static_cast<float>(ahead) * rig.predictor.Config().beatSeconds / rig.predictor.Config().smoothSeconds);
  EXPECT_NEAR(errFuture, errNow * expectedDecay, 1e-3f);
  EXPECT_NEAR(yawDiff(atFuture, rawFuture), yawErrNow * expectedDecay, 1e-2f);
}

TEST(
  OwnUnitPredictor,
  TurnsTowardsTheTargetAtItsTurnRate
)
{
  COwnUnitPredictor predictor;
  SPredictMotion motion = Tank();
  motion.turnRateDegrees = 90.0f; // 9 degrees a beat
  for (std::int32_t beat = 0; beat <= 5; ++beat) {
    predictor.OnServerTransform(beat, kTank, At(0.0f, 0.0f), motion); // facing +z
    predictor.EndServerBeat(beat);
  }
  COwnUnitPredictor::SSentCommand command;
  command.move = true;
  command.ids = {kTank};
  command.x = 50.0f; // due +x: a quarter turn
  command.expectedBeat = 6;
  predictor.OnCommandSent(command);
  // The move starts the predictor's reaction after the order's beat (2 beats before any was measured).
  const std::int32_t start = 6 + predictor.ReactionBeats();
  SSynthTransform at;
  ASSERT_TRUE(predictor.RawAt(kTank, start, at));
  EXPECT_NEAR(YawOf(at), 9.0f * 3.14159265f / 180.0f, 1e-3f);
  ASSERT_TRUE(predictor.RawAt(kTank, start + 9, at));
  EXPECT_NEAR(YawOf(at), 3.14159265f * 0.5f, 1e-3f);
  // It drives on while it turns (an arc), so its first beat goes mostly the way it faced.
  SSynthTransform early;
  ASSERT_TRUE(predictor.RawAt(kTank, start, early));
  EXPECT_GT(early.pz, 0.25f);
  EXPECT_LT(early.px, 0.1f);
  ASSERT_TRUE(predictor.RawAt(kTank, start + 19, at));
  EXPECT_GT(at.px, 1.0f);
}

TEST(
  OwnUnitPredictor,
  StopsAtTheTarget
)
{
  COwnUnitPredictor predictor;
  for (std::int32_t beat = 0; beat <= 2; ++beat) {
    predictor.OnServerTransform(beat, kTank, At(0.0f, 0.0f), Tank());
    predictor.EndServerBeat(beat);
  }
  COwnUnitPredictor::SSentCommand command;
  command.move = true;
  command.ids = {kTank};
  command.z = 2.0f;
  command.expectedBeat = 3;
  predictor.OnCommandSent(command);
  SSynthTransform at;
  ASSERT_TRUE(predictor.RawAt(kTank, 30, at));
  EXPECT_NEAR(at.pz, 2.0f, 1e-3f);
  EXPECT_NEAR(at.px, 0.0f, 1e-3f);
}

TEST(
  OwnUnitPredictor,
  AnswersPairWithCommandsInOrder
)
{
  COwnUnitPredictor predictor;
  predictor.OnServerTransform(0, kTank, At(0.0f, 0.0f), Tank());
  predictor.EndServerBeat(0);
  COwnUnitPredictor::SSentCommand other; // not a move (a build, a pause): still pairs with its answer
  predictor.OnCommandSent(other);
  COwnUnitPredictor::SSentCommand move;
  move.move = true;
  move.ids = {kTank};
  move.x = 10.0f;
  move.expectedBeat = 3;
  predictor.OnCommandSent(move);
  predictor.OnCommandAnswered(std::nullopt); // the first is refused: the move must stay
  SSynthTransform at;
  ASSERT_TRUE(predictor.RawAt(kTank, 10, at));
  EXPECT_GT(at.px, 0.5f);
  predictor.OnCommandAnswered(4);
  predictor.OnCommandAnswered(5); // one too many
  EXPECT_EQ(predictor.Stats().answerOrderLost, 1u);
}

TEST(
  OwnUnitPredictor,
  AGroupKeepsItsShapePulledInAroundTheClick
)
{
  constexpr std::uint32_t kLeft = 0x00100002u;
  constexpr std::uint32_t kRight = 0x00100003u;
  COwnUnitPredictor predictor;
  for (std::int32_t beat = 0; beat <= 2; ++beat) {
    predictor.OnServerTransform(beat, kLeft, At(-10.0f, 0.0f), Tank());
    predictor.OnServerTransform(beat, kRight, At(10.0f, 0.0f), Tank());
    predictor.EndServerBeat(beat);
  }
  COwnUnitPredictor::SSentCommand command;
  command.move = true;
  command.ids = {kLeft, kRight};
  command.z = 100.0f;
  command.expectedBeat = 3;
  predictor.OnCommandSent(command);
  // 20 units apart, pulled in to 2.5 * sqrt(2) each side of the click.
  const float radius = 2.5f * std::sqrt(2.0f);
  SSynthTransform left;
  SSynthTransform right;
  ASSERT_TRUE(predictor.RawAt(kLeft, 3 + 32, left));
  ASSERT_TRUE(predictor.RawAt(kRight, 3 + 32, right));
  // 32 beats at 3 per second is 9.6 units of travel: on the way, each heading for its own point.
  const float leftHeading = std::atan2(left.px - -10.0f, left.pz);
  EXPECT_NEAR(leftHeading, std::atan2(-radius - -10.0f, 100.0f), 0.02f);
  EXPECT_NEAR(left.px, -right.px, 1e-3f);
}

// A commander walking at full speed is sent the other way, twice; the server takes each order at once but its data
// shows the unit going straight on for three more beats before it brakes (the sim starts a move a few beats after the
// order goes in). The predictor measures that start from the first order; on the second the shown unit brakes and
// turns from the click on, doesn't run straight on meanwhile (carried on from the newest view, it did until the
// server's turn came, as late as with no prediction at all), and the server's turn doesn't make it jump.
TEST(
  OwnUnitPredictor,
  AWalkingUnitTurnsAtOnceAndTheServersLaterStartDoesNotJump
)
{
  constexpr float kCommanderSpeed = 1.7f;
  constexpr float kAcceleration = 1.7f;
  constexpr std::int32_t kReaction = 3;
  constexpr std::int32_t kFirstClick = 40;
  constexpr std::int32_t kSecondClick = 100;
  // The server: full speed along +x; its step changes kReaction beats after each order's beat (kFirstClick + 2: back
  // to x = -1000; kSecondClick + 2: on to x = 1000). It turns at its turn rate and brakes while facing away, as the
  // engine's steering and the prediction's model do, so what the test checks is when the move starts.
  const auto serverAt = [](const std::int32_t beat) {
    float x = 0.0f;
    float z = 0.0f;
    float facing = 3.14159265f * 0.5f; // +x
    float speed = kCommanderSpeed;
    for (std::int32_t b = 1; b <= beat; ++b) {
      const bool back = b >= kFirstClick + 2 + kReaction && b < kSecondClick + 2 + kReaction;
      const bool steered = b >= kFirstClick + 2 + kReaction;
      if (steered) {
        const float targetX = back ? -1000.0f : 1000.0f;
        const float wanted = std::atan2(targetX - x, -z);
        float turn = wanted - facing;
        while (turn > 3.14159265f) {
          turn -= 2.0f * 3.14159265f;
        }
        while (turn < -3.14159265f) {
          turn += 2.0f * 3.14159265f;
        }
        const float most = 9.0f * 3.14159265f / 180.0f; // 90 degrees a second
        facing += std::clamp(turn, -most, most);
        float off = wanted - facing;
        while (off > 3.14159265f) {
          off -= 2.0f * 3.14159265f;
        }
        while (off < -3.14159265f) {
          off += 2.0f * 3.14159265f;
        }
        const float target = std::abs(off) > 3.14159265f * 0.5f ? kCommanderSpeed * 0.1f : kCommanderSpeed;
        speed = std::clamp(target, speed - kAcceleration * 0.1f, speed + kAcceleration * 0.1f);
      }
      x += std::sin(facing) * speed * 0.1f;
      z += std::cos(facing) * speed * 0.1f;
    }
    SSynthTransform t = At(x, z);
    t.qw = std::cos(facing * 0.5f);
    t.qy = std::sin(facing * 0.5f);
    return t;
  };
  SRig rig;
  rig.lead = 4; // the driver's depth and the order's way to the server; the predictor's reaction comes on top
  rig.leadsReaction = true;
  rig.motion.maxSpeed = kCommanderSpeed;
  rig.motion.acceleration = kAcceleration;
  rig.motion.brake = 0.0f;
  rig.motion.turnRateDegrees = 90.0f;
  rig.place = serverAt;
  const auto click = [&rig](const std::int32_t at, const float x) {
    COwnUnitPredictor::SSentCommand command;
    command.move = true;
    command.ids = {kTank};
    command.x = x;
    command.expectedBeat = at + 2;
    rig.predictor.OnCommandSent(command);
  };
  for (std::int32_t now = 3; now < kFirstClick; ++now) {
    rig.Tick(now);
  }
  click(kFirstClick, -1000.0f);
  for (std::int32_t now = kFirstClick; now < kSecondClick; ++now) {
    if (now == kFirstClick + 2) {
      rig.predictor.OnCommandAnswered(kFirstClick + 2);
    }
    rig.Tick(now);
  }
  EXPECT_EQ(rig.predictor.ReactionBeats(), kReaction);
  EXPECT_EQ(rig.predictor.Stats().reactionsMeasured, 1u);
  const float before = rig.shown.back().px - rig.shown[rig.shown.size() - 2].px;
  ASSERT_LT(before, -kCommanderSpeed * 0.1f * 0.9f) << "not walking back at full speed before the second click";
  click(kSecondClick, 1000.0f);
  const std::size_t clickTick = rig.shown.size();
  float largestStep = 0.0f;
  std::int32_t largestAt = 0;
  for (std::int32_t now = kSecondClick; now < kSecondClick + 40; ++now) {
    if (now == kSecondClick + 2) {
      rig.predictor.OnCommandAnswered(kSecondClick + 2);
    }
    rig.Tick(now);
    if (const float step = Gap(rig.shown[rig.shown.size() - 2], rig.shown.back()); step > largestStep) {
      largestStep = step;
      largestAt = now - kSecondClick;
    }
  }
  const float fullStep = kCommanderSpeed * 0.1f;
  // From the second tick after the click on, while the server's data still runs on to -x, every shown step towards
  // -x is visibly shorter than a full-speed one: it brakes and turns at once.
  for (std::size_t i = clickTick + 2; i < clickTick + 10; ++i) {
    EXPECT_GT(rig.shown[i].px - rig.shown[i - 1].px, -fullStep * 0.9f)
      << "tick " << i - clickTick << " after the click";
  }
  EXPECT_LE(largestStep, fullStep * 1.5f) << "a correction jumped, tick " << largestAt << " after the click";
  EXPECT_EQ(rig.predictor.Stats().snaps, 0u);
  // In the end it stands where the server has it at the led beat.
  const std::int32_t lastNow = kSecondClick + 39;
  const std::int32_t led = lastNow - rig.latency - rig.depth + rig.lead + rig.predictor.ReactionBeats();
  EXPECT_NEAR(rig.shown.back().px, rig.place(led).px, 0.05f);
}

// Two commanders moved together: the client guesses each one's place around the target (its offset from the group's
// middle), but the sim lays the formation out its own way, and keeps its spacing by slowing a unit for a beat now and
// then. Once the server's data shows them going, each is shown as the data moves it: no stall, no jump, and it stops
// where the server stops it, not at the guess.
TEST(
  OwnUnitPredictor,
  AGroupFollowsTheServersFormationWithoutStallsOrJumps
)
{
  constexpr std::uint32_t kOther = 0x00100002u;
  constexpr std::int32_t kClick = 20;
  constexpr std::int32_t kApplied = 22;
  constexpr std::int32_t kStart = kApplied + 2; // the sim's path search and turn
  constexpr std::int32_t kLatency = 2;
  constexpr std::int32_t kDepth = 2;
  constexpr std::int32_t kLead = 5;
  constexpr float kCommanderSpeed = 1.7f;
  SPredictMotion commander = Tank();
  commander.maxSpeed = kCommanderSpeed;
  commander.acceleration = 1.7f;
  commander.brake = 0.0f;
  commander.turnRateDegrees = 90.0f;
  // Starts (0, 0) and (0, 4) facing +x, sent to (12, 2): guessed at (12, 0) and (12, 4); the sim's slots are 2.5
  // further out on each side. A full step is 0.17; every fifth beat the sim holds a unit to 0.155 (its spacing), and
  // it brakes at its acceleration into the slot.
  const auto pathTo = [&](const float x0, const float z0, const float x1, const float z1) {
    std::vector<SSynthTransform> beats;
    float x = x0;
    float z = z0;
    float speed = 0.0f; // per beat
    const float yaw = std::atan2(x1 - x0, z1 - z0);
    for (std::int32_t beat = 0; beat < 300; ++beat) {
      if (beat > kStart) {
        const float left = std::hypot(x1 - x, z1 - z);
        const float brakeTo = std::sqrt(2.0f * 0.017f * left); // per beat, braking 0.017 a beat
        float target = std::min(kCommanderSpeed * 0.1f, brakeTo);
        if (beat % 5 == 0) {
          target = std::min(target, 0.155f);
        }
        speed = std::clamp(target, speed - 0.017f, speed + 0.017f);
        const float move = std::min(speed, left);
        if (left > 1e-6f) {
          x += (x1 - x) / left * move;
          z += (z1 - z) / left * move;
        }
      }
      SSynthTransform t = At(x, z);
      const float face = beat > kStart ? yaw : 3.14159265f * 0.5f;
      t.qw = std::cos(face * 0.5f);
      t.qy = std::sin(face * 0.5f);
      beats.push_back(t);
    }
    return beats;
  };
  const std::vector<SSynthTransform> first = pathTo(0.0f, 0.0f, 12.0f, -2.5f);
  const std::vector<SSynthTransform> second = pathTo(0.0f, 4.0f, 12.0f, 6.5f);

  COwnUnitPredictor predictor;
  std::int32_t fed = -1;
  std::vector<SSynthTransform> shownFirst;
  std::vector<SSynthTransform> shownSecond;
  const auto tick = [&](const std::int32_t now) {
    const std::int32_t newest = now - kLatency;
    while (fed < newest) {
      ++fed;
      predictor.OnServerTransform(fed, kTank, first[static_cast<std::size_t>(fed)], commander);
      predictor.OnServerTransform(fed, kOther, second[static_cast<std::size_t>(fed)], commander);
      predictor.EndServerBeat(fed);
    }
    predictor.BeginDisplay(newest - kDepth, kLead + predictor.ReactionBeats(), true);
    SSynthTransform last;
    SSynthTransform cur;
    ASSERT_TRUE(predictor.Display(kTank, last, cur));
    shownFirst.push_back(cur);
    ASSERT_TRUE(predictor.Display(kOther, last, cur));
    shownSecond.push_back(cur);
  };
  for (std::int32_t now = 3; now < kClick; ++now) {
    tick(now);
  }
  COwnUnitPredictor::SSentCommand command;
  command.move = true;
  command.ids = {kTank, kOther};
  command.x = 12.0f;
  command.z = 2.0f;
  command.expectedBeat = kApplied;
  predictor.OnCommandSent(command);
  for (std::int32_t now = kClick; now < kClick + 160; ++now) {
    if (now == kClick + 2) {
      predictor.OnCommandAnswered(kApplied);
    }
    tick(now);
  }
  for (const std::vector<SSynthTransform>* shown : {&shownFirst, &shownSecond}) {
    // A stall is a tick whose step is under a quarter of its neighbours' (while they move), a jump one over twice
    // theirs; and a commander is never drawn faster than twice its full step.
    std::int32_t stalls = 0;
    std::int32_t jumps = 0;
    float largest = 0.0f;
    for (std::size_t i = 2; i + 1 < shown->size(); ++i) {
      const float step = Gap((*shown)[i - 1], (*shown)[i]);
      const float around = 0.5f * (Gap((*shown)[i - 2], (*shown)[i - 1]) + Gap((*shown)[i], (*shown)[i + 1]));
      stalls += around > 0.05f && step < 0.25f * around ? 1 : 0;
      jumps += around > 0.05f && step > 2.0f * around ? 1 : 0;
      largest = std::max(largest, step);
    }
    EXPECT_EQ(stalls, 0);
    EXPECT_EQ(jumps, 0);
    EXPECT_LE(largest, 2.0f * kCommanderSpeed * 0.1f);
  }
  // They end where the server has them, not at the guesses.
  EXPECT_NEAR(shownFirst.back().px, 12.0f, 0.05f);
  EXPECT_NEAR(shownFirst.back().pz, -2.5f, 0.05f);
  EXPECT_NEAR(shownSecond.back().px, 12.0f, 0.05f);
  EXPECT_NEAR(shownSecond.back().pz, 6.5f, 0.05f);
  EXPECT_EQ(predictor.Stats().snaps, 0u);
}

// The prediction gets a unit going at its blueprint acceleration, but the server has it at full speed from its first
// step (a unit already rolling, a slope): once the data shows the unit going, the prediction moves a long way ahead at
// once. The screen catches up over a few ticks, never drawing a step longer than one and a half of the unit's own
// (with a little to spare), instead of half of the whole correction in one tick.
TEST(
  OwnUnitPredictor,
  APredictionBehindTheServerCatchesUpWithoutAJump
)
{
  constexpr std::int32_t kClick = 20;
  constexpr std::int32_t kApplied = 22;
  SRig rig;
  rig.place = MovesFrom(kApplied);
  rig.motion.acceleration = 3.0f; // a second to full speed in the prediction
  for (std::int32_t now = 3; now < kClick; ++now) {
    rig.Tick(now);
  }
  COwnUnitPredictor::SSentCommand command;
  command.move = true;
  command.ids = {kTank};
  command.x = 100.0f;
  command.expectedBeat = kApplied;
  rig.predictor.OnCommandSent(command);
  float largestStep = 0.0f;
  for (std::int32_t now = kClick; now < kClick + 40; ++now) {
    if (now == kClick + 2) {
      rig.predictor.OnCommandAnswered(kApplied);
    }
    rig.Tick(now);
    largestStep = std::max(largestStep, Gap(rig.shown[rig.shown.size() - 2], rig.shown.back()));
  }
  EXPECT_GT(rig.predictor.Stats().corrections, 0u);
  EXPECT_LE(largestStep, kSpeed * 0.1f * 1.5f + 0.06f) << "the correction showed as a jump";
  // It catches up: in the end it stands where the server has it at the led beat.
  const std::int32_t lastNow = kClick + 39;
  EXPECT_NEAR(rig.shown.back().px, rig.place(lastNow - rig.latency - rig.depth + rig.lead).px, 0.05f);
}

namespace
{
  /**
   * A commander walking along +x at full speed is given a new order to (`goalX`, `goalZ`): the server slows it hard for
   * a few beats (the steps a game's trace showed: 0.175 down to 0.015 and back up over ten beats) while the prediction.
   */
  [[nodiscard]] std::vector<float> StepsOfACommanderSlowedByANewOrder(
    const float goalX,
    const float goalZ
  )
  {
    constexpr float kCommanderSpeed = 1.75f;
    constexpr std::int32_t kClick = 40;
    constexpr std::int32_t kSlowFrom = kClick + 1;
    static constexpr float kSlowSteps[] = {
      0.143f, 0.094f, 0.050f, 0.015f, 0.049f, 0.071f, 0.069f, 0.100f, 0.100f, 0.113f, 0.130f, 0.150f, 0.165f
    };
    constexpr float kFullStep = kCommanderSpeed * 0.1f;
    SRig rig;
    rig.latency = 1;
    rig.depth = 1;
    rig.lead = 2;
    rig.motion.maxSpeed = kCommanderSpeed;
    rig.motion.acceleration = 1.7f;
    rig.motion.brake = 0.0f;
    rig.motion.turnRateDegrees = 90.0f;
    rig.place = [&](const std::int32_t beat) {
      float x = 0.0f;
      for (std::int32_t b = 1; b <= beat; ++b) {
        const std::int32_t i = b - kSlowFrom;
        x += i >= 0 && i < static_cast<std::int32_t>(std::size(kSlowSteps)) ? kSlowSteps[i] : kFullStep;
      }
      SSynthTransform t = At(x, 0.0f);
      const float yaw = 3.14159265f * 0.5f;
      t.qw = std::cos(yaw * 0.5f);
      t.qy = std::sin(yaw * 0.5f);
      return t;
    };
    for (std::int32_t now = 3; now < kClick; ++now) {
      rig.Tick(now);
    }
    COwnUnitPredictor::SSentCommand command;
    command.move = true;
    command.ids = {kTank};
    command.x = goalX;
    command.z = goalZ;
    command.expectedBeat = kSlowFrom;
    rig.predictor.OnCommandSent(command);
    const std::size_t from = rig.shown.size();
    for (std::int32_t now = kClick; now < kClick + 30; ++now) {
      if (now == kClick + 2) {
        rig.predictor.OnCommandAnswered(kSlowFrom);
      }
      rig.Tick(now);
    }
    // Each tick's step on the ground, negative when it goes against the tick before's.
    std::vector<float> steps;
    for (std::size_t i = from; i < rig.shown.size(); ++i) {
      const float sx = rig.shown[i].px - rig.shown[i - 1].px;
      const float sz = rig.shown[i].pz - rig.shown[i - 1].pz;
      const float px = rig.shown[i - 1].px - rig.shown[i - 2].px;
      const float pz = rig.shown[i - 1].pz - rig.shown[i - 2].pz;
      steps.push_back(std::copysign(std::hypot(sx, sz), sx * px + sz * pz));
    }
    return steps;
  }

  void ExpectNoStallAndNoStepBack(
    const std::vector<float>& steps
  )
  {
    for (std::size_t i = 1; i + 1 < steps.size(); ++i) {
      const float around = 0.5f * (steps[i - 1] + steps[i + 1]);
      if (around > 0.03f) {
        EXPECT_GE(steps[i], 0.25f * around) << "stood still at tick " << i;
      }
    }
    EXPECT_GT(*std::min_element(steps.begin(), steps.end()), 0.0f) << "stepped back";
  }
} // namespace

// The order's point lies on along its way: the screen slows and gets going with the server and never stands still for
// a tick on the way.
TEST(
  OwnUnitPredictor,
  ACommanderSlowedByANewOrderDoesNotStopForATickOnScreen
)
{
  ExpectNoStallAndNoStepBack(StepsOfACommanderSlowedByANewOrder(200.0f, 0.0f));
}

// The order's point lies to its side: the server walks it on in an arc while it turns, slowly at first, and the screen
// doesn't stop it dead or step it back either.
TEST(
  OwnUnitPredictor,
  ACommanderTurnedToItsSideDoesNotStopForATickOnScreen
)
{
  ExpectNoStallAndNoStepBack(StepsOfACommanderSlowedByANewOrder(0.0f, 200.0f));
}

// A unit on its way with an order far ahead is moved 50 units on along its way at once (a teleport) and walks on: the
// screen snaps there and then draws the unit's own steps, instead of holding the snap's length as a step to slow from.
TEST(
  OwnUnitPredictor,
  AStepAfterASnapIsTheUnitsOwn
)
{
  constexpr std::int32_t kClick = 10;
  constexpr std::int32_t kJump = 30;
  SRig rig;
  rig.place = [](const std::int32_t beat) {
    const float x = kSpeed * 0.1f * static_cast<float>(beat) + (beat >= kJump ? 50.0f : 0.0f);
    SSynthTransform t = At(x, 0.0f);
    const float yaw = 3.14159265f * 0.5f;
    t.qw = std::cos(yaw * 0.5f);
    t.qy = std::sin(yaw * 0.5f);
    return t;
  };
  for (std::int32_t now = 3; now < kClick; ++now) {
    rig.Tick(now);
  }
  COwnUnitPredictor::SSentCommand command;
  command.move = true;
  command.ids = {kTank};
  command.x = 1000.0f;
  command.expectedBeat = kClick + 2;
  rig.predictor.OnCommandSent(command);
  for (std::int32_t now = kClick; now < kJump + 20; ++now) {
    if (now == kClick + 2) {
      rig.predictor.OnCommandAnswered(kClick + 2);
    }
    rig.Tick(now);
  }
  EXPECT_GT(rig.predictor.Stats().snaps, 0u);
  std::size_t snapTick = 0;
  for (std::size_t i = 1; i < rig.shown.size(); ++i) {
    if (snapTick == 0 && Gap(rig.shown[i - 1], rig.shown[i]) > 10.0f) {
      snapTick = i;
    }
  }
  ASSERT_GT(snapTick, 0u);
  for (std::size_t i = snapTick + 1; i < rig.shown.size(); ++i) {
    EXPECT_LE(Gap(rig.shown[i - 1], rig.shown[i]), kSpeed * 0.1f * 1.6f) << "tick " << i;
  }
}

// Issue #795: the server's path runs 2 units to the side of where the unit was shown going (its pathing moved it). The
// correction fades over a few ticks; meanwhile the unit is drawn facing the way it is drawn moving, not driving across
// its own facing, which looked like sliding sideways.
TEST(
  OwnUnitPredictor,
  ACorrectionTurnsTheUnitWithItsDrawnPathInsteadOfSlidingIt
)
{
  SRig rig;
  constexpr std::int32_t kSideStep = 40;
  const auto straight = MovesFrom(0);
  rig.place = [&](const std::int32_t beat) {
    SSynthTransform t = straight(beat);
    if (beat >= kSideStep) {
      t.pz += 2.0f;
    }
    return t;
  };
  for (std::int32_t now = 3; now < kSideStep + 20; ++now) {
    rig.Tick(now);
  }
  const auto wrap = [](float radians) {
    while (radians > 3.14159265f) {
      radians -= 6.2831853f;
    }
    while (radians < -3.14159265f) {
      radians += 6.2831853f;
    }
    return radians;
  };
  const float fullStep = kSpeed * 0.1f;
  std::size_t sideways = 0; // ticks drawn moving off the straight line
  for (std::size_t i = 1; i < rig.shown.size(); ++i) {
    const float dx = rig.shown[i].px - rig.shown[i - 1].px;
    const float dz = rig.shown[i].pz - rig.shown[i - 1].pz;
    if (std::hypot(dx, dz) < 0.3f * fullStep || dx <= 0.0f) { // a step drawn back doesn't turn it
      continue;
    }
    sideways += std::abs(dz) > 0.05f * fullStep ? 1u : 0u;
    EXPECT_NEAR(wrap(YawOf(rig.shown[i]) - std::atan2(dx, dz)), 0.0f, 0.02f) << "tick " << i;
  }
  EXPECT_GT(sideways, 0u); // the correction was drawn over ticks, not snapped
}

// Issue #795, with a turn rate: the drawn facing turns toward the drawn path no faster than the unit turns, and once
// the correction has been drawn it faces the way it moves again.
TEST(
  OwnUnitPredictor,
  ACorrectionTurnsTheUnitAtItsTurnRate
)
{
  SRig rig;
  rig.motion.turnRateDegrees = 90.0f;
  constexpr std::int32_t kSideStep = 40;
  const auto straight = MovesFrom(0);
  rig.place = [&](const std::int32_t beat) {
    SSynthTransform t = straight(beat);
    if (beat >= kSideStep) {
      t.pz += 2.0f;
    }
    return t;
  };
  for (std::int32_t now = 3; now < kSideStep + 30; ++now) {
    rig.Tick(now);
  }
  const float most = 90.0f * 3.14159265f / 180.0f * 0.1f;
  for (std::size_t i = 1; i < rig.shown.size(); ++i) {
    const float turned = std::remainder(YawOf(rig.shown[i]) - YawOf(rig.shown[i - 1]), 6.2831853f);
    EXPECT_LE(std::abs(turned), most + 1e-3f) << "tick " << i;
  }
  const SSynthTransform& end = rig.shown.back();
  const SSynthTransform& before = rig.shown[rig.shown.size() - 2];
  EXPECT_NEAR(std::remainder(YawOf(end) - std::atan2(end.px - before.px, end.pz - before.pz), 6.2831853f), 0.0f, 0.02f);
}

// Issue #795: a unit that stops while a correction still turns it doesn't snap back to its old heading: the turn fades
// with the rest of the correction.
TEST(
  OwnUnitPredictor,
  AUnitStoppingDuringACorrectionDoesNotSnapItsFacing
)
{
  SRig rig;
  rig.motion.turnRateDegrees = 90.0f;
  constexpr std::int32_t kSideStep = 40;
  constexpr std::int32_t kStop = 43;
  const auto straight = MovesFrom(0);
  rig.place = [&](const std::int32_t beat) {
    SSynthTransform t = straight(std::min(beat, kStop));
    if (beat >= kSideStep) {
      t.pz += 2.0f;
    }
    return t;
  };
  for (std::int32_t now = 3; now < kStop + 30; ++now) {
    rig.Tick(now);
  }
  const float most = 90.0f * 3.14159265f / 180.0f * 0.1f;
  for (std::size_t i = 1; i < rig.shown.size(); ++i) {
    const float turned = std::remainder(YawOf(rig.shown[i]) - YawOf(rig.shown[i - 1]), 6.2831853f);
    EXPECT_LE(std::abs(turned), most + 1e-3f) << "tick " << i;
  }
}

TEST(
  OwnUnitPredictor,
  ACarriedOnUnitFollowsTheServersRouteRoundACorner
)
{
  // Issue #795: the server's navigator turns the unit left at x = 9; carried on, it went straight on along +x.
  COwnUnitPredictor predictor;
  const auto place = MovesFrom(0);
  for (std::int32_t beat = 0; beat <= 20; ++beat) {
    predictor.OnServerTransform(beat, kTank, place(beat), Tank());
    if (beat == 20) {
      const std::array<float, 2> corners[] = {{9.0f, 0.0f}, {9.0f, 6.0f}};
      predictor.OnServerPath(beat, kTank, corners);
    }
    predictor.EndServerBeat(beat);
  }
  SSynthTransform at;
  ASSERT_TRUE(predictor.RawAt(kTank, 40, at)); // 6 units on from (6, 0)
  EXPECT_GT(at.pz, 2.0f);
  EXPECT_GT(at.px, 7.0f);
  EXPECT_LT(at.px, 9.5f);
  // It stops at the route's end.
  ASSERT_TRUE(predictor.RawAt(kTank, 20 + 32, at));
  EXPECT_NEAR(at.px, 9.0f, 0.6f);
  EXPECT_NEAR(at.pz, 6.0f, 0.05f);
  EXPECT_EQ(predictor.Stats().paths, 1u);

  // The route goes when the server clears it: carried on along +x again.
  predictor.OnServerTransform(21, kTank, place(21), Tank());
  predictor.OnServerPath(21, kTank, {});
  predictor.EndServerBeat(21);
  ASSERT_TRUE(predictor.RawAt(kTank, 41, at));
  EXPECT_NEAR(at.pz, 0.0f, 1e-3f);
  EXPECT_GT(at.px, 11.0f);
}

TEST(
  OwnUnitPredictor,
  AnOrdersUnitFollowsOnlyARouteSentAfterTheOrderWentIn
)
{
  COwnUnitPredictor predictor;
  for (std::int32_t beat = 0; beat <= 4; ++beat) {
    predictor.OnServerTransform(beat, kTank, At(0.0f, 0.0f), Tank());
    if (beat == 2) {
      // A route from before the order: not the order's.
      const std::array<float, 2> old[] = {{-5.0f, 0.0f}};
      predictor.OnServerPath(beat, kTank, old);
    }
    predictor.EndServerBeat(beat);
  }
  COwnUnitPredictor::SSentCommand command;
  command.move = true;
  command.ids = {kTank};
  command.z = 6.0f;
  command.expectedBeat = 5;
  predictor.OnCommandSent(command);
  predictor.OnCommandAnswered(5);
  for (std::int32_t beat = 5; beat <= 7; ++beat) {
    predictor.OnServerTransform(beat, kTank, At(0.0f, 0.0f), Tank());
    predictor.EndServerBeat(beat);
  }
  SSynthTransform at;
  ASSERT_TRUE(predictor.RawAt(kTank, 12, at));
  EXPECT_NEAR(at.px, 0.0f, 1e-3f) << "it went for the old route's point";
  EXPECT_GT(at.pz, 0.5f);

  // The order's route, round something on its way to (0, 6): it steers at the first corner instead of straight on.
  predictor.OnServerTransform(8, kTank, At(0.0f, 0.0f), Tank());
  const std::array<float, 2> corners[] = {{3.0f, 3.0f}, {0.0f, 6.0f}};
  predictor.OnServerPath(8, kTank, corners);
  predictor.EndServerBeat(8);
  ASSERT_TRUE(predictor.RawAt(kTank, 13, at));
  EXPECT_GT(at.px, 0.5f);
  ASSERT_TRUE(predictor.RawAt(kTank, 8 + 32, at));
  EXPECT_NEAR(at.px, 0.0f, 0.05f);
  EXPECT_NEAR(at.pz, 6.0f, 0.05f);
}

TEST(
  OwnUnitPredictor,
  ARouteThatComesBeforeItsUnitIsKeptForIt
)
{
  // The server sends a route once; one for a unit the client doesn't hold yet waits for its first transform.
  COwnUnitPredictor predictor;
  const std::array<float, 2> corners[] = {{0.0f, 3.0f}};
  predictor.OnServerPath(0, kTank, corners);
  EXPECT_EQ(predictor.Stats().pathsUnknown, 1u);
  predictor.OnServerTransform(0, kTank, At(0.0f, 0.0f), Tank());
  predictor.EndServerBeat(0);
  SSynthTransform at;
  ASSERT_TRUE(predictor.RawAt(kTank, 30, at));
  EXPECT_NEAR(at.px, 0.0f, 1e-3f);
  EXPECT_NEAR(at.pz, 3.0f, 0.05f);
}

TEST(
  OwnUnitPredictor,
  AMoveNotInTheDataYetGoesByTheRouteTheClientGuessed
)
{
  // Issue #795: before the server's data has the order, the unit went straight at its point; with a route the client
  // guessed round something in the way, it goes by that route.
  const auto run = [](const bool withPlanner) {
    COwnUnitPredictor predictor;
    if (withPlanner) {
      predictor.SetRoutePlanner([](std::uint32_t, float, float, float, float, std::vector<std::array<float, 2>>& out) {
        out = {{3.0f, 3.0f}, {0.0f, 6.0f}};
      });
    }
    for (std::int32_t beat = 0; beat <= 2; ++beat) {
      predictor.OnServerTransform(beat, kTank, At(0.0f, 0.0f), Tank());
      predictor.EndServerBeat(beat);
    }
    COwnUnitPredictor::SSentCommand command;
    command.move = true;
    command.ids = {kTank};
    command.z = 6.0f;
    command.expectedBeat = 3;
    predictor.OnCommandSent(command);
    SSynthTransform early;
    SSynthTransform end;
    EXPECT_TRUE(predictor.RawAt(kTank, 3 + predictor.ReactionBeats() + 4, early));
    EXPECT_TRUE(predictor.RawAt(kTank, 34, end));
    return std::make_pair(early, predictor.Stats().routesGuessed);
  };
  const auto [straight, none] = run(false);
  EXPECT_NEAR(straight.px, 0.0f, 1e-3f);
  EXPECT_EQ(none, 0u);
  const auto [round, guessed] = run(true);
  EXPECT_GT(round.px, 0.5f);
  EXPECT_EQ(guessed, 1u);
}

TEST(
  OwnUnitPredictor,
  AUnitTheDataShowsOffItsRouteIsCarriedOnNotSteeredBack
)
{
  // Issue #795: the server moves the unit along +x while its route's next corner lies back past its left (a fast unit
  // circling in a group, one pushed in a crowd): the data, not the route, says where it goes next.
  COwnUnitPredictor predictor;
  const auto place = MovesFrom(0);
  for (std::int32_t beat = 0; beat <= 20; ++beat) {
    predictor.OnServerTransform(beat, kTank, place(beat), Tank());
    if (beat == 20) {
      const std::array<float, 2> corners[] = {{2.0f, 8.0f}, {0.0f, 12.0f}};
      predictor.OnServerPath(beat, kTank, corners);
    }
    predictor.EndServerBeat(beat);
  }
  SSynthTransform at;
  ASSERT_TRUE(predictor.RawAt(kTank, 25, at));
  EXPECT_GT(at.px, place(20).px + 1.0f);
  EXPECT_NEAR(at.pz, 0.0f, 0.05f);

  // Switched off, it is steered round onto the route.
  COwnUnitPredictor routeAlways;
  SPredictConfig config;
  config.routeWhileFollowed = false;
  routeAlways.SetConfig(config);
  for (std::int32_t beat = 0; beat <= 20; ++beat) {
    routeAlways.OnServerTransform(beat, kTank, place(beat), Tank());
    if (beat == 20) {
      const std::array<float, 2> corners[] = {{2.0f, 8.0f}, {0.0f, 12.0f}};
      routeAlways.OnServerPath(beat, kTank, corners);
    }
    routeAlways.EndServerBeat(beat);
  }
  ASSERT_TRUE(routeAlways.RawAt(kTank, 25, at));
  EXPECT_GT(at.pz, 0.2f);
}

TEST(
  OwnUnitPredictor,
  AUnitAtARoutesCornerTakesTheBendBeforeItHasTurned
)
{
  // Issue #795: the unit has just reached a corner (0.5 ahead) where its route turns left by 90 degrees; it hasn't
  // turned yet, and still counts as on the route: it takes the bend instead of being carried straight on.
  COwnUnitPredictor predictor;
  const auto place = MovesFrom(0);
  for (std::int32_t beat = 0; beat <= 20; ++beat) {
    predictor.OnServerTransform(beat, kTank, place(beat), Tank());
    if (beat == 20) {
      const std::array<float, 2> corners[] = {{6.5f, 0.0f}, {6.5f, 6.0f}};
      predictor.OnServerPath(beat, kTank, corners);
    }
    predictor.EndServerBeat(beat);
  }
  SSynthTransform at;
  ASSERT_TRUE(predictor.RawAt(kTank, 30, at));
  EXPECT_GT(at.pz, 1.5f);
  EXPECT_LT(at.px, 7.0f);
}

TEST(
  OwnUnitPredictor,
  TheServersRouteHoldsBeforeTheDataShowsTheUnitTurning
)
{
  // Issue #795: walking +x, the unit is ordered north and the server's route goes round the left first. The data holds
  // the order but not yet the unit's turn, so its motion is the old one: the route is followed, not judged off it.
  COwnUnitPredictor predictor;
  const auto place = MovesFrom(0);
  for (std::int32_t beat = 0; beat <= 20; ++beat) {
    predictor.OnServerTransform(beat, kTank, place(beat), Tank());
    predictor.EndServerBeat(beat);
  }
  COwnUnitPredictor::SSentCommand command;
  command.move = true;
  command.ids = {kTank};
  command.x = 6.0f;
  command.z = 12.0f;
  command.expectedBeat = 21;
  predictor.OnCommandSent(command);
  predictor.OnCommandAnswered(21);
  for (std::int32_t beat = 21; beat <= 22; ++beat) {
    predictor.OnServerTransform(beat, kTank, place(beat), Tank());
    if (beat == 22) {
      const std::array<float, 2> corners[] = {{2.0f, 6.0f}, {6.0f, 12.0f}};
      predictor.OnServerPath(beat, kTank, corners);
    }
    predictor.EndServerBeat(beat);
  }
  SSynthTransform at;
  ASSERT_TRUE(predictor.RawAt(kTank, 30, at));
  // West of x = 6, towards the route's first corner (after the 2 beats it takes to react, at x = 6.6); steered straight
  // north or carried on, it stays at x >= 6.6.
  EXPECT_LT(at.px, 6.0f);
  EXPECT_GT(at.pz, 1.0f);
}

TEST(
  OwnUnitPredictor,
  AUnitOffTheServersRouteIsNotSentBackToTheGuessedOne
)
{
  // Issue #795: the client guessed a route round the south; the server's goes round the north, and the data shows the
  // unit going straight east at its point, off both. It is carried on by its motion, not steered along the stale guess.
  COwnUnitPredictor predictor;
  predictor.SetRoutePlanner([](std::uint32_t, float, float, float, float, std::vector<std::array<float, 2>>& out) {
    out = {{12.0f, -8.0f}, {30.0f, 0.0f}};
  });
  const auto place = MovesFrom(0);
  for (std::int32_t beat = 0; beat <= 20; ++beat) {
    predictor.OnServerTransform(beat, kTank, place(beat), Tank());
    predictor.EndServerBeat(beat);
  }
  COwnUnitPredictor::SSentCommand command;
  command.move = true;
  command.ids = {kTank};
  command.x = 30.0f;
  command.z = 0.0f;
  command.expectedBeat = 21;
  predictor.OnCommandSent(command);
  predictor.OnCommandAnswered(21);
  for (std::int32_t beat = 21; beat <= 35; ++beat) {
    predictor.OnServerTransform(beat, kTank, place(beat), Tank());
    if (beat == 22) {
      const std::array<float, 2> corners[] = {{14.0f, 8.0f}, {30.0f, 0.0f}};
      predictor.OnServerPath(beat, kTank, corners);
    }
    predictor.EndServerBeat(beat);
  }
  SSynthTransform at;
  ASSERT_TRUE(predictor.RawAt(kTank, 41, at));
  EXPECT_NEAR(at.pz, 0.0f, 0.2f);
  EXPECT_GT(at.px, place(35).px + 1.0f);
}

TEST(
  OwnUnitPredictor,
  AUnitTheServerHoldsStillIsNotWalkedAlongItsRoute
)
{
  // Issue #795: no order of ours, a route from the server, and the data holding the unit still (blocked, waiting in a
  // crowd): it stays where the data has it instead of sliding off along the route.
  COwnUnitPredictor predictor;
  for (std::int32_t beat = 0; beat <= 20; ++beat) {
    predictor.OnServerTransform(beat, kTank, At(4.0f, 0.0f), Tank());
    if (beat == 10) {
      const std::array<float, 2> corners[] = {{4.0f, 6.0f}, {10.0f, 6.0f}};
      predictor.OnServerPath(beat, kTank, corners);
    }
    predictor.EndServerBeat(beat);
  }
  SSynthTransform at;
  ASSERT_TRUE(predictor.RawAt(kTank, 28, at));
  EXPECT_NEAR(at.px, 4.0f, 0.05f);
  EXPECT_NEAR(at.pz, 0.0f, 0.05f);
}

TEST(
  OwnUnitPredictor,
  TheServersRouteTakesOverFromTheGuessedOne
)
{
  COwnUnitPredictor predictor;
  predictor.SetRoutePlanner([](std::uint32_t, float, float, float, float, std::vector<std::array<float, 2>>& out) {
    out = {{-3.0f, 3.0f}, {0.0f, 6.0f}}; // round the left
  });
  for (std::int32_t beat = 0; beat <= 2; ++beat) {
    predictor.OnServerTransform(beat, kTank, At(0.0f, 0.0f), Tank());
    predictor.EndServerBeat(beat);
  }
  COwnUnitPredictor::SSentCommand command;
  command.move = true;
  command.ids = {kTank};
  command.z = 6.0f;
  command.expectedBeat = 3;
  predictor.OnCommandSent(command);
  predictor.OnCommandAnswered(3);
  SSynthTransform at;
  ASSERT_TRUE(predictor.RawAt(kTank, 9, at));
  EXPECT_LT(at.px, -0.5f); // the guess
  // The server's route goes round the right: it wins.
  for (std::int32_t beat = 3; beat <= 4; ++beat) {
    predictor.OnServerTransform(beat, kTank, At(0.0f, 0.0f), Tank());
    if (beat == 4) {
      const std::array<float, 2> corners[] = {{3.0f, 3.0f}, {0.0f, 6.0f}};
      predictor.OnServerPath(beat, kTank, corners);
    }
    predictor.EndServerBeat(beat);
  }
  ASSERT_TRUE(predictor.RawAt(kTank, 10, at));
  EXPECT_GT(at.px, 0.5f);
}

TEST(
  OwnUnitPredictor,
  AUnitPastAGuessedCornerGoesOnFromTheLegItIsOn
)
{
  // The route was guessed from (0, 0) by (3, 3) to (0, 6); the data then shows the unit at (1.5, 4.5), on the second
  // leg. It goes on towards (0, 6), not back to (3, 3).
  COwnUnitPredictor predictor;
  predictor.SetRoutePlanner([](std::uint32_t, float, float, float, float, std::vector<std::array<float, 2>>& out) {
    out = {{3.0f, 3.0f}, {0.0f, 6.0f}};
  });
  for (std::int32_t beat = 0; beat <= 2; ++beat) {
    predictor.OnServerTransform(beat, kTank, At(0.0f, 0.0f), Tank());
    predictor.EndServerBeat(beat);
  }
  COwnUnitPredictor::SSentCommand command;
  command.move = true;
  command.ids = {kTank};
  command.z = 6.0f;
  command.expectedBeat = 10;
  predictor.OnCommandSent(command);
  for (std::int32_t beat = 3; beat <= 4; ++beat) { // standing there: nothing to carry on before the order
    predictor.OnServerTransform(beat, kTank, At(1.5f, 4.5f), Tank());
    predictor.EndServerBeat(beat);
  }
  SSynthTransform at;
  ASSERT_TRUE(predictor.RawAt(kTank, 10 + predictor.ReactionBeats() + 3, at));
  EXPECT_LT(at.px, 1.5f);
  EXPECT_GT(at.pz, 4.5f);
}

namespace
{
  /** Issue #795: each display tick's step on the move, its angle off the drawn facing, and how the run ended. */
  struct STurnSlide
  {
    std::vector<float> slides; // degrees, ticks whose step is at least 30% of a full-speed one
    float lastGap = 0.0f;      // the drawn place against the server's at the drawn beat, at the end
    std::uint64_t held = 0;
    std::uint64_t snaps = 0;
  };
} // namespace

TEST(
  OwnUnitPredictor,
  AStandingUnitsSidewaysCorrectionIsDrawnAsItComes
)
{
  // Issue #795: holding steps to the facing is for a unit on the move. A unit the server holds still and puts a unit to
  // its side (a push in a crowd) eases there as before, instead of turning on the spot first.
  for (const bool keepsFacing : {true, false}) {
    SRig rig;
    SPredictConfig config;
    config.stepKeepsFacing = keepsFacing;
    rig.predictor.SetConfig(config);
    rig.motion.turnRateDegrees = 90.0f;
    rig.place = [](const std::int32_t beat) {
      return At(beat > 20 ? 1.5f : 0.0f, 0.0f); // facing +z (no rotation), put 1.5 to its side at beat 21
    };
    for (std::int32_t now = 3; now < 50; ++now) {
      rig.Tick(now);
    }
    EXPECT_EQ(rig.predictor.Stats().slidesHeld, 0u) << keepsFacing;
    EXPECT_LT(Gap(rig.shown.back(), At(1.5f, 0.0f)), 0.01f) << keepsFacing;
  }
}

namespace
{
  /**
   * Issue #795, the case in the issue's clip: a unit driving along +x is re-ordered twice in quick succession. The
   * scripted server takes each order 4 beats after it goes in (the predictor assumes 2 until it has measured one),
   * turns at 9 degrees a beat and slows to a third of its speed while it faces more than 30 degrees off its way, as the
   * sim's units do; the prediction drives on in an arc. Each display tick's step on the move, its angle off the drawn
   * facing.
   */
  [[nodiscard]] STurnSlide ReOrdered(
    const bool stepKeepsFacing
  )
  {
    struct SOrder
    {
      std::int32_t sentAt; // the wall beat the client sends it
      float x;
      float z;
    };
    const std::vector<SOrder> orders = {{30, 12.0f, 6.0f}, {36, 16.0f, -6.0f}};
    constexpr std::int32_t kReaction = 4;
    constexpr float kTurn = 9.0f * 3.14159265f / 180.0f;
    // The server's unit, beat by beat.
    std::vector<SSynthTransform> server;
    {
      float x = 0.0f;
      float z = 0.0f;
      float heading = 3.14159265f * 0.5f; // +x
      float tx = 1000.0f;
      float tz = 0.0f;
      for (std::int32_t beat = 0; beat <= 120; ++beat) {
        for (const SOrder& order : orders) {
          if (beat == order.sentAt + 1 + kReaction) { // goes in the beat after it is sent
            tx = order.x;
            tz = order.z;
          }
        }
        const float away = std::hypot(tx - x, tz - z);
        float speed = 0.0f;
        if (away > 0.3f) {
          float diff = std::atan2(tx - x, tz - z) - heading;
          diff = std::atan2(std::sin(diff), std::cos(diff));
          heading += std::clamp(diff, -kTurn, kTurn);
          speed = std::abs(diff) > 30.0f * 3.14159265f / 180.0f ? kSpeed * 0.1f / 3.0f : kSpeed * 0.1f;
        }
        x += speed * std::sin(heading);
        z += speed * std::cos(heading);
        SSynthTransform t = At(x, z);
        t.qw = std::cos(heading * 0.5f);
        t.qy = std::sin(heading * 0.5f);
        server.push_back(t);
      }
    }
    SRig rig;
    SPredictConfig config;
    config.stepKeepsFacing = stepKeepsFacing;
    rig.predictor.SetConfig(config);
    rig.motion.turnRateDegrees = 90.0f;
    rig.place = [&server](const std::int32_t beat) {
      return server[static_cast<std::size_t>(std::clamp(beat, 0, 120))];
    };
    STurnSlide out;
    std::size_t answered = 0;
    for (std::int32_t now = 3; now < 90; ++now) {
      for (const SOrder& order : orders) {
        if (now == order.sentAt) {
          COwnUnitPredictor::SSentCommand command;
          command.move = true;
          command.ids = {kTank};
          command.x = order.x;
          command.z = order.z;
          command.expectedBeat = now + 1;
          rig.predictor.OnCommandSent(command);
        }
      }
      // An order's answer comes with the view of the beat it went in.
      while (answered < orders.size() && now - rig.latency >= orders[answered].sentAt + 1) {
        rig.predictor.OnCommandAnswered(orders[answered].sentAt + 1);
        ++answered;
      }
      rig.Tick(now);
      const std::size_t n = rig.shown.size();
      if (n < 2) {
        continue;
      }
      const SSynthTransform& a = rig.shown[n - 2];
      const SSynthTransform& b = rig.shown[n - 1];
      const float sx = b.px - a.px;
      const float sz = b.pz - a.pz;
      if (std::hypot(sx, sz) < 0.3f * kSpeed * 0.1f) {
        continue;
      }
      float off = std::atan2(sx, sz) - YawOf(b);
      off = std::atan2(std::sin(off), std::cos(off));
      out.slides.push_back(std::abs(off) * 180.0f / 3.14159265f);
    }
    const std::int32_t drawnBeat = 89 - rig.latency - rig.depth + rig.lead;
    out.lastGap = Gap(rig.shown.back(), rig.place(drawnBeat));
    out.held = rig.predictor.Stats().slidesHeld;
    out.snaps = rig.predictor.Stats().snaps;
    return out;
  }
} // namespace

TEST(
  OwnUnitPredictor,
  AReOrderedUnitDrivesTheWayItFacesInsteadOfSliding
)
{
  // Issue #795: the server takes the orders later and turns slower than the prediction, so each view turns the drawn
  // path faster than the unit turns. The unit slid across its facing while the facing caught up; now a step that goes
  // forward keeps within 10 degrees of the facing, and the rest is drawn as the unit turns. A correction that takes it
  // back past its side is drawn as before, and there are no more of those.
  const STurnSlide held = ReOrdered(true);
  const STurnSlide before = ReOrdered(false);
  const auto forwardMost = [](const STurnSlide& run) {
    float most = 0.0f;
    for (const float slide : run.slides) {
      most = slide <= 90.0f ? std::max(most, slide) : most;
    }
    return most;
  };
  const auto backward = [](const STurnSlide& run) {
    return std::count_if(run.slides.begin(), run.slides.end(), [](const float slide) {
      return slide > 90.0f;
    });
  };
  RecordProperty("forwardHeldMost", std::to_string(forwardMost(held)));
  RecordProperty("forwardBeforeMost", std::to_string(forwardMost(before)));
  RecordProperty("backwardHeld", std::to_string(backward(held)));
  RecordProperty("backwardBefore", std::to_string(backward(before)));
  EXPECT_LE(forwardMost(held), 10.5f);
  EXPECT_GT(forwardMost(before), 30.0f); // the slide the hold removes
  EXPECT_LE(backward(held), backward(before));
  EXPECT_GT(held.held, 0u);
  EXPECT_EQ(before.held, 0u);
  // Both end where the server stops the unit, without a snap.
  EXPECT_NEAR(held.lastGap, before.lastGap, 0.01f);
  EXPECT_EQ(held.snaps, 0u);
}

namespace
{
  /** What a run showed: the furthest place along +x, how far it was drawn going back, the largest step, the end. */
  struct STravel
  {
    float most = 0.0f;
    float back = 0.0f;
    float largestStep = 0.0f;
    float last = 0.0f;
  };

  /** Ticks `rig` from wall beat `from` to before `to`, with `at` called first each beat, and sums what it showed. */
  STravel Travel(
    SRig& rig,
    const std::int32_t from,
    const std::int32_t to,
    const std::function<void(std::int32_t)>& at = {}
  )
  {
    STravel out;
    for (std::int32_t now = from; now < to; ++now) {
      if (at) {
        at(now);
      }
      rig.Tick(now);
      const std::size_t n = rig.shown.size();
      if (n < 2u) {
        continue;
      }
      const float step = rig.shown[n - 1u].px - rig.shown[n - 2u].px;
      out.back += step < 0.0f ? -step : 0.0f;
      out.largestStep = std::max(out.largestStep, std::abs(step));
      out.most = std::max(out.most, rig.shown[n - 1u].px);
    }
    out.last = rig.shown.back().px;
    return out;
  }

  // The click at wall beat 40; the command reaches the server 2 beats later and goes in there (beat 42). The display
  // shows beat now - 4 and leads 6, so the click's tick shows the beat the order goes in.
  constexpr std::int32_t kStopClick = 40;
  constexpr std::int32_t kStopApplied = 42;

  /** A unit at full speed along +x that the server brings to a stand in the beat after `kStopApplied`. */
  [[nodiscard]] std::function<SSynthTransform(std::int32_t)> StoppedAtTheOrder()
  {
    const auto moving = MovesFrom(0);
    return [=](const std::int32_t beat) {
      return moving(std::min(beat, kStopApplied));
    };
  }
} // namespace

// A Stop is predicted: the unit stands from the click on, at the place the server rests it. Carried on instead (the
// same order given as one the client doesn't predict), it ran on for a round trip and was then drawn back.
TEST(
  OwnUnitPredictor,
  AStopHaltsTheUnitWhereItIsDrawn
)
{
  const float rest = StoppedAtTheOrder()(kStopApplied).px;
  const auto run = [&](const bool predicted) {
    SRig rig;
    rig.place = StoppedAtTheOrder();
    (void)Travel(rig, 3, kStopClick);
    COwnUnitPredictor::SSentCommand command;
    command.stop = predicted;
    command.ids = {kTank};
    command.expectedBeat = kStopApplied;
    rig.predictor.OnCommandSent(command);
    const STravel travel = Travel(rig, kStopClick, kStopClick + 40, [&](const std::int32_t now) {
      if (now == kStopClick + 4) {
        rig.predictor.OnCommandAnswered(kStopApplied); // a round trip after the click
      }
    });
    EXPECT_EQ(rig.predictor.Stats().answerOrderLost, 0u);
    EXPECT_EQ(rig.predictor.Stats().snaps, 0u);
    EXPECT_EQ(rig.predictor.Stats().stopCommands, predicted ? 1u : 0u);
    return travel;
  };
  const STravel predicted = run(true);
  const STravel carried = run(false);
  EXPECT_LE(predicted.most, rest + 0.01f);
  EXPECT_LE(predicted.back, 0.01f);
  EXPECT_NEAR(predicted.last, rest, 0.01f);
  // What the prediction removes: four beats of travel past the server's place, all of it drawn back.
  EXPECT_GT(carried.most, rest + 0.9f);
  EXPECT_GT(carried.back, 0.9f);
}

// The server takes the stop a beat later than the client guessed: the unit stands a step short at the click, and the
// answer eases it on to where the server rests it, never back.
TEST(
  OwnUnitPredictor,
  AStopTakenLaterThanGuessedEasesOn
)
{
  const float rest = StoppedAtTheOrder()(kStopApplied).px;
  SRig rig;
  rig.place = StoppedAtTheOrder();
  (void)Travel(rig, 3, kStopClick);
  COwnUnitPredictor::SSentCommand command;
  command.stop = true;
  command.ids = {kTank};
  command.expectedBeat = kStopApplied - 1;
  rig.predictor.OnCommandSent(command);
  const STravel travel = Travel(rig, kStopClick, kStopClick + 40, [&](const std::int32_t now) {
    if (now == kStopClick + 4) {
      rig.predictor.OnCommandAnswered(kStopApplied);
    }
  });
  EXPECT_LE(travel.most, rest + 0.01f);
  EXPECT_LE(travel.back, 0.01f);
  EXPECT_LE(travel.largestStep, kSpeed * 0.1f * 1.5f);
  EXPECT_NEAR(travel.last, rest, 0.02f);
  EXPECT_EQ(rig.predictor.Stats().snaps, 0u);
}

// The server refuses the stop: the unit goes on, and ends where the server has it at the led beat.
TEST(
  OwnUnitPredictor,
  ARefusedStopLetsTheUnitGoOn
)
{
  SRig rig;
  rig.place = MovesFrom(0);
  (void)Travel(rig, 3, kStopClick);
  COwnUnitPredictor::SSentCommand command;
  command.stop = true;
  command.ids = {kTank};
  command.expectedBeat = kStopApplied;
  rig.predictor.OnCommandSent(command);
  const STravel travel = Travel(rig, kStopClick, kStopClick + 40, [&](const std::int32_t now) {
    if (now == kStopClick + 4) {
      rig.predictor.OnCommandAnswered(std::nullopt);
    }
  });
  const std::int32_t lastNow = kStopClick + 39;
  EXPECT_NEAR(travel.last, rig.place(lastNow - rig.latency - rig.depth + rig.lead).px, 0.05f);
  EXPECT_LE(travel.back, 0.01f);
  EXPECT_EQ(rig.predictor.Stats().refused, 1u);
  EXPECT_EQ(rig.predictor.Stats().snaps, 0u);
}

namespace
{
  constexpr std::int32_t kRouteBeat = 60;
  constexpr float kRouteLength = 3.0f; // ten beats at full speed

  /**
   * A unit the server rests after `kStopApplied` and moves on at `kRouteBeat` (an order the client doesn't predict), at
   * full speed up to the end of the route it sends for it.
   */
  void MovedOnByTheServer(
    SRig& rig
  )
  {
    const float rest = StoppedAtTheOrder()(kStopApplied).px;
    rig.place = [=](const std::int32_t beat) {
      SSynthTransform at = StoppedAtTheOrder()(beat);
      at.px += std::clamp(kSpeed * 0.1f * static_cast<float>(beat - kRouteBeat), 0.0f, kRouteLength);
      return at;
    };
    rig.onBeat = [&rig, rest](const std::int32_t beat) {
      if (beat == kRouteBeat) {
        const std::array<std::array<float, 2>, 1> corners{{{rest + kRouteLength, 0.0f}}};
        rig.predictor.OnServerPath(beat, kTank, corners);
      }
    };
  }
} // namespace

// The data brings a unit onto the end of the server's route at full speed: it stands there. Standing on the end it was
// judged off the route (no way left to it to head along) and carried on past the end by the beats it is led.
TEST(
  OwnUnitPredictor,
  AUnitOnItsRoutesEndStandsThere
)
{
  const float rest = StoppedAtTheOrder()(kStopApplied).px;
  SRig rig;
  MovedOnByTheServer(rig);
  // The halt at beat 42 isn't an order of this client's: the last of what it left is drawn back until the unit moves
  // on.
  (void)Travel(rig, 3, kRouteBeat + 3);
  const STravel travel = Travel(rig, kRouteBeat + 3, kRouteBeat + 40);
  EXPECT_LE(travel.most, rest + kRouteLength + 0.05f);
  EXPECT_NEAR(travel.last, rest + kRouteLength, 0.05f);
  EXPECT_LE(travel.back, 0.05f);
}

// A stop is done once the data has shown it: what the server moves the unit on afterwards (an order the client doesn't
// predict) goes by the server's route again, braking at its end instead of running past it.
TEST(
  OwnUnitPredictor,
  ARouteAfterAStopIsFollowed
)
{
  const float rest = StoppedAtTheOrder()(kStopApplied).px;
  SRig rig;
  MovedOnByTheServer(rig);
  (void)Travel(rig, 3, kStopClick);
  COwnUnitPredictor::SSentCommand command;
  command.stop = true;
  command.ids = {kTank};
  command.expectedBeat = kStopApplied;
  rig.predictor.OnCommandSent(command);
  const STravel travel = Travel(rig, kStopClick, kRouteBeat + 40, [&](const std::int32_t now) {
    if (now == kStopClick + 4) {
      rig.predictor.OnCommandAnswered(kStopApplied);
    }
  });
  EXPECT_LE(travel.most, rest + kRouteLength + 0.05f);
  EXPECT_NEAR(travel.last, rest + kRouteLength, 0.05f);
  EXPECT_LE(travel.back, 0.05f);
}

namespace
{
  /** A server whose game stands from beat `paused` up to `resumed`: `inGameTime` at the beats that ticked. */
  [[nodiscard]] std::function<SSynthTransform(std::int32_t)> PausedBetween(
    std::function<SSynthTransform(std::int32_t)> inGameTime,
    const std::int32_t paused,
    const std::int32_t resumed
  )
  {
    return [=](const std::int32_t beat) {
      return inGameTime(beat < paused ? beat : (beat < resumed ? paused - 1 : beat - (resumed - paused)));
    };
  }

  /** Whether the sim ticked in a beat of that server. */
  [[nodiscard]] std::function<bool(std::int32_t)> TicksOutside(
    const std::int32_t paused,
    const std::int32_t resumed
  )
  {
    return [=](const std::int32_t beat) {
      return beat < paused || beat >= resumed;
    };
  }
} // namespace

// The game pauses at beat 40 and goes on at beat 70: the server's beats keep coming, without game time. A led unit
// holds the place it is drawn at through the pause and goes on from there. Carried on from the data, which holds the
// unit still, it rolled back to the server's place when the pause began and ran to catch up when it ended.
TEST(
  OwnUnitPredictor,
  APauseHoldsALedUnitWhereItIsDrawn
)
{
  constexpr std::int32_t kPaused = 40;
  constexpr std::int32_t kResumed = 70;
  const auto place = PausedBetween(MovesFrom(0), kPaused, kResumed);
  for (const bool ordered : {false, true}) {
    for (const bool told : {true, false}) {
      SRig rig;
      rig.place = place;
      if (told) {
        rig.ticks = TicksOutside(kPaused, kResumed);
      }
      const STravel travel = Travel(rig, 3, 111, [&](const std::int32_t now) {
        if (ordered && now == 5) {
          COwnUnitPredictor::SSentCommand command;
          command.move = true;
          command.ids = {kTank};
          command.x = 500.0f;
          command.expectedBeat = 1;
          rig.predictor.OnCommandSent(command);
          rig.predictor.OnCommandAnswered(1);
        }
      });
      const std::string run = std::string(ordered ? "ordered" : "no order") + (told ? ", told" : ", not told");
      if (!told) {
        EXPECT_GT(travel.back, 0.9f) << run; // the roll back the hold removes
        continue;
      }
      EXPECT_LE(travel.back, 1e-4f) << run;
      EXPECT_LE(travel.largestStep, kSpeed * 0.1f * 1.5f + 1e-4f) << run;
      // Deep in the pause the picture stands, ahead of the server's place by the beats it led.
      const std::size_t first = static_cast<std::size_t>(kPaused + 5 - 3);
      const std::size_t last = static_cast<std::size_t>(kResumed - 3);
      EXPECT_FLOAT_EQ(rig.shown[first].px, rig.shown[last].px) << run;
      EXPECT_GT(rig.shown[last].px, place(kPaused).px + 0.9f) << run;
      // And it ends where the server has it at the led beat.
      EXPECT_NEAR(travel.last, place(110 - rig.latency - rig.depth + rig.lead).px, 0.05f) << run;
      EXPECT_GT(rig.predictor.Stats().heldUnticked, 0u) << run;
      EXPECT_EQ(rig.predictor.Stats().snaps, 0u) << run;
    }
  }
}

// A standing unit is sent off while the game is paused (beats 20 to 59): the server takes the order at beat 42, and the
// sim acts on it from the first beat that ticks again. The unit stands through the pause and sets off on the tick that
// beat's view comes, as on a click in a running game; the start the predictor measures has no pause in it.
TEST(
  OwnUnitPredictor,
  AnOrderGivenInAPauseStartsWhenTheGameGoesOn
)
{
  constexpr std::int32_t kPaused = 20;
  constexpr std::int32_t kResumed = 60;
  constexpr std::int32_t kClick = 40;
  constexpr std::int32_t kApplied = 42;
  SRig rig;
  rig.leadsReaction = true;
  rig.place = PausedBetween(MovesFrom(kPaused), kPaused, kResumed); // its first step a beat after the game goes on
  rig.ticks = TicksOutside(kPaused, kResumed);
  (void)Travel(rig, 3, kClick);
  COwnUnitPredictor::SSentCommand command;
  command.move = true;
  command.ids = {kTank};
  command.x = 100.0f;
  command.expectedBeat = kApplied;
  rig.predictor.OnCommandSent(command);
  const std::int32_t goesOn = kResumed + rig.latency; // the wall beat the first view with game time comes
  const STravel paused = Travel(rig, kClick, goesOn, [&](const std::int32_t now) {
    if (now == kClick + 2) {
      rig.predictor.OnCommandAnswered(kApplied);
    }
  });
  EXPECT_LE(paused.most, 1e-4f) << "it moved while the game stood";
  const STravel after = Travel(rig, goesOn, goesOn + 40);
  EXPECT_GT(rig.shown[static_cast<std::size_t>(goesOn - 3)].px, 0.05f) << "it didn't set off as the game went on";
  EXPECT_LE(after.back, 1e-4f);
  EXPECT_LE(after.largestStep, kSpeed * 0.1f * 1.5f + 1e-4f);
  const std::int32_t lastNow = goesOn + 39;
  const float expected = rig.place(lastNow - rig.latency - rig.depth + rig.lead + rig.predictor.ReactionBeats()).px;
  EXPECT_NEAR(after.last, expected, 0.05f);
  EXPECT_EQ(rig.predictor.ReactionBeats(), 1);
  EXPECT_EQ(rig.predictor.Stats().reactionsMeasured, 1u);
  EXPECT_EQ(rig.predictor.Stats().snaps, 0u);
}

// A commander walking at full speed is sent the other way while the game is paused (beats 40 to 79). The sim acts on
// the order from the first beat that ticks again, and its data shows the unit going straight on for three more beats.
// The shown unit brakes from the tick the game goes on. Counted in beats, the order was 20 beats old by then and the
// data's standstill looked like the unit's start: it ran straight on until the server's turn came (the run not told
// of the pause).
TEST(
  OwnUnitPredictor,
  AWalkingUnitTurnedInAPauseTurnsWhenTheGameGoesOn
)
{
  constexpr float kCommanderSpeed = 1.7f;
  constexpr float kAcceleration = 1.7f;
  constexpr std::int32_t kReaction = 3;
  constexpr std::int32_t kPaused = 40;
  constexpr std::int32_t kResumed = 80;
  constexpr std::int32_t kClick = 60;
  // The server in game time: full speed along +x; from kReaction beats after the pause it turns back to x = -1000 at
  // its turn rate and brakes while facing away, as the engine's steering and the prediction's model do.
  const auto inGameTime = [](const std::int32_t beat) {
    const float pi = 3.14159265f;
    float x = 0.0f;
    float z = 0.0f;
    float facing = pi * 0.5f; // +x
    float speed = kCommanderSpeed;
    for (std::int32_t b = 1; b <= beat; ++b) {
      if (b >= kPaused + kReaction) {
        const float wanted = std::atan2(-1000.0f - x, -z);
        const float turn = std::remainder(wanted - facing, 2.0f * pi);
        const float most = 9.0f * pi / 180.0f; // 90 degrees a second
        facing += std::clamp(turn, -most, most);
        const float off = std::remainder(wanted - facing, 2.0f * pi);
        const float target = std::abs(off) > pi * 0.5f ? kCommanderSpeed * 0.1f : kCommanderSpeed;
        speed = std::clamp(target, speed - kAcceleration * 0.1f, speed + kAcceleration * 0.1f);
      }
      x += std::sin(facing) * speed * 0.1f;
      z += std::cos(facing) * speed * 0.1f;
    }
    SSynthTransform t = At(x, z);
    t.qw = std::cos(facing * 0.5f);
    t.qy = std::sin(facing * 0.5f);
    return t;
  };
  const float fullStep = kCommanderSpeed * 0.1f;
  for (const bool told : {true, false}) {
    SRig rig;
    rig.lead = 4;
    rig.leadsReaction = true;
    rig.motion.maxSpeed = kCommanderSpeed;
    rig.motion.acceleration = kAcceleration;
    rig.motion.brake = 0.0f;
    rig.motion.turnRateDegrees = 90.0f;
    rig.place = PausedBetween(inGameTime, kPaused, kResumed);
    if (told) {
      rig.ticks = TicksOutside(kPaused, kResumed);
    }
    (void)Travel(rig, 3, kClick);
    COwnUnitPredictor::SSentCommand command;
    command.move = true;
    command.ids = {kTank};
    command.x = -1000.0f;
    command.expectedBeat = kClick + 2;
    rig.predictor.OnCommandSent(command);
    const std::int32_t goesOn = kResumed + rig.latency;
    (void)Travel(rig, kClick, goesOn, [&](const std::int32_t now) {
      if (now == kClick + 2) {
        rig.predictor.OnCommandAnswered(kClick + 2);
      }
    });
    const std::size_t first = rig.shown.size(); // the tick the first view with game time comes
    float largestStep = 0.0f;
    for (std::int32_t now = goesOn; now < goesOn + 40; ++now) {
      rig.Tick(now);
      largestStep = std::max(largestStep, Gap(rig.shown[rig.shown.size() - 2], rig.shown.back()));
    }
    const auto stepAlongX = [&](const std::size_t tick) {
      return rig.shown[tick].px - rig.shown[tick - 1u].px;
    };
    if (!told) {
      EXPECT_GT(stepAlongX(first + 2u), fullStep * 0.9f) << "the run not told of the pause braked too";
      continue;
    }
    // The server's data runs straight on until the view of beat kResumed + kReaction: the shown unit brakes before.
    for (std::size_t tick = first + 1u; tick <= first + 3u; ++tick) {
      EXPECT_LT(stepAlongX(tick), fullStep * 0.9f) << "tick " << tick - first << " after the game went on";
    }
    EXPECT_LE(largestStep, fullStep * 1.5f);
    EXPECT_EQ(rig.predictor.Stats().snaps, 0u);
    EXPECT_EQ(rig.predictor.ReactionBeats(), kReaction);
    const std::int32_t lastNow = goesOn + 39;
    const std::int32_t led = lastNow - rig.latency - rig.depth + rig.lead + rig.predictor.ReactionBeats();
    EXPECT_NEAR(rig.shown.back().px, rig.place(led).px, 0.05f);
  }
}

// The game stops and goes on every few beats for a long time (two beats in five without game time, 150 pauses): a led
// unit never goes back, holds through each one, and ends where the server has it at the led beat. Only the last pauses
// are kept apart; the ones before them are counted.
TEST(
  OwnUnitPredictor,
  ManyShortPausesNeverMoveALedUnitBack
)
{
  constexpr std::int32_t kFrom = 20;
  constexpr std::int32_t kEnd = 770;
  const auto ticks = [](const std::int32_t beat) {
    return beat < kFrom || (beat - kFrom) % 5 < 3;
  };
  const auto gameTime = [=](const std::int32_t beat) {
    std::int32_t time = 0;
    for (std::int32_t b = 1; b <= beat; ++b) {
      time += ticks(b) ? 1 : 0;
    }
    return time;
  };
  const auto moving = MovesFrom(0);
  SRig rig;
  rig.place = [=](const std::int32_t beat) {
    return moving(gameTime(beat));
  };
  rig.ticks = ticks;
  const STravel travel = Travel(rig, 3, kEnd);
  EXPECT_LE(travel.back, 1e-4f);
  EXPECT_LE(travel.largestStep, kSpeed * 0.1f * 1.5f + 1e-4f);
  const std::int32_t newest = kEnd - 1 - rig.latency;
  const std::int32_t led = newest - rig.depth + rig.lead;
  EXPECT_NEAR(travel.last, moving(gameTime(newest) + led - newest).px, 0.05f);
  EXPECT_GT(rig.predictor.Stats().heldUnticked, 250u);
  EXPECT_EQ(rig.predictor.Stats().snaps, 0u);
}

// Two views in three never come while the game is paused (beats 40 to 69), so the display ticks without a new view,
// as it does when one is late. The beats between two views without game time had none either, and the led unit holds
// as when every view comes on time. Counted as game time, each such tick drew the unit a step on.
TEST(
  OwnUnitPredictor,
  ViewsMissingInAPauseTakeNoGameTime
)
{
  constexpr std::int32_t kPaused = 40;
  constexpr std::int32_t kResumed = 70;
  SRig rig;
  rig.place = PausedBetween(MovesFrom(0), kPaused, kResumed);
  rig.ticks = TicksOutside(kPaused, kResumed);
  rig.lost = [](const std::int32_t beat) {
    return beat > kPaused && beat < kResumed - 1 && (beat - kPaused) % 3 != 0;
  };
  const STravel travel = Travel(rig, 3, 111);
  EXPECT_LE(travel.back, 1e-4f);
  EXPECT_LE(travel.largestStep, kSpeed * 0.1f * 1.5f + 1e-4f);
  EXPECT_FLOAT_EQ(
    rig.shown[static_cast<std::size_t>(kPaused + 5 - 3)].px, rig.shown[static_cast<std::size_t>(kResumed - 3)].px
  );
  EXPECT_NEAR(travel.last, rig.place(110 - rig.latency - rig.depth + rig.lead).px, 0.05f);
  EXPECT_EQ(rig.predictor.Stats().snaps, 0u);
}

namespace
{
  /**
   * A server whose unit goes along +x at `speed` and, from the beat after `stopBeat`, brakes at `brake` (units a
   * second, each second) to a stand: the place at a beat. As the sim does, it makes two braking steps in the first
   * beat and one a beat after; `rounded` gives the places as the wire does, in 64ths of a unit.
   */
  [[nodiscard]] std::function<SSynthTransform(std::int32_t)> BrakesFrom(
    const std::int32_t stopBeat,
    const float speed,
    const float brake,
    const bool rounded = false
  )
  {
    return [=](const std::int32_t beat) {
      float x = 0.0f;
      float now = speed;
      for (std::int32_t b = 1; b <= beat; ++b) {
        if (b > stopBeat) {
          now = std::max(now - brake * 0.1f, 0.0f);
        }
        x += now * 0.1f;
        if (b == stopBeat + 1) {
          now = std::max(now - brake * 0.1f, 0.0f);
          x += now * 0.1f;
        }
      }
      if (rounded) {
        x = std::round(x * 64.0f) / 64.0f;
      }
      SSynthTransform t = At(x, 0.0f);
      const float yaw = 3.14159265f * 0.5f; // facing +x
      t.qw = std::cos(yaw * 0.5f);
      t.qy = std::sin(yaw * 0.5f);
      return t;
    };
  }
} // namespace

// A unit that takes two seconds to brake (longer than the stop's prediction lasts) is stopped: it slows from the click
// on at its brake, never goes back, and comes to rest where the server rests it.
TEST(
  OwnUnitPredictor,
  AStopBrakesASlowBrakingUnitAsTheServerDoes
)
{
  constexpr float kBrake = 1.5f; // 3 units a second down to none in 20 beats
  const auto server = BrakesFrom(kStopApplied, kSpeed, kBrake);
  const float rest = server(kStopApplied + 60).px;
  const auto run = [&](const bool predicted) {
    SRig rig;
    rig.motion.brake = kBrake;
    rig.place = server;
    (void)Travel(rig, 3, kStopClick);
    COwnUnitPredictor::SSentCommand command;
    command.stop = predicted;
    command.ids = {kTank};
    command.expectedBeat = kStopApplied;
    rig.predictor.OnCommandSent(command);
    const STravel travel = Travel(rig, kStopClick, kStopClick + 60, [&](const std::int32_t now) {
      if (now == kStopClick + 4) {
        rig.predictor.OnCommandAnswered(kStopApplied);
      }
    });
    EXPECT_EQ(rig.predictor.Stats().snaps, 0u);
    return travel;
  };
  const STravel predicted = run(true);
  const STravel carried = run(false);
  EXPECT_LE(predicted.most, rest + 0.05f);
  EXPECT_LE(predicted.back, 0.05f);
  EXPECT_NEAR(predicted.last, rest, 0.05f);
  EXPECT_LE(predicted.largestStep, kSpeed * 0.1f + 1e-4f);
  // Not predicted, a unit that brakes this slowly isn't drawn past its rest either (the data's braking is carried
  // on): it only starts to slow a round trip later.
  EXPECT_LE(carried.most, rest + 0.05f);
}

// The same with the places rounded as the wire rounds them, at a speed whose steps don't fall on the wire's grid: the
// first view after the stop holds a step nearly twice the full one, and one step is known only roughly. The unit still
// slows from the click on, is drawn no step longer than before the click (the rounding alone varies those), and rests
// where the server rests it.
TEST(
  OwnUnitPredictor,
  AStopOnRoundedPlacesBrakesWithoutAJump
)
{
  constexpr float kPace = 1.7f;
  constexpr float kBrake = 1.7f; // ten beats from full speed
  const auto server = BrakesFrom(kStopApplied, kPace, kBrake, true);
  const float rest = server(kStopApplied + 60).px;
  SRig rig;
  rig.motion.maxSpeed = kPace;
  rig.motion.acceleration = kPace;
  rig.motion.brake = kBrake;
  rig.place = server;
  (void)Travel(rig, 3, 20);
  const STravel going = Travel(rig, 20, kStopClick);
  COwnUnitPredictor::SSentCommand command;
  command.stop = true;
  command.ids = {kTank};
  command.expectedBeat = kStopApplied;
  rig.predictor.OnCommandSent(command);
  const STravel travel = Travel(rig, kStopClick, kStopClick + 60, [&](const std::int32_t now) {
    if (now == kStopClick + 4) {
      rig.predictor.OnCommandAnswered(kStopApplied);
    }
  });
  RecordProperty("most", std::to_string(travel.most - rest));
  RecordProperty("back", std::to_string(travel.back));
  RecordProperty("largestStep", std::to_string(travel.largestStep));
  RecordProperty("largestStepGoing", std::to_string(going.largestStep));
  EXPECT_LE(travel.most, rest + 0.05f);
  EXPECT_LE(travel.back, 0.05f);
  EXPECT_LE(travel.largestStep, going.largestStep + 1e-4f);
  EXPECT_LT(going.largestStep, kPace * 0.1f * 1.5f);
  EXPECT_NEAR(travel.last, rest, 0.02f);
  EXPECT_EQ(rig.predictor.Stats().snaps, 0u);
}

namespace
{
  /**
   * As `BrakesFrom`, for a unit with another in its way when the Stop comes: the server brakes it twice as hard, one
   * step a beat from the first on. Places rounded as the wire rounds them.
   */
  [[nodiscard]] std::function<SSynthTransform(std::int32_t)> BrakesHardFrom(
    const std::int32_t stopBeat,
    const float speed,
    const float brake
  )
  {
    return [=](const std::int32_t beat) {
      float x = 0.0f;
      float now = speed;
      for (std::int32_t b = 1; b <= beat; ++b) {
        if (b > stopBeat) {
          now = std::max(now - 2.0f * brake * 0.1f, 0.0f);
        }
        x += now * 0.1f;
      }
      x = std::round(x * 64.0f) / 64.0f;
      SSynthTransform t = At(x, 0.0f);
      const float yaw = 3.14159265f * 0.5f; // facing +x
      t.qw = std::cos(yaw * 0.5f);
      t.qy = std::sin(yaw * 0.5f);
      return t;
    };
  }
} // namespace

// A unit of a group with another in its way is braked twice as hard by the server and rests in half the way. The client
// can't know before the first view after the Stop; from that view on it brakes the unit as hard, so the unit is drawn
// at its rest within a few ticks instead of half its braking way past it and sliding back. A unit braked the usual way
// at the same pace is still drawn to its own rest without a step back.
TEST(
  OwnUnitPredictor,
  AStopTheServerBrakesHardIsFollowedFromItsFirstView
)
{
  constexpr float kPace = 3.4f;
  constexpr float kBrake = 3.5f; // the usual stop: about ten beats from full speed
  struct SResult
  {
    STravel travel;
    float rest = 0.0f;
    float settled = 0.0f; // the furthest from the rest from five ticks after the first view of the stop on
  };
  const auto run = [&](const bool hard) {
    const auto server =
      hard ? BrakesHardFrom(kStopApplied, kPace, kBrake) : BrakesFrom(kStopApplied, kPace, kBrake, true);
    SResult result;
    result.rest = server(kStopApplied + 60).px;
    SRig rig;
    rig.motion.maxSpeed = kPace;
    rig.motion.acceleration = kPace;
    rig.motion.brake = kBrake;
    rig.place = server;
    (void)Travel(rig, 3, kStopClick);
    COwnUnitPredictor::SSentCommand command;
    command.stop = true;
    command.ids = {kTank};
    command.expectedBeat = kStopApplied;
    rig.predictor.OnCommandSent(command);
    // The view of the first beat after the Stop comes at wall beat kStopApplied + 1 + the rig's latency (2).
    constexpr std::int32_t kFirstView = kStopApplied + 3;
    result.travel = Travel(rig, kStopClick, kStopClick + 60, [&](const std::int32_t now) {
      if (now == kStopClick + 4) {
        rig.predictor.OnCommandAnswered(kStopApplied);
      }
    });
    for (std::size_t tick = rig.shown.size() - 60u + (kFirstView - kStopClick) + 5u; tick < rig.shown.size(); ++tick) {
      result.settled = std::max(result.settled, std::abs(rig.shown[tick].px - result.rest));
    }
    EXPECT_EQ(rig.predictor.Stats().snaps, 0u);
    return result;
  };
  const SResult hard = run(true);
  const SResult usual = run(false);
  RecordProperty("hardMost", std::to_string(hard.travel.most - hard.rest));
  RecordProperty("hardBack", std::to_string(hard.travel.back));
  RecordProperty("hardSettled", std::to_string(hard.settled));
  RecordProperty("usualMost", std::to_string(usual.travel.most - usual.rest));
  RecordProperty("usualBack", std::to_string(usual.travel.back));
  // The two rests are most of a unit's length apart.
  EXPECT_GT(usual.rest - hard.rest, 0.7f);
  // Braked hard: drawn on only as far as the usual braking took it before the first view, then at its rest.
  EXPECT_NEAR(hard.travel.last, hard.rest, 0.02f);
  EXPECT_LE(hard.travel.most - hard.rest, 0.55f);
  EXPECT_LE(hard.settled, 0.1f);
  // Braked the usual way: as before.
  EXPECT_NEAR(usual.travel.last, usual.rest, 0.02f);
  EXPECT_LE(usual.travel.most, usual.rest + 0.05f);
  EXPECT_LE(usual.travel.back, 0.05f);
}

// A move and, four beats later, a stop, before the server's view of either: the unit sets off and then brakes, and ends
// where the server rests it. The stop is the newer order from its beat on, answered or not.
TEST(
  OwnUnitPredictor,
  AStopRightAfterAMoveWins
)
{
  constexpr std::int32_t kMoveClick = 20;
  constexpr std::int32_t kMoveApplied = 22;
  constexpr std::int32_t kStopSent = 24;
  constexpr std::int32_t kStopIn = 26;
  // The server: off along +x from the beat after the move, to a stand in the beat after the stop.
  const auto moving = MovesFrom(kMoveApplied);
  SRig rig;
  rig.place = [=](const std::int32_t beat) {
    return moving(std::min(beat, kStopIn));
  };
  const float rest = rig.place(kStopIn).px;
  (void)Travel(rig, 3, kMoveClick);
  COwnUnitPredictor::SSentCommand move;
  move.move = true;
  move.ids = {kTank};
  move.x = 100.0f;
  move.expectedBeat = kMoveApplied;
  rig.predictor.OnCommandSent(move);
  (void)Travel(rig, kMoveClick, kStopSent);
  COwnUnitPredictor::SSentCommand stop;
  stop.stop = true;
  stop.ids = {kTank};
  stop.expectedBeat = kStopIn;
  rig.predictor.OnCommandSent(stop);
  const STravel travel = Travel(rig, kStopSent, kStopSent + 50, [&](const std::int32_t now) {
    if (now == kMoveClick + 4) {
      rig.predictor.OnCommandAnswered(kMoveApplied);
    }
    if (now == kStopSent + 4) {
      rig.predictor.OnCommandAnswered(kStopIn);
    }
  });
  EXPECT_GT(travel.most, 0.3f) << "it never set off";
  EXPECT_LE(travel.most, rest + 0.35f); // at most a beat's travel past the server's place
  EXPECT_NEAR(travel.last, rest, 0.05f);
  EXPECT_EQ(rig.predictor.Stats().answerOrderLost, 0u);
  EXPECT_EQ(rig.predictor.Stats().snaps, 0u);
}

namespace
{
  /**
   * As `BrakesFrom`, and from the beat after `goBeat` the unit speeds up again at `gain` (units a second, each second)
   * to `speed`: the server took another order for it.
   */
  [[nodiscard]] std::function<SSynthTransform(std::int32_t)> BrakesThenGoesOn(
    const std::int32_t stopBeat,
    const std::int32_t goBeat,
    const float speed,
    const float brake,
    const float gain
  )
  {
    return [=](const std::int32_t beat) {
      float x = 0.0f;
      float now = speed;
      for (std::int32_t b = 1; b <= beat; ++b) {
        if (b > goBeat) {
          now = std::min(now + gain * 0.1f, speed);
        } else if (b > stopBeat) {
          now = std::max(now - brake * 0.1f, 0.0f);
        }
        x += now * 0.1f;
        if (b == stopBeat + 1 && b <= goBeat) {
          now = std::max(now - brake * 0.1f, 0.0f);
          x += now * 0.1f;
        }
      }
      SSynthTransform t = At(x, 0.0f);
      const float yaw = 3.14159265f * 0.5f; // facing +x
      t.qw = std::cos(yaw * 0.5f);
      t.qy = std::sin(yaw * 0.5f);
      return t;
    };
  }
} // namespace

// A Stop, and four beats later the server moves the unit on with an order the client doesn't predict (an attack, a
// patrol). The unit brakes slowly, so its Stop would stand for 22 beats: held that long, the unit was shown at the
// data's place, four beats' travel behind where it is led. The data speeding up ends the Stop, and the unit is led
// again within a second.
TEST(
  OwnUnitPredictor,
  AnOrderTheClientDoesNotPredictEndsAStop
)
{
  constexpr float kBrake = 1.5f;
  constexpr std::int32_t kGoesOn = kStopApplied + 4;
  constexpr std::int32_t kSeen = kGoesOn + 12; // the wall beat the unit is looked at
  SRig rig;
  rig.motion.brake = kBrake;
  rig.place = BrakesThenGoesOn(kStopApplied, kGoesOn, kSpeed, kBrake, 3.0f);
  (void)Travel(rig, 3, kStopClick);
  COwnUnitPredictor::SSentCommand command;
  command.stop = true;
  command.ids = {kTank};
  command.expectedBeat = kStopApplied;
  rig.predictor.OnCommandSent(command);
  const STravel travel = Travel(rig, kStopClick, kSeen + 1, [&](const std::int32_t now) {
    if (now == kStopClick + 4) {
      rig.predictor.OnCommandAnswered(kStopApplied);
    }
  });
  const float led = rig.place(kSeen - rig.latency - rig.depth + rig.lead).px;
  RecordProperty("behind", std::to_string(led - travel.last));
  EXPECT_NEAR(travel.last, led, 0.1f);
  EXPECT_LE(travel.back, 0.05f);
  EXPECT_EQ(rig.predictor.Stats().snaps, 0u);
}

namespace
{
  /** What a run showed of a unit the server turned off its way: the gaps to the server's place at the beat shown. */
  struct SOffGoal
  {
    float largestGap = 0.0f;
    float laterGap = 0.0f; // 1.4 seconds after the turn
    float lastGap = 0.0f;
    std::uint32_t snaps = 0;
  };

  /**
   * A unit going along +x from beat 22 that the server turns to +z at beat 52, for an order the client doesn't
   * predict. With `withGoal` the client's own move along +x is still the unit's order as far as it knows; with
   * `replaced` the client is told of the order that turns it (one that replaces the unit's orders).
   */
  [[nodiscard]] SOffGoal TurnedOffItsGoal(
    const bool withGoal,
    const bool replaced = false
  )
  {
    constexpr std::int32_t kClick = 20;
    constexpr std::int32_t kApplied = 22;
    constexpr std::int32_t kTurned = 52;
    SRig rig;
    rig.place = [=](const std::int32_t beat) {
      const float step = kSpeed * 0.1f;
      const float x = step * static_cast<float>(std::clamp(beat - kApplied, 0, kTurned - kApplied));
      const float z = step * static_cast<float>(std::max(beat - kTurned, 0));
      SSynthTransform t = At(x, z);
      const float yaw = beat > kTurned ? 0.0f : 3.14159265f * 0.5f; // facing +z, before that +x
      t.qw = std::cos(yaw * 0.5f);
      t.qy = std::sin(yaw * 0.5f);
      return t;
    };
    for (std::int32_t now = 3; now < kClick; ++now) {
      rig.Tick(now);
    }
    if (withGoal) {
      COwnUnitPredictor::SSentCommand command;
      command.move = true;
      command.ids = {kTank};
      command.x = 200.0f;
      command.expectedBeat = kApplied;
      rig.predictor.OnCommandSent(command);
    }
    SOffGoal out;
    for (std::int32_t now = kClick; now < kTurned + 34; ++now) {
      if (withGoal && now == kClick + 2) {
        rig.predictor.OnCommandAnswered(kApplied);
      }
      if (replaced && now == kTurned - 4) {
        COwnUnitPredictor::SSentCommand command;
        command.other = true;
        command.ids = {kTank};
        command.expectedBeat = kTurned - 2;
        rig.predictor.OnCommandSent(command);
      }
      if (replaced && now == kTurned - 2) {
        rig.predictor.OnCommandAnswered(kTurned - 2);
      }
      rig.Tick(now);
      if (now >= kTurned) {
        out.lastGap = Gap(rig.shown.back(), rig.place(now - rig.latency - rig.depth + rig.lead));
        out.largestGap = std::max(out.largestGap, out.lastGap);
        out.laterGap = now == kTurned + 14 ? out.lastGap : out.laterGap;
      }
    }
    out.snaps = rig.predictor.Stats().snaps;
    return out;
  }
} // namespace

// A move, and three seconds later the server turns the unit off its way for an order the client doesn't predict (an
// attack, a build). The move is still the client's newest order, but the unit isn't steered at its point any more: it
// runs on for its lead, as a unit with no order of the client's does, and is on the server's place again 1.4 seconds
// after the turn.
TEST(
  OwnUnitPredictor,
  AnOrderTheClientDoesNotPredictTakesAMovingUnitOffItsGoal
)
{
  const SOffGoal moving = TurnedOffItsGoal(true);
  const SOffGoal carried = TurnedOffItsGoal(false);
  RecordProperty("largestGap", std::to_string(moving.largestGap));
  RecordProperty("largestGapCarried", std::to_string(carried.largestGap));
  RecordProperty("laterGap", std::to_string(moving.laterGap));
  RecordProperty("lastGap", std::to_string(moving.lastGap));
  // The lead's four beats past the newest view along the old way, and across to where the server has it by then.
  EXPECT_NEAR(carried.largestGap, 4.0f * kSpeed * 0.1f * std::sqrt(2.0f), 0.01f);
  EXPECT_LE(moving.largestGap, carried.largestGap * 1.1f);
  EXPECT_LE(moving.laterGap, 0.1f);
  EXPECT_LE(moving.lastGap, 0.01f);
  EXPECT_EQ(moving.snaps, carried.snaps);
}

// A Stop and, two beats later, a move on along the way, before the server's view of either: the move is the newer
// order from its beat on, and the unit ends where the server has it, never drawn back.
TEST(
  OwnUnitPredictor,
  AMoveRightAfterAStopWins
)
{
  constexpr float kBrake = 1.5f;
  constexpr std::int32_t kMoveSent = kStopClick + 2;
  constexpr std::int32_t kMoveApplied = kStopApplied + 2;
  SRig rig;
  rig.motion.brake = kBrake;
  rig.motion.acceleration = 3.0f;
  // The server acts on the move `ReactionBeats` after it goes in, as the prediction expects.
  const std::int32_t goesOn = kMoveApplied + rig.predictor.ReactionBeats() - 1;
  rig.place = BrakesThenGoesOn(kStopApplied, goesOn, kSpeed, kBrake, 3.0f);
  (void)Travel(rig, 3, kStopClick);
  COwnUnitPredictor::SSentCommand stop;
  stop.stop = true;
  stop.ids = {kTank};
  stop.expectedBeat = kStopApplied;
  rig.predictor.OnCommandSent(stop);
  (void)Travel(rig, kStopClick, kMoveSent);
  COwnUnitPredictor::SSentCommand move;
  move.move = true;
  move.ids = {kTank};
  move.x = 200.0f;
  move.expectedBeat = kMoveApplied;
  rig.predictor.OnCommandSent(move);
  constexpr std::int32_t kSeen = kMoveSent + 30;
  const STravel travel = Travel(rig, kMoveSent, kSeen + 1, [&](const std::int32_t now) {
    if (now == kStopClick + 4) {
      rig.predictor.OnCommandAnswered(kStopApplied);
    }
    if (now == kMoveSent + 4) {
      rig.predictor.OnCommandAnswered(kMoveApplied);
    }
  });
  const float led = rig.place(kSeen - rig.latency - rig.depth + rig.lead).px;
  RecordProperty("behind", std::to_string(led - travel.last));
  EXPECT_NEAR(travel.last, led, 0.1f);
  EXPECT_LE(travel.back, 0.05f);
  EXPECT_LE(travel.largestStep, kSpeed * 0.1f * 1.5f);
  EXPECT_EQ(rig.predictor.Stats().answerOrderLost, 0u);
  EXPECT_EQ(rig.predictor.Stats().snaps, 0u);
}

// A stop given while the game is paused (beats 20 to 59) to a unit going at full speed: the unit holds through the
// pause and brakes on the tick the game goes on, where the server rests it.
TEST(
  OwnUnitPredictor,
  AStopGivenInAPauseHaltsTheUnitWhenTheGameGoesOn
)
{
  constexpr std::int32_t kPaused = 20;
  constexpr std::int32_t kResumed = 60;
  constexpr std::int32_t kClick = 40;
  const auto moving = MovesFrom(0);
  // In game time the stop goes in with the first beat that ticks again (beat 20 of game time): at rest from there.
  const auto inGameTime = [=](const std::int32_t beat) {
    return moving(std::min(beat, kPaused));
  };
  SRig rig;
  rig.place = PausedBetween(inGameTime, kPaused, kResumed);
  rig.ticks = TicksOutside(kPaused, kResumed);
  const float rest = inGameTime(kPaused).px;
  (void)Travel(rig, 3, kClick);
  const float held = rig.shown.back().px;
  COwnUnitPredictor::SSentCommand command;
  command.stop = true;
  command.ids = {kTank};
  command.expectedBeat = kClick + 2;
  rig.predictor.OnCommandSent(command);
  const STravel travel = Travel(rig, kClick, kResumed + 40, [&](const std::int32_t now) {
    if (now == kClick + 2) {
      rig.predictor.OnCommandAnswered(kClick + 2);
    }
  });
  // It was drawn ahead of the server when the game paused, and the server rests it a step on from its own place: the
  // shown unit goes no further than it stood, and eases back to the server's place (the lead it can't keep).
  EXPECT_LE(travel.most, held + 1e-4f);
  EXPECT_NEAR(travel.last, rest, 0.05f);
  EXPECT_EQ(rig.predictor.Stats().snaps, 0u);
}

// The lead own units are shown with is the lower median of the last answers' leads. A single answer a stalled link
// held back (65 beats) set the lead by itself, as the first answer of a game, and as one of the first two.
TEST(
  OwnUnitPredictor,
  OneLateAnswerDoesNotSetTheLead
)
{
  const auto lead = [](const std::vector<std::int32_t>& leads) {
    return COwnUnitPredictor::LeadFromAnswers(leads);
  };
  EXPECT_EQ(lead({}), 3); // the first guess
  EXPECT_EQ(lead({65}), 3);
  EXPECT_EQ(lead({65, 65, 65}), 3); // every order given into the stall comes back so
  EXPECT_EQ(lead({2, 65}), 2);
  EXPECT_EQ(lead({65, 2}), 2);
  EXPECT_EQ(lead({2, 65, 65}), 2);
  EXPECT_EQ(lead({2, 2, 65, 65, 65}), 2);
  EXPECT_EQ(lead({2, 2}), 2);
  EXPECT_EQ(lead({6}), 3);
  EXPECT_EQ(lead({6, 6}), 6); // a slow link shows from its second answer
  EXPECT_EQ(lead({2, 65, 2}), 2);
  EXPECT_EQ(lead({2, 2, 65, 65}), 2);
  EXPECT_EQ(lead({6, 4, 6, 4}), 4); // the lower of the middle two
  EXPECT_EQ(lead({5, 4, 6, 5, 5}), 5);
  EXPECT_EQ(lead({20, 20, 20}), 20); // two seconds is still a link
  EXPECT_EQ(lead({0, 0, 0}), 1);     // never less than a beat
}

// An order added to the queue (shift) right after a move: the views still show the unit's queue empty, but the unit
// has the move to do first, so the queued order changes nothing on screen. Given to a unit with no order of this
// client's, it starts at the click as a move does.
TEST(
  OwnUnitPredictor,
  AQueuedOrderWaitsBehindAnOrderJustGiven
)
{
  constexpr std::int32_t kClick = 20;
  constexpr std::int32_t kApplied = 22;
  constexpr std::int32_t kStart = kApplied + 2;
  const auto run = [&](const bool afterMove) {
    SRig rig;
    rig.place = [=](const std::int32_t beat) {
      // The server's unit walks to the move's point (+x) when there is one, else to the queued order's (-x).
      const float gone = kSpeed * 0.1f * static_cast<float>(std::clamp(beat - kStart, 0, 40));
      return At(afterMove ? gone : -gone, 0.0f);
    };
    (void)Travel(rig, 3, kClick);
    COwnUnitPredictor::SSentCommand command;
    command.move = true;
    command.ids = {kTank};
    command.expectedBeat = kApplied;
    if (afterMove) {
      command.x = 12.0f;
      rig.predictor.OnCommandSent(command);
    }
    command.x = -12.0f;
    command.queued = true;
    rig.predictor.OnCommandSent(command);
    float least = 0.0f;
    float most = 0.0f;
    for (std::int32_t now = kClick; now < kStart + 20; ++now) {
      if (now == kClick + 2) {
        rig.predictor.OnCommandAnswered(kApplied);
        if (afterMove) {
          rig.predictor.OnCommandAnswered(kApplied);
        }
      }
      rig.Tick(now);
      least = std::min(least, rig.shown.back().px);
      most = std::max(most, rig.shown.back().px);
    }
    EXPECT_EQ(rig.predictor.Stats().answerOrderLost, 0u);
    EXPECT_EQ(rig.predictor.Stats().snaps, 0u);
    return std::pair{least, most};
  };
  const auto [backBehind, onBehind] = run(true);
  RecordProperty("backBehind", std::to_string(backBehind));
  EXPECT_GE(backBehind, -0.01f); // never towards the queued order's point
  EXPECT_GT(onBehind, 3.0f);     // on its way to the move's
  const auto [onAlone, backAlone] = run(false);
  EXPECT_LT(onAlone, -3.0f);
  EXPECT_LE(backAlone, 0.01f);
}

// A unit's multipliers scale its blueprint's motion as the sim's steering does: the speed, the acceleration with the
// brake, the turn rate. One the view never gave (0) leaves the blueprint's value.
TEST(
  OwnUnitPredictor,
  AUnitsMultipliersScaleItsMotion
)
{
  SPredictMotion motion = Tank();
  motion.acceleration = 4.0f;
  motion.brake = 6.0f;
  motion.turnRateDegrees = 90.0f;
  const SPredictMotion scaled = scfa::remote::client::ScaleMotion(motion, {1.5f, 0.5f, 2.0f});
  EXPECT_FLOAT_EQ(scaled.maxSpeed, kSpeed * 1.5f);
  EXPECT_FLOAT_EQ(scaled.acceleration, 2.0f);
  EXPECT_FLOAT_EQ(scaled.brake, 3.0f);
  EXPECT_FLOAT_EQ(scaled.turnRateDegrees, 180.0f);
  EXPECT_TRUE(scaled.leads);
  EXPECT_EQ(scfa::remote::client::ScaleMotion(motion, {0.0f, 0.0f, 0.0f}), motion);
  EXPECT_EQ(scfa::remote::client::ScaleMotion(motion, {}), motion);
}

// A unit slowed to half its blueprint's speed (a buff): led by the blueprint's speed, it was shown running ahead of
// where the server has it after a click and drawn back. With its multiplier the prediction goes at the server's pace.
TEST(
  OwnUnitPredictor,
  ASlowedUnitIsLedAtItsOwnSpeed
)
{
  constexpr std::int32_t kClick = 20;
  constexpr std::int32_t kApplied = 22;
  const auto run = [&](const bool scaled) {
    SRig rig;
    rig.motion = scaled ? scfa::remote::client::ScaleMotion(Tank(), {0.5f, 1.0f, 1.0f}) : Tank();
    rig.place = MovesFrom(kApplied + 2, kSpeed * 0.5f); // the sim's reaction: two beats
    (void)Travel(rig, 3, kClick);
    COwnUnitPredictor::SSentCommand command;
    command.move = true;
    command.ids = {kTank};
    command.x = 200.0f;
    command.expectedBeat = kApplied;
    rig.predictor.OnCommandSent(command);
    return Travel(rig, kClick, kClick + 40, [&](const std::int32_t now) {
      if (now == kClick + 2) {
        rig.predictor.OnCommandAnswered(kApplied);
      }
    });
  };
  const STravel plain = run(false);
  const STravel scaled = run(true);
  RecordProperty("backPlain", std::to_string(plain.back));
  RecordProperty("backScaled", std::to_string(scaled.back));
  EXPECT_GT(plain.back, 0.05f); // drawn back: it got going at twice the unit's pace
  EXPECT_LE(scaled.back, 0.01f);
  EXPECT_LE(scaled.largestStep, kSpeed * 0.5f * 0.1f * 1.6f);
}

namespace
{
  /**
   * A unit at rest at (0, 0) given an order at wall beat 20 that goes in at beat 22; the server starts it along +x two
   * beats later (when `moves`) and rests it at `restX`.
   */
  struct SApproach
  {
    float early = 0.0f; // how far it was shown gone five ticks after the click (the data shows nothing before nine)
    float most = 0.0f;
    float last = 0.0f;
    float back = 0.0f;
    std::uint32_t snaps = 0;
    std::uint64_t approaches = 0;
  };

  [[nodiscard]] SApproach Approach(
    const float targetX,
    const float reach,
    const bool moves,
    const float restX
  )
  {
    constexpr std::int32_t kClick = 20;
    constexpr std::int32_t kApplied = 22;
    SRig rig;
    rig.motion.acceleration = 3.0f;
    rig.motion.brake = 3.0f;
    rig.place = [=](const std::int32_t beat) {
      if (!moves) {
        return At(0.0f, 0.0f);
      }
      // Gets going at 3 a second each second, rests at `restX` braking the same way.
      float x = 0.0f;
      float speed = 0.0f;
      for (std::int32_t b = kApplied + 3; b <= beat; ++b) {
        const float left = restX - x;
        const float wanted = std::min(kSpeed, std::sqrt(std::max(2.0f * 3.0f * left, 0.0f)));
        speed = std::clamp(wanted, speed - 0.3f, speed + 0.3f);
        x = std::min(x + speed * 0.1f, restX);
      }
      SSynthTransform t = At(x, 0.0f);
      const float yaw = 3.14159265f * 0.5f;
      t.qw = std::cos(yaw * 0.5f);
      t.qy = std::sin(yaw * 0.5f);
      return x > 0.0f ? t : At(0.0f, 0.0f);
    };
    (void)Travel(rig, 3, kClick);
    COwnUnitPredictor::SSentCommand command;
    command.approach = true;
    command.ids = {kTank};
    command.reach = {reach};
    command.x = targetX;
    command.expectedBeat = kApplied;
    rig.predictor.OnCommandSent(command);
    SApproach out;
    const STravel travel = Travel(rig, kClick, kClick + 160, [&](const std::int32_t now) {
      if (now == kClick + 2) {
        rig.predictor.OnCommandAnswered(kApplied);
      }
      if (now == kClick + 6) {
        out.early = rig.shown.back().px;
      }
    });
    out.most = travel.most;
    out.last = travel.last;
    out.back = travel.back;
    out.snaps = static_cast<std::uint32_t>(rig.predictor.Stats().snaps);
    out.approaches = rig.predictor.Stats().approachCommands;
    return out;
  }
} // namespace

// An attack on something 30 units away with a weapon that reaches 10: the unit is shown getting going towards it right
// after the click, as for a move, and rests where the server rests it (18, its own place in range). Where that is
// the client learns from the data alone, so it is shown up to two steps past it while the server's unit brakes.
TEST(
  OwnUnitPredictor,
  AnOrderTowardsATargetStartsAtTheClick
)
{
  const SApproach attack = Approach(30.0f, 10.0f, true, 18.0f);
  RecordProperty("early", std::to_string(attack.early));
  RecordProperty("most", std::to_string(attack.most));
  EXPECT_EQ(attack.approaches, 1u);
  EXPECT_GT(attack.early, 0.05f); // on its way before the data shows anything
  EXPECT_NEAR(attack.last, 18.0f, 0.02f);
  EXPECT_LE(attack.most, 18.0f + 0.6f);
  EXPECT_LE(attack.back, 0.6f);
  EXPECT_EQ(attack.snaps, 0u);
}

// The same order with the target in reach already (8 away, a reach of 10): the unit has no need to move, and none is
// predicted.
TEST(
  OwnUnitPredictor,
  AnOrderTowardsATargetInReachMovesNothing
)
{
  const SApproach inReach = Approach(8.0f, 10.0f, false, 0.0f);
  EXPECT_EQ(inReach.approaches, 1u);
  EXPECT_FLOAT_EQ(inReach.most, 0.0f);
  EXPECT_FLOAT_EQ(inReach.last, 0.0f);
  EXPECT_EQ(inReach.snaps, 0u);
}

// An order towards a target that the server's unit never acts on (it can't get there, another weapon reaches): the
// start shown is taken back once an order's usual time to show has passed, well before a move's grace of a second,
// and the unit ends where the server has it.
TEST(
  OwnUnitPredictor,
  AnOrderTowardsATargetTheServerDoesNotActOnIsTakenBack
)
{
  const SApproach stays = Approach(30.0f, 10.0f, false, 0.0f);
  RecordProperty("most", std::to_string(stays.most));
  EXPECT_GT(stays.most, 0.05f);
  // Getting going at 3 a second each second for the answer's two beats, the reaction's two, the grace's three and
  // the lead's six: under 2.6 units; a move's grace would show it 4.5 units gone.
  EXPECT_LE(stays.most, 2.6f);
  EXPECT_NEAR(stays.last, 0.0f, 0.01f);
  EXPECT_EQ(stays.snaps, 0u);
}

// A move, and three seconds on an order that replaces it and that the client doesn't predict (a transport's load, an
// upgrade), which turns the unit off its way. Told of the order, the client doesn't steer the unit at the old point
// any more from the beat the new order acts: it goes no further off the server's place than a unit with no order.
TEST(
  OwnUnitPredictor,
  AnOrderThatReplacesAMoveTakesTheUnitOffItsPoint
)
{
  const SOffGoal replaced = TurnedOffItsGoal(true, true);
  const SOffGoal carried = TurnedOffItsGoal(false);
  RecordProperty("largestGap", std::to_string(replaced.largestGap));
  RecordProperty("largestGapCarried", std::to_string(carried.largestGap));
  EXPECT_LE(replaced.largestGap, carried.largestGap + 0.01f);
  EXPECT_LE(replaced.laterGap, 0.1f);
  EXPECT_LE(replaced.lastGap, 0.01f);
  EXPECT_EQ(replaced.snaps, carried.snaps);
}

// A patrol's first leg: the unit goes to the point and turns back there without resting. It starts at the click as a
// move does, and at the point it follows the server's unit round instead of braking to a stand there.
TEST(
  OwnUnitPredictor,
  APatrolsFirstLegStartsAtTheClickAndTurnsWithTheServer
)
{
  constexpr std::int32_t kClick = 20;
  constexpr std::int32_t kApplied = 22;
  constexpr std::int32_t kStart = kApplied + 2;
  constexpr std::int32_t kLegBeats = 40; // 12 units at 0.3 a beat
  const auto run = [&](const bool guess) {
    SRig rig;
    rig.motion.brake = 1.5f; // brakes over two seconds: a unit resting at the point slows from 3 units out
    rig.place = [=](const std::int32_t beat) {
      const std::int32_t gone = std::max(beat - kStart, 0);
      const float out = kSpeed * 0.1f * static_cast<float>(std::min(gone, kLegBeats));
      const float home = kSpeed * 0.1f * static_cast<float>(std::max(gone - kLegBeats, 0));
      SSynthTransform t = At(out - home, 0.0f);
      const float yaw = gone > kLegBeats ? -3.14159265f * 0.5f : 3.14159265f * 0.5f;
      t.qw = std::cos(yaw * 0.5f);
      t.qy = std::sin(yaw * 0.5f);
      return gone > 0 ? t : At(0.0f, 0.0f);
    };
    (void)Travel(rig, 3, kClick);
    COwnUnitPredictor::SSentCommand command;
    command.move = true;
    command.guess = guess;
    command.ids = {kTank};
    command.x = 12.0f;
    command.expectedBeat = kApplied;
    rig.predictor.OnCommandSent(command);
    float early = 0.0f;
    float slowest = 1.0e9f; // the shortest step shown on the way out, once at full speed
    for (std::int32_t now = kClick; now < kStart + kLegBeats + 30; ++now) {
      if (now == kClick + 2) {
        rig.predictor.OnCommandAnswered(kApplied);
      }
      rig.Tick(now);
      const std::size_t n = rig.shown.size();
      if (now == kClick + 6) {
        early = rig.shown.back().px;
      }
      // The ticks that show the unit's last 3 units before the point.
      const std::int32_t led = now - rig.latency - rig.depth + rig.lead;
      if (led > kStart + kLegBeats - 10 && led <= kStart + kLegBeats) {
        slowest = std::min(slowest, rig.shown[n - 1u].px - rig.shown[n - 2u].px);
      }
    }
    return std::array<float, 3>{early, slowest, static_cast<float>(rig.predictor.Stats().snaps)};
  };
  const std::array<float, 3> patrol = run(true);
  const std::array<float, 3> move = run(false);
  RecordProperty("slowestPatrol", std::to_string(patrol[1]));
  RecordProperty("slowestMove", std::to_string(move[1]));
  EXPECT_GT(patrol[0], 0.05f);
  EXPECT_GE(patrol[1], kSpeed * 0.1f * 0.95f); // at the server's pace up to the point
  EXPECT_LT(move[1], kSpeed * 0.1f * 0.85f);   // a move brakes for it
  EXPECT_EQ(patrol[2], 0.0f);
}

namespace
{
  /** A gunship: an aircraft that isn't winged, in the air. */
  [[nodiscard]] SPredictMotion Gunship()
  {
    SPredictMotion motion;
    motion.maxSpeed = 13.5f;
    motion.airMove = 0.8f;
    motion.airDamping = 2.0f;
    motion.hover = true;
    motion.airborne = true;
    motion.leads = true;
    return motion;
  }

  /**
   * The server's gunship by the sim's hover rule: beat by beat from (0, 0), flown at `target(beat)` (none: as it
   * goes), places rounded to the wire's 1/64 unit.
   */
  [[nodiscard]] std::vector<SSynthTransform> HoverTrack(
    const std::int32_t beats,
    const std::function<std::optional<std::array<float, 2>>(std::int32_t, float, float)>& target,
    const float startSpeed = 0.0f
  )
  {
    const SPredictMotion motion = Gunship();
    std::vector<SSynthTransform> track;
    float x = 0.0f;
    float z = 0.0f;
    float vx = startSpeed;
    float vz = 0.0f;
    for (std::int32_t beat = 0; beat < beats; ++beat) {
      if (beat > 0) {
        const float ux = vx;
        const float uz = vz;
        if (const auto at = target(beat, x, z)) {
          const float dx = (*at)[0] - x;
          const float dz = (*at)[1] - z;
          const float distance = std::sqrt(dx * dx + dz * dz);
          const float wanted = std::min(distance, motion.maxSpeed);
          const float over = std::max(wanted, 1.0f);
          const float damping =
            motion.maxSpeed <= over ? motion.airMove : std::min(motion.maxSpeed / over, motion.airDamping);
          const float scale = distance > 1e-6f ? wanted / distance : 0.0f;
          vx += (dx * scale * motion.airMove - vx * damping) * 0.1f;
          vz += (dz * scale * motion.airMove - vz * damping) * 0.1f;
        }
        x += (ux + vx) * 0.05f;
        z += (uz + vz) * 0.05f;
      }
      SSynthTransform t = At(std::round(x * 64.0f) / 64.0f, std::round(z * 64.0f) / 64.0f);
      t.py = 10.0f;
      track.push_back(t);
    }
    return track;
  }

  struct SHoverRun
  {
    std::int32_t firstMove = -1; // the first wall beat the shown aircraft moved, after the click
    float mostOff = 0.0f;        // the shown place against the server's at the beat shown, at most
    float lastOff = 0.0f;
    float mostStep = 0.0f;   // the longest step shown a tick
    float mostBack = 0.0f;   // the longest step shown against the way it flies
    std::uint64_t led = 0;   // ticks it was shown ahead
    std::uint64_t drawn = 0; // ticks the predictor drew it at all (the rest are the data's)
    std::uint64_t snaps = 0;
  };

  /** Plays `track` to a client that clicks at wall beat `click` (`send`), ticking to `until`. */
  [[nodiscard]] SHoverRun PlayHover(
    const std::vector<SSynthTransform>& track,
    const SPredictMotion& motion,
    const std::int32_t click,
    const std::int32_t applied,
    const std::int32_t until,
    const std::function<void(COwnUnitPredictor&)>& send,
    const std::int32_t offFrom = 14,                             // the gap counts from this many ticks after the click
    const std::function<void(COwnUnitPredictor&)>& earlier = {}, // an order given at wall beat 6, answered for beat 8
    const bool leadAircraft = true                               // the switch `net_ClientPredictAir`
  )
  {
    SRig rig;
    rig.motion = motion;
    SPredictConfig config = rig.predictor.Config();
    config.leadAircraft = leadAircraft;
    rig.predictor.SetConfig(config);
    rig.dataWhenUnled = true;
    rig.place = [&track](const std::int32_t beat) {
      return track[static_cast<std::size_t>(
        std::clamp<std::int32_t>(beat, 0, static_cast<std::int32_t>(track.size()) - 1)
      )];
    };
    SHoverRun out;
    for (std::int32_t now = 3; now < until; ++now) {
      if (now == 6 && earlier) {
        earlier(rig.predictor);
      }
      if (now == 8 && earlier) {
        rig.predictor.OnCommandAnswered(8);
      }
      if (now == click && send) {
        send(rig.predictor);
      }
      if (now == click + 2 && send) {
        rig.predictor.OnCommandAnswered(applied);
      }
      const std::uint64_t ledBefore = rig.predictor.Stats().hoverLedDisplayed;
      rig.Tick(now);
      const std::size_t n = rig.shown.size();
      const bool ledNow = rig.predictor.Stats().hoverLedDisplayed > ledBefore;
      out.led += ledNow ? 1u : 0u;
      if (n >= 2u) {
        const float step = rig.shown[n - 1u].px - rig.shown[n - 2u].px;
        out.mostStep = std::max(out.mostStep, std::abs(step));
        out.mostBack = std::max(out.mostBack, -step);
        if (now >= click && out.firstMove < 0 && std::abs(step) > 0.01f) {
          out.firstMove = now;
        }
      }
      // Shown ahead, it stands for the beat its own lead reaches (a part of a beat while that grows or shrinks).
      if (ledNow && now >= click + offFrom) {
        const float own = rig.predictor.ShownLeadOf(kTank);
        const auto whole = static_cast<std::int32_t>(std::floor(own));
        SSynthTransform at = rig.place(now - rig.latency - rig.depth + whole);
        const SSynthTransform next = rig.place(now - rig.latency - rig.depth + whole + 1);
        at.px += (next.px - at.px) * (own - static_cast<float>(whole));
        at.pz += (next.pz - at.pz) * (own - static_cast<float>(whole));
        const float off = Gap(rig.shown.back(), at);
        out.mostOff = std::max(out.mostOff, off);
        out.lastOff = off;
      }
    }
    out.snaps = rig.predictor.Stats().snaps;
    out.drawn = rig.predictor.Stats().hoverDisplayed;
    EXPECT_EQ(rig.predictor.Stats().answerOrderLost, 0u);
    return out;
  }
} // namespace

// A gunship is flown by the sim's hover rule. Sent to a point from rest it starts as the data shows it (eight ticks
// after the click: the sim holds a starting aircraft back, so a start at the click would be drawn back), and once it
// is under way it is led and drawn where the server has it at the beat shown.
TEST(
  OwnUnitPredictor,
  AHoverAircraftStartsWithTheDataAndIsLedOnceUnderWay
)
{
  constexpr std::int32_t kClick = 20;
  constexpr std::int32_t kApplied = 22;
  const auto track = HoverTrack(140, [](const std::int32_t beat, float, float) {
    return beat >= kApplied + 2 ? std::optional<std::array<float, 2>>({60.0f, 0.0f}) : std::nullopt;
  });
  const auto send = [](COwnUnitPredictor& predictor) {
    COwnUnitPredictor::SSentCommand command;
    command.move = true;
    command.ids = {kTank};
    command.x = 60.0f;
    command.expectedBeat = kApplied;
    predictor.OnCommandSent(command);
  };
  const SHoverRun led = PlayHover(track, Gunship(), kClick, kApplied, 130, send, 0);
  RecordProperty("firstMove", std::to_string(led.firstMove));
  RecordProperty("mostOff", std::to_string(led.mostOff));
  EXPECT_EQ(led.firstMove, kClick + 8);
  EXPECT_LE(led.mostOff, 0.15f);
  EXPECT_LE(led.mostBack, 0.02f);
  EXPECT_GT(led.led, 40u);
  EXPECT_EQ(led.snaps, 0u);

  // On the ground it is shown with the data all the way.
  SPredictMotion landed = Gunship();
  landed.airborne = false;
  const SHoverRun waits = PlayHover(track, landed, kClick, kApplied, 130, send);
  EXPECT_EQ(waits.firstMove, kClick + 8);
  EXPECT_EQ(waits.led, 0u);
}

// The hover-aircraft branch of `LeadAt` must also decay the current display tick's correction over future beats.
TEST(
  OwnUnitPredictor,
  LeadAtDecaysHoverCorrectionForFutureBeat
)
{
  constexpr std::int32_t kClick = 20;
  constexpr std::int32_t kApplied = 22;
  const auto track = HoverTrack(80, [](const std::int32_t beat, float, float) {
    return beat >= kApplied + 2 ? std::optional<std::array<float, 2>>({60.0f, 0.0f}) : std::nullopt;
  });
  SRig rig;
  rig.motion = Gunship();
  rig.dataWhenUnled = true;
  rig.latency = 0;
  rig.depth = 2;
  rig.lead = 5;
  rig.place = [&track](const std::int32_t beat) {
    return track[static_cast<std::size_t>(
      std::clamp<std::int32_t>(beat, 0, static_cast<std::int32_t>(track.size()) - 1)
    )];
  };
  for (std::int32_t now = 3; now < 50; ++now) {
    while (rig.fed < now) {
      ++rig.fed;
      rig.predictor.OnServerTransform(rig.fed, kTank, rig.place(rig.fed), rig.motion);
      rig.predictor.EndServerBeat(rig.fed);
    }
    if (now == kClick) {
      COwnUnitPredictor::SSentCommand command;
      command.move = true;
      command.ids = {kTank};
      command.x = 60.0f;
      command.expectedBeat = kApplied;
      rig.predictor.OnCommandSent(command);
    }
    if (now == kApplied) {
      rig.predictor.OnCommandAnswered(kApplied);
    }
    rig.Tick(now);
  }
  ASSERT_GT(rig.predictor.ShownLeadOf(kTank), 0.0f);

  // Inject a sideways shift on the next server view so the hover aircraft carries a live correction offset.
  ++rig.fed;
  SSynthTransform shifted = rig.place(rig.fed);
  shifted.pz += 2.0f;
  rig.predictor.OnServerTransform(rig.fed, kTank, shifted, rig.motion);
  rig.predictor.EndServerBeat(rig.fed);
  rig.Tick(50);

  const std::int32_t ledNow = rig.predictor.LedBeat();
  SSynthTransform atNow;
  SSynthTransform rawNow;
  ASSERT_TRUE(rig.predictor.LeadAt(kTank, ledNow, atNow));
  ASSERT_TRUE(rig.predictor.RawAt(kTank, ledNow, rawNow));
  const std::int32_t ahead = 3;
  SSynthTransform atFuture;
  SSynthTransform rawFuture;
  ASSERT_TRUE(rig.predictor.LeadAt(kTank, ledNow + ahead, atFuture));
  ASSERT_TRUE(rig.predictor.RawAt(kTank, ledNow + ahead, rawFuture));
  // Compare the correction delta against `RawAt`: the sideways shift also imparts velocity to `RawHover`.
  const float errNow = atNow.pz - rawNow.pz;
  const float errFuture = atFuture.pz - rawFuture.pz;
  ASSERT_GT(std::abs(errNow), 0.1f);
  const float expectedDecay =
    std::exp(-static_cast<float>(ahead) * rig.predictor.Config().beatSeconds / rig.predictor.Config().smoothSeconds);
  EXPECT_NEAR(errFuture, errNow * expectedDecay, 1e-3f);

  // When `mDisplayBeat == mLowestDisplay` (lead == 0), `LeadAt` must return false for hover aircraft.
  rig.predictor.BeginDisplay(50, 0, true);
  SSynthTransform noLead;
  EXPECT_FALSE(rig.predictor.LeadAt(kTank, 50, noLead));

  // Scenario A: pause at beat 52 (`mNewestReal == 52`) while the display lags behind (`mHeld == false` on beat 45+5):
  // `LeadAt(51)` must NOT freeze at `unit.shownAt`, and `LeadAt(52)` must evaluate at `mNewest` (not stale `shownAt`).
  rig.predictor.BeginDisplay(45, 5, true); // `mLedReal == 50 < 52`, so `mHeld == false`
  rig.predictor.OnServerTransform(52, kTank, shifted, rig.motion);
  rig.predictor.EndServerBeat(52, false);
  SSynthTransform beforePause;
  ASSERT_TRUE(rig.predictor.LeadAt(kTank, 51, beforePause));
  const float beforeLead = std::min(rig.predictor.ShownLeadOf(kTank), 5.0f);
  const auto beforeWhole = static_cast<std::int32_t>(std::floor(beforeLead));
  SSynthTransform beforeRaw0;
  SSynthTransform beforeRaw1;
  ASSERT_TRUE(rig.predictor.RawAt(kTank, 46 + beforeWhole, beforeRaw0));
  ASSERT_TRUE(rig.predictor.RawAt(kTank, 46 + beforeWhole + 1, beforeRaw1));
  const float expectedBeforeX = beforeRaw0.px + (beforeRaw1.px - beforeRaw0.px) * (beforeLead - beforeWhole);
  EXPECT_NEAR(beforePause.px, expectedBeforeX, 0.25f); // tracks beat 46+lead, NOT frozen at `shownAt`
  EXPECT_LT(beforePause.px, atNow.px - 1.0f);
  SSynthTransform atPauseLagging;
  ASSERT_TRUE(rig.predictor.LeadAt(kTank, 52, atPauseLagging));
  const float pauseFull = static_cast<float>(rig.predictor.GameBeat(52) - rig.predictor.GameBeat(47));
  const float pauseLead = std::min(rig.predictor.ShownLeadOf(kTank), pauseFull);
  const auto pauseWhole = static_cast<std::int32_t>(std::floor(pauseLead));
  SSynthTransform pauseRaw0;
  SSynthTransform pauseRaw1;
  ASSERT_TRUE(rig.predictor.RawAt(kTank, 47 + pauseWhole, pauseRaw0));
  ASSERT_TRUE(rig.predictor.RawAt(kTank, 47 + pauseWhole + 1, pauseRaw1));
  const float expectedPauseX = pauseRaw0.px + (pauseRaw1.px - pauseRaw0.px) * (pauseLead - pauseWhole);
  EXPECT_NEAR(
    atPauseLagging.px, expectedPauseX, 0.25f
  ); // evaluates at `mNewest` (beat 51 game time), NOT stale `shownAt`
  EXPECT_LT(atPauseLagging.px, atNow.px - 1.0f);

  // Scenario B: once display crosses the pause (`mHeld == true`), beats >= 52 hold `unit.shownAt`, while pre-pause
  // beat 51 still evaluates before the pause instead of collapsing to `unit.shownAt`.
  rig.predictor.BeginDisplay(50, 5, true); // `mLedReal == 55 >= 52`, so `mHeld == true`
  SSynthTransform paused;
  ASSERT_TRUE(rig.predictor.LeadAt(kTank, 55, paused));
  EXPECT_FLOAT_EQ(paused.px, atNow.px);
  EXPECT_FLOAT_EQ(paused.pz, atNow.pz);
  SSynthTransform prePauseWhileHeld;
  ASSERT_TRUE(rig.predictor.LeadAt(kTank, 51, prePauseWhileHeld));
  EXPECT_LT(prePauseWhileHeld.px, atNow.px - 1.0f);

  // Even if lead drops to 0 while held in pause, `LeadAt` matches `DisplayHover` by holding `unit.shownAt`.
  rig.predictor.BeginDisplay(52, 0, true); // `mLedReal == 52 == mNewestReal` -> `mHeld == true`, `full == 0`
  SSynthTransform heldZeroLead;
  ASSERT_TRUE(rig.predictor.LeadAt(kTank, 52, heldZeroLead));
  EXPECT_FLOAT_EQ(heldZeroLead.px, atNow.px);

  // Advance one display tick so `mHeld` clears while paused beat 52 still sits strictly inside [mLowestReal=51,
  // mLedReal=56]: `LeadAt` must place the gunship at `Tick(51) + min(hoverLead, full)` (not shifted back by the paused
  // beat 52).
  rig.predictor.OnServerTransform(53, kTank, rig.place(53), rig.motion);
  rig.predictor.EndServerBeat(53, true);
  rig.predictor.BeginDisplay(50, 5, true); // crosses paused beat 52 (sets `mLedStood`)
  rig.predictor.BeginDisplay(51, 5, true); // `mHeld` is now false, paused beat 52 lies inside [51, 56]
  SSynthTransform resumed;
  ASSERT_TRUE(rig.predictor.LeadAt(kTank, 56, resumed));
  const float ownLead = rig.predictor.ShownLeadOf(kTank);
  const float full = static_cast<float>(rig.predictor.GameBeat(56) - rig.predictor.GameBeat(51));
  const float clamped = std::min(ownLead, full);
  const auto whole = static_cast<std::int32_t>(std::floor(clamped));
  const float part = clamped - static_cast<float>(whole);
  // Convert game-time offset from beat 51 back to real beats (skipping paused beat 52).
  const auto gameToReal = [&](const std::int32_t gameOffset) {
    std::int32_t r = 51;
    while (rig.predictor.GameBeat(r) < rig.predictor.GameBeat(51) + gameOffset) {
      ++r;
    }
    return r;
  };
  SSynthTransform raw0;
  SSynthTransform raw1;
  ASSERT_TRUE(rig.predictor.RawAt(kTank, gameToReal(whole), raw0));
  ASSERT_TRUE(rig.predictor.RawAt(kTank, gameToReal(whole + 1), raw1));
  const float expectedX = raw0.px + (raw1.px - raw0.px) * part;
  // Tolerance covers the tiny decayed `unit.ex` left from the injected shift (a pause-shift bug is ~1.7 units).
  EXPECT_NEAR(resumed.px, expectedX, 0.01f);
}

// A gunship flying on something this client didn't order is shown with the data. An order then leads it: the lead
// grows a part of a beat a tick, so the drawn aircraft speeds up by a quarter for a while and never jumps.
TEST(
  OwnUnitPredictor,
  AHoverAircraftsLeadGrowsWithoutAJump
)
{
  constexpr std::int32_t kClick = 40;
  constexpr std::int32_t kApplied = 42;
  const auto track = HoverTrack(140, [](std::int32_t, float, float) {
    return std::optional<std::array<float, 2>>({400.0f, 0.0f});
  }, 13.5f);
  const SHoverRun run = PlayHover(track, Gunship(), kClick, kApplied, 110, [](COwnUnitPredictor& predictor) {
    COwnUnitPredictor::SSentCommand command;
    command.move = true;
    command.ids = {kTank};
    command.x = 400.0f;
    command.expectedBeat = kApplied;
    predictor.OnCommandSent(command);
  });
  RecordProperty("mostStep", std::to_string(run.mostStep));
  RecordProperty("mostOff", std::to_string(run.mostOff));
  EXPECT_LE(run.mostStep, 1.35f * 1.25f + 0.1f); // its step a beat and a quarter as much again
  EXPECT_LE(run.mostBack, 0.0f);
  EXPECT_LE(run.mostOff, 0.15f);
  EXPECT_GT(run.led, 50u);
  EXPECT_EQ(run.snaps, 0u);
}

// A Stop flies a gunship at the place a second of its flight ahead of where the Stop found it: it brakes into that
// place, and the shown aircraft does so with the server's instead of flying on for its lead and being drawn back.
TEST(
  OwnUnitPredictor,
  AHoverAircraftStopsWithTheServer
)
{
  constexpr std::int32_t kClick = 40;
  constexpr std::int32_t kApplied = 42;
  std::optional<std::array<float, 2>> anchor;
  float lastX = 0.0f;
  const auto track = HoverTrack(160, [&anchor, &lastX](const std::int32_t beat, const float x, const float z) {
    // (Asked for the step into `beat`, with the place at the beat before.)
    if (beat <= kApplied) {
      lastX = x;
      return std::optional<std::array<float, 2>>({400.0f, 0.0f});
    }
    if (!anchor) {
      anchor = {x + (x - lastX) * 10.0f, z};
    }
    return anchor;
  }, 13.5f);
  const SHoverRun run = PlayHover(track, Gunship(), kClick, kApplied, 150, [](COwnUnitPredictor& predictor) {
    COwnUnitPredictor::SSentCommand command;
    command.stop = true;
    command.ids = {kTank};
    command.expectedBeat = kApplied;
    predictor.OnCommandSent(command);
  }, 0, [](COwnUnitPredictor& predictor) {
    COwnUnitPredictor::SSentCommand command; // it flies on a move of this client's
    command.move = true;
    command.ids = {kTank};
    command.x = 400.0f;
    command.expectedBeat = 8;
    predictor.OnCommandSent(command);
  });
  RecordProperty("mostOff", std::to_string(run.mostOff));
  RecordProperty("mostBack", std::to_string(run.mostBack));
  EXPECT_LE(run.mostOff, 0.3f);
  EXPECT_LE(run.mostBack, 0.05f);
  EXPECT_EQ(run.snaps, 0u);
}

// A gunship in flight acts on a new order from the beat after it goes in (from rest it takes a beat more): sent back
// the way it came, the shown aircraft brakes and turns with the server's.
TEST(
  OwnUnitPredictor,
  AHoverAircraftInFlightTurnsABeatAfterItsOrder
)
{
  constexpr std::int32_t kClick = 40;
  constexpr std::int32_t kApplied = 42;
  const auto track = HoverTrack(150, [](const std::int32_t beat, float, float) {
    return std::optional<std::array<float, 2>>({beat > kApplied ? -400.0f : 400.0f, 0.0f});
  }, 13.5f);
  const SHoverRun run = PlayHover(track, Gunship(), kClick, kApplied, 140, [](COwnUnitPredictor& predictor) {
    COwnUnitPredictor::SSentCommand command;
    command.move = true;
    command.ids = {kTank};
    command.x = -400.0f;
    command.expectedBeat = kApplied;
    predictor.OnCommandSent(command);
  }, 0, [](COwnUnitPredictor& predictor) {
    COwnUnitPredictor::SSentCommand command; // it flies on a move of this client's
    command.move = true;
    command.ids = {kTank};
    command.x = 400.0f;
    command.expectedBeat = 8;
    predictor.OnCommandSent(command);
  });
  RecordProperty("mostOff", std::to_string(run.mostOff));
  EXPECT_LE(run.mostOff, 0.3f);
  EXPECT_GT(run.led, 80u);
  EXPECT_EQ(run.snaps, 0u);
}

// With the switch off no aircraft is led: a gunship in flight stays on the display's beat through an order.
TEST(
  OwnUnitPredictor,
  TheAircraftSwitchLeavesAGunshipToTheData
)
{
  constexpr std::int32_t kClick = 40;
  constexpr std::int32_t kApplied = 42;
  const auto track = HoverTrack(140, [](std::int32_t, float, float) {
    return std::optional<std::array<float, 2>>({400.0f, 0.0f});
  }, 13.5f);
  const SHoverRun run = PlayHover(track, Gunship(), kClick, kApplied, 110, [](COwnUnitPredictor& predictor) {
    COwnUnitPredictor::SSentCommand command;
    command.move = true;
    command.ids = {kTank};
    command.x = 400.0f;
    command.expectedBeat = kApplied;
    predictor.OnCommandSent(command);
  }, 14, {}, false);
  EXPECT_EQ(run.led, 0u);
  EXPECT_EQ(run.drawn, 0u); // not the predictor's at all: the game draws it from the data as before
  EXPECT_EQ(run.snaps, 0u);
}

// A gunship sent on patrol turns back before it reaches the point, so the client leaves it to the data.
TEST(
  OwnUnitPredictor,
  AHoverAircraftOnPatrolIsLeftToTheData
)
{
  constexpr std::int32_t kClick = 40;
  constexpr std::int32_t kApplied = 42;
  const auto track = HoverTrack(140, [](const std::int32_t beat, float, float) {
    return beat >= kApplied + 2 ? std::optional<std::array<float, 2>>({60.0f, 0.0f}) : std::nullopt;
  });
  const SHoverRun run = PlayHover(track, Gunship(), kClick, kApplied, 130, [](COwnUnitPredictor& predictor) {
    COwnUnitPredictor::SSentCommand command;
    command.move = true;
    command.guess = true;
    command.ids = {kTank};
    command.x = 60.0f;
    command.expectedBeat = kApplied;
    predictor.OnCommandSent(command);
  });
  EXPECT_EQ(run.led, 0u);
  EXPECT_EQ(run.drawn, 0u);
  EXPECT_EQ(run.snaps, 0u);
}

// A pause finds a led gunship drawn ahead of where the game stands: it is held there, not drawn back, and flies on
// with the server's when the game goes on.
TEST(
  OwnUnitPredictor,
  AHoverAircraftLedIntoAPauseIsHeldAndFliesOn
)
{
  constexpr std::int32_t kClick = 40;
  constexpr std::int32_t kApplied = 42;
  constexpr std::int32_t kPause = 70; // the game stands for the beats 70 to 89
  constexpr std::int32_t kPaused = 20;
  const auto track = HoverTrack(200, [](std::int32_t, float, float) {
    return std::optional<std::array<float, 2>>({2000.0f, 0.0f});
  }, 13.5f);
  SRig rig;
  rig.motion = Gunship();
  rig.dataWhenUnled = true;
  rig.place = [&track](const std::int32_t beat) {
    const std::int32_t flown = beat < kPause ? beat : std::max(beat - kPaused, kPause - 1);
    return track[static_cast<std::size_t>(std::clamp<std::int32_t>(flown, 0, 199))];
  };
  rig.ticks = [](const std::int32_t beat) {
    return beat < kPause || beat >= kPause + kPaused;
  };
  float mostBack = 0.0f;
  float mostStep = 0.0f;
  float stoodStep = 0.0f;
  float lastOff = 0.0f;
  for (std::int32_t now = 3; now < 150; ++now) {
    if (now == kClick) {
      COwnUnitPredictor::SSentCommand command;
      command.move = true;
      command.ids = {kTank};
      command.x = 2000.0f;
      command.expectedBeat = kApplied;
      rig.predictor.OnCommandSent(command);
    }
    if (now == kClick + 2) {
      rig.predictor.OnCommandAnswered(kApplied);
    }
    rig.Tick(now);
    const std::size_t n = rig.shown.size();
    if (n >= 2u) {
      const float step = rig.shown[n - 1u].px - rig.shown[n - 2u].px;
      mostBack = std::max(mostBack, -step);
      mostStep = std::max(mostStep, step);
      if (now >= kPause + 12 && now < kPause + kPaused) {
        stoodStep = std::max(stoodStep, std::abs(step)); // the views say the game stands
      }
    }
    if (now >= 140) {
      const float own = rig.predictor.ShownLeadOf(kTank);
      const auto whole = static_cast<std::int32_t>(std::floor(own));
      SSynthTransform at = rig.place(now - rig.latency - rig.depth + whole);
      const SSynthTransform next = rig.place(now - rig.latency - rig.depth + whole + 1);
      at.px += (next.px - at.px) * (own - static_cast<float>(whole));
      lastOff = Gap(rig.shown.back(), at);
    }
  }
  RecordProperty("mostBack", std::to_string(mostBack));
  RecordProperty("mostStep", std::to_string(mostStep));
  RecordProperty("stoodStep", std::to_string(stoodStep));
  RecordProperty("lastOff", std::to_string(lastOff));
  EXPECT_LE(mostBack, 0.01f);
  EXPECT_LE(mostStep, 1.35f * 1.25f + 0.1f);
  EXPECT_LE(stoodStep, 0.01f);
  EXPECT_LE(lastOff, 0.15f);
  EXPECT_GT(rig.predictor.Stats().heldUnticked, 0u);
  EXPECT_GT(rig.predictor.ShownLeadOf(kTank), 5.0f); // led again at the end
  EXPECT_EQ(rig.predictor.Stats().snaps, 0u);
}

// A view that never comes leaves a led gunship's speed to the views around it: the way between two of them is flown
// over the beats between, so the aircraft isn't drawn at twice its speed for a tick.
TEST(
  OwnUnitPredictor,
  AHoverAircraftIsNotThrownAheadByALostView
)
{
  constexpr std::int32_t kClick = 40;
  constexpr std::int32_t kApplied = 42;
  const auto track = HoverTrack(200, [](std::int32_t, float, float) {
    return std::optional<std::array<float, 2>>({2000.0f, 0.0f});
  }, 13.5f);
  SRig rig;
  rig.motion = Gunship();
  rig.dataWhenUnled = true;
  rig.place = [&track](const std::int32_t beat) {
    return track[static_cast<std::size_t>(std::clamp<std::int32_t>(beat, 0, 199))];
  };
  rig.lost = [](const std::int32_t beat) {
    return beat == 80 || beat == 100 || beat == 101;
  };
  float mostBack = 0.0f;
  float mostStep = 0.0f;
  float mostOff = 0.0f;
  for (std::int32_t now = 3; now < 150; ++now) {
    if (now == kClick) {
      COwnUnitPredictor::SSentCommand command;
      command.move = true;
      command.ids = {kTank};
      command.x = 2000.0f;
      command.expectedBeat = kApplied;
      rig.predictor.OnCommandSent(command);
    }
    if (now == kClick + 2) {
      rig.predictor.OnCommandAnswered(kApplied);
    }
    rig.Tick(now);
    const std::size_t n = rig.shown.size();
    if (n >= 2u && now >= 70) {
      const float step = rig.shown[n - 1u].px - rig.shown[n - 2u].px;
      mostBack = std::max(mostBack, -step);
      mostStep = std::max(mostStep, step);
      const float own = rig.predictor.ShownLeadOf(kTank);
      const auto whole = static_cast<std::int32_t>(std::floor(own));
      SSynthTransform at = rig.place(now - rig.latency - rig.depth + whole);
      const SSynthTransform next = rig.place(now - rig.latency - rig.depth + whole + 1);
      at.px += (next.px - at.px) * (own - static_cast<float>(whole));
      mostOff = std::max(mostOff, Gap(rig.shown.back(), at));
    }
  }
  RecordProperty("mostBack", std::to_string(mostBack));
  RecordProperty("mostStep", std::to_string(mostStep));
  RecordProperty("mostOff", std::to_string(mostOff));
  EXPECT_LE(mostBack, 0.01f);
  EXPECT_LE(mostStep, 1.35f * 1.25f + 0.1f);
  EXPECT_LE(mostOff, 0.3f);
  EXPECT_EQ(rig.predictor.Stats().snaps, 0u);
}

// A gunship moved in a formation flies at its place in the formation, which moves at the formation's pace: left to
// the data as well.
TEST(
  OwnUnitPredictor,
  AHoverAircraftInAFormationMoveIsLeftToTheData
)
{
  constexpr std::int32_t kClick = 40;
  constexpr std::int32_t kApplied = 42;
  const auto track = HoverTrack(140, [](const std::int32_t beat, float, float) {
    return beat >= kApplied + 2 ? std::optional<std::array<float, 2>>({60.0f, 0.0f}) : std::nullopt;
  });
  const SHoverRun run = PlayHover(track, Gunship(), kClick, kApplied, 130, [](COwnUnitPredictor& predictor) {
    COwnUnitPredictor::SSentCommand command;
    command.move = true;
    command.inFormation = true;
    command.ids = {kTank};
    command.x = 60.0f;
    command.expectedBeat = kApplied;
    predictor.OnCommandSent(command);
  });
  EXPECT_EQ(run.led, 0u);
  EXPECT_EQ(run.drawn, 0u);
  EXPECT_EQ(run.snaps, 0u);
}

// A gunship on an attack-move circles what it meets on the way, so the client leaves that to the data too.
TEST(
  OwnUnitPredictor,
  AHoverAircraftOnAnAttackMoveIsLeftToTheData
)
{
  constexpr std::int32_t kClick = 40;
  constexpr std::int32_t kApplied = 42;
  const auto track = HoverTrack(140, [](const std::int32_t beat, float, float) {
    return beat >= kApplied + 2 ? std::optional<std::array<float, 2>>({60.0f, 0.0f}) : std::nullopt;
  });
  const SHoverRun run = PlayHover(track, Gunship(), kClick, kApplied, 130, [](COwnUnitPredictor& predictor) {
    COwnUnitPredictor::SSentCommand command;
    command.move = true;
    command.engages = true;
    command.ids = {kTank};
    command.x = 60.0f;
    command.expectedBeat = kApplied;
    predictor.OnCommandSent(command);
  });
  EXPECT_EQ(run.led, 0u);
  EXPECT_EQ(run.drawn, 0u);
  EXPECT_EQ(run.snaps, 0u);
}

namespace
{
  /**
   * A unit that the server leaves at (0, 0) on an attack-move to (30, 0) given at wall beat 20, going in at beat 22:
   * how far it was shown gone at most and at the end. `group`: two more units stand by and get the order too.
   */
  struct SStays
  {
    float most = 0.0f;
    float last = 0.0f;
    std::uint64_t snaps = 0;
  };

  [[nodiscard]] SStays StaysOnAnAttackMove(
    const bool group,
    const std::optional<COwnUnitPredictor::SSentCommand::SFirstTarget>& first
  )
  {
    constexpr std::int32_t kClick = 20;
    constexpr std::int32_t kApplied = 22;
    SRig rig;
    rig.place = [](std::int32_t) {
      return At(0.0f, 0.0f);
    };
    rig.onBeat = [&rig, group](const std::int32_t beat) {
      for (std::uint32_t other = 1; group && other <= 2; ++other) {
        rig.predictor.OnServerTransform(beat, kTank + other, At(0.0f, static_cast<float>(other)), rig.motion);
      }
    };
    (void)Travel(rig, 3, kClick);
    COwnUnitPredictor::SSentCommand command;
    command.move = true;
    command.engages = true;
    command.ids = group ? std::vector<std::uint32_t>{kTank, kTank + 1, kTank + 2} : std::vector<std::uint32_t>{kTank};
    command.first.assign(command.ids.size(), std::nullopt);
    command.first[0] = first;
    command.x = 30.0f;
    command.expectedBeat = kApplied;
    rig.predictor.OnCommandSent(command);
    const STravel travel = Travel(rig, kClick, kClick + 60, [&](const std::int32_t now) {
      if (now == kClick + 2) {
        rig.predictor.OnCommandAnswered(kApplied);
      }
    });
    return {std::max(travel.most, std::abs(travel.last)), travel.last, rig.predictor.Stats().snaps};
  }
} // namespace

// Engineers that reclaim, sent on an attack-move past more to reclaim: the server's stay and go on reclaiming. With a
// tree in reach the unit isn't moved at all; before, it was drawn driving off towards the point and then back.
TEST(
  OwnUnitPredictor,
  AnEngineerWithSomethingToReclaimInReachStaysOnAnAttackMove
)
{
  for (const bool group : {false, true}) {
    const SStays stays =
      StaysOnAnAttackMove(group, COwnUnitPredictor::SSentCommand::SFirstTarget{-4.0f, 0.0f, 0.0f, 5.0f});
    EXPECT_FLOAT_EQ(stays.most, 0.0f) << "group " << group;
    EXPECT_FLOAT_EQ(stays.last, 0.0f) << "group " << group;
    EXPECT_EQ(stays.snaps, 0u);
  }
}

// Nothing the client knows of keeps the unit there (an enemy it stays to fight): the start shown is taken back once an
// order's usual time to show has passed, not after a second of driving on.
TEST(
  OwnUnitPredictor,
  AnAttackMoveTheUnitDoesNotFollowIsTakenBackSoon
)
{
  for (const bool group : {false, true}) {
    const SStays stays = StaysOnAnAttackMove(group, std::nullopt);
    RecordProperty(group ? "mostGroup" : "mostAlone", std::to_string(stays.most));
    // At full speed at once for the answer's two beats, the reaction's two, the grace's three and the lead's six at
    // most; a move's grace showed it 3.6 units gone.
    EXPECT_GT(stays.most, 0.05f) << "group " << group;
    EXPECT_LE(stays.most, 2.2f) << "group " << group;
    EXPECT_NEAR(stays.last, 0.0f, 0.01f) << "group " << group;
    EXPECT_EQ(stays.snaps, 0u);
  }
}

// The nearest thing to reclaim lies behind the unit and out of reach: it is shown going there, not towards the point.
TEST(
  OwnUnitPredictor,
  AnEngineerOnAnAttackMoveGoesForWhatItReclaimsFirst
)
{
  constexpr std::int32_t kClick = 20;
  constexpr std::int32_t kApplied = 22;
  SRig rig;
  rig.place = [](const std::int32_t beat) {
    return At(-kSpeed * 0.1f * static_cast<float>(std::clamp(beat - kApplied - 2, 0, 20)), 0.0f);
  };
  (void)Travel(rig, 3, kClick);
  COwnUnitPredictor::SSentCommand command;
  command.move = true;
  command.engages = true;
  command.ids = {kTank};
  command.first = {COwnUnitPredictor::SSentCommand::SFirstTarget{-11.0f, 0.0f, 0.0f, 5.0f}};
  command.x = 30.0f;
  command.expectedBeat = kApplied;
  rig.predictor.OnCommandSent(command);
  float most = 0.0f;
  float early = 0.0f;
  for (std::int32_t now = kClick; now < kClick + 60; ++now) {
    if (now == kClick + 2) {
      rig.predictor.OnCommandAnswered(kApplied);
    }
    rig.Tick(now);
    most = std::max(most, rig.shown.back().px);
    early = now == kClick + 4 ? rig.shown.back().px : early;
  }
  EXPECT_LE(most, 0.01f); // never towards the order's point
  EXPECT_LT(early, -0.05f);
  EXPECT_NEAR(rig.shown.back().px, -6.0f, 0.05f);
}

// The area the sim searches on the way: as wide as the unit's scan radius to each side, and as far past both ends.
TEST(
  OwnUnitPredictor,
  TheSearchAreaLiesAlongTheWay
)
{
  using scfa::remote::client::InSearchArea;
  EXPECT_TRUE(InSearchArea(0.0f, 0.0f, 100.0f, 0.0f, 26.0f, -25.0f, 0.0f)); // behind the unit
  EXPECT_FALSE(InSearchArea(0.0f, 0.0f, 100.0f, 0.0f, 26.0f, -27.0f, 0.0f));
  EXPECT_TRUE(InSearchArea(0.0f, 0.0f, 100.0f, 0.0f, 26.0f, 50.0f, 25.0f)); // beside the way
  EXPECT_FALSE(InSearchArea(0.0f, 0.0f, 100.0f, 0.0f, 26.0f, 50.0f, -27.0f));
  EXPECT_TRUE(InSearchArea(0.0f, 0.0f, 100.0f, 0.0f, 26.0f, 125.0f, 0.0f)); // past the point
  EXPECT_FALSE(InSearchArea(0.0f, 0.0f, 100.0f, 0.0f, 26.0f, 127.0f, 0.0f));
  EXPECT_TRUE(InSearchArea(5.0f, 5.0f, 5.0f, 5.0f, 26.0f, 20.0f, 20.0f)); // ordered where it stands
}
