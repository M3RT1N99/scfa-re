// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
#include "moho/ui/UiPrivate.h"
#include "moho/ui/UserQueueReorder.h"
#include "moho/unit/core/UserUnit.h"
#include "moho/console/CConCommand.h"
#include "moho/lua/CScrLuaObjectFactory.h"
#include "moho/sim/PlannedFactoryProxy.h"
#include "moho/sim/UserArmy.h"
#include "platform/NanSign.h"
#include <utility>
#include <chrono>
#include <unordered_map>
#include <vector>
#include "moho/render/d3d/RD3DTextureResource.h"
#include "moho/resource/ResourceManager.h"
#include "moho/serialization/PrefetchHandleBase.h"

#include "platform/Window.h"

#include <atomic>
#include <exception>

#include "moho/ui/TouchWorldView.h"
#include "platform/sdl/TouchSdl.h"
#include "platform/touch/TapTarget.h"

// Added in our engine implementation (issue #480): placing a building by finger (CUIWorldView::HandleEvent), and what
// the touch controls ask about the world view (TouchWorldView.h).
namespace
{
  namespace tap_target = platform::touch::tap_target;

  std::atomic<bool> sPlacingBuilding{false};
  std::atomic<bool> sGamePlaying{false};
  std::atomic<moho::CUIWorldView*> sMainWorldView{nullptr};

  /** What UI_SetCursorPull said. */
  struct CursorPull
  {
    float reach = 0;
    bool enemies = false;
    bool wrecks = false;
  };

  CursorPull sCursorPull;

  /** Whether this pulls the cursor: an enemy's unit, or a wreck, which FAF's script class for one tells from the map's
   * trees and rocks. */
  [[nodiscard]] bool PullsCursor(
    const moho::UserEntity& entity,
    const moho::UserArmy* const focusArmy
  )
  {
    if (entity.IsUserUnit() != nullptr) {
      return sCursorPull.enemies && focusArmy != nullptr && entity.mArmy != nullptr &&
        focusArmy->IsEnemy(static_cast<std::uint32_t>(entity.mArmy->mArmyIndex));
    }
    const moho::REntityBlueprint* const blueprint = entity.mParams.mBlueprint;
    return sCursorPull.wrecks && blueprint != nullptr && blueprint->mScriptClass == "Wreckage";
  }

  /** What the world's next press would be for, if anything: an order, a ping, a building. Ask only with a world view
   * up. */
  [[nodiscard]] fa::string CommandMode()
  {
    moho::UICommandModeData commandMode{};
    moho::UI_GetCommandMode(commandMode);
    return commandMode.mMode;
  }

  [[nodiscard]] bool IsPlacingBuilding()
  {
    const fa::string mode = CommandMode();
    return mode == "build" || mode == "buildanchored";
  }

  /**
   * The world view a press on this control comes to: a press goes on to the parents, past what does not take it, such
   * as a marker on the map.
   */
  [[nodiscard]] moho::CUIWorldView* WorldViewOf(
    moho::CMauiControl* control
  )
  {
    for (; control != nullptr; control = control->GetParent()) {
      if (moho::CUIWorldView* const view = dynamic_cast<moho::CUIWorldView*>(control)) {
        return view;
      }
    }
    return nullptr;
  }

  [[nodiscard]] tap_target::Box BoxOf(
    moho::CMauiControl* const control
  )
  {
    return tap_target::Box{
      control->Layout(moho::CMauiControl::kLayoutLeft),
      control->Layout(moho::CMauiControl::kLayoutTop),
      control->Layout(moho::CMauiControl::kLayoutRight),
      control->Layout(moho::CMauiControl::kLayoutBottom)
    };
  }

  /**
   * A window's title or one of its resize edges (lua/maui/window.lua names them so). They take a drag, and a press that
   * moves nothing does no more than save the window's place, which then counts as the place the user chose.
   */
  [[nodiscard]] bool IsWindowHandle(
    moho::CMauiControl* const control
  )
  {
    const moho::CMauiControl* const parent = control->GetParent();
    return control->mDebugName == "window title group" ||
      (parent != nullptr && parent->mDebugName == "window resize group");
  }

  /** A finger's press can act on it: one of the engine's, or by its handlers in Lua (tap_target::ActsOnAPress). */
  [[nodiscard]] bool IsLive(
    moho::CMauiControl* const control,
    const LuaPlus::LuaObject& plainHandler
  )
  {
    if (
      dynamic_cast<moho::CMauiItemList*>(control) != nullptr || dynamic_cast<moho::CMauiEdit*>(control) != nullptr ||
      dynamic_cast<moho::CMauiScrollbar*>(control) != nullptr
    ) {
      return true;
    }
    LuaPlus::LuaObject handler;
    LuaPlus::LuaObject wrapped;
    control->FindScript(&handler, "HandleEvent");
    control->FindScript(&wrapped, "oldHandleEvent");
    return !IsWindowHandle(control) && tap_target::ActsOnAPress(handler, wrapped, plainHandler);
  }

  /** Whether `part` is `whole` or lies within it. */
  [[nodiscard]] bool IsPartOf(
    moho::CMauiControl* part,
    const moho::CMauiControl* const whole
  )
  {
    for (; part != nullptr; part = part->GetParent()) {
      if (part == whole) {
        return true;
      }
    }
    return false;
  }
} // namespace

namespace moho
{
  bool ren_BuildGhostsPerBeat = true;
  bool ren_BuildGhostPrefetch = true;

  namespace
  {
    TConVar<bool> gTConVar_ren_BuildGhostPrefetch(
      "ren_BuildGhostPrefetch",
      "A planned building's ghost appears once a worker has read its textures (1, the default), instead of reading and "
      "unpacking them in the frame that first draws it (0).",
      &ren_BuildGhostPrefetch
    );

    TConVar<bool> gTConVar_ren_BuildGhostsPerBeat(
      "ren_BuildGhostsPerBeat",
      "The ghosts at queued build orders are rebuilt once per sim beat (1, the default), or for each view of each "
      "frame as in the original (0). Read each frame.",
      &ren_BuildGhostsPerBeat
    );
  } // namespace

  bool UI_PlacingBuilding() noexcept
  {
    return sPlacingBuilding.load();
  }

  bool UI_GamePlaying() noexcept
  {
    return sGamePlaying.load();
  }

  bool UI_WorldViewAt(
    const float x,
    const float y
  )
  {
    CMauiControl* root = ResolveTopInputCaptureControl();
    if (root == nullptr && sMainWorldView.load() != nullptr) {
      root = sMainWorldView.load()->GetRootFrame();
    }
    if (root == nullptr) {
      return false;
    }
    return WorldViewOf(CMauiControl::GetTopmostControl(root, x, y)) != nullptr;
  }

  bool UI_GhostWaitsAt(
    const float x,
    const float y
  )
  {
    // The menus' Lua has no command mode to ask.
    return sMainWorldView.load() != nullptr && IsPlacingBuilding() && UI_WorldViewAt(x, y);
  }

  bool UI_TapTarget(
    const float x,
    const float y,
    const float reach,
    const float smallSide,
    float* const targetX,
    float* const targetY
  )
  {
    *targetX = x;
    *targetY = y;
    try {
      CMauiControl* root = ResolveTopInputCaptureControl();
      if (root == nullptr && g_UIManager != nullptr && !g_UIManager->mFrames.Empty()) {
        root = g_UIManager->mFrames[0].get();
      }
      if (root == nullptr) {
        return true;
      }
      const LuaPlus::LuaObject plainHandler =
        SCR_Import(root->mLuaObj.GetActiveState(), "/lua/maui/control.lua")["Control"]["HandleEvent"];

      // On the minimap, or with a command mode armed, which wants that very place, the tap clicks where it landed; so
      // it does on what a finger can act on that is not small.
      CMauiControl* const top = CMauiControl::GetTopmostControl(root, x, y);
      if (CUIWorldView* const view = WorldViewOf(top)) {
        if (view->IsMiniMap() || !CommandMode().empty()) {
          return true;
        }
      } else if (top != nullptr && IsLive(top, plainHandler) && !BoxOf(top).IsSmall(smallSide)) {
        return true;
      }
      tap_target::Nearest<CMauiControl> nearest(x, y, reach, smallSide);
      for (CMauiControl* control = root; control != nullptr; control = control->DepthFirstSuccessor(root)) {
        // Nobody aims at what cannot be seen, such as an unused panel that stands there faded out.
        if (control->IsHidden() || control->IsHitTestDisabled() || control->GetAlpha() <= 0) {
          continue;
        }
        // Its Top and Bottom only where it may be the one, as the engine's own hit test reads them (Nearest::MayWant).
        const float left = control->Layout(moho::CMauiControl::kLayoutLeft);
        const float right = control->Layout(moho::CMauiControl::kLayoutRight);
        if (!nearest.MayWant(left, right)) {
          continue;
        }
        const tap_target::Box box{
          left,
          control->Layout(moho::CMauiControl::kLayoutTop),
          right,
          control->Layout(moho::CMauiControl::kLayoutBottom)
        };
        if (nearest.Wants(box) && IsLive(control, plainHandler)) {
          // What a press there finds has to be it or a part of it, not what lies over it.
          const tap_target::Place pixel = box.NearestPixel(x, y);
          if (IsPartOf(CMauiControl::GetTopmostControl(root, pixel.x, pixel.y), control)) {
            nearest.Take(control, box);
          }
        }
      }
      if (nearest.Best() != nullptr) {
        const tap_target::Place target = nearest.Target();
        *targetX = target.x;
        *targetY = target.y;
        return true;
      }
      return top == nullptr || !IsWindowHandle(top);
    } catch (const std::exception& exception) {
      scfa::Warnf("UI_TapTarget: %s", exception.what());
      return true;
    }
  }
} // namespace moho

namespace
{
  // FAF community binary-patch addition (see CMauiControl::SetCustomRender).
  constexpr const char* kCUIWorldViewSetCustomRenderHelpText = "WorldView:SetCustomRender(bool)";
  constexpr const char* kCUIWorldViewGetScreenPosHelpText = "(vector2f|nil) = GetScreenPos(unit)";
  constexpr const char* kAddBlinkyBoxHelpText = "AddBlinkyBox(entityId, onTime, offTime, totalTime)";
  constexpr const char* kAddCommandFeedbackBlipHelpText = "AddCommandFeedbackBlip(meshInfoTable, duration)";
  constexpr const char* kCUIWorldViewCameraResetHelpText = "moho.UIWorldView:Reset()";
  constexpr const char* kCUIWorldViewGetsGlobalCameraCommandsHelpText =
    "moho.UIWorldView:GetsGlobalCameraCommands(bool getsCommands)";
  constexpr const char* kCUIWorldViewGetRightMouseButtonOrderHelpText =
    "string moho.UIWorldView:GetRightMouseButtonOrder()";
  constexpr const char* kCUIWorldViewSetCartographicHelpText = "SetCartographic(bool)";
  constexpr const char* kCUIWorldViewIsCartographicHelpText = "bool IsCartographic()";
  constexpr const char* kCUIWorldViewEnableResourceRenderingHelpText = "EnableResourceRendering(bool)";
  constexpr const char* kCUIWorldViewIsResourceRenderingEnabledHelpText = "bool IsResourceRenderingEnabled()";
  constexpr const char* kCUIWorldViewUnlockInputHelpText = "UnlockInput(camera)";
  constexpr const char* kCUIWorldViewLockInputHelpText = "LockInput(camera)";
  constexpr const char* kCUIWorldViewIsInputLockedHelpText = "IsInputLocked(camera)";
  constexpr const char* kCUIWorldViewSetHighlightEnabledHelpText = "SetHighlightEnabled(bool)";
  constexpr const char* kCUIWorldViewZoomScaleHelpText =
    "ZoomScale(x, y, wheelRot, wheelDelta) - cause the world to zoom based on wheel rotation event";
  constexpr const char* kUnProjectHelpText = "VECTOR3 UnProject(self,VECTOR2)";
  constexpr const char* kCUIWorldViewProjectHelpText =
    "VECTOR2 Project(self,VECTOR3) - given a point in world space, projects the point to control space";
  constexpr const char* kCUIWorldViewHasHighlightCommandHelpText = "bool moho.UIWorldView:HasHighlightCommand()";
  constexpr const char* kCUIWorldShowConvertToPatrolCursorHelpText =
    "bool moho.UIWorldView:ShowConvertToPatrolCursor()";

  /**
   * Converts one normalized device coordinate point into viewport pixel space
   * and floors X/Y lanes to match Lua-facing screen position semantics.
   */
  [[nodiscard]] moho::math::Vector3f ProjectNormalizedScreenPointToViewportFloor(
    const moho::math::Vector2f& normalizedPoint,
    const float viewportWidth,
    const float viewportHeight
  ) noexcept
  {
    moho::math::Vector3f screenPoint{};
    screenPoint.x = std::floor(((normalizedPoint.x - -1.0f) * viewportWidth) * 0.5f);
    screenPoint.y = std::floor(((-viewportHeight * (normalizedPoint.y - -1.0f)) * 0.5f) + viewportHeight);
    screenPoint.z = 0.0f;
    return screenPoint;
  }
} // namespace

// --- FAF community binary-patch addition: WorldView:SetCustomRender. No
// As there: the argument count error names "SetCustomRender", the flag is any
// Lua value taken by truthiness (`lua_toboolean`), and nothing is returned.

int moho::cfunc_CUIWorldViewSetCustomRender(
  lua_State* const luaContext
)
{
  return cfunc_CUIWorldViewSetCustomRenderL(ResolveBindingState(luaContext));
}

moho::CScrLuaInitForm* moho::func_CUIWorldViewSetCustomRender_LuaFuncDef()
{
  static CScrLuaBinder binder(
    moho::SCR_UserLuaInitSet(),
    "SetCustomRender",
    &moho::cfunc_CUIWorldViewSetCustomRender,
    &moho::CScrLuaMetatableFactory<moho::CUIWorldView>::Instance(),
    "CUIWorldView",
    kCUIWorldViewSetCustomRenderHelpText
  );
  return &binder;
}

int moho::cfunc_CUIWorldViewSetCustomRenderL(
  LuaPlus::LuaState* const state
)
{
  moho::SCR_ExpectExactArgs(state, 2, "SetCustomRender");

  LuaPlus::LuaObject worldViewObject(LuaPlus::LuaStackObject(state, 1));
  CUIWorldView* const worldView = SCR_FromLua_CUIWorldView(worldViewObject, state);
  if (worldView == nullptr) {
    return 0;
  }

  worldView->SetCustomRender(lua_toboolean(state->m_state, 2) != 0);
  return 0;
}

// --- FAF community binary-patch addition: WorldView:ProjectMultiple.
// block -- it ships only via FA-Binary-Patches (section/WorldView.cpp, registered on
// class "CUIWorldView"). Each vector is read as the patch's `ToVector` does: a
// non-table is the zero vector, otherwise raw [1], [2], [3] through lua_tonumber.

int moho::cfunc_CUIWorldViewProjectMultiple(
  lua_State* const luaContext
)
{
  return cfunc_CUIWorldViewProjectMultipleL(ResolveBindingState(luaContext));
}

moho::CScrLuaInitForm* moho::func_CUIWorldViewProjectMultiple_LuaFuncDef()
{
  static CScrLuaBinder binder(
    moho::SCR_UserLuaInitSet(),
    "ProjectMultiple",
    &moho::cfunc_CUIWorldViewProjectMultiple,
    &moho::CScrLuaMetatableFactory<moho::CUIWorldView>::Instance(),
    "CUIWorldView",
    "WorldView:ProjectMultiple(vectors)"
  );
  return &binder;
}

int moho::cfunc_CUIWorldViewProjectMultipleL(
  LuaPlus::LuaState* const state
)
{
  lua_State* const L = state->m_state;
  moho::SCR_ExpectExactArgs(state, 2, "ProjectMultiple");
  if (!lua_istable(L, 2)) {
    luaL_argerror(L, 2, "A table is expected.");
  }

  LuaPlus::LuaObject worldViewObject(LuaPlus::LuaStackObject(state, 1));
  CUIWorldView* const worldView = SCR_FromLua_CUIWorldView(worldViewObject, state);
  if (worldView == nullptr) {
    return 0;
  }
  moho::CameraImpl* const camera = worldView->GetCamera();
  if (camera == nullptr) {
    return 0;
  }
  const GeomCamera3& view = camera->CameraGetView();

  const auto readVector = [L](const int index) {
    moho::math::Vector3f vector{0.0f, 0.0f, 0.0f};
    if (lua_istable(L, index)) {
      float* const components[3] = {&vector.x, &vector.y, &vector.z};
      for (int component = 0; component < 3; ++component) {
        lua_rawgeti(L, index, component + 1);
        *components[component] = static_cast<float>(lua_tonumber(L, -1));
        lua_pop(L, 1);
      }
    }
    return vector;
  };

  // Every key of the input keeps its key in the result, with a plain {x, y} value.
  lua_newtable(L);
  const int resultIndex = lua_gettop(L);
  lua_pushnil(L);
  while (lua_next(L, 2) != 0) {
    const moho::math::Vector2f screen = view.Project(readVector(lua_gettop(L)));
    lua_pushvalue(L, -2);
    lua_newtable(L);
    lua_pushnumber(L, screen.x);
    lua_rawseti(L, -2, 1);
    lua_pushnumber(L, screen.y);
    lua_rawseti(L, -2, 2);
    lua_rawset(L, resultIndex);
    lua_pop(L, 1);
  }
  return 1;
}

// --- Added in our engine implementation (`ui_TransportPreOrders`): WorldView:IsInView(position).
// `Project` divides by the point's depth, so a point behind the camera lands mirrored on the
// screen; the hologram click uses this to skip points outside the camera's view volume, with the
// same unit-sized sphere as the band-box hologram test.

namespace
{
  constexpr const char* kCUIWorldViewIsInViewHelpText = "WorldView:IsInView(position)";
}

int moho::cfunc_CUIWorldViewIsInView(
  lua_State* const luaContext
)
{
  return cfunc_CUIWorldViewIsInViewL(ResolveBindingState(luaContext));
}

moho::CScrLuaInitForm* moho::func_CUIWorldViewIsInView_LuaFuncDef()
{
  static CScrLuaBinder binder(
    moho::SCR_UserLuaInitSet(),
    "IsInView",
    &moho::cfunc_CUIWorldViewIsInView,
    &moho::CScrLuaMetatableFactory<moho::CUIWorldView>::Instance(),
    "CUIWorldView",
    kCUIWorldViewIsInViewHelpText
  );
  return &binder;
}

int moho::cfunc_CUIWorldViewIsInViewL(
  LuaPlus::LuaState* const state
)
{
  moho::SCR_ExpectExactArgs(state, 2, kCUIWorldViewIsInViewHelpText);

  const LuaPlus::LuaObject worldViewObject(LuaPlus::LuaStackObject(state, 1));
  CUIWorldView* const worldView = SCR_FromLua_CUIWorldView(worldViewObject, state);
  moho::CameraImpl* const camera = worldView != nullptr ? worldView->GetCamera() : nullptr;
  bool inView = false;
  if (camera != nullptr) {
    const LuaPlus::LuaObject worldPointObject(LuaPlus::LuaStackObject(state, 2));
    const moho::math::Vector3f worldPoint = SCR_FromLuaCopy<moho::math::Vector3f>(worldPointObject);
    inView = camera->CameraGetView().solid2.Intersects(moho::math::Sphere3f(worldPoint, 1.0f));
  }
  lua_pushboolean(state->m_state, inView ? 1 : 0);
  return 1;
}

/**
 * Captures the current world cursor position as both start/end drag points and
 * mirrors those lanes into the world-view build-drag state.
 */
moho::UIBuildDragger::UIBuildDragger(
  moho::CWldSession* const session,
  moho::CBuildDragPreview* const worldView,
  moho::CameraImpl* const camera
)
  : mWldSession(session)
  , mWldView(worldView)
  , mCam(camera)
  , mStart(0.0f, 0.0f, 0.0f)
  , mEnd(0.0f, 0.0f, 0.0f)
{
  if (mWldSession != nullptr) {
    mStart = mWldSession->mCursorInfo.mMouseWorldPos;
  }

  mEnd = mStart;

  if (mWldView != nullptr) {
    mWldView->mStart = mStart;
    mWldView->mEnd = mEnd;
  }
}

/**
 * Resolves the current left-mouse command-mode payload via `CWldSession::GetLeftMouseButtonAction` (using the
 * session-bound cursor MouseInfo), snapshots the rules "DRAGBUILD" entity-category set locally.
 */
void moho::UIBuildDragger::ReleaseDrag(
  const moho::SMauiEventData* const eventData
)
{
  // Re-derive the left-mouse command mode from the session's cursor MouseInfo
  // lane (the MouseInfo nests directly inside `CWldSession`).
  CommandModeData commandMode{};
  const MouseInfo& cursorInfo = mWldSession->GetCursorInfo();
  (void)mWldSession->GetLeftMouseButtonAction(&commandMode, &cursorInfo, 0);

  // Take a stack snapshot of the rules' DRAGBUILD entity-category set. The
  // binary copies (mUniverse, mBits.mFirstWordIndex, mBits.mWords) into a
  // local BVSet so the per-bit lookup below operates on stable storage even
  // if the rules-owned source set mutates concurrently.
  const EntityCategorySet* const dragBuildCategory = mWldSession->mRules->GetEntityCategory("DRAGBUILD");
  EntityCategorySet dragBuildSnapshot;
  dragBuildSnapshot = *dragBuildCategory;

  if (commandMode.mBlueprint != nullptr) {
    const auto* const blueprint = static_cast<const RBlueprint*>(commandMode.mBlueprint);
    const std::uint32_t blueprintOrdinal = static_cast<std::uint32_t>(blueprint->mBlueprintOrdinal);
    if (dragBuildSnapshot.ContainsBit(blueprintOrdinal)) {
      // Blueprint participates in DRAGBUILD: refresh the drag-end to the
      // current surface intersection of the event's screen-space cursor.
      const moho::math::Vector2f mousePos(eventData->mMousePos.x, eventData->mMousePos.y);
      const moho::math::Vector3f surfacePoint = mCam->CameraScreenToSurface(mousePos);
      if (IsValidVector3f(surfacePoint)) {
        mEnd = surfacePoint;
        mWldView->mStart = mStart;
        mWldView->mEnd = mEnd;
      }
    }
  }
}

/**
 * Forwards one drag-move tick to the shared `ReleaseDrag` helper, which re-resolves the active build blueprint and
 * snaps `mEnd` to the cursor's current world-surface intersection when the blueprint is a DRAGBUILD.
 */
void moho::UIBuildDragger::DragMove(
  const moho::SMauiEventData* const eventData
)
{
  ReleaseDrag(eventData);
}

/**
 * Drops the build dragger when a different dragger takes over: `delete this`.
 */
void moho::UIBuildDragger::OnCurrentDraggerReplaced()
{
  delete this;
}
namespace
{
  constexpr std::int32_t kBuildPreviewMeshColor = static_cast<std::int32_t>(0xFF00FF00u);
}

/**
 * Initializes the world-view build-preview cache, invalid start/end vectors,
 * and empty preview mesh/material/decal state.
 */
moho::CBuildDragPreview::CBuildDragPreview()
  : mSession(moho::WLD_GetActiveSession())
  , mActiveBuildMesh(nullptr)
  , mMeshes()
  , mBlueprints()
  , mPreviewPositions()
  , mUnitPlaceMaterial()
  , mDecal(nullptr)
  , mActiveCommandMode(moho::COMMOD_None)
  , mStart(scfa::NaN, scfa::NaN, scfa::NaN)
  , mEnd(mStart)
  , mPreviewInvalid(false)
  , mQueuedGhostsHidden(false)
{}

/**
 * Clears the preview caches and the terrain decal; the rest is member destruction in reverse order - the preview
 * material's release, the positions map, then the blueprint and mesh vectors.
 */
moho::CBuildDragPreview::~CBuildDragPreview()
{
  ClearBuildPreviewCache();
}

/**
 * Clears active build-preview mesh/blueprint caches and destroys the terrain
 * decal used by the preview lane.
 */
void moho::CBuildDragPreview::ClearBuildPreviewCache()
{
  // Drain mMeshes.
  (void)mMeshes.erase(mMeshes.begin(), mMeshes.end());

  // mBlueprints holds trivially-destructible raw pointers.
  mBlueprints.clear();

  if (mDecal != nullptr) {
    auto* const session = moho::WLD_GetActiveSession();
    auto* const decalManager = static_cast<moho::CDecalManager*>(session->mWldMap->mTerrainRes->GetDecalManager());
    decalManager->DestroyDecal(mDecal);
    mDecal = nullptr;
  }
}

std::shared_ptr<moho::MeshInstance> moho::CBuildDragPreview::CreateBuildPreviewMeshInstance(
  moho::RUnitBlueprint* const blueprint
)
{
  if (!mUnitPlaceMaterial) {
    const fa::string shaderName("UnitPlace");
    const fa::string emptyTextureName;
    mUnitPlaceMaterial = moho::MeshMaterial::Create(
      shaderName, emptyTextureName, emptyTextureName, emptyTextureName, emptyTextureName, emptyTextureName, nullptr
    );
  }

  moho::RMeshBlueprint* const meshBlueprint = mSession->mRules->GetMeshBlueprint(blueprint->Display.MeshBlueprint);
  const float uniformScale = blueprint->Display.UniformScale;
  const moho::math::Vector3f previewScale(uniformScale, uniformScale, uniformScale);

  moho::MeshInstance* const meshInstance = moho::MeshRenderer::GetInstance()->CreateMeshInstance(
    moho::WLD_GetActiveSession()->mGameTick,
    kBuildPreviewMeshColor,
    meshBlueprint,
    previewScale,
    false,
    mUnitPlaceMaterial
  );
  return std::shared_ptr<moho::MeshInstance>(meshInstance);
}

/**
 * Creates one `UnitPlace` build-preview mesh instance for a unit blueprint and
 * appends it to the preview mesh/blueprint caches.
 */
void moho::CBuildDragPreview::AppendBuildPreviewMesh(
  moho::RUnitBlueprint* const blueprint
)
{
  std::shared_ptr<moho::MeshInstance> meshInstance = CreateBuildPreviewMeshInstance(blueprint);
  mMeshes.push_back(meshInstance);
  mBlueprints.push_back(blueprint);
}

/**
 * Replaces one cached build-preview mesh/blueprint slot with a freshly created
 * `UnitPlace` mesh instance for the provided unit blueprint.
 */
void moho::CBuildDragPreview::ReplaceBuildPreviewMesh(
  const std::size_t index,
  moho::RUnitBlueprint* const blueprint
)
{
  std::shared_ptr<moho::MeshInstance> meshInstance = CreateBuildPreviewMeshInstance(blueprint);
  mMeshes[index] = meshInstance;
  mBlueprints[index] = blueprint;
}
namespace
{
  /// The translucent tint every queued-build ghost is created with and stamped
  /// with (0xAARRGGBB).
  constexpr std::int32_t kQueuedBuildGhostColor = static_cast<std::int32_t>(0xD800D800u);

  /**
   * Reports whether a unit under this order's own cursor is already building it. Walks the helper's cached
   * cursor-entity weak-set - pruning tombstones as it goes.
   */
  [[nodiscard]] bool IsQueuedBuildAlreadyUnderway(
    moho::UserCommandIssueHelper& helper
  )
  {
    const moho::CmdId orderId = helper.mConstantData.cmd;
    for (moho::UserUnit* const unit : *moho::ResolveCommandIssueCursorEntities(helper)) {
      if (unit->mUnitVarDat.mWorkProgress > 0.0f && unit->IsUnitState(moho::UNITSTATE_Building)) {
        const moho::UserCommandIssueHelper* const currentOrder =
          moho::ResolveUserUnitFrontCommandIssueHelper(unit->GetCommandQueue());
        if (currentOrder != nullptr && currentOrder->mConstantData.cmd == orderId) {
          return true;
        }
      }
    }

    return false;
  }
} // namespace

/**
 * Rebuilds the queued mobile-build ghost meshes into a fresh lane and swaps it
 * over `mPreviewPositions`; see the header for the full description.
 */
namespace
{
  /**
   * Added in our engine implementation (ren_BuildGhostPrefetch): the textures of ghosts that wait for the worker, by
   * mesh blueprint. The handles are dropped when the ghost is made, so they keep nothing loaded.
   */
  struct PendingGhostTextures
  {
    moho::PrefetchHandleBase handles[3];
    std::chrono::steady_clock::time_point since{};
  };

  std::unordered_map<const void*, PendingGhostTextures> sPendingGhostTextures;

  /** True when the ghost of this blueprint can be made without reading files, or has waited long enough. */
  [[nodiscard]] bool GhostTexturesReady(
    const void* const key,
    const fa::string& albedo,
    const fa::string& normals,
    const fa::string& specular
  )
  {
    moho::ResourceManager* const manager = moho::RES_GetResourceManager();
    const auto now = std::chrono::steady_clock::now();
    const auto [entry, added] = sPendingGhostTextures.try_emplace(key);
    PendingGhostTextures& pending = entry->second;
    if (added) {
      pending.since = now;
      const fa::string* const names[3] = {&albedo, &normals, &specular};
      for (int index = 0; index < 3; ++index) {
        if (!names[index]->empty()) {
          pending.handles[index] =
            manager->PrefetchResourceSoon(names[index]->c_str(), moho::RD3DTextureResource::sType);
        }
      }
    }
    bool ready = now - pending.since > std::chrono::seconds(2);
    if (!ready) {
      ready = true;
      for (const moho::PrefetchHandleBase& handle : pending.handles) {
        ready = ready && manager->IsPrefetched(handle);
      }
    }
    return ready;
  }
} // namespace

void moho::CBuildDragPreview::RefreshQueuedBuildGhosts()
{
  moho::CWldSession* const session = moho::WLD_GetActiveSession();

  // Changed in our engine implementation: orders reach this map from the sim, once per beat, and
  // walking every army's orders for each view of each frame was 3 % of a frame in a 12-player game.
  const std::uint16_t stamp = static_cast<std::uint16_t>(
    static_cast<std::uint32_t>(session->mGameTick) * 31U +
    static_cast<std::uint32_t>(session->mCommandManager->mCommands.size())
  );
  if (moho::ren_BuildGhostsPerBeat && stamp == mQueuedGhostStamp) {
    return;
  }
  mQueuedGhostStamp = stamp;

  // Built from scratch every pass. Whatever stays behind in the map this one
  // displaces belongs to orders that are gone, and dies with it below.
  fa::map<moho::CmdId, std::shared_ptr<moho::MeshInstance>> refreshed;
  bool texturesPending = false;
  std::vector<const void*> texturesUsed;

  for (const auto& [commandId, helper] : session->mCommandManager->mCommands) {
    static_cast<void>(commandId);
    if (helper == nullptr) {
      continue;
    }

    if (moho::ResolveCommandIssueHelperCommandType(*helper) != moho::EUnitCommandType::UNITCOMMAND_BuildMobile) {
      continue;
    }

    const bool ghostUnderway = IsQueuedBuildAlreadyUnderway(*helper);
    if (ghostUnderway) {
      continue;
    }

    const moho::CmdId orderId = helper->mConstantData.cmd;

    std::shared_ptr<moho::MeshInstance> ghost;
    if (const auto cached = mPreviewPositions.find(orderId); cached != mPreviewPositions.end()) {
      ghost = cached->second;
      ghost->isHidden = 0;
      refreshed[orderId] = ghost;
    } else {
      scfa::RRef blueprintRef{};
      blueprintRef = scfa::MakeRRef<moho::REntityBlueprint>(helper->mConstantData.blueprint);
      const scfa::RRef unitBlueprintRef = scfa::REF_UpcastPtr(blueprintRef, moho::RUnitBlueprint::StaticGetClass());
      if (unitBlueprintRef.mObj == nullptr) {
        continue;
      }

      auto* const unitBlueprint = static_cast<moho::RUnitBlueprint*>(unitBlueprintRef.mObj);
      moho::RMeshBlueprint* const meshBlueprint =
        session->mRules->GetMeshBlueprint(unitBlueprint->Display.MeshBlueprint);
      if (meshBlueprint == nullptr) {
        continue;
      }

      // The ghost takes the top LOD's own albedo/normals/specular sheets so it
      // reads as the unit it previews, but through the `UnitPlace` shader; the
      // lookup and secondary lanes stay empty.
      const moho::RMeshBlueprintLOD& topLod = *meshBlueprint->mLods.begin();
      if (moho::ren_BuildGhostPrefetch) {
        if (!GhostTexturesReady(meshBlueprint, topLod.mAlbedoName, topLod.mNormalsName, topLod.mSpecularName)) {
          texturesPending = true;
          continue;
        }
        texturesUsed.push_back(meshBlueprint);
      }
      const fa::string shaderName("UnitPlace");
      const fa::string emptyTextureName;
      std::shared_ptr<moho::MeshMaterial> ghostMaterial = moho::MeshMaterial::Create(
        shaderName,
        topLod.mAlbedoName,
        topLod.mNormalsName,
        topLod.mSpecularName,
        emptyTextureName,
        emptyTextureName,
        nullptr
      );

      const float uniformScale = unitBlueprint->Display.UniformScale;
      const moho::math::Vector3f ghostScale(uniformScale, uniformScale, uniformScale);
      ghost.reset(
        moho::MeshRenderer::GetInstance()->CreateMeshInstance(
          session->mGameTick, kQueuedBuildGhostColor, meshBlueprint, ghostScale, false, ghostMaterial
        )
      );

      refreshed[orderId] = ghost;
      ghost->color = kQueuedBuildGhostColor;
    }

    // Ghosts never rotate - the stance is the identity orientation at the
    // order's own anchor, and start == end so nothing interpolates.
    moho::VTransform stance;
    stance.orient_ = moho::math::Quaternionf(1.0f, 0.0f, 0.0f, 0.0f);
    stance.pos_ = moho::ResolveCommandIssueHelperAnchorPosition(*helper);
    ghost->SetStance(stance, stance);
  }

  mPreviewPositions.swap(refreshed);
  for (const void* const key : texturesUsed) {
    sPendingGhostTextures.erase(key);
  }
  if (texturesPending) {
    mQueuedGhostStamp = static_cast<std::uint16_t>(stamp + 1U); // the next frame looks again
  }
}

/**
 * Initializes one build-drag stepping lane from start/end world XZ
 * coordinates, deriving normalized per-step deltas and integer step count.
 */
static void InitBuildDragStepState(
  SBuildDragStep* const state,
  const float stepLength,
  const float startX,
  const float startZ,
  const float endX,
  const float endZ
) noexcept
{
  const float deltaX = endX - startX;
  const float deltaZ = endZ - startZ;

  state->mX = startX;
  state->mZ = startZ;

  const float absDeltaZ = std::fabs(deltaZ);
  const float absDeltaX = std::fabs(deltaX);
  const float maxAxisDelta = (absDeltaZ <= absDeltaX) ? absDeltaX : absDeltaZ;

  if (maxAxisDelta == 0.0f) {
    state->mXStep = 0.0f;
    state->mZStep = 0.0f;
    state->mStepCount = 1;
    return;
  }

  const float inverseMaxAxisDelta = 1.0f / maxAxisDelta;
  state->mXStep = (inverseMaxAxisDelta * deltaX) * stepLength;
  state->mZStep = (inverseMaxAxisDelta * deltaZ) * stepLength;

  const float rawStepCount = maxAxisDelta / stepLength;
  const float roundedStepCount = std::nearbyintf(rawStepCount);
  std::int32_t carryAdjust = 0;
  if (rawStepCount < roundedStepCount) {
    carryAdjust = -1;
  }

  state->mStepCount = static_cast<std::int32_t>(roundedStepCount) + carryAdjust + 1;
}
namespace
{
  /**
   * The build-drag translation unit converts float->cell with `fld`/`fistp` pairs (x87 round-to-nearest-even) and then
   * narrows through a 16-bit `movsx`.
   */
  [[nodiscard]] std::int16_t BuildDragCellCoord(
    const float value
  ) noexcept
  {
    return static_cast<std::int16_t>(std::lrintf(value));
  }

  /// The function-local `invalid_vec` sentinel `UIBuildDragger::DragRelease` publishes into both world-view preview
  /// lanes (which C++ provides for free).
  [[nodiscard]] const moho::math::Vector3f& InvalidBuildDragVector() noexcept
  {
    static const moho::math::Vector3f sInvalid(platform::kPositiveNaN, platform::kPositiveNaN, platform::kPositiveNaN);
    return sInvalid;
  }
} // namespace

/**
 * Turns one finished build drag, from `start` to `end`, into the run of build orders it stands for. Re-resolves the
 * left-mouse command mode against `cursorSnapshot` and bails unless it is a build mode. `appendToQueue` turns "replace
 * the queue" into "append to it".
 */
static void IssueBuildDragOrders(
  moho::CWldSession* const session,
  const moho::MouseInfo& cursorSnapshot,
  const moho::math::Vector3f& start,
  const moho::math::Vector3f& end,
  const bool appendToQueue
)
{
  moho::CommandModeData commandMode{};
  (void)session->GetLeftMouseButtonAction(&commandMode, &cursorSnapshot, 0);

  // Anything that is not a build mode drops out here.
  if (commandMode.mMode != moho::COMMOD_Build && commandMode.mMode != moho::COMMOD_BuildAnchored) {
    return;
  }

  auto* const buildBlueprint = static_cast<moho::RUnitBlueprint*>(commandMode.mBlueprint);
  const moho::SFootprint& footprint = buildBlueprint->mFootprint;

  // Both drag ends move from footprint centre to footprint origin, round to the
  // nearest cell, and narrow to 16 bits.
  const float startX = static_cast<float>(BuildDragCellCoord(start.x - static_cast<float>(footprint.mSizeX) * 0.5f));
  const float startZ = static_cast<float>(BuildDragCellCoord(start.z - static_cast<float>(footprint.mSizeZ) * 0.5f));
  const float endX = static_cast<float>(BuildDragCellCoord(end.x - static_cast<float>(footprint.mSizeX) * 0.5f));
  const float endZ = static_cast<float>(BuildDragCellCoord(end.z - static_cast<float>(footprint.mSizeZ) * 0.5f));

  // Only the first order of the run may clear the target queue.
  bool hasIssuedAnyOrder = false;

  // Both spans are pure out-parameters - the callee writes them
  // unconditionally, so the initialisers here are dead stores that keep the
  // locals from being read uninitialised in the (impossible) failure path.
  float templateSpanZ = 0.0f;
  float templateSpanX = 0.0f;
  scfa::fastvector_n<moho::SBuildTemplateInfo, 16> templates;
  (void)session->GetActiveBuildTemplate(&templateSpanZ, &templateSpanX, &templates);

  SBuildDragStep dragStep{};
  moho::SOccupationResult occupation{};
  moho::CHeightField* const heightField = session->mWldMap->mTerrainRes->GetHeightField();

  if (!templates.Empty()) {
    // Step along whichever axis the drag is longer on, one whole template
    // extent per step.
    const float deltaX = std::fabs(endX - startX);
    const float deltaZ = std::fabs(endZ - startZ);
    const float stepLength = (deltaX > deltaZ) ? templateSpanX : templateSpanZ;
    InitBuildDragStepState(&dragStep, stepLength, startX, startZ, endX, endZ);

    while (dragStep.mStepCount > 0) {
      // The step lands on a cell; the template anchors at that cell's centre.
      const float anchorX = static_cast<float>(BuildDragCellCoord(dragStep.mX)) + 0.5f;
      const float anchorZ = static_cast<float>(BuildDragCellCoord(dragStep.mZ)) + 0.5f;

      // The elevation probe walks the height field and the result is then
      // discarded - the placement Y comes from the occupation result below.
      (void)heightField->GetElevation(anchorX, anchorZ);

      for (const moho::SBuildTemplateInfo& entry : templates) {
        const moho::SBuildTemplateInfo templateEntry(entry);
        const float placeX = anchorX + templateEntry.mPos.x;
        const float placeZ = anchorZ + templateEntry.mPos.z;

        // The entry's blueprint id is filename-normalised into a scoped
        // temporary and resolved through the rules' vtable.
        moho::RResId entryBlueprintId{};
        (void)scfa::STR_SetFilename(&entryBlueprintId.name, scfa::StrArg(templateEntry.mBlueprintId.c_str()));
        moho::RUnitBlueprint* const entryBlueprint = session->mRules->GetUnitBlueprint(entryBlueprintId);

        // The payload is built before the placement test runs.
        moho::SSTICommandIssueData issueData(moho::EUnitCommandType::UNITCOMMAND_BuildMobile);
        issueData.mBlueprint = entryBlueprint;

        const moho::SCoordsVec2 placement{placeX, placeZ};
        const bool placeable =
          moho::USERUNIT_CanBeBuiltAt(*session, entryBlueprint, placement, false, &occupation, nullptr);

        // An unbuildable spot is still ordered while the session is not
        // previewing invalid placements.
        if (placeable || !session->mShowInvalidBuildPlacementPreview) {
          issueData.mTarget.mPos = occupation.pos;
          issueData.mTarget.mType = moho::EAiTargetType::AITARGET_Ground;
          issueData.mTarget.mEnt = 0xF0000000u;

          moho::ISSUE_Command(session->mSelection, issueData, !hasIssuedAnyOrder && !appendToQueue);
          hasIssuedAnyOrder = true;
        }
      }

      dragStep.mX += dragStep.mXStep;
      dragStep.mZ += dragStep.mZStep;
      --dragStep.mStepCount;
    }
  } else {
    // Without a template the stride is the blueprint's larger skirt extent.
    const float stepLength = (buildBlueprint->Physics.SkirtSizeZ > buildBlueprint->Physics.SkirtSizeX)
      ? buildBlueprint->Physics.SkirtSizeZ
      : buildBlueprint->Physics.SkirtSizeX;
    InitBuildDragStepState(&dragStep, stepLength, startX, startZ, endX, endZ);

    while (dragStep.mStepCount > 0) {
      // Back from footprint origin to footprint centre.
      const float placeX =
        static_cast<float>(BuildDragCellCoord(dragStep.mX)) + static_cast<float>(footprint.mSizeX) * 0.5f;
      const float placeZ =
        static_cast<float>(BuildDragCellCoord(dragStep.mZ)) + static_cast<float>(footprint.mSizeZ) * 0.5f;

      // Sampled and discarded, same as the template run.
      (void)heightField->GetElevation(placeX, placeZ);

      moho::SSTICommandIssueData issueData(moho::EUnitCommandType::UNITCOMMAND_BuildMobile);
      issueData.mBlueprint = buildBlueprint;

      // Anchored builds must also be in range. When the range test fails the
      // buildability test is skipped entirely, so `occupation` deliberately
      // keeps whatever the previous step left in it.
      const moho::SCoordsVec2 placement{placeX, placeZ};
      bool placeable = true;
      if (commandMode.mMode == moho::COMMOD_BuildAnchored) {
        placeable = moho::USERUNIT_WithinBuildDistance(*session, buildBlueprint, placement);
      }
      if (placeable) {
        placeable = moho::USERUNIT_CanBeBuiltAt(*session, buildBlueprint, placement, false, &occupation, nullptr);
      }

      if (placeable || !session->mShowInvalidBuildPlacementPreview) {
        issueData.mTarget.mPos = occupation.pos;
        issueData.mTarget.mType = moho::EAiTargetType::AITARGET_Ground;
        issueData.mTarget.mEnt = 0xF0000000u;

        moho::ISSUE_Command(session->mSelection, issueData, !hasIssuedAnyOrder && !appendToQueue);
        hasIssuedAnyOrder = true;
      }

      dragStep.mX += dragStep.mXStep;
      dragStep.mZ += dragStep.mZStep;
      --dragStep.mStepCount;
    }
  }

  // One terminal notification for the whole run.
  {
    const moho::SSTICommandIssueData runCompleteData(moho::EUnitCommandType::UNITCOMMAND_None);
    moho::UI_OnCommandIssued(session->mSelection, runCompleteData, !appendToQueue);
  }

  // Destroy every entry's blueprint-id string and drop any spilled heap
  // storage. `templates` is a local
  // `scfa::fastvector_n< SBuildTemplateInfo, 16>`; its own destructor does this
  // at scope exit.
}

/** Ends the build drag: one last `ReleaseDrag` snap of `mEnd`, the whole run of build orders. */
void moho::UIBuildDragger::DragRelease(
  const moho::SMauiEventData* const eventData
)
{
  ReleaseDrag(eventData);
  // A copy of the session's cursor, whose hovered-unit weak owner relinks onto it. Only the SHIFT bit of the modifier
  // mask survives.
  const MouseInfo cursorSnapshot(mWldSession->GetCursorInfo());
  IssueBuildDragOrders(mWldSession, cursorSnapshot, mStart, mEnd, (eventData->mModifiers & MEM_Shift) != 0);

  const moho::math::Vector3f& invalid = InvalidBuildDragVector();
  mWldView->mStart = invalid;
  mWldView->mEnd = invalid;

  delete this;
}

/**
 * Added in our engine implementation (issue #480): a finger gave up the waypoint it was dragging. A replaced dragger
 * puts the waypoint back where its order is.
 */
void moho::UI_CancelCommandDrag()
{
  if (dynamic_cast<UICommandDragger*>(func_GetCurrentDragger()) != nullptr) {
    func_PostDragger(nullptr, nullptr, nullptr);
  }
}

/** see the declaration. */
void moho::UI_SetCursorPull(
  const float reach,
  const bool enemies,
  const bool wrecks
)
{
  sCursorPull = {.reach = enemies || wrecks ? reach : 0, .enemies = enemies, .wrecks = wrecks};
}

/**
 * Added in our engine implementation (issue #480): a finger gave up the line of buildings it was drawing. A dragger's
 * own end leaves the preview to its release.
 */
void moho::UI_CancelBuildDrag()
{
  UIBuildDragger* const dragger = dynamic_cast<UIBuildDragger*>(func_GetCurrentDragger());
  if (dragger == nullptr) {
    return;
  }
  const moho::math::Vector3f& invalid = InvalidBuildDragVector();
  dragger->mWldView->mStart = invalid;
  dragger->mWldView->mEnd = invalid;
  func_PostDragger(nullptr, nullptr, nullptr);
}

/**
 * Added in our engine implementation (issue #480): the drag's orders without its mouse. The cursor the command mode is
 * resolved against is one over the ground at the place.
 */
void moho::UI_BuildAt(
  const float x,
  const float y,
  const float z,
  const bool append
)
{
  CWldSession* const session = WLD_GetActiveSession();
  if (session == nullptr) {
    return;
  }
  MouseInfo cursor;
  cursor.mHitValid = 1;
  cursor.mMouseWorldPos = math::Vector3f(x, y, z);
  cursor.mIsDragger = -1;
  IssueBuildDragOrders(session, cursor, cursor.mMouseWorldPos, cursor.mMouseWorldPos, append);
}

/**
 * Thin forwarding lane that adapts drag-step initializer arguments and
 * returns the same state pointer.
 */
static SBuildDragStep* InitBuildDragStepStateAndReturnState(
  SBuildDragStep* const state,
  const float stepLength,
  const float startX,
  const float startZ,
  const float endX,
  const float endZ
) noexcept
{
  InitBuildDragStepState(state, stepLength, startX, startZ, endX, endZ);
  return state;
}

/**
 * Drives the build-drag preview for one frame; see the header for the full
 * description.
 */
void moho::CBuildDragPreview::UpdateDragPreview()
{
  moho::CommandModeData mode;
  (void)mSession->GetLeftMouseButtonAction(&mode, &mSession->CursorInfo(), 0);

  const auto* const buildBlueprint = static_cast<const moho::RUnitBlueprint*>(mode.mBlueprint);

  moho::RMeshBlueprint* activeMesh = nullptr;
  if (buildBlueprint != nullptr) {
    activeMesh = mSession->mRules->GetMeshBlueprint(buildBlueprint->Display.MeshBlueprint);
  }

  // Anything that changes what is being placed invalidates the whole cached
  // preview run, meshes and blueprints alike.
  if (mActiveBuildMesh != activeMesh || mode.mMode != mActiveCommandMode) {
    ClearBuildPreviewCache();
  }
  mActiveBuildMesh = activeMesh;
  mActiveCommandMode = mode.mMode;

  RefreshQueuedBuildGhosts();

  if (
    (mode.mMode != moho::COMMOD_Build && mode.mMode != moho::COMMOD_BuildAnchored) || mActiveBuildMesh == nullptr ||
    mActiveBuildMesh->mLods.empty()
  ) {
    mPreviewInvalid = true;
    return;
  }

  // An invalid drag start means "no drag yet" - the preview collapses onto the
  // cursor cell.
  moho::math::Vector3f dragStart = mStart;
  moho::math::Vector3f dragEnd = mEnd;
  if (!moho::IsValidVector3f(dragStart)) {
    dragStart = mode.mMouseDragStart.mMouseWorldPos;
    dragEnd = dragStart;
  }

  if (!moho::IsValidVector3f(dragStart) || !moho::IsValidVector3f(dragEnd)) {
    mPreviewInvalid = true;
    return;
  }

  mPreviewInvalid = false;

  const moho::STIMap* const map = mSession->GetSTIMap();
  const scfa::Rect2i playable = map->mPlayableRect;
  const moho::SFootprint& footprint = buildBlueprint->mFootprint;
  const moho::SOCellPos startCell = footprint.ToCellPos(dragStart);
  const moho::SOCellPos endCell = footprint.ToCellPos(dragEnd);

  std::int32_t cachedMeshCount = static_cast<std::int32_t>(mMeshes.size());
  std::int32_t placedCount = 0;

  float templateSpanZ = 0.0f;
  float templateSpanX = 0.0f;
  scfa::fastvector_n<moho::SBuildTemplateInfo, 16> buildTemplate{};
  (void)mSession->GetActiveBuildTemplate(&templateSpanZ, &templateSpanX, &buildTemplate);

  // Whichever axis the drag runs along picks the stamp pitch.
  const std::int32_t spanCellsX = std::abs(endCell.x - startCell.x);
  const std::int32_t spanCellsZ = std::abs(endCell.z - startCell.z);

  const auto placeOne =
    [this, &cachedMeshCount, &placedCount](
      moho::RUnitBlueprint* const blueprint, const moho::VTransform& stance, const std::uint32_t previewColor
    ) {
    const std::int32_t slot = placedCount;
    if (slot >= cachedMeshCount) {
      AppendBuildPreviewMesh(blueprint);
      ++cachedMeshCount;
    } else {
      ReplaceBuildPreviewMesh(static_cast<std::size_t>(slot), blueprint);
    }

    if (const std::shared_ptr<moho::MeshInstance>& preview = mMeshes[static_cast<std::size_t>(slot)]; preview) {
      preview->color = static_cast<std::int32_t>(previewColor);
      preview->SetStance(stance, stance);
    }
    ++placedCount;
  };

  if (!buildTemplate.Empty()) {
    const float stepLength = spanCellsX > spanCellsZ ? templateSpanX : templateSpanZ;

    SBuildDragStep step{};
    (void)InitBuildDragStepStateAndReturnState(
      &step,
      stepLength,
      static_cast<float>(startCell.x),
      static_cast<float>(startCell.z),
      static_cast<float>(endCell.x),
      static_cast<float>(endCell.z)
    );

    for (; step.mStepCount > 0; --step.mStepCount) {
      const moho::SOCellPos cell{
        static_cast<std::int16_t>(static_cast<std::int32_t>(step.mX)),
        static_cast<std::int16_t>(static_cast<std::int32_t>(step.mZ))
      };
      // A template stamp is placed relative to a plain 1x1 cell origin; each
      // entry carries its own offset and its own blueprint.
      const moho::math::Vector3f stampOrigin = moho::COORDS_ToWorldPos(map, cell, moho::LAYER_None, 1, 1);

      for (const moho::SBuildTemplateInfo& entry : buildTemplate) {
        const moho::math::Vector3f entryPosition{
          stampOrigin.x + entry.mPos.x, stampOrigin.y + entry.mPos.y, stampOrigin.z + entry.mPos.z
        };

        // `RResId` is a bare `fa::string` wrapper.
        moho::RResId blueprintPath;
        (void)scfa::STR_InitFilename(&blueprintPath.name, entry.mBlueprintId.c_str());
        auto* const entryBlueprint = mSession->mRules->GetUnitBlueprint(blueprintPath);

        const auto cellX = static_cast<std::int32_t>(entryPosition.x);
        const auto cellZ = static_cast<std::int32_t>(entryPosition.z);
        if (cellX < playable.x0 || cellX >= playable.x1 || cellZ < playable.z0 || cellZ >= playable.z1) {
          continue;
        }

        moho::VTransform stance;
        stance.orient_ = moho::math::Quaternionf(1.0f, 0.0f, 0.0f, 0.0f);
        stance.pos_ = moho::math::Vector3f(0.0f, 0.0f, 0.0f);
        const std::uint32_t previewColor =
          moho::EvaluateBuildTemplatePlacementPreview(entryPosition, entryBlueprint, *mSession, stance);

        placeOne(entryBlueprint, stance, previewColor);
      }

      step.mX += step.mXStep;
      step.mZ += step.mZStep;
    }
  } else {
    // No template: one preview per cell, stepping by the blueprint's own
    // skirt extent along the dominant drag axis.
    const float stepLength = std::max(buildBlueprint->Physics.SkirtSizeX, buildBlueprint->Physics.SkirtSizeZ);

    SBuildDragStep step{};
    (void)InitBuildDragStepStateAndReturnState(
      &step,
      stepLength,
      static_cast<float>(startCell.x),
      static_cast<float>(startCell.z),
      static_cast<float>(endCell.x),
      static_cast<float>(endCell.z)
    );

    for (; step.mStepCount > 0; --step.mStepCount) {
      const moho::SOCellPos cell{
        static_cast<std::int16_t>(static_cast<std::int32_t>(step.mX)),
        static_cast<std::int16_t>(static_cast<std::int32_t>(step.mZ))
      };
      const moho::math::Vector3f cellPosition = moho::COORDS_ToWorldPos(
        map, cell, static_cast<moho::ELayer>(footprint.mOccupancyCaps), footprint.mSizeX, footprint.mSizeZ
      );

      // Unlike the template branch this one stops at the first cell that
      // leaves the playable area rather than skipping it.
      const auto cellX = static_cast<std::int32_t>(cellPosition.x);
      const auto cellZ = static_cast<std::int32_t>(cellPosition.z);
      if (cellX < playable.x0 || cellX >= playable.x1 || cellZ < playable.z0 || cellZ >= playable.z1) {
        break;
      }

      moho::VTransform stance;
      stance.orient_ = moho::math::Quaternionf(1.0f, 0.0f, 0.0f, 0.0f);
      stance.pos_ = moho::math::Vector3f(0.0f, 0.0f, 0.0f);
      const std::uint32_t previewColor =
        moho::EvaluateCommandModeBuildPlacementPreview(mode, cellPosition, *mSession, stance);

      // The single-blueprint lane reuses the cached slot in place rather than
      // recreating its mesh, so it only overwrites the blueprint entry.
      const std::int32_t slot = placedCount;
      if (slot >= cachedMeshCount) {
        AppendBuildPreviewMesh(const_cast<moho::RUnitBlueprint*>(buildBlueprint));
        ++cachedMeshCount;
      } else if (mBlueprints[static_cast<std::size_t>(slot)] != nullptr) {
        mBlueprints[static_cast<std::size_t>(slot)] = const_cast<moho::RUnitBlueprint*>(buildBlueprint);
      }

      if (const std::shared_ptr<moho::MeshInstance>& preview = mMeshes[static_cast<std::size_t>(slot)]; preview) {
        preview->color = static_cast<std::int32_t>(previewColor);
        preview->SetStance(stance, stance);
      }

      ++placedCount;
      step.mX += step.mXStep;
      step.mZ += step.mZStep;
    }
  }

  // Trim whatever a longer previous drag left behind.
  if (cachedMeshCount > placedCount) {
    mMeshes.resize(static_cast<std::size_t>(placedCount));
    mBlueprints.resize(static_cast<std::size_t>(placedCount));
  }
  // `buildTemplate` is a local `scfa::fastvector_n<SBuildTemplateInfo, 16>`;
  // its own destructor releases every entry and any spilled heap storage.
}

/**
 * While scrub mode is active, accumulates mouse delta into scrub lanes, recenters the cursor to scrub anchor, and hides
 * cursor texture state. Added in our engine implementation: POSIX consumes SDL relative motion without recentering.
 */
static void func_ProcessMouseScrubbing()
{
  if (sMouseIsScrubbing == 0) {
    return;
  }

#if SCFA_PLATFORM_POSIX
  int deltaX = 0;
  int deltaY = 0;
  if (!platform::window::GetRelativeMouseDelta(deltaX, deltaY)) {
    func_StartMouseScrubbing(false, nullptr);
    return;
  }
  const LONG scrubSign = sInvertMidMouseScrub ? -1 : 1;
  sMouseScrubDelta.x += scrubSign * deltaX;
  sMouseScrubDelta.y += scrubSign * deltaY;
#else
  POINT cursorPoint{};
  ::GetCursorPos(&cursorPoint);
  // See UI_SetInvertMidMouseScrub.
  const LONG scrubSign = sInvertMidMouseScrub ? -1 : 1;
  sMouseScrubDelta.x += scrubSign * (cursorPoint.x - sMouseScrubLanded.x);
  sMouseScrubDelta.y += scrubSign * (cursorPoint.y - sMouseScrubLanded.y);
  ::SetCursorPos(sMouseScrubAnchor.x, sMouseScrubAnchor.y);
  ::GetCursorPos(&sMouseScrubLanded);
#endif

  auto* const cursor = moho::g_UIManager->GetCursor();
  (void)SetCursorShowingAndMarkDirty(cursor, false);
}

/**
 * Initializes one minimap dragger and copies its camera-name lane from the incoming string payload, which arrives by
 * value.
 */
CMiniMapDragger::CMiniMapDragger(
  fa::string cameraName
)
  : moho::IMauiDragger()
{
  mCameraName.assign(cameraName, 0, fa::string::npos);
}

/**
 * Updates world-session cursor screen lanes from incoming Maui event coords
 * and retargets the named minimap camera to the current cursor world point.
 */
void CMiniMapDragger::DragMove(
  const moho::SMauiEventData* const eventData
)
{
  moho::CWldSession* const activeSession = moho::WLD_GetActiveSession();
  if (activeSession == nullptr) {
    return;
  }

  moho::MouseInfo& sessionCursor = activeSession->CursorInfo();
  if (sessionCursor.mHitValid == 0u) {
    return;
  }

  moho::RCamManager* const cameraManager = moho::CAM_GetManager();
  moho::CameraImpl* const camera = cameraManager != nullptr ? cameraManager->GetCamera(mCameraName.c_str()) : nullptr;
  if (camera == nullptr) {
    return;
  }

  moho::MouseInfo cursorInfo = sessionCursor;
  cursorInfo.mMouseScreenPos.x = eventData->mMousePos.x;
  cursorInfo.mMouseScreenPos.y = eventData->mMousePos.y;
  sessionCursor = cursorInfo;

  camera->TargetLocation(cursorInfo.mMouseWorldPos, 0.0f);
}

/**
 * Destroys this minimap dragger instance.
 */
void CMiniMapDragger::DragRelease(
  const moho::SMauiEventData* const /*eventData*/
)
{
  delete this;
}

/**
 * Destroys this minimap dragger instance.
 */
void CMiniMapDragger::OnCurrentDraggerReplaced()
{
  delete this;
}

/**
 * Allocates one UIBuildDragger, runs its constructor with session/world-view/ camera lanes, then posts the dragger; on
 * allocation failure it posts a null dragger lane.
 */
static void func_NewUIBuildDragger(
  moho::CMauiFrame* const originFrame,
  moho::CWldSession* const session,
  const moho::SMauiEventData* const eventData,
  moho::CameraImpl* const camera,
  moho::CBuildDragPreview* const worldView
)
{
  auto* const storage = static_cast<moho::UIBuildDragger*>(::operator new(sizeof(moho::UIBuildDragger), std::nothrow));
  if (storage != nullptr) {
    auto* const dragger = new (storage) moho::UIBuildDragger(session, worldView, camera);
    func_PostDragger(originFrame, dragger, eventData);
    return;
  }

  func_PostDragger(originFrame, nullptr, eventData);
}

/**
 * Allocates one `UICommandDragger`, constructs it over the session/camera/dragged-command
 * triple and posts it as the world view's active dragger.
 */
static void func_NewCommandDragger(
  moho::CMauiFrame* const originFrame,
  moho::CWldSession* const session,
  const moho::SMauiEventData* const eventData,
  moho::CameraImpl* const camera,
  const moho::CmdId commandId
)
{
  auto* const storage =
    static_cast<moho::UICommandDragger*>(::operator new(sizeof(moho::UICommandDragger), std::nothrow));
  if (storage != nullptr) {
    auto* const dragger = new (storage) moho::UICommandDragger(session, camera, commandId);
    func_PostDragger(originFrame, dragger, eventData);
    return;
  }

  func_PostDragger(originFrame, nullptr, eventData);
}

/**
 * Despite the name, this allocates a `SelectionDragger3D` on the `moho::ui_DragSelect2D == false` path: that branch's
 * sole callee is `moho::SelectionDragger3D::SelectionDragger3D` (see `SelectionDragger.cpp`).
 */
static moho::ISelectionDragger* NewSelectionDragger(
  moho::CameraImpl* const camera,
  moho::CWldSession* const session,
  moho::CMauiFrame* const originFrame,
  const moho::SMauiEventData* const eventData
)
{
  moho::ISelectionDragger* dragger = nullptr;

  if (moho::ui_DragSelect2D) {
    auto* const storage =
      static_cast<moho::SelectionDragger2D*>(::operator new(sizeof(moho::SelectionDragger2D), std::nothrow));
    if (storage != nullptr) {
      dragger = new (storage) moho::SelectionDragger2D(camera, session);
    }
  } else {
    auto* const storage =
      static_cast<moho::SelectionDragger3D*>(::operator new(sizeof(moho::SelectionDragger3D), std::nothrow));
    if (storage != nullptr) {
      dragger = new (storage) moho::SelectionDragger3D(camera, session);
    }
  }

  func_PostDragger(originFrame, dragger, eventData);
  return dragger;
}

/**
 * Unwraps raw Lua callback context and forwards to
 * `cfunc_CUIWorldViewSetCartographicL`.
 */
int moho::cfunc_CUIWorldViewSetCartographic(
  lua_State* const luaContext
)
{
  return cfunc_CUIWorldViewSetCartographicL(ResolveBindingState(luaContext));
}

/**
 * Publishes the `CUIWorldView:SetCartographic(bool)` Lua binder.
 */
moho::CScrLuaInitForm* moho::func_CUIWorldViewSetCartographic_LuaFuncDef()
{
  static CScrLuaBinder binder(
    moho::SCR_UserLuaInitSet(),
    "SetCartographic",
    &moho::cfunc_CUIWorldViewSetCartographic,
    &moho::CScrLuaMetatableFactory<moho::CUIWorldView>::Instance(),
    "CUIWorldView",
    kCUIWorldViewSetCartographicHelpText
  );
  return &binder;
}

/**
 * Updates one world-view orthographic/cartographic render mode flag.
 */
int moho::cfunc_CUIWorldViewSetCartographicL(
  LuaPlus::LuaState* const state
)
{
  moho::SCR_ExpectExactArgs(state, 2, kCUIWorldViewSetCartographicHelpText);

  LuaPlus::LuaObject worldViewObject(LuaPlus::LuaStackObject(state, 1));
  CUIWorldView* const worldView = SCR_FromLua_CUIWorldView(worldViewObject, state);
  LuaPlus::LuaStackObject cartographicArg(state, 2);
  worldView->SetOrthographic(cartographicArg.GetBoolean());
  return 0;
}

/**
 * Unwraps raw Lua callback context and forwards to
 * `cfunc_CUIWorldViewIsCartographicL`.
 */
int moho::cfunc_CUIWorldViewIsCartographic(
  lua_State* const luaContext
)
{
  return cfunc_CUIWorldViewIsCartographicL(ResolveBindingState(luaContext));
}

/**
 * Publishes the `CUIWorldView:IsCartographic()` Lua binder.
 */
moho::CScrLuaInitForm* moho::func_CUIWorldViewIsCartographic_LuaFuncDef()
{
  static CScrLuaBinder binder(
    moho::SCR_UserLuaInitSet(),
    "IsCartographic",
    &moho::cfunc_CUIWorldViewIsCartographic,
    &moho::CScrLuaMetatableFactory<moho::CUIWorldView>::Instance(),
    "CUIWorldView",
    kCUIWorldViewIsCartographicHelpText
  );
  return &binder;
}

/**
 * Returns whether one world-view currently renders in orthographic mode.
 */
int moho::cfunc_CUIWorldViewIsCartographicL(
  LuaPlus::LuaState* const state
)
{
  moho::SCR_ExpectExactArgs(state, 1, kCUIWorldViewIsCartographicHelpText);

  LuaPlus::LuaObject worldViewObject(LuaPlus::LuaStackObject(state, 1));
  CUIWorldView* const worldView = SCR_FromLua_CUIWorldView(worldViewObject, state);
  lua_pushboolean(state->m_state, worldView->CanShake());
  (void)lua_gettop(state->m_state);
  return 1;
}

/**
 * Unwraps raw Lua callback context and forwards to
 * `cfunc_CUIWorldViewEnableResourceRenderingL`.
 */
int moho::cfunc_CUIWorldViewEnableResourceRendering(
  lua_State* const luaContext
)
{
  return cfunc_CUIWorldViewEnableResourceRenderingL(ResolveBindingState(luaContext));
}

/**
 * Publishes the `CUIWorldView:EnableResourceRendering(bool)` Lua binder.
 */
moho::CScrLuaInitForm* moho::func_CUIWorldViewEnableResourceRendering_LuaFuncDef()
{
  static CScrLuaBinder binder(
    moho::SCR_UserLuaInitSet(),
    "EnableResourceRendering",
    &moho::cfunc_CUIWorldViewEnableResourceRendering,
    &moho::CScrLuaMetatableFactory<moho::CUIWorldView>::Instance(),
    "CUIWorldView",
    kCUIWorldViewEnableResourceRenderingHelpText
  );
  return &binder;
}

/**
 * Updates one world-view resource-rendering enable flag.
 */
int moho::cfunc_CUIWorldViewEnableResourceRenderingL(
  LuaPlus::LuaState* const state
)
{
  moho::SCR_ExpectExactArgs(state, 2, kCUIWorldViewEnableResourceRenderingHelpText);

  LuaPlus::LuaObject worldViewObject(LuaPlus::LuaStackObject(state, 1));
  CUIWorldView* const worldView = SCR_FromLua_CUIWorldView(worldViewObject, state);
  LuaPlus::LuaStackObject enabledArg(state, 2);
  worldView->mEnableResourceRendering =
    enabledArg.GetBoolean() ? static_cast<std::uint8_t>(1u) : static_cast<std::uint8_t>(0u);
  return 0;
}

/**
 * Unwraps raw Lua callback context and forwards to
 * `cfunc_CUIWorldViewIsResourceRenderingEnabledL`.
 */
int moho::cfunc_CUIWorldViewIsResourceRenderingEnabled(
  lua_State* const luaContext
)
{
  return cfunc_CUIWorldViewIsResourceRenderingEnabledL(ResolveBindingState(luaContext));
}

/**
 * Publishes the `CUIWorldView:IsResourceRenderingEnabled()` Lua binder.
 */
moho::CScrLuaInitForm* moho::func_CUIWorldViewIsResourceRenderingEnabled_LuaFuncDef()
{
  static CScrLuaBinder binder(
    moho::SCR_UserLuaInitSet(),
    "IsResourceRenderingEnabled",
    &moho::cfunc_CUIWorldViewIsResourceRenderingEnabled,
    &moho::CScrLuaMetatableFactory<moho::CUIWorldView>::Instance(),
    "CUIWorldView",
    kCUIWorldViewIsResourceRenderingEnabledHelpText
  );
  return &binder;
}

/**
 * Returns whether one world-view has resource rendering enabled.
 */
int moho::cfunc_CUIWorldViewIsResourceRenderingEnabledL(
  LuaPlus::LuaState* const state
)
{
  moho::SCR_ExpectExactArgs(state, 1, kCUIWorldViewIsResourceRenderingEnabledHelpText);

  LuaPlus::LuaObject worldViewObject(LuaPlus::LuaStackObject(state, 1));
  CUIWorldView* const worldView = SCR_FromLua_CUIWorldView(worldViewObject, state);
  lua_pushboolean(state->m_state, worldView->mEnableResourceRendering != 0);
  (void)lua_gettop(state->m_state);
  return 1;
}

/**
 * Unwraps the raw Lua callback context and forwards to
 * `cfunc_CUIWorldViewZoomScaleL`.
 */
int moho::cfunc_CUIWorldViewZoomScale(
  lua_State* const luaContext
)
{
  return cfunc_CUIWorldViewZoomScaleL(ResolveBindingState(luaContext));
}

/**
 * Publishes the `CUIWorldView:ZoomScale(...)` Lua binder.
 */
moho::CScrLuaInitForm* moho::func_CUIWorldViewZoomScale_LuaFuncDef()
{
  static CScrLuaBinder binder(
    moho::SCR_UserLuaInitSet(),
    "ZoomScale",
    &moho::cfunc_CUIWorldViewZoomScale,
    &moho::CScrLuaMetatableFactory<moho::CUIWorldView>::Instance(),
    "CUIWorldView",
    kCUIWorldViewZoomScaleHelpText
  );
  return &binder;
}

/**
 * Reads `CUIWorldView:ZoomScale` Lua args and forwards anchor and wheel
 * zoom lanes into the active world-view camera.
 */
int moho::cfunc_CUIWorldViewZoomScaleL(
  LuaPlus::LuaState* const state
)
{
  if (state == nullptr || state->m_state == nullptr) {
    return 0;
  }

  moho::SCR_ExpectExactArgs(state, 5, kCUIWorldViewZoomScaleHelpText);

  LuaPlus::LuaObject worldViewObject(LuaPlus::LuaStackObject(state, 1));
  CUIWorldView* const worldView = SCR_FromLua_CUIWorldView(worldViewObject, state);
  if (moho::CameraImpl* const camera = worldView->GetCamera(); camera != nullptr) {
    LuaPlus::LuaStackObject yArg(state, 3);
    if (lua_type(state->m_state, 3) != LUA_TNUMBER) {
      LuaPlus::LuaStackObject::TypeError(&yArg, "number");
    }
    const float y = static_cast<float>(lua_tonumber(state->m_state, 3));

    LuaPlus::LuaStackObject xArg(state, 2);
    if (lua_type(state->m_state, 2) != LUA_TNUMBER) {
      LuaPlus::LuaStackObject::TypeError(&xArg, "number");
    }
    float zoomAnchor[2] = {static_cast<float>(lua_tonumber(state->m_state, 2)), y};
    camera->CameraSetPivot(moho::math::Vector2f(zoomAnchor[0], zoomAnchor[1]));

    moho::CameraImpl* const wheelCamera = worldView->GetCamera();
    LuaPlus::LuaStackObject wheelDeltaArg(state, 5);
    if (lua_type(state->m_state, 5) != LUA_TNUMBER) {
      LuaPlus::LuaStackObject::TypeError(&wheelDeltaArg, "number");
    }
    const float wheelDelta = static_cast<float>(lua_tonumber(state->m_state, 5));

    LuaPlus::LuaStackObject wheelRotArg(state, 4);
    if (lua_type(state->m_state, 4) != LUA_TNUMBER) {
      LuaPlus::LuaStackObject::TypeError(&wheelRotArg, "number");
    }
    const float wheelRotation = static_cast<float>(lua_tonumber(state->m_state, 4));
    wheelCamera->CameraZoom(wheelRotation / wheelDelta);
  }

  return 0;
}

/**
 * Unwraps raw Lua callback context and forwards to `cfunc_UnProjectL`.
 */
int moho::cfunc_UnProject(
  lua_State* const luaContext
)
{
  return cfunc_UnProjectL(ResolveBindingState(luaContext));
}

/**
 * Publishes the global `UnProject(self, screenPos)` Lua binder.
 */
moho::CScrLuaInitForm* moho::func_UnProject_LuaFuncDef()
{
  static CScrLuaBinder binder(
    moho::SCR_UserLuaInitSet(), "UnProject", &moho::cfunc_UnProject, nullptr, "<global>", kUnProjectHelpText
  );
  return &binder;
}

/**
 * Resolves one world-view camera and converts a screen-space `Vector2` into
 * a world-space `Vector3` surface point.
 */
int moho::cfunc_UnProjectL(
  LuaPlus::LuaState* const state
)
{
  moho::SCR_ExpectExactArgs(state, 2, kUnProjectHelpText);

  const LuaPlus::LuaObject worldViewObject(LuaPlus::LuaStackObject(state, 1));
  CUIWorldView* const worldView = SCR_FromLua_CUIWorldView(worldViewObject, state);
  moho::CameraImpl* const camera = worldView->GetCamera();

  const LuaPlus::LuaObject screenPointObject(LuaPlus::LuaStackObject(state, 2));
  const moho::math::Vector2f screenPoint = SCR_FromLuaCopy<moho::math::Vector2f>(screenPointObject);

  const moho::math::Vector3f worldPoint = camera->CameraScreenToSurface(screenPoint);
  LuaPlus::LuaObject worldPointObject = SCR_ToLua<moho::math::Vector3f>(state, worldPoint);
  worldPointObject.PushStack(state);
  return 1;
}

/**
 * Unwraps raw Lua callback context and forwards to
 * `cfunc_CUIWorldViewProjectL`.
 */
int moho::cfunc_CUIWorldViewProject(
  lua_State* const luaContext
)
{
  return cfunc_CUIWorldViewProjectL(ResolveBindingState(luaContext));
}

/**
 * Publishes the `CUIWorldView:Project(self, worldPos)` Lua binder.
 */
moho::CScrLuaInitForm* moho::func_CUIWorldViewProject_LuaFuncDef()
{
  static CScrLuaBinder binder(
    moho::SCR_UserLuaInitSet(),
    "Project",
    &moho::cfunc_CUIWorldViewProject,
    &moho::CScrLuaMetatableFactory<moho::CUIWorldView>::Instance(),
    "CUIWorldView",
    kCUIWorldViewProjectHelpText
  );
  return &binder;
}

/**
 * Projects one world-space `Vector3` into world-view control-space
 * coordinates and returns one `Vector2` (or nil when camera is absent).
 */
int moho::cfunc_CUIWorldViewProjectL(
  LuaPlus::LuaState* const state
)
{
  moho::SCR_ExpectExactArgs(state, 2, kCUIWorldViewProjectHelpText);

  const LuaPlus::LuaObject worldViewObject(LuaPlus::LuaStackObject(state, 1));
  CUIWorldView* const worldView = SCR_FromLua_CUIWorldView(worldViewObject, state);
  moho::CameraImpl* const camera = worldView->GetCamera();
  if (camera == nullptr) {
    lua_pushnil(state->m_state);
    (void)lua_gettop(state->m_state);
    return 1;
  }

  const LuaPlus::LuaObject worldPointObject(LuaPlus::LuaStackObject(state, 2));
  const moho::math::Vector3f worldPoint = SCR_FromLuaCopy<moho::math::Vector3f>(worldPointObject);

  const float height = worldView->Layout(moho::CMauiControl::kLayoutHeight);
  const float width = worldView->Layout(moho::CMauiControl::kLayoutWidth);

  const moho::math::Vector2f projectedPoint = camera->CameraGetView().Project(worldPoint, 0.0f, width, height, 0.0f);
  LuaPlus::LuaObject projectedPointObject = SCR_ToLua<moho::math::Vector2f>(state, projectedPoint);
  projectedPointObject.PushStack(state);
  return 1;
}
namespace
{
  constexpr const char* kCUIWorldViewInitHelpText =
    "moho.UIWorldView:__init(parent_control, cameraName, depth, isMiniMap, trackCamera)";
}

/**
 * Constructs a world-view UI control: the CMauiControl base, the members (two command-mode blocks and the build-drag
 * preview among them), the camera, optional world-camera/minimap promotion, viewport registration.
 */
moho::CUIWorldView::CUIWorldView(
  LuaPlus::LuaObject* const luaObj,
  moho::CMauiControl* const parent,
  const char* const name,
  const int depth,
  const bool isMiniMap,
  const char* const cameraTrack
)
  : CMauiControl(luaObj, parent, fa::string("World View"))
  , mIsMiniMap(isMiniMap)
  , mWorldViewDepth(depth)
  , mWldSession(moho::WLD_GetActiveSession())
  , mCameraTrack(cameraTrack)
{
  SetDebugName(fa::string(name));

  moho::STIMap* const map = mWldSession->mWldMap->mTerrainRes->mMap;
  LuaPlus::LuaState* const activeState = luaObj->GetActiveState();
  moho::RCamManager* const camManager = moho::CAM_GetManager();
  mCamera.reset(camManager->CreateCamera(scfa::StrArg(name), *map, activeState));

  if (_stricmp(name, "WorldCamera") == 0) {
    moho::func_SetWorldCamera(mCamera.get());
  }

  if (isMiniMap) {
    mCamera->SetLODScale(moho::cam_DefaultMiniLOD);
    mCamera->CanShake(false);
  }

  // The root frame's `mTargetHead` picks the viewport head.
  moho::ren_Viewport->AddWorldView(this, static_cast<moho::CMauiFrame*>(mRootFrame)->mTargetHead, mWorldViewDepth);

  SetNeedsFrameUpdate(true);

  LuaPlus::LuaObject module =
    moho::SCR_Import(moho::g_UIManager->mLuaState, scfa::StrArg("/lua/ui/controls/worldview.lua"));
  if (!module.IsNil()) {
    LuaPlus::LuaObject params = module["WorldViewParams"];
    if (params.IsTable()) {
      if (!params["ui_SelectTolerance"].IsNil()) {
        moho::ui_SelectTolerance = params["ui_SelectTolerance"].GetNumber();
      }
      if (!params["ui_DisableCursorFixing"].IsNil()) {
        moho::ui_DisableCursorFixing = params["ui_DisableCursorFixing"].GetBoolean();
      }
      if (!params["ui_ExtractSnapTolerance"].IsNil()) {
        moho::ui_ExtractSnapTolerance = params["ui_ExtractSnapTolerance"].GetNumber();
      }
    }
  }
}

scfa::RType* moho::CUIWorldView::sType = nullptr;

/**
 * Returns the cached reflection type for `CUIWorldView`, resolving it through
 * RTTI on first use.
 */
scfa::RType* moho::CUIWorldView::StaticGetClass()
{
  if (sType == nullptr) {
    sType = scfa::LookupRType(typeid(CUIWorldView));
  }
  return sType;
}

scfa::RType* moho::CUIWorldView::GetClass() const
{
  return StaticGetClass();
}

/**
 * Builds the reflected reference the Lua bridge upcasts from - this pointer
 * plus the type the slot above resolves.
 */
scfa::RRef moho::CUIWorldView::GetDerivedObjectRef()
{
  return scfa::MakeSelfRef(this);
}

/**
 * Cancels any dragger still held and takes this view out of the global viewport. Everything after that is member
 * destruction, in reverse declaration order: the selection-dragger link, the camera-track name, the build-drag preview.
 */
moho::CUIWorldView::~CUIWorldView()
{
  // A dragger outlives the control that posted it, so a view destroyed mid-drag
  // leaves the global lane pointing into freed memory.
  if (IMauiDragger* const currentDragger = func_GetCurrentDragger(); currentDragger != nullptr) {
    currentDragger->OnCurrentDraggerReplaced();
    (void)func_SetCurDragger(nullptr);
    sCurrentDraggerKeycode = 0;
  }

  ren_Viewport->RemoveWorldView(this);

  // Added in our engine implementation (issue #480): a game that ended leaves no frame to say so
  // (UI_PlacingBuilding).
  sPlacingBuilding.store(false);
  if (sMainWorldView == this) {
    sMainWorldView = nullptr;
    sGamePlaying.store(false);
  }
}

/**
 * Lua constructor worker for CUIWorldView:__init. See header.
 */
int moho::cfunc_CUIWorldView__initL(
  LuaPlus::LuaState* const state
)
{
  const int argumentCount = lua_gettop(state->m_state);
  if (argumentCount < 4 || argumentCount > 6) {
    LuaPlus::LuaState::Error(
      state, "%s\n  accepts %d to %d arguments, but received %d", kCUIWorldViewInitHelpText, 4, 6, argumentCount
    );
  }

  LuaPlus::LuaObject parentObject(LuaPlus::LuaStackObject(state, 2));
  CMauiControl* const parent = SCR_FromLua_CMauiControl(parentObject, state);

  fa::string trackCamera;
  bool isMiniMap = false;

  if (lua_gettop(state->m_state) == 5) {
    if (LuaPlus::LuaStackObject(state, 5).GetBoolean()) {
      LuaPlus::LuaState::Error(state, "A minimap view needs a view to follow");
      return 0;
    }
  } else if (lua_gettop(state->m_state) == 6) {
    isMiniMap = LuaPlus::LuaStackObject(state, 5).GetBoolean();
    LuaPlus::LuaStackObject trackArg(state, 6);
    const char* const trackStr = lua_tostring(state->m_state, 6);
    if (trackStr == nullptr) {
      trackArg.TypeError("string");
    }
    trackCamera = fa::string(trackStr, std::strlen(trackStr));
  }

  void* const storage = AllocateZeroedUiObject<void>(sizeof(CUIWorldView));
  CUIWorldView* worldView = nullptr;
  if (storage != nullptr) {
    LuaPlus::LuaObject selfObject(LuaPlus::LuaStackObject(state, 1));

    LuaPlus::LuaStackObject depthArg(state, 4);
    if (lua_type(state->m_state, 4) != LUA_TNUMBER) {
      depthArg.TypeError("number");
    }
    const int depth = static_cast<int>(lua_tonumber(state->m_state, 4));

    LuaPlus::LuaStackObject nameArg(state, 3);
    const char* const cameraName = lua_tostring(state->m_state, 3);
    if (cameraName == nullptr) {
      nameArg.TypeError("string");
    }

    worldView = new (storage) CUIWorldView(&selfObject, parent, cameraName, depth, isMiniMap, trackCamera.c_str());
  }

  worldView->DoInit();
  worldView->mLuaObj.PushStack(state);
  return 1;
}

/**
 * Unwraps raw Lua callback context and forwards to `cfunc_CUIWorldView__initL`.
 */
int moho::cfunc_CUIWorldView__init(
  lua_State* const luaContext
)
{
  return cfunc_CUIWorldView__initL(ResolveBindingState(luaContext));
}

/**
 * Publishes the `CUIWorldView:__init(...)` Lua constructor binder.
 */
moho::CScrLuaInitForm* moho::func_CUIWorldView__init_LuaFuncDef()
{
  static CScrLuaBinder binder(
    moho::SCR_UserLuaInitSet(),
    "__init",
    &moho::cfunc_CUIWorldView__init,
    &moho::CScrLuaMetatableFactory<moho::CUIWorldView>::Instance(),
    "CUIWorldView",
    kCUIWorldViewInitHelpText
  );
  return &binder;
}

/**
 * Unwraps raw Lua callback context and forwards to
 * `cfunc_CUIWorldViewCameraResetL`.
 */
int moho::cfunc_CUIWorldViewCameraReset(
  lua_State* const luaContext
)
{
  return cfunc_CUIWorldViewCameraResetL(ResolveBindingState(luaContext));
}

/**
 * Publishes the `CUIWorldView:CameraReset()` Lua binder.
 */
moho::CScrLuaInitForm* moho::func_CUIWorldViewCameraReset_LuaFuncDef()
{
  static CScrLuaBinder binder(
    moho::SCR_UserLuaInitSet(),
    "CameraReset",
    &moho::cfunc_CUIWorldViewCameraReset,
    &moho::CScrLuaMetatableFactory<moho::CUIWorldView>::Instance(),
    "CUIWorldView",
    kCUIWorldViewCameraResetHelpText
  );
  return &binder;
}

/**
 * Resets one world-view camera and returns the world-view Lua object.
 */
int moho::cfunc_CUIWorldViewCameraResetL(
  LuaPlus::LuaState* const state
)
{
  moho::SCR_ExpectExactArgs(state, 1, kCUIWorldViewCameraResetHelpText);

  LuaPlus::LuaObject worldViewObject(LuaPlus::LuaStackObject(state, 1));
  CUIWorldView* const worldView = SCR_FromLua_CUIWorldView(worldViewObject, state);
  if (moho::CameraImpl* const camera = worldView->GetCamera(); camera != nullptr) {
    camera->CameraReset();
  }

  worldView->mLuaObj.PushStack(state);
  return 1;
}

/**
 * Unwraps raw Lua callback context and forwards to
 * `cfunc_CUIWorldViewGetsGlobalCameraCommandsL`.
 */
int moho::cfunc_CUIWorldViewGetsGlobalCameraCommands(
  lua_State* const luaContext
)
{
  return cfunc_CUIWorldViewGetsGlobalCameraCommandsL(ResolveBindingState(luaContext));
}

/**
 * Publishes the `CUIWorldView:GetsGlobalCameraCommands(bool)` Lua binder.
 */
moho::CScrLuaInitForm* moho::func_CUIWorldViewGetsGlobalCameraCommands_LuaFuncDef()
{
  static CScrLuaBinder binder(
    moho::SCR_UserLuaInitSet(),
    "GetsGlobalCameraCommands",
    &moho::cfunc_CUIWorldViewGetsGlobalCameraCommands,
    &moho::CScrLuaMetatableFactory<moho::CUIWorldView>::Instance(),
    "CUIWorldView",
    kCUIWorldViewGetsGlobalCameraCommandsHelpText
  );
  return &binder;
}

/**
 * Updates one world-view global-camera-command flag and returns the
 * world-view Lua object.
 */
int moho::cfunc_CUIWorldViewGetsGlobalCameraCommandsL(
  LuaPlus::LuaState* const state
)
{
  moho::SCR_ExpectExactArgs(state, 2, kCUIWorldViewGetsGlobalCameraCommandsHelpText);

  LuaPlus::LuaObject worldViewObject(LuaPlus::LuaStackObject(state, 1));
  CUIWorldView* const worldView = SCR_FromLua_CUIWorldView(worldViewObject, state);

  LuaPlus::LuaStackObject getsCommandsArg(state, 2);
  worldView->mGlobalCameraCommands =
    getsCommandsArg.GetBoolean() ? static_cast<std::uint8_t>(1u) : static_cast<std::uint8_t>(0u);

  worldView->mLuaObj.PushStack(state);
  return 1;
}

/**
 * Unwraps raw Lua callback context and forwards to
 * `cfunc_CUIWorldViewGetRightMouseButtonOrderL`.
 */
int moho::cfunc_CUIWorldViewGetRightMouseButtonOrder(
  lua_State* const luaContext
)
{
  return cfunc_CUIWorldViewGetRightMouseButtonOrderL(ResolveBindingState(luaContext));
}

/**
 * Publishes the `CUIWorldView:GetRightMouseButtonOrder()` Lua binder.
 */
moho::CScrLuaInitForm* moho::func_CUIWorldViewGetRightMouseButtonOrder_LuaFuncDef()
{
  static CScrLuaBinder binder(
    moho::SCR_UserLuaInitSet(),
    "GetRightMouseButtonOrder",
    &moho::cfunc_CUIWorldViewGetRightMouseButtonOrder,
    &moho::CScrLuaMetatableFactory<moho::CUIWorldView>::Instance(),
    "CUIWorldView",
    kCUIWorldViewGetRightMouseButtonOrderHelpText
  );
  return &binder;
}

/**
 * Resolves the active right-click action from world-session cursor context
 * and returns the order lexical token string (or nil when no order applies).
 */
int moho::cfunc_CUIWorldViewGetRightMouseButtonOrderL(
  LuaPlus::LuaState* const state
)
{
  moho::SCR_ExpectExactArgs(state, 1, kCUIWorldViewGetRightMouseButtonOrderHelpText);

  LuaPlus::LuaObject unused;

  CWldSession* const activeSession = WLD_GetActiveSession();
  moho::MouseInfo& sessionCursor = activeSession->CursorInfo();
  if (sessionCursor.mHitValid != 0u) {
    CommandModeData commandMode{};
    (void)func_GetRightMouseButtonAction(&commandMode, &sessionCursor, 0, activeSession);

    if (commandMode.mMode == COMMOD_Order) {
      scfa::RRef commandCapRef{};
      commandCapRef = scfa::MakeRRef<moho::ERuleBPUnitCommandCaps>(&commandMode.mCommandCaps);
      const fa::string commandLexical = commandCapRef.GetLexical();
      lua_pushstring(state->m_state, commandLexical.c_str());
      (void)lua_gettop(state->m_state);
      return 1;
    }
  }

  lua_pushnil(state->m_state);
  (void)lua_gettop(state->m_state);
  return 1;
}

/**
 * Unwraps raw Lua callback context and forwards to
 * `cfunc_CUIWorldViewHasHighlightCommandL`.
 */
int moho::cfunc_CUIWorldViewHasHighlightCommand(
  lua_State* const luaContext
)
{
  return cfunc_CUIWorldViewHasHighlightCommandL(ResolveBindingState(luaContext));
}

/**
 * Publishes the `CUIWorldView:HasHighlightCommand()` Lua binder.
 */
moho::CScrLuaInitForm* moho::func_CUIWorldViewHasHighlightCommand_LuaFuncDef()
{
  static CScrLuaBinder binder(
    moho::SCR_UserLuaInitSet(),
    "HasHighlightCommand",
    &moho::cfunc_CUIWorldViewHasHighlightCommand,
    &moho::CScrLuaMetatableFactory<moho::CUIWorldView>::Instance(),
    "CUIWorldView",
    kCUIWorldViewHasHighlightCommandHelpText
  );
  return &binder;
}

/**
 * Returns whether the active world-session cursor currently has one
 * highlight command id.
 */
int moho::cfunc_CUIWorldViewHasHighlightCommandL(
  LuaPlus::LuaState* const state
)
{
  moho::SCR_ExpectExactArgs(state, 1, kCUIWorldViewHasHighlightCommandHelpText);

  CWldSession* const activeSession = WLD_GetActiveSession();
  const moho::MouseInfo& sessionCursor = activeSession->CursorInfo();
  lua_pushboolean(state->m_state, sessionCursor.mIsDragger != -1);
  (void)lua_gettop(state->m_state);
  return 1;
}

/**
 * Unwraps raw Lua callback context and forwards to
 * `cfunc_CUIWorldShowConvertToPatrolCursorL`.
 */
int moho::cfunc_CUIWorldShowConvertToPatrolCursor(
  lua_State* const luaContext
)
{
  return cfunc_CUIWorldShowConvertToPatrolCursorL(ResolveBindingState(luaContext));
}

/**
 * Publishes the `CUIWorldView:ShowConvertToPatrolCursor()` Lua binder.
 */
moho::CScrLuaInitForm* moho::func_CUIWorldShowConvertToPatrolCursor_LuaFuncDef()
{
  static CScrLuaBinder binder(
    moho::SCR_UserLuaInitSet(),
    "ShowConvertToPatrolCursor",
    &moho::cfunc_CUIWorldShowConvertToPatrolCursor,
    &moho::CScrLuaMetatableFactory<moho::CUIWorldView>::Instance(),
    "CUIWorldView",
    kCUIWorldShowConvertToPatrolCursorHelpText
  );
  return &binder;
}

/**
 * Returns one world-view flag controlling patrol-convert cursor display.
 */
int moho::cfunc_CUIWorldShowConvertToPatrolCursorL(
  LuaPlus::LuaState* const state
)
{
  moho::SCR_ExpectExactArgs(state, 1, kCUIWorldShowConvertToPatrolCursorHelpText);

  LuaPlus::LuaObject worldViewObject(LuaPlus::LuaStackObject(state, 1));
  CUIWorldView* const worldView = SCR_FromLua_CUIWorldView(worldViewObject, state);
  lua_pushboolean(state->m_state, worldView->mConvertToPatrolCursor != 0);
  (void)lua_gettop(state->m_state);
  return 1;
}

/**
 * Unwraps raw Lua callback context and forwards to
 * `cfunc_CUIWorldViewUnlockInputL`.
 */
int moho::cfunc_CUIWorldViewUnlockInput(
  lua_State* const luaContext
)
{
  return cfunc_CUIWorldViewUnlockInputL(ResolveBindingState(luaContext));
}

/**
 * Publishes the `CUIWorldView:UnlockInput(camera)` Lua binder.
 */
moho::CScrLuaInitForm* moho::func_CUIWorldViewUnlockInput_LuaFuncDef()
{
  static CScrLuaBinder binder(
    moho::SCR_UserLuaInitSet(),
    "UnlockInput",
    &moho::cfunc_CUIWorldViewUnlockInput,
    &moho::CScrLuaMetatableFactory<moho::CUIWorldView>::Instance(),
    "CUIWorldView",
    kCUIWorldViewUnlockInputHelpText
  );
  return &binder;
}

/**
 * Decrements one world-view input-lock counter lane.
 */
int moho::cfunc_CUIWorldViewUnlockInputL(
  LuaPlus::LuaState* const state
)
{
  moho::SCR_ExpectExactArgs(state, 1, kCUIWorldViewUnlockInputHelpText);

  LuaPlus::LuaObject worldViewObject(LuaPlus::LuaStackObject(state, 1));
  CUIWorldView* const worldView = SCR_FromLua_CUIWorldView(worldViewObject, state);
  --worldView->mInputLocks;
  return 0;
}

/**
 * Unwraps raw Lua callback context and forwards to
 * `cfunc_CUIWorldViewLockInputL`.
 */
int moho::cfunc_CUIWorldViewLockInput(
  lua_State* const luaContext
)
{
  return cfunc_CUIWorldViewLockInputL(ResolveBindingState(luaContext));
}

/**
 * Publishes the `CUIWorldView:LockInput(camera)` Lua binder.
 */
moho::CScrLuaInitForm* moho::func_CUIWorldViewLockInput_LuaFuncDef()
{
  static CScrLuaBinder binder(
    moho::SCR_UserLuaInitSet(),
    "LockInput",
    &moho::cfunc_CUIWorldViewLockInput,
    &moho::CScrLuaMetatableFactory<moho::CUIWorldView>::Instance(),
    "CUIWorldView",
    kCUIWorldViewLockInputHelpText
  );
  return &binder;
}

/**
 * Increments one world-view input-lock counter lane.
 */
int moho::cfunc_CUIWorldViewLockInputL(
  LuaPlus::LuaState* const state
)
{
  moho::SCR_ExpectExactArgs(state, 1, kCUIWorldViewLockInputHelpText);

  LuaPlus::LuaObject worldViewObject(LuaPlus::LuaStackObject(state, 1));
  CUIWorldView* const worldView = SCR_FromLua_CUIWorldView(worldViewObject, state);
  ++worldView->mInputLocks;
  return 0;
}

/**
 * Unwraps raw Lua callback context and forwards to
 * `cfunc_CUIWorldViewIsInputLockedL`.
 */
int moho::cfunc_CUIWorldViewIsInputLocked(
  lua_State* const luaContext
)
{
  return cfunc_CUIWorldViewIsInputLockedL(ResolveBindingState(luaContext));
}

/**
 * Publishes the `CUIWorldView:IsInputLocked(camera)` Lua binder.
 */
moho::CScrLuaInitForm* moho::func_CUIWorldViewIsInputLocked_LuaFuncDef()
{
  static CScrLuaBinder binder(
    moho::SCR_UserLuaInitSet(),
    "IsInputLocked",
    &moho::cfunc_CUIWorldViewIsInputLocked,
    &moho::CScrLuaMetatableFactory<moho::CUIWorldView>::Instance(),
    "CUIWorldView",
    kCUIWorldViewIsInputLockedHelpText
  );
  return &binder;
}

/**
 * Returns whether one world-view input-lock counter lane is positive.
 */
int moho::cfunc_CUIWorldViewIsInputLockedL(
  LuaPlus::LuaState* const state
)
{
  moho::SCR_ExpectExactArgs(state, 1, kCUIWorldViewIsInputLockedHelpText);

  LuaPlus::LuaObject worldViewObject(LuaPlus::LuaStackObject(state, 1));
  CUIWorldView* const worldView = SCR_FromLua_CUIWorldView(worldViewObject, state);
  lua_pushboolean(state->m_state, worldView->mInputLocks > 0);
  (void)lua_gettop(state->m_state);
  return 1;
}

/**
 * Unwraps raw Lua callback context and forwards to
 * `cfunc_CUIWorldViewSetHighlightEnabledL`.
 */
int moho::cfunc_CUIWorldViewSetHighlightEnabled(
  lua_State* const luaContext
)
{
  return cfunc_CUIWorldViewSetHighlightEnabledL(ResolveBindingState(luaContext));
}

/**
 * Publishes the `CUIWorldView:SetHighlightEnabled(bool)` Lua binder.
 */
moho::CScrLuaInitForm* moho::func_CUIWorldViewSetHighlightEnabled_LuaFuncDef()
{
  static CScrLuaBinder binder(
    moho::SCR_UserLuaInitSet(),
    "SetHighlightEnabled",
    &moho::cfunc_CUIWorldViewSetHighlightEnabled,
    &moho::CScrLuaMetatableFactory<moho::CUIWorldView>::Instance(),
    "CUIWorldView",
    kCUIWorldViewSetHighlightEnabledHelpText
  );
  return &binder;
}

/**
 * Updates one world-view highlight-enabled boolean lane.
 */
int moho::cfunc_CUIWorldViewSetHighlightEnabledL(
  LuaPlus::LuaState* const state
)
{
  moho::SCR_ExpectExactArgs(state, 2, kCUIWorldViewSetHighlightEnabledHelpText);

  LuaPlus::LuaObject worldViewObject(LuaPlus::LuaStackObject(state, 1));
  CUIWorldView* const worldView = SCR_FromLua_CUIWorldView(worldViewObject, state);
  LuaPlus::LuaStackObject enabledArg(state, 2);
  worldView->mHighlightEnabled =
    enabledArg.GetBoolean() ? static_cast<std::uint8_t>(1u) : static_cast<std::uint8_t>(0u);
  return 0;
}

/**
 * Toggles the world view's participation in viewport rendering: forwards the hidden state to the CMauiControl base,
 * then removes (when hiding) or adds (when showing) the render-world-view into the global viewport.
 */
void moho::CUIWorldView::SetHidden(
  const bool hidden
)
{
  CMauiControl::SetHidden(hidden);

  auto* const renderView = static_cast<IRenderWorldView*>(this);
  if (hidden) {
    ren_Viewport->RemoveWorldView(renderView);
  } else {
    // The root frame's `mTargetHead` picks the viewport head.
    ren_Viewport->AddWorldView(renderView, static_cast<CMauiFrame*>(mRootFrame)->mTargetHead, mWorldViewDepth);
  }
}

/**
 * Refreshes world-view viewport lazy-var bounds when drawing world content,
 * otherwise dispatches optional overlay draw callback state.
 */
void moho::CUIWorldView::DoRender(
  CD3DPrimBatcher* const primBatcher,
  const std::int32_t drawMask
)
{
  if (drawMask == 1) {
    const float left = Layout(kLayoutLeft);
    const float top = Layout(kLayoutTop);
    const float width = Layout(kLayoutWidth);
    const float height = Layout(kLayoutHeight);

    if (mCachedViewLeft != left || mCachedViewTop != top || mCachedViewWidth != width || mCachedViewHeight != height) {
      mCachedViewLeft = left;
      mCachedViewTop = top;
      mCachedViewWidth = width;
      mCachedViewHeight = height;

      // `mCamera` is the world view's own camera. This is the one
      // and only place that pushes the
      // Lua-driven on-screen rect (worldview.lua resizes mLeftLV/Top/
      // Right/Bottom as part of its own layout pass) down to the camera;
      // without it the camera keeps the {0,0}/{1,1} unit placeholder its own
      // constructor seeds, so its frustum never covers real screen space and
      // nothing is ever collected to render (confirmed live via dbgrun:
      // MeshRenderer::Batch's frustum-volume query returned zero instances
      // every frame with the camera stuck at viewport width=1).
      if (moho::CameraImpl* const camera = mCamera.get(); camera != nullptr) {
        // CameraSetViewport treats that second argument as a size (it derives the
        // aspect as x/y and normalises row 1 by 1/x), so those two lanes are the
        // control extent, not its right/bottom edges. The invented `right - left` /
        // `bottom - top` gave the minimap a 228x19 viewport - a sliver a few pixels
        // tall - instead of its real 253x211.
        camera->CameraSetViewport(moho::math::Vector2f(left, top), moho::math::Vector2f(width, height));
      }
    }
    return;
  }

  // Any other pass draws the selection dragger this view posted, if it is still
  // alive: `ISelectionDragger::Render`.
  if (ISelectionDragger* const selectionDragger = mSelectionDragger.GetObjectPtr(); selectionDragger != nullptr) {
    selectionDragger->Render(primBatcher);
  }
}

/** see the declaration. */
void moho::CUIWorldView::UpdateSelection(
  const moho::math::Vector2f& mouseScreenPos
)
{
  MouseInfo hit;
  hit.mIsDragger = 0;
  hit.mMouseScreenPos.y = platform::kPositiveNaN;
  hit.mMouseWorldPos = mCamera->CameraScreenToSurface(mouseScreenPos);
  const bool raycastHitWorld = IsValidVector3f(hit.mMouseWorldPos);
  hit.mHitValid = raycastHitWorld ? 1u : 0u;

  if (mCursorInside == 0u) {
    // Cursor left the view since the last update: persist the fresh raycast
    // and skip the full selection/highlight/extractor-snap pass entirely.
    mWldSession->CursorInfo() = hit;
    return;
  }

  UserEntity* bestCandidate = nullptr;

  if (raycastHitWorld) {
    const GeomCamera3& cameraView = mCamera->CameraGetView();
    const float cameraZoom = mCamera->CameraGetTargetZoom();

    // Added in our engine implementation (issue #480): `pulled`, the pick of what pulls the cursor from further away
    // (UI_SetCursorPull), by its bounds at any zoom, as it is what the cursor is beside.
    const auto nearestWithin = [&](const float tolerance, const bool pulled) -> UserEntity* {
      scfa::Rect2f selectionRect{};
      selectionRect.x0 = mouseScreenPos.x - tolerance;
      selectionRect.x1 = mouseScreenPos.x + tolerance;
      selectionRect.z0 = mouseScreenPos.y - tolerance;
      selectionRect.z1 = mouseScreenPos.y + tolerance;
      CGeomSolid3 selectionSolid = cameraView.Unproject(selectionRect);

      UserEntity* nearest = nullptr;
      scfa::fastvector<UserEntity*> collected;
      auto* const spatialDb = mWldSession->GetEntitySpatialDbStorage();
      const EEntityType volumeEntityMask = (cameraZoom <= moho::ui_ReclaimPropZoom)
        ? static_cast<EEntityType>(ENTITYTYPE_Unit | ENTITYTYPE_Prop)
        : ENTITYTYPE_Unit;
      (void)spatialDb->CollectInVolume(collected, volumeEntityMask, &selectionSolid);

      float bestDistSq = std::numeric_limits<float>::max();

      for (UserEntity* const candidate : collected) {
        if (candidate->mVariableData.mIsDead) {
          continue;
        }
        if (pulled && !PullsCursor(*candidate, mWldSession->GetFocusUserArmy())) {
          continue;
        }

        // SELECTABLE, or FERRYBEACON, or (not) UNTARGETABLE.
        bool included = candidate->IsInCategory("SELECTABLE");
        if (!included) {
          included = candidate->IsInCategory("FERRYBEACON") || !candidate->IsInCategory("UNTARGETABLE");
        }
        if (!included) {
          continue;
        }

        bool isOnCarrier = false;
        if (UserEntity* const attachmentParent = candidate->GetAttachmentParent()) {
          isOnCarrier = attachmentParent->IsInCategory("CARRIER");
        }
        if (isOnCarrier) {
          continue;
        }

        // Strategic-icon suppression bit; see CWldSession.cpp's identical
        // `kStrategicIconEntitySuppressedMask` local constant for the byte-offset
        // evidence this bit shares.
        constexpr std::uint32_t kStrategicIconEntitySuppressedMask = 0x20u;
        UserUnit* const candidateAsUnit = candidate->IsUserUnit();
        if (
          candidateAsUnit != nullptr && (candidateAsUnit->mIntelStateFlags & kStrategicIconEntitySuppressedMask) != 0u
        ) {
          continue;
        }

        const std::int32_t focusArmy = mWldSession->FocusArmy;
        UserArmy* const focusArmyPtr = (focusArmy < 0) ? nullptr : mWldSession->userArmies[focusArmy];
        const bool ownedByFocusArmy = candidate->mArmy == focusArmyPtr;
        const bool visibleOnPlayableMap =
          mWldSession->GetSTIMap()->IsPlayable(candidate->mVariableData.mCurTransform.pos_) &&
          (candidateAsUnit == nullptr || !candidateAsUnit->mUnitVarDat.mIsBusy);
        if (!ownedByFocusArmy && !visibleOnPlayableMap) {
          continue;
        }

        if (MeshInstance* const mesh = candidate->mMeshInstance) {
          const REntityBlueprint* const blueprint = candidate->mParams.mBlueprint;
          if (!pulled && blueprint->IsMobile() && blueprint->mUseOOBTestZoom > cameraZoom) {
            // Tight zoom on a mobile unit: exact oriented-mesh pick test
            // against the camera's screen-point pick ray.
            const GeomLine3 pickRay = cameraView.Unproject(mouseScreenPos);
            const moho::math::Line3f wmPickRay(pickRay.pos, pickRay.dir);
            mesh->UpdateInterpolatedFields();
            if (!moho::math::TestLine3Box3(wmPickRay, mesh->box)) {
              continue;
            }
          } else {
            // Otherwise a cheap axis-aligned mesh-bounds test, adjusted by the
            // blueprint's selection-mesh top-weighting and X/Z rescale knobs.
            mesh->UpdateInterpolatedFields();
            float boxXMin = mesh->xMin;
            float boxXMax = mesh->xMax;
            float boxYMin = mesh->yMin;
            float boxYMax = mesh->yMax;
            float boxZMin = mesh->zMin;
            float boxZMax = mesh->zMax;

            if (blueprint->mSelectionMeshUseTopAmount <= 0.0f) {
              boxYMax = boxYMax - ((boxYMax - boxYMin) * blueprint->mSelectionYOffset);
            } else {
              boxYMin = ((1.0f - blueprint->mSelectionMeshUseTopAmount) * (boxYMax - boxYMin)) + boxYMin;
            }
            if (blueprint->mSelectionMeshScaleX != 1.0f) {
              const float centerX = (boxXMin + boxXMax) * 0.5f;
              const float halfX = (boxXMax - centerX) * blueprint->mSelectionMeshScaleX;
              boxXMax = centerX + halfX;
              boxXMin = centerX - halfX;
            }
            if (blueprint->mSelectionMeshScaleZ != 1.0f) {
              const float centerZ = (boxZMin + boxZMax) * 0.5f;
              const float halfZ = (boxZMax - centerZ) * blueprint->mSelectionMeshScaleZ;
              boxZMax = centerZ + halfZ;
              boxZMin = centerZ - halfZ;
            }

            const moho::math::AxisAlignedBox3f selectionBounds{
              {boxXMin, boxYMin, boxZMin}, {boxXMax, boxYMax, boxZMax}
            };
            if (!selectionSolid.Intersects(selectionBounds)) {
              continue;
            }
          }
        }

        // Interpolation alpha reads the still-zero (from entry) `mIsDragger`
        // scratch slot - i.e. always 0.0f (last-known/non-interpolated pose).
        moho::math::Vector3f seenPosition = candidate->GetInterpolatedPosition(0.0f);
        // Changed in our engine implementation (`ui_StrategicIconsOnBody`): the nearest is the one whose icon the
        // cursor is on, not whose feet, which a large unit has further from its icon than a small one beside it.
        seenPosition.y += ShownIconLift(*candidate, *mCamera);
        const moho::math::Vector2f projected = cameraView.Project(seenPosition);
        const float dx = projected.x - mouseScreenPos.x;
        const float dy = projected.y - mouseScreenPos.y;
        const float distSq = (dx * dx) + (dy * dy);

        const bool preferOverNearest =
          nearest != nullptr && nearest->IsUserUnit() == nullptr && candidateAsUnit != nullptr;
        if (bestDistSq > distSq || preferOverNearest) {
          bestDistSq = distSq;
          nearest = candidate;
        }
      }
      return nearest;
    };
    bestCandidate = nearestWithin(ui_SelectTolerance, false);
    if (bestCandidate == nullptr && !mIsMiniMap && sCursorPull.reach > ui_SelectTolerance) {
      bestCandidate = nearestWithin(sCursorPull.reach, true);
    }

    if (bestCandidate != nullptr) {
      // Redirect hover from an unfinished unit to its builder when the
      // builder is alive/not-destroy-queued and its blueprint's own name
      // matches what the unfinished unit says it upgrades from.
      const std::uint32_t attachmentParentId = bestCandidate->mVariableData.mAttachmentParentRef;
      UserEntity* const attachmentParent = mWldSession->LookupEntityId(static_cast<EntId>(attachmentParentId));
      if (attachmentParent == nullptr) {
        if (UserUnit* const bestAsUnit = bestCandidate->IsUserUnit()) {
          if (bestAsUnit->IsBeingBuilt()) {
            UserEntity* const creator = bestAsUnit->mCreator.GetObjectPtr();
            if (creator != nullptr) {
              if (UserUnit* const creatorUnit = creator->IsUserUnit()) {
                if (!creatorUnit->IsDead() && !creatorUnit->DestroyQueued()) {
                  const RUnitBlueprint* const bestBlueprint = bestAsUnit->GetBlueprint();
                  const RUnitBlueprint* const creatorBlueprint = creatorUnit->GetBlueprint();
                  if (
                    _stricmp(
                      creatorBlueprint->mBlueprintId.c_str(), bestBlueprint->General.UpgradesFrom.name.c_str()
                    ) == 0
                  ) {
                    bestCandidate = creatorUnit;
                  }
                }
              }
            }
          }
        }
      } else if (UserUnit* const attachmentParentAsUnit = attachmentParent->IsUserUnit()) {
        // A unit riding a transport, or still being built inside a factory,
        // hands the hover to its attachment parent, so clicking a factory
        // selects the factory and not the unit on its roll-off pad.
        if (attachmentParentAsUnit->IsInCategory("TRANSPORTATION") || attachmentParentAsUnit->IsInCategory("FACTORY")) {
          bestCandidate = attachmentParent;
        }
      }
    }

    // Resolve hovered cargo hologram AFTER the attachmentParent->TRANSPORTATION redirect,
    // and allow holograms on the ground to take hover priority over a transport flying overhead.
    if (
      (bestCandidate == nullptr || bestCandidate->IsInCategory(fa::string("TRANSPORTATION"))) &&
      moho::ui_TransportPreOrders && mCamera != nullptr && mWldSession != nullptr
    ) {
      const auto& overrides = UserUnit::GetAllSelectionBracketPositionOverrides();
      if (!overrides.empty()) {
        const GeomCamera3& cameraView = mCamera->CameraGetView();
        float bestHoloDistSq = 900.0f;
        for (const auto& [entId, holoPos] : overrides) {
          UserEntity* const candidate = mWldSession->LookupEntityId(static_cast<EntId>(entId));
          if (candidate == nullptr || candidate->mVariableData.mIsDead != 0) {
            continue;
          }
          if (candidate->mArmy != mWldSession->GetFocusUserArmy()) {
            continue;
          }
          const moho::math::Vector2f projected = cameraView.Project(holoPos);
          const float dx = projected.x - mouseScreenPos.x;
          const float dy = projected.y - mouseScreenPos.y;
          const float distSq = (dx * dx) + (dy * dy);
          if (distSq < bestHoloDistSq) {
            bestHoloDistSq = distSq;
            bestCandidate = candidate;
          }
        }
      }
    }
  }

  // The rest of the frame's cursor-state update runs unconditionally,
  // whether or not the raycast landed on the world.
  // The id of the command node the cursor is over, or -1. This is the value
  // the whole order-interaction layer keys off: `GetLeftMouseButtonAction`
  // feeds it to `DefaultModeFromDrag`, which answers COMMOD_Move for the -1
  // sentinel (top byte 0xFF) and COMMOD_Reclaim - the "grab this command
  // node" arm that builds a `UICommandDragger` - for a real CmdId. It is also
  // what `HasHoveredCommand`, the Lua `IsDragging` binding, and the
  // shift+ctrl right-release command-strip path read.
  CmdId highlightCommandId = -1;
  if (mHighlightEnabled && !mIsMiniMap) {
    highlightCommandId =
      ResolveCommandGraphCursorHighlightIfPresent(mComGraph.get(), mCamera->CameraGetView(), mouseScreenPos);
  }

  float templateSpanZ = 0.0f;
  float templateSpanX = 0.0f;
  scfa::fastvector_n<SBuildTemplateInfo, 16> activeTemplate{};
  (void)mWldSession->GetActiveBuildTemplate(&templateSpanZ, &templateSpanX, &activeTemplate);

  // The mass-extractor snap now always runs; the hydrocarbon snap still needs an empty
  // template (HookHydroCondition).
  {
    CommandModeData leftMouseMode{};
    (void)mWldSession->GetLeftMouseButtonAction(&leftMouseMode, &mWldSession->CursorInfo(), 0);

    if (leftMouseMode.mMode == COMMOD_Build || leftMouseMode.mMode == COMMOD_BuildAnchored) {
      const auto* const buildBlueprint = static_cast<const RUnitBlueprint*>(leftMouseMode.mBlueprint);
      EDepositType depositType = kNone;
      if (buildBlueprint->Physics.BuildRestriction == RULEUBR_OnMassDeposit) {
        depositType = kMass;
      } else if (buildBlueprint->Physics.BuildRestriction == RULEUBR_OnHydrocarbonDeposit && activeTemplate.Empty()) {
        depositType = kHydrocarbon;
      }

      if (depositType != kNone && raycastHitWorld) {
        // Search-radius: the extractor snap tolerance projected through the
        // camera's depth-scale row, clamped to [ui_MinExtractSnapPixels,
        // ui_MaxExtractSnapPixels] on-screen pixels.
        const GeomCamera3& cameraView = mCamera->CameraGetView();
        const float depthW = cameraView.viewport.ProjectViewportWidthRow2(hit.mMouseWorldPos);
        float snapPixels = ui_ExtractSnapTolerance / depthW;
        snapPixels = std::clamp(snapPixels, ui_MinExtractSnapPixels, ui_MaxExtractSnapPixels);
        const float snapRadius = snapPixels * depthW;

        // Search center: the raycast hit position, inset by half the
        // building's footprint so the deposit search starts from the
        // building's own placement anchor rather than its cursor corner.
        moho::math::Vector3f searchCenter = hit.mMouseWorldPos;
        searchCenter.z = searchCenter.z - (static_cast<float>(buildBlueprint->mFootprint.mSizeZ) * 0.5f);
        searchCenter.x = searchCenter.x - (static_cast<float>(buildBlueprint->mFootprint.mSizeX) * 0.5f);

        GridPos searchFrom(&searchCenter, 1);
        // `{0, 0}` here selected GridPos's world-position constructor with a
        // NULL moho::math::Vector3f* (GridPos is not an aggregate), so hovering with a
        // mass-extractor build order dereferenced null in GridPos::GridPos.
        GridPos foundDeposit{};
        auto* const simResources = mWldSession->mSimResources.get();
        if (
          simResources != nullptr &&
          simResources->FindClosestDeposit(&searchFrom, &foundDeposit, snapRadius, depositType)
        ) {
          const SOCellPos snappedCell{
            static_cast<std::int16_t>(foundDeposit.x), static_cast<std::int16_t>(foundDeposit.z)
          };
          // The layer argument is the build blueprint's own occupancy caps
          // (`mFootprint`, `mOccupancyCaps` its third byte), not
          // LAYER_None. It is what decides whether the snapped cursor takes the
          // seabed height or the water plane, so a hydrocarbon/mass structure
          // that builds on the seabed was being snapped to the water surface
          // instead of the deposit it is standing on.
          hit.mMouseWorldPos = COORDS_ToWorldPos(
            mWldSession->GetSTIMap(),
            snappedCell,
            static_cast<ELayer>(std::to_underlying(buildBlueprint->mFootprint.mOccupancyCaps)),
            1,
            1
          );
        }
      }
    }
  }

  // Tail cursor-info persistence. Reconstructed here from the pieces with a real, traceable source instead:
  // hit validity and world position from the fresh raycast, and hover unit from the resolved selection.
  // Added in our engine implementation (`ui_FactoryPreOrders`): a planned factory has no mesh for the pick
  // above. With nothing else under the cursor, the planned factory whose footprint holds the cursor's
  // ground point is hovered, so clicks, orders and the right-click action see it the way they see a unit.
  if (bestCandidate == nullptr && hit.mHitValid != 0 && !mIsMiniMap && IsFactoryPreOrdersEnabled()) {
    if (
      const PlannedUnitProxy* const planned = PlannedFactoryManager::Get().FindByFootprint(
        Vector3f{hit.mMouseWorldPos.x, hit.mMouseWorldPos.y, hit.mMouseWorldPos.z}
      );
      planned != nullptr
    ) {
      bestCandidate = planned->mUserUnit;
    }
  }

  MouseInfo resultCursor;
  resultCursor.mHitValid = hit.mHitValid;
  resultCursor.mMouseWorldPos = hit.mMouseWorldPos;
  resultCursor.SetHoveredEntity(bestCandidate);
  resultCursor.mIsDragger = highlightCommandId;
  resultCursor.mMouseScreenPos = mouseScreenPos;
  mWldSession->CursorInfo() = resultCursor;

  // The cursor's engine stats (`Camera_Cursor_Elevation` and the rest), from
  // the cursor just resolved, hit or not.
  UIWorldViewUpdateCursorEngineStats(this, resultCursor.mMouseWorldPos);
}
namespace
{
  /// Deliberately not shared with `kCursorBannerSeconds` (3.0f) in
  /// CWldSession.cpp: those are `SCommandModeData::HandleEvent`'s banners,
  /// which carry a real duration, a named colour and `anchorToCursor = true`.
  constexpr float kHintBannerNoTimeout = -1.0f;

  /// Both banners are posted in the default colour.
  constexpr std::uint32_t kHintBannerDefaultColor = 0xFFFFFFFFu;

  /**
   * The cursor banner API names the two screen-space floats `SMauiMousePos`.
   */
  [[nodiscard]] moho::SMauiMousePos ToHintBannerPos(
    const moho::math::Vector2f& screenPos
  ) noexcept
  {
    return moho::SMauiMousePos{screenPos.x, screenPos.y};
  }

  /**
   * A `CmdId` packs its issuing source into the high byte, and the `(MouseInfo, modifiers)` command-mode constructor
   * seeds the cursor's id lane with an all-ones sentinel.
   */
  [[nodiscard]] bool HasHoveredCommand(
    const moho::MouseInfo& cursorInfo
  ) noexcept
  {
    constexpr std::uint32_t kCommandSourceMask = 0xFF000000u;
    return (static_cast<std::uint32_t>(cursorInfo.mIsDragger) & kCommandSourceMask) != kCommandSourceMask;
  }

  /**
   * Drops any pending drag formation. The transient set is never populated or read; it exists because the same source
   * statement scopes it, so it is kept here rather than optimised away.
   */
  void ClearPendingDragFormation(
    moho::CWldSession& session
  )
  {
    const moho::WeakSet<moho::UserUnit> formationUnits;

    moho::CFormation* const formation = session.mCurFormation;
    formation->mReady = false;
    formation->Reset();
  }
} // namespace

/**
 * The left-button command dispatch `CUIWorldView::HandleEvent` shares between its press and double-click arms. When the
 * pending left command is a Move or Attack.
 */
static void ApplyDragFormationAndDispatchLeftCommand(
  moho::CUIWorldView* const view,
  moho::MouseInfo* const cursorInfo,
  const bool useLastQueuedDestination
)
{
  moho::CWldSession& session = *view->mWldSession;

  const moho::ERuleBPUnitCommandCaps leftCommandCaps = view->mLeftMouseCommand.mCommandCaps;
  if (leftCommandCaps == moho::RULEUCC_Attack || leftCommandCaps == moho::RULEUCC_Move) {
    moho::WeakSet<moho::UserUnit> formationUnits;
    session.GetSelectionUnits(formationUnits);

    moho::CFormation* const formation = session.mCurFormation;

    // `Empty()` inlined, `SkipDead` from the leftmost node against the head.
    if (formationUnits.Empty()) {
      formation->mReady = false;
      formation->Reset();
    } else {
      formation->mReady = true;
      formation->ChooseFormation(cursorInfo->mMouseWorldPos, formationUnits, useLastQueuedDestination);
      formation->Finalize();
    }
  }

  // `mState` holds the event type of the click that opened this command, so
  // `== MET_ButtonDClick` is the "this was a double click" flag the command
  // dispatcher wants.
  view->mLeftMouseCommand.HandleEvent(session, view->mState == moho::MET_ButtonDClick);

  ClearPendingDragFormation(session);
}

/**
 * Added in our engine implementation (issue #480): the click's order without its mouse, as its press and release give
 * it with no drag between them. The cursor is one over the ground at the place.
 */
void moho::UI_OrderAt(
  const float x,
  const float y,
  const float z,
  const bool append
)
{
  CWldSession* const session = WLD_GetActiveSession();
  if (session == nullptr || session->GetSelection().Size() == 0) {
    return;
  }
  MouseInfo cursor;
  cursor.mHitValid = 1;
  cursor.mMouseWorldPos = math::Vector3f(x, y, z);
  cursor.mIsDragger = -1;
  const int modifiers = append ? MEM_Shift : 0;
  UICommandModeData mode{};
  UI_GetCommandMode(mode);
  CommandModeData command{};
  if (mode.mMode == "order") {
    (void)session->GetLeftMouseButtonAction(&command, &cursor, modifiers);
  } else {
    (void)func_GetRightMouseButtonAction(&command, &cursor, modifiers, session);
  }
  if (command.mMode != COMMOD_Order) {
    return;
  }
  WeakSet<UserUnit> formationUnits;
  session->GetSelectionUnits(formationUnits);
  session->mCurFormation->ProcessMouse(&formationUnits, true, cursor.mMouseWorldPos, append);
  command.HandleEvent(*session, false, mode.mMode != "order");
  ClearPendingDragFormation(*session);
}

/**
 * see the declaration.
 */
bool moho::CUIWorldView::HandleEvent(
  const SMauiEventData& eventData
)
{
  // --- cursor enter / exit ------------------------------------------------
  if (eventData.mEventType == MET_MouseEnter) {
    mCursorInside = 1u;
  } else if (eventData.mEventType == MET_MouseExit) {
    // The rotation flag is read before `mCursorInside` is cleared.
    const bool wasRotating = mCameraRotationActive;
    mCursorInside = 0u;

    if (wasRotating && !cam_Free) {
      mCamera->CameraRevertRotation();
    }
    mCameraRotationActive = false;

    // This is `func_StartMouseScrubbing(false, ...)` inlined - same
    // `ui_DisableCursorFixing`/already-stopped guard, same cursor show +
    // default-texture restore, same recentre on the scrub origin.
    func_StartMouseScrubbing(false, nullptr);

    if (mWldSession->mCurFormation->mReady) {
      ClearPendingDragFormation(*mWldSession);
    }
  }

  if (sMouseIsScrubbing == 0u) {
    UpdateSelection(moho::math::Vector2f(eventData.mMousePos.x, eventData.mMousePos.y));
  }

  MouseInfo& cursorInfo = mWldSession->CursorInfo();

  // The base control gets first refusal, and a locked view swallows everything
  // that survives it.
  if (CMauiControl::HandleEvent(eventData)) {
    return true;
  }
  if (mInputLocks > 0) {
    return true;
  }

  mConvertToPatrolCursor = false;

  // --- command-graph hover banners ---------------------------------------
  bool stopCursorText = true;

  if (mComGraph && HasHoveredCommand(cursorInfo)) {
    UserCommandIssueHelper* const hoveredCommand = FindCommandIssueHelperInSession(mWldSession, cursorInfo.mIsDragger);

    if (hoveredCommand != nullptr) {
      UICommandModeData uiCommandMode{};
      UI_GetCommandMode(uiCommandMode);

      WeakSet<UserUnit> selectedUnits;
      mWldSession->GetSelectionUnits(selectedUnits);

      // Does any selected unit already participate in the hovered command?
      bool selectionExcluded = false;
      for (UserUnit* const selectedUnit : selectedUnits) {
        if (IsCommandCandidateExcludedByCachedRelation(*hoveredCommand, selectedUnit)) {
          selectionExcluded = true;
          break;
        }
      }

      const bool inOrderMode = uiCommandMode.mMode == "order";

      if (selectionExcluded) {
        // Move orders the selection already owns can be restarted as patrol.
        const EUnitCommandType hoveredCommandType = ResolveCommandIssueHelperCommandType(*hoveredCommand);
        if (
          (hoveredCommandType == EUnitCommandType::UNITCOMMAND_Move ||
           hoveredCommandType == EUnitCommandType::UNITCOMMAND_FormMove) &&
          CanRestartSelectionMoveCommandAsPatrol(mWldSession->mSelection, hoveredCommand)
        ) {
          UI_StartCursorText(
            ToHintBannerPos(cursorInfo.mMouseScreenPos),
            inOrderMode ? "<LOC Engine0009>Left-click to convert moves into patrol"
                        : "<LOC Engine0010>Right-click to convert moves into patrol",
            kHintBannerDefaultColor,
            kHintBannerNoTimeout,
            false
          );
          stopCursorText = false;
          mConvertToPatrolCursor = true;
        }
      } else {
        // Attack orders nothing in the selection owns can be joined by
        // double-clicking - the "coordinated attack" gesture.
        const EUnitCommandType hoveredCommandType = ResolveCommandIssueHelperCommandType(*hoveredCommand);
        if (
          hoveredCommandType == EUnitCommandType::UNITCOMMAND_Attack ||
          hoveredCommandType == EUnitCommandType::UNITCOMMAND_FormAttack
        ) {
          CommandModeData rightMouseCommand{};
          (void)func_GetRightMouseButtonAction(&rightMouseCommand, &cursorInfo, 0, mWldSession);

          CommandModeData leftMouseCommand{};
          (void)mWldSession->GetLeftMouseButtonAction(&leftMouseCommand, &cursorInfo, 0);

          if (rightMouseCommand.mCommandCaps == RULEUCC_Attack || leftMouseCommand.mCommandCaps == RULEUCC_Attack) {
            UI_StartCursorText(
              ToHintBannerPos(cursorInfo.mMouseScreenPos),
              inOrderMode ? "<LOC Engine0007>Double left-click for coordinated attack"
                          : "<LOC Engine0008>Double right-click for coordinated attack",
              kHintBannerDefaultColor,
              kHintBannerNoTimeout,
              false
            );
            stopCursorText = false;
          }
        }
      }
    }
  }

  if (stopCursorText) {
    UI_StopCursorText();
  }

  // --- wheel rotation ---------------------------------------
  if (eventData.mEventType == MET_WheelRotation) {
    CommandModeData wheelCommand(cursorInfo, eventData.mModifiers);
    if (wheelCommand.mMode != COMMOD_None) {
      wheelCommand.HandleEvent(*mWldSession, false);
    } else {
      mCamera->CameraSetPivot(cursorInfo.mMouseScreenPos);
      mCamera->CameraZoom(static_cast<float>(eventData.mWheelRotation) / static_cast<float>(eventData.mWheelData));
    }
    return true;
  }

  // --- pointer motion ---------------------------------------
  if (eventData.mEventType == MET_MouseMotion) {
#if SCFA_PLATFORM_POSIX
    // Consume this SDL event's relative motion before the camera handles it, not next frame.
    func_ProcessMouseScrubbing();
#endif
    const bool spaceDragActive =
      MAUI_KeyIsDown(MKEY_SPACE) && (cam_Free || ren_BgLowerBound > mCamera->CameraGetTargetZoom());

    if (spaceDragActive) {
      if (mCursorInside != 0u) {
        if (mCameraRotationActive) {
          func_StartMouseScrubbing(true, this);

          // With cursor fixing on, the pointer is pinned to the scrub anchor
          // and the accumulated scrub delta is the motion; with it off, the
          // delta is measured against the previous sample.
          moho::math::Vector2f spinDelta;
          if (ui_DisableCursorFixing) {
            spinDelta.x = cursorInfo.mMouseScreenPos.x - mLastCursorScreenPos.x;
            spinDelta.y = cursorInfo.mMouseScreenPos.y - mLastCursorScreenPos.y;
          } else {
            spinDelta.x = static_cast<float>(sMouseScrubDelta.x);
            spinDelta.y = static_cast<float>(sMouseScrubDelta.y);
          }

          mCamera->CameraSpin(spinDelta);
          sMouseScrubDelta.x = 0;
          sMouseScrubDelta.y = 0;
        } else {
          mCameraRotationActive = true;
        }

        mLastCursorScreenPos = cursorInfo.mMouseScreenPos;
      }
    } else {
      if (mCameraRotationActive && !cam_Free) {
        mCamera->CameraRevertRotation();
      }
      mCameraRotationActive = false;
      func_StartMouseScrubbing(false, nullptr);
    }

    mCamera->CameraSetPivot(cursorInfo.mMouseScreenPos);
    return true;
  }

  // --- middle-button press ----------------------------------
  if (eventData.mEventType == MET_ButtonPress && eventData.mKeyCode == kPostDraggerMiddleButton) {
    CommandModeData middleCommand(cursorInfo, eventData.mModifiers);
    if (middleCommand.mMode != COMMOD_None) {
      middleCommand.HandleEvent(*mWldSession, false);
    } else {
      auto* const storage = static_cast<CameraDragger*>(::operator new(sizeof(CameraDragger), std::nothrow));
      IMauiDragger* dragger = nullptr;
      if (storage != nullptr) {
        dragger =
          new (storage) CameraDragger(mCamera.get(), cursorInfo.mMouseScreenPos, this, &moho::CameraImpl::CameraPan);
      }
      func_PostDragger(GetRootFrame(), dragger, &eventData);
    }
    return false;
  }

  // --- left-button double click -----------------------------
  //
  // Ordering matters: this test sits ahead of the left-press one, and a double-click on any other button falls
  // straight through into the right-double-click arm. Added in our engine implementation (issue #480): a finger
  // places a building by tapping its ghost, which the touch host gives as a mouse's press; after the finger's press
  // that put the ghost there it is a double click, and a press like any other here. A mouse's double click stays the
  // original's.
  const bool placingAgain = eventData.mEventType == MET_ButtonDClick && eventData.mKeyCode == kPostDraggerLeftButton &&
    platform::window::touch::PressNow() != platform::window::touch::Press::kSystem && IsPlacingBuilding();
  if (eventData.mEventType == MET_ButtonDClick && eventData.mKeyCode == kPostDraggerLeftButton && !placingAgain) {
    if (mWldSession->mCurFormation->mReady) {
      mWldSession->mCurFormation->LuaFinalize();
      return true;
    }

    mState = MET_ButtonDClick;

    if (mLeftMouseCommand.mMode == COMMOD_Order) {
      ApplyDragFormationAndDispatchLeftCommand(this, &cursorInfo, (eventData.mModifiers & MEM_Shift) != 0);
      return true;
    }

    if (mLeftMouseCommand.mMode != COMMOD_Move) {
      return false;
    }

    // `mUnitHover` is a weak-link slot, so "something live is hovered" is the
    // slot decoding to a real owner - neither null nor the bare offset the slot
    // is left holding when the entity dies. That is exactly what
    // `CWldSession::GetHoveredUserEntity()` resolves.
    if (mWldSession->GetHoveredUserEntity() != nullptr && !IsMiniMap()) {
      mWldSession->HandleDoubleClickSelection(mCamera.get());
    }
    return true;
  }

  // --- left-button press ------------------------------------
  if ((eventData.mEventType == MET_ButtonPress || placingAgain) && eventData.mKeyCode == kPostDraggerLeftButton) {
    if (mWldSession->mCurFormation->mReady) {
      mWldSession->mCurFormation->LuaFinalize();
      return true;
    }

    mState = MET_ButtonPress;

    CommandModeData pressCommand{};
    (void)mWldSession->GetLeftMouseButtonAction(&pressCommand, &cursorInfo, eventData.mModifiers);
    mLeftMouseCommand = pressCommand;

    switch (mLeftMouseCommand.mMode) {
    case COMMOD_None:
      return false;

    case COMMOD_Build:
    case COMMOD_BuildAnchored:
      // Added in our engine implementation (issue #480): a finger has no hover. Nothing shows where a building would go
      // until the finger is down, and then the finger covers it: so a finger's press only puts the building's ghost
      // there, and the touch layer gives a mouse's press for a finger that taps the ghost (TouchInput). A mouse places
      // at once, as ever.
      if (platform::window::touch::PressNow() == platform::window::touch::Press::kFinger) {
        return true;
      }
      func_NewUIBuildDragger(GetRootFrame(), mWldSession, &eventData, mCamera.get(), &mBuildDrag);
      return true;

    case COMMOD_Move:
      if (IsMiniMap()) {
        // A minimap only drags its own tracked camera, and only when it has
        // one.
        if (mCameraTrack.empty()) {
          return true;
        }

        if (CameraImpl* const trackedCamera = CAM_GetCamera(mCameraTrack.c_str()); trackedCamera != nullptr) {
          trackedCamera->TargetLocation(cursorInfo.mMouseWorldPos, 0.0f);
        }

        auto* const storage = static_cast<CMiniMapDragger*>(::operator new(sizeof(CMiniMapDragger), std::nothrow));
        IMauiDragger* miniMapDragger = nullptr;
        if (storage != nullptr) {
          miniMapDragger = new (storage) CMiniMapDragger(mCameraTrack);
        }
        func_PostDragger(GetRootFrame(), miniMapDragger, &eventData);
        return true;
      }

      {
        mSelectionDragger.ResetFromObject(NewSelectionDragger(mCamera.get(), mWldSession, GetRootFrame(), &eventData));
      }
      return true;

    case COMMOD_Reclaim:
      func_NewCommandDragger(GetRootFrame(), mWldSession, &eventData, mCamera.get(), cursorInfo.mIsDragger);
      return true;

    default:
      // COMMOD_Order, COMMOD_Ping and anything past the jump table's six
      // entries all land on the shared left-command dispatch.
      ApplyDragFormationAndDispatchLeftCommand(this, &cursorInfo, (eventData.mModifiers & MEM_Shift) != 0);
      return true;
    }
  }

  // --- right-button press / double click ----------------------
  //
  // Handling only the double click left the command data unset on an ordinary
  // right click, so the release issued nothing.
  if (
    (eventData.mEventType == MET_ButtonPress || eventData.mEventType == MET_ButtonDClick) &&
    eventData.mKeyCode == kPostDraggerRightButton
  ) {
    mLastRightButtonEvent = eventData.mEventType;

    CommandModeData rightCommand{};
    (void)func_GetRightMouseButtonAction(&rightCommand, &cursorInfo, eventData.mModifiers, mWldSession);
    mCommandData = rightCommand;

    if (mCommandData.mMode != COMMOD_Order) {
      return false;
    }
    if (mWldSession->GetSelection().Size() == 0) {
      return false;
    }

    const bool useLastQueuedDestination = (eventData.mModifiers & MEM_Shift) != 0;

    WeakSet<UserUnit> formationUnits;
    mWldSession->GetSelectionUnits(formationUnits);
    mWldSession->mCurFormation->ProcessMouse(
      &formationUnits, true, cursorInfo.mMouseWorldPos, useLastQueuedDestination
    );
    return false;
  }

  // --- right-button release ----------------------------------
  if (eventData.mEventType == MET_ButtonRelease && eventData.mKeyCode == kPostDraggerRightButton) {
    const bool overHoveredCommand = HasHoveredCommand(cursorInfo);
    const auto modifiers = std::to_underlying(eventData.mModifiers);

    // Added in our engine implementation (`ui_QueueReorder`): Shift+Alt right-release on an order
    // node makes the selected units do that order first. Sent as ordinary queue edits
    // (moho/ui/UserQueueReorder.h). The click is taken even when nothing applies; a short note says
    // nothing moved.
    if (
      overHoveredCommand && (modifiers & MEM_Shift) != 0u && (modifiers & MEM_Alt) != 0u &&
      (modifiers & MEM_Ctrl) == 0u && QUEUE_IsQueueOrder(*mWldSession, cursorInfo.mIsDragger)
    ) {
      if (!QUEUE_TakeCommandFirst(*mWldSession, cursorInfo.mIsDragger)) {
        UI_StartCursorText(
          ToHintBannerPos(cursorInfo.mMouseScreenPos),
          "Nothing to move first: this order stays where it is",
          kHintBannerDefaultColor,
          2.0f,
          false
        );
      }
      ClearPendingDragFormation(*mWldSession);
      return false;
    }

    if (
      overHoveredCommand && (modifiers & MEM_Shift) != 0u && (modifiers & MEM_Ctrl) != 0u && !mWldSession->IsObserver()
    ) {
      // Shift+Ctrl right-release strips the hovered command from every unit
      // under the cursor instead of issuing anything.
      if (
        UserCommandIssueHelper* const hoveredCommand =
          FindCommandIssueHelperInSession(mWldSession, cursorInfo.mIsDragger);
        hoveredCommand != nullptr
      ) {
        // `begin`, `++`.
        for (UserUnit* const unit : *ResolveCommandIssueCursorEntities(*hoveredCommand)) {
          ISSUE_RemoveCommandFromUnitQueue(hoveredCommand, unit);
        }
      } else if (UserUnit::RemoveTransportPreOrderById(cursorInfo.mIsDragger)) {
        mWldSession->DirtyCommandGraph();
      }
    } else {
      if (mCommandData.mMode != COMMOD_None && sMouseIsScrubbing == 0u) {
        mCommandData.HandleEvent(*mWldSession, mLastRightButtonEvent == MET_ButtonDClick, true);
      }
    }

    ClearPendingDragFormation(*mWldSession);
    return false;
  }

  return false;
}

/**
 * see the declaration.
 */
void moho::CUIWorldView::Frame(
  const float deltaSeconds
)
{
  func_ProcessMouseScrubbing();

  // Added in our engine implementation (issue #480): for the touch controls (UI_PlacingBuilding, UI_GamePlaying,
  // UI_WorldViewAt), where the game takes the fingers itself; elsewhere nothing reads them, and the command mode's
  // query is a Lua call a frame.
  if (!IsMiniMap() && platform::window::touch::TakesFingers()) {
    sMainWorldView = this;
    sPlacingBuilding.store(IsPlacingBuilding());
    sGamePlaying.store(true);
  }

  if (mCursorInside != 0u && sMouseIsScrubbing == 0u) {
    UpdateSelection(mWldSession->CursorInfo().mMouseScreenPos);
    RunScript("OnUpdateCursor");
  }

  if (mInputLocks <= 0) {
    float panSpeed = ui_KeyboardPanSpeed;
    float rotateSpeed = ui_KeyboardRotateSpeed;
    if (MAUI_KeyIsDown(MKEY_CONTROL)) {
      panSpeed = ui_KeyboardPanAccelerateMultiplier * panSpeed;
      rotateSpeed = ui_KeyboardRotateAccelerateMultiplier * rotateSpeed;
    }

    if (!MAUI_KeyIsDown(MKEY_SPACE)) {
#if SCFA_PLATFORM_POSIX
      if (mCameraRotationActive) {
        func_StartMouseScrubbing(false, nullptr);
      }
#endif
      if (mCameraRotationActive && !cam_Free) {
        mCamera->CameraRevertRotation();
      }
      mCameraRotationActive = false;
    }

    if (mGlobalCameraCommands) {
      if (!MAUI_KeyIsDown(MKEY_MENU) && !mIsMiniMap) {
        if (MAUI_KeyIsDown(MKEY_INSERT)) {
          mCamera->CameraSpin({rotateSpeed, 0.0f});
        } else if (MAUI_KeyIsDown(MKEY_DELETE)) {
          mCamera->CameraSpin({-rotateSpeed, 0.0f});
        }
      }

      if (mGlobalCameraCommands) {
        float panX = 0.0f;
        float panY = 0.0f;

        // Captured camera motion must not also pan at a screen edge.
        if (ui_ScreenEdgeScrollView && (!SCFA_PLATFORM_POSIX || sMouseIsScrubbing == 0)) {
          scfa::gal::Device* const device = scfa::gal::Device::GetInstance();
          const scfa::gal::Head& head = device->GetDeviceContext()->GetHead(0u);
          // SDL's focus-checked cursor query works in both native window modes.
          if (SCFA_PLATFORM_POSIX || head.mWindowed) {
            POINT cursorPoint{-1, -1};
#if SCFA_PLATFORM_POSIX
            // The head dimensions are client pixels, and Wayland has no desktop cursor position.
            int cursorX = 0;
            int cursorY = 0;
            if (platform::window::GetMousePosition(head.mWindow, cursorX, cursorY)) {
              cursorPoint = {cursorX, cursorY};
            }
#else
            ::GetCursorPos(&cursorPoint);
            // Added in our engine implementation (issue #879): a scaled picture's pixels are not the screen's, and a
            // bar beside it belongs to the edge it lies at. The game stays up behind another program's window, whose
            // cursor may well be there.
            if (head.mScaled) {
              int cursorX = cursorPoint.x;
              int cursorY = cursorPoint.y;
              cursorPoint = platform::window::HasKeyboardFocus() &&
                  platform::window::ScreenToNearestPicturePixel(ren_Viewport->GetPlatformWindow(), cursorX, cursorY)
                ? POINT{cursorX, cursorY}
                : POINT{-1, -1};
            }
#endif
            if (cursorPoint.x == 0) {
              panX = panSpeed;
            }
            if (cursorPoint.y == 0) {
              panY = panSpeed;
            }
            if (cursorPoint.x == static_cast<LONG>(head.mWidth) - 1) {
              panX = panX - panSpeed;
            }
            if (cursorPoint.y == static_cast<LONG>(head.mHeight) - 1) {
              panY = panY - panSpeed;
            }
          }
        }

        if (ui_ArrowKeysScrollView) {
          if (MAUI_KeyIsDown(MKEY_UP)) {
            panY = panY + panSpeed;
          }
          if (MAUI_KeyIsDown(MKEY_DOWN)) {
            panY = panY - panSpeed;
          }
          if (MAUI_KeyIsDown(MKEY_LEFT)) {
            panX = panX + panSpeed;
          }
          if (MAUI_KeyIsDown(MKEY_RIGHT)) {
            panX = panX - panSpeed;
          }
        }

        if (!MAUI_KeyIsDown(MKEY_MENU) && (panX != 0.0f || panY != 0.0f)) {
          mCamera->CameraPan({panX, panY});
        }
      }
    }

    const bool iconsVisible = !mCameraRotationActive && !cam_Free;
    if (iconsVisible != mIconsVisible) {
      mIconsVisible = iconsVisible;
      RunScriptWithBool("OnIconsVisible", iconsVisible);
    }

    RunScriptNum("OnFrame", deltaSeconds);
  }
}

/**
 * Projects one `UserUnit` world position through the world-view camera and returns one screen-space `Vector2` when the
 * unit mesh intersects camera frustum; otherwise pushes nil.
 */
int moho::cfunc_CUIWorldViewGetScreenPosL(
  LuaPlus::LuaState* const state
)
{
  moho::SCR_ExpectExactArgs(state, 2, kCUIWorldViewGetScreenPosHelpText);

  const LuaPlus::LuaObject worldViewObject(LuaPlus::LuaStackObject(state, 1));
  CUIWorldView* const worldView = SCR_FromLua_CUIWorldView(worldViewObject, state);

  const LuaPlus::LuaObject userUnitObject(LuaPlus::LuaStackObject(state, 2));
  const UserUnit* const userUnit = SCR_FromLua_UserUnit(userUnitObject, state);

  moho::CameraImpl* const camera = worldView->GetCamera();

  MeshInstance* const meshInstance = userUnit->mMeshInstance;
  if (meshInstance == nullptr) {
    lua_pushnil(state->m_state);
    (void)lua_gettop(state->m_state);
    return 1;
  }

  meshInstance->UpdateInterpolatedFields();

  const GeomCamera3& cameraView = camera->CameraGetView();
  const moho::math::AxisAlignedBox3f meshBounds{
    {meshInstance->xMin, meshInstance->yMin, meshInstance->zMin},
    {meshInstance->xMax, meshInstance->yMax, meshInstance->zMax},
  };
  if (!cameraView.solid2.Intersects(meshBounds)) {
    lua_pushnil(state->m_state);
    (void)lua_gettop(state->m_state);
    return 1;
  }

  const moho::math::Vector3f& unitPosition = static_cast<const IUnit*>(userUnit)->GetPosition();
  const moho::math::Vector2f normalizedPoint = cameraView.Project(unitPosition, -1.0f, 1.0f, -1.0f, 1.0f);

  const float viewportWidth = cameraView.viewport.r[3].z;
  const float viewportHeight = cameraView.viewport.r[3].w;
  const moho::math::Vector3f screenPoint =
    ProjectNormalizedScreenPointToViewportFloor(normalizedPoint, viewportWidth, viewportHeight);

  if (screenPoint.x < 0.0f || screenPoint.x > viewportWidth || screenPoint.y < 0.0f || screenPoint.y > viewportHeight) {
    lua_pushnil(state->m_state);
    (void)lua_gettop(state->m_state);
    return 1;
  }

  const moho::math::Vector2f screenPoint2{screenPoint.x, screenPoint.y};
  LuaPlus::LuaObject screenPointObject = SCR_ToLua<moho::math::Vector2f>(state, screenPoint2);
  screenPointObject.PushStack(state);
  return 1;
}

/**
 * Unwraps raw Lua callback context and forwards to
 * `cfunc_CUIWorldViewGetScreenPosL`.
 */
int moho::cfunc_CUIWorldViewGetScreenPos(
  lua_State* const luaContext
)
{
  return cfunc_CUIWorldViewGetScreenPosL(ResolveBindingState(luaContext));
}

/**
 * Publishes the `GetScreenPos(unit)` Lua binder.
 */
moho::CScrLuaInitForm* moho::func_CUIWorldViewGetScreenPos_LuaFuncDef()
{
  static CScrLuaBinder binder(
    moho::SCR_UserLuaInitSet(),
    "GetScreenPos",
    &moho::cfunc_CUIWorldViewGetScreenPos,
    &moho::CScrLuaMetatableFactory<moho::CUIWorldView>::Instance(),
    "CUIWorldView",
    kCUIWorldViewGetScreenPosHelpText
  );
  return &binder;
}

/**
 * Unwraps raw Lua callback context and forwards to `cfunc_AddBlinkyBoxL`.
 */
int moho::cfunc_AddBlinkyBox(
  lua_State* const luaContext
)
{
  return cfunc_AddBlinkyBoxL(ResolveBindingState(luaContext));
}

/**
 * Publishes global `AddBlinkyBox(entityId, onTime, offTime, totalTime)` Lua
 * binder metadata.
 */
moho::CScrLuaInitForm* moho::func_AddBlinkyBox_LuaFuncDef()
{
  static CScrLuaBinder binder(
    moho::SCR_UserLuaInitSet(), "AddBlinkyBox", &moho::cfunc_AddBlinkyBox, nullptr, "<global>", kAddBlinkyBoxHelpText
  );
  return &binder;
}

/**
 * Parses one entity-id plus three timing args and appends one blinky-box node
 * for the resolved live user-entity.
 */
int moho::cfunc_AddBlinkyBoxL(
  LuaPlus::LuaState* const state
)
{
  moho::SCR_ExpectExactArgs(state, 4, kAddBlinkyBoxHelpText);

  const LuaPlus::LuaStackObject entityIdArg(state, 1);
  if (lua_type(state->m_state, 1) != LUA_TNUMBER) {
    entityIdArg.TypeError("integer");
  }

  const EntId entityId = static_cast<EntId>(static_cast<std::int32_t>(lua_tonumber(state->m_state, 1)));
  CWldSession* const session = WLD_GetActiveSession();
  UserEntity* const entity = session != nullptr ? session->LookupEntityId(entityId) : nullptr;
  if (entity == nullptr) {
    LuaPlus::LuaState::Error(state, "Entity id not valid");
    return 0;
  }

  const LuaPlus::LuaStackObject totalTimeArg(state, 4);
  if (lua_type(state->m_state, 4) != LUA_TNUMBER) {
    totalTimeArg.TypeError("number");
  }
  const float totalTime = static_cast<float>(lua_tonumber(state->m_state, 4));

  const LuaPlus::LuaStackObject offTimeArg(state, 3);
  if (lua_type(state->m_state, 3) != LUA_TNUMBER) {
    offTimeArg.TypeError("number");
  }
  const float offTime = static_cast<float>(lua_tonumber(state->m_state, 3));

  const LuaPlus::LuaStackObject onTimeArg(state, 2);
  if (lua_type(state->m_state, 2) != LUA_TNUMBER) {
    onTimeArg.TypeError("number");
  }
  const float onTime = static_cast<float>(lua_tonumber(state->m_state, 2));

  func_PushBlinkyBox(entity, onTime, offTime, totalTime);
  return 0;
}
namespace
{

  [[nodiscard]] const char* LuaStringOrEmpty(
    const LuaPlus::LuaObject& object
  ) noexcept
  {
    const char* const value = object.GetString();
    return value != nullptr ? value : "";
  }

  [[nodiscard]] std::shared_ptr<moho::RScmResource> ResolveCommandFeedbackModelFromDescriptor(
    const LuaPlus::LuaObject& meshDescriptor,
    moho::CWldSession* const worldSession,
    float* const outUniformScale
  )
  {
    const LuaPlus::LuaObject meshNameObject = meshDescriptor.GetByName("MeshName");
    if (!meshNameObject.IsNil()) {
      if (outUniformScale != nullptr) {
        *outUniformScale = static_cast<float>(meshDescriptor.GetByName("UniformScale").GetNumber());
      }
      return moho::GetModel(LuaStringOrEmpty(meshNameObject), nullptr);
    }

    if (worldSession == nullptr || worldSession->mRules == nullptr) {
      return {};
    }

    fa::string blueprintId(LuaStringOrEmpty(meshDescriptor.GetByName("BlueprintID")));
    moho::RResId normalizedBlueprintId{};
    scfa::STR_CopyFilename(&normalizedBlueprintId.name, &blueprintId);

    moho::RUnitBlueprint* const unitBlueprint = worldSession->mRules->GetUnitBlueprint(normalizedBlueprintId);
    if (unitBlueprint == nullptr) {
      return {};
    }

    if (outUniformScale != nullptr) {
      *outUniformScale = unitBlueprint->Display.UniformScale;
    }

    moho::RMeshBlueprint* const meshBlueprint =
      worldSession->mRules->GetMeshBlueprint(unitBlueprint->Display.MeshBlueprint);
    if (meshBlueprint == nullptr) {
      return {};
    }

    const moho::RMeshBlueprintLOD* const lodBegin = meshBlueprint->mLods.begin();
    if (lodBegin == nullptr || lodBegin == meshBlueprint->mLods.end()) {
      return {};
    }

    // The second `GetModel` call in this function, on the blueprint arm's front
    // LOD.
    return moho::GetModel(lodBegin->mMeshName.c_str(), nullptr);
  }
} // namespace

/**
 * Reads one descriptor table `(MeshName|BlueprintID, Position, TextureName, ShaderName[, UniformScale])` plus duration,
 * creates one transient mesh marker, and pushes it onto the command-feedback blip list.
 */
int moho::cfunc_AddCommandFeedbackBlipL(
  LuaPlus::LuaState* const state
)
{
  moho::SCR_ExpectExactArgs(state, 2, kAddCommandFeedbackBlipHelpText);

  CWldSession* const worldSession = moho::WLD_GetSession();
  if (worldSession == nullptr) {
    scfa::Warnf("AddCommandFeedbackBlip: no user session, cannot add a blip");
    return 0;
  }

  if (lua_type(state->m_state, 1) != LUA_TTABLE) {
    scfa::Warnf("AddCommandFeedbackBlip: a lua table argument is required");
    return 0;
  }

  const LuaPlus::LuaObject meshDescriptor(LuaPlus::LuaStackObject(state, 1));

  float uniformScale = 1.0f;
  const std::shared_ptr<RScmResource> modelResource =
    ResolveCommandFeedbackModelFromDescriptor(meshDescriptor, worldSession, &uniformScale);
  if (!modelResource) {
    return 0;
  }

  const moho::math::Vector3f worldPosition =
    SCR_FromLuaCopy<moho::math::Vector3f>(meshDescriptor.GetByName("Position"));

  const fa::string textureName(LuaStringOrEmpty(meshDescriptor.GetByName("TextureName")));
  const fa::string shaderName(LuaStringOrEmpty(meshDescriptor.GetByName("ShaderName")));
  const fa::string emptyTextureName{};

  const std::shared_ptr<MeshMaterial> material = MeshMaterial::Create(
    shaderName, textureName, emptyTextureName, emptyTextureName, emptyTextureName, emptyTextureName, nullptr
  );

  MeshRenderer* const renderer = MeshRenderer::GetInstance();
  const moho::math::Vector3f meshScale{uniformScale, uniformScale, uniformScale};
  // The resource/material overload with a LOD cutoff of FLT_MAX, so the blip is
  // never LOD-culled. The `CommandFeedback` vertex shader grows the mesh with
  // distance instead; with the default 1000 cutoff the blip vanished once the
  // camera zoomed out.
  MeshInstance* const meshInstance = renderer != nullptr
    ? renderer->CreateMeshInstance(
        worldSession->mGameTick, -1, modelResource, meshScale, false, material, std::numeric_limits<float>::max()
      )
    : nullptr;
  if (meshInstance == nullptr) {
    return 0;
  }

  SCommandFeedbackBlip blip{};
  blip.mMeshInstance = meshInstance;
  blip.mDuration = static_cast<float>(lua_tonumber(state->m_state, 2));
  blip.mCurTime = 0.0f;

  sCommandFeedbackBlips.push_back(blip);

  meshInstance->lifetimeParameter = blip.mDuration * 10.0f;

  VTransform transform{};
  transform.orient_.w = 1.0f;
  transform.orient_.x = 0.0f;
  transform.orient_.y = 0.0f;
  transform.orient_.z = 0.0f;
  transform.pos_.x = worldPosition.x;
  transform.pos_.y = worldPosition.y;
  transform.pos_.z = worldPosition.z;
  meshInstance->SetStance(transform, transform);

  return 0;
}

/**
 * Unwraps raw Lua callback context and forwards to
 * `cfunc_AddCommandFeedbackBlipL`.
 */
int moho::cfunc_AddCommandFeedbackBlip(
  lua_State* const luaContext
)
{
  return cfunc_AddCommandFeedbackBlipL(ResolveBindingState(luaContext));
}

/**
 * Publishes global `AddCommandFeedbackBlip(meshInfoTable, duration)` Lua
 * binder metadata.
 */
moho::CScrLuaInitForm* moho::func_AddCommandFeedbackBlip_LuaFuncDef()
{
  static CScrLuaBinder binder(
    moho::SCR_UserLuaInitSet(),
    "AddCommandFeedbackBlip",
    &moho::cfunc_AddCommandFeedbackBlip,
    nullptr,
    "<global>",
    kAddCommandFeedbackBlipHelpText
  );
  return &binder;
}

/**
 * Initializes one camera dragger with drag target camera/lane and enables mouse-scrub mode for the owning control. The
 * `IMauiDragger` base installs the vptr and clears the weak-reference head.
 */
CameraDragger::CameraDragger(
  moho::CameraImpl* const camera,
  const moho::math::Vector2f& mousePos,
  moho::CMauiControl* const ownerControl,
  const CameraDragDeltaFn dragDelta
)
  : moho::IMauiDragger()
  , mCamera(camera)
  , mPos(mousePos)
  , mDragDelta(dragDelta)
{
  func_StartMouseScrubbing(true, ownerControl);
}

/**
 * Disables mouse-scrub mode. The `~IMauiDragger` base tail then unlinks every weak reference still aimed at this
 * dragger, which MSVC emits rather than the programmer writing it.
 */
CameraDragger::~CameraDragger()
{
  func_StartMouseScrubbing(false, nullptr);
}

/**
 * Applies camera drag delta from either raw mouse motion (cursor-fixing
 * disabled) or accumulated scrub delta, then resets scrub delta lanes.
 */
void CameraDragger::DragMove(
  const moho::SMauiEventData* const eventData
)
{
#if SCFA_PLATFORM_POSIX
  func_ProcessMouseScrubbing();
#endif
  if (moho::ui_DisableCursorFixing) {
    const moho::math::Vector2f currentMousePos(eventData->mMousePos.x, eventData->mMousePos.y);
    const moho::math::Vector2f dragDelta(currentMousePos.x - mPos.x, currentMousePos.y - mPos.y);
    (mCamera->*mDragDelta)(dragDelta);
    mPos = currentMousePos;
    return;
  }

  const moho::math::Vector2f dragDelta(static_cast<float>(sMouseScrubDelta.x), static_cast<float>(sMouseScrubDelta.y));
  (mCamera->*mDragDelta)(dragDelta);
  sMouseScrubDelta.x = 0;
  sMouseScrubDelta.y = 0;
}

/**
 * Reverts held camera rotation when free-look is off, then destroys this
 * dragger instance.
 */
void CameraDragger::DragRelease(
  const moho::SMauiEventData* const /*eventData*/
)
{
  if (!moho::cam_Free) {
    mCamera->CameraRevertRotation();
  }
  delete this;
}

/**
 * Mirrors `DragRelease`: conditionally reverts camera rotation and destroys
 * this dragger.
 */
void CameraDragger::OnCurrentDraggerReplaced()
{
  if (!moho::cam_Free) {
    mCamera->CameraRevertRotation();
  }
  delete this;
}

/**
 * Releases the camera-name storage and drains the `IMauiDragger` base's
 * weak-reference chain.
 */
CMiniMapDragger::~CMiniMapDragger() = default;
