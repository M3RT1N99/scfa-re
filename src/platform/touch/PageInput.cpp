// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
// Added in our engine implementation (issue #480): fingers in the menus
// (PageInput.h).

#include "platform/touch/PageInput.h"

#include <algorithm>
#include <cmath>

platform::touch::PageInput::PageInput(
  Mouse& mouse,
  const float slop
)
  : mMouse(mouse)
  , mSlop(slop)
{}

void platform::touch::PageInput::SetSlop(
  const float slop
)
{
  mSlop = slop;
}

void platform::touch::PageInput::Down(
  const int id,
  const float x,
  const float y,
  const Millis time,
  const bool first
)
{
  // First: a leave on its way counts as taken back, whatever this finger goes on to send.
  mMouse.Stay();
  if (first) {
    if (mState != State::kNone && mState != State::kSpent) {
      EndGesture();
    }
    FinishClick();
    mSecondId = -1;
    StartPending(id, x, y, time);
  } else if (mState == State::kPending || mState == State::kRested || mState == State::kRestedLong) {
    mMouse.StopTimer();
    mSecondId = id;
    mState = State::kTwo;
  }
}

float platform::touch::PageInput::StepSeconds(
  const Millis from,
  const Millis to
)
{
  return static_cast<float>((std::max)(kMinVelocityStepMilliseconds, to - from)) / 1000.0f;
}

void platform::touch::PageInput::StartPending(
  const int id,
  const float x,
  const float y,
  const Millis time
)
{
  mFirstId = id;
  mX = x;
  mY = y;
  mStartX = x;
  mStartY = y;
  mStartTime = time;
  mScrollTime = time;
  mVelocityY = 0;
  mPendingVelocityDy = 0;
  mMouse.Move(x, y);
  mMouse.LookForList(x, y);
  mMouse.StartTimer(kRestMilliseconds);
  mState = State::kPending;
}

void platform::touch::PageInput::Move(
  const int id,
  const float x,
  const float y
)
{
  if (id == mFirstId) {
    mX = x;
    mY = y;
  }
}

void platform::touch::PageInput::Moved(
  const Millis time
)
{
  switch (mState) {
  case State::kPending:
    if (BeyondSlop()) {
      mMouse.StopTimer();
      if (std::abs(mY - mStartY) >= std::abs(mX - mStartX)) {
        mMouse.Leave();
        mLastY = mY;
        mScrollTime = time;
        mPendingVelocityDy = 0;
        if (time > mStartTime) {
          mVelocityY = (mY - mStartY) / StepSeconds(mStartTime, time);
        } else {
          mVelocityY = 0;
        }
        mState = State::kScrolling;
      } else {
        StartDrag();
      }
    }
    break;
  case State::kRested:
  case State::kRestedLong:
    if (BeyondSlop()) {
      mMouse.StopTimer();
      StartDrag();
    }
    break;
  case State::kScrolling:
    if (mY != mLastY) {
      const float dy = mY - mLastY;
      mPendingVelocityDy += dy;
      if (time > mScrollTime) {
        const float seconds = StepSeconds(mScrollTime, time);
        const float alpha = 1.0f - std::exp(-seconds / kVelocityTimeConstant);
        mVelocityY += alpha * ((mPendingVelocityDy / seconds) - mVelocityY);
        mPendingVelocityDy = 0;
        mScrollTime = time;
      }
      mMouse.Scroll(dy);
      mLastY = mY;
    }
    break;
  case State::kDragging:
    mMouse.Move(mX, mY);
    break;
  default:
    break;
  }
}

bool platform::touch::PageInput::BeyondSlop() const
{
  return Hypot(mX - mStartX, mY - mStartY) > mSlop;
}

void platform::touch::PageInput::StartDrag()
{
  mMouse.Press(mStartX, mStartY);
  mMouse.Move(mX, mY);
  mState = State::kDragging;
}

void platform::touch::PageInput::Up(
  const int id,
  const Millis time,
  const bool last
)
{
  if (id == mFirstId) {
    switch (mState) {
    case State::kPending:
    case State::kRested:
      mMouse.StopTimer();
      Click(time);
      mState = State::kSpent;
      break;
    case State::kRestedLong:
      mMouse.RightClick(mStartX, mStartY);
      mState = State::kSpent;
      break;
    case State::kDragging:
      mMouse.Release(mX, mY);
      mState = State::kSpent;
      break;
    case State::kScrolling: {
      const bool moving = time >= mScrollTime && (time - mScrollTime) < kFlingMilliseconds;
      if (moving && time > mScrollTime) {
        const float seconds = StepSeconds(mScrollTime, time);
        const float alpha = 1.0f - std::exp(-seconds / kVelocityTimeConstant);
        mVelocityY += alpha * ((mPendingVelocityDy / seconds) - mVelocityY);
      }
      mMouse.ScrollEnd(moving ? kFlingSpeed * mVelocityY : 0.0f);
      mVelocityY = 0;
      mPendingVelocityDy = 0;
      mState = State::kSpent;
      break;
    }
    case State::kTwo:
      mState = State::kSpent;
      break;
    default:
      break;
    }
  }
  if (last) {
    mState = State::kNone;
    mFirstId = -1;
    mSecondId = -1;
    mMouse.LeaveSoon();
  }
}

void platform::touch::PageInput::Forget(
  const int id,
  const Millis time
)
{
  if (mState == State::kTwo && id == mSecondId) {
    mSecondId = -1;
    StartPending(mFirstId, mX, mY, time);
  } else if (id == mFirstId) {
    Cancel();
  }
}

void platform::touch::PageInput::Cancel()
{
  EndGesture();
  mMouse.LeaveSoon();
}

void platform::touch::PageInput::EndGesture()
{
  mMouse.StopTimer();
  if (mState == State::kDragging) {
    mMouse.Release(mX, mY);
  } else if (mState == State::kScrolling) {
    mMouse.ScrollEnd(0.0f);
  }
  mVelocityY = 0;
  mPendingVelocityDy = 0;
  FinishClick();
  mState = State::kSpent;
}

void platform::touch::PageInput::Timer()
{
  if (mState == State::kPending) {
    mState = State::kRested;
    mMouse.Held();
    mMouse.StartTimer(kRightClickMilliseconds - kRestMilliseconds);
  } else if (mState == State::kRested) {
    mState = State::kRestedLong;
    mMouse.Held();
  }
  FinishClick();
}

void platform::touch::PageInput::Click(
  const Millis time
)
{
  mClick.ClickedAt(mStartX, mStartY, time, mSlop);
  mClickWaits = true;
  const Millis rested = time - mStartTime;
  if (rested >= TouchInput::kSettleMilliseconds) {
    FinishClick();
  } else {
    mMouse.StartTimer(TouchInput::kSettleMilliseconds - rested);
  }
}

void platform::touch::PageInput::FinishClick()
{
  if (mClickWaits) {
    mMouse.StopTimer();
    mClickWaits = false;
    mMouse.Tap(mClick.X(), mClick.Y());
  }
}
