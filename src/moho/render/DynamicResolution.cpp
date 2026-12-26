// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
#include "moho/render/DynamicResolution.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <utility>

#include "scfa/core/utils/Logging.h"
#include "scfa/gal/RenderProfiler.h"
#include "scfa/gal/backends/common/DynamicResolution.h"
#include "moho/console/CConCommand.h"
#include "moho/misc/StartupHelpers.h"
#include "moho/render/Backdrop.h"
#include "moho/render/FrameLimiter.h"
#include "moho/render/TemporalAA.h"

namespace moho
{
#if SCFA_PLATFORM_ANDROID // a phone slows down as it gets warm, whatever its class: Automatic gives way then
  float ren_RenderScaleFps = -1.0f;
#else
  float ren_RenderScaleFps = 0.0f;
#endif
  float ren_RenderScaleFpsFloor = 0.5f;

  namespace
  {
    TConVar<float> gTConVar_ren_RenderScaleFps(
      "ren_RenderScaleFps",
      "With ren_Taa, or while ren_RenderScale is below 1: the frame rate the render resolution is chosen to hold. Each "
      "frame the world is drawn at a share of the view between 0.5 and ren_RenderScale, smaller while frames are late "
      "because of the graphics card and back up when it has time to spare; a frame the processor made late changes "
      "nothing. 0: the share is ren_RenderScale. -1: the frame rate limit while ren_RenderScale is 0 (Automatic), "
      "else as 0. Default 0, on Android -1.",
      &ren_RenderScaleFps
    );
    TConVar<float> gTConVar_ren_RenderScaleFpsFloor(
      "ren_RenderScaleFpsFloor",
      "ren_RenderScaleFps: the smallest share of the view the world is drawn at, 0.5 (default) to 1. A larger floor "
      "keeps the picture sharper and gives up the frame rate sooner.",
      &ren_RenderScaleFpsFloor
    );

    void ApplyCommandLine()
    {
      static bool applied = false;
      if (applied) {
        return;
      }
      applied = true;
      fa::vector<fa::string> args;
      if (!CFG_GetArgOption("/renderscalefps", 1U, &args) || args.empty()) {
        return;
      }
      const float value = static_cast<float>(std::atof(args[0].c_str()));
      if (value >= 0.0f && value <= 1000.0f) {
        ren_RenderScaleFps = value;
      } else {
        scfa::Warnf(
          "/renderscalefps %s is not a frame rate (0 to 1000); it stays at %.0f", args[0].c_str(), ren_RenderScaleFps
        );
      }
    }

    // Calls without a newly presented frame after which the device is taken to have stopped reporting (another
    // device took over, one that does not measure): a view asks once a frame, a few views a few times.
    constexpr std::uint32_t kStaleCalls = 16U;

    scfa::gal::DynamicResolution gController;
    std::uint32_t gLastFrame = 0U;
    std::uint32_t gCallsSinceFrame = 0U;
    float gShare = 1.0f;

    // The shares since the last report.
    struct Shares
    {
      double sum = 0.0;
      std::uint32_t frames = 0U;
      float lowest = 1.0f;
      float highest = 0.0f;
    };
    Shares gShares;
  } // namespace

  float REN_DynamicRenderScale(
    const float ceiling
  )
  {
    ApplyCommandLine();
    const scfa::gal::FramePacing& pacing = scfa::gal::gFramePacing;
    const float targetFps =
      scfa::gal::DynamicResolutionTargetFps(ren_RenderScaleFps, ren_RenderScale == 0.0f, FrameLimitFps());
    if (!(targetFps > 0.0f) || pacing.gpuWaitMs < 0.0f) {
      gController.Reset();
      gShare = ceiling;
      return ceiling;
    }
    // One decision for each presented frame, however many times a frame asks.
    if (pacing.frame != gLastFrame) {
      gLastFrame = pacing.frame;
      gCallsSinceFrame = 0U;
      scfa::gal::DynamicResolution::Settings settings;
      settings.targetFps = targetFps;
      // Written so that a value that is no number gives 0.5 too.
      settings.floor = ren_RenderScaleFpsFloor >= 0.5f ? std::min(ren_RenderScaleFpsFloor, 1.0f) : 0.5f;
      settings.ceiling = ceiling;
      gShare = gController.Frame(settings, pacing.frameMs, pacing.gpuWaitMs);
      if (!REN_BackdropActive()) { // the log is about the games played
        gShares.sum += gShare;
        ++gShares.frames;
        gShares.lowest = std::min(gShares.lowest, gShare);
        gShares.highest = std::max(gShares.highest, gShare);
      }
    } else if (++gCallsSinceFrame > kStaleCalls) {
      gCallsSinceFrame = kStaleCalls;
      gController.Reset();
      gShare = ceiling;
      return ceiling;
    }
    gShare = std::clamp(gShare, std::min(0.5f, ceiling), ceiling);
    SCFA_PROFILE_COUNT("ren.renderscale.percent", gShare * 100.0f + 0.5f);
    return gShare;
  }

  std::string REN_DynamicRenderScaleReport()
  {
    const Shares shares = std::exchange(gShares, Shares{});
    if (shares.frames == 0U) {
      return {};
    }
    char text[80];
    std::snprintf(
      text,
      sizeof(text),
      "; render resolution %.0f %% on average, %.0f to %.0f",
      100.0 * shares.sum / shares.frames,
      100.0f * shares.lowest,
      100.0f * shares.highest
    );
    return text;
  }
} // namespace moho
