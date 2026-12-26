// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
// Added in our engine implementation (issue #480): the touch layer (TouchLayer.h, docs/playing/TOUCH_CONTROLS.md
// "Fingers as a mouse", "Griff"). It works in the window's pixels; Griff measures its gestures in millimetres of the
// glass, from the screen's short side the system gives (platform::window::touch::ScreenMillimetres).
//
// A finger on one of the pieces of Griff's that FAF's UI draws (Box, Plus, the undo's button, the draft's tick, its
// cross and the tick with Plus's +) is the piece's, never the map's: their boxes as FAF's UI placed them are the hit
// tests here. The engine's words for the layer (moho::griff::input::TakeSaid) and the menus' (moho::touch::menus) come
// in a task of their own after the task that had them, and the handle and the draft are read after each frame of the
// session's UI (Griff.cpp PlaceTask). The layer's timers are SDL's, whose callbacks put an event of the layer's in
// SDL's queue: they come on the main thread, in order with the fingers.

#include "moho/ui/TouchLayer.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <string>
#include <vector>

#include "scfa/core/utils/Logging.h"
#include "moho/lua/CScrLuaBinder.h"
#include "moho/ui/GriffInput.h"
#include "moho/ui/GriffShown.h"
#include "moho/ui/TouchMenus.h"
#include "moho/ui/TouchMouse.h"
#include "moho/ui/TouchWorldView.h"
#include "platform/sdl/TouchSdl.h"
#include "platform/touch/Covers.h"
#include "platform/touch/Draft.h"
#include "platform/touch/GriffHandle.h"
#include "platform/touch/ListDrag.h"
#include "platform/touch/Numbers.h"
#include "platform/touch/Opened.h"
#include "platform/touch/PageInput.h"
#include "platform/touch/Rail.h"
#include "platform/touch/Stroke.h"
#include "platform/touch/TouchInput.h"
#include "platform/touch/Undo.h"

// The window system's touch host (src/platform/sdl/TouchSdl.h).
namespace host = platform::window::touch;

namespace
{
  using platform::touch::Millis;
  using platform::touch::TouchInput;

  /// How far a finger's tap looks for a small control, and what counts as one.
  constexpr float kTapReachMm = 2.5f;
  constexpr float kTapSmallMm = 5;
  /// How far a finger may wander and still stay, for the mouse scheme and the menus: Android's touch slop, 8 of its
  /// density-independent pixels, which are a 160th of an inch.
  constexpr float kSlopMm = 25.4f * 8 / 160;
  /// How far a finger goes in the menus for a wheel's notch, on a list that only the wheel scrolls (TouchMenus.h
  /// kWheel). How far a notch moves a list is the list's own; this is about what one moves the launcher's lists of
  /// text, three of their lines, so that they keep up with the finger.
  constexpr float kWheelNotchMm = 5;
  /// Griff's handle, which FAF's UI draws (griffmap.lua): as large as FAF's order buttons, 48 of FAF's pixels at the
  /// HUD's factor, its arrow at a group elsewhere FAF's ping arrow, its middle on the handle's edge; how much further
  /// from its edge a finger is still on it, and its room from the selection's units' blueprint box, which is wider than
  /// their icons.
  constexpr double kHandleSide = 48;
  constexpr double kArrowSide = 52;
  constexpr double kHandleTouchMm = 1.5;
  constexpr double kHandleGapMm = 2;
  /// The label of what a stroke's lift gives (FAF's tooltip, griffmap.lua): this far above the finger, kept this far
  /// into the free map and below its top.
  constexpr float kLabelAboveMm = 14;
  constexpr float kLabelInMm = 7;
  constexpr float kLabelBelowTopMm = 2.5f;
  /// Griff's near misses: a tap picks one's own unit this far beside it, less with troops selected, so
  /// that a tap for a move beside one's own units does not take the selection from them.
  constexpr double kNearMm = 3.5;
  constexpr double kNearTroopsMm = 2;
  /// The camera's glide stops under this speed a second.
  constexpr double kGlideStopMm = 0.7;
  /// The draft: an extractor takes the free deposit within this of the finger.
  constexpr double kDepositMm = 5;
  /// Griff Enhanced: how far above a finger that rests in the draft its plan stands, clear of the fingertip; and how
  /// far beside an enemy or a wreck a finger is still on it, as far as beside one's own unit with no troops selected,
  /// which is also how far around it a further tap finds a unit of another kind.
  constexpr double kAimLiftMm = 12;
  constexpr double kPullMm = 3.5;
  constexpr double kCrowdMm = kNearMm;
  /// Griff Enhanced: how wide a lasso is at least; a narrower loop of the finger is a box's drag.
  constexpr double kLassoMm = 6;
  /// How near the view's edge a finger that draws or takes something along moves the map on: its half, from
  /// which on it goes at full speed, is where a fingertip is as it touches the edge.
  constexpr double kEdgeMm = 6;

  /// Whether the scheme is Griff, with or without what is being tried out in it.
  [[nodiscard]] constexpr bool IsGriff(
    const moho::touch::Scheme scheme
  )
  {
    return scheme == moho::touch::Scheme::kGriff || scheme == moho::touch::Scheme::kGriffEnhanced;
  }

  /// How long the undo's button's place stays covered after it went (Covers::Lingering), up to the game's check of a
  /// tap there: a finger meant for the button that comes down up to 400 ms late, and the tap's click a settle after its
  /// down.
  constexpr Millis kUndoCoverAfter = 600;
  /// The pieces FAF's UI draws (moho::griff::input::HudPlaces), in its order.
  constexpr int kBoxPiece = 0;
  constexpr int kPlusPiece = 1;
  constexpr int kUndoPiece = 2;
  constexpr int kTickPiece = 3;
  constexpr int kCrossPiece = 4;
  constexpr int kTickPlusPiece = 5;
  /// A stroke's numbers for FAF's UI (moho::griff::shown::kStroke): what lifting it gives, whether FAF's attack-move is
  /// armed, the label's place, how many places follow; then its start and its waypoints.
  constexpr int kStrokeHead = 5;
  [[nodiscard]] Millis Now()
  {
    return static_cast<Millis>(SDL_GetTicks());
  }

  /// An event's time on the layer's clock, SDL's.
  [[nodiscard]] Millis At(
    const Uint64 timestamp
  )
  {
    return static_cast<Millis>(timestamp / SDL_NS_PER_MS);
  }

  // --- The layer's timers --------------------------------------------------------------------------------------------

  enum TimerName : int
  {
    kTouchTimer,
    kPageTimer,
    kLeaveTimer,
    /// Every half second: a game that began or ended since, which no word of the game's says (TouchLayer's poll).
    kPollTimer,
    kTimers,
  };

  constexpr Millis kPollMilliseconds = 500;

  /// SDL's timers, which say their time by an event of the layer's in SDL's queue (`user.code` the timer, `user.data1`
  /// its round): a round stopped or started anew since counts for nothing when its event comes. The callback's pointer
  /// carries both, so nothing is left to free whether a timer fires or is taken back.
  class Timers
  {
  public:
    void Start(
      const int name,
      const Millis milliseconds
    )
    {
      Stop(name);
      Timer& timer = mTimers[static_cast<std::size_t>(name)];
      timer.round = NextRound();
      const Uint32 delay = static_cast<Uint32>(std::clamp<Millis>(milliseconds, 1, 60000));
      const std::uintptr_t said = static_cast<std::uintptr_t>(name) | static_cast<std::uintptr_t>(timer.round) << 8;
      timer.id = SDL_AddTimer(delay, &Fire, reinterpret_cast<void*>(said));
      if (timer.id == 0) {
        scfa::Warnf("Fingers: no timer: %s", SDL_GetError());
      }
    }

    void Stop(
      const int name
    )
    {
      Timer& timer = mTimers[static_cast<std::size_t>(name)];
      timer.round = NextRound();
      if (timer.id != 0) {
        // Whether or not it fired already, its round is over.
        (void)SDL_RemoveTimer(timer.id);
        timer.id = 0;
      }
    }

    [[nodiscard]] bool Running(
      const int name
    ) const
    {
      return mTimers[static_cast<std::size_t>(name)].id != 0;
    }

    /// The timer whose time came with `event`, or -1: none, or a round that is over.
    [[nodiscard]] int Came(
      const SDL_Event& event
    )
    {
      const auto said = reinterpret_cast<std::uintptr_t>(event.user.data1);
      const int name = static_cast<int>(said & 0xFF);
      if (name >= kTimers) {
        return -1;
      }
      Timer& timer = mTimers[static_cast<std::size_t>(name)];
      if (static_cast<std::uint32_t>(said >> 8) != timer.round) {
        return -1;
      }
      timer.id = 0;
      return name;
    }

    [[nodiscard]] static Uint32 EventType()
    {
      static const Uint32 type = SDL_RegisterEvents(1);
      return type;
    }

  private:
    struct Timer
    {
      SDL_TimerID id = 0;
      std::uint32_t round = 0;
    };

    /// A round no timer of any layer had before (24 bits, beside the timer's 8): an event of a layer's that went comes
    /// to nothing in the next.
    [[nodiscard]] static std::uint32_t NextRound()
    {
      static std::uint32_t round = 0;
      round = (round + 1) & 0xFFFFFF;
      return round == 0 ? NextRound() : round;
    }

    /// On SDL's timer thread: the time came.
    static Uint32 SDLCALL Fire(
      void* const said,
      SDL_TimerID,
      Uint32
    )
    {
      SDL_Event event;
      SDL_zero(event);
      event.type = EventType();
      event.user.data1 = said;
      (void)SDL_PushEvent(&event);
      return 0;
    }

    std::array<Timer, kTimers> mTimers{};
  };

  // --- The layer -----------------------------------------------------------------------------------------------------

  /// A finger on one of FAF's UI's pieces of Griff's, as the touch layer's view over it took it: the rail's buttons
  /// count while held and light by a tap (platform::touch::Rail), the others are pressed while the finger stays on them
  /// and act at its lift.
  struct PieceFinger
  {
    int piece = -1;
    float downX = 0;
    float downY = 0;
    bool moved = false;
    /// A tap target's press: the finger is on it.
    bool pressed = false;
  };

  /// A finger on the glass: the layer's (`id` its number for TouchInput or PageInput), or a piece's.
  struct Finger
  {
    SDL_FingerID sdl = 0;
    bool layers = true;
    int id = 0;
    PieceFinger piece;
  };

  class Layer;

  /// What a game's fingers do (TouchLayer's touch mouse): the layer's, by name.
  class GameMouse final : public TouchInput::Mouse
  {
  public:
    explicit GameMouse(
      Layer& layer
    )
      : mLayer(layer)
    {}

    void Move(float x, float y) override;
    void Button(int button, bool down, float x, float y) override;
    void RestPress(float x, float y) override;
    void Tap(float x, float y) override;
    void TapNearGhost(float fingerX, float fingerY, float ghostX, float ghostY) override;
    void StartLine(float x, float y) override;
    void CancelLine() override;
    void Wheel(int delta, float x, float y) override;
    void Held() override;
    bool Placing() override;
    void LeaveSoon() override;
    void Stay() override;
    void StartTimer(Millis milliseconds) override;
    void StopTimer() override;
    void GriffDown(float x, float y, bool box) override;
    void SmartTap(float x, float y, int rail, int step, float baseX, float baseY, int tap) override;
    void Ring(bool shown, float x, float y) override;
    void Deselect() override;
    void TwoAgain(float x, float y) override;
    bool OnGriff(float x, float y) override;
    std::uint64_t OnCircle(float x, float y) override;
    void TakeCircle(std::uint64_t circle) override;
    void GriffTap() override;
    void HandleRest(int rest) override;
    void Distribute() override;
    void Route(const float* xs, const float* ys, int count, int rail, bool patrol) override;
    void StrokeShown(
      const float* xs,
      const float* ys,
      int count,
      int mode,
      const float* waypointXs,
      const float* waypointYs,
      int waypoints
    ) override;
    [[nodiscard]] bool StrokeOnMap(float x, float y, float* xs, float* ys, int count) override;
    void StrokeHover(float x, float y) override;
    void StrokeGivenUp() override;
    int Rail() override;
    void RailUsed(int rail) override;
    void GriffDrag(float x, float y, float nowX, float nowY, bool rested, int rail, int drag) override;
    void GriffDragEnd(float x, float y, float velocityX, float velocityY) override;
    void GriffDragGiveUp(float x, float y) override;
    void RestTap(float x, float y, int rail) override;
    void GriffRest(float x, float y) override;
    void GriffRestGone() override;
    void Pinch(bool start, float x, float y, float distance) override;
    void PinchEnd(float velocityX, float velocityY) override;
    bool Drafting() override;
    int DraftPlan(float x, float y) override;
    bool DraftNewest(int plan) override;
    bool DraftOnDeposit(int plan) override;
    bool DraftPicksDeposit() override;
    void DraftTap(float x, float y, int plan) override;
    void DraftLine(int phase, float x, float y) override;
    void DraftMove(int phase, float fromX, float fromY, float x, float y) override;
    void DraftAim(int phase, float x, float y) override;
    void DraftRest(float x, float y, int rest) override;
    void DraftBox(int phase, float x0, float y0, float x1, float y1) override;
    void DraftDrop() override;
    bool Clicking() override;
    int ClickRuns() override;

  private:
    Layer& mLayer;
  };

  /// What the menus' fingers do (TouchLayer's page mouse).
  class PageMouse final : public platform::touch::PageInput::Mouse
  {
  public:
    explicit PageMouse(
      Layer& layer
    )
      : mLayer(layer)
    {}

    void Move(float x, float y) override;
    void Press(float x, float y) override;
    void Release(float x, float y) override;
    void Tap(float x, float y) override;
    void RightClick(float x, float y) override;
    void LookForList(float x, float y) override;
    void Scroll(float dy) override;
    void ScrollEnd(float velocityY) override;
    void Held() override;
    void Leave() override;
    void LeaveSoon() override;
    void Stay() override;
    void StartTimer(Millis milliseconds) override;
    void StopTimer() override;

  private:
    Layer& mLayer;
  };

  class Layer
  {
  public:
    Layer(
      const int pictureWidth,
      const int pictureHeight,
      const float screenMm,
      const moho::touch::Scheme scheme
    )
      : mScreenMm(screenMm)
      , mGriff(IsGriff(scheme))
      , mEnhanced(scheme == moho::touch::Scheme::kGriffEnhanced)
      , mPictureWidth(pictureWidth)
      , mPictureHeight(pictureHeight)
      , mGameMouse(*this)
      , mPageMouse(*this)
      , mTouch(mGameMouse, kSlopMm * Millimetre())
      , mPage(mPageMouse, kSlopMm * Millimetre())
    {
      mTouch.SetGriff(mGriff);
      mTouch.SetMillimetre(Millimetre());
      mTouch.SetScreen(static_cast<float>(pictureWidth), static_cast<float>(pictureHeight));
      mTimers.Start(kPollTimer, kPollMilliseconds);
      if (mGriff) {
        // Griff on from the start: Griff's Lua makes its pieces in FAF's UI only where Griff is wanted as the game's UI
        // is made. A game's start sets the sizes anew, at its HUD's factor (PollGriff).
        SetGriff();
      }
    }

    Layer(const Layer&) = delete;
    Layer& operator=(const Layer&) = delete;

    /// The layer goes, as its scheme does: nothing of it stays held or shown, and Griff is off.
    ~Layer()
    {
      Release();
      // The gesture's end asked for the pointer to leave, by the leave timer, which goes with the layer: it leaves now.
      const bool leaving = mTimers.Running(kLeaveTimer);
      mTimers.Stop(kTouchTimer);
      mTimers.Stop(kPageTimer);
      mTimers.Stop(kLeaveTimer);
      mTimers.Stop(kPollTimer);
      if (leaving) {
        moho::touch::mouse::PointerLeave();
      }
      for (const moho::griff::shown::Piece piece :
           {moho::griff::shown::kHandle,
            moho::griff::shown::kRing,
            moho::griff::shown::kStroke,
            moho::griff::shown::kBox}) {
        moho::griff::shown::Set(piece, {});
      }
      if (mGriff) {
        // Griff's draft goes with it: nothing would be left to place it or drop it.
        moho::griff::input::DraftDrop();
        moho::griff::input::SetGriff(false, moho::griff::input::Sizes{});
      }
    }

    /// The picture's size now: Griff's millimetre and sizes follow it.
    void Picture(
      const int width,
      const int height
    )
    {
      if (width == mPictureWidth && height == mPictureHeight) {
        return;
      }
      mPictureWidth = width;
      mPictureHeight = height;
      mTouch.SetMillimetre(Millimetre());
      // The slops are the picture's pixels, which a mm on the glass now has more or fewer of.
      mTouch.SetSlop(kSlopMm * Millimetre());
      mPage.SetSlop(kSlopMm * Millimetre());
      mTouch.SetScreen(static_cast<float>(width), static_cast<float>(height));
      if (mGriff && mGriffPolling) {
        SetGriff();
      }
    }

    /// All of a move's fingers are in, as the system marks it (platform::window::touch::MarkMoveDone): the layer takes
    /// them together.
    void MovesDone()
    {
      FlushMove();
    }

    /// The finger whose lift comes next was a palm the system took back (platform::window::touch::MarkPalm): it is
    /// forgotten, not lifted.
    void Palm(
      const SDL_FingerID sdl
    )
    {
      if (Find(sdl) != nullptr) {
        mPalms.push_back(sdl);
      }
    }

    /// A finger came down, at `time`, in the picture's pixels.
    void FingerDown(
      const SDL_FingerID sdl,
      const float x,
      const float y,
      const Millis time
    )
    {
      FlushMove();
      FollowGame();
      Finger finger;
      finger.sdl = sdl;
      const bool onMenu =
        mInGame && moho::touch::menus::InMenuBox(static_cast<float>(PictureX(x)), static_cast<float>(PictureY(y)));
      const int piece = mGriff && mInGame && !onMenu ? PieceAt(x, y, time) : -1;
      if (piece >= 0) {
        finger.layers = false;
        finger.piece.piece = piece;
        finger.piece.downX = x;
        finger.piece.downY = y;
        mFingers.push_back(finger);
        PieceDown(mFingers.back().piece, time);
        return;
      }
      const bool first = LayersDown() == 0;
      if (first) {
        // A game's start or end changes whose they are, not under them.
        // A gesture started inside an open in-game dialog/panel uses menu fingers (tap, slider drag, scroll/fling).
        mLayer = (mInGame && !onMenu) ? &mTouch : static_cast<platform::touch::Fingers*>(&mPage);
        mCanceled = false;
      }
      finger.id = mNextId;
      mNextId = (mNextId + 1) & 0xFFFF;
      mFingers.push_back(finger);
      mLayer->Down(finger.id, x, y, time, first);
    }

    void FingerMoved(
      const SDL_FingerID sdl,
      const float x,
      const float y,
      const Millis time
    )
    {
      Finger* const finger = Find(sdl);
      if (finger == nullptr) {
        return;
      }
      if (!finger->layers) {
        PieceMoved(finger->piece, x, y);
        return;
      }
      mLayer->Move(finger->id, x, y);
      // SDL gives one motion a finger: where the system marks a move's end the layer takes its fingers together, as the
      // system gave them (Fingers::Moved); else each one on its own.
      if (host::MovesMarked()) {
        mMovePending = true;
        mMoveTime = time;
      } else {
        mLayer->Moved(time);
      }
    }

    void FingerUp(
      const SDL_FingerID sdl,
      const float x,
      const float y,
      const Millis time
    )
    {
      mLiftedAt = time;
      FlushMove();
      Finger* const found = Find(sdl);
      if (found == nullptr) {
        return;
      }
      Finger finger = *found;
      Forget(sdl);
      const bool palm = TakePalm(sdl);
      if (!finger.layers) {
        PieceUp(finger.piece, x, y, time, palm);
        return;
      }
      if (!palm) {
        mLayer->Up(finger.id, time, LayersDown() == 0);
      } else if (LayersDown() > 0) {
        mLayer->Forget(finger.id, time);
      } else {
        // No finger of the gesture is left: it ends as the system's.
        mLayer->Cancel();
      }
    }

    /// The system took a finger: the layer's gesture ends, as a canceled MotionEvent ended it, once for all its
    /// fingers.
    void FingerCanceled(
      const SDL_FingerID sdl,
      const Millis time
    )
    {
      mLiftedAt = time;
      Finger* const found = Find(sdl);
      if (found == nullptr) {
        return;
      }
      Finger finger = *found;
      Forget(sdl);
      (void)TakePalm(sdl);
      mMovePending = false;
      if (!finger.layers) {
        PieceUp(finger.piece, finger.piece.downX, finger.piece.downY, time, true);
        return;
      }
      if (!mCanceled) {
        mCanceled = true;
        mLayer->Cancel();
      }
    }

    /// In the back: the fingers' gesture ends, and so do the rail and the frames' reading.
    void Release()
    {
      if (LayersDown() > 0) {
        mLayer->Cancel();
      }
      mFingers.clear();
      mCanceled = false;
      mMovePending = false;
      mPalms.clear();
      if (mGriff) {
        ReleaseRail();
        PollGriff(false);
      }
    }

    /// The move that waits for its mark (MovesDone), before what comes after it.
    void FlushMove()
    {
      if (mMovePending) {
        mMovePending = false;
        mLayer->Moved(mMoveTime);
      }
    }

    /// Whether the system said that this finger's lift is a palm's; it says so once.
    bool TakePalm(
      const SDL_FingerID sdl
    )
    {
      const auto palm = std::find(mPalms.begin(), mPalms.end(), sdl);
      if (palm == mPalms.end()) {
        return false;
      }
      mPalms.erase(palm);
      return true;
    }

    /// In front again: a game's frames are read again.
    void Resume()
    {
      if (mGriff && mInGame) {
        PollGriff(true);
      }
    }

    void Timer(
      const int name
    )
    {
      switch (name) {
      case kTouchTimer:
        mTouch.Timer();
        break;
      case kPageTimer:
        mPage.Timer();
        break;
      case kLeaveTimer:
        moho::touch::mouse::PointerLeaveAfterLift(mLiftedAt);
        break;
      case kPollTimer:
        FollowGame();
        mTimers.Start(kPollTimer, kPollMilliseconds);
        break;
      default:
        break;
      }
    }

    /// What the engine and FAF's Lua said, and, while a game's frames are read, the handle and the draft as the last
    /// frame placed them.
    void Read()
    {
      FollowGame();
      if (mGriff) {
        ReadGriffSaid();
      }
      PassDrag();
      if (mGriffPolling) {
        ReadGriff();
        mTouch.Frame(Now());
      }
    }

    // --- What the mice ask, by name ----------------------------------------------------------------------------------

    /// A place in the picture's whole pixels.
    [[nodiscard]] static int PictureX(
      const float x
    )
    {
      return platform::touch::Round(x);
    }

    [[nodiscard]] static int PictureY(
      const float y
    )
    {
      return platform::touch::Round(y);
    }

    /// A finger's place in the picture, with Griff never on its edge: FAF scrolls the view while its cursor is on the
    /// window's edge pixel (ui_ScreenEdgeScrollView).
    [[nodiscard]] int FingerX(
      const float x
    ) const
    {
      const int place = PictureX(x);
      return mGriff ? std::max(1, std::min(mPictureWidth - 2, place)) : place;
    }

    [[nodiscard]] int FingerY(
      const float y
    ) const
    {
      const int place = PictureY(y);
      return mGriff ? std::max(1, std::min(mPictureHeight - 2, place)) : place;
    }

    /// Whether a place is in the picture: a stroke's may be beyond its edges, where the map went on.
    [[nodiscard]] bool InPicture(
      const float x,
      const float y
    ) const
    {
      return x >= 0 && y >= 0 && x <= static_cast<float>(mPictureWidth) && y <= static_cast<float>(mPictureHeight);
    }

    /// This many mm on the glass in the picture's pixels.
    [[nodiscard]] int PictureMm(
      const double mm
    ) const
    {
      return static_cast<int>(std::lround(mm * mPictureHeight / mScreenMm));
    }

    /// The picture's pixels in a mm on the glass.
    [[nodiscard]] float Millimetre() const
    {
      return static_cast<float>(std::min(mPictureWidth, mPictureHeight)) / mScreenMm;
    }

    Timers& TimersOf()
    {
      return mTimers;
    }

    void LeaveSoon()
    {
      mTimers.Start(kLeaveTimer, TouchInput::kLeaveMilliseconds);
    }

    void Stay()
    {
      mTimers.Stop(kLeaveTimer);
      moho::touch::mouse::PointerStay();
    }

    [[nodiscard]] int RailCounting() const
    {
      return mRail.Counting(Now());
    }

    void RailUsed(
      const int rail
    )
    {
      mRail.Used(rail);
      ShowRail();
    }

    [[nodiscard]] bool Enhanced() const
    {
      return mEnhanced;
    }

    /// Griff: whether the handle over the selection is under this place, as the last frame placed it. With Box the
    /// handle steps aside, for a box that starts under it.
    [[nodiscard]] bool OnHandle(
      const float x,
      const float y
    )
    {
      ReadGriff();
      return mHandle.Shown() && (RailCounting() & TouchInput::kRailBox) == 0 &&
        platform::touch::Hypot(x - mHandle.X(), y - mHandle.Y()) <= HandleRadius() + kHandleTouchMm * Millimetre();
    }

    /// Griff Enhanced: the group whose circle is under this place, 0 for none.
    [[nodiscard]] std::uint64_t CircleAt(
      const float x,
      const float y
    ) const
    {
      return mGriffPolling ? moho::griff::input::CircleAt(PictureX(x), PictureY(y)) : 0;
    }

    /// Griff Enhanced: this group is the selection; the handle of the one before goes now, as a stroke would keep it.
    void TakeCircle(
      const std::uint64_t circle
    )
    {
      mHandle.Drop();
      ShowHandle();
      moho::griff::input::TakeCircle(circle);
    }

    /// Griff: a stroke is drawn (count > 0) or gone, for FAF's UI to draw.
    void StrokeShown(
      const float* const xs,
      const float* const ys,
      const int count,
      const int mode,
      const float* const waypointXs,
      const float* const waypointYs,
      const int waypoints
    )
    {
      if (mHandle.Stroke(count > 0)) {
        // A new stroke: the handle stays where it began, and only the game's answers for this one count.
        mStrokeEnd = 0;
      }
      ShowStroke(xs, ys, count, mode, waypointXs, waypointYs, waypoints);
    }

    [[nodiscard]] int StrokeNumber() const
    {
      return mHandle.StrokeNumber();
    }

    /// A piece of one place for FAF's UI: there, or none.
    void ShowPiece(
      const moho::griff::shown::Piece piece,
      const bool shown,
      const float x,
      const float y
    )
    {
      moho::griff::shown::Set(
        piece,
        shown ? std::vector<float>{static_cast<float>(PictureX(x)), static_cast<float>(PictureY(y))}
              : std::vector<float>{}
      );
    }

    [[nodiscard]] const platform::touch::Draft& DraftNow()
    {
      ReadDraft();
      return mDraft;
    }

    [[nodiscard]] const platform::touch::Draft& DraftRead() const
    {
      return mDraft;
    }

    /// What a finger has gone in the menus, for the list under it or the page.
    void Scroll(
      const float dy
    )
    {
      mUnsentDrag += dy;
      PassDrag();
    }

    void ScrollEnd(
      const float velocityY
    )
    {
      mHasPendingFling = true;
      mPendingFling = velocityY;
      PassDrag();
    }

    void LookForList(
      const float x,
      const float y
    )
    {
      mUnsentDrag = 0;
      mHasPendingFling = false;
      mPendingFling = 0;
      mWheelDrag = platform::touch::list_drag::WheelDrag{};
      mListX = PictureX(x);
      mListY = PictureY(y);
      moho::touch::menus::LookForList(mListX, mListY);
    }

  private:
    /// The HUD's factor as FAF's Lua said it, 1 before it says.
    [[nodiscard]] static double HudFactor()
    {
      const float factor = moho::touch::menus::HudFactor();
      return factor > 0 ? factor : 1;
    }

    /// The handle's radius: half an order button of FAF's at the HUD's factor.
    [[nodiscard]] float HandleRadius() const
    {
      return static_cast<float>(kHandleSide / 2 * HudFactor());
    }

    /// Griff's sizes in the picture's pixels, by which the engine places the handle, helps taps, picks units beside
    /// them, stops the camera's glide and finds a deposit for the draft's extractor.
    void SetGriff()
    {
      const double pixels = mPictureHeight / static_cast<double>(mScreenMm);
      const double factor = HudFactor();
      const double radius = kHandleSide / 2 * factor;
      moho::griff::input::Sizes sizes;
      sizes.radius = static_cast<float>(radius);
      sizes.touchRadius = static_cast<float>(radius + kHandleTouchMm * pixels);
      sizes.gap = static_cast<float>(kHandleGapMm * pixels);
      sizes.arrowReach = static_cast<float>(radius + kArrowSide / 2 * factor);
      sizes.tapReach = static_cast<float>(kTapReachMm * pixels);
      sizes.tapSmallSide = static_cast<float>(kTapSmallMm * pixels);
      sizes.nearReach = static_cast<float>(kNearMm * pixels);
      sizes.nearReachWithTroops = static_cast<float>(kNearTroopsMm * pixels);
      sizes.glideStop = static_cast<float>(kGlideStopMm * pixels);
      sizes.depositReach = static_cast<float>(kDepositMm * pixels);
      if (mEnhanced) {
        sizes.aimLift = static_cast<float>(kAimLiftMm * pixels);
        sizes.pull = static_cast<float>(kPullMm * pixels);
        sizes.lasso = static_cast<float>(kLassoMm * pixels);
        sizes.dragsWaypoints = true;
        sizes.drawsFromGroups = true;
        sizes.crowdReach = static_cast<float>(kCrowdMm * pixels);
        sizes.edge = static_cast<float>(kEdgeMm * pixels);
      }
      moho::griff::input::SetGriff(true, sizes);
    }

    // --- Fingers -----------------------------------------------------------------------------------------------------

    [[nodiscard]] Finger* Find(
      const SDL_FingerID sdl
    )
    {
      const auto at = std::find_if(mFingers.begin(), mFingers.end(), [sdl](const Finger& finger) {
        return finger.sdl == sdl;
      });
      return at != mFingers.end() ? &*at : nullptr;
    }

    void Forget(
      const SDL_FingerID sdl
    )
    {
      std::erase_if(mFingers, [sdl](const Finger& finger) {
        return finger.sdl == sdl;
      });
    }

    [[nodiscard]] int LayersDown() const
    {
      return static_cast<int>(std::count_if(mFingers.begin(), mFingers.end(), [](const Finger& finger) {
        return finger.layers;
      }));
    }

    // --- FAF's UI's pieces of Griff's (griffhud.lua) -----------------------------------------------------------------

    [[nodiscard]] std::size_t PieceAt(
      const int piece
    ) const
    {
      return static_cast<std::size_t>(piece * moho::griff::input::kHudPiece);
    }

    /// Whether piece `piece` takes fingers now: wanted, placed by FAF's UI, and not aside under something the player
    /// opened of FAF's or with FAF's UI hidden.
    [[nodiscard]] bool PieceTakes(
      const int piece,
      const Millis time
    ) const
    {
      return PieceKnown(piece) && mHudPlaces[PieceAt(piece) + 4] == 0 && PieceWanted(piece, time);
    }

    /// Wanted in a game: the rail always, the undo's button while its time runs or its undo waits, the tick while the
    /// draft is open, the cross also while Griff's Esc has something to put away. The tick with Plus's + while the
    /// draft is open, where griffhud.lua shows it: it says the piece aside where it does not, as only it knows the
    /// builders' orders.
    [[nodiscard]] bool PieceWanted(
      const int piece,
      const Millis time
    ) const
    {
      if (!mInGame) {
        return false;
      }
      switch (piece) {
      case kBoxPiece:
      case kPlusPiece:
        return true;
      case kUndoPiece:
        return mUndo.Showing(time);
      case kTickPiece:
      case kTickPlusPiece:
        return mDraft.Open();
      case kCrossPiece:
        return mDraft.Open() || moho::griff::input::Escapes();
      default:
        return false;
      }
    }

    [[nodiscard]] bool PieceKnown(
      const int piece
    ) const
    {
      const std::size_t at = PieceAt(piece);
      return mHudPlaces[at + 2] > mHudPlaces[at] && mHudPlaces[at + 3] > mHudPlaces[at + 1];
    }

    /// Whether this place is on the piece, or `margin` beside it.
    [[nodiscard]] bool OnPiece(
      const int piece,
      const float x,
      const float y,
      const float margin = 0
    ) const
    {
      const std::size_t at = PieceAt(piece);
      const float px = static_cast<float>(PictureX(x));
      const float py = static_cast<float>(PictureY(y));
      return px >= mHudPlaces[at] - margin && px < mHudPlaces[at + 2] + margin && py >= mHudPlaces[at + 1] - margin &&
        py < mHudPlaces[at + 3] + margin;
    }

    /// The piece a finger down here takes, the last drawn first; -1: none.
    [[nodiscard]] int PieceAt(
      const float x,
      const float y,
      const Millis time
    )
    {
      mHudPlaces = moho::griff::input::HudPlaces();
      for (int piece = moho::griff::input::kHudPieces - 1; piece >= 0; --piece) {
        if (PieceTakes(piece, time) && OnPiece(piece, x, y)) {
          return piece;
        }
      }
      return -1;
    }

    [[nodiscard]] static int RailBit(
      const int piece
    )
    {
      return piece == kBoxPiece ? TouchInput::kRailBox : piece == kPlusPiece ? TouchInput::kRailQueue : 0;
    }

    void PieceDown(
      PieceFinger& finger,
      const Millis time
    )
    {
      if (const int bit = RailBit(finger.piece); bit != 0) {
        // While Griff's own clicks run the finger rests, as on the map: a held Plus would be Shift between them. A
        // second finger on a held button is no press of its own.
        if (!mRail.Held(bit) && !moho::griff::input::Clicking()) {
          mRail.Press(bit, time);
          if (bit == TouchInput::kRailQueue) {
            moho::griff::input::HoldShift(true);
          }
        }
        ShowRail();
        return;
      }
      finger.pressed = true;
      PlaceHud();
    }

    void PieceMoved(
      PieceFinger& finger,
      const float x,
      const float y
    )
    {
      if (RailBit(finger.piece) != 0) {
        // Griff's slop, as for its gestures on the map: a thumb that wobbles on the rail still taps.
        finger.moved |=
          platform::touch::Hypot(x - finger.downX, y - finger.downY) > TouchInput::kGriffSlopMm * Millimetre();
        return;
      }
      // A view's press goes once the finger leaves it by more than the slop, and does not come back.
      if (finger.pressed && !OnPiece(finger.piece, x, y, kSlopMm * Millimetre())) {
        finger.pressed = false;
        PlaceHud();
      }
    }

    void PieceUp(
      PieceFinger& finger,
      const float x,
      const float y,
      const Millis time,
      const bool canceled
    )
    {
      if (const int bit = RailBit(finger.piece); bit != 0) {
        if (mRail.Held(bit) && !RailHeldByOther(finger)) {
          if (canceled) {
            mRail.Cancel(bit);
          } else {
            mRail.Release(bit, time, !finger.moved && OnPiece(finger.piece, x, y));
          }
          if (bit == TouchInput::kRailQueue) {
            moho::griff::input::HoldShift(false);
          }
        }
        ShowRail();
        return;
      }
      const bool clicked = finger.pressed && !canceled;
      finger.pressed = false;
      if (clicked) {
        PieceClicked(finger.piece, time);
      }
      PlaceHud();
    }

    /// Whether another finger, which came first, still holds the rail's button of this one: its lift is the button's.
    [[nodiscard]] bool RailHeldByOther(
      const PieceFinger& finger
    ) const
    {
      return std::any_of(mFingers.begin(), mFingers.end(), [&finger](const Finger& other) {
        return !other.layers && other.piece.piece == finger.piece && &other.piece != &finger;
      });
    }

    void PieceClicked(
      const int piece,
      const Millis time
    )
    {
      switch (piece) {
      case kUndoPiece:
        Undo(time);
        break;
      case kTickPiece:
        // With Plus counting, held or lit, every plan is appended to what the builders do; the game says what it
        // used.
        moho::griff::input::DraftCommit((mRail.Counting(time) & TouchInput::kRailQueue) != 0);
        break;
      case kTickPlusPiece:
        // The tick with Plus, in one tap: every plan is appended to what the builders do.
        moho::griff::input::DraftCommit(true);
        break;
      case kCrossPiece:
        // Griff's Esc: the draft, else the armed command mode, else the selection goes.
        moho::griff::input::Escape();
        break;
      default:
        break;
      }
    }

    /// The undo's button was tapped: the game takes its record back, and the next tap climbs no ladder from an order
    /// undone. Not while Griff's own clicks run: the finger rests, as on the map.
    void Undo(
      const Millis time
    )
    {
      if (moho::griff::input::Clicking()) {
        return;
      }
      const int record = mUndo.Tap(time);
      if (record != 0) {
        moho::griff::input::Undo(record);
        mTouch.ClearLadder();
      }
    }

    [[nodiscard]] bool PiecePressed(
      const int piece
    ) const
    {
      return std::any_of(mFingers.begin(), mFingers.end(), [piece](const Finger& finger) {
        return !finger.layers && finger.piece.piece == piece && finger.piece.pressed;
      });
    }

    /// How the rail's buttons and the pieces look, held or lit, and the undo's button, for FAF's UI to draw them; the
    /// undo's lingering cover for the game (TouchLayer's placeHud and setGriffCovers).
    void PlaceHud()
    {
      if (!mGriff) {
        return;
      }
      const Millis now = Now();
      const bool undoWanted = PieceWanted(kUndoPiece, now);
      int undo = moho::griff::input::kHudUndoNone;
      if (undoWanted) {
        undo = mUndo.Waiting() ? moho::griff::input::kHudUndoWaiting : moho::griff::input::kHudUndoOffered;
      }
      const int held = (PiecePressed(kTickPiece) ? moho::griff::input::kHudHeldTick : 0) |
        (PiecePressed(kCrossPiece) ? moho::griff::input::kHudHeldCross : 0) |
        (PiecePressed(kUndoPiece) ? moho::griff::input::kHudHeldUndo : 0) |
        (PiecePressed(kTickPlusPiece) ? moho::griff::input::kHudHeldTickPlus : 0);
      moho::griff::input::SetHud(
        mRail.Look(TouchInput::kRailBox) | mRail.Look(TouchInput::kRailQueue) << 2 | held, undo, mUndo.Left(now)
      );
      SetCovers(now, undoWanted);
    }

    /// The undo's button's cover, while it shows and a moment after; where something the player opened of FAF's lies,
    /// it goes at once.
    void SetCovers(
      const Millis now,
      const bool undoWanted
    )
    {
      const std::array<int, 4>& was = mUndoCover.Box();
      if (
        mOpened.Under(
          static_cast<float>(was[0]), static_cast<float>(was[1]), static_cast<float>(was[2]), static_cast<float>(was[3])
        )
      ) {
        mUndoCover.Forget();
      }
      const std::size_t at = PieceAt(kUndoPiece);
      const bool shown = undoWanted && PieceKnown(kUndoPiece) && mHudPlaces[at + 4] == 0;
      mCovers.Begin();
      mCovers.Piece(
        mUndoCover,
        shown,
        static_cast<int>(mHudPlaces[at]),
        static_cast<int>(mHudPlaces[at + 1]),
        static_cast<int>(mHudPlaces[at + 2]),
        static_cast<int>(mHudPlaces[at + 3]),
        now
      );
      if (mCovers.End()) {
        moho::griff::input::SetCovers(mCovers.Boxes().data(), mCovers.Count());
      }
    }

    /// The rail as it is: the handle's look by the buttons held or lit, and how each button looks for FAF's UI.
    void ShowRail()
    {
      if (mGriff) {
        ShowHandle();
        PlaceHud();
      }
    }

    /// The rail put away, and with Plus the Shift it holds: nothing is held where no finger can let go of it.
    void ReleaseRail()
    {
      if (mRail.Held(TouchInput::kRailQueue)) {
        moho::griff::input::HoldShift(false);
      }
      mRail.Clear();
      ShowRail();
    }

    // --- Griff's frame -----------------------------------------------------------------------------------------------

    /// The fingers are the game's while a game is on that wants them, the menus' otherwise: before a game, on its score
    /// screen, and in a game shown behind the menus; the game's pieces follow.
    void FollowGame()
    {
      const bool inGame = moho::UI_GamePlaying() && !moho::touch::menus::MenuFingers();
      if (inGame == mInGame) {
        return;
      }
      mInGame = inGame;
      scfa::Logf("Touch: the fingers are %s", inGame ? "the game's" : "the menus'");
      if (mGriff) {
        if (!inGame) {
          ReleaseRail();
        }
        PollGriff(inGame);
        PlaceHud();
      }
    }

    /// While a game is on, the handle follows the selection each frame. Without the frames the undo goes with its
    /// record: a dialog over the game, or the game's end.
    void PollGriff(
      const bool on
    )
    {
      if (on == mGriffPolling) {
        return;
      }
      mGriffPolling = on;
      if (on) {
        // The HUD's factor as the game has it now, which the user's UI scale may have changed: the handle's size
        // follows it.
        SetGriff();
      } else {
        mUndo.Clear();
        ReadGriff();
      }
    }

    /// The handle as the last frame placed it, while a game's frames are read; while a stroke is drawn it stays where
    /// the stroke began, and with the frames it goes (platform::touch::GriffHandle).
    void ReadGriff()
    {
      if (mGriffPolling) {
        mHandleRead = moho::griff::input::HandleNow();
      }
      const std::vector<float> opened = mGriffPolling ? moho::griff::input::Opened() : std::vector<float>{};
      mOpened.Update(opened.data(), static_cast<int>(opened.size()));
      ReadDraft();
      mHudPlaces = moho::griff::input::HudPlaces();
      PlaceHud();
      // While the draft is open there is no handle: no stroke starts.
      const bool shown = mGriffPolling && mHandleRead.shown && !mDraft.Open();
      if (!mHandle.Place(mGriffPolling, shown, mHandleRead.x, mHandleRead.y)) {
        if (mHandleRead.stroke == mHandle.StrokeNumber() && mHandleRead.strokeEnd != mStrokeEnd) {
          mStrokeEnd = mHandleRead.strokeEnd;
          SayStroke();
        }
        return;
      }
      mFreeLeft = mHandleRead.freeLeft;
      mFreeTop = mHandleRead.freeTop;
      mFreeRight = mHandleRead.freeRight;
      ShowHandle();
    }

    /// The draft as the game shows it now, which a finger's place is told by.
    void ReadDraft()
    {
      const std::vector<float> shown = mGriffPolling ? moho::griff::input::DraftShown() : std::vector<float>{};
      (void)mDraft.Update(shown.data(), static_cast<int>(shown.size()));
    }

    /// The handle as the screen keeps it, for FAF's UI to draw it, where that changed: its middle, its group's middle
    /// and count, whether it points at its group from elsewhere, and whether Box is lit, for which it steps aside.
    void ShowHandle()
    {
      std::vector<float> values;
      if (mHandle.Shown()) {
        values = {
          static_cast<float>(PictureX(mHandle.X())),
          static_cast<float>(PictureY(mHandle.Y())),
          mHandleRead.groupX,
          mHandleRead.groupY,
          static_cast<float>(mHandleRead.count),
          mHandleRead.off ? 1.0f : 0.0f,
          (mRail.Shown() & TouchInput::kRailBox) != 0 ? 1.0f : 0.0f,
        };
      }
      if (values != mHandleSaid) {
        mHandleSaid = values;
        moho::griff::shown::Set(moho::griff::shown::kHandle, std::move(values));
      }
    }

    /// The stroke a finger draws (count 0: none), what lifting it now gives and the waypoints that would be ordered,
    /// for FAF's UI to draw as FAF's command graph will draw the route: where the stroke began, then each waypoint.
    void ShowStroke(
      const float* const xs,
      const float* const ys,
      const int count,
      const int mode,
      const float* const waypointXs,
      const float* const waypointYs,
      const int waypoints
    )
    {
      const bool labelAlone = mode == platform::touch::stroke::kDistribute && count > 0;
      if (!labelAlone && (count < 2 || waypoints < 1)) {
        mStrokeShown.clear();
        moho::griff::shown::Set(moho::griff::shown::kStroke, {});
        return;
      }
      mStrokeMode = mode;
      mStrokeEndX = xs[count - 1];
      mStrokeEndY = ys[count - 1];
      mStrokeShown.assign(kStrokeHead, 0);
      mStrokeShown[4] = static_cast<float>(1 + waypoints);
      mStrokeShown.push_back(static_cast<float>(PictureX(xs[0])));
      mStrokeShown.push_back(static_cast<float>(PictureY(ys[0])));
      for (int point = 0; point < waypoints; ++point) {
        mStrokeShown.push_back(static_cast<float>(PictureX(waypointXs[point])));
        mStrokeShown.push_back(static_cast<float>(PictureY(waypointYs[point])));
      }
      SayStroke();
    }

    /// The stroke as it is, with what lifting it gives by what its end is on, and its label's place: above the finger,
    /// which covers what is under it, kept on the free map where it is known and wide enough.
    void SayStroke()
    {
      if (mStrokeShown.empty()) {
        return;
      }
      const float pixels = Millimetre();
      const float left = mFreeLeft + kLabelInMm * pixels;
      const float right = mFreeRight - kLabelInMm * pixels;
      const float x = left <= right ? std::max(left, std::min(right, mStrokeEndX)) : mStrokeEndX;
      const float y = std::max(mStrokeEndY - kLabelAboveMm * pixels, mFreeTop + kLabelBelowTopMm * pixels);
      mStrokeShown[0] = static_cast<float>(platform::touch::stroke::Meaning(mStrokeEnd, mStrokeMode));
      mStrokeShown[1] = (mStrokeEnd & platform::touch::stroke::kEndAttackMove) != 0 ? 1.0f : 0.0f;
      mStrokeShown[2] = static_cast<float>(PictureX(x));
      mStrokeShown[3] = static_cast<float>(PictureY(y));
      moho::griff::shown::Set(moho::griff::shown::kStroke, mStrokeShown);
    }

    /// What the game said of Griff's taps, drags, orders and draft: the rail's buttons a Box tap or a tick used, the
    /// tap ladder's answers, a drag it made a pan of, a group stored, an undo's record and its end.
    void ReadGriffSaid()
    {
      for (const std::array<int, 3>& said : moho::griff::input::TakeSaid()) {
        switch (said[0]) {
        case moho::griff::input::kSaidTap:
          mTouch.TapAnswered(said[1], said[2] & 0xFF);
          if ((said[2] >> 8) != 0) {
            RailUsed(said[2] >> 8);
          }
          break;
        case moho::griff::input::kSaidPan:
          // A second finger that waited for the word becomes one now, on the fingers' clock.
          mTouch.Panned(said[1], Now());
          break;
        case moho::griff::input::kSaidFormation:
          mTouch.Formation(said[1]);
          break;
        case moho::griff::input::kSaidDraftRest:
          if (said[2] != 0) {
            mTouch.DraftRestOnUi(said[1]);
          }
          break;
        case moho::griff::input::kSaidDistributes:
          if (said[2] != 0) {
            mTouch.Distributes(said[1]);
          }
          break;
        case moho::griff::input::kSaidGroupStored:
          // A group stored buzzes once: as the ring of the rest that stored it came, or now.
          if (mTouch.StoreBuzzes()) {
            host::Buzz();
          }
          break;
        case moho::griff::input::kSaidCommitted:
          // The tick's last click left the pointer on the map, which a finger's lift would have taken away.
          LeaveSoon();
          if (said[1] != 0) {
            RailUsed(said[1]);
          }
          break;
        case moho::griff::input::kSaidOrdered:
          mUndo.Ordered(said[1], Now());
          break;
        case moho::griff::input::kSaidUndone:
          // The undo's last click left the pointer on the map, as the tick's; a word that changed after an undo over
          // earlier comes without a click.
          if (mUndo.Undone(said[1])) {
            LeaveSoon();
          }
          break;
        default:
          break;
        }
      }
    }

    /// What a finger has gone goes to the list under it, or as a wheel's notches to what is there; where it is known
    /// that nothing is, nothing takes it.
    void PassDrag()
    {
      if (mUnsentDrag == 0 && !mHasPendingFling) {
        return;
      }
      const int answer = moho::touch::menus::ListAnswer();
      if (answer == moho::touch::menus::kNotKnownYet) {
        return;
      }
      if (answer == moho::touch::menus::kList) {
        if (mUnsentDrag != 0) {
          moho::touch::menus::ScrollList(mUnsentDrag);
        }
        if (mHasPendingFling) {
          moho::touch::menus::FlingList(mPendingFling);
        }
      } else if (answer == moho::touch::menus::kWheel && mUnsentDrag != 0) {
        TurnWheel(mUnsentDrag);
      }
      mUnsentDrag = 0;
      mHasPendingFling = false;
      mPendingFling = 0;
    }

    /// A drag as the wheel's notches where the finger came down, each a turn of its own, as FAF's UI and the launcher's
    /// read any turn as one notch.
    void TurnWheel(
      const float drag
    )
    {
      const int notches = mWheelDrag.Take(drag, kWheelNotchMm * Millimetre());
      if (notches == 0) {
        return;
      }
      const int turn = notches > 0 ? platform::touch::kWheelDelta : -platform::touch::kWheelDelta;
      for (int notch = 0; notch < std::abs(notches); ++notch) {
        moho::touch::mouse::MouseWheel(turn, mListX, mListY);
      }
      moho::touch::mouse::PointerLeave();
    }

    float mScreenMm;
    bool mGriff;
    /// Griff Enhanced.
    bool mEnhanced;
    int mPictureWidth;
    int mPictureHeight;
    Timers mTimers;
    /// When a finger last lifted, by its event.
    Millis mLiftedAt = 0;
    GameMouse mGameMouse;
    PageMouse mPageMouse;
    TouchInput mTouch;
    platform::touch::PageInput mPage;
    /// Whose the fingers now on the glass are: the game's or the menus', as the first of them found it.
    platform::touch::Fingers* mLayer = &mTouch;
    std::vector<Finger> mFingers;
    int mNextId = 0;
    /// A move whose fingers wait for the system's mark (MovesDone), and its time.
    bool mMovePending = false;
    Millis mMoveTime = 0;
    /// The fingers whose lift the system said is a palm's (Palm).
    std::vector<SDL_FingerID> mPalms;
    /// The system took the layer's fingers: what is left of them is no gesture's until they lift.
    bool mCanceled = false;
    /// What a finger has gone and nobody has taken yet: the game has not said what list is under it.
    float mUnsentDrag = 0;
    bool mHasPendingFling = false;
    float mPendingFling = 0;
    /// Where the finger that scrolls came down, and its way on a list that only the wheel scrolls.
    int mListX = 0;
    int mListY = 0;
    platform::touch::list_drag::WheelDrag mWheelDrag;
    /// A game's fingers are the game's (FollowGame); Griff reads its frames.
    bool mInGame = false;
    bool mGriffPolling = false;
    platform::touch::Rail mRail;
    platform::touch::Undo mUndo;
    platform::touch::Draft mDraft;
    platform::touch::Opened mOpened;
    platform::touch::Covers mCovers;
    platform::touch::Covers::Lingering mUndoCover{kUndoCoverAfter};
    std::array<float, moho::griff::input::kHudPiece * moho::griff::input::kHudPieces> mHudPlaces{};
    platform::touch::GriffHandle mHandle;
    moho::griff::input::Handle mHandleRead;
    std::vector<float> mHandleSaid;
    /// The stroke as FAF's UI hears it, what its end is on (stroke::kEnd, the game's answer, 0 not yet) and how it
    /// goes; its end and the free map's left, top and right at its middle, for its label.
    std::vector<float> mStrokeShown;
    int mStrokeEnd = 0;
    int mStrokeMode = 0;
    float mStrokeEndX = 0;
    float mStrokeEndY = 0;
    float mFreeLeft = 0;
    float mFreeTop = 0;
    float mFreeRight = 0;
  };

  // --- The mice: what the layer's fingers give -----------------------------------------------------------------------

  void GameMouse::Move(
    const float x,
    const float y
  )
  {
    moho::touch::mouse::MouseMove(mLayer.FingerX(x), mLayer.FingerY(y));
  }

  void GameMouse::Button(
    const int button,
    const bool down,
    const float x,
    const float y
  )
  {
    moho::touch::mouse::TouchButton(button, down, mLayer.FingerX(x), mLayer.FingerY(y));
  }

  void GameMouse::RestPress(
    const float x,
    const float y
  )
  {
    moho::touch::mouse::RestPress(mLayer.FingerX(x), mLayer.FingerY(y));
  }

  void GameMouse::Tap(
    const float x,
    const float y
  )
  {
    moho::touch::mouse::Tap(
      mLayer.FingerX(x), mLayer.FingerY(y), mLayer.PictureMm(kTapReachMm), mLayer.PictureMm(kTapSmallMm)
    );
  }

  void GameMouse::TapNearGhost(
    const float fingerX,
    const float fingerY,
    const float ghostX,
    const float ghostY
  )
  {
    moho::touch::mouse::TapNearGhost(
      mLayer.FingerX(fingerX), mLayer.FingerY(fingerY), mLayer.FingerX(ghostX), mLayer.FingerY(ghostY)
    );
  }

  void GameMouse::StartLine(
    const float x,
    const float y
  )
  {
    moho::touch::mouse::MouseButton(platform::touch::kButtonLeft, true, mLayer.FingerX(x), mLayer.FingerY(y));
  }

  void GameMouse::CancelLine()
  {
    moho::touch::mouse::CancelLine();
  }

  void GameMouse::Wheel(
    const int delta,
    const float x,
    const float y
  )
  {
    moho::touch::mouse::MouseWheel(delta, mLayer.FingerX(x), mLayer.FingerY(y));
  }

  void GameMouse::Held()
  {
    host::Buzz();
  }

  bool GameMouse::Placing()
  {
    return moho::touch::mouse::PlacingBuilding();
  }

  void GameMouse::LeaveSoon()
  {
    mLayer.LeaveSoon();
  }

  void GameMouse::Stay()
  {
    mLayer.Stay();
  }

  void GameMouse::StartTimer(
    const Millis milliseconds
  )
  {
    mLayer.TimersOf().Start(kTouchTimer, milliseconds);
  }

  void GameMouse::StopTimer()
  {
    mLayer.TimersOf().Stop(kTouchTimer);
  }

  void GameMouse::GriffDown(
    const float x,
    const float y,
    const bool box
  )
  {
    moho::griff::input::Down(mLayer.FingerX(x), mLayer.FingerY(y), box);
  }

  void GameMouse::SmartTap(
    const float x,
    const float y,
    const int rail,
    const int step,
    const float baseX,
    const float baseY,
    const int tap
  )
  {
    moho::griff::input::SmartTap(
      mLayer.FingerX(x), mLayer.FingerY(y), rail, step, mLayer.FingerX(baseX), mLayer.FingerY(baseY), tap
    );
  }

  void GameMouse::Ring(
    const bool shown,
    const float x,
    const float y
  )
  {
    mLayer.ShowPiece(moho::griff::shown::kRing, shown, x, y);
  }

  void GameMouse::Deselect()
  {
    moho::griff::input::Deselect();
  }

  void GameMouse::TwoAgain(
    const float x,
    const float y
  )
  {
    if (mLayer.Enhanced()) {
      moho::griff::input::ZoomPop(mLayer.FingerX(x), mLayer.FingerY(y));
    } else {
      Deselect();
    }
  }

  bool GameMouse::OnGriff(
    const float x,
    const float y
  )
  {
    return mLayer.OnHandle(x, y);
  }

  std::uint64_t GameMouse::OnCircle(
    const float x,
    const float y
  )
  {
    return mLayer.CircleAt(x, y);
  }

  void GameMouse::TakeCircle(
    const std::uint64_t circle
  )
  {
    mLayer.TakeCircle(circle);
  }

  void GameMouse::GriffTap()
  {
    // The camera flies to the group.
    moho::griff::input::ToGroup(true);
  }

  void GameMouse::HandleRest(
    const int rest
  )
  {
    moho::griff::input::HandleRest(rest);
  }

  void GameMouse::Distribute()
  {
    moho::griff::input::Distribute();
  }

  void GameMouse::Route(
    const float* const xs,
    const float* const ys,
    const int count,
    const int rail,
    const bool patrol
  )
  {
    std::vector<int> places(static_cast<std::size_t>(2 * std::max(0, count)));
    for (int at = 0; at < count; ++at) {
      const bool inPicture = mLayer.InPicture(xs[at], ys[at]);
      places[static_cast<std::size_t>(2 * at)] = inPicture ? mLayer.FingerX(xs[at]) : mLayer.PictureX(xs[at]);
      places[static_cast<std::size_t>(2 * at + 1)] = inPicture ? mLayer.FingerY(ys[at]) : mLayer.PictureY(ys[at]);
    }
    moho::griff::input::Route(places.data(), count, rail, patrol, mLayer.StrokeNumber());
  }

  void GameMouse::StrokeShown(
    const float* const xs,
    const float* const ys,
    const int count,
    const int mode,
    const float* const waypointXs,
    const float* const waypointYs,
    const int waypoints
  )
  {
    mLayer.StrokeShown(xs, ys, count, mode, waypointXs, waypointYs, waypoints);
  }

  bool GameMouse::StrokeOnMap(
    const float x,
    const float y,
    float* const xs,
    float* const ys,
    const int count
  )
  {
    return moho::griff::input::StrokeOnMap(mLayer.StrokeNumber(), x, y, xs, ys, count);
  }

  void GameMouse::StrokeHover(
    const float x,
    const float y
  )
  {
    moho::griff::input::StrokeHover(mLayer.FingerX(x), mLayer.FingerY(y), mLayer.StrokeNumber());
  }

  void GameMouse::StrokeGivenUp()
  {
    moho::griff::input::Hint(moho::griff::input::kHintCancelled, 0);
  }

  int GameMouse::Rail()
  {
    return mLayer.RailCounting();
  }

  void GameMouse::RailUsed(
    const int rail
  )
  {
    mLayer.RailUsed(rail);
  }

  void GameMouse::GriffDrag(
    const float x,
    const float y,
    const float nowX,
    const float nowY,
    const bool rested,
    const int rail,
    const int drag
  )
  {
    moho::griff::input::Drag(
      mLayer.FingerX(x), mLayer.FingerY(y), mLayer.FingerX(nowX), mLayer.FingerY(nowY), rested, rail, drag
    );
  }

  void GameMouse::GriffDragEnd(
    const float x,
    const float y,
    const float velocityX,
    const float velocityY
  )
  {
    moho::griff::input::DragEnd(mLayer.FingerX(x), mLayer.FingerY(y), velocityX, velocityY);
  }

  void GameMouse::GriffDragGiveUp(
    const float x,
    const float y
  )
  {
    moho::griff::input::DragGiveUp(mLayer.FingerX(x), mLayer.FingerY(y));
  }

  void GameMouse::RestTap(
    const float x,
    const float y,
    const int rail
  )
  {
    moho::griff::input::RestTap(mLayer.FingerX(x), mLayer.FingerY(y), rail);
  }

  void GameMouse::GriffRest(
    const float x,
    const float y
  )
  {
    moho::griff::input::Rest(mLayer.FingerX(x), mLayer.FingerY(y));
  }

  void GameMouse::GriffRestGone()
  {
    moho::griff::input::RestGone();
  }

  void GameMouse::Pinch(
    const bool start,
    const float x,
    const float y,
    const float distance
  )
  {
    moho::griff::input::Pinch(start, mLayer.FingerX(x), mLayer.FingerY(y), platform::touch::Round(distance));
  }

  void GameMouse::PinchEnd(
    const float velocityX,
    const float velocityY
  )
  {
    moho::griff::input::PinchEnd(velocityX, velocityY);
  }

  bool GameMouse::Drafting()
  {
    return mLayer.DraftNow().Open();
  }

  int GameMouse::DraftPlan(
    const float x,
    const float y
  )
  {
    return mLayer.DraftRead().PlanAt(x, y, platform::touch::Draft::kLeastMm / 2 * mLayer.Millimetre());
  }

  bool GameMouse::DraftNewest(
    const int plan
  )
  {
    return mLayer.DraftRead().Newest(plan);
  }

  bool GameMouse::DraftOnDeposit(
    const int plan
  )
  {
    return mLayer.DraftRead().OnDeposit(plan);
  }

  bool GameMouse::DraftPicksDeposit()
  {
    return mLayer.DraftRead().PicksDeposit();
  }

  void GameMouse::DraftTap(
    const float x,
    const float y,
    const int plan
  )
  {
    moho::griff::input::DraftTap(mLayer.FingerX(x), mLayer.FingerY(y), plan);
  }

  void GameMouse::DraftLine(
    const int phase,
    const float x,
    const float y
  )
  {
    moho::griff::input::DraftLine(phase, mLayer.FingerX(x), mLayer.FingerY(y));
  }

  void GameMouse::DraftMove(
    const int phase,
    const float fromX,
    const float fromY,
    const float x,
    const float y
  )
  {
    moho::griff::input::DraftMove(
      phase, mLayer.FingerX(fromX), mLayer.FingerY(fromY), mLayer.FingerX(x), mLayer.FingerY(y)
    );
  }

  void GameMouse::DraftAim(
    const int phase,
    const float x,
    const float y
  )
  {
    moho::griff::input::DraftAim(phase, mLayer.FingerX(x), mLayer.FingerY(y));
  }

  void GameMouse::DraftRest(
    const float x,
    const float y,
    const int rest
  )
  {
    moho::griff::input::DraftRest(mLayer.FingerX(x), mLayer.FingerY(y), rest);
  }

  void GameMouse::DraftBox(
    const int phase,
    const float x0,
    const float y0,
    const float x1,
    const float y1
  )
  {
    if (phase == TouchInput::kDraftShow) {
      moho::griff::shown::Set(
        moho::griff::shown::kBox,
        {static_cast<float>(mLayer.PictureX(x0)),
         static_cast<float>(mLayer.PictureY(y0)),
         static_cast<float>(mLayer.PictureX(x1)),
         static_cast<float>(mLayer.PictureY(y1))}
      );
    } else {
      moho::griff::shown::Set(moho::griff::shown::kBox, {});
    }
    if (phase == TouchInput::kDraftEnd) {
      moho::griff::input::DraftBox(mLayer.FingerX(x0), mLayer.FingerY(y0), mLayer.FingerX(x1), mLayer.FingerY(y1));
    }
  }

  void GameMouse::DraftDrop()
  {
    moho::griff::input::DraftDrop();
  }

  bool GameMouse::Clicking()
  {
    return moho::griff::input::Clicking();
  }

  int GameMouse::ClickRuns()
  {
    return moho::griff::input::ClickRuns();
  }

  void PageMouse::Move(
    const float x,
    const float y
  )
  {
    moho::touch::mouse::MouseMove(mLayer.PictureX(x), mLayer.PictureY(y));
  }

  void PageMouse::Press(
    const float x,
    const float y
  )
  {
    moho::touch::mouse::PressNear(
      mLayer.PictureX(x), mLayer.PictureY(y), mLayer.PictureMm(kTapReachMm), mLayer.PictureMm(kTapSmallMm)
    );
  }

  void PageMouse::Release(
    const float x,
    const float y
  )
  {
    moho::touch::mouse::TouchButton(platform::touch::kButtonLeft, false, mLayer.PictureX(x), mLayer.PictureY(y));
  }

  void PageMouse::Tap(
    const float x,
    const float y
  )
  {
    moho::touch::mouse::MenuTap(
      mLayer.FingerX(x), mLayer.FingerY(y), mLayer.PictureMm(kTapReachMm), mLayer.PictureMm(kTapSmallMm)
    );
  }

  void PageMouse::RightClick(
    const float x,
    const float y
  )
  {
    moho::touch::mouse::RightClickNear(
      mLayer.PictureX(x), mLayer.PictureY(y), mLayer.PictureMm(kTapReachMm), mLayer.PictureMm(kTapSmallMm)
    );
  }

  void PageMouse::LookForList(
    const float x,
    const float y
  )
  {
    mLayer.LookForList(x, y);
  }

  void PageMouse::Scroll(
    const float dy
  )
  {
    mLayer.Scroll(dy);
  }

  void PageMouse::ScrollEnd(
    const float velocityY
  )
  {
    mLayer.ScrollEnd(velocityY);
  }

  void PageMouse::Held()
  {
    host::Buzz();
  }

  void PageMouse::Leave()
  {
    mLayer.TimersOf().Stop(kLeaveTimer);
    moho::touch::mouse::PointerLeave();
  }

  void PageMouse::LeaveSoon()
  {
    mLayer.LeaveSoon();
  }

  void PageMouse::Stay()
  {
    mLayer.Stay();
  }

  void PageMouse::StartTimer(
    const Millis milliseconds
  )
  {
    mLayer.TimersOf().Start(kPageTimer, milliseconds);
  }

  void PageMouse::StopTimer()
  {
    mLayer.TimersOf().Stop(kPageTimer);
  }

  // --- The layer's place in the game ---------------------------------------------------------------------------------

  /// The layer, while the scheme is on and SDL's window is there; made at its first need, as the picture's size and the
  /// screen's millimetres are known then.
  std::unique_ptr<Layer> gLayer;
  /// Griff until the options say otherwise (Touch_SetScheme).
  moho::touch::Scheme gScheme = moho::touch::Scheme::kGriff;

  /// The screen's short side in mm, as the system says it at the first ask; 0: not known, and the layer cannot measure.
  [[nodiscard]] float ScreenMm()
  {
    static const float mm = [] {
      const float said = host::ScreenMillimetres();
      if (!(said > 0)) {
        scfa::Logf(
          "Touch: the screen's size is not known, so the touch layer cannot measure: fingers stay SDL's mouse"
        );
        return 0.0f;
      }
      return said;
    }();
    return mm;
  }

  /// Whether the layer takes fingers: its scheme is on, and the screen can be measured.
  [[nodiscard]] bool LayerWanted()
  {
    return gScheme != moho::touch::Scheme::kOff && ScreenMm() > 0;
  }

  /// SDL makes no mouse of a finger while the layer takes fingers: its mouse's place and buttons would follow the first
  /// finger, which the engine reads besides the events (the view's edge scroll, a mouse's held buttons).
  void TouchMouseAsWanted()
  {
    static int said = -1;
    const int wanted = LayerWanted() ? 0 : 1;
    if (wanted != said) {
      said = wanted;
      (void)SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, wanted != 0 ? "1" : "0");
    }
  }

  /// The layer for a finger in `window`, made where it is not yet; null where it takes no fingers.
  [[nodiscard]] Layer* LayerFor(
    SDL_Window* const window
  )
  {
    if (!LayerWanted() || window == nullptr) {
      return nullptr;
    }
    int width = 0;
    int height = 0;
    if (!SDL_GetWindowSizeInPixels(window, &width, &height) || width <= 0 || height <= 0) {
      return nullptr;
    }
    if (gLayer == nullptr) {
      gLayer = std::make_unique<Layer>(width, height, ScreenMm(), gScheme);
      scfa::Logf(
        "Touch: the touch layer takes the fingers, %s, on a picture of %dx%d, %.2f of its pixels a mm",
        gScheme == moho::touch::Scheme::kGriffEnhanced ? "Griff Enhanced"
          : IsGriff(gScheme)                           ? "Griff"
                                                       : "as a mouse",
        width,
        height,
        static_cast<double>(gLayer->Millimetre())
      );
      // What the engine and FAF's Lua said before it.
      gLayer->Read();
    } else {
      gLayer->Picture(width, height);
    }
    return gLayer.get();
  }

  /// Whether a touch device's finger is a finger: not SDL's touch made of a mouse or a pen, and on the screen itself.
  [[nodiscard]] bool RealTouch(
    const SDL_TouchID touch
  )
  {
    if (touch == SDL_MOUSE_TOUCHID || touch == SDL_PEN_TOUCHID) {
      return false;
    }
    return SDL_GetTouchDeviceType(touch) == SDL_TOUCH_DEVICE_DIRECT;
  }

  /// The engine or FAF's Lua said something, or a frame was placed (moho::griff::input::SetListener,
  /// moho::touch::menus::SetListener).
  void Heard()
  {
    if (gLayer != nullptr) {
      gLayer->Read();
    }
  }

  /// The scheme from FAF's options or its console, at run time (moho::touch::SetScheme).
  int SetTouchScheme(
    lua_State* const lua
  )
  {
    const char* const scheme = lua_tostring(lua, 1);
    const std::string name = scheme != nullptr ? scheme : "";
    moho::touch::SetScheme(
      name == "griff"              ? moho::touch::Scheme::kGriff
        : name == "griff_enhanced" ? moho::touch::Scheme::kGriffEnhanced
        : name == "mouse"          ? moho::touch::Scheme::kMouse
                                   : moho::touch::Scheme::kOff
    );
    return 0;
  }

  /// FAF's UI says whether a hover tip shows, and of which control (/scfa/modules/lua/ui/core/touchtips.lua).
  int TouchTipShown(
    lua_State* const lua
  )
  {
    moho::touch::mouse::TipShown(lua_toboolean(lua, 1) != 0, lua_toboolean(lua, 2) != 0, Now());
    return 0;
  }

  /// Whether a control's handler of a click reads the right button, for a control no list of touchtips.lua names.
  int TouchReadsRightButton(
    lua_State* const lua
  )
  {
    lua_pushboolean(lua, moho::touch::mouse::ReadsRightButton(lua, 1) ? 1 : 0);
    return 1;
  }

  /// Whether the schemes apply here, for FAF's options (Touch_Screen).
  int TouchScreen(
    lua_State* const lua
  )
  {
    lua_pushboolean(lua, host::TakesFingers() ? 1 : 0);
    return 1;
  }

  moho::CScrLuaBinder gTouchScreenBinder(
    moho::SCR_UserLuaInitSet(),
    "Touch_Screen",
    &TouchScreen,
    nullptr,
    "<global>",
    "Touch_Screen() - whether the game takes a touch screen's fingers itself, as on a phone, so that the touch schemes "
    "(Touch_SetScheme) apply. Engine addition (issue #480)."
  );

  moho::CScrLuaBinder gTouchTipShownBinder(
    moho::SCR_UserLuaInitSet(),
    "Touch_TipShown",
    &TouchTipShown,
    nullptr,
    "<global>",
    "Touch_TipShown(shown, rightClicks) - whether a hover tip shows, FAF's tooltip or the launcher's tip: one that a "
    "finger held on the screen stays after the lift until the next finger comes, and the rest that read it clicks "
    "nothing, unless the right click of the tip's control does something of its own (rightClicks). Engine addition "
    "(issue #480)."
  );

  moho::CScrLuaBinder gTouchReadsRightButtonBinder(
    moho::SCR_UserLuaInitSet(),
    "Touch_ReadsRightButton",
    &TouchReadsRightButton,
    nullptr,
    "<global>",
    "Touch_ReadsRightButton(handler) - whether a control's handler of a click reads the right button "
    "(event.Modifiers.Right), so that a finger's rest on the control is a right click also while its tip shows. False "
    "for what is no script function. Engine addition (issue #480)."
  );

  moho::CScrLuaBinder gSetTouchSchemeBinder(
    moho::SCR_UserLuaInitSet(),
    "Touch_SetScheme",
    &SetTouchScheme,
    nullptr,
    "<global>",
    "Touch_SetScheme(scheme) - how a touch screen's fingers play from now on: 'griff' (the touch scheme Griff), "
    "'griff_enhanced' (Griff with what is being tried out in it), 'mouse' (a finger as the mouse) or 'off' (SDL's "
    "mouse, as on a desktop). Griff's pieces in FAF's UI come with the next game's UI. Engine addition (issue #480)."
  );

  /// The listeners, once: before the first finger, on the main thread.
  void Listen()
  {
    static bool listening = false;
    if (!listening) {
      listening = true;
      moho::griff::input::SetListener(&Heard);
      moho::touch::menus::SetListener(&Heard);
    }
  }
} // namespace

namespace
{
  bool OnFingers(const void* sdlEvent);
} // namespace

void moho::touch::SetScheme(
  const Scheme scheme
)
{
  if (scheme == gScheme) {
    return;
  }
  gScheme = scheme;
  // The layer of the scheme before goes with what it held; the next finger makes one of this.
  gLayer.reset();
  TouchMouseAsWanted();
}

moho::touch::Scheme moho::touch::SchemeNow()
{
  return gScheme;
}

void moho::touch::Install()
{
  host::SetFingerHandler(&OnFingers);
}

namespace
{
  bool OnFingers(
    const void* const sdlEvent
  )
  {
    const SDL_Event& event = *static_cast<const SDL_Event*>(sdlEvent);
    TouchMouseAsWanted();
    if (event.type == host::MarkType()) {
      if (gLayer != nullptr) {
        if (event.user.code == host::kMarkMoveDone) {
          gLayer->MovesDone();
        } else if (event.user.code == host::kMarkPalm) {
          gLayer->Palm(static_cast<SDL_FingerID>(reinterpret_cast<std::uintptr_t>(event.user.data1)));
        }
      }
      return true;
    }
    if (
      gLayer == nullptr && event.type >= SDL_EVENT_WINDOW_FIRST && event.type <= SDL_EVENT_WINDOW_LAST && LayerWanted()
    ) {
      // The layer with the window, before any finger: Griff's rail and handle come with a game, not with its first
      // touch.
      Listen();
      (void)LayerFor(SDL_GetWindowFromID(event.window.windowID));
    }
    if (event.type == Timers::EventType()) {
      if (gLayer != nullptr) {
        const int name = gLayer->TimersOf().Came(event);
        if (name >= 0) {
          gLayer->Timer(name);
        }
      }
      return true;
    }
    switch (event.type) {
    case SDL_EVENT_FINGER_DOWN:
    case SDL_EVENT_FINGER_MOTION:
    case SDL_EVENT_FINGER_UP:
    case SDL_EVENT_FINGER_CANCELED: {
      if (!RealTouch(event.tfinger.touchID)) {
        return false;
      }
      Listen();
      Layer* const layer = LayerFor(SDL_GetWindowFromID(event.tfinger.windowID));
      if (layer == nullptr) {
        return false;
      }
      int width = 0;
      int height = 0;
      (void)SDL_GetWindowSizeInPixels(SDL_GetWindowFromID(event.tfinger.windowID), &width, &height);
      const float x = event.tfinger.x * static_cast<float>(width);
      const float y = event.tfinger.y * static_cast<float>(height);
      const Millis time = At(event.tfinger.timestamp);
      if (event.type == SDL_EVENT_FINGER_DOWN) {
        layer->FingerDown(event.tfinger.fingerID, x, y, time);
      } else if (event.type == SDL_EVENT_FINGER_MOTION) {
        layer->FingerMoved(event.tfinger.fingerID, x, y, time);
      } else if (event.type == SDL_EVENT_FINGER_UP) {
        layer->FingerUp(event.tfinger.fingerID, x, y, time);
      } else {
        layer->FingerCanceled(event.tfinger.fingerID, time);
      }
      return true;
    }
    // SDL's mouse made of a finger: the layer has the finger. SDL sends it ahead of the finger's own event.
    case SDL_EVENT_MOUSE_MOTION:
      return event.motion.which == SDL_TOUCH_MOUSEID && LayerWanted();
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP:
      return event.button.which == SDL_TOUCH_MOUSEID && LayerWanted();
    case SDL_EVENT_MOUSE_WHEEL:
      return event.wheel.which == SDL_TOUCH_MOUSEID && LayerWanted();
    case SDL_EVENT_WILL_ENTER_BACKGROUND:
      if (gLayer != nullptr) {
        gLayer->Release();
      }
      return false;
    case SDL_EVENT_DID_ENTER_FOREGROUND:
      if (gLayer != nullptr) {
        gLayer->Resume();
      }
      return false;
    default:
      return false;
    }
  }
} // namespace
