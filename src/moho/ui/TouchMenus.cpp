// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
// Added in our engine implementation (issue #480): what FAF's UI and the touch layer tell each other about the fingers
// in the menus (TouchMenus.h, docs/playing/TOUCH_CONTROLS.md "Fingers as a mouse"). FAF's Lua says whose a game's
// fingers are and the HUD's factor, and the layer hears of it in a task of its own (SetListener) and reads what is new.
// A finger that scrolls asks what list is under it, and the list takes its drag on the main thread, where FAF's lists
// live, in the order of the rest of the input.

#include "moho/ui/TouchMenus.h"

#include <atomic>
#include <cstdint>
#include <cstring>
#include <exception>
#include <mutex>
#include <vector>

#include "scfa/core/utils/Logging.h"
#include "moho/lua/CScrLuaBinder.h"
#include "moho/ui/TouchTaskPlaces.h"
#include "moho/ui/UiPrivate.h"
#include "platform/sdl/TouchSdl.h"
#include "platform/touch/ListDrag.h"

// The window system's touch host (src/platform/sdl/TouchSdl.h).
namespace host = platform::window::touch;

namespace
{
  using moho::touch::task::Argument;

  // --- The touch layer --------------------------------------------------------------------------

  /// Who hears what is new (moho::touch::menus::SetListener).
  std::atomic<void (*)()> gHeard{nullptr};

  void HeardTask(
    const Argument
  )
  {
    if (void (*const heard)() = gHeard.load()) {
      heard();
    }
  }

  /// The layer reads what is new in a task of its own, after the task or the Lua that has it.
  void TellLayer()
  {
    host::RunNewestOnGameThread(&HeardTask, 0);
  }

  // --- What FAF's Lua declares ------------------------------------------------------------------

  /// Whether a game's fingers are the menus': each game's UI says it as it is made (gamemain.lua's hook).
  std::atomic<bool> gMenuFingers{true};
  /// The session's UI factor, for Griff's handle; 0: nothing has said yet.
  std::atomic<float> gHudFactor{0};
  /// Flat `(left, top, right, bottom)` boxes of open in-game dialogs/panels whose touches use menu fingers.
  std::mutex gMenuBoxesMutex;
  std::vector<float> gMenuBoxes;

  int SetFingers(
    lua_State* const lua
  )
  {
    {
      const std::lock_guard<std::mutex> lock(gMenuBoxesMutex);
      gMenuBoxes.clear();
    }
    const bool menu = lua_toboolean(lua, 1) != 0;
    if (gMenuFingers.exchange(menu) != menu) {
      TellLayer();
    }
    return 0;
  }

  int SetHud(
    lua_State* const lua
  )
  {
    gHudFactor.store(static_cast<float>(lua_tonumber(lua, 1)));
    return 0;
  }

  int SetMenuBoxes(
    lua_State* const lua
  )
  {
    const int count = lua_gettop(lua);
    const int usable = (count / 4) * 4;
    std::vector<float> boxes;
    boxes.reserve(static_cast<std::size_t>(usable));
    for (int i = 1; i <= usable; ++i) {
      boxes.push_back(static_cast<float>(lua_tonumber(lua, i)));
    }
    const std::lock_guard<std::mutex> lock(gMenuBoxesMutex);
    gMenuBoxes.swap(boxes);
    return 0;
  }

  moho::CScrLuaBinder gSetFingersBinder(
    moho::SCR_UserLuaInitSet(),
    "Touch_SetFingers",
    &SetFingers,
    nullptr,
    "<global>",
    "Touch_SetFingers(menu) - whether this game's touch screen fingers act as in the menus (a tap clicks, a drag "
    "scrolls a list), as for a game shown behind the menus, or as in a game. Outside a game they act as in the menus. "
    "Engine addition (issue #480)."
  );
  moho::CScrLuaBinder gSetHudBinder(
    moho::SCR_UserLuaInitSet(),
    "Touch_SetHud",
    &SetHud,
    nullptr,
    "<global>",
    "Touch_SetHud(factor) - the UI factor of the session's HUD, by which the touch scheme Griff sizes its handle. "
    "Engine addition (issue #480)."
  );
  moho::CScrLuaBinder gSetMenuBoxesBinder(
    moho::SCR_UserLuaInitSet(),
    "Touch_SetMenuBoxes",
    &SetMenuBoxes,
    nullptr,
    "<global>",
    "Touch_SetMenuBoxes(left, top, right, bottom, ...) - screen-pixel boxes of open in-game dialogs and panels whose "
    "touch gestures use menu fingers (tap, slider drag, scroll/fling) instead of game fingers."
  );

  // --- The controls -----------------------------------------------------------------------------

  [[nodiscard]] moho::CMauiControl* InputRoot()
  {
    moho::CMauiControl* const capture = ResolveTopInputCaptureControl();
    if (capture != nullptr) {
      return capture;
    }
    return moho::g_UIManager != nullptr && !moho::g_UIManager->mFrames.Empty() ? moho::g_UIManager->mFrames[0].get()
                                                                               : nullptr;
  }

  [[nodiscard]] moho::CMauiControl* ControlAt(
    const float x,
    const float y
  )
  {
    moho::CMauiControl* const root = InputRoot();
    return root != nullptr ? moho::CMauiControl::GetTopmostControl(root, x, y) : nullptr;
  }

  /// Whether it has anywhere to go: some of FAF's lists say that they scroll whatever they hold, and an ItemList is the
  /// engine's, whose Lua answers IsScrollable with Control's false.
  [[nodiscard]] bool Scrolls(
    moho::CMauiControl* const control
  )
  {
    if (dynamic_cast<moho::CMauiItemList*>(control) == nullptr && !control->IsScrollable(moho::MSA_Vert)) {
      return false;
    }
    const moho::SMauiScrollValues values = control->GetScrollValues(moho::MSA_Vert);
    return values.mMaxRange > values.mMaxVisible || values.mMinVisible > values.mMinRange;
  }

  /// The first thing that scrolls from this control up, and for a scroll bar what it scrolls.
  [[nodiscard]] moho::CMauiControl* ScrollableFrom(
    moho::CMauiControl* control
  )
  {
    for (; control != nullptr; control = control->GetParent()) {
      if (auto* const bar = dynamic_cast<moho::CMauiScrollbar*>(control)) {
        moho::CMauiControl* const scrolled = bar->mScrollable.GetObjectPtr();
        if (scrolled != nullptr && Scrolls(scrolled)) {
          return scrolled;
        }
      }
      if (Scrolls(control)) {
        return control;
      }
    }
    return nullptr;
  }

  // --- A finger on a list -----------------------------------------------------------------------

  using moho::touch::menus::kList;
  using moho::touch::menus::kNoList;
  using moho::touch::menus::kNotKnownYet;
  using moho::touch::menus::kWheel;

  /// The serial of the finger that has asked last, and the answer with the serial it is for.
  std::atomic<std::uint32_t> gListSerial{0};
  std::atomic<std::uint64_t> gListAnswer{0};
  std::uint32_t gListAppliedSerial = 0;
  moho::WeakPtr<moho::CMauiControl> gList;
  platform::touch::list_drag::ListDrag gListDrag;
  bool gListSmooth = false;
  /// Whether the finger that asked last has stopped a glide (FingerStoppedList).
  bool gListStopped = false;

  [[nodiscard]] Argument PackSerialFloat(
    const std::uint32_t serial,
    const float value
  )
  {
    std::uint32_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    return static_cast<Argument>(serial) << 32 | static_cast<Argument>(bits);
  }

  [[nodiscard]] float UnpackFloat(
    const Argument packed
  )
  {
    const auto bits = static_cast<std::uint32_t>(packed & 0xFFFFFFFFU);
    float value = 0;
    std::memcpy(&value, &bits, sizeof(value));
    return value;
  }

  [[nodiscard]] bool HasScrollTouch(
    moho::CMauiControl* const control
  )
  {
    if (control == nullptr) {
      return false;
    }
    LuaPlus::LuaObject script{};
    control->FindScript(&script, "ScrollTouch");
    return static_cast<bool>(script);
  }

  /// On the main thread: what list a finger that has come down here would scroll.
  void LookForList(
    const Argument place
  )
  {
    gListDrag = platform::touch::list_drag::ListDrag{};
    moho::CMauiControl* list = nullptr;
    bool smooth = false;
    int answer = kNoList;
    try {
      moho::CMauiControl* const under = ControlAt(
        static_cast<float>(moho::touch::task::Coordinate(place, 0)),
        static_cast<float>(moho::touch::task::Coordinate(place, 1))
      );
      list = ScrollableFrom(under);
      smooth = HasScrollTouch(list);
      answer = list != nullptr ? kList : under != nullptr ? kWheel : kNoList;
    } catch (const std::exception& exception) {
      scfa::Warnf("Touch: %s", exception.what());
    }
    const auto serial = static_cast<std::uint32_t>(place >> 32);
    gListAppliedSerial = serial;
    gList.ResetFromObject(list);
    gListSmooth = smooth;
    gListStopped = false;
    if (smooth) {
      try {
        gListStopped = list->RunScriptStringBool("ScrollTouch", "stop");
      } catch (const std::exception& exception) {
        scfa::Warnf("Touch: %s", exception.what());
      }
    }
    gListAnswer.store(static_cast<std::uint64_t>(serial) << 8 | static_cast<std::uint64_t>(answer));
    TellLayer();
  }

  /// On the main thread: this much of a finger's drag, packed with its list serial; stale gestures are ignored.
  void ScrollList(
    const Argument packed
  )
  {
    if (static_cast<std::uint32_t>(packed >> 32) != gListAppliedSerial) {
      return;
    }
    const float drag = UnpackFloat(packed);
    try {
      if (moho::CMauiControl* const list = gList.GetObjectPtr()) {
        if (gListSmooth) {
          list->RunScriptStringNum("ScrollTouch", "drag", drag);
          return;
        }
        const moho::SMauiScrollValues values = list->GetScrollValues(moho::MSA_Vert);
        const float lines = values.mMaxVisible - values.mMinVisible;
        const float height =
          list->Layout(moho::CMauiControl::kLayoutBottom) - list->Layout(moho::CMauiControl::kLayoutTop);
        if (lines > 0 && height > 0) {
          (void)gListDrag.Take(
            drag,
            platform::touch::list_drag::Position{
              values.mMinRange, values.mMaxRange, values.mMinVisible, values.mMaxVisible
            },
            height / lines,
            [list, &values](const int by) {
            list->ScrollLines(moho::MSA_Vert, static_cast<float>(by));
            return static_cast<int>(list->GetScrollValues(moho::MSA_Vert).mMinVisible - values.mMinVisible);
          }
          );
        }
      }
    } catch (const std::exception& exception) {
      scfa::Warnf("Touch: %s", exception.what());
    }
  }

  /// On the main thread: the scroll ended at `packed` velocity (picture pixels/s downward) with its list serial.
  void FlingList(
    const Argument packed
  )
  {
    if (static_cast<std::uint32_t>(packed >> 32) != gListAppliedSerial || !gListSmooth) {
      return;
    }
    const float velocity = UnpackFloat(packed);
    try {
      if (moho::CMauiControl* const list = gList.GetObjectPtr()) {
        list->RunScriptStringNum("ScrollTouch", "fling", velocity);
      }
    } catch (const std::exception& exception) {
      scfa::Warnf("Touch: %s", exception.what());
    }
  }
} // namespace

void moho::touch::menus::SetListener(
  void (*const heard)()
)
{
  gHeard.store(heard);
}

bool moho::touch::menus::OnScrollBar(
  const float x,
  const float y
)
{
  try {
    return dynamic_cast<moho::CMauiScrollbar*>(ControlAt(x, y)) != nullptr;
  } catch (const std::exception& exception) {
    scfa::Warnf("Touch: %s", exception.what());
    return false;
  }
}

bool moho::touch::menus::FingerStoppedList()
{
  return gListStopped;
}

bool moho::touch::menus::InMenuBox(
  const float x,
  const float y
)
{
  const std::lock_guard<std::mutex> lock(gMenuBoxesMutex);
  for (std::size_t i = 0; i + 3 < gMenuBoxes.size(); i += 4) {
    if (x >= gMenuBoxes[i] && x <= gMenuBoxes[i + 2] && y >= gMenuBoxes[i + 1] && y <= gMenuBoxes[i + 3]) {
      return true;
    }
  }
  return false;
}

bool moho::touch::menus::MenuFingers()
{
  return gMenuFingers.load();
}

float moho::touch::menus::HudFactor()
{
  return gHudFactor.load();
}

void moho::touch::menus::LookForList(
  const int x,
  const int y
)
{
  const std::uint32_t serial = gListSerial.fetch_add(1) + 1;
  host::RunOnGameThread(&::LookForList, moho::touch::task::Places(x, y) | static_cast<Argument>(serial) << 32);
}

int moho::touch::menus::ListAnswer()
{
  const std::uint64_t answer = gListAnswer.load();
  return static_cast<std::uint32_t>(answer >> 8) == gListSerial.load() ? static_cast<int>(answer & 0xFFU)
                                                                       : kNotKnownYet;
}

void moho::touch::menus::ScrollList(
  const float drag
)
{
  host::RunOnGameThread(&::ScrollList, PackSerialFloat(gListSerial.load(), drag));
}

void moho::touch::menus::FlingList(
  const float velocity
)
{
  host::RunOnGameThread(&::FlingList, PackSerialFloat(gListSerial.load(), velocity));
}
