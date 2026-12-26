// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
// The sizes the game takes when nobody chose one (src/moho/app/DefaultSize.h), the share of the window a chosen picture
// size gives (src/scfa/gal/backends/common/RenderScale.h) and the sizes Primary Adapter lists where the display keeps
// its mode (src/platform/PictureSizes.h). No window.

#include <vector>

#include <gtest/gtest.h>

#include "moho/app/DefaultSize.h"
#include "moho/app/FrameFollow.h"
#include "moho/app/ModeRequest.h"
#include "platform/PictureSizes.h"
#include "scfa/gal/backends/common/RenderScale.h"

namespace
{
  using moho::DefaultFullscreenSize;
  using moho::DefaultWindowSize;
  using moho::kDefaultScreen;
  using moho::ScreenExtent;

  TEST(
    DefaultSize,
    FullScreenIsTheDisplaysOwnSize
  )
  {
    EXPECT_EQ(DefaultFullscreenSize({1920, 1080}), (ScreenExtent{1920, 1080}));
    EXPECT_EQ(DefaultFullscreenSize({3840, 2160}), (ScreenExtent{3840, 2160}));
    EXPECT_EQ(DefaultFullscreenSize({3008, 1692}), (ScreenExtent{3008, 1692})); // a mode of the player's own
    EXPECT_EQ(DefaultFullscreenSize({1280, 800}), (ScreenExtent{1280, 800}));
    EXPECT_EQ(DefaultFullscreenSize({1080, 1920}), (ScreenExtent{1080, 1920})); // turned on its side
    EXPECT_EQ(DefaultFullscreenSize({}), (ScreenExtent{1920, 1080}));
  }

  TEST(
    DefaultSize,
    AWindowFitsOnTheDisplayWithItsFrame
  )
  {
    EXPECT_EQ(DefaultWindowSize(kDefaultScreen, {3840, 2120}, 1.0f), (ScreenExtent{1920, 1080}));
    EXPECT_EQ(DefaultWindowSize(kDefaultScreen, {1920, 1040}, 1.0f), (ScreenExtent{1840, 960}));
    EXPECT_EQ(DefaultWindowSize(kDefaultScreen, {1440, 860}, 1.0f), (ScreenExtent{1360, 780}));
    EXPECT_EQ(DefaultWindowSize(kDefaultScreen, {}, 1.0f), (ScreenExtent{1920, 1080}));
  }

  TEST(
    DefaultSize,
    AWindowIsNeverSmallerThanTheInterfaceNeeds
  )
  {
    EXPECT_EQ(DefaultWindowSize(kDefaultScreen, {1024, 700}, 1.0f), moho::kSmallestScreen);
  }

  TEST(
    DefaultSize,
    ARetinaWindowIsMeasuredInPointsAndKeptInPixels
  )
  {
    EXPECT_EQ(DefaultWindowSize(kDefaultScreen, {2560, 1400}, 2.0f), (ScreenExtent{3840, 2160}));
    EXPECT_EQ(DefaultWindowSize(kDefaultScreen, {1512, 900}, 2.0f), (ScreenExtent{2864, 1640}));
  }

  TEST(
    DefaultSize,
    ASavedWindowIsCutToItsDisplay
  )
  {
    using moho::CutToDisplay;
    const ScreenExtent retina{1920, 1050};
    EXPECT_EQ(CutToDisplay({3840, 2160}, retina, 2.0f), (ScreenExtent{3840, 1940})); // room for the title bar
    EXPECT_EQ(CutToDisplay({3840, 2100}, retina, 2.0f), (ScreenExtent{3840, 1940})); // all of it, without a title bar
    EXPECT_EQ(CutToDisplay({2560, 1440}, retina, 2.0f), (ScreenExtent{2560, 1440}));
    EXPECT_EQ(CutToDisplay({3840, 2160}, retina, 1.0f), (ScreenExtent{1840, 970}));
    EXPECT_EQ(CutToDisplay({3840, 2160}, {}, 1.0f), (ScreenExtent{3840, 2160})); // display not known
  }

  // A display right of a 1920-unit one: the window's pixels are units of the display it goes on.
  TEST(
    DefaultSize,
    AWindowIsCentredInItsDisplaysUnits
  )
  {
    EXPECT_EQ(moho::CentredStart(1920, 2560, 3840, 2.0f), 2240);
    EXPECT_EQ(moho::CentredStart(1920, 2560, 1920, 1.0f), 2240);
  }

  TEST(
    FrameFollow,
    TheGamesModeFollowsTheSystemsWaysInAndOutOfFullScreen
  )
  {
    using moho::FollowFrame;
    using moho::FrameFollow;
    EXPECT_EQ(FollowFrame(false, false), FrameFollow::Window);
    EXPECT_EQ(FollowFrame(true, true), FrameFollow::Picture);
    EXPECT_EQ(FollowFrame(true, false), FrameFollow::EnterFullscreen);
    EXPECT_EQ(FollowFrame(false, true), FrameFollow::LeaveFullscreen);
  }

  TEST(
    FrameFollow,
    ADeviceThatLostItsTargetsIsTriedAgain
  )
  {
    using moho::FollowIsDone;
    using moho::FrameFollow;
    EXPECT_TRUE(FollowIsDone(FrameFollow::EnterFullscreen, FrameFollow::Picture, false));
    EXPECT_FALSE(FollowIsDone(FrameFollow::EnterFullscreen, FrameFollow::Picture, true));
    EXPECT_FALSE(FollowIsDone(FrameFollow::EnterFullscreen, FrameFollow::EnterFullscreen, false));
  }

  // Alt+Enter twice while the space still opens: the second press asks for a window.
  TEST(
    WaitingMode,
    TheModeAskedForLastCounts
  )
  {
    moho::WaitingMode waiting;
    EXPECT_FALSE(waiting.WantsFullscreen(false));
    waiting.Put({.mode = "borderless", .takesUpFullscreen = true});
    EXPECT_TRUE(waiting.WantsFullscreen(false));
    waiting.Put({.mode = "windowed", .leavesSpace = true});
    EXPECT_FALSE(waiting.WantsFullscreen(true));
    const auto request = waiting.Take();
    ASSERT_TRUE(request.has_value());
    EXPECT_EQ(request->mode, "windowed");
    EXPECT_TRUE(request->leavesSpace);
  }

  TEST(
    WaitingMode,
    AModeIsTakenUpOnce
  )
  {
    moho::WaitingMode waiting;
    waiting.Put({.mode = ""}); // SC_PrimaryAdapter "" waits as any other
    EXPECT_TRUE(waiting.Waits());
    EXPECT_TRUE(waiting.Take().has_value());
    EXPECT_FALSE(waiting.Waits());
    EXPECT_FALSE(waiting.Take().has_value());
  }

  // One request had used up its looks, and the player asked for something else.
  TEST(
    WaitingMode,
    EachRequestHasItsOwnTries
  )
  {
    moho::WaitingMode waiting;
    EXPECT_FALSE(waiting.TryLater(2));
    waiting.Put({.mode = "borderless"});
    EXPECT_TRUE(waiting.TryLater(2));
    EXPECT_TRUE(waiting.TryLater(2));
    EXPECT_FALSE(waiting.TryLater(2));
    waiting.Put({.mode = "windowed"});
    EXPECT_TRUE(waiting.TryLater(2));
  }

  // SC_Display while a space opens or closes: the game moves to that display once, after the last mode.
  TEST(
    WaitingMode,
    ADisplayChosenMeanwhileOutlastsTheRequest
  )
  {
    moho::WaitingMode waiting;
    EXPECT_FALSE(waiting.TakeDisplayMove());
    waiting.Put({.mode = "borderless"});
    waiting.MoveDisplayLater();
    EXPECT_FALSE(waiting.TakeDisplayMove());
    waiting.Put({.mode = "windowed"});
    EXPECT_FALSE(waiting.TakeDisplayMove());
    EXPECT_TRUE(waiting.Take().has_value());
    EXPECT_TRUE(waiting.TakeDisplayMove());
    EXPECT_FALSE(waiting.TakeDisplayMove());
  }

  // The game leaves its space for another display, and macOS opens none there.
  TEST(
    JudgeAnswer,
    ARefusalIsAskedOnceMoreAndThenTheGameFollowsItsWindow
  )
  {
    using moho::AfterAnswer;
    using moho::JudgeAnswer;
    using platform::window::FullscreenChange;
    EXPECT_EQ(JudgeAnswer(FullscreenChange::Done, false, true, true), AfterAnswer::TakeMode);
    EXPECT_EQ(JudgeAnswer(FullscreenChange::Pending, true, true, false), AfterAnswer::AskAgain);
    EXPECT_EQ(JudgeAnswer(FullscreenChange::Refused, false, true, false), AfterAnswer::AskAgain);
    EXPECT_EQ(JudgeAnswer(FullscreenChange::Refused, true, true, false), AfterAnswer::GoWindowed);
  }

  // Neither a window that gets no space nor a space that does not close changes the game's mode.
  TEST(
    JudgeAnswer,
    AFinalRefusalLeavesAGameThatMatchesItsWindow
  )
  {
    using moho::AfterAnswer;
    using moho::JudgeAnswer;
    using platform::window::FullscreenChange;
    EXPECT_EQ(JudgeAnswer(FullscreenChange::Refused, true, false, false), AfterAnswer::StayAsIs);
    EXPECT_EQ(JudgeAnswer(FullscreenChange::Refused, true, true, true), AfterAnswer::StayAsIs);
  }

  // The game asked for a window, or for another display, and macOS closes the space later than SDL waits.
  TEST(
    FrameFollow,
    AModeThatWaitedForTheSpaceComesBeforeTheFrame
  )
  {
    using moho::FollowStep;
    using moho::FrameFollow;
    using moho::NextFollowStep;
    EXPECT_EQ(NextFollowStep(FrameFollow::LeaveFullscreen, true, false), FollowStep::Wait);
    EXPECT_EQ(NextFollowStep(FrameFollow::Picture, true, false), FollowStep::Wait); // still shown full screen
    EXPECT_EQ(NextFollowStep(FrameFollow::LeaveFullscreen, true, true), FollowStep::TakeUpMode);
    EXPECT_EQ(NextFollowStep(FrameFollow::EnterFullscreen, true, true), FollowStep::TakeUpMode);
  }

  TEST(
    FrameFollow,
    ASpaceThatStillOpensIsNotClosedAgain
  )
  {
    using moho::FollowStep;
    using moho::FrameFollow;
    using moho::NextFollowStep;
    EXPECT_EQ(NextFollowStep(FrameFollow::LeaveFullscreen, false, false), FollowStep::Wait);
    EXPECT_EQ(NextFollowStep(FrameFollow::LeaveFullscreen, false, true), FollowStep::FollowFrame); // the green button
    EXPECT_EQ(NextFollowStep(FrameFollow::EnterFullscreen, false, true), FollowStep::FollowFrame);
    EXPECT_EQ(NextFollowStep(FrameFollow::Picture, false, true), FollowStep::FitFullscreen);
    EXPECT_EQ(NextFollowStep(FrameFollow::Window, false, true), FollowStep::FitWindow);
  }

  TEST(
    PictureSize,
    IsAShareOfTheWindowsPixels
  )
  {
    using scfa::gal::PictureShare;
    EXPECT_FLOAT_EQ(PictureShare(1920, 1080, 3840, 2160).ofWindow, 0.5f);
    EXPECT_FLOAT_EQ(PictureShare(3840, 2160, 3840, 2160).ofWindow, 1.0f);
    EXPECT_FLOAT_EQ(PictureShare(3840, 2160, 1920, 1080).ofWindow, 1.0f); // never more than the window
    EXPECT_FLOAT_EQ(PictureShare(0, 0, 3840, 2160).ofWindow, 1.0f);       // none chosen
    // 1024x768 of a 3840x2160 display is less than the scaler takes: it draws half of each side.
    EXPECT_LT(PictureShare(1024, 768, 3840, 2160).ofWindow, 0.5f);
    EXPECT_FLOAT_EQ(scfa::gal::RenderScaleFactorFor(PictureShare(1024, 768, 3840, 2160).ofWindow), 0.5f);
  }

  TEST(
    PictureSizes,
    EachSizeIsListedOnceUnderAKeyThatDoesNotChange
  )
  {
    using platform::window::DisplayMode;
    const std::vector<DisplayMode> modes = {
      {1920, 1080, 120}, {3840, 2160, 60}, {3840, 2160, 30}, {1920, 1080, 60}, {1920, 1080, 60, 2.0f}
    };
    const std::vector<DisplayMode> sizes = platform::window::PictureSizes(modes, {});
    ASSERT_EQ(sizes.size(), 2U);
    EXPECT_EQ(sizes[0].width, 3840); // 1920x1080 points of a Retina mode are this size too
    EXPECT_EQ(sizes[1].width, 1920);
    for (const DisplayMode& size : sizes) {
      EXPECT_EQ(size.refreshHz, platform::window::kPictureSizeRate);
    }
  }

  TEST(
    PictureSizes,
    TheSavedSizeIsListedUnderItsOwnKey
  )
  {
    using platform::window::DisplayMode;
    const std::vector<DisplayMode> modes = {{3840, 2160, 60}, {2560, 1440, 60}};
    const std::vector<DisplayMode> known = platform::window::PictureSizes(modes, {2560, 1440, 120});
    ASSERT_EQ(known.size(), 2U);
    EXPECT_EQ(known[1].width, 2560);
    EXPECT_EQ(known[1].refreshHz, 120);
    const std::vector<DisplayMode> unknown = platform::window::PictureSizes(modes, {1024, 768, 75});
    ASSERT_EQ(unknown.size(), 3U);
    EXPECT_EQ(unknown[2].width, 1024);
    EXPECT_EQ(unknown[2].refreshHz, 75);
  }

  // On Windows and Linux the display keeps its mode too, but Direct3D 9, wnd_SwitchDisplayMode and older builds switch
  // it to what the key says: a size picked at 144 Hz must not come back as 60.
  TEST(
    PictureSizes,
    ASizeThatTheDisplayMayBeSwitchedToHasARateOfTheDisplay
  )
  {
    using platform::window::DisplayMode;
    const std::vector<DisplayMode> modes = {
      {2560, 1440, 144}, {2560, 1440, 60}, {1920, 1080, 144}, {1920, 1080, 60}, {1280, 720, 0}, {1024, 768, 60}
    };
    const auto rates = [](const std::vector<DisplayMode>& sizes) {
      std::vector<int> of;
      for (const DisplayMode& size : sizes) {
        of.push_back(size.refreshHz);
      }
      return of;
    };
    const std::vector<DisplayMode> sizes = platform::window::PictureSizes(modes, {}, true);
    EXPECT_EQ(rates(sizes), (std::vector<int>{144, 144, 0, 60})) << "0: the system tells none";
    EXPECT_EQ(rates(platform::window::PictureSizes(modes, {1920, 1080, 75}, true)), (std::vector<int>{144, 75, 0, 60}))
      << "the profile's own key stays";
    // 1024x768 at 60 Hz has the key that FAF writes into every new profile.
    EXPECT_EQ(rates(platform::window::WithSizeRowRate(sizes, 1024, 768, 0, {})), (std::vector<int>{144, 144, 0, 0}));
    const std::vector<DisplayMode> faster =
      platform::window::PictureSizes({{1024, 768, 75}, {1024, 768, 60}}, {}, true);
    EXPECT_EQ(rates(platform::window::WithSizeRowRate(faster, 1024, 768, 0, {})), std::vector<int>{75});
  }

  // Each size is listed once (`PictureSizes`), so the held old default key and the display's own 1024x768
  // shared one row under `1024,768,60` — where that key means borderless, the size itself was unchoosable.
  // `WithSizeRowRate` gives the size its own row under `1024,768,0` and the held key a row beside it, only
  // where the profile holds it.
  TEST(
    PictureSizes,
    TheOldDefaultsSizeKeepsItsOwnRowBesideTheHeldKey
  )
  {
    using platform::window::DisplayMode;
    const std::vector<DisplayMode> modes = {{3840, 2160, 60}, {1024, 768, 60}};

    const std::vector<DisplayMode> held = platform::window::WithSizeRowRate(
      platform::window::PictureSizes(modes, {1024, 768, 60}), 1024, 768, 0, {1024, 768, 60}
    );
    ASSERT_EQ(held.size(), 3U);
    EXPECT_EQ(held[1].width, 1024);
    EXPECT_EQ(held[1].refreshHz, 0); // the size's own key: `1024,768,0`
    EXPECT_EQ(held[2].width, 1024);
    EXPECT_EQ(held[2].refreshHz, 60); // the held old key beside it

    const std::vector<DisplayMode> unheld =
      platform::window::WithSizeRowRate(platform::window::PictureSizes(modes, {3840, 2160, 60}), 1024, 768, 0, {});
    ASSERT_EQ(unheld.size(), 2U);
    EXPECT_EQ(unheld[1].width, 1024);
    EXPECT_EQ(unheld[1].refreshHz, 0); // no old-key row where the profile does not hold it

    // A profile holding the size under another rate (`1024,768,75`) is no fault: production passes that held
    // size as the chosen one and no old key beside it (the old key's row is only for the exact `1024,768,60`
    // text, `StartupClientHelpers.cpp`), so its row stands under its own rate.
    const std::vector<DisplayMode> otherRate =
      platform::window::WithSizeRowRate(platform::window::PictureSizes(modes, {1024, 768, 75}), 1024, 768, 0, {});
    ASSERT_EQ(otherRate.size(), 2U);
    EXPECT_EQ(otherRate[1].refreshHz, 75);

    // A size the display does not offer is not listed for its own sake, and a held key puts both rows in.
    const std::vector<DisplayMode> absent =
      platform::window::WithSizeRowRate(platform::window::PictureSizes({{3840, 2160, 60}}, {}), 1024, 768, 0, {});
    ASSERT_EQ(absent.size(), 1U);
    const std::vector<DisplayMode> inserted = platform::window::WithSizeRowRate(
      platform::window::PictureSizes({{3840, 2160, 60}}, {}), 1024, 768, 0, {1024, 768, 60}
    );
    ASSERT_EQ(inserted.size(), 3U);
    EXPECT_EQ(inserted[1].refreshHz, 0);
    EXPECT_EQ(inserted[2].refreshHz, 60);
  }

  // The one reading of a `primary_adapter` text where the display keeps its mode
  // (`EffectivePrimaryAdapter`, DefaultSize.h): startup and `SC_PrimaryAdapter` both act on its answer.
  // The key `1024,768,60` is borderless at the display's own size with one head there, and that size everywhere
  // else: two heads keep their sizes, and where full screen switches the display the key is a real mode.
  TEST(
    LegacyPictureDefault,
    TheKeyIsBorderlessWithOneHeadWhereTheDisplayKeepsItsMode
  )
  {
    EXPECT_EQ(moho::EffectivePrimaryAdapter("1024,768,60", true, true), "borderless");
    EXPECT_EQ(moho::EffectivePrimaryAdapter("1024,768,60", false, true), "1024,768,60");
    EXPECT_EQ(moho::EffectivePrimaryAdapter("1024,768,60", true, false), "1024,768,60");
    EXPECT_EQ(moho::EffectivePrimaryAdapter("1024,768,60", false, false), "1024,768,60");
    // No other key: `1024,768,0` still asks for that picture size there, and every other size costs the same.
    EXPECT_EQ(moho::EffectivePrimaryAdapter("1024,768,0", true, true), "1024,768,0");
    EXPECT_EQ(moho::EffectivePrimaryAdapter("1024,768,75", true, true), "1024,768,75");
    EXPECT_EQ(moho::EffectivePrimaryAdapter("1920,1080,60", true, true), "1920,1080,60");
    EXPECT_EQ(moho::EffectivePrimaryAdapter("1280,800,60", true, true), "1280,800,60");
    EXPECT_EQ(moho::EffectivePrimaryAdapter("windowed", true, true), "windowed");
    EXPECT_EQ(moho::EffectivePrimaryAdapter("borderless", true, true), "borderless");
    EXPECT_EQ(moho::EffectivePrimaryAdapter("overridden", true, true), "overridden");
    EXPECT_EQ(moho::EffectivePrimaryAdapter("", true, true), "");
    // Damaged text reads as itself, whole: a suffix past a NUL is part of the text, not dropped.
    EXPECT_EQ(moho::EffectivePrimaryAdapter("1024,768,60junk", true, true), "1024,768,60junk");
    EXPECT_EQ(moho::EffectivePrimaryAdapter(std::string_view{"1024,768,60\0junk", 16}, true, true).size(), 16U);
    EXPECT_EQ(moho::EffectivePrimaryAdapter(" 1024,768,60", true, true), " 1024,768,60");
    EXPECT_EQ(moho::EffectivePrimaryAdapter("1024,768,60 ", true, true), "1024,768,60 ");
    EXPECT_EQ(moho::EffectivePrimaryAdapter("1024,768,060", true, true), "1024,768,060");
    EXPECT_EQ(moho::EffectivePrimaryAdapter("1024,768", true, true), "1024,768");
    EXPECT_EQ(moho::EffectivePrimaryAdapter("abc", true, true), "abc");
  }

  // The label `SetupPrimaryAdapterSettings` (StartupClientHelpers.cpp) shows for a listed key, through the
  // function it calls for it: the old default says what it does, with one head where the display keeps its mode.
  TEST(
    LegacyPictureDefault,
    TheListedKeySaysItIsTheOldBorderlessDefault
  )
  {
    EXPECT_EQ(moho::LegacyPictureDefaultLabel("1024,768,60", true, true), "Borderless window (old default)");
    EXPECT_EQ(moho::LegacyPictureDefaultLabel("1024,768,60", false, true), "");
    EXPECT_EQ(moho::LegacyPictureDefaultLabel("1024,768,60", true, false), "");
    EXPECT_EQ(moho::LegacyPictureDefaultLabel("1024,768,60", false, false), "");
    EXPECT_EQ(moho::LegacyPictureDefaultLabel("1024,768,0", true, true), "");
    EXPECT_EQ(moho::LegacyPictureDefaultLabel("1024,768,75", true, true), "");
    EXPECT_EQ(moho::LegacyPictureDefaultLabel("1920,1080,60", true, true), "");
    EXPECT_EQ(moho::LegacyPictureDefaultLabel("borderless", true, true), "");
    EXPECT_EQ(moho::LegacyPictureDefaultLabel("windowed", true, true), "");
    EXPECT_EQ(moho::LegacyPictureDefaultLabel("", true, true), "");
    EXPECT_EQ(moho::LegacyPictureDefaultLabel("1024,768,60junk", true, true), "");
  }

  // The one "one head" count: how many heads a start makes from the kept texts (`HeadsMadeAtStartup`), which
  // startup acts on in `EffectivePrimaryAdapter` and the live count repeats afterwards (`OneHeadMade` in
  // `SC_PrimaryAdapter` and the options list). A second adapter kept makes a second head only for a
  // full-screen size; `windowed` and `borderless` make one head either way, and a second display there or not
  // changes no row.
  TEST(
    LegacyPictureDefault,
    OneHeadIsTheHeadsThisStartMakes
  )
  {
    using moho::ClassifyPrimaryAdapter;
    using moho::HeadsMadeAtStartup;
    using moho::OneHeadAtStartup;
    using moho::PrimaryAdapterKind;
    EXPECT_EQ(ClassifyPrimaryAdapter("windowed"), PrimaryAdapterKind::Windowed);
    EXPECT_EQ(ClassifyPrimaryAdapter("WINDOWED"), PrimaryAdapterKind::Windowed);
    EXPECT_EQ(ClassifyPrimaryAdapter("borderless"), PrimaryAdapterKind::Borderless);
    EXPECT_EQ(ClassifyPrimaryAdapter("Borderless"), PrimaryAdapterKind::Borderless);
    EXPECT_EQ(ClassifyPrimaryAdapter("1024,768,60"), PrimaryAdapterKind::Other);
    EXPECT_EQ(ClassifyPrimaryAdapter("overridden"), PrimaryAdapterKind::Other);
    EXPECT_EQ(ClassifyPrimaryAdapter(""), PrimaryAdapterKind::Other);
    EXPECT_EQ(ClassifyPrimaryAdapter(" windowed"), PrimaryAdapterKind::Other);
    EXPECT_EQ(ClassifyPrimaryAdapter("windowed "), PrimaryAdapterKind::Other);

    struct Case
    {
      PrimaryAdapterKind kind;
      bool secondAdapterKept;
      bool secondDisplayThere;
      int heads;
    };
    const Case cases[] = {
      // kind, second adapter kept, second display there, heads made
      {PrimaryAdapterKind::Other, false, false, 1},
      {PrimaryAdapterKind::Other, false, true, 1},
      {PrimaryAdapterKind::Other, true, false, 2},
      {PrimaryAdapterKind::Other, true, true, 2},
      {PrimaryAdapterKind::Windowed, false, false, 1},
      {PrimaryAdapterKind::Windowed, false, true, 1},
      {PrimaryAdapterKind::Windowed, true, false, 1},
      {PrimaryAdapterKind::Windowed, true, true, 1},
      {PrimaryAdapterKind::Borderless, false, false, 1},
      {PrimaryAdapterKind::Borderless, false, true, 1},
      {PrimaryAdapterKind::Borderless, true, false, 1},
      {PrimaryAdapterKind::Borderless, true, true, 1},
    };
    for (const Case& testCase : cases) {
      EXPECT_EQ(
        HeadsMadeAtStartup(testCase.kind, testCase.secondAdapterKept, testCase.secondDisplayThere), testCase.heads
      );
      EXPECT_EQ(
        OneHeadAtStartup(testCase.kind, testCase.secondAdapterKept, testCase.secondDisplayThere), testCase.heads == 1
      );
      EXPECT_EQ(moho::OneHeadMade(testCase.heads), testCase.heads == 1);
    }
    // The old default key through the startup reading, per row: a size with two heads, borderless with one,
    // whatever the second display does.
    EXPECT_EQ(
      moho::EffectivePrimaryAdapter("1024,768,60", OneHeadAtStartup(PrimaryAdapterKind::Other, true, false), true),
      "1024,768,60"
    );
    EXPECT_EQ(
      moho::EffectivePrimaryAdapter("1024,768,60", OneHeadAtStartup(PrimaryAdapterKind::Other, true, true), true),
      "1024,768,60"
    );
    EXPECT_EQ(
      moho::EffectivePrimaryAdapter("1024,768,60", OneHeadAtStartup(PrimaryAdapterKind::Other, false, false), true),
      "borderless"
    );
    EXPECT_EQ(
      moho::EffectivePrimaryAdapter("1024,768,60", OneHeadAtStartup(PrimaryAdapterKind::Other, false, true), true),
      "borderless"
    );
    // A windowed start with a second adapter kept runs on one head, so the list and Apply read the key as
    // borderless there too — the same live count the table's Windowed rows make.
    EXPECT_EQ(
      moho::EffectivePrimaryAdapter(
        moho::kLegacyPictureDefaultKey, OneHeadAtStartup(PrimaryAdapterKind::Windowed, true, true), true
      ),
      "borderless"
    );
    EXPECT_EQ(
      moho::LegacyPictureDefaultLabel(
        moho::kLegacyPictureDefaultKey, OneHeadAtStartup(PrimaryAdapterKind::Windowed, true, false), true
      ),
      "Borderless window (old default)"
    );
  }
} // namespace
