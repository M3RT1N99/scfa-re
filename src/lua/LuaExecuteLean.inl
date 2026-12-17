// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
// Added in our engine implementation (lua_LeanInterpreter): the lean form of luaV_execute, included
// by LuaObjectVm.inl after LuaExecute<kThreaded>, whose handlers it repeats. Off, nothing here
// runs.

// luaD_precall's numbers for a C function's frame: the stack slots it guarantees and its CallInfo::state.
constexpr int kLeanMinCStackSlots = 20;
constexpr int kLeanFrameCFunction = 3;

extern "C++" {
/**
 * Added in our engine implementation (lua_LeanInterpreter): the first step of luaV_index(L, t, key, 0) for a string key
 * that table `t` itself does not hold.
 */
[[nodiscard]] static inline const TObject* LuaLeanIndexString(
  lua_State* const L,
  const TObject* const t,
  const TObject* const key,
  const TObject** const next
)
{
  constexpr int kNoIndexTagMethodFlag = 1 << kTmIndex;
  *next = nullptr;
  Table* const metatable = static_cast<Table*>(t->value.p)->metatable;
  if ((metatable->flags & kNoIndexTagMethodFlag) != 0) {
    return &luaO_nilobject;
  }
  const TObject* const handler = luaH_getstr(metatable, L->l_G->tmname[kTmIndex]);
  if (handler->tt == LUA_TNIL) {
    metatable->flags |= static_cast<int8_t>(kNoIndexTagMethodFlag);
    return &luaO_nilobject;
  }
  if (handler->tt != LUA_TTABLE) {
    return nullptr;
  }
  const TObject* const value = luaH_getstr(static_cast<Table*>(handler->value.p), static_cast<TString*>(key->value.p));
  if (value->tt != LUA_TNIL) {
    return value;
  }
  *next = handler;
  return nullptr;
}

/**
 * Added in our engine implementation (lua_LeanInterpreter): luaV_index(L, t, key, 0) for a
 * string key, through LuaLeanIndexString first. `savePc` runs before any call.
 */
template <typename SavePc>
[[nodiscard]] static inline const TObject* LuaLeanIndex(
  lua_State* const L,
  const TObject* const t,
  const TObject* const key,
  SavePc&& savePc
)
{
  if (moho::lua_LeanIndex) {
    const TObject* next = nullptr;
    if (const TObject* const value = LuaLeanIndexString(L, t, key, &next); value != nullptr) {
      if (moho::lua_LeanInterpreterCheck) {
        // An answer here came from table lookups only, so the full call repeats them without running
        // any Lua, and must find the same slot.
        const TObject* const reference = luaV_index(L, t, key, 0);
        static std::uint64_t sLeanIndexChecks = 0;
        if ((++sLeanIndexChecks & ((1u << 20) - 1u)) == 0u) {
          scfa::Logf("LEANIDX checks=%llu", static_cast<unsigned long long>(sLeanIndexChecks));
        }
        if (reference != value) {
          static int sLeanIndexBudget = 0;
          if (sLeanIndexBudget < 50) {
            ++sLeanIndexBudget;
            scfa::Logf(
              "LEANIDX mismatch: key %s lean %p full %p",
              static_cast<const TString*>(key->value.p)->str,
              static_cast<const void*>(value),
              static_cast<const void*>(reference)
            );
          }
        }
      }
      return value;
    }
    savePc();
    return (next != nullptr) ? luaV_index(L, next, key, 1) : luaV_index(L, t, key, 0);
  }
  savePc();
  return luaV_index(L, t, key, 0);
}

/**
 * Added in our engine implementation (lua_LeanInterpreter): luaV_execute's body with the handlers of LuaExecute<true>
 * (lua_ThreadedDispatch), arranged so the work around each instruction is smaller: - `pc`, `base`.
 * kHookTable (lua_LeanHookTable): the dispatch reads a table that sends every opcode to the hooks while one is set.
 */
template <bool kCheck, bool kHookTable>
TObject* LuaExecuteLean(
  lua_State* const L
)
{
  global_State* const G = L->l_G;
  lua_State* const previousActiveThread = G->lstate;

  // As LuaExecute: `lstate` goes back to the previous thread on every exit, errors included.
  struct ActiveThreadGuard
  {
    global_State* g;
    lua_State* previous;
    ~ActiveThreadGuard()
    {
      g->lstate = previous;
    }
  } const activeThreadGuard{G, previousActiveThread};

  G->lstate = L;

  static_assert(kOpClosure + 1 == 39 && kLuaSizeOp == 6);
  static void* const kTargets[64] = {
    &&op_Move,      &&op_LoadK,    &&op_LoadBool, &&op_LoadNil,  &&op_GetUpval, &&op_GetGlobal, &&op_GetTable,
    &&op_SetGlobal, &&op_SetUpval, &&op_SetTable, &&op_NewTable, &&op_Self,     &&op_Add,       &&op_Sub,
    &&op_Mul,       &&op_Div,      &&op_BAnd,     &&op_BOr,      &&op_BShl,     &&op_BShr,      &&op_BXor,
    &&op_Unm,       &&op_Not,      &&op_Concat,   &&op_Jmp,      &&op_Eq,       &&op_Lt,        &&op_Le,
    &&op_Test,      &&op_Call,     &&op_TailCall, &&op_Return,   &&op_ForLoop,  &&op_TForLoop,  &&op_TForPrep,
    &&op_SetList,   &&op_SetListO, &&op_Close,    &&op_Closure,  &&op_Default,  &&op_Default,   &&op_Default,
    &&op_Default,   &&op_Default,  &&op_Default,  &&op_Default,  &&op_Default,  &&op_Default,   &&op_Default,
    &&op_Default,   &&op_Default,  &&op_Default,  &&op_Default,  &&op_Default,  &&op_Default,   &&op_Default,
    &&op_Default,   &&op_Default,  &&op_Default,  &&op_Default,  &&op_Default,  &&op_Default,   &&op_Default,
    &&op_Default,
  };
  // Every opcode to lean_hook: the table the dispatch reads while a line or count hook is set, so the
  // dispatch itself never tests the hook mask. Hooks change only inside calls out of the interpreter,
  // and every call out ends in SCFA_LEAN_RELOAD.
  static void* const kHookTargets[64] = {
#define SCFA_LEAN_HOOK8                                                                                                \
  &&lean_hook, &&lean_hook, &&lean_hook, &&lean_hook, &&lean_hook, &&lean_hook, &&lean_hook, &&lean_hook
    SCFA_LEAN_HOOK8,
    SCFA_LEAN_HOOK8,
    SCFA_LEAN_HOOK8,
    SCFA_LEAN_HOOK8,
    SCFA_LEAN_HOOK8,
    SCFA_LEAN_HOOK8,
    SCFA_LEAN_HOOK8,
    SCFA_LEAN_HOOK8,
#undef SCFA_LEAN_HOOK8
  };

  LClosure* cl = nullptr;
  void* const* dispatch = kTargets;
  const Instruction* pc = nullptr;
  TObject* k = nullptr;
  StkId base = nullptr;
  StkId ra = nullptr;
  Instruction i = 0;
  int oldline = -1;

// The instruction being run is at pc - 1 in every handler until it changes pc.
#define SCFA_LEAN_SAVEPC() (L->ci->savedpc = pc - 1)
#define SCFA_LEAN_RB() (base + LuaGetArgB(i))
#define SCFA_LEAN_RKB() ((LuaGetArgB(i) >= kLuaMaxStack) ? &k[LuaGetArgB(i) - kLuaMaxStack] : &base[LuaGetArgB(i)])
#define SCFA_LEAN_RKC() ((LuaGetArgC(i) >= kLuaMaxStack) ? &k[LuaGetArgC(i) - kLuaMaxStack] : &base[LuaGetArgC(i)])
#define SCFA_LEAN_NEXT()                                                                                               \
  do {                                                                                                                 \
    i = *pc++;                                                                                                         \
    if constexpr (kCheck) {                                                                                            \
      L->ci->reserved3 = static_cast<std::int32_t>(pc - cl->p->code);                                                  \
    }                                                                                                                  \
    if constexpr (!kHookTable) {                                                                                       \
      if ((G->hookmask & (kHookMaskLine | kHookMaskCount)) != 0) {                                                     \
        goto lean_hook;                                                                                                \
      }                                                                                                                \
    }                                                                                                                  \
    ra = base + LuaGetArgA(i);                                                                                         \
    goto*(kHookTable ? dispatch : kTargets)[LuaGetOpcode(i)];                                                          \
  } while (false)
// After any call out of the interpreter: the stack may have moved and a hook may have been set or cleared.
#define SCFA_LEAN_RELOAD()                                                                                             \
  do {                                                                                                                 \
    base = L->base;                                                                                                    \
    dispatch = ((G->hookmask & (kHookMaskLine | kHookMaskCount)) != 0) ? kHookTargets : kTargets;                      \
  } while (false)

callentry: // a fresh call: the call hook sees it before the first instruction
  if ((G->hookmask & kHookMaskCall) != 0) {
    luaD_callhook(L, kHookEventCall, -1);
  }

retentry: // resuming: the frame is already set up
  cl = &static_cast<GCObject*>(L->base[-1].value.p)->cl.l;
  pc = L->ci->savedpc;
  k = cl->p->k;
  oldline = -1;
  SCFA_LEAN_RELOAD();
  L->ci->pc = nullptr; // the crash handler reads savedpc (see above)
  if constexpr (kCheck) {
    L->ci->reserved3 = 0; // no instruction run yet in this activation
  }
  SCFA_LEAN_NEXT();

lean_hook: // LuaExecute's line and count hooks, for the instruction just fetched (only while one is set)
  --G->hookcount;
  if (G->hookcount == 0 || (G->hookmask & kHookMaskLine) != 0) {
    L->ci->savedpc = pc - 1;

    if ((G->hookmask & kHookMaskCount) != 0 && G->hookcount == 0) {
      G->hookcount = G->basehookcount;
      luaD_callhook(L, kHookEventCount, -1);
    } else if ((G->hookmask & kHookMaskLine) != 0) {
      const CallInfo* const ci = L->ci;
      const Proto* const p = static_cast<GCObject*>(ci->base[-1].value.p)->cl.l.p;
      const int line = (p->lineinfo != nullptr) ? p->lineinfo[ci->savedpc - p->code] : 0;
      if (line != oldline) {
        oldline = line;
        luaD_callhook(L, kHookEventLine, line);
      }
    }

    if (L->ci->state == kFrameSuspended) { // did the hook yield?
      G->lstate = previousActiveThread;
      return nullptr;
    }
  }
  SCFA_LEAN_RELOAD();
  ra = base + LuaGetArgA(i);
  goto* kTargets[LuaGetOpcode(i)];

op_Move:
  *ra = *SCFA_LEAN_RB();
  SCFA_LEAN_NEXT();

op_LoadK:
  *ra = k[LuaGetArgBx(i)];
  SCFA_LEAN_NEXT();

op_LoadBool:
  ra->value.b = LuaGetArgB(i);
  ra->tt = LUA_TBOOLEAN;
  if (LuaGetArgC(i) != 0) {
    ++pc; // C says skip the next instruction
  }
  SCFA_LEAN_NEXT();

op_LoadNil:
  {
    StkId slot = SCFA_LEAN_RB();
    do {
      slot->tt = LUA_TNIL;
      --slot;
    } while (slot >= ra);
  }
  SCFA_LEAN_NEXT();

op_GetUpval:
  {
    const int upIndex = LuaGetArgB(i);
    if (upIndex >= static_cast<int>(cl->nupvalues) || cl->upvals[upIndex] == nullptr) {
      static int sGetUpvalBudget = 0;
      if (sGetUpvalBudget < 20) {
        ++sGetUpvalBudget;
        const Proto* const proto = cl->p;
        const char* const source = (proto != nullptr && proto->source != nullptr) ? proto->source->str : "<no source>";
        const int line = (proto != nullptr && proto->lineinfo != nullptr && proto->code != nullptr)
          ? proto->lineinfo[(pc - 1) - proto->code]
          : -1;
        char probe[288];
        sprintf_s(
          probe,
          sizeof(probe),
          "[LUAUPVAL] GETUPVAL bad: cl=%p nups=%d B=%d src=%.150s line=%d\n",
          static_cast<const void*>(cl),
          static_cast<int>(cl->nupvalues),
          upIndex,
          source,
          line
        );
        ::OutputDebugStringA(probe);
      }
      ra->tt = LUA_TNIL;
      SCFA_LEAN_NEXT();
    }
    *ra = *cl->upvals[upIndex]->v;
  }
  SCFA_LEAN_NEXT();

op_GetGlobal:
  {
    const TObject* const key = &k[LuaGetArgBx(i)];
    const TObject* value = luaH_getstr(static_cast<Table*>(cl->g.value.p), static_cast<TString*>(key->value.p));
    if (value->tt == LUA_TNIL) {
      value = LuaLeanIndex(L, &cl->g, key, [&] {
        SCFA_LEAN_SAVEPC();
      });
      SCFA_LEAN_RELOAD();
    }
    base[LuaGetArgA(i)] = *value;
  }
  SCFA_LEAN_NEXT();

op_GetTable:
  {
    StkId const table = SCFA_LEAN_RB();
    const TObject* const key = SCFA_LEAN_RKC();
    const TObject* value = nullptr;
    if (table->tt == LUA_TTABLE) {
      Table* const h = static_cast<Table*>(table->value.p);
      if (key->tt == LUA_TSTRING) {
        // luaH_get's answer for a string key is luaH_getstr's.
        value = luaH_getstr(h, static_cast<TString*>(key->value.p));
        if (value->tt != LUA_TNIL) {
          *ra = *value;
          SCFA_LEAN_NEXT();
        }
        value = LuaLeanIndex(L, table, key, [&] {
          SCFA_LEAN_SAVEPC();
        });
        SCFA_LEAN_RELOAD();
        base[LuaGetArgA(i)] = *value;
        SCFA_LEAN_NEXT();
      } else {
        const TObject* const found = LuaArraySlot(h, key);
        if (found != nullptr && found->tt != LUA_TNIL) {
          *ra = *found;
          SCFA_LEAN_NEXT();
        }
        value = luaH_get(h, key);
      }
      if (value->tt == LUA_TNIL) {
        SCFA_LEAN_SAVEPC();
        value = luaV_index(L, table, key, 0);
        SCFA_LEAN_RELOAD();
      }
    } else {
      SCFA_LEAN_SAVEPC();
      value = luaV_getnotable(L, table, key, 0);
      SCFA_LEAN_RELOAD();
    }
    base[LuaGetArgA(i)] = *value;
  }
  SCFA_LEAN_NEXT();

op_SetGlobal:
  SCFA_LEAN_SAVEPC();
  luaV_settable(L, &cl->g, &k[LuaGetArgBx(i)], ra);
  SCFA_LEAN_RELOAD();
  SCFA_LEAN_NEXT();

op_SetUpval:
  {
    const int upIndex = LuaGetArgB(i);
    if (upIndex >= static_cast<int>(cl->nupvalues) || cl->upvals[upIndex] == nullptr) {
      static int sSetUpvalBudget = 0;
      if (sSetUpvalBudget < 20) {
        ++sSetUpvalBudget;
        const Proto* const proto = cl->p;
        const char* const source = (proto != nullptr && proto->source != nullptr) ? proto->source->str : "<no source>";
        const int line = (proto != nullptr && proto->lineinfo != nullptr && proto->code != nullptr)
          ? proto->lineinfo[(pc - 1) - proto->code]
          : -1;
        char probe[288];
        sprintf_s(
          probe,
          sizeof(probe),
          "[LUAUPVAL] SETUPVAL bad: cl=%p nups=%d B=%d slot=%p src=%.150s line=%d\n",
          static_cast<const void*>(cl),
          static_cast<int>(cl->nupvalues),
          upIndex,
          static_cast<const void*>(upIndex < static_cast<int>(cl->nupvalues) ? cl->upvals[upIndex] : nullptr),
          source,
          line
        );
        ::OutputDebugStringA(probe);
      }
      SCFA_LEAN_NEXT();
    }
    *cl->upvals[upIndex]->v = *ra;
    // The barrier does nothing without the incremental collector.
    if (moho::lua_IncrementalGC) {
      scfa_lua51_gc_barrier_value(L, valtogco(cl->upvals[upIndex]), ra); // Lua 5.1.5 lvm.c: OP_SETUPVAL
    }
  }
  SCFA_LEAN_NEXT();

op_SetTable:
  {
    // A string or an array key whose slot holds a value: what luaV_settable does with it
    // (luaH_set's flags reset, then the store), as no __newindex applies to a set slot.
    TObject* const key = SCFA_LEAN_RKB();
    if (ra->tt == LUA_TTABLE) {
      Table* const h = static_cast<Table*>(ra->value.p);
      TObject* const slot = (key->tt == LUA_TSTRING)
        ? const_cast<TObject*>(luaH_getstr(h, static_cast<TString*>(key->value.p)))
        : LuaArraySlot(h, key);
      if (slot != nullptr && slot->tt != LUA_TNIL) {
        h->flags = 0;
        *slot = *SCFA_LEAN_RKC();
        LuaTableWritten(h); // lua_GcCleanLists: the barrier below, which also marks it, is skipped without it
        // The barrier does nothing without the incremental collector.
        if (moho::lua_IncrementalGC) {
          scfa_lua51_gc_barrier_back(L, h);
        }
        SCFA_LEAN_NEXT();
      }
    }
    SCFA_LEAN_SAVEPC();
    luaV_settable(L, ra, key, SCFA_LEAN_RKC());
    SCFA_LEAN_RELOAD();
  }
  SCFA_LEAN_NEXT();

op_NewTable:
  {
    // B is a floating byte: three mantissa bits and an exponent, as packed by luaO_int2fb.
    const int sizeHint = LuaGetArgB(i);
    SCFA_LEAN_SAVEPC();
    Table* const table = luaH_new(L, (sizeHint & 7) << (sizeHint >> 3), LuaGetArgC(i));
    ra->tt = static_cast<int>(table->tt);
    ra->value.p = table;
    luaC_checkGC(L);
    SCFA_LEAN_RELOAD();
  }
  SCFA_LEAN_NEXT();

op_Self:
  {
    StkId const object = SCFA_LEAN_RB();
    const TObject* const key = SCFA_LEAN_RKC();
    if (key->tt != LUA_TSTRING) {
      // As LuaExecute: the code generator only emits OP_SELF with a string key.
      SCFA_LEAN_SAVEPC();
      G->lstate = previousActiveThread;
      return nullptr;
    }

    ra[1] = *object;
    const TObject* value = nullptr;
    if (object->tt == LUA_TTABLE) {
      value = luaH_getstr(static_cast<Table*>(object->value.p), static_cast<TString*>(key->value.p));
      if (value->tt != LUA_TNIL) {
        *ra = *value;
        SCFA_LEAN_NEXT();
      }
      value = LuaLeanIndex(L, object, key, [&] {
        SCFA_LEAN_SAVEPC();
      });
    } else {
      SCFA_LEAN_SAVEPC();
      value = luaV_getnotable(L, object, key, 0);
    }
    SCFA_LEAN_RELOAD();
    base[LuaGetArgA(i)] = *value;
  }
  SCFA_LEAN_NEXT();

op_Add:
  {
    const TObject* const b = SCFA_LEAN_RKB();
    const TObject* const c = SCFA_LEAN_RKC();
    if (b->tt == LUA_TNUMBER && c->tt == LUA_TNUMBER) {
      ra->value.n = c->value.n + b->value.n;
      ra->tt = LUA_TNUMBER;
    } else {
      SCFA_LEAN_SAVEPC();
      (void)CallBinTmOrRaiseArithmeticTypeError(kTmAdd, const_cast<TObject*>(b), L, const_cast<TObject*>(c), ra);
      SCFA_LEAN_RELOAD();
    }
  }
  SCFA_LEAN_NEXT();

op_Sub:
  {
    const TObject* const b = SCFA_LEAN_RKB();
    const TObject* const c = SCFA_LEAN_RKC();
    if (b->tt == LUA_TNUMBER && c->tt == LUA_TNUMBER) {
      ra->value.n = b->value.n - c->value.n;
      ra->tt = LUA_TNUMBER;
    } else {
      SCFA_LEAN_SAVEPC();
      (void)CallBinTmOrRaiseArithmeticTypeError(kTmSub, const_cast<TObject*>(b), L, const_cast<TObject*>(c), ra);
      SCFA_LEAN_RELOAD();
    }
  }
  SCFA_LEAN_NEXT();

op_Mul:
  {
    const TObject* const b = SCFA_LEAN_RKB();
    const TObject* const c = SCFA_LEAN_RKC();
    if (b->tt == LUA_TNUMBER && c->tt == LUA_TNUMBER) {
      ra->value.n = c->value.n * b->value.n;
      ra->tt = LUA_TNUMBER;
    } else {
      SCFA_LEAN_SAVEPC();
      (void)CallBinTmOrRaiseArithmeticTypeError(kTmMul, const_cast<TObject*>(b), L, const_cast<TObject*>(c), ra);
      SCFA_LEAN_RELOAD();
    }
  }
  SCFA_LEAN_NEXT();

op_Div:
  {
    const TObject* const b = SCFA_LEAN_RKB();
    const TObject* const c = SCFA_LEAN_RKC();
    if (b->tt == LUA_TNUMBER && c->tt == LUA_TNUMBER) {
      ra->value.n = b->value.n / c->value.n;
      ra->tt = LUA_TNUMBER;
    } else {
      SCFA_LEAN_SAVEPC();
      (void)CallBinTmOrRaiseArithmeticTypeError(kTmDiv, const_cast<TObject*>(b), L, const_cast<TObject*>(c), ra);
      SCFA_LEAN_RELOAD();
    }
  }
  SCFA_LEAN_NEXT();

op_BAnd:
op_BOr:
op_BShl:
op_BShr:
op_BXor:
  {
    const TObject* const b = SCFA_LEAN_RKB();
    const TObject* const c = SCFA_LEAN_RKC();
    if (b->tt == LUA_TNUMBER && c->tt == LUA_TNUMBER) {
      const std::int32_t left = LuaToBitwiseOperand(b->value.n);
      const std::int32_t right = LuaToBitwiseOperand(c->value.n);
      std::int32_t result = 0;
      switch (LuaGetOpcode(i)) {
      case kOpBAnd:
        result = left & right;
        break;
      case kOpBOr:
        result = left | right;
        break;
      case kOpBShl:
        result = left << right;
        break;
      case kOpBShr:
        result = static_cast<std::int32_t>(static_cast<std::uint32_t>(left) >> right);
        break;
      default:
        result = left ^ right;
        break; // kOpBXor
      }
      ra->value.n = LuaBitwiseResult(result);
      ra->tt = LUA_TNUMBER;
    } else {
      const int event = kTmBAnd + (LuaGetOpcode(i) - kOpBAnd);
      SCFA_LEAN_SAVEPC();
      (void)CallBinTmOrRaiseArithmeticTypeError(event, const_cast<TObject*>(b), L, const_cast<TObject*>(c), ra);
      SCFA_LEAN_RELOAD();
    }
  }
  SCFA_LEAN_NEXT();

op_Unm:
  {
    const TObject* operand = SCFA_LEAN_RB();
    TObject coerced{};
    if (operand->tt != LUA_TNUMBER) {
      float parsed = 0.0f;
      if (operand->tt == LUA_TSTRING && luaO_str2d(static_cast<const TString*>(operand->value.p)->str, &parsed) != 0) {
        // Unary minus is the one arithmetic operator here that still coerces a numeric string.
        coerced.value.n = parsed;
        coerced.tt = LUA_TNUMBER;
        operand = &coerced;
      } else {
        TObject secondOperand{};
        secondOperand.tt = LUA_TNIL;
        SCFA_LEAN_SAVEPC();
        (void)CallBinTmOrRaiseArithmeticTypeError(kTmUnm, const_cast<TObject*>(operand), L, &secondOperand, ra);
        SCFA_LEAN_RELOAD();
        SCFA_LEAN_NEXT();
      }
    }
    ra->value.n = -0.0f - operand->value.n;
    ra->tt = LUA_TNUMBER;
  }
  SCFA_LEAN_NEXT();

op_Not:
  ra->value.b = LuaIsFalse(SCFA_LEAN_RB()) ? 1 : 0;
  ra->tt = LUA_TBOOLEAN;
  SCFA_LEAN_NEXT();

op_Concat:
  {
    const int b = LuaGetArgB(i);
    const int c = LuaGetArgC(i);
    SCFA_LEAN_SAVEPC();
    luaV_concat(L, c - b + 1, c); // may change the stack
    SCFA_LEAN_RELOAD();
    base[LuaGetArgA(i)] = base[b];
    luaC_checkGC(L);
    SCFA_LEAN_RELOAD();
  }
  SCFA_LEAN_NEXT();

op_Jmp:
  pc += LuaGetArgSBx(i);
  SCFA_LEAN_NEXT();

op_Eq:
  {
    const TObject* const b = SCFA_LEAN_RKB();
    const TObject* const c = SCFA_LEAN_RKC();
    int equal = 0;
    // As LuaExecute (#376): luaV_equalval for every pair of one tag. Only tables and userdata can
    // reach an `__eq` tag method there.
    if (b->tt == c->tt) {
      if (b->tt == LUA_TTABLE || b->tt == LUA_TUSERDATA) {
        SCFA_LEAN_SAVEPC();
        equal = luaV_equalval(L, b, c) ? 1 : 0;
        SCFA_LEAN_RELOAD();
      } else {
        equal = luaV_equalval(L, b, c) ? 1 : 0;
      }
    }
    if (equal == LuaGetArgA(i)) {
      pc += LuaGetArgSBx(*pc) + 1;
    } else {
      ++pc; // skip the jump that follows
    }
  }
  SCFA_LEAN_NEXT();

op_Lt:
  {
    // As LuaExecute (#376): luaV_lessthan for every comparison. Two numbers never reach a tag method.
    const TObject* const b = SCFA_LEAN_RKB();
    const TObject* const c = SCFA_LEAN_RKC();
    int less = 0;
    if (b->tt == LUA_TNUMBER && c->tt == LUA_TNUMBER) {
      less = luaV_lessthan(L, b, c);
    } else {
      SCFA_LEAN_SAVEPC();
      less = luaV_lessthan(L, b, c);
      SCFA_LEAN_RELOAD();
    }
    if (less == LuaGetArgA(i)) {
      pc += LuaGetArgSBx(*pc) + 1;
    } else {
      ++pc;
    }
  }
  SCFA_LEAN_NEXT();

op_Le:
  {
    const TObject* const b = SCFA_LEAN_RKB();
    const TObject* const c = SCFA_LEAN_RKC();
    int lessEqual = 0;
    if (b->tt == LUA_TNUMBER && c->tt == LUA_TNUMBER) {
      lessEqual = luaV_lessequal(L, b, c);
    } else {
      SCFA_LEAN_SAVEPC();
      lessEqual = luaV_lessequal(L, b, c);
      SCFA_LEAN_RELOAD();
    }
    if (lessEqual == LuaGetArgA(i)) {
      pc += LuaGetArgSBx(*pc) + 1;
    } else {
      ++pc;
    }
  }
  SCFA_LEAN_NEXT();

op_Test:
  {
    StkId const value = SCFA_LEAN_RB();
    if ((LuaIsFalse(value) ? 1 : 0) == LuaGetArgC(i)) {
      ++pc;
    } else {
      *ra = *value;
      pc += LuaGetArgSBx(*pc) + 1;
    }
  }
  SCFA_LEAN_NEXT();

op_Call:
op_TailCall:
  {
    if (LuaGetArgB(i) != 0) {
      L->top = ra + LuaGetArgB(i);
    }
    const int nresults = LuaGetArgC(i) - 1;

    StkId firstResult = nullptr;
    Proto* const leanProto = (ra->tt == LUA_TFUNCTION) ? static_cast<GCObject*>(ra->value.p)->cl.l.p : nullptr;
    if (
      leanProto != nullptr && leanProto->is_vararg == 0 && &L->ci[1] != L->end_ci &&
      L->stack_last - L->top > leanProto->maxstacksize
    ) {
      // luaD_precall's Lua branch when it needs no varargs, no larger call-info array and no
      // larger stack: the same frame, the same cleared registers, the same invocation count.
      // Nothing here can read the caller's savedpc, which is set below as after luaD_precall.
      CallInfo* const ci = ++L->ci;
      ci->base = ra + 1;
      L->base = ci->base;
      ci->top = L->base + leanProto->maxstacksize;
      ci->savedpc = leanProto->code;
      ci->tailcalls = 0;
      ci->state = 0;
      ci->pc = nullptr;
      ci->reserved0 = 0;
      ci->reserved1 = 0;
      ci->reserved2 = 0;
      for (StkId slot = L->top; slot < ci->top; ++slot) {
        slot->tt = LUA_TNIL;
      }
      L->top = ci->top;
      reinterpret_cast<std::uint32_t&>(leanProto->reserved8) += 1u;
    }
#if !defined(TRACY_ENABLE)
    else if (
      ra->tt == LUA_CFUNCTION && moho::lua_LeanCCall && &L->ci[1] != L->end_ci &&
      L->stack_last - L->top > kLeanMinCStackSlots
    ) {
      // luaD_precall's C branch when it needs no larger call-info array or stack: the same frame,
      // call hook, invocation count, call gate and C-function hook, then the call.
      SCFA_LEAN_SAVEPC();
      if (moho::lua_LeanInterpreterCheck) {
        LuaLeanCheckFrame(L->ci, "call");
      }
      CallInfo* const ci = ++L->ci;
      ci->base = ra + 1;
      L->base = ci->base;
      ci->top = L->top + kLeanMinCStackSlots;
      ci->state = kLeanFrameCFunction;
      ci->savedpc = nullptr;
      ci->tailcalls = 0;
      ci->pc = nullptr;
      ci->reserved0 = 0;
      ci->reserved1 = 0;
      ci->reserved2 = 0;
      if ((G->hookmask & kHookMaskCall) != 0) {
        luaD_callhook(L, LUA_HOOKCALL, -1);
      }
      Closure* const closure = static_cast<Closure*>(L->base[-1].value.p);
      std::uint32_t& invocationsLow = reinterpret_cast<std::uint32_t&>(closure->c.upvalue_m1[0].tt);
      std::uint32_t& invocationsHigh = reinterpret_cast<std::uint32_t&>(closure->c.upvalue_m1[0].value.b);
      const std::uint32_t previousLow = invocationsLow++;
      if (invocationsLow < previousLow) {
        ++invocationsHigh;
      }
      RunLuaCallGate(closure->c.f);
      if (const LuaCFunctionCallHook hook = gLuaCFunctionCallHook; hook != nullptr) {
        hook(closure->c.f);
      }
      const int produced = closure->c.f(L);
      firstResult = L->top - produced;
    }
#endif
    else {
      SCFA_LEAN_SAVEPC();
      firstResult = luaD_precall(L, ra);
    }
    if (firstResult == nullptr) { // a Lua function: run it here
      if (LuaGetOpcode(i) == kOpCall) {
        L->ci[-1].state = kFrameCalling;
        L->ci[-1].savedpc = pc - 1; // points at this OP_CALL
      } else {
        // Tail call: slide the new frame down over the caller's, so the two share one stack level.
        StkId const callerBase = L->ci[-1].base;
        StkId const source = callerBase + LuaGetArgA(i);
        if (L->openupval != nullptr) {
          luaF_close(L, callerBase);
        }

        int moved = 0;
        while (source + moved < L->top) {
          callerBase[moved - 1] = source[moved];
          ++moved;
        }

        L->top = callerBase + moved;
        L->ci[-1].top = L->top;
        L->ci[-1].savedpc = L->ci->savedpc;
        ++L->ci[-1].tailcalls; // one more call lost to the trace
        --L->ci;
        L->base = L->ci->base;
      }
      goto callentry;
    }

    if (firstResult > L->top) { // the C function yielded
      L->ci[-1].state = kFrameSuspended;
      L->ci[-1].savedpc = pc;
      if constexpr (kCheck) {
        L->ci[-1].reserved3 = static_cast<std::int32_t>(pc - cl->p->code) + 1; // savedpc is the next one now
      }
      G->lstate = previousActiveThread;
      return nullptr;
    }

    luaD_poscall(L, nresults, firstResult);
    if (nresults >= 0) {
      L->top = L->ci->top;
    }
    SCFA_LEAN_RELOAD();
  }
  SCFA_LEAN_NEXT();

op_Return:
  {
    CallInfo* const caller = &L->ci[-1];
    const int b = LuaGetArgB(i);
    if (b != 0) {
      L->top = ra + b - 1;
    }
    if (L->openupval != nullptr) {
      SCFA_LEAN_SAVEPC();
      luaF_close(L, base);
    }
    L->ci->savedpc = pc;

    if (caller->state != kFrameCalling) {
      // Whoever called in was C code, so hand the results back.
      G->lstate = previousActiveThread;
      return ra;
    }

    // The caller is Lua and is waiting at its OP_CALL: finish the call and resume it here.
    const int nresults = LuaGetArgC(*caller->savedpc) - 1;
    luaD_poscall(L, nresults, ra);
    if (nresults >= 0) {
      L->top = L->ci->top;
    }
    L->ci->state = kFrameRunning;
    ++L->ci->savedpc; // step past the OP_CALL
    goto retentry;
  }

op_ForLoop:
  {
    if (ra->tt != LUA_TNUMBER) {
      SCFA_LEAN_SAVEPC();
      luaG_runerror(L, "`for' initial value must be a number");
    }
    if (ra[1].tt != LUA_TNUMBER) {
      float parsed = 0.0f;
      if (ra[1].tt != LUA_TSTRING || luaO_str2d(static_cast<const TString*>(ra[1].value.p)->str, &parsed) == 0) {
        SCFA_LEAN_SAVEPC();
        luaG_runerror(L, "`for' limit must be a number");
      }
      ra[1].value.n = parsed;
      ra[1].tt = LUA_TNUMBER;
    }
    if (ra[2].tt != LUA_TNUMBER) {
      float parsed = 0.0f;
      if (ra[2].tt != LUA_TSTRING || luaO_str2d(static_cast<const TString*>(ra[2].value.p)->str, &parsed) == 0) {
        SCFA_LEAN_SAVEPC();
        luaG_runerror(L, "`for' step must be a number");
      }
      ra[2].value.n = parsed;
      ra[2].tt = LUA_TNUMBER;
    }

    const float step = ra[2].value.n;
    const float limit = ra[1].value.n;
    const float index = ra->value.n + step;
    if ((step > 0.0f) ? (index <= limit) : (index >= limit)) {
      pc += LuaGetArgSBx(i); // jump back to the body
      ra->value.n = index;
    }
  }
  SCFA_LEAN_NEXT();

op_TForLoop:
  {
    const int nvar = LuaGetArgC(i) + 1;
    StkId callBase = ra + nvar + 2;
    callBase[0] = ra[0];
    callBase[1] = ra[1];
    callBase[2] = ra[2];
    L->top = callBase + 3; // iterator + state + control
    SCFA_LEAN_SAVEPC();
    if (!LuaInlineNextCall(L, callBase, nvar)) {
      (void)luaD_call(L, callBase, nvar);
    }

    L->top = L->ci->top;
    // the call may have moved the stack, so find the slots again
    SCFA_LEAN_RELOAD();
    callBase = base + LuaGetArgA(i) + 2;
    for (int slot = nvar - 1; slot >= 0; --slot) {
      callBase[slot] = callBase[slot + nvar];
    }

    if (callBase->tt != LUA_TNIL) {
      pc += LuaGetArgSBx(*pc) + 1; // go round again
    } else {
      ++pc; // control variable is nil: leave the loop
    }
  }
  SCFA_LEAN_NEXT();

op_TForPrep:
  if (ra->tt == LUA_TTABLE) {
    // `for x in t' is shorthand for `for x in next, t'.
    ra[1].tt = LUA_TTABLE;
    ra[1].value.p = ra->value.p;
    SCFA_LEAN_SAVEPC();
    TString* const nextName = luaS_newlstr(L, "next", 4u);
    *ra = *luaH_getstr(static_cast<Table*>(L->_gt.value.p), nextName);
  } else if (!IsCallableTag(ra->tt)) {
    SCFA_LEAN_SAVEPC();
    luaG_typeerror(L, ra, "loop over");
  }
  pc += LuaGetArgSBx(i);
  SCFA_LEAN_NEXT();

op_SetList:
op_SetListO:
  {
    if (ra->tt != LUA_TTABLE) {
      // As LuaExecute: only a table constructor emits these.
      SCFA_LEAN_SAVEPC();
      G->lstate = previousActiveThread;
      return nullptr;
    }

    Table* const table = static_cast<Table*>(ra->value.p);
    const int bc = LuaGetArgBx(i);
    int n = 0;
    if (LuaGetOpcode(i) == kOpSetList) {
      n = (bc & static_cast<int>(kLuaFieldsPerFlushM1)) + 1;
    } else {
      n = static_cast<int>(L->top - ra) - 1; // the open call's results
      L->top = L->ci->top;
    }

    SCFA_LEAN_SAVEPC();
    const int batchBase = bc & ~static_cast<int>(kLuaFieldsPerFlushM1);
    for (; n > 0; --n) {
      *luaH_setnum(L, table, batchBase + n) = ra[n];
      LuaTableWritten(table); // lua_GcCleanLists: the barrier below, which also marks it, is skipped without it
      // The barrier does nothing without the incremental collector.
      if (moho::lua_IncrementalGC) {
        scfa_lua51_gc_barrier_back(L, table); // Lua 5.1.5 lvm.c: OP_SETLIST
      }
    }
  }
  SCFA_LEAN_NEXT();

op_Close:
  SCFA_LEAN_SAVEPC();
  luaF_close(L, ra);
  SCFA_LEAN_NEXT();

op_Closure:
  {
    SCFA_LEAN_SAVEPC(); // before the pseudo-instructions below move pc
    Proto* const proto = cl->p->p[LuaGetArgBx(i)];
    const int nups = proto->nups;
    Closure* const closure = luaF_newLclosure(L, nups, &cl->g);
    closure->l.p = proto;

    // Each upvalue is described by one pseudo-instruction following the OP_CLOSURE: either
    // GETUPVAL to share the enclosing closure's, or MOVE to capture a local.
    for (int up = 0; up < nups; ++up, ++pc) {
      const int index = LuaGetArgB(*pc);
      closure->l.upvals[up] = (LuaGetOpcode(*pc) == kOpGetUpval) ? cl->upvals[index] : luaF_findupval(L, base + index);
      // The barrier does nothing without the incremental collector.
      if (moho::lua_IncrementalGC) {
        scfa_lua51_gc_barrier_f(L, valtogco(closure), valtogco(closure->l.upvals[up])); // Lua 5.1.5 lvm.c: OP_CLOSURE
      }
    }

    ra->tt = static_cast<int>(closure->l.tt);
    ra->value.p = closure;
    luaC_checkGC(L);
    SCFA_LEAN_RELOAD();
  }
  SCFA_LEAN_NEXT();

op_Default:
  SCFA_LEAN_NEXT();

#undef SCFA_LEAN_RELOAD
#undef SCFA_LEAN_NEXT
#undef SCFA_LEAN_RKC
#undef SCFA_LEAN_RKB
#undef SCFA_LEAN_RB
#undef SCFA_LEAN_SAVEPC
}
} // extern "C++"
