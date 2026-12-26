// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

// Added in our engine implementation (issue #480): fingers in the menus (docs/playing/TOUCH_CONTROLS.md, "Menus"),
// where a screen is read and scrolled:
//
//   - a tap is a click, also after a rest, as a careful finger is slow;
//   - a finger that rests kRightClickMilliseconds, which it feels a second time, and lifts without moving is a click of
//     the right button;
//   - a finger that moves mainly up or down scrolls the list under it, and presses nothing;
//   - a finger that moves mainly sideways is a mouse's drag from where it came down: a slider;
//   - a finger that rested kRestMilliseconds and then moves is a mouse's drag in any direction: a scroll bar's thumb, a
//     window;
//   - two fingers do nothing.
//
// Positions are the screen's pixels, which Mouse turns into the game's. As in a game the pointer goes shortly after the
// last finger has lifted, and in a scroll at once, as what it was over moves away from under it.

#include "platform/touch/Fingers.h"
#include "platform/touch/TouchInput.h"

namespace platform::touch
{
  class PageInput final : public Fingers
  {
  public:
    /// What the fingers do, on the thread that calls this class.
    class Mouse
    {
    public:
      virtual ~Mouse() = default;

      virtual void Move(float x, float y) = 0;
      /// The left button goes down, on what a finger means by this place: small controls are near misses.
      virtual void Press(float x, float y) = 0;
      virtual void Release(float x, float y) = 0;
      /// A tap, a click of the left button, which the game's UI may give to a small control beside it.
      virtual void Tap(float x, float y) = 0;
      /// A click of the right button, which the game's UI may give to a small control beside it as a tap's.
      virtual void RightClick(float x, float y) = 0;
      /// A finger came down here: if it goes on to scroll, it is the list here that it scrolls.
      virtual void LookForList(float x, float y) = 0;
      /// The finger that came down last went this far on the screen, positive downwards, as a scroll.
      virtual void Scroll(float dy) = 0;
      /// The scroll ended (at lift or cancel); `velocityY` is picture pixels per second positive downwards, 0 when
      /// paused or cancelled.
      virtual void ScrollEnd(
        float /*velocityY*/
      )
      {}
      /// A finger rested: what it does now is different, which the user should feel.
      virtual void Held() = 0;
      /// The pointer leaves what it is over, now.
      virtual void Leave() = 0;
      /// In TouchInput::kLeaveMilliseconds the pointer leaves what it is over.
      virtual void LeaveSoon() = 0;
      /// A finger came: the pointer stays, whatever LeaveSoon said, also if the leave is on its way to the game.
      virtual void Stay() = 0;
      /// Calls Timer after this long, in place of the time set before.
      virtual void StartTimer(Millis milliseconds) = 0;
      virtual void StopTimer() = 0;
    };

    /// How long a finger stays before it moves for a drag.
    static constexpr Millis kRestMilliseconds = 300;
    /// How long a finger stays before it lifts for a click of the right button.
    static constexpr Millis kRightClickMilliseconds = 500;
    /// How soon after the last scroll move a lift still counts as a fling.
    static constexpr Millis kFlingMilliseconds = 100;
    /// Multiplier on tracked finger velocity at lift for menu/list flings.
    static constexpr float kFlingSpeed = 1.15f;

    /// `slop`: how far a finger may wander in the screen's pixels and still count as staying.
    PageInput(Mouse& mouse, float slop);
    PageInput(const PageInput&) = delete;
    PageInput& operator=(const PageInput&) = delete;

    /// How far a finger may wander and still stay, in the screen's pixels, when their size changes.
    void SetSlop(float slop);

    void Down(int id, float x, float y, Millis time, bool first) override;
    void Move(int id, float x, float y) override;
    void Moved(Millis time) override;
    void Up(int id, Millis time, bool last) override;
    void Forget(int id, Millis time) override;
    /// What is held goes up, as a mouse's would, and no gesture comes of what is left of the fingers.
    void Cancel() override;

    /// The time from Mouse::StartTimer has passed.
    void Timer();

  private:
    enum class State
    {
      /// No finger.
      kNone,
      /// One finger, and nothing shown yet of what it does.
      kPending,
      /// One finger rested: a move drags now.
      kRested,
      /// One finger rested longer: a move still drags, and lifting it is a click of the right button.
      kRestedLong,
      kScrolling,
      /// One finger holds the left button.
      kDragging,
      /// Two fingers, or more, on a gesture that had not begun.
      kTwo,
      /// Fingers left of a gesture that is over.
      kSpent,
    };

    void StartPending(int id, float x, float y, Millis time);
    [[nodiscard]] bool BeyondSlop() const;
    void StartDrag();
    void EndGesture();
    /// A click now, or when the cursor has settled: the game looks for what is under it once a frame.
    void Click(Millis time);
    void FinishClick();

    Mouse& mMouse;
    float mSlop;
    State mState = State::kNone;
    int mFirstId = -1;
    int mSecondId = -1;
    float mX = 0;
    float mY = 0;
    float mStartX = 0;
    float mStartY = 0;
    Millis mStartTime = 0;
    /// Where the scroll has come to.
    float mLastY = 0;
    /// Computes the elapsed step duration (seconds), floored at `kMinVelocityStepMilliseconds`.
    [[nodiscard]] static float StepSeconds(Millis from, Millis to);
    /// Time constant (seconds) for exponential smoothing of finger velocity (frame/sample-rate independent).
    static constexpr float kVelocityTimeConstant = 0.030f;
    static constexpr Millis kMinVelocityStepMilliseconds = 2;
    Millis mScrollTime = 0;
    float mVelocityY = 0;
    float mPendingVelocityDy = 0;
    bool mClickWaits = false;
    TouchInput::ClickPlace mClick;
  };
} // namespace platform::touch
