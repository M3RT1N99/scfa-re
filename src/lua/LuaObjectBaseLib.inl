// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
// Part of LuaObject.cpp, included there: the base library and coroutines (lbaselib).

/**
 * Optionally sets GC threshold from arg-1 and returns no values.
 */
int luaB_collectgarbage(
  lua_State* const state
)
{
  const lua_Number threshold = luaL_optnumber(state, 1, 0.0f);
  lua_setgcthreshold(state, static_cast<int>(threshold));
  // Added in our engine implementation (lua_IncrementalGC, #278): a frame-driven UI state skips
  // the collection lua_setgcthreshold asks for, so a script's own request runs the incremental
  // collector's full cycle.
  global_State* const globalState = state->l_G;
  if (
    moho::lua_IncrementalGC && moho::lua_incremental::IsUiState(globalState) &&
    globalState->nblocks >= globalState->GCthreshold
  ) {
    scfa_lua51_gc_full(state);
  }
  return 0;
}

/**
 * Replaces arg-1 with the interned type-name string lane from
 * `global_State::typenames` and returns it.
 */
int luaB_type(
  lua_State* const state
)
{
  luaL_checkany(state, 1);

  TObject* const top = state->top;
  const int valueTypeTag = (top - 1)->tt;
  TString* const typeName = state->l_G->typenames[valueTypeTag];
  (top - 1)->tt = static_cast<int>(typeName->tt);
  (top - 1)->value.p = typeName;
  return 1;
}

/**
 * Iterates one table lane with `lua_next`; returns key/value pair when
 * available, otherwise pushes nil and returns one value.
 */
int luaB_next(
  lua_State* const state
)
{
  luaL_checktype(state, 1, LUA_TTABLE);
  lua_settop(state, 2);
  if (lua_next(state, 1) != 0) {
    return 2;
  }

  lua_pushnil(state);
  return 1;
}

/**
 * Returns the canonical Lua `pairs` iterator triple:
 * (`next`, table, nil).
 */
int luaB_pairs(
  lua_State* const state
)
{
  luaL_checktype(state, 1, LUA_TTABLE);
  lua_pushlstring(state, "next", 4u);
  lua_rawget(state, LUA_GLOBALSINDEX);
  lua_pushvalue(state, 1);
  lua_pushnil(state);
  return 3;
}

/**
 * Implements the legacy Lua `ipairs` iterator lane: bootstrap call returns (`ipairs`, table, 0), subsequent calls
 * increment numeric index and fetch array slot with `lua_rawgeti`.
 */
int luaB_ipairs(
  lua_State* const state
)
{
  const float indexValue = lua_tonumber(state, 2);
  luaL_checktype(state, 1, LUA_TTABLE);

  if (indexValue == 0.0f && lua_type(state, 2) == LUA_TNONE) {
    lua_pushlstring(state, "ipairs", 6u);
    lua_rawget(state, LUA_GLOBALSINDEX);
    lua_pushvalue(state, 1);
    lua_pushnumber(state, 0.0f);
    return 3;
  }

  const float nextIndex = indexValue + 1.0f;
  lua_pushnumber(state, nextIndex);
  lua_rawgeti(state, 1, static_cast<int>(nextIndex));
  return lua_type(state, -1) != LUA_TNIL ? 2 : 0;
}

/**
 * Loads one Lua chunk from string input and returns either compiled
 * function (success) or `(nil, error)` on failure.
 */
int luaB_loadstring(
  lua_State* const state
)
{
  size_t chunkLength = 0u;
  const char* const chunkText = luaL_checklstring(state, 1, &chunkLength);
  const char* const chunkName = luaL_optlstring(state, 2, chunkText, nullptr);
  if (::luaL_loadbuffer(state, chunkText, chunkLength, chunkName) == 0) {
    return 1;
  }

  lua_pushnil(state);
  lua_insert(state, -2);
  return 2;
}

/**
 * Loads one Lua chunk from optional file path and returns either compiled
 * function (success) or `(nil, error)` on failure.
 */
int luaB_loadfile(
  lua_State* const state
)
{
  const char* const fileName = luaL_optlstring(state, 1, nullptr, nullptr);
  if (luaL_loadfile(state, fileName) == 0) {
    return 1;
  }

  lua_pushnil(state);
  lua_insert(state, -2);
  return 2;
}

/**
 * Loads an optional file path, executes the chunk, and returns all chunk
 * results currently on stack.
 */
int luaB_dofile(
  lua_State* const state
)
{
  const char* const fileName = luaL_optlstring(state, 1, nullptr, nullptr);
  const int baseTop = lua_gettop(state);
  if (luaL_loadfile(state, fileName) != 0) {
    lua_error(state);
  }

  lua_call(state, 0, LUA_MULTRET);
  return lua_gettop(state) - baseTop;
}

/**
 * Added in our engine implementation: loads `path` from the mounted file system, as `doscript` and `import` find
 * scripts, and pushes the chunk or the error message. Returns `lua_load`'s status.
 */
int LoadMountedFile(
  lua_State* const state,
  const char* const path
)
{
  fa::string diskPath{};
  moho::FILE_EnsureWaitHandleSet();
  moho::FWaitHandleSet* const files = moho::FILE_GetWaitHandleSet();
  if (files != nullptr && files->mHandle != nullptr) {
    (void)files->mHandle->FindFile(&diskPath, path, nullptr);
  }
  if (diskPath.empty()) {
    lua_pushfstring(state, "cannot find %s in the game's files", path);
    return LUA_ERRFILE;
  }

  const scfa::MemBuffer<const char> contents = moho::DISK_MemoryMapFile(diskPath.c_str());
  if (contents.mBegin == nullptr) {
    lua_pushfstring(state, "cannot read %s", path);
    return LUA_ERRFILE;
  }
  const fa::string chunkName = scfa::STR_Printf("@%s", path);
  return ::luaL_loadbuffer(
    state, contents.mBegin, static_cast<size_t>(contents.mEnd - contents.mBegin), chunkName.c_str()
  );
}

/**
 * Added in our engine implementation: `loadfile` in states opened without `io` - every game state (sim, user interface,
 * blueprints, session).
 */
int luaB_loadfile_mounted(
  lua_State* const state
)
{
  const char* const fileName = luaL_checklstring(state, 1, nullptr);
  if (LoadMountedFile(state, fileName) == 0) {
    return 1;
  }

  lua_pushnil(state);
  lua_insert(state, -2);
  return 2;
}

/** Added in our engine implementation: `dofile` beside `luaB_loadfile_mounted`. */
int luaB_dofile_mounted(
  lua_State* const state
)
{
  const char* const fileName = luaL_checklstring(state, 1, nullptr);
  const int baseTop = lua_gettop(state);
  if (LoadMountedFile(state, fileName) != 0) {
    lua_error(state);
  }

  lua_call(state, 0, LUA_MULTRET);
  return lua_gettop(state) - baseTop;
}

/**
 * Expands table arg-1 array part into multiple return values.
 */
int luaB_unpack(
  lua_State* const state
)
{
  luaL_checktype(state, 1, LUA_TTABLE);
  const int elementCount = luaL_getn(state, 1);
  luaL_checkstack(state, elementCount, "table too big to unpack");
  for (int index = 1; index <= elementCount; ++index) {
    lua_rawgeti(state, 1, index);
  }
  return elementCount;
}

/**
 * Executes protected call on arg-1 function using remaining stack args, then
 * prepends boolean success flag to returned value lanes.
 */
int luaB_pcall(
  lua_State* const state
)
{
  luaL_checkany(state, 1);
  const int status = LuaCallProtected(state, lua_gettop(state) - 1, LUA_MULTRET);
  lua_pushboolean(state, status == 0 ? 1 : 0);
  lua_insert(state, 1);
  return lua_gettop(state);
}

/**
 * Expands each '?' placeholder in the module path component using arg-1,
 * then concatenates all generated fragments into one composed name.
 */
void pushcomposename(
  lua_State* const state
)
{
  const char* path = lua_tostring(state, -1);
  int segmentCount = 1;
  const char* wildcard = std::strchr(path, '?');
  while (wildcard != nullptr) {
    luaL_checkstack(state, 3, "too many marks in a path component");
    lua_pushlstring(state, path, static_cast<size_t>(wildcard - path));
    lua_pushvalue(state, 1);
    path = wildcard + 1;
    segmentCount += 2;
    wildcard = std::strchr(path, '?');
  }

  lua_pushstring(state, path);
  lua_concat(state, segmentCount);
}

/**
 * Creates one new coroutine thread and moves arg-1 Lua function onto the
 * new thread stack as its entry lane.
 */
int luaB_cocreate(
  lua_State* const state
)
{
  lua_State* const newThread = lua_newthread(state);
  if (lua_type(state, 1) != LUA_TFUNCTION) {
    luaL_argerror(state, 1, "Lua function expected");
  }

  lua_pushvalue(state, 1);
  lua_xmove(state, newThread, 1);
  return 1;
}

/**
 * Yields current coroutine with all values currently present on stack.
 */
int luaB_yield(
  lua_State* const state
)
{
  return lua_yield(state, lua_gettop(state));
}

/**
 * Emits return and tail-return debug hook events for one completed frame and
 * remaps `firstResult` to the current stack base after hook side effects.
 */
StkId callrethooks(
  StkId firstResult,
  lua_State* const state
)
{
  constexpr int kCiSavedPc = 3;

  const std::ptrdiff_t resultOffset = firstResult - state->stack;
  luaD_callhook(state, LUA_HOOKRET, -1);

  CallInfo* const currentFrame = state->ci;
  if (currentFrame->state < kCiSavedPc) {
    if (currentFrame->tailcalls != 0) {
      do {
        --state->ci->tailcalls;
        luaD_callhook(state, LUA_HOOKTAILRET, -1);
      } while (state->ci->tailcalls != 0);
    }
    --state->ci->tailcalls;
  }

  return state->stack + resultOffset;
}

/**
 * Pushes one interned error string into the coroutine base slot, grows the
 * stack when needed, and returns a single Lua result lane.
 */
int resume_error(
  lua_State* const state,
  const char* const message
)
{
  TObject* const base = state->ci->base;
  state->top = base;

  TString* const errorString = luaS_newlstr(state, message, std::strlen(message));
  base->tt = errorString->tt;
  base->value.p = errorString;

  if (state->stack_last - state->top <= 1) {
    luaD_growstack(state, 1);
  }

  ++state->top;
  return 1;
}

/**
 * A `CallInfo::state` of 4 marks a frame that yielded; 2 marks one that is
 * still inside a C function. Only those two can be resumed.
 */
constexpr int kCallInfoStateYielded = 4;
constexpr int kCallInfoStateInC = 2;

/**
 * The threshold `lua_yield` tests: a frame at 3 or above is running Lua code
 * and yields for real, anything below has not started and is only marked as
 * being in C.
 */
constexpr int kCallInfoStateRunningLuaFrame = 3;

/** Argument C of an instruction: bits 6..14. */
[[nodiscard]] constexpr int GetInstructionArgC(
  const Instruction instruction
)
{
  return static_cast<int>((instruction >> 6) & 0x1FFu);
}

/**
 * The body `lua_resume` runs inside its protected region. Either starts the coroutine's function, or picks the
 * suspended frame back up - a frame that yielded finishes the call that yielded first.
 */
void resume(
  lua_State* const state,
  const int nargs
)
{
  CallInfo* const ci = state->ci;

  if (ci == state->base_ci) {
    // First resume: start the coroutine body itself.
    luaD_precall(state, state->top - (nargs + 1));
  } else if (ci->state == kCallInfoStateYielded) {
    // Finish the call that yielded. Its result count comes from argument
    // C of the CALL instruction that issued it, which sits one word
    // behind the saved program counter of the caller's frame.
    const int nresults = GetInstructionArgC(ci[-1].savedpc[-1]) - 1;
    ci[-1].state = 0;

    luaD_poscall(state, nresults, state->top - nargs);
    if (nresults >= 0) {
      state->top = state->ci->top;
    }
  } else {
    ci->state = 0;
  }

  StkId const firstResult = luaV_execute(state);
  if (firstResult != nullptr) {
    luaD_poscall(state, -1, firstResult);
  }
}

/**
 * Unwinds a coroutine back to its base frame after `resume` threw, leaving
 * the error text as the single value on its stack.
 */
void RestoreCoroutineAfterError(
  lua_State* const state,
  const char* const errorText,
  const lu_byte savedAllowHook
)
{
  state->ci = state->base_ci;
  state->base = state->ci->base;
  state->nCcalls = 0;

  luaF_close(state, state->base);
  (void)PushLuaStringAtStackSlot(state, state->base, errorText);

  state->l_G->allowhook = savedAllowHook;
  (void)luaD_refreshstacklimit(state);
}

/**
 * Suspends the running coroutine. A frame that has not started executing Lua yet (`state < 3`) is only marked as
 * sitting in C; a live Lua frame first refuses to yield across a C function.
 */
extern "C" int lua_yield(
  lua_State* const state,
  const int nresults
)
{
  CallInfo* const ci = state->ci;

  if (state->nCcalls != 0) {
    luaG_runerror(state, "attempt to yield across metamethod/C-call boundary");
  }

  if (ci->state < kCallInfoStateRunningLuaFrame) {
    ci->state = kCallInfoStateInC;
    return -1;
  }

  if (ci[-1].state != 0) {
    luaG_runerror(state, "cannot yield a C function");
  }

  // Only move anything when the results are not already sitting at the frame
  // base.
  if (&state->top[-nresults] > state->base) {
    for (int i = 0; i < nresults; ++i) {
      state->base[i] = state->top[i - nresults];
    }
    state->top = &state->base[nresults];
  }

  ci->state = kCallInfoStateYielded;
  return -1;
}

/**
 * Resumes a coroutine: rejects one that is dead or not suspended, then runs `resume` protected. On the way out of an
 * error it rewinds to the base frame, closes pending upvalues.
 */
extern "C" int lua_resume(
  lua_State* const state,
  const int nargs
)
{
  CallInfo* const ci = state->ci;

  if (ci == state->base_ci) {
    if (nargs >= state->top - state->base) {
      return resume_error(state, "cannot resume dead coroutine");
    }
  } else if (ci->state != kCallInfoStateYielded && ci->state != kCallInfoStateInC) {
    return resume_error(state, "cannot resume non-suspended coroutine");
  }

  const lu_byte savedAllowHook = state->l_G->allowhook;

  try {
    resume(state, nargs);
  } catch (const lua::lua_Error& error) {
    RestoreCoroutineAfterError(state, error.what(), savedAllowHook);
    return error.code;
  } catch (const std::exception& error) {
    RestoreCoroutineAfterError(state, error.what(), savedAllowHook);
    return LUA_ERRRUN;
  }

  return 0;
}

/**
 * Added in our engine implementation: a coroutine gets its LuaState wrapper on its first resume. A coroutine loaded
 * from a save has no wrapper either and gets it here too.
 */
void BindCoroutineState(
  lua_State* const coroutineState
)
{
  if (coroutineState->stateUserData != nullptr || coroutineState->l_G->mainthread->stateUserData == nullptr) {
    return;
  }

  auto* const wrapper = new LuaPlus::LuaState(LuaPlus::LuaState::UNBOUND);
  wrapper->SetState(coroutineState);
  wrapper->m_threadObj.Reset();
}

/**
 * Moves resume arguments into target coroutine, executes one resume, then
 * moves either one error object or all yielded/returned values back.
 */
int auxresume(
  const int argumentCount,
  lua_State* const callerState,
  lua_State* const coroutineState
)
{
  BindCoroutineState(coroutineState); // Added in our engine implementation
  if (lua_checkstack(coroutineState, argumentCount) == 0) {
    luaL_error(callerState, "too many arguments to resume");
  }

  lua_xmove(callerState, coroutineState, argumentCount);
  if (lua_resume(coroutineState, argumentCount) != 0) {
    lua_xmove(coroutineState, callerState, 1);
    return -1;
  }

  const int resultCount = lua_gettop(coroutineState);
  if (lua_checkstack(callerState, resultCount) == 0) {
    luaL_error(callerState, "too many results to resume");
  }

  lua_xmove(coroutineState, callerState, resultCount);
  return resultCount;
}

/**
 * Resumes coroutine from arg-1 using remaining args, returning status boolean
 * plus coroutine results (or status false + error object).
 */
int luaB_coresume(
  lua_State* const state
)
{
  lua_State* const coroutineState = lua_tothread(state, 1);
  if (coroutineState == nullptr) {
    luaL_argerror(state, 1, "coroutine expected");
  }

  const int resumeResultCount = auxresume(lua_gettop(state) - 1, state, coroutineState);
  if (resumeResultCount >= 0) {
    lua_pushboolean(state, 1);
    lua_insert(state, -1 - resumeResultCount);
    return resumeResultCount + 1;
  }

  lua_pushboolean(state, 0);
  lua_insert(state, -2);
  return 2;
}

/**
 * Upvalue-bound coroutine wrapper: resumes coroutine with call args and
 * propagates errors with traceback context.
 */
int luaB_auxwrap(
  lua_State* const state
)
{
  lua_State* const coroutineState = lua_tothread(state, lua_upvalueindex(1));
  const int resultCount = auxresume(lua_gettop(state), state, coroutineState);
  if (resultCount < 0) {
    if (lua_isstring(state, -1) != 0) {
      luaL_where(state, 1);
      lua_insert(state, -2);
      lua_concat(state, 2);
    }
    lua_error(state);
  }
  return resultCount;
}

/**
 * Creates one coroutine from arg-1 Lua function and returns one closure that
 * resumes it through `luaB_auxwrap`.
 */
int luaB_cowrap(
  lua_State* const state
)
{
  lua_State* const newThread = lua_newthread(state);
  if (lua_type(state, 1) != LUA_TFUNCTION) {
    luaL_argerror(state, 1, "Lua function expected");
  }

  lua_pushvalue(state, 1);
  lua_xmove(state, newThread, 1);
  lua_pushcclosure(state, luaB_auxwrap, 1);
  return 1;
}

/**
 * Validates arg-1 presence/truthiness, raises Lua assertion error with
 * optional arg-2 message, and returns arg-1 as the only result on success.
 */
int luaB_assert(
  lua_State* const state
)
{
  luaL_checkany(state, 1);
  if (lua_toboolean(state, 1) == 0) {
    const char* const message = luaL_optlstring(state, 2, "assertion failed!", nullptr);
    luaL_error(state, "%s", message);
  }

  lua_settop(state, 1);
  return 1;
}

/**
 * Sets one table metatable after validating arg-2 type (`nil|table`) and
 * rejecting protected `__metatable` lanes.
 */
int luaB_setmetatable(
  lua_State* const state
)
{
  const int metatableType = lua_type(state, 2);
  luaL_checktype(state, 1, LUA_TTABLE);

  if (metatableType != LUA_TNIL && metatableType != LUA_TTABLE) {
    luaL_argerror(state, 2, "nil or table expected");
  }

  if (luaL_getmetafield(state, 1, "__metatable") != 0) {
    luaL_error(state, "cannot change a protected metatable");
  }

  lua_settop(state, 2);
  lua_setmetatable(state, 1);
  return 1;
}

/**
 * Creates one proxy userdata lane and optionally binds/validates its
 * metatable against the base-lib proxy registry upvalue.
 */
int luaB_newproxy(
  lua_State* const state
)
{
  lua_settop(state, 1);

  scfa::RRef proxyRef{};
  (void)lua_newuserdata_ref(&proxyRef, state, nullptr);

  if (lua_toboolean(state, 1) == 0) {
    return 1;
  }

  if (lua_type(state, 1) == LUA_TBOOLEAN) {
    lua_newtable(state);
    lua_pushvalue(state, -1);
    lua_pushboolean(state, 1);
    lua_rawset(state, lua_upvalueindex(1));
  } else {
    const bool hasMetaTable = (lua_getmetatable(state, 1) != 0);
    bool isKnownProxy = false;
    if (hasMetaTable) {
      lua_rawget(state, lua_upvalueindex(1));
      isKnownProxy = (lua_toboolean(state, -1) != 0);
      lua_settop(state, -2);
    }

    if (!hasMetaTable || !isKnownProxy) {
      luaL_argerror(state, 1, "boolean or proxy expected");
    }

    (void)lua_getmetatable(state, 1);
  }

  lua_setmetatable(state, 2);
  return 1;
}

/**
 * Implements Lua `LOG`/`_ALERT` by applying `tostring` to each argument,
 * joining with tab separators, and forwarding the final text to scfa logging.
 */
int LS_LOG(
  lua_State* const state
)
{
  Ensure(state != nullptr, "state");

  const int argumentCount = lua_gettop(state);
  lua_pushstring(state, "tostring");
  lua_gettable(state, LUA_GLOBALSINDEX);

  std::ostringstream messageBuilder{};
  for (int argumentIndex = 1; argumentIndex <= argumentCount; ++argumentIndex) {
    lua_pushvalue(state, -1);
    lua_pushvalue(state, argumentIndex);
    lua_call(state, 1, 1);

    const char* const convertedText = lua_tostring(state, -1);
    if (convertedText == nullptr) {
      luaL_error(state, "`tostring' must return a string to `print'");
      return 0;
    }

    if (argumentIndex > 1) {
      messageBuilder << '\t';
    }
    messageBuilder << convertedText;

    lua_settop(state, -2);
  }

  fa::string message{};
  message.assign_owned(messageBuilder.str());
  scfa::LogMessage(scfa::LogSeverity::Info, message);
  return 0;
}

/**
 * Implements legacy `import` fallback for this runtime lane by returning
 * false on the Lua stack.
 */
int LS_import(
  lua_State* const state
)
{
  Ensure(state != nullptr, "state");
  Ensure(state->stateUserData != nullptr, "state->stateUserData");

  lua_State* const cstate = state->stateUserData->m_state;
  lua_pushboolean(cstate, 0);
  (void)lua_gettop(cstate);
  return 1;
}

/**
 * Registers the script-global `import` fallback on the active Lua globals table. Every state got it, including the
 * blueprint state that runs host-chosen mods' .bp files before FAF's globalInit.lua (which sets it to nil) could.
 */
void ScriptFunctionsRegister(
  LuaState* const state
)
{
  Ensure(state != nullptr, "state");
  LuaObject globals = state->GetGlobals();
  globals.Register("import", LS_import, 0);
}

unsigned int HashLuaString(
  const char* key,
  const unsigned int length
)
{
  unsigned int hash = length;
  const unsigned int step = (hash >> 5U) + 1U;
  for (unsigned int i = length; i >= step; i -= step) {
    hash ^= (hash >> 2U) + (hash << 5U) + static_cast<unsigned char>(key[i - 1U]);
  }
  return hash;
}

const TString* FindInternedString(
  lua_State* state,
  const char* key
)
{
  Ensure(state != nullptr && state->l_G != nullptr, "state != nullptr && state->l_G != nullptr");
  Ensure(key != nullptr, "key");

  const stringtable& strings = state->l_G->strt;
  if (strings.hash == nullptr || strings.size <= 0) {
    return nullptr;
  }

  const unsigned int keyLength = static_cast<unsigned int>(std::strlen(key));
  const unsigned int hash = HashLuaString(key, keyLength);
  GCObject* current = strings.hash[hash & static_cast<unsigned int>(strings.size - 1)];
  while (current != nullptr) {
    if (current->gch.tt == LUA_TSTRING) {
      const auto* candidate = &current->ts;
      if (
        candidate->len == static_cast<size_t>(keyLength) &&
        std::memcmp(candidate->str, key, static_cast<size_t>(keyLength)) == 0
      ) {
        return candidate;
      }
    }
    current = current->gch.next;
  }

  return nullptr;
}

TObject CaptureStackValue(
  lua_State* state,
  const int index
)
{
  lua_pushvalue(state, index);
  const TObject value = *(state->top - 1);
  lua_pop(state, 1);
  return value;
}

/**
 * One prepared call to a Lua function - LuaPlus's own `LuaCall`, whose
 * declaration in LuaObject.h is these four members in this order:
 *
 *     LuaState* m_state;  LuaObject m_functionObj;
 *     int m_numArgs;      int m_startResults;
 *
 * and whose constructor is the same sequence the body below recovers:
 * copy the callable, zero the argument count, resolve the state from the
 * object, check it really is a function, record GetTop() + 1, push it.
 *
 * This fork's version is the stock one minus the _ALERT handler: LuaPlus pushes
 * _ALERT in the constructor and calls through PCall with it as the error
 * handler. Nothing here should be back-filled from the vendored .inl on the
 * strength of the layout matching.
 */
struct LuaCall
{
  LuaState* m_state = nullptr; // thread the call is staged on
  LuaObject m_functionObj{};   // the callable, tracked on the live list
  int m_numArgs = 0;           // arguments pushed so far
  int m_startResults = 0;      // stack index the first result lands at
};

/**
 * Constructs one Lua call-frame view from a caller-supplied function `LuaObject`: default-initializes the embedded
 * function lane.
 */
LuaCall* ConstructLuaCallFrame(
  LuaCall* const frame,
  LuaObject* const functionObject
)
{
  frame->m_functionObj.m_next = nullptr;
  frame->m_functionObj.m_prev = nullptr;
  frame->m_functionObj.m_state = nullptr;
  frame->m_functionObj.m_object.tt = 0;
  frame->m_functionObj.m_object.value.p = nullptr;

  LuaState* const sourceState = functionObject->m_state;
  if (sourceState != nullptr) {
    frame->m_functionObj.AddToUsedObjectList(sourceState, &functionObject->m_object);
  }

  frame->m_numArgs = 0;
  LuaState* const boundState = frame->m_functionObj.m_state;
  frame->m_state = boundState->m_state->l_G->lstate->stateUserData;

  if (frame->m_functionObj.m_state == nullptr) {
    throw LuaAssertion("m_state");
  }

  constexpr std::uint32_t kFunctionTagMask = 1u;
  if ((static_cast<std::uint32_t>(frame->m_functionObj.m_object.tt) | kFunctionTagMask) != 7u) {
    luaG_typeerror(frame->m_functionObj.m_state->m_state->l_G->lstate, &frame->m_functionObj.m_object, "call");
  }

  lua_State* const rootLuaState = frame->m_state->m_state;
  const int currentTop = lua_gettop(rootLuaState);
  frame->m_startResults = currentTop + 1;

  (void)frame->m_functionObj.PushStack(frame->m_state);
  return frame;
}

/**
 * Runs one prepared Lua call frame using retained argument-count lanes, then
 * materializes one stack-object view for the top result slot.
 */
LuaStackObject* InvokeLuaCallFrame(
  LuaCall* const frame,
  LuaStackObject* const outResult,
  const int* const resultCount
)
{
  lua_call(frame->m_state->m_state, frame->m_numArgs, *resultCount);
  outResult->m_state = frame->m_state;
  outResult->m_stackIndex = frame->m_startResults - 1;
  return outResult;
}

/**
 * Copies one tagged Lua value to `state->top`, grows stack when needed, and
 * advances top by one slot.
 */
StkId PushRawLuaObjectToStack(
  const TObject* const object,
  lua_State* const state
)
{
  StkId const top = state->top;
  *top = *object;
  if (top >= state->ci->top) {
    (void)lua_checkstack(state, 1);
  }

  state->top = top + 1;
  return top;
}

/**
 * Pushes one LuaObject argument onto a prepared Lua call frame and bumps the
 * retained argument-count lane.
 */
LuaCall* PushLuaObjectArgumentToCallFrame(
  LuaCall* const frame,
  LuaObject* const argument
)
{
  const StkId pushed = argument->PushStack(frame->m_state);
  (void)pushed;
  ++frame->m_numArgs;
  return frame;
}

void RebindToState(
  LuaObject& object,
  LuaState* state
)
{
  Ensure(state != nullptr, "state");
  const LuaState* root = state->m_rootState ? state->m_rootState : state;
  if (root == object.m_state) {
    return;
  }

  if (object.m_state) {
    *object.m_prev = object.m_next;
    object.m_next->m_prev = object.m_prev;
    object.m_object.tt = LUA_TNIL;
  }

  object.AddToUsedList(state);
}
}

/**
 * Walks `level` frames down from the current one and records which CallInfo that landed on, so `lua_getinfo` can
 * describe it.
 */
int lua_getstack(
  lua_State* const state,
  const int level,
  ::lua_Debug* const activationRecord
)
{
  constexpr int kFrameCFunction = 3;

  int remaining = level;
  CallInfo* ci = state->ci;

  if (level > 0) {
    bool landed = false;
    while (ci > state->base_ci) {
      --remaining;
      if (ci->state < kFrameCFunction) {
        remaining -= ci->tailcalls;
      }
      // Step down first, then check: level 1 has to end up on the
      // caller of the running function, not on the running function
      // itself. Testing before the step made every level report one
      // frame too shallow, so debug.getinfo(1) described the C
      // function it was called from instead of the Lua one that
      // called it.
      --ci;
      if (remaining <= 0) {
        landed = true;
        break;
      }
    }

    if (!landed && remaining > 0) {
      return 0;
    }
  }

  if (ci == state->base_ci) {
    return 0;
  }

  // A negative remainder means the level landed inside a run of tail
  // calls rather than on a real frame; i_ci = 0 marks that for
  // lua_getinfo, which then answers from info_tailcall.
  activationRecord->i_ci = (remaining >= 0) ? static_cast<int>(ci - state->base_ci) : 0;
  return 1;
}

/**
 * Describes either the function on top of the stack (`what` starting with '>') or the frame `lua_getstack` recorded.
 * When the option string asks for 'f', the function object auxgetinfo parked at the top is published.
 */
int lua_getinfo(
  lua_State* const state,
  const char* what,
  ::lua_Debug* const activationRecord
)
{
  int status = 1;

  if (*what == '>') {
    StkId const functionSlot = state->top - 1;
    if ((functionSlot->tt | 1) != LUA_TFUNCTION) {
      luaG_runerror(state, "value for `lua_getinfo' is not a function");
    }

    status = auxgetinfo(what + 1, functionSlot, activationRecord, state, nullptr);
    --state->top; // the function was an argument; consume it
  } else if (activationRecord->i_ci != 0) {
    CallInfo* const ci = state->base_ci + activationRecord->i_ci;
    status = auxgetinfo(what, ci->base - 1, activationRecord, state, ci);
  } else {
    info_tailcall(activationRecord, state);
  }

  if (std::strchr(what, 'f') != nullptr) {
    if (state->stack_last - state->top <= 1) {
      luaD_growstack(state, 1);
    }
    ++state->top;
  }

  return status;
}

namespace LuaPlus
{
  /**
   * Reads and validates the `"\x1BLua"` chunk signature byte-by-byte from the load stream; raises "unexpected end of
   * file" on EOF and "bad signature" on the first mismatching byte.
   */
  void LuaLoadSignature(
    LoadState* const loadState
  )
  {
    const char* expected = "\x1BLua";
    for (;;) {
      const int byteValue = LuaReadChunkByteOrThrow(loadState);
      if (byteValue != static_cast<unsigned char>(*expected)) {
        break;
      }
      if (*++expected == '\0') {
        return;
      }
    }

    if (*expected != '\0') {
      luaG_runerror(loadState->state, "bad signature in %s", loadState->chunkName);
    }
  }

  /**
   * Reads one size byte from the load stream and verifies it equals the expected `sizeof(<tname>)`; raises "virtual
   * machine mismatch" on a size disagreement (and "unexpected end of file" on EOF).
   */
  void LuaTestTypeSize(
    const int expectedSize,
    LoadState* const loadState,
    const char* const typeName
  )
  {
    const int readSize = LuaReadChunkByteOrThrow(loadState);
    if (static_cast<unsigned char>(readSize) != expectedSize) {
      luaG_runerror(
        loadState->state,
        "virtual machine mismatch in %s: size of %s is %d but read %d",
        loadState->chunkName,
        typeName,
        expectedSize,
        static_cast<unsigned char>(readSize)
      );
    }
  }

  /**
   * Reports the native byte order for the chunk header - 1 little-endian, 0 big. Upstream writes
   * `int x = 1; return *(char*)&x;`.
   */
  int luaU_endianness()
  {
    return std::endian::native == std::endian::little ? 1 : 0;
  }

  /**
   * Validates the full binary chunk header: signature, combined version/format word (must equal 0x0501),
   * endianness/byte-swap flag, the eight type-size bytes (int/size_t/Instruction/OP/A/B/C/number).
   */
  void LuaLoadChunkHeader(
    LoadState* const loadState
  )
  {
    LuaLoadSignature(loadState);

    const int versionByte = LuaReadChunkByteOrThrow(loadState);
    const int formatByte = LuaReadChunkByteOrThrow(loadState);
    const int versionWord = static_cast<unsigned char>(formatByte) | (static_cast<unsigned char>(versionByte) << 8);
    if (versionWord > 0x0501) {
      luaG_runerror(
        loadState->state,
        "%s too new: read version %d.%d; expected at most %d.%d",
        loadState->chunkName,
        versionWord / 16,
        versionWord & 0xF,
        80,
        1
      );
    }
    if (versionWord < 0x0501) {
      luaG_runerror(
        loadState->state,
        "%s too old: read version %d.%d; expected at least %d.%d",
        loadState->chunkName,
        versionWord / 16,
        versionWord % 16,
        80,
        1
      );
    }

    const int endiannessByte = LuaReadChunkByteOrThrow(loadState);
    loadState->swapBytes = (static_cast<std::uint8_t>(endiannessByte) != 1) ? 1 : 0;

    LuaTestTypeSize(4, loadState, "int");
    LuaTestTypeSize(4, loadState, "size_t");
    LuaTestTypeSize(4, loadState, "Instruction");
    LuaTestTypeSize(6, loadState, "OP");
    LuaTestTypeSize(8, loadState, "A");
    LuaTestTypeSize(9, loadState, "B");
    LuaTestTypeSize(9, loadState, "C");
    LuaTestTypeSize(4, loadState, "number");

    float numberFormat = 0.0f;
    LuaLoadBlock(4u, &numberFormat, loadState);
    if (static_cast<int>(numberFormat) != 31415926) {
      luaG_runerror(loadState->state, "unknown number format in %s", loadState->chunkName);
    }
  }

  /**
   * Recursively reads one `Proto` from the chunk stream: source string (falling back to the parent chunk name),
   * line-defined, upvalue/param counts, vararg/stack-size flags, then the line-info, local-variable, upvalue-name.
   */
  Proto* LuaLoadProtoObject(
    LoadState* const loadState,
    TString* const fallbackSource
  )
  {
    Proto* const proto = luaF_newproto(loadState->state);

    TString* const loadedSource = LuaLoadTString(loadState);
    proto->source = (loadedSource != nullptr) ? loadedSource : fallbackSource;
    scfa_lua51_gc_barrier_f(
      loadState->state,
      valtogco(proto),
      valtogco(proto->source)
    ); // Lua 5.1.5 lparser.c: Proto source barrier

    int lineDefined = 0;
    LuaLoadBlock(4u, &lineDefined, loadState);
    if (lineDefined < 0) {
      luaG_runerror(loadState->state, "bad integer in %s", loadState->chunkName);
    }
    proto->lineDefined = lineDefined;

    proto->nups = static_cast<lu_byte>(LuaReadChunkByteOrThrow(loadState));
    proto->numparams = static_cast<lu_byte>(LuaReadChunkByteOrThrow(loadState));
    proto->is_vararg = static_cast<lu_byte>(LuaReadChunkByteOrThrow(loadState));
    proto->maxstacksize = static_cast<lu_byte>(LuaReadChunkByteOrThrow(loadState));

    LuaLoadProtoLineInfo(loadState, proto);
    LuaLoadProtoLocalVariableDebugInfo(loadState, proto);
    LuaLoadProtoUpvalueNames(loadState, proto);
    LuaLoadProtoConstantsAndNestedProtos(loadState, proto);
    LuaLoadProtoCode(loadState, proto);

    if (luaG_checkcode(proto) == 0) {
      luaG_runerror(loadState->state, "bad code in %s", loadState->chunkName);
    }

    return proto;
  }
}

extern "C" {
/**
 * Resolves one Lua API table target at `idx`, performs one table write
 * using top-2 key/value stack lanes, then pops those two lanes.
 */
void lua_settable(
  lua_State* const state,
  const int idx
)
{
  TObject* object = nullptr;
  if (idx <= 0) {
    object = luaA_index(state, idx);
  } else {
    object = &state->base[idx - 1];
  }

  luaV_settable(state, object, state->top - 2, state->top - 1);
  state->top -= 2;
}
}

namespace
{
  // LUA_CFUNCTION (6) and LUA_TFUNCTION (7) are adjacent tags differing only in
  // the low bit.
  [[nodiscard]] constexpr bool IsCallableTag(
    const int tag
  ) noexcept
  {
    return (tag | 1) == LUA_TFUNCTION;
  }
}

/**
 * Performs one `t[key] = val` with full `__newindex` semantics. The raw table store wins in three cases: the slot
 * already holds a non-nil value, the metatable carries the cached "no __newindex here" flag.
 */
extern "C" void luaV_settable(
  lua_State* const state,
  const TObject* target,
  TObject* const key,
  TObject* const val
)
{
  constexpr int kTagMethodNewIndex = 1;
  constexpr int kNoNewIndexTagMethodFlag = 1 << kTagMethodNewIndex;
  constexpr int kMaxTagMethodChain = 100;

  TObject chainedHandler{};
  for (int hopsLeft = kMaxTagMethodChain; hopsLeft != 0; --hopsLeft) {
    const TObject* handler = nullptr;

    if (target->tt == LUA_TTABLE) {
      auto* const table = static_cast<Table*>(target->value.p);
      TObject* const slot = luaH_set(state, table, key);

      if (slot->tt != LUA_TNIL) {
        *slot = *val;
        scfa_lua51_gc_barrier_back(state, table); // Lua 5.1.5 lvm.c: luaV_settable()
        return;
      }

      Table* const metatable = table->metatable;
      if ((metatable->flags & kNoNewIndexTagMethodFlag) != 0) {
        *slot = *val;
        scfa_lua51_gc_barrier_back(state, table); // Lua 5.1.5 lvm.c: luaV_settable()
        return;
      }

      handler = luaT_gettm(metatable, kTagMethodNewIndex, state->l_G->tmname[kTagMethodNewIndex]);
      if (handler == nullptr) {
        *slot = *val;
        scfa_lua51_gc_barrier_back(state, table); // Lua 5.1.5 lvm.c: luaV_settable()
        return;
      }
    } else {
      handler = luaT_gettmbyobj(state, target, kTagMethodNewIndex);
      if (handler->tt == LUA_TNIL) {
        luaG_typeerror(state, target, "index");
      }
    }

    if (handler->tt == LUA_TFUNCTION) {
      callTM(target, key, val, state, handler);
      return;
    }

    chainedHandler = *handler;
    target = &chainedHandler;
  }

  luaG_runerror(state, "loop in settable");
}

namespace moho
{
  static UserGcDispatcher sUserGcDispatcher{};

  void RegisterUserGcDispatcher(
    const UserGcDispatcher& dispatcher
  ) noexcept
  {
    sUserGcDispatcher = dispatcher;
  }

  /**
   * Added in our engine implementation: `lua_AllowPrecompiledChunks`. Off,
   * `lua_load` (and so `doscript`, `import`, `loadstring`, `dofile`) refuses
   * compiled Lua chunks and takes source only. A crafted chunk can get past
   * `luaG_checkcode` and run native code, and a lobby's map or mod would run it
   * on every joiner. On by default for now, so mods and maps that ship compiled
   * chunks can move to source; each compiled chunk loaded is named in the log
   * (`f_parser`).
   */
  bool lua_AllowPrecompiledChunks = true;
  thread_local bool lua_LoadingCachedChunk = false;

  TConVar<bool> gTConVar_lua_AllowPrecompiledChunks(
    "lua_AllowPrecompiledChunks",
    "Load compiled Lua chunks as well as source (off: a map or mod could run native code through one).",
    &lua_AllowPrecompiledChunks
  );

  /**
   * Added in our engine implementation: `lua_ThreadedDispatch`. On, the interpreter reaches each
   * instruction's handler through a table of label addresses and takes its fast paths (LuaExecute);
   * off.
   */
  bool lua_ThreadedDispatch = true;

  TConVar<bool> gTConVar_lua_ThreadedDispatch(
    "lua_ThreadedDispatch",
    "Reach each Lua instruction's handler through a table of label addresses, with fast paths for table "
    "slots, comparisons and next() loops (1, the default), or through the binary's switch (0). The same "
    "results either way; Lua runs faster with 1.",
    &lua_ThreadedDispatch
  );

  /**
   * Added in our engine implementation: `lua_LeanInterpreter`. On, luaV_execute runs LuaExecuteLean:
   * the same handlers as `lua_ThreadedDispatch`, with the program counter, stack base and constants
   * kept in registers, each handler fetching and dispatching the next instruction itself, and the
   * frame's `savedpc` written only before something that can read it (a call out of the interpreter,
   * an allocation, a collection check, an error, a hook) instead of after every instruction. What
   * any reader sees is the same: the address of the instruction being run.
   */
  bool lua_LeanInterpreter = true;

  TConVar<bool> gTConVar_lua_LeanInterpreter(
    "lua_LeanInterpreter",
    "Run Lua through the lean interpreter: registers for the program counter and stack base, a dispatch "
    "at the end of each handler, and the saved program counter written only where something can read it. "
    "The same results either way.",
    &lua_LeanInterpreter
  );

  /**
   * Added in our engine implementation: `lua_LeanIndex`, with `lua_LeanInterpreter`. A string-key
   * read that misses its table (GETTABLE, SELF, GETGLOBAL) takes luaV_index's first step itself
   * when the metatable's `__index` is a table: the same flag, the same lookups and the same value,
   * without the calls to luaV_index, luaT_gettm and luaV_gettable for that step.
   */
  bool lua_LeanIndex = true;

  TConVar<bool> gTConVar_lua_LeanIndex(
    "lua_LeanIndex",
    "With lua_LeanInterpreter, a string-key read that misses its table looks in the metatable's __index table "
    "itself (the same lookups and value, fewer calls).",
    &lua_LeanIndex
  );

  /**
   * Added in our engine implementation: `lua_LeanCCall`, with `lua_LeanInterpreter`. A call of a C
   * function that needs no larger call-info array or stack opens its frame in the interpreter
   * (luaD_precall's steps: the frame, the call hook, the invocation count, the call gate and the
   * C-function hook) and calls it.
   */
  bool lua_LeanCCall = true;

  TConVar<bool> gTConVar_lua_LeanCCall(
    "lua_LeanCCall",
    "With lua_LeanInterpreter, open a C function's call frame in the interpreter instead of luaD_precall "
    "(the same frame and steps).",
    &lua_LeanCCall
  );

  /**
   * Added in our engine implementation: `lua_LeanHookTable`, with `lua_LeanInterpreter`. The dispatch reads a table
   * that sends every opcode to the line and count hooks while one is set, instead of testing the hook mask per
   * instruction.
   */
  bool lua_LeanHookTable = true;

  TConVar<bool> gTConVar_lua_LeanHookTable(
    "lua_LeanHookTable",
    "With lua_LeanInterpreter, find out whether a line or count hook is set when the interpreter enters a "
    "function or returns from a call, not before every instruction (the same hooks at the same instructions).",
    &lua_LeanHookTable
  );

  /**
   * Test mode for `lua_LeanInterpreter`: the lean interpreter also notes each instruction's index in
   * its frame, and every call, hook and debug read of a running Lua frame's `savedpc` checks it
   * against the note, logging `LEANPC mismatch` when they differ (set it before the first Lua call).
   */
  bool lua_LeanInterpreterCheck = false;

  TConVar<bool> gTConVar_lua_LeanInterpreterCheck(
    "lua_LeanInterpreterCheck",
    "With lua_LeanInterpreter, check every read of a running Lua frame's saved program counter against "
    "the instruction being run and log LEANPC mismatch lines (slow; for tests).",
    &lua_LeanInterpreterCheck
  );

  /**
   * Added in our engine implementation: `lua_ParallelMark`, a user-side switch. When set, the
   * mark phase of a sim Lua collection runs on the sim worker pool: propagation
   * (`PropagateMarksForCollection`), the LuaPlus root objects (`MarkRootForCollection`),
   * weak-table clearing (`parallel_weak`) and the userdata separation
   * (`parallel_sweep::SeparateUserdata`). On by default; it only acts while `sim_Workers` > 0.
   */
  bool lua_ParallelMark = true;

  // Off until the game's startup copies the convar in (CaptureIncrementalGcStartupSetting, from
  // CScApp::Init). Headless, the server and the tools never do, so their session states keep the
  // shipped collector and their sim paths skip the incremental checks.
  bool lua_IncrementalGC = false;
  bool lua_IncrementalGCSetting = true;

  TConVar<bool> gTConVar_lua_IncrementalGC(
    "lua_IncrementalGC",
    "Use the Lua 5.1-style incremental collector (default on); 0 keeps the shipped full stop-the-world collector.",
    &lua_IncrementalGCSetting
  );

  TConVar<bool> gTConVar_lua_ParallelMark(
    "lua_ParallelMark",
    "Mark the sim Lua heap on the sim worker threads during a collection (same results).",
    &lua_ParallelMark
  );

  /**
   * Added in our engine implementation: `lua_ParallelSweep`, a user-side switch. When set, the
   * sweep of a sim Lua collection classifies the heap on the sim worker pool (see
   * `SweepForCollection`); the frees stay on the sim thread, in list order. On by default; it
   * only acts while `sim_Workers` > 0.
   */
  bool lua_ParallelSweep = true;

  /**
   * Added in our engine implementation: `lua_GcPrefetch`, see
   * LuaIncrementalGc.h. Live.
   */
  bool lua_GcPrefetch = true;

  TConVar<bool> gTConVar_lua_GcPrefetch(
    "lua_GcPrefetch",
    "Ask for the next Lua objects ahead while a collection walks a table or sweeps a list (same results).",
    &lua_GcPrefetch
  );

  /**
   * Added in our engine implementation: `lua_GcSweepShadow`, see LuaIncrementalGc.h. Live
   * (next serial sweep).
   */
  bool lua_GcSweepShadow = true;

  TConVar<bool> gTConVar_lua_GcSweepShadow(
    "lua_GcSweepShadow",
    "A serial Lua sweep asks for objects 16 places ahead from the list of the last sweep's survivors "
    "(same frees, same order).",
    &lua_GcSweepShadow
  );

  /**
   * Additions made in our engine implementation: the collector's memory-level switches, see
   * LuaIncrementalGc.h. Live (next collection).
   */
  int lua_GcSweepLanes = 8;

  TConVar<int> gTConVar_lua_GcSweepLanes(
    "lua_GcSweepLanes",
    "The parallel Lua sweep walks this many list chunks per job in turn so their cache misses overlap "
    "(0 one at a time, at most 32, -1 shared evenly over the threads; same frees, same order).",
    &lua_GcSweepLanes
  );

  bool lua_GcSweepLanesPrefetch = true;

  TConVar<bool> gTConVar_lua_GcSweepLanesPrefetch(
    "lua_GcSweepLanesPrefetch",
    "With lua_GcSweepLanes, a lane asks for its next object as it steps to it (same frees, same order).",
    &lua_GcSweepLanesPrefetch
  );

  bool lua_GcRootPrefetch = true;

  TConVar<bool> gTConVar_lua_GcRootPrefetch(
    "lua_GcRootPrefetch",
    "The walk over the LuaObjects held by the engine asks for the object held a few nodes ahead "
    "(same marks, same order).",
    &lua_GcRootPrefetch
  );

  int lua_GcMarkBatch = 8;

  TConVar<int> gTConVar_lua_GcMarkBatch(
    "lua_GcMarkBatch",
    "The parallel Lua mark takes up to this many gray objects at once and asks for their slots together "
    "(0/1 one at a time, at most 32; same marks).",
    &lua_GcMarkBatch
  );

  bool lua_GcReplayKernel = true;

  TConVar<bool> gTConVar_lua_GcReplayKernel(
    "lua_GcReplayKernel",
    "The serial Lua mark replays a table's recorded edges with the marks tested and set inline "
    "(same marks, same order).",
    &lua_GcReplayKernel
  );

  TConVar<bool> gTConVar_lua_ArenaPrefetch(
    "lua_ArenaPrefetch",
    "Ask for the next free Lua block of a size whenever one is taken (x64; same blocks, same order).",
    &lua::gArenaPrefetch
  );

  TConVar<bool> gTConVar_lua_ArenaHugePages(
    "lua_ArenaHugePages",
    "Linux x64: commit the Lua heap in 2 MB steps advised for transparent huge pages (next commits; "
    "SCFA_LUA_HUGEPAGES=0 at start).",
    &lua::gArenaHugePages
  );

  TConVar<bool> gTConVar_lua_ParallelSweep(
    "lua_ParallelSweep",
    "Sort live from dead objects of the sim Lua heap on the sim worker threads during a sweep (same results).",
    &lua_ParallelSweep
  );

  /**
   * Added in our engine implementation, debugging aid: `lua_GcVerify`, a user-side switch, default
   * off. Checks every parallel sim collection against a serial one (see `gc_verify`). Slow; for
   * soak and debug runs.
   */
  bool lua_GcVerify = false;

  /**
   * Added in our engine implementation, debugging aid: `lua_GcCheck`, see LuaIncrementalGc.h and
   * LuaGcReference.inl. Live (next collection).
   */
  bool lua_GcCheck = false;

  TConVar<bool> gTConVar_lua_GcCheck(
    "lua_GcCheck",
    "Debug: compare what each sim Lua collection keeps with a separate reference walk, logging [GCCHECK] lines.",
    &lua_GcCheck
  );

  /**
   * Added in our engine implementation: `lua_GcSideMarks`, see LuaIncrementalGc.h and
   * LuaGcSideMarks.inl. Live (next collection).
   */
  bool lua_GcSideMarks = true;

  TConVar<bool> gTConVar_lua_GcSideMarks(
    "lua_GcSideMarks",
    "x64: a serial sim Lua collection keeps its mark bits in a bitmap beside the heap instead of in each object "
    "(same marks, frees and order).",
    &lua_GcSideMarks
  );

  /**
   * Added in our engine implementation: `lua_GcCleanLists` and its check, see LuaIncrementalGc.h. Live
   * (next collection).
   */
  bool lua_GcCleanLists = true;
  bool lua_GcCleanListsCheck = false;

  TConVar<bool> gTConVar_lua_GcCleanLists(
    "lua_GcCleanLists",
    "x64, with lua_GcSideMarks: a sim Lua table not written since the last collection is traversed from a list of "
    "what that traversal did, not from its slots (same marks, same order).",
    &lua_GcCleanLists
  );

  bool lua_GcCleanListsPrefetch = true;

  TConVar<bool> gTConVar_lua_GcCleanListsPrefetch(
    "lua_GcCleanListsPrefetch",
    "With lua_GcCleanLists: a list replay asks eight entries ahead for the header of each child it will gray.",
    &lua_GcCleanListsPrefetch
  );

  bool lua_GcReplayLookAhead = false;

  TConVar<bool> gTConVar_lua_GcReplayLookAhead(
    "lua_GcReplayLookAhead",
    "With lua_GcCleanLists: a list replay asks eight entries ahead for each child's mark bit (and, with "
    "lua_GcCleanListsPrefetch, for the header of a child it will gray). Prefetches only: same marks, same order. "
    "Off by default: measured faster without it.",
    &lua_GcReplayLookAhead
  );

  TConVar<bool> gTConVar_lua_GcCleanListsCheck(
    "lua_GcCleanListsCheck",
    "Debug: compare every list lua_GcCleanLists replays with the table's slots, logging [GCLISTS] lines.",
    &lua_GcCleanListsCheck
  );

  /**
   * Added in our engine implementation: `lua_GcSweepSkipLive`, see LuaIncrementalGc.h. Live
   * (next collection).
   */
  bool lua_GcSweepSkipLive = true;

  TConVar<bool> gTConVar_lua_GcSweepSkipLive(
    "lua_GcSweepSkipLive",
    "x64, with lua_GcSideMarks and lua_GcSweepShadow: the sweep walks the last sweep's survivor list and never "
    "reads a survivor the mark bitmap keeps (same frees, same order).",
    &lua_GcSweepSkipLive
  );

  /**
   * Added in our engine implementation: `lua_GcLeafSkip`, see LuaIncrementalGc.h. Live
   * (next collection).
   */
  bool lua_GcLeafSkip = true;

  TConVar<bool> gTConVar_lua_GcLeafSkip(
    "lua_GcLeafSkip",
    "With lua_GcCleanLists: a replay marks a clean child table whose traversal has nothing to do (no list, the "
    "common leaf metatable already marked) without graying or reading it (same marks, same order).",
    &lua_GcLeafSkip
  );

  /**
   * Added in our engine implementation: `lua_GcGrayPrefetch`, see LuaIncrementalGc.h. Live
   * (next collection).
   */
  bool lua_GcGrayPrefetch = true;

  TConVar<bool> gTConVar_lua_GcGrayPrefetch(
    "lua_GcGrayPrefetch",
    "With lua_GcSideMarks: popping a table from the collector's gray stack asks for the header of the object below "
    "it (same marks, same order).",
    &lua_GcGrayPrefetch
  );

  TConVar<bool> gTConVar_lua_GcVerify(
    "lua_GcVerify",
    "Debug: check each parallel sim Lua collection against a serial mark and sweep, logging [GCVERIFY] lines.",
    &lua_GcVerify
  );
} // namespace moho

extern "C++" {
/** Added in our engine implementation. */
void LuaLeanCheckFrame(
  const CallInfo* const ci,
  const char* const where
)
{
  if (!moho::lua_LeanInterpreterCheck || !moho::lua_LeanInterpreter || ci == nullptr) {
    return;
  }
  constexpr int kFirstNonLuaFrameState = 3;
  if (ci->state >= kFirstNonLuaFrameState || ci->reserved3 == 0) {
    return;
  }
  static std::atomic<std::uint64_t> sChecks{0};
  static std::atomic<std::uint64_t> sMismatches{0};
  const Proto* const proto = static_cast<const GCObject*>(ci->base[-1].value.p)->cl.l.p;
  const std::ptrdiff_t saved = ci->savedpc - proto->code;
  const std::uint64_t checks = sChecks.fetch_add(1, std::memory_order_relaxed) + 1;
  if (saved + 1 != static_cast<std::ptrdiff_t>(ci->reserved3)) {
    const std::uint64_t mismatches = sMismatches.fetch_add(1, std::memory_order_relaxed) + 1;
    if (mismatches <= 50) {
      const int expected = ci->reserved3 - 1;
      scfa::Logf(
        "LEANPC mismatch: %s %s:%d instruction %d (op %d) savedpc %d",
        where,
        (proto->source != nullptr) ? proto->source->str : "?",
        (proto->lineinfo != nullptr && expected >= 0 && expected < proto->sizelineinfo) ? proto->lineinfo[expected]
                                                                                        : -1,
        expected,
        (expected >= 0 && expected < proto->sizecode) ? static_cast<int>(proto->code[expected] & 0x3Fu) : -1,
        static_cast<int>(saved)
      );
    }
  }
  if ((checks & ((1u << 20) - 1u)) == 0u) {
    scfa::Logf(
      "LEANPC checks=%llu mismatches=%llu",
      static_cast<unsigned long long>(checks),
      static_cast<unsigned long long>(sMismatches.load(std::memory_order_relaxed))
    );
  }
}
} // extern "C++"

/**
 * Added in our engine implementation, debugging aid: `lua_GcVerify` (default off). At every sim
 * collection that runs the parallel collector, the mark is first run serially into a reference
 * (then the mark bytes are put back), and the parallel mark is compared with it: mark bytes and
 * weak-table lists after both propagations. After the mark it checks that no marked weak table
 * still refers to an unmarked object, that no live closure keeps an open upvalue into a dead
 * thread's stack, and that the root LuaObject list is intact; the parallel sweep's classification
 * is compared with a serial walk. Findings are logged as `[GCVERIFY]` warnings (at most 400 per
 * process), and every 100th verified collection as `[GCVERIFY-OK]`. The serial reference shrinks
 * thread stacks as a serial mark would, so a verified run can collect at slightly different points
 * than an unverified one.
 */
namespace
{
  enum class EGcPoolKind
  {
    None,
    Sim,
    User
  };

  struct GcWorkerPoolInfo
  {
    EGcPoolKind kind{EGcPoolKind::None};
    unsigned int workerCount{0};

    [[nodiscard]] bool IsParallel() const noexcept
    {
      return kind != EGcPoolKind::None && workerCount > 0u;
    }

    template <class Body>
    void ParallelFor(
      std::size_t count,
      std::size_t grain,
      Body&& body
    ) const
    {
      if (kind == EGcPoolKind::Sim) {
        moho::CSimWorkerPool::Get().ParallelFor(count, grain, std::forward<Body>(body));
      } else if (kind == EGcPoolKind::User) {
        using BodyType = std::remove_reference_t<Body>;
        moho::sUserGcDispatcher.parallelFor(count, grain, [](void* context, std::size_t begin, std::size_t end) {
          (*static_cast<BodyType*>(context))(begin, end);
        }, const_cast<void*>(static_cast<const void*>(std::addressof(body))));
      } else {
        for (std::size_t begin = 0; begin < count; begin += grain) {
          body(begin, std::min(count, begin + grain));
        }
      }
    }
  };

  namespace gc_verify
  {
    [[nodiscard]] bool Enabled() noexcept
    {
      return moho::lua_GcVerify;
    }

    std::atomic<long> sCollection{0};
    long sReported = 0;
    constexpr long kReportBudget = 400;

    [[nodiscard]] bool Report() noexcept
    {
      return ++sReported <= kReportBudget;
    }

    void CollectObjects(
      global_State* const g,
      std::vector<GCObject*>& out
    )
    {
      out.clear();
      const auto addList = [&out](GCObject* object) {
        for (; object != nullptr; object = object->gch.next) {
          out.push_back(object);
        }
      };
      const auto addOpen = [&out](lua_State* const thread) {
        for (GCObject* upvalue = thread->openupval; upvalue != nullptr; upvalue = upvalue->gch.next) {
          out.push_back(upvalue);
        }
      };
      addList(g->rootgc);
      addList(g->rootgc1);
      addList(g->rootudata);
      addList(g->tmudata);
      for (int bucket = 0; bucket < g->strt.size; ++bucket) {
        addList(g->strt.hash[bucket]);
      }
      out.push_back(valtogco(g->mainthread));
      addOpen(g->mainthread);
      for (GCObject* thread = g->rootgc1; thread != nullptr; thread = thread->gch.next) {
        if (thread->gch.tt == LUA_TTHREAD) {
          addOpen(&thread->th);
        }
      }
    }

    void ReadMarks(
      const std::vector<GCObject*>& objects,
      std::vector<lu_byte>& out
    )
    {
      out.resize(objects.size());
      for (std::size_t index = 0; index < objects.size(); ++index) {
        out[index] = objects[index]->gch.marked;
      }
    }

    void WriteMarks(
      const std::vector<GCObject*>& objects,
      const std::vector<lu_byte>& marks
    )
    {
      for (std::size_t index = 0; index < objects.size(); ++index) {
        objects[index]->gch.marked = marks[index];
      }
    }

    void ListToVector(
      GCObject* list,
      std::vector<GCObject*>& out
    )
    {
      out.clear();
      for (; list != nullptr; list = list->h.gclist) {
        out.push_back(list);
      }
      std::sort(out.begin(), out.end());
    }

    [[nodiscard]] const char* TypeName(
      const int tt
    ) noexcept
    {
      switch (tt) {
      case LUA_TSTRING:
        return "string";
      case LUA_TTABLE:
        return "table";
      case LUA_CFUNCTION:
        return "cfunction";
      case LUA_TFUNCTION:
        return "function";
      case LUA_TUSERDATA:
        return "userdata";
      case LUA_TTHREAD:
        return "thread";
      case LUA_TPROTO:
        return "proto";
      case LUA_TUPVALUE:
        return "upvalue";
      default:
        return "?";
      }
    }

    /// The serial reference of one propagation, taken before the parallel one runs.
    struct MarkReference
    {
      std::vector<GCObject*> objects;
      std::vector<lu_byte> before;
      std::vector<lu_byte> serial;
      std::vector<GCObject*> weak[3]; // wk, wv, wkv after the serial propagation, sorted
      long collection = 0;
      int pass = 0;
    };

    MarkReference sReference;
