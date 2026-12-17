// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
#include "LuaObject.h"
#include "legacy/math/X87Math.h"
#include <Windows.h>
#include <array>
#include <bit>
#include <unordered_set>
#include <vector>
#include <thread>
#include <mutex>
#include <atomic>
#include <bit>
#include <algorithm>
#include <cerrno>
#include <cctype>
#include <clocale>
#include <cstddef>
#include <cmath>
#include <cstdio>
#include <cstdarg>
#include <cstdint>
#include <cstdlib>
#include <span>
#include <cstring>
#include <ctime>
#include <io.h>
#include <limits>
#include <new>
#include <sstream>
#include <string>
#include <stdexcept>

#include "LuaAssertion.h"
#include "LuaCallGate.h"
#include "LuaCrashDump.h"
#include "LuaError.h"
#include "LuaGcEventLog.h"
#include "LuaIncrementalGc.h"
#include "LuaMemAccounting.h"
#include "LuaNumberText.h"
#include "scfa/core/diagnostics/ProbeWatch.h"
#include "scfa/core/profiling/ProfileNames.h"
#include "scfa/core/profiling/Profiler.h"
#include "LuaParser.h"
#include "LuaTableIterator.h"
#include "LuaUndump.h"
#include "scfa/core/containers/ArchiveSerialization.h"
#include "scfa/core/containers/FastVector.h"
#include "scfa/core/containers/String.h"
#include "scfa/core/containers/ReadArchive.h"
#include "scfa/core/containers/WriteArchive.h"
#include "scfa/core/reflection/BadRefCast.h"
#include "scfa/core/reflection/Reflection.h"
#include "scfa/core/reflection/SerializationError.h"
#include "scfa/core/streams/BinaryReader.h"
#include "scfa/core/streams/Stream.h"
#include "scfa/core/utils/Logging.h"
#include "moho/misc/FileWaitHandleSet.h"
#include "moho/sim/CVFSImpl.h"
#include "moho/sim/SimArchiveMode.h"
#include "moho/sim/SimBlockLane.h"
#include "moho/sim/SimThreadRole.h"
#include "moho/sim/SimWorkerPool.h"
#include "moho/console/CConCommand.h"
#if SCFA_PLATFORM_POSIX
#include "platform/posix/NativePath.h"

#include <sys/stat.h>
#include <unistd.h>
#endif

using namespace LuaPlus;

extern "C" int luaG_checkcode(const Proto* f);

// A second copy used to live here with the same two addresses and the wrong
// allocator - `std::realloc` and the CRT's `_free_crt` rather than the engine's
// `realloc_0` / `free_crt`. It was unreferenced, but it is exactly the pairing
// Global.cpp warns about, so it is gone rather than dormant.

scfa::RType* Table::sType = nullptr;
scfa::RType* Proto::sType = nullptr;
scfa::RType* Udata::sType = nullptr;
scfa::RType* LClosure::sType = nullptr;
scfa::RType* lua_State::sType = nullptr;

namespace
{
  /**
   * Added in our engine implementation (`lua_ParallelSweep`, see `parallel_sweep` further
   * down): where the next parallel sweep may split each GC list into chunks.
   *
   * A boundary is an object known to be on its list, in list order. Between two sweeps a list
   * only gains objects at its head and loses them only in the sweep (and, for userdata, to
   * `luaC_separateudata`), so the boundaries from one sweep, plus every Nth object linked at a
   * head since, stay valid until the next sweep. A serial sweep frees boundary objects, so it
   * forgets them all (`Forget`).
   */
  namespace sweep_boundaries
  {
    enum EList : int
    {
      kListUserdata = 0, // rootudata
      kListThreads = 1,  // rootgc1
      kListObjects = 2,  // rootgc
      kListCount = 3
    };

    constexpr std::size_t kObjectsPerBoundary = 4096u;

    struct HeapBoundaries
    {
      // Read by the link sites on any thread (the user Lua state links on the main thread);
      // every other member is touched only by the thread running the heap this names.
      std::atomic<const global_State*> g{nullptr};
      std::array<std::vector<GCObject*>, kListCount> survivors; // from the last sweep, in list order
      std::array<std::vector<GCObject*>, kListCount> linked;    // linked at the head since, oldest first
      std::array<std::size_t, kListCount> countdown{kObjectsPerBoundary, kObjectsPerBoundary, kObjectsPerBoundary};
    };

    HeapBoundaries sBoundaries[2];

    [[nodiscard]] inline HeapBoundaries* FindBoundaries(
      const global_State* const g
    ) noexcept
    {
      if (g == nullptr) {
        return nullptr;
      }
      if (sBoundaries[0].g.load(std::memory_order_relaxed) == g) {
        return &sBoundaries[0];
      }
      if (sBoundaries[1].g.load(std::memory_order_relaxed) == g) {
        return &sBoundaries[1];
      }
      return nullptr;
    }

    inline HeapBoundaries& AllocateBoundaries(
      const global_State* const g
    ) noexcept
    {
      const int idx = moho::IsSimThread() ? 0 : 1;
      sBoundaries[idx].g.store(g, std::memory_order_relaxed);
      return sBoundaries[idx];
    }

    void Forget(
      const global_State* const g
    ) noexcept
    {
      HeapBoundaries* const b = FindBoundaries(g);
      if (b == nullptr) {
        return;
      }
      b->g.store(nullptr, std::memory_order_relaxed);
      for (int list = 0; list < kListCount; ++list) {
        b->survivors[list].clear();
        b->linked[list].clear();
        b->countdown[list] = kObjectsPerBoundary;
      }
    }

    /// `object` was just linked at the head of `list`: remember every Nth one.
    void NoteLinked(
      const global_State* const g,
      const EList list,
      GCObject* const object
    )
    {
      HeapBoundaries* const b = FindBoundaries(g);
      if (b == nullptr) {
        return;
      }
      if (--b->countdown[list] == 0u) {
        b->countdown[list] = kObjectsPerBoundary;
        b->linked[list].push_back(object);
      }
    }
  } // namespace sweep_boundaries

  /**
   * Added in our engine implementation (`lua_GcSweepSkipLive`): the objects linked at the head of
   * `rootgc` since the last sweep, oldest first, kept per thread for the one heap whose sweep armed
   * it. The sweep walks them newest first by their links (each one's address is in the one before it)
   * and reads this copy backwards to ask for objects ahead. It only feeds prefetches: a copy that is
   * incomplete or out of step makes them miss, nothing else.
   */
  namespace link_log
  {
    constexpr std::size_t kMaxObjects = std::size_t{1} << 19; // 4 MB; past it the sweep follows links unprefetched

    struct Log
    {
      const global_State* g = nullptr;
      std::vector<GCObject*> objects;
    };

    thread_local Log tLog;

    inline void NoteLinked(
      const global_State* const g,
      GCObject* const object
    ) noexcept
    {
      Log& log = tLog;
      if (log.g == g && log.objects.size() < kMaxObjects) {
        log.objects.push_back(object);
      }
    }
  } // namespace link_log

  /// SCFA_LUAGC_TIMING: charges the time since the previous call to a named sub-phase of the collection.
  class GcDetailLaps
  {
  public:
    GcDetailLaps() noexcept
      : mTimer(lua::GcTimer::Current())
      , mLast(mTimer != nullptr ? lua::GcTimer::Now() : 0)
    {}

    void operator()(
      const char* const name
    ) noexcept
    {
      if (mTimer != nullptr) {
        const long long now = lua::GcTimer::Now();
        mTimer->Detail(name, now - mLast);
        mLast = now;
      }
    }

  private:
    lua::GcTimer* mTimer;
    long long mLast;
  };
}

namespace moho
{
  extern bool lua_LeanInterpreter; // LuaObjectBaseLib.inl
  extern bool lua_LeanHookTable;   // LuaObjectBaseLib.inl
} // namespace moho

namespace
{
  /**
   * The metatable every fresh userdata starts with.
   */
  [[nodiscard]] inline Table* DefaultUserdataMetatable(
    global_State* const globalState
  ) noexcept
  {
    return static_cast<Table*>(globalState->_defaultmetatypes[LUA_TUSERDATA].value.p);
  }

  /**
   * The metatable every fresh table starts with - the same array one slot
   * down, at `_defaultmetatypes[LUA_TTABLE].value`.
   */
  [[nodiscard]] inline Table* DefaultTableMetatable(
    global_State* const globalState
  ) noexcept
  {
    return static_cast<Table*>(globalState->_defaultmetatypes[LUA_TTABLE].value.p);
  }

  [[nodiscard]] constexpr std::uint32_t LuaHashMask(
    const Table* const table
  )
  {
    return (1u << table->lsizenode) - 1u;
  }

  [[nodiscard]] constexpr std::uint32_t LuaHashOddModulus(
    const Table* const table
  )
  {
    return LuaHashMask(table) | 1u;
  }

#if defined(__SIZEOF_INT128__)
  // Added in our engine implementation (lua_LeanInterpreter): one 64-bit magic number per hash size
  // for LuaHashModOdd, ceil(2^64 / d) for d = LuaHashOddModulus (0 for d = 1, which wraps to the
  // right answer).
  struct LuaOddModulusMagic
  {
    std::uint64_t magic[32];
  };

  [[nodiscard]] constexpr LuaOddModulusMagic MakeLuaOddModulusMagic()
  {
    LuaOddModulusMagic result{};
    for (int lsizenode = 0; lsizenode < 32; ++lsizenode) {
      const std::uint64_t divisor = ((std::uint64_t{1} << lsizenode) - 1u) | 1u;
      result.magic[lsizenode] = (~std::uint64_t{0}) / divisor + 1u;
    }
    return result;
  }

  constexpr LuaOddModulusMagic kLuaOddModulusMagic = MakeLuaOddModulusMagic();
#endif

  /** `value % LuaHashOddModulus(table)`, the bucket of a number, light userdata or other pointer key. */
  [[nodiscard]] inline std::uint32_t LuaHashModOdd(
    const std::uint32_t value,
    const Table* const table
  )
  {
    const std::uint32_t divisor = LuaHashOddModulus(table);
#if defined(__SIZEOF_INT128__)
    if (moho::lua_LeanInterpreter) {
      const std::uint64_t low = kLuaOddModulusMagic.magic[table->lsizenode & 31u] * value;
      return static_cast<std::uint32_t>((static_cast<unsigned __int128>(low) * divisor) >> 64);
    }
#endif
    return value % divisor;
  }

  [[nodiscard]] std::uint32_t LuaFloatBitPattern(
    const float value
  )
  {
    return std::bit_cast<std::uint32_t>(value);
  }

  [[nodiscard]] constexpr int LuaInstructionSignedOffset(
    const Instruction instruction
  )
  {
    return static_cast<int>((instruction >> 6) & 0x3FFFFu) - 0x1FFFF;
  }

  Table* LuaDebugGetSizesTable(lua_State* const state);
}

extern "C" {
Udata* luaS_newudata(lua_State* L, scfa::RType* type);
void luaC_collectgarbage(lua_State* L);
void luaC_link(lua_State* L, GCObject* object, int typeTag);
int luaC_sweep(lua_State* L, int all);
void luaF_close(lua_State* L, StkId level);
Closure* luaF_newCclosure(lua_State* L, int nelems);
lua_State* luaE_newthread(lua_State* L);
void luaD_growstack(lua_State* L, int n);
void luaS_freeall(lua_State* L);
const char* luaO_pushvfstring(lua_State* L, const char* fmt, va_list argp);
int _errorfb(lua_State* L, int level);
[[noreturn]] void luaG_runerror(lua_State* L, const char* format, ...);
void luaV_concat(lua_State* L, int total, int last);
int luaV_tostring(lua_State* L, TObject* obj);
int luaV_equalval(lua_State* L, const TObject* left, const TObject* right);
int luaV_lessthan(lua_State* L, const TObject* left, const TObject* right);
Proto* luaF_newproto(lua_State* L);
void discharge2reg(expdesc* e, int reg, FuncState* fs);
int luaK_code(FuncState* fs, Instruction i, int line);
int luaK_codeABC(FuncState* fs, int o, int a, int b, int c);
void luaK_dischargevars(FuncState* fs, expdesc* e);
void luaK_nil(FuncState* fs, int from, int n);
void luaX_checklimit(LexState* ls, int v, int l, const char* what);
void luaX_syntaxerror(LexState* ls, const char* msg);
TString* luaS_newlstr(lua_State* L, const char* str, size_t len);
// Lua nil sentinel TObject. The Lua VM core that originally owned this global
// is not part of the link set, so it is defined here with external linkage
// (extern + initializer). A default-constructed TObject is the nil value (tt ==
// LUA_TNIL, value.p == nullptr).
extern const TObject luaO_nilobject{};
int luaO_rawequalObj(const TObject* t1, const TObject* t2);
Node* luaH_mainposition(const Table* t, const TObject* key);
const TObject* luaH_getany(const TObject* key, Table* t);
const TObject* luaH_get(Table* t, const TObject* key);
const TObject* luaH_getstr(Table* t, TString* key);
const TObject* luaH_getnum(Table* t, int key);
int luaO_log2(unsigned int x);
const TObject* luaT_gettm(Table* events, int event, TString* ename);
void luaD_reallocstack(lua_State* L, int newsize);
TObject* newkey(lua_State* L, Table* t, const TObject* key);
void luaK_fixjump(int to, int from, FuncState* fs);
TObject* luaH_set(lua_State* L, Table* t, const TObject* key);
TObject* luaH_setnum(lua_State* L, Table* t, int key);
TObject* negindex(lua_State* L, int idx);
Table* luaH_new(lua_State* L, int narray, int lnhash);
Table* luaT_getmetatable(lua_State* L, const TObject* o);
const TObject* luaV_tonumber(const TObject* obj, TObject* outNumber);
int luaV_lessthan(lua_State* L, const TObject* l, const TObject* r);
int luaH_next(lua_State* L, Table* table, TObject* key);
[[noreturn]] void luaG_errormsg(lua_State* L);

/**
 * Names each type tag for `lua_typename` and the `luaG_*error` messages. The
 * fork's split of "cfunction" from "function" and its trailing proto/upval
 * lanes are why this cannot be left to resolve into the prebuilt LuaPlus lib,
 * whose stock array is both shorter and differently ordered.
 */
extern const char* luaT_typenames[]{
  "nil",       // LUA_TNIL            0
  "boolean",   // LUA_TBOOLEAN        1
  "userdata",  // LUA_TLIGHTUSERDATA  2
  "number",    // LUA_TNUMBER         3
  "string",    // LUA_TSTRING         4
  "table",     // LUA_TTABLE          5
  "cfunction", // LUA_CFUNCTION       6
  "function",  // LUA_TFUNCTION       7
  "userdata",  // LUA_TUSERDATA       8
  "thread",    // LUA_TTHREAD         9
  "proto",     // LUA_TPROTO         10
  "upval",     // LUA_TUPVALUE       11
};

// Sizes of the three interned-name tables the bootstrap walks, each taken
// from the loop bound in the function that fills it.
constexpr int kLuaTypeTagCount = 12;
constexpr int kLuaTagMethodCount = 18;
constexpr int kLuaReservedWordCount = 22; // the reserved words luaX_init interns

// GC mark bit that pins a string against collection; every interned name
// laid down during bootstrap gets it.
constexpr lu_byte kLuaFixedStringMark = 0x10;

// Bucket count the string table opens with (luaS_resize).
constexpr int kLuaInitialStringTableSize = 32;

/**
 * Kept as one internal-linkage helper here so the gate is written once.
 */
static void luaC_checkGC(
  lua_State* const state
)
{
  global_State* const globalState = state->l_G;
  if (moho::lua_IncrementalGC && moho::lua_incremental::IsUiState(state->l_G)) {
    if (
      const moho::lua_incremental::SState* const incremental = moho::lua_incremental::Find(state->l_G);
      incremental != nullptr && incremental->frameDriven
    ) {
      return; // UI_ProcessIdleGC owns this state's pacing
    }
    if (globalState->nblocks >= globalState->GCthreshold && globalState->gcTraversalLockDepth == 0) {
      scfa_lua51_gc_step(state); // Lua 5.1.5 lgc.c: luaC_checkGC()/luaC_step()
    }
    return;
  }
  if (LuaGcThresholdReached(globalState) && globalState->gcTraversalLockDepth == 0) {
    luaC_collectgarbage(state);
  }
}

/**
 * `api_incr_top`, likewise a macro: publish one freshly written stack slot,
 * growing the stack first when this frame has run out of room.
 */
static void api_incr_top(
  lua_State* const state
)
{
  if (state->top >= state->ci->top && state->stack_last - state->top <= 1) {
    luaD_growstack(state, 1);
  }

  ++state->top;
}
/**
 * Allocates one fresh Lua thread stack and call-info array, initializes the
 * first call frame, and seeds default stack/base/top lanes for execution.
 */
static void lua_stack_init(
  lua_State* const allocatorState,
  lua_State* const threadState
)
{
  constexpr int kInitialStackSlots = 45;
  constexpr int kStackGuardTailSlots = 6;
  constexpr int kInitialCallInfoSlots = 8;
  constexpr int kInitialCallFrameTopSpan = 20;

  TObject* const stackBase = luaM_newvector<TObject>(allocatorState, kInitialStackSlots);
  threadState->stack = stackBase;
  threadState->top = stackBase;
  threadState->stacksize = kInitialStackSlots;
  threadState->stack_last = stackBase + (kInitialStackSlots - kStackGuardTailSlots);

  CallInfo* const callInfoBase = luaM_newvector<CallInfo>(allocatorState, kInitialCallInfoSlots);
  threadState->ci = callInfoBase;
  threadState->base_ci = callInfoBase;
  callInfoBase->state = 5;
  callInfoBase->savedpc = nullptr;
  callInfoBase->tailcalls = 0;
  callInfoBase->pc = nullptr;
  callInfoBase->reserved0 = 0;
  callInfoBase->reserved1 = 0;
  callInfoBase->reserved2 = 0;

  threadState->top->tt = LUA_TNIL;
  CallInfo* const ci = threadState->ci;
  ci->base = ++threadState->top;
  threadState->base = ci->base;
  ci->top = threadState->top + kInitialCallFrameTopSpan;
  threadState->size_ci = static_cast<std::uint16_t>(kInitialCallInfoSlots);
  threadState->end_ci = threadState->base_ci + kInitialCallInfoSlots;
}

/**
 * Closes pending Lua upvalues, sweeps/frees GC and scratch-buffer lanes, releases callinfo+stack arrays, then frees
 * global and thread state using allocator callbacks captured from `global_State`.
 */
static void close_state(
  lua_State* const state
)
{
  // Crash-report registry (deviation, documented): out first, so the
  // handler never walks a state that is being freed under it.
  lua::UnregisterLuaVm(state);

  luaF_close(state, state->stack);

  global_State* const globalState = state->l_G;
  lua_State allocatorState{};
  global_State allocatorGlobal{};
  allocatorState.l_G = &allocatorGlobal;
  allocatorGlobal.memData = globalState->memData;
  allocatorGlobal.reallocFunc = globalState->reallocFunc;
  allocatorGlobal.freeFunc = globalState->freeFunc;

  if (globalState != nullptr) {
    (void)luaC_sweep(state, 1);
    luaS_freeall(state);
    globalState->buff.buffer =
      luaM_reallocvector<char>(state, globalState->buff.buffer, globalState->buff.buffsize, 0u);
    globalState->buff.buffsize = 0u;
  }

  luaM_freearray<CallInfo>(state, state->base_ci, static_cast<lu_mem>(state->size_ci));
  luaM_freearray<TObject>(state, state->stack, static_cast<lu_mem>(state->stacksize));

  if (globalState != nullptr) {
    // x64 port test mode (plan 4.1a).
    lua::GcEventLogUnregisterState(globalState);
    luaM_freelem<global_State>(&allocatorState, globalState);
  }
  luaM_freelem<lua_State>(&allocatorState, state);
}

/**
 * Stores one engine GC callback pointer in the shared global-state lane.
 */
void lua_setusergcfunction(
  lua_State* const state,
  void(__cdecl* userGCFunction)(GCState*)
)
{
  state->l_G->userGCFunction = userGCFunction;
}

/**
 * Stores one LuaPlus wrapper pointer in `lua_State::stateUserData`.
 */
void lua_setstateuserdata(
  lua_State* const state,
  void* const stateUserData
)
{
  state->stateUserData = static_cast<LuaState*>(stateUserData);
}

/**
 * Stores engine global userdata pointer into `global_State::globalUserData`.
 */
void lua_setglobaluserdata(
  lua_State* const state,
  void* const globalUserData
)
{
  state->l_G->globalUserData = static_cast<moho::Sim*>(globalUserData);
  if (globalUserData != nullptr && moho::lua_IncrementalGC) {
    scfa_lua51_gc_abandon(state->l_G);
  }
}

/**
 * Reads back what lua_setglobaluserdata stored - the Sim every sim-side
 * Lua binding starts from.
 *
 * Every binding that asked for the Sim got a null back, and the first one to do
 * so - the initial-unit spawn - reported the ACU blueprint as unknown.
 */
// LuaPrimitives.h macros the name onto the typed inline wrapper for call
// sites; the definition itself has to be spelled without it.
#undef lua_getglobaluserdata
void* lua_getglobaluserdata(
  lua_State* const state
)
{
  return state->l_G->globalUserData;
}
#define lua_getglobaluserdata lua_getglobaluserdata_typed

/**
 * Runs the Lua GC-threshold gate, creates one new coroutine state, pushes
 * that thread object to stack top, and preserves Lua stack growth guard.
 */
lua_State* lua_newthread(
  lua_State* const state
)
{
  luaC_checkGC(state);

  lua_State* const newThread = luaE_newthread(state);
  auto* const threadObject = valtogco(newThread);
  TObject* const top = state->top;
  top->tt = static_cast<int>(threadObject->gch.tt);
  top->value.p = threadObject;

  if (top >= state->ci->top && state->stack_last - top <= 1) {
    luaD_growstack(state, 1);
  }

  ++state->top;
  return newThread;
}

extern "C++" {
// lua_LeanInterpreterCheck (LuaObjectBaseLib.inl): checks a Lua frame's savedpc against the
// instruction the lean interpreter noted for it; does nothing unless the check mode is on.
void LuaLeanCheckFrame(const CallInfo* ci, const char* where);
} // extern "C++"

#include "LuaObjectApi.inl"

#include "LuaObjectStringsTables.inl"

#include "LuaObjectCode.inl"

#include "LuaObjectDebugCall.inl"

#include "LuaObjectIoLib.inl"

#include "LuaObjectLoadGc.inl"

#include "LuaObjectDebugLib.inl"

#include "LuaObjectStringLib.inl"

#include "LuaObjectTableMathLib.inl"

#include "LuaObjectBaseLib.inl"

#include "LuaObjectPlusRefs.inl"

#include "LuaObjectAuxLib.inl"

#include "LuaObjectVm.inl"

#include "LuaObjectSerialize.inl"

#include "LuaObjectClasses.inl"
