// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
// Added in our engine implementation: platform/Power.h on SDL3. SDL_GetPowerInfo needs no SDL_Init; the
// build turns SDL's power subsystem on for it (cmake/deps/sdl3/CMakeLists.txt).

#include "platform/Power.h"

#include <SDL3/SDL_power.h>

#if SCFA_PLATFORM_ANDROID // its game modes and its heat
#include <chrono>

#include "platform/posix/AndroidActivity.h"
#include "scfa/core/utils/Logging.h"
#endif

namespace platform::power
{
  bool HasBattery() noexcept
  {
    switch (SDL_GetPowerInfo(nullptr, nullptr)) {
    case SDL_POWERSTATE_ON_BATTERY:
    case SDL_POWERSTATE_CHARGING:
    case SDL_POWERSTATE_CHARGED:
      return true;
    default:
      return false;
    }
  }

#if SCFA_PLATFORM_ANDROID // the game's mode is the system's to say (GameActivity.gameMode)
  bool SavesBattery() noexcept
  {
    using Clock = std::chrono::steady_clock;
    constexpr const char* kNames[] = {"none", "standard", "performance", "battery saver", "custom"}; // GameManager's
    constexpr jint kBatterySaver = 3;
    static Clock::time_point nextLook{};
    static jint mode = -1;
    const Clock::time_point now = Clock::now();
    if (now >= nextLook) {
      nextLook = now + std::chrono::seconds(1);
      jint asked = 0;
      (void)android::CallActivity(
        "gameMode", "()I", [&asked](JNIEnv* const env, const jobject activity, const jmethodID method) {
        asked = env->CallIntMethod(activity, method);
      }
      );
      if (asked != mode) {
        mode = asked;
        scfa::Logf("The phone's mode for this game: %s", mode >= 0 && mode < 5 ? kNames[mode] : "unknown");
      }
    }
    return mode == kBatterySaver;
  }

  int Heat() noexcept
  {
    jint heat = -1;
    (void)android::CallActivity(
      "heat", "()I", [&heat](JNIEnv* const env, const jobject activity, const jmethodID method) {
      heat = env->CallIntMethod(activity, method);
    }
    );
    return heat;
  }
#endif
} // namespace platform::power
