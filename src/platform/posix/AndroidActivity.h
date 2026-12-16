// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
#pragma once

#include <utility>

#include <SDL3/SDL_system.h>
#include <jni.h>

/** Added in our engine implementation: the app's Java side, for the engine. Android only. */
namespace platform::android
{
  // Calls the game's activity's (android/app's GameActivity) method `name` of `signature` with `call`, which gets the
  // JNI environment, the activity and the method, from any thread SDL's JNI attaches.
  template <class Call>
  bool CallActivity(
    const char* const name,
    const char* const signature,
    Call&& call
  )
  {
    auto* const env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
    const auto activity = static_cast<jobject>(SDL_GetAndroidActivity()); // a local reference, released below
    if (env == nullptr || activity == nullptr) {
      return false;
    }
    const jclass type = env->GetObjectClass(activity);
    const jmethodID method = env->GetMethodID(type, name, signature);
    const bool found = method != nullptr;
    if (found) {
      std::forward<Call>(call)(env, activity, method);
    }
    const bool failed = env->ExceptionCheck() == JNI_TRUE;
    if (failed) {
      env->ExceptionClear();
    }
    env->DeleteLocalRef(type);
    env->DeleteLocalRef(activity);
    return found && !failed;
  }
} // namespace platform::android
