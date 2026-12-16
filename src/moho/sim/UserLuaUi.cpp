// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
#include "moho/sim/UserLuaPrivate.h"
#include "moho/app/OnlineLauncher.h"

#include <mutex>

namespace
{
  /**
   * Checks whether `/sounds/voice/<language>` exists in the mounted virtual file-system lane. The log names a language
   * without it, once: otherwise only the banks a mission doesn't find tell, much later, why it has no voices.
   */
  [[nodiscard]] bool HasLocalizedVoiceDirectory(
    const fa::string& language
  )
  {
    const fa::string voiceDirectory = scfa::STR_Printf("/sounds/voice/%s", language.c_str());
    if (FILE_GetFileInfo(voiceDirectory.c_str(), nullptr, false)) {
      return true;
    }

    // Lua asks on the main thread, AudioSetLanguage also on the one that builds the sound manager.
    static std::mutex reportedLock;
    static std::set<std::string> reported;
    const std::lock_guard<std::mutex> guard(reportedLock);
    if (reported.emplace(language.c_str()).second) {
      scfa::Warnf(
        "SND: the game files have no voices for language '%s' (%s)", language.c_str(), voiceDirectory.c_str()
      );
    }
    return false;
  }

  constexpr const char* kAudioSetLanguageUserHelpText = "AudioSetLanguage(name)";
  constexpr const char* kClearFrameHelpText =
    "ClearFrame(int head) - destroy all controls in frame, nil head will clear all frames";
  constexpr const char* kEngineStartFrontEndUIHelpText =
    "EngineStartFrontEndUI() - kill current UI and start main menu from top";
  constexpr const char* kEngineStartSplashScreensHelpText =
    "EngineStartSplashScreens() - kill current UI and start splash screens";
  constexpr const char* kExitApplicationHelpText = "ExitApplication - request that the application shut down";
  constexpr const char* kGetCurrentUIStateHelpText =
    "state GetCurrentUIState() - returns 'splash', 'frontend' or 'game' depending on the current state of the ui";
  constexpr const char* kGetFrameHelpText = "frame GetFrame(int head) - return the root UI frame for a given head";
  constexpr const char* kGetMouseScreenPosHelpText = "vector GetMouseScreenPos()";
  constexpr const char* kGetMouseWorldPosUserHelpText = "vector GetMouseWorldPos()";
  constexpr const char* kGetNumRootFramesHelpText =
    "int GetNumRootFrames() - returns the current number of root frames (typically one per head";
  constexpr const char* kHasLocalizedVOUserHelpText = "HasLocalizedVO(languageCode)";
  constexpr const char* kLuaExpectedArgsWarning = "%s\n  requires %d args, but got %d";
  constexpr const char* kLuaInvalidBoolWarning = "%s\n  argument %d is invalid, use as boolean";
  constexpr const char* kRenderOverlayEconomyHelpText = "RenderOverlayEconomy(bool)";
  constexpr const char* kRenderOverlayIntelHelpText = "RenderOverlayIntel(bool)";
  constexpr const char* kRenderOverlayMilitaryHelpText = "RenderOverlayMilitary(bool)";
  constexpr const char* kSetInvertMidMouseButtonHelpText = "SetInvertMidMouseButton";
  constexpr const char* kSetOverlayFiltersHelpText = "SetOverlayFilters(list)";
  constexpr const char* kTeamColorModeHelpText = "TeamColorMode(bool)";

  // Help texts of the sim functions the user state registers too (moho/sim/Sim.cpp).
  constexpr const char* kGetTimeForProfileHelpText = "(OriginTime)";
  constexpr const char* kGetDepositsAroundPointHelpText = "(X, Z, Radius, Type)";

  /**
   * FA-Binary-Patches section/TeamColorMode.cpp (`TeamColorMode` stub): reads hex colours separated by any non-hex
   * character ("ffrrggbb,ffrrggbb,...") into `teamcolors` from slot 0; slots the text does not reach keep their values.
   */
  void ParseTeamColorPalette(
    const char* const text
  )
  {
    const char* cursor = text;
    for (std::size_t slot = 0; *cursor != '\0' && slot < moho::kTeamColorPaletteSize; ++slot) {
      std::uint32_t color = 0u;
      for (;; ++cursor) {
        const char c = *cursor;
        std::uint32_t digit = 0u;
        if (c >= '0' && c <= '9') {
          digit = static_cast<std::uint32_t>(c - '0');
        } else if (c >= 'A' && c <= 'F') {
          digit = static_cast<std::uint32_t>(c - 'A' + 10);
        } else if (c >= 'a' && c <= 'f') {
          digit = static_cast<std::uint32_t>(c - 'a' + 10);
        } else {
          break;
        }
        color = (color << 4) + digit;
      }
      moho::teamcolors[slot] = color;
      if (*cursor == '\0') {
        break;
      }
      ++cursor;
    }
  }
  constexpr const char* kUiLayerNotInitializedText = "UI layer is not initialized yet.";
} // namespace

/**
 * Casts Lua callback state, validates zero args, and starts splash-screen UI.
 */
int moho::func_EngineStartSplashScreens(
  lua_State* const luaContext
)
{
  LuaPlus::LuaState* const state = LuaPlus::LuaState::CastState(luaContext);
  moho::SCR_ExpectExactArgs(state, 0, kEngineStartSplashScreensHelpText);

  (void)UI_StartSplashScreens();
  return 0;
}

/**
 * Publishes the global Lua binder definition for `EngineStartSplashScreens`.
 */
moho::CScrLuaInitForm* moho::func_EngineStartSplashScreens_LuaFuncDef()
{
  static CScrLuaBinder binder(
    moho::SCR_UserLuaInitSet(),
    "EngineStartSplashScreens",
    &moho::func_EngineStartSplashScreens,
    nullptr,
    "<global>",
    kEngineStartSplashScreensHelpText
  );
  return &binder;
}

/**
 * Casts Lua callback state, validates zero args, and starts front-end UI.
 */
int moho::cfunc_EngineStartFrontEndUI(
  lua_State* const luaContext
)
{
  LuaPlus::LuaState* const state = LuaPlus::LuaState::CastState(luaContext);
  moho::SCR_ExpectExactArgs(state, 0, kEngineStartFrontEndUIHelpText);

  (void)UI_StartFrontEnd();
  return 0;
}

/**
 * Publishes the global Lua binder definition for `EngineStartFrontEndUI`.
 */
moho::CScrLuaInitForm* moho::func_EngineStartFrontEndUI_LuaFuncDef()
{
  static CScrLuaBinder binder(
    moho::SCR_UserLuaInitSet(),
    "EngineStartFrontEndUI",
    &moho::cfunc_EngineStartFrontEndUI,
    nullptr,
    "<global>",
    kEngineStartFrontEndUIHelpText
  );
  return &binder;
}

/**
 * Casts Lua callback state, validates zero args, and requests app shutdown.
 */
int moho::cfunc_ExitApplication(
  lua_State* const luaContext
)
{
  LuaPlus::LuaState* const state = LuaPlus::LuaState::CastState(luaContext);
  moho::SCR_ExpectExactArgs(state, 0, kExitApplicationHelpText);

  // Added in our engine implementation (in-game launcher plan, WP4): a match the in-game launcher started goes
  // back to the launcher instead; in launcher mode a finished game never quits.
  if (moho::ONLINE_ReturnToLauncherInsteadOfQuitting()) {
    return 0;
  }
  gShellApp->ExitMainLoop();
  return 0;
}

/**
 * Publishes the global Lua binder definition for `ExitApplication`.
 */
moho::CScrLuaInitForm* moho::func_ExitApplication_LuaFuncDef()
{
  static CScrLuaBinder binder(
    moho::SCR_UserLuaInitSet(),
    "ExitApplication",
    &moho::cfunc_ExitApplication,
    nullptr,
    "<global>",
    kExitApplicationHelpText
  );
  return &binder;
}

/**
 * Unwraps Lua callback context and dispatches to `cfunc_GetFrameL`.
 */
int moho::cfunc_GetFrame(
  lua_State* const luaContext
)
{
  return cfunc_GetFrameL(moho::SCR_ResolveBindingState(luaContext));
}

/**
 * Publishes the global Lua binder definition for `GetFrame`.
 */
moho::CScrLuaInitForm* moho::func_GetFrame_LuaFuncDef()
{
  static CScrLuaBinder binder(
    moho::SCR_UserLuaInitSet(), "GetFrame", &moho::cfunc_GetFrame, nullptr, "<global>", kGetFrameHelpText
  );
  return &binder;
}

/**
 * Resolves one root UI frame index and pushes the corresponding Lua frame
 * object when it belongs to the same root Lua state.
 */
int moho::cfunc_GetFrameL(
  LuaPlus::LuaState* const state
)
{
  if (!state || !state->m_state) {
    return 0;
  }

  lua_State* const rawState = state->m_state;
  moho::SCR_ExpectExactArgs(state, 1, kGetFrameHelpText);

  CUIManager* const uiManager = static_cast<CUIManager*>(UI_GetManager());
  if (uiManager == nullptr || !uiManager->HasFrames()) {
    LuaPlus::LuaState::Error(state, kUiLayerNotInitializedText);
    return 1;
  }

  LuaPlus::LuaStackObject headArg(state, 1);
  if (lua_type(rawState, 1) != LUA_TNUMBER) {
    headArg.TypeError("number");
  }

  const int frameHead = static_cast<int>(lua_tonumber(rawState, 1));
  if (frameHead < 0 || static_cast<std::size_t>(frameHead) >= uiManager->mFrames.Size()) {
    return 0;
  }

  CMauiFrame* const frame = uiManager->mFrames[static_cast<std::size_t>(frameHead)].get();
  if (frame == nullptr) {
    return 0;
  }

  if (frame->mLuaObj.m_state != state->m_rootState) {
    return 0;
  }

  frame->mLuaObj.PushStack(state);
  return 1;
}

/**
 * Unwraps Lua callback context and dispatches to `cfunc_ClearFrameL`.
 */
int moho::cfunc_ClearFrame(
  lua_State* const luaContext
)
{
  return cfunc_ClearFrameL(moho::SCR_ResolveBindingState(luaContext));
}

/**
 * Publishes the global Lua binder definition for `ClearFrame`.
 */
moho::CScrLuaInitForm* moho::func_ClearFrame_LuaFuncDef()
{
  static CScrLuaBinder binder(
    moho::SCR_UserLuaInitSet(), "ClearFrame", &moho::cfunc_ClearFrame, nullptr, "<global>", kClearFrameHelpText
  );
  return &binder;
}

/**
 * Clears one frame by index or all frames when the optional argument is nil.
 */
int moho::cfunc_ClearFrameL(
  LuaPlus::LuaState* const state
)
{
  if (!state || !state->m_state) {
    return 0;
  }

  lua_State* const rawState = state->m_state;
  const int argumentCount = lua_gettop(rawState);
  if (argumentCount >= 2) {
    LuaPlus::LuaState::Error(
      state, "%s\n  accepts %d to %d arguments, but received %d", kClearFrameHelpText, 0, 1, argumentCount
    );
  }

  lua_settop(rawState, 1);

  CUIManager* const uiManager = static_cast<CUIManager*>(UI_GetManager());
  if (uiManager == nullptr || !uiManager->HasFrames()) {
    LuaPlus::LuaState::Error(state, kUiLayerNotInitializedText);
    return 0;
  }

  int frameHead = -1;
  if (lua_type(rawState, 1) != LUA_TNIL) {
    LuaPlus::LuaStackObject headArg(state, 1);
    frameHead = static_cast<int>(headArg.ToNumber());
  }

  uiManager->ClearChildren(frameHead);
  return 0;
}

/**
 * Unwraps Lua callback context and dispatches to `cfunc_GetNumRootFramesL`.
 */
int moho::cfunc_GetNumRootFrames(
  lua_State* const luaContext
)
{
  return cfunc_GetNumRootFramesL(moho::SCR_ResolveBindingState(luaContext));
}

/**
 * Publishes the global Lua binder definition for `GetNumRootFrames`.
 */
moho::CScrLuaInitForm* moho::func_GetNumRootFrames_LuaFuncDef()
{
  static CScrLuaBinder binder(
    moho::SCR_UserLuaInitSet(),
    "GetNumRootFrames",
    &moho::cfunc_GetNumRootFrames,
    nullptr,
    "<global>",
    kGetNumRootFramesHelpText
  );
  return &binder;
}

/**
 * Pushes the current root-frame count as a Lua number.
 */
int moho::cfunc_GetNumRootFramesL(
  LuaPlus::LuaState* const state
)
{
  if (!state || !state->m_state) {
    return 0;
  }

  lua_State* const rawState = state->m_state;
  moho::SCR_ExpectExactArgs(state, 0, kGetNumRootFramesHelpText);

  CUIManager* const uiManager = static_cast<CUIManager*>(UI_GetManager());
  if (uiManager != nullptr && uiManager->HasFrames()) {
    lua_pushnumber(rawState, static_cast<float>(uiManager->mFrames.Size()));
    (void)lua_gettop(rawState);
  } else {
    LuaPlus::LuaState::Error(state, kUiLayerNotInitializedText);
  }

  return 1;
}

/**
 * Unwraps Lua callback context and dispatches to `cfunc_GetCurrentUIStateL`.
 */
int moho::cfunc_GetCurrentUIState(
  lua_State* const luaContext
)
{
  return cfunc_GetCurrentUIStateL(moho::SCR_ResolveBindingState(luaContext));
}

/**
 * Publishes the global Lua binder definition for `GetCurrentUIState`.
 */
moho::CScrLuaInitForm* moho::func_GetCurrentUIState_LuaFuncDef()
{
  static CScrLuaBinder binder(
    moho::SCR_UserLuaInitSet(),
    "GetCurrentUIState",
    &moho::cfunc_GetCurrentUIState,
    nullptr,
    "<global>",
    kGetCurrentUIStateHelpText
  );
  return &binder;
}

/**
 * Pushes current UI-state lexical value (`splash`, `frontend`, or `game`).
 */
int moho::cfunc_GetCurrentUIStateL(
  LuaPlus::LuaState* const state
)
{
  if (!state || !state->m_state) {
    return 0;
  }

  lua_State* const rawState = state->m_state;
  moho::SCR_ExpectExactArgs(state, 0, kGetCurrentUIStateHelpText);

  scfa::RRef currentUiStateRef{};
  scfa::RRef::CurrentUIState(&currentUiStateRef);
  const fa::string lexical = currentUiStateRef.GetLexical();
  lua_pushstring(rawState, lexical.c_str());
  (void)lua_gettop(rawState);
  return 1;
}

/**
 * Publishes the global Lua binder definition for `GetMouseWorldPos`.
 */
moho::CScrLuaInitForm* moho::func_GetMouseWorldPosUser_LuaFuncDef()
{
  static CScrLuaBinder binder(
    moho::SCR_UserLuaInitSet(),
    "GetMouseWorldPos",
    &moho::cfunc_GetMouseWorldPos,
    nullptr,
    "<global>",
    kGetMouseWorldPosUserHelpText
  );
  return &binder;
}

/** Publishes the user-lane Lua binder definition for global `GetTimeForProfile`. */
moho::CScrLuaInitForm* moho::func_GetTimeForProfileUser_LuaFuncDef()
{
  static CScrLuaBinder binder(
    moho::SCR_UserLuaInitSet(),
    "GetTimeForProfile",
    &moho::cfunc_GetTimeForProfileSim,
    nullptr,
    "<global>",
    kGetTimeForProfileHelpText
  );
  return &binder;
}

/**
 * Publishes the user-lane Lua binder definition for global `GetDepositsAroundPoint`
 * (section/SimGetDepositsAroundPoint.cpp `UIRegFunc SGDAPRegDesc`).
 */
moho::CScrLuaInitForm* moho::func_GetDepositsAroundPointUser_LuaFuncDef()
{
  static CScrLuaBinder binder(
    moho::SCR_UserLuaInitSet(),
    "GetDepositsAroundPoint",
    &moho::cfunc_GetDepositsAroundPointUser,
    nullptr,
    "<global>",
    kGetDepositsAroundPointHelpText
  );
  return &binder;
}

/**
 * Unwraps Lua callback context and dispatches to `cfunc_GetMouseScreenPosL`.
 */
int moho::cfunc_GetMouseScreenPos(
  lua_State* const luaContext
)
{
  return cfunc_GetMouseScreenPosL(moho::SCR_ResolveBindingState(luaContext));
}

/**
 * Publishes the global Lua binder definition for `GetMouseScreenPos`.
 */
moho::CScrLuaInitForm* moho::func_GetMouseScreenPos_LuaFuncDef()
{
  static CScrLuaBinder binder(
    moho::SCR_UserLuaInitSet(),
    "GetMouseScreenPos",
    &moho::cfunc_GetMouseScreenPos,
    nullptr,
    "<global>",
    kGetMouseScreenPosHelpText
  );
  return &binder;
}

/**
 * Pushes current screen-space mouse position as one Lua vector.
 */
int moho::cfunc_GetMouseScreenPosL(
  LuaPlus::LuaState* const state
)
{
  if (!state || !state->m_state) {
    return 0;
  }

  moho::SCR_ExpectExactArgs(state, 0, kGetMouseScreenPosHelpText);

  const CWldSession* const session = WLD_GetActiveSession();
  if (session == nullptr) {
    LuaPlus::LuaState::Error(state, kNoSessionStartedText);
  }

  const LuaPlus::LuaObject screenPositionObject =
    SCR_ToLua<moho::math::Vector2<float>>(state, session->mCursorInfo.mMouseScreenPos);
  screenPositionObject.PushStack(state);
  return 1;
}

/**
 * Puts the one argument, as a string read as UTF-8, on the Windows clipboard through `WIN_CopyToClipboard` and returns
 * whether that worked.
 */
int moho::cfunc_CopyToClipboard(
  lua_State* const luaContext
)
{
  LuaPlus::LuaState* const state = SCR_ResolveBindingState(luaContext);
  const int argumentCount = lua_gettop(luaContext);
  if (argumentCount != 1) {
    LuaPlus::LuaState::Error(state, kLuaExpectedArgsWarning, "LuaCopyToClipboard", 1, argumentCount);
  }

  // The patch converts `lua_tostring` with `wstring(const char*)`, i.e.
  // `scfa::STR_Utf8ToWide`. A non-string argument (nil) copies the empty string
  // here instead of handing that conversion a null pointer.
  const char* const text = lua_tostring(luaContext, 1);
  const std::wstring wideText = scfa::STR_Utf8ToWide(text != nullptr ? text : "");
  lua_pushboolean(luaContext, WIN_CopyToClipboard(wideText.c_str()) ? 1 : 0);
  return 1;
}

moho::CScrLuaInitForm* moho::func_CopyToClipboard_LuaFuncDef()
{
  static CScrLuaBinder binder(
    moho::SCR_UserLuaInitSet(),
    "CopyToClipboard",
    &moho::cfunc_CopyToClipboard,
    nullptr,
    "<global>",
    "CopyToClipboard(val):bool"
  );
  return &binder;
}

/**
 * Unwraps raw Lua callback context and forwards to `cfunc_SetOverlayFiltersL`.
 */
int moho::cfunc_SetOverlayFilters(
  lua_State* const luaContext
)
{
  return cfunc_SetOverlayFiltersL(moho::SCR_ResolveBindingState(luaContext));
}

/**
 * Publishes the global Lua binder definition for `SetOverlayFilters`.
 */
moho::CScrLuaInitForm* moho::func_SetOverlayFilters_LuaFuncDef()
{
  static CScrLuaBinder binder(
    moho::SCR_UserLuaInitSet(),
    "SetOverlayFilters",
    &moho::cfunc_SetOverlayFilters,
    nullptr,
    "<global>",
    kSetOverlayFiltersHelpText
  );
  return &binder;
}

/**
 * Reads one Lua table of overlay filter strings and replaces
 * `CWldSession::mOverlayFilters`.
 */
int moho::cfunc_SetOverlayFiltersL(
  LuaPlus::LuaState* const state
)
{
  if (!state || !state->m_state) {
    return 0;
  }

  moho::SCR_ExpectExactArgs(state, 1, kSetOverlayFiltersHelpText);

  CWldSession* const session = WLD_GetActiveSession();
  if (!session) {
    return 0;
  }

  LuaPlus::LuaObject filterTable(LuaPlus::LuaStackObject(state, 1));
  if (!filterTable.IsTable()) {
    return 0;
  }

  fa::vector<fa::string> parsedFilters{};
  for (LuaPlus::LuaTableIterator iter(&filterTable, 1); !iter.m_isDone; iter.Next()) {
    LuaPlus::LuaObject filterValue = iter.GetValue();
    const char* const filterText = filterValue.GetString();
    parsedFilters.push_back(fa::string(filterText, std::strlen(filterText)));
  }

  session->mOverlayFilters = std::move(parsedFilters);
  return 0;
}

/**
 * Retains legacy `RenderOverlayMilitary(bool)` argument validation and emits a
 * deprecation warning.
 */
int moho::cfunc_RenderOverlayMilitary(
  lua_State* const luaContext
)
{
  LuaPlus::LuaState* const state = LuaPlus::LuaState::CastState(luaContext);
  moho::SCR_ExpectExactArgs(state, 1, kRenderOverlayMilitaryHelpText);
  scfa::Warnf("RenderOverlayMilitary is obsolete");
  return 0;
}

/**
 * Publishes the global user-Lua binder definition for `RenderOverlayMilitary`.
 */
moho::CScrLuaInitForm* moho::func_RenderOverlayMilitary_LuaFuncDef()
{
  static CScrLuaBinder binder(
    moho::SCR_UserLuaInitSet(),
    "RenderOverlayMilitary",
    &moho::cfunc_RenderOverlayMilitary,
    nullptr,
    "<global>",
    kRenderOverlayMilitaryHelpText
  );
  return &binder;
}

/**
 * Retains legacy `RenderOverlayIntel(bool)` argument validation and emits a
 * deprecation warning.
 */
int moho::cfunc_RenderOverlayIntel(
  lua_State* const luaContext
)
{
  LuaPlus::LuaState* const state = LuaPlus::LuaState::CastState(luaContext);
  moho::SCR_ExpectExactArgs(state, 1, kRenderOverlayIntelHelpText);
  scfa::Warnf("RenderOverlayIntel is obsolete");
  return 0;
}

/**
 * Publishes the global user-Lua binder definition for `RenderOverlayIntel`.
 */
moho::CScrLuaInitForm* moho::func_RenderOverlayIntel_LuaFuncDef()
{
  static CScrLuaBinder binder(
    moho::SCR_UserLuaInitSet(),
    "RenderOverlayIntel",
    &moho::cfunc_RenderOverlayIntel,
    nullptr,
    "<global>",
    kRenderOverlayIntelHelpText
  );
  return &binder;
}

/**
 * Unwraps Lua callback context and dispatches to
 * `cfunc_RenderOverlayEconomyL`.
 */
int moho::cfunc_RenderOverlayEconomy(
  lua_State* const luaContext
)
{
  return cfunc_RenderOverlayEconomyL(moho::SCR_ResolveBindingState(luaContext));
}

/**
 * Publishes the global user-Lua binder definition for
 * `RenderOverlayEconomy`.
 */
moho::CScrLuaInitForm* moho::func_RenderOverlayEconomy_LuaFuncDef()
{
  static CScrLuaBinder binder(
    moho::SCR_UserLuaInitSet(),
    "RenderOverlayEconomy",
    &moho::cfunc_RenderOverlayEconomy,
    nullptr,
    "<global>",
    kRenderOverlayEconomyHelpText
  );
  return &binder;
}

/**
 * Reads one Lua bool and updates the active user session economy-overlay flag.
 */
int moho::cfunc_RenderOverlayEconomyL(
  LuaPlus::LuaState* const state
)
{
  moho::SCR_ExpectExactArgs(state, 1, kRenderOverlayEconomyHelpText);

  if (CWldSession* const session = WLD_GetActiveSession()) {
    const LuaPlus::LuaStackObject enabledArg(state, 1);
    session->DisplayEconomyOverlay = enabledArg.GetBoolean();
  }
  return 0;
}

/**
 * Unwraps Lua callback context and dispatches to `cfunc_TeamColorModeL`.
 */
int moho::cfunc_TeamColorMode(
  lua_State* const luaContext
)
{
  return cfunc_TeamColorModeL(moho::SCR_ResolveBindingState(luaContext));
}

/**
 * Publishes the global user-Lua binder definition for `TeamColorMode`.
 */
moho::CScrLuaInitForm* moho::func_TeamColorMode_LuaFuncDef()
{
  static CScrLuaBinder binder(
    moho::SCR_UserLuaInitSet(), "TeamColorMode", &moho::cfunc_TeamColorMode, nullptr, "<global>", kTeamColorModeHelpText
  );
  return &binder;
}

/** A Lua bool turns the active user session's team-color mode on or off. */
int moho::cfunc_TeamColorModeL(
  LuaPlus::LuaState* const state
)
{
  moho::SCR_ExpectExactArgs(state, 1, kTeamColorModeHelpText);

  if (CWldSession* const session = WLD_GetActiveSession()) {
    const LuaPlus::LuaStackObject modeArg(state, 1);
    const int argumentType = lua_type(state->m_state, 1);
    if (argumentType == LUA_TSTRING || argumentType == LUA_TNUMBER) {
      ParseTeamColorPalette(lua_tostring(state->m_state, 1));
      return 0;
    }
    if (argumentType != LUA_TBOOLEAN) {
      modeArg.TypeError("bool");
    }
    session->mTeamColorMode = modeArg.GetBoolean();
  }
  return 0;
}

/**
 * Reads one Lua boolean, patches middle-mouse scrub opcodes to add/sub mode,
 * and preserves page protection around the patch write.
 */
int moho::cfunc_SetInvertMidMouseButton(
  lua_State* const luaContext
)
{
  const int argumentCount = lua_gettop(luaContext);
  if (argumentCount != 1) {
    scfa::Warnf(kLuaExpectedArgsWarning, kSetInvertMidMouseButtonHelpText, 1, argumentCount);
  }

  if (lua_type(luaContext, 1) != LUA_TBOOLEAN) {
    scfa::Warnf(kLuaInvalidBoolWarning, kSetInvertMidMouseButtonHelpText, 1);
  }

  const bool invertMiddleMouse = lua_toboolean(luaContext, 1) != 0;
  UI_SetInvertMidMouseScrub(invertMiddleMouse);
  return 0;
}

/**
 * Publishes the global Lua binder definition for `SetInvertMidMouseButton`. `/lua/options/options.lua` calls the global
 * from the `invert_middle_mouse_button` option's `set` handler, which runs at startup.
 */
moho::CScrLuaInitForm* moho::func_SetInvertMidMouseButton_LuaFuncDef()
{
  static CScrLuaBinder binder(
    moho::SCR_UserLuaInitSet(),
    "SetInvertMidMouseButton",
    &moho::cfunc_SetInvertMidMouseButton,
    nullptr,
    "<global>",
    kSetInvertMidMouseButtonHelpText
  );
  return &binder;
}

/**
 * Unwraps Lua callback state and forwards to `cfunc_AudioSetLanguageUserL`.
 */
int moho::cfunc_AudioSetLanguageUser(
  lua_State* const luaContext
)
{
  return cfunc_AudioSetLanguageUserL(moho::SCR_ResolveBindingState(luaContext));
}

/**
 * Publishes user-lane global `AudioSetLanguage(name)` Lua binder definition.
 */
moho::CScrLuaInitForm* moho::func_AudioSetLanguageUser_LuaFuncDef()
{
  static CScrLuaBinder binder(
    moho::SCR_UserLuaInitSet(),
    "AudioSetLanguage",
    &moho::cfunc_AudioSetLanguageUser,
    nullptr,
    "<global>",
    kAudioSetLanguageUserHelpText
  );
  return &binder;
}

/**
 * Validates one language code, then rebuilds localized voice/tutorial engines
 * when the normalized language tag changes and localized VO data exists.
 */
int moho::cfunc_AudioSetLanguageUserL(
  LuaPlus::LuaState* const state
)
{
  moho::SCR_ExpectExactArgs(state, 1, kAudioSetLanguageUserHelpText);

  LuaPlus::LuaStackObject languageArg(state, 1);
  const char* languageText = lua_tostring(state->m_state, 1);
  if (languageText == nullptr) {
    LuaPlus::LuaStackObject::TypeError(&languageArg, "string");
    languageText = "";
  }

  // Added in our engine implementation (snd_CreateEarly): while the sound manager is still being
  // built, the language is set by the thread building it, right after; nothing comes back to Lua
  // either way.
  const fa::string normalizedLanguage = scfa::STR_ToLower(languageText);
  USER_WithSound([normalizedLanguage](IUserSoundManager* const sound) {
    CUserSoundManager* const userSound = static_cast<CUserSoundManager*>(sound);
    if (userSound == nullptr) {
      return;
    }

    if (normalizedLanguage == userSound->mLanguageTag || !HasLocalizedVoiceDirectory(normalizedLanguage)) {
      return;
    }

    fa::string localizedRootPath = scfa::STR_Printf("/sounds/voice/%s", normalizedLanguage.c_str());
    if (AudioEngine* const voiceEngine = userSound->mTutorialEngine.get(); voiceEngine != nullptr) {
      voiceEngine->Shutdown();
    }
    userSound->mTutorialEngine = AudioEngine::Create(localizedRootPath.c_str());

    localizedRootPath.append("/tutorials");
    if (AudioEngine* const tutorialEngine = userSound->mAmbientEngine.get(); tutorialEngine != nullptr) {
      tutorialEngine->Shutdown();
    }
    userSound->mAmbientEngine = AudioEngine::Create(localizedRootPath.c_str());

    userSound->mLanguageTag.assign(normalizedLanguage, 0u, fa::string::npos);
  });
  return 0;
}

/**
 * Returns whether the requested localized voice directory exists.
 */
int moho::cfunc_HasLocalizedVOUserL(
  LuaPlus::LuaState* const state
)
{
  moho::SCR_ExpectExactArgs(state, 1, kHasLocalizedVOUserHelpText);

  LuaPlus::LuaStackObject languageArg(state, 1);
  const char* languageText = lua_tostring(state->m_state, 1);
  if (languageText == nullptr) {
    LuaPlus::LuaStackObject::TypeError(&languageArg, "string");
    languageText = "";
  }

  const fa::string language(languageText);
  lua_pushboolean(state->m_state, HasLocalizedVoiceDirectory(language) ? 1 : 0);
  (void)lua_gettop(state->m_state);
  return 1;
}

/**
 * Unwraps Lua callback state and forwards to `cfunc_HasLocalizedVOUserL`.
 */
int moho::cfunc_HasLocalizedVOUser(
  lua_State* const luaContext
)
{
  return cfunc_HasLocalizedVOUserL(moho::SCR_ResolveBindingState(luaContext));
}

/**
 * Publishes the global Lua binder definition for `HasLocalizedVO`.
 */
moho::CScrLuaInitForm* moho::func_HasLocalizedVOUser_LuaFuncDef()
{
  static CScrLuaBinder binder(
    moho::SCR_UserLuaInitSet(),
    "HasLocalizedVO",
    &moho::cfunc_HasLocalizedVOUser,
    nullptr,
    "<global>",
    kHasLocalizedVOUserHelpText
  );
  return &binder;
}
