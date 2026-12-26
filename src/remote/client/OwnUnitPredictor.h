// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <array>
#include <cstdint>
#include <deque>
#include <functional>
#include <optional>
#include <span>
#include <unordered_map>
#include <utility>
#include <vector>

#include "remote/client/BeatSynthesis.h"

// Added in our engine implementation, server mode (docs/servers/CLIENT_SERVER.md "Own units on the client"): the
// player's own units are shown ahead of the rest of the picture, where the server will have them when an order given
// now takes effect, so a click moves them at once instead of a round trip and the view buffer later.
//
// The display shows beat `D` (the view buffer holds the newest beats, InterpBuffer.h). An order sent now goes in at a
// beat the server answers with (`CommandAnswer`); the driver measures how far past the newest view that lands, and
// the display depth plus that is the lead `K`. Each own unit is shown at beat `D + K`:
// - up to the newest real view `N`, from the server's data (exact);
// - past it, carried on from the unit's state at `N`: towards the target of an order sent and not yet in the data,
//   with the unit's blueprint speed, acceleration, brake and turn rate, else by its last beat's motion, stopping at
//   the target of its last order; along the route the server's navigator has for it, when the server sent one
//   (issue #795, wire/PathLane.h).
// What the client learns later (a view, an answer, a new order) changes where a unit should stand; the difference
// between what it showed and what it now works out for that tick becomes an offset that fades over `smoothSeconds`,
// so a correction never jumps. One over `snapDistance` is applied at once (a teleport, a transport drop).
//
// Winged aircraft, structures and units attached to something are never led: they are shown on the display's beat
// with everything else. A unit at rest shows the same at `D` and `D + K`, so leading it costs nothing.
//
// An aircraft that isn't winged (a gunship) is led while it is under way on a move or a Stop of this client's: the sim
// flies it by a rule of its own, which the prediction steps from the newest view (`RawHover`). From rest (the sim
// holds it back: a take-off) and without such an order it is shown on the display's beat, and its lead grows and
// shrinks a part of a beat a tick, so it never jumps.
//
// A Stop is predicted too: the unit brakes a step a beat from the tick after the order goes in.
//
// While the server's beats come without game time (a pause, the game over) every led unit holds the place it is drawn
// at. Inside, beats are counted in game time: a beat the sim didn't tick takes none (`Tick`), so the server's data has
// no standstill in it, and an order that goes in during a pause starts with the first beat that ticks again.
//
// Pure logic on plain transforms, for the unit tests; the driver feeds it the packets and commands.

namespace scfa::remote::client
{
  struct SPredictConfig
  {
    bool enabled = true;           // `net_ClientPredict`
    std::int32_t maxLeadBeats = 8; // `net_ClientPredictMaxLead`: the lead is never longer
    float smoothSeconds = 0.15f;   // `net_ClientPredictSmoothMs` / 1000: how long a correction takes to fade (1/e)
    float snapDistance = 12.0f;    // a correction longer than this (world units) is applied at once
    float beatSeconds = 0.1f;      // a beat of game time
    // Issue #795: the server's route is steered along only while the data shows the unit following it (heading within
    // 45 degrees of its next corner, turning towards it, or getting going); a unit the server moves elsewhere (a
    // formation's catch-up, a crowd) is carried on by its motion instead.
    bool routeWhileFollowed = true;
    // Issue #795: while the prediction moves the unit, a drawn step points no further off the drawn facing than 10
    // degrees or the prediction's own slide; the rest is drawn once the unit has turned (a new view turned the path
    // faster than the unit turns), unless the step goes back past its side; at most a second of its full-speed travel
    // is held back.
    bool stepKeepsFacing = true;
    // `net_ClientPredictAir`: aircraft that hover are led while under way; false leaves them on the display's beat.
    bool leadAircraft = true;

    [[nodiscard]] bool operator==(const SPredictConfig& other) const noexcept = default;
  };

  /** How a unit moves, from its blueprint's `Physics` (speeds per second, turn rate in degrees per second). */
  struct SPredictMotion
  {
    float maxSpeed = 0.0f;
    float acceleration = 0.0f;
    float brake = 0.0f; // 0: the blueprint has no MaxBrake, and the unit brakes at `acceleration` (as the engine does)
    float turnRateDegrees = 0.0f;
    bool groundFollow = false; // stands on the terrain (land units): heights from `SetHeights`
    bool leads = false;        // may be shown ahead at all (mobile, not winged, not attached)
    // An aircraft that isn't winged: flown by the sim's hover rule, with its blueprint's `Air.KMove` and
    // `Air.KMoveDamping`; `maxSpeed` is its `Air.MaxAirspeed`. `airborne`: in the air layer in the newest view.
    bool hover = false;
    bool airborne = false;
    float airMove = 0.0f;
    float airDamping = 0.0f;

    [[nodiscard]] bool operator==(const SPredictMotion& other) const noexcept = default;
  };

  struct SPredictStats
  {
    std::uint64_t commands = 0;           // commands sent
    std::uint64_t moveCommands = 0;       // of them, moves the client predicted
    std::uint64_t stopCommands = 0;       // of them, stops the client predicted
    std::uint64_t approachCommands = 0;   // of them, orders towards a target the client predicted the start of
    std::uint64_t otherCommands = 0;      // of them, other orders that took their units off what was predicted
    std::uint64_t heldUnticked = 0;       // unit transforms held because their beat had no game time (a pause)
    std::uint64_t answered = 0;           // answers taken
    std::uint64_t refused = 0;            // of them, refused or dropped
    std::uint64_t answerOrderLost = 0;    // answers that came with no command waiting (counts must stay 0)
    std::uint64_t corrections = 0;        // corrections added to a unit's offset
    std::uint64_t snaps = 0;              // corrections applied at once
    std::uint64_t slidesHeld = 0;         // drawn steps held to the facing (issue #795: no sideways slide)
    double correctionSum = 0.0;           // their lengths, all told
    double correctionMost = 0.0;          // the longest
    std::uint64_t displayed = 0;          // unit transforms given to the display
    std::uint64_t ledDisplayed = 0;       // of them, shown ahead of the display beat
    std::uint64_t predictedDisplayed = 0; // of them, past the newest view (worked out, not the server's)
    std::uint64_t reactionsMeasured = 0;  // orders whose start the server's data showed (ReactionBeats)
    std::uint64_t paths = 0;              // routes taken from the server (OnServerPath)
    std::uint64_t pathsUnknown = 0;       // of them, for a unit not known yet (kept until it comes)
    std::uint64_t routesGuessed = 0;      // moves the client guessed a route round something for (RoutePlanner)
    std::uint64_t hoverDisplayed = 0;     // hover aircraft transforms given to the display
    std::uint64_t hoverLedDisplayed = 0;  // of them, shown ahead of the display beat
  };

  class COwnUnitPredictor
  {
  public:
    using HeightAt = std::function<float(float x, float z)>;

    void SetConfig(
      const SPredictConfig& config
    ) noexcept
    {
      mConfig = config;
    }
    [[nodiscard]] const SPredictConfig& Config() const noexcept
    {
      return mConfig;
    }
    /**
     * Issue #795: the route to guess for unit `id` from (fromX, fromZ) to an order's point (toX, toZ), round what the
     * client knows stands in the way (PredictRoute.h); empty `corners`: straight there. Without it, straight.
     */
    using RoutePlanner = std::function<void(
      std::uint32_t id,
      float fromX,
      float fromZ,
      float toX,
      float toZ,
      std::vector<std::array<float, 2>>& corners
    )>;
    void SetRoutePlanner(
      RoutePlanner planner
    )
    {
      mPlanner = std::move(planner);
    }
    /** The terrain ground-following units stand on; without it their height is carried from the data. */
    void SetHeights(
      HeightAt heights
    )
    {
      mHeights = std::move(heights);
    }

    /**
     * A real view's beat for one own unit: its transform at `beat` and how it moves. Units a view doesn't update keep
     * their last transform. Feed beats in order; `EndServerBeat` closes each one.
     */
    void
    OnServerTransform(std::int32_t beat, std::uint32_t id, const SSynthTransform& at, const SPredictMotion& motion);
    /**
     * Every own unit of real beat `beat` given: it is the newest the client holds. `ticked` false: the sim didn't
     * tick in it (a pause, the game over): it takes no game time, and led units hold their place through it.
     */
    void EndServerBeat(std::int32_t beat, bool ticked = true);
    /** The unit is gone (dead, given away, no longer this player's). */
    void Forget(std::uint32_t id);
    /**
     * Issue #795: the route the server's navigator has for own unit `id` at real beat `beat`, as corners (world x, z),
     * the first the point it steers at; empty: none. Units carried on past the newest view follow it.
     */
    void OnServerPath(std::int32_t beat, std::uint32_t id, std::span<const std::array<float, 2>> corners);
    /** Every unit's route is gone (the server sends them all again). */
    void ForgetPaths();

    /**
     * A command frame sent to the server, in the order sent (every command, so answers pair up), with the units it is
     * the next thing to do for (all of them when it replaces their orders; of an order added to the queue, those with
     * nothing queued). `move`: to the ground point (x, y, z). `stop`: a Stop. `approach`: an order that brings each
     * unit near the point (an attack, a build, a reclaim). `other`: any other order that replaces the units' orders.
     */
    struct SSentCommand
    {
      /** A target a unit goes for before the order's point, and how near to it the unit surely has to come. */
      struct SFirstTarget
      {
        float x = 0.0f;
        float y = 0.0f;
        float z = 0.0f;
        float reach = 0.0f;
      };
      bool move = false;
      bool stop = false;
      bool approach = false;
      bool other = false;
      // A move whose units don't rest at the point (a patrol's first leg): once the data shows a unit on its way the
      // data's motion leads, as for a group's units.
      bool guess = false;
      // A move its units leave to fight what they meet (an attack-move): an aircraft circles its target, so one on
      // such a move is left to the data, and any other may stay where it is.
      bool engages = false;
      // A formation move: its units keep their places in the formation on the way, at the formation's pace. An
      // aircraft then flies at a place that moves, so one on such a move is left to the data.
      bool inFormation = false;
      // Added to the units' queues (shift): the next thing to do only for a unit that holds no order of this client's
      // (the views show a unit's queue about a second late, so a quick second click still finds it empty).
      bool queued = false;
      std::vector<std::uint32_t> ids;
      // An approach: per unit of `ids`, how near to the point it surely has to come (its weapon's range, its build
      // distance), world units; negative: the client doesn't predict it for that unit.
      std::vector<float> reach;
      // An attack-move or a patrol: per unit of `ids`, what it goes for first instead of the point (an engineer
      // reclaims what lies on the way before it goes on); empty: nothing for any of them.
      std::vector<std::optional<SFirstTarget>> first;
      float x = 0.0f;
      float y = 0.0f;
      float z = 0.0f;
      std::int32_t expectedBeat = 0; // the beat it is likely to go in, as the driver estimates it
    };
    void OnCommandSent(SSentCommand command);
    /** The server's answer for the oldest command not yet answered: the beat it went in, or none (refused, dropped). */
    void OnCommandAnswered(std::optional<std::int32_t> beat);

    /**
     * The session shows the beat `displayBeat` at a new display tick (`advanced`), with own units `leadBeats` ahead.
     * Then `Display` for each own unit. A tick with no display time (a catch-up beat) holds every unit where it was.
     */
    void BeginDisplay(std::int32_t displayBeat, std::int32_t leadBeats, bool advanced);
    /** What to show for `id` at this tick: the session draws it from `last` to `cur`. False: not one of ours. */
    [[nodiscard]] bool Display(std::uint32_t id, SSynthTransform& last, SSynthTransform& cur);
    /** Every unit `Display` has a transform for. */
    void ForEachUnit(const std::function<void(std::uint32_t)>& visit) const;
    /**
     * The lead from the last answers' leads: their lower median, answers a stalled link held back (over 2 seconds)
     * left out. With fewer than three the first guess counts as one more.
     */
    [[nodiscard]] static std::int32_t LeadFromAnswers(std::span<const std::int32_t> leads);
    /** Whether the predictor knows `id` (it gets display transforms). */
    [[nodiscard]] bool Knows(
      std::uint32_t id
    ) const
    {
      return mUnits.contains(id);
    }

    /** The ground point of `id`'s newest order goal; false: none. For `net_ClientPredictTrace`. */
    [[nodiscard]] bool NewestGoal(
      const std::uint32_t id,
      float& x,
      float& z
    ) const
    {
      const auto found = mUnits.find(id);
      if (found == mUnits.end() || found->second.goals.empty() || found->second.goals.back().kind != EGoal::Move) {
        return false;
      }
      x = found->second.goals.back().x;
      z = found->second.goals.back().z;
      return true;
    }

    /** Where `id` stands at `beat` with what the client knows now (no offset); false: unknown. For the tests. */
    [[nodiscard]] bool RawAt(std::uint32_t id, std::int32_t beat, SSynthTransform& out) const;
    /**
     * Where the screen will draw `id` at `beat`: its prediction there with the correction it is shown with now. False:
     * not a unit that is led (not ours, or one `Display` leaves to the data).
     */
    [[nodiscard]] bool LeadAt(std::uint32_t id, std::int32_t beat, SSynthTransform& out) const;
    /** The lead `id` was last shown with, in beats: the units' own, or a hover aircraft's share of it. For the probe.
     */
    [[nodiscard]] float ShownLeadOf(std::uint32_t id) const;
    /** The lead the last display tick showed own units with, in beats past the beat displayed. */
    [[nodiscard]] std::int32_t ShownLead() const noexcept
    {
      return mLedReal - mLowestReal;
    }

    [[nodiscard]] const SPredictStats& Stats() const noexcept
    {
      return mStats;
    }
    [[nodiscard]] std::int32_t NewestBeat() const noexcept
    {
      return mNewestReal;
    }
    /**
     * How many beats after a move order goes in the server's data shows the unit acting on it (the sim starts a move a
     * few beats later: a path search, the steering's turn), the median of the last orders measured.
     */
    [[nodiscard]] std::int32_t ReactionBeats() const noexcept
    {
      return mReactionBeats;
    }
    /** The beat own units are shown at this tick (the display's beat and the lead). */
    [[nodiscard]] std::int32_t LedBeat() const noexcept
    {
      return mLedReal;
    }
    /**
     * Beat `real` in game time: how many beats up to it the sim ticked. Two beats with the same game time have a
     * pause between them; beats the client has no view of yet count as ticking.
     */
    [[nodiscard]] std::int32_t GameBeat(
      const std::int32_t real
    ) const noexcept
    {
      return Tick(real);
    }

  private:
    enum class EGoal : std::uint8_t
    {
      Move,  // to a ground point
      Stop,  // brakes where it is
      Other, // an order the client doesn't predict: the unit goes by the data's motion
    };
    struct SSample
    {
      std::int32_t beat = 0;
      SSynthTransform at;
    };
    /** An order a unit follows in the prediction: where to, and from which beat. */
    struct SGoal
    {
      EGoal kind = EGoal::Move;
      std::uint64_t command = 0; // its sequence number (`mSent`)
      float x = 0.0f;
      float y = 0.0f;
      float z = 0.0f;
      std::int32_t real = 0; // the real beat it goes in: the answer's, else the driver's estimate
      std::int32_t beat = 0; // the same in game time (`OrderTick`)
      bool answered = false;
      bool reactionSeen = false; // its start in the data was measured (ReactionBeats)
      // A Stop: the unit's shortest step in the data since the data showed it braking, and whether the data has moved
      // the unit on since (something else took the unit over).
      float slowest = 3.0e38f;
      bool movedOn = false;
      // One unit of a group moved together: the point is a guess at its place in the formation the sim lays out
      // around the target, so once the data shows the unit acting on the order, the data's motion leads, not the point.
      bool guessed = false;
      // The start of an order whose unit may not have to move at all (towards a target it may reach already, an
      // attack-move or a patrol it may leave at once for what is near): the data is waited for only as long as an
      // order takes to show.
      bool approach = false;
      // A hover aircraft's Stop: `x`, `z` are the place it flies at, taken from the data when the Stop went in.
      bool anchored = false;
      // A hover aircraft's move: whether the data had it flying when the order went in (1), at rest (-1), or doesn't
      // say yet (0). Flying, it acts on the order a beat sooner.
      std::int8_t underWay = 0;
      // Issue #795: the route the client guessed for it round what stands in the way (corners, world x, z); empty:
      // straight there.
      std::vector<std::array<float, 2>> route;
      std::array<float, 2> routeFrom{}; // where the unit stood when it was guessed
    };
    struct SUnit
    {
      SPredictMotion motion;
      std::deque<SSample> history; // the server's transforms, ascending beats
      std::vector<SGoal> goals;    // newest last
      // Issue #795: the server's route for it (corners, world x, z) and the real beat it last changed; empty: none.
      std::vector<std::array<float, 2>> path;
      std::int32_t pathBeat = -1;
      // The display: what it last showed, the raw transform that came from and the beat it stood for.
      bool shown = false;
      SSynthTransform shownAt;
      SSynthTransform rawAt;
      std::int32_t rawBeat = 0;
      // The step on the ground the last tick drew.
      float stepX = 0.0f;
      float stepZ = 0.0f;
      // The correction still to fade: position, and orientation as a quaternion (w, x, y, z).
      float ex = 0.0f;
      float ey = 0.0f;
      float ez = 0.0f;
      SSynthTransform eq; // only its orientation is used
      // A hover aircraft: the lead it was last shown with, in beats (a part of a beat a tick towards the lead or 0).
      float hoverLead = 0.0f;
      // Beats without game time between the display's beat and the one shown ahead, when it was last drawn.
      std::int32_t hoverGap = 0;
    };
    struct SPending
    {
      std::uint64_t sequence = 0;
      bool tracked = false; // its units hold a goal for it
      std::vector<std::uint32_t> ids;
    };

    /**
     * What a unit at `at` is shown doing on an order that brings it within `reach` of (x, z): the start of its way
     * there (`goal` becomes a move to where it comes into reach), or nothing when it is that near already, isn't
     * predicted (a negative `reach`) or hovers.
     */
    void AimApproach(
      std::uint32_t id,
      const SUnit& unit,
      const SSynthTransform& at,
      float x,
      float y,
      float z,
      float reach,
      SGoal& goal
    );
    /** The server's transform of `unit` at `beat` (its latest at or before); false: none that old. */
    [[nodiscard]] static bool AuthAt(const SUnit& unit, std::int32_t beat, SSynthTransform& out);
    /** The server's newest transform of `unit` before `beat`, and how many beats before it lies; 0: none. */
    [[nodiscard]] static std::int32_t AuthBefore(const SUnit& unit, std::int32_t beat, SSynthTransform& out);
    /** An aircraft's velocity over its last step up to `beat` (world units a second); false: the data doesn't say. */
    [[nodiscard]] bool HoverStepAt(const SUnit& unit, std::int32_t beat, float& vx, float& vz) const;
    [[nodiscard]] bool Raw(const SUnit& unit, std::int32_t beat, SSynthTransform& out) const;
    /** `Raw` for an aircraft that isn't winged: past the newest view, the sim's hover rule towards its order's point.
     */
    [[nodiscard]] bool RawHover(const SUnit& unit, std::int32_t beat, SSynthTransform& out) const;
    /** `Raw` between two beats (`beat` plus `part` of the next), places only. */
    [[nodiscard]] bool RawBetween(const SUnit& unit, std::int32_t beat, float part, SSynthTransform& out) const;
    /** Whether a hover aircraft is shown ahead now: flying level on a move or a Stop of this client's. */
    [[nodiscard]] bool HoverLed(const SUnit& unit) const;
    /** `Display` for a hover aircraft. */
    [[nodiscard]] bool DisplayHover(SUnit& unit, SSynthTransform& last, SSynthTransform& cur);
    /** Issue #795: a moving unit's drawn facing turned to its drawn step (no sideways slide while a correction fades).
     */
    void FaceDrawnStep(SUnit& unit, std::int32_t beat, const SSynthTransform& raw, SSynthTransform& shown);
    /**
     * Whether the server's data shows `unit` acting on an order that went in at `beat`: its motion at the newest view
     * differs from its motion just before that beat (it turned, braked or got going).
     */
    [[nodiscard]] bool ReactedSince(const SUnit& unit, std::int32_t beat) const;
    /**
     * The first beat after `beat` whose step in the server's data differs from the unit's step just before it (a
     * smaller change than ReactedSince asks: a unit braking gently differs a little first); `mNewest` when none.
     */
    [[nodiscard]] std::int32_t FirstChangedStep(const SUnit& unit, std::int32_t beat) const;
    /**
     * The unit's step a beat as of `beat` in the server's data: the mean of its last steps while they agree. Places
     * come rounded to the wire's 1/64 unit, so one step is known to a 64th only, and a brake predicted from it rested
     * the unit up to a sixth of a unit off, differently each view.
     */
    [[nodiscard]] float SteadyStep(const SUnit& unit, std::int32_t beat) const;
    /** The first beat whose place shows the unit acting on `stop`, a Stop goal. */
    [[nodiscard]] std::int32_t StopShownFrom(const SGoal& stop) const noexcept;
    /** The goal a unit follows at `beat` in the prediction, null when none. */
    [[nodiscard]] const SGoal* GoalAt(const SUnit& unit, std::int32_t beat) const;
    void Trim(SUnit& unit) const;
    /** How many real beats up to `real` had no game time. */
    [[nodiscard]] std::int32_t Stood(std::int32_t real) const noexcept;
    /** Real beat `real` in game time: the beats before it that ticked (later ones than the newest count as ticking). */
    [[nodiscard]] std::int32_t Tick(
      const std::int32_t real
    ) const noexcept
    {
      return real - Stood(real);
    }
    /** Whether the game stands as far as the client knows: the newest real beat had no game time. */
    [[nodiscard]] bool Standing() const noexcept
    {
      return !mStood.empty() && mStood.back()[1] == mNewestReal;
    }
    /** The game time an order that goes in at `real` acts from: in a beat without game time, the next that ticks. */
    [[nodiscard]] std::int32_t OrderTick(std::int32_t real) const noexcept;

    SPredictConfig mConfig;
    HeightAt mHeights;
    RoutePlanner mPlanner;
    std::unordered_map<std::uint32_t, SUnit> mUnits;
    // Issue #795: routes for units not known yet (the beat and the corners), taken with their first transform.
    std::unordered_map<std::uint32_t, std::pair<std::int32_t, std::vector<std::array<float, 2>>>> mWaitingPaths;
    std::deque<SPending> mPending;       // sent and not answered, oldest first
    std::deque<std::int32_t> mReactions; // the last orders' starts in the data, beats after they went in
    std::int32_t mReactionBeats = 2;     // their median; 2 before any was measured
    std::uint64_t mSent = 0;
    // Runs of real beats without game time (first, last), oldest first; the oldest are folded into a count, which
    // every beat the predictor is still asked about lies after. From here down beats are in game time.
    std::vector<std::array<std::int32_t, 2>> mStood;
    std::int32_t mStoodBefore = 0;
    std::int32_t mNewestReal = -1; // the newest real beat
    std::int32_t mNewest = -1;     // the same in game time
    std::int32_t mLedReal = 0;     // this tick's display beat, lead included, as a real beat
    std::int32_t mLowestReal = 0;  // and without the lead
    std::int32_t mDisplayBeat = 0; // `mLedReal` in game time
    std::int32_t mLowestDisplay = 0;
    std::int32_t mLedStood = 0; // `Stood(mLedReal)` at the last tick
    bool mAdvanced = true;
    bool mHeld = false; // this tick the game stands where own units are shown: the screen holds
    SPredictStats mStats;
  };
} // namespace scfa::remote::client
