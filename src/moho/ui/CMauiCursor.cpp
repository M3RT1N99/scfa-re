// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
#include "moho/ui/UiPrivate.h"

#include "moho/ui/CursorCell.h"
#include "scfa/gal/backends/common/WindowsCursor.h"

namespace
{
  constexpr const char* kCreateCursorName = "_c_CreateCursor";
  constexpr const char* kCreateCursorHelpText = "_c_CreateCursor(luaobj,spec)";
  constexpr const char* kCursorSetDefaultTextureHelpText = "Cursor:SetDefaultTexture(filename, hotspotX, hotspotY)";
  constexpr const char* kCursorSetNewTextureHelpText = "Cursor:SetTexture(filename, hotspotX, hotspotY)";
  constexpr const char* kCursorResetToDefaultHelpText = "Cursor:ResetToDefault()";
  constexpr const char* kCursorShowHelpText = "Cursor:Show()";

  /**
   * Stores active cursor hotspot `(x,y)` lanes.
   */
  CMauiCursor* SetCursorHotspotXY(
    CMauiCursor* const cursor,
    const std::int32_t hotspotX,
    const std::int32_t hotspotY
  ) noexcept
  {
    cursor->mHotspotX = hotspotX;
    cursor->mHotspotY = hotspotY;
    return cursor;
  }

  /**
   * Stores default cursor hotspot `(x,y)` lanes.
   */
  CMauiCursor* SetCursorDefaultHotspotXY(
    CMauiCursor* const cursor,
    const std::int32_t hotspotX,
    const std::int32_t hotspotY
  ) noexcept
  {
    cursor->mDefaultHotspotX = hotspotX;
    cursor->mDefaultHotspotY = hotspotY;
    return cursor;
  }

  // The engine stats UIWorldViewUpdateCursorEngineStats publishes, each bound
  // on first use.
  moho::StatItem* gCameraCursorPositionStat = nullptr;
  moho::StatItem* gCameraCursorElevationStat = nullptr;
  moho::StatItem* gCameraCursorOCellStat = nullptr;
  moho::StatItem* gCameraCursorLodMetricStat = nullptr;
  moho::StatItem* gCameraFocusDistanceStat = nullptr;
  moho::StatItem* gMinimapCursorLodMetricStat = nullptr;
  moho::StatItem* gMinimapFocusDistanceStat = nullptr;

  [[nodiscard]] moho::StatItem* EnsureEngineStringStat(
    moho::StatItem*& slot,
    const char* const statPath
  )
  {
    if (slot == nullptr) {
      slot = moho::GetEngineStats()->GetItem_0(statPath);
      (void)slot->Release(0);
    }
    return slot;
  }

  [[nodiscard]] moho::StatItem* EnsureEngineFloatStat(
    moho::StatItem*& slot,
    const char* const statPath
  )
  {
    if (slot == nullptr) {
      slot = moho::GetEngineStats()->GetItem3(statPath);
      (void)slot->Release(0);
    }
    return slot;
  }

  void StoreEngineFloatStat(
    moho::StatItem*& slot,
    const char* const statPath,
    const float value
  )
  {
    moho::StatItem* const item = EnsureEngineFloatStat(slot, statPath);
    item->StorePrimaryBits(std::bit_cast<std::int32_t>(value));
  }

  // The terrain's height at the cursor's X and Z, under any water.
  [[nodiscard]] float SampleCursorTerrainElevation(
    const moho::CUIWorldView& worldView,
    const moho::math::Vector3f& cursorWorldPosition
  )
  {
    const auto* const map = worldView.mWldSession->mWldMap->mTerrainRes->mMap;
    return map->mHeightField->GetElevation(cursorWorldPosition.x, cursorWorldPosition.z);
  }

  // The camera's LOD metric at the cursor, and its focus distance.
  void StoreCursorLodAndFocusStats(
    moho::CameraImpl& camera,
    const moho::math::Vector3f& cursorWorldPosition,
    moho::StatItem*& lodStat,
    const char* const lodStatPath,
    moho::StatItem*& focusStat,
    const char* const focusStatPath
  )
  {
    StoreEngineFloatStat(lodStat, lodStatPath, camera.LODMetric(cursorWorldPosition));

    const float targetZoom = camera.CameraGetTargetZoom();
    const float offsetY = camera.CameraGetOffset().y;
    const float focusDistance = std::fabs((offsetY + targetZoom) - camera.CameraGetOffset().y);
    StoreEngineFloatStat(focusStat, focusStatPath, focusDistance);
  }

  [[nodiscard]] moho::CMauiCursor* ResolveCursorFromLuaObjectOrError(
    const LuaPlus::LuaObject& object,
    LuaPlus::LuaState* state
  )
  {
    constexpr const char* kExpectedGameObjectError = "A game object is required. (Did you use '.' where ':' belongs?)";
    constexpr const char* kDestroyedGameObjectError = "Game object has been discarded";
    constexpr const char* kIncorrectGameObjectTypeError =
      "Wrong type of game object.  (Did you call it using '.' instead of ':'?)";

    moho::CScriptObject** const scriptObjectSlot = moho::SCR_ScriptObjectSlot(object);
    if (!scriptObjectSlot) {
      luaL_error(state ? state->GetActiveCState() : nullptr, kExpectedGameObjectError);
      return nullptr;
    }

    moho::CScriptObject* const scriptObject = *scriptObjectSlot;
    if (!scriptObject) {
      luaL_error(state ? state->GetActiveCState() : nullptr, kDestroyedGameObjectError);
      return nullptr;
    }

    const scfa::RRef sourceRef = moho::SCR_MakeScriptObjectRef(scriptObject);
    const scfa::RRef upcast = scfa::REF_UpcastPtr(sourceRef, scfa::RTypeOf<moho::CMauiCursor>());
    if (!upcast.mObj) {
      luaL_error(state ? state->GetActiveCState() : nullptr, kIncorrectGameObjectTypeError);
      return nullptr;
    }

    return static_cast<moho::CMauiCursor*>(upcast.mObj);
  }

  void ApplyCursorDefaultTexture(
    moho::CMauiCursor* const cursor,
    const char* const texturePath
  )
  {
    if (!cursor) {
      return;
    }
    cursor->SetDefaultTexture(texturePath);
  }
} // namespace

scfa::RType* moho::CMauiCursor::sType = nullptr;

/**
 * Initializes cursor texture/hotspot runtime lanes and binds one Lua object
 * back-reference.
 */
moho::CMauiCursor::CMauiCursor(
  LuaPlus::LuaObject* const luaObject
)
  : CScriptObject()
  , mTexture()
  , mDefaultTexture()
  , mNeedsUpdate(true)
  , mIsShowing(true)
  , mHotspotX(0)
  , mHotspotY(0)
  , mDefaultHotspotX(0)
  , mDefaultHotspotY(0)
{
  if (luaObject != nullptr) {
    SetLuaObject(*luaObject);
  }
}

/**
 * Returns the cached reflection descriptor for `CMauiCursor`, resolved via
 * RTTI on first use.
 */
scfa::RType* moho::CMauiCursor::GetClass() const
{
  if (!sType) {
    sType = scfa::LookupRType(typeid(CMauiCursor));
  }
  return sType;
}

/**
 * Packs `{this, GetClass()}` as a reflection reference handle.
 */
scfa::RRef moho::CMauiCursor::GetDerivedObjectRef()
{
  return scfa::MakeSelfRef(this);
}

/**
 * Unwraps raw Lua callback context (`lua_State::stateUserData`) and forwards
 * the call to `cfunc__c_CreateCursorL`.
 */
int moho::cfunc__c_CreateCursor(
  lua_State* const luaContext
)
{
  return cfunc__c_CreateCursorL(ResolveBindingState(luaContext));
}

/**
 * Publishes global Lua binder metadata for `_c_CreateCursor(luaobj,spec)` into the user-side `CScrLuaInitFormSet` so
 * the Lua runtime can dispatch to `cfunc__c_CreateCursor` at script-load time.
 */
moho::CScrLuaInitForm* moho::func__c_CreateCursor_LuaFuncDef()
{
  static CScrLuaBinder binder(
    moho::SCR_UserLuaInitSet(),
    kCreateCursorName,
    &moho::cfunc__c_CreateCursor,
    nullptr,
    "<global>",
    kCreateCursorHelpText
  );
  return &binder;
}

/**
 * Validates the `(luaobj, spec)` argument shape (warns when the argument count differs from 2), allocates one
 * `CMauiCursor` bound to the first Lua argument, and pushes the cursor's stored Lua object back onto the stack.
 */
int moho::cfunc__c_CreateCursorL(
  LuaPlus::LuaState* const state
)
{
  moho::SCR_ExpectExactArgs(state, 2, kCreateCursorHelpText);

  CMauiCursor* cursor = nullptr;
  {
    LuaPlus::LuaObject luaObjectArgument(LuaPlus::LuaStackObject(state, 1));
    cursor = AllocateZeroedUiObject<CMauiCursor>(0x58u);
    new (cursor) CMauiCursor(&luaObjectArgument);
  }

  // Push the cursor's script object (its `CScriptObject::mLuaObj`).
  cursor->mLuaObj.PushStack(state);
  return 1;
}

/**
 * Loads one cursor texture resource and applies it to the active cursor
 * texture lane.
 */
void moho::CMauiCursor::SetTexture(
  const char* const texturePath
)
{
  ID3DDeviceResources::TextureResourceHandle loadedTexture{};
  D3D_GetDevice()->GetResources()->GetTexture(loadedTexture, texturePath, 0, false);

  if (loadedTexture.get() != mTexture.get()) {
    mTexture = loadedTexture;
    mNeedsUpdate = true;
  }
}

/**
 * Loads one default cursor texture and updates default/active texture lanes.
 * If active texture still equals the old default, it is replaced as well.
 */
void moho::CMauiCursor::SetDefaultTexture(
  const char* const texturePath
)
{
  ID3DDeviceResources::TextureResourceHandle loadedTexture{};
  D3D_GetDevice()->GetResources()->GetTexture(loadedTexture, texturePath, 0, false);

  if (loadedTexture.get() == mDefaultTexture.get()) {
    return;
  }

  if (mTexture.get() == mDefaultTexture.get()) {
    mTexture = loadedTexture;
    mNeedsUpdate = true;
  }

  mDefaultTexture = loadedTexture;
}

/**
 * Restores active cursor texture/hotspot lanes from default cursor state.
 */
void moho::CMauiCursor::ResetToDefault()
{
  if (mTexture.get() != mDefaultTexture.get()) {
    mTexture = mDefaultTexture;
    mHotspotX = mDefaultHotspotX;
    mHotspotY = mDefaultHotspotY;
    mNeedsUpdate = true;
  }
}

/**
 * Unwraps raw Lua callback context and forwards to
 * `cfunc_CMauiCursorSetDefaultTextureL`.
 */
int moho::cfunc_CMauiCursorSetDefaultTexture(
  lua_State* const luaContext
)
{
  return cfunc_CMauiCursorSetDefaultTextureL(ResolveBindingState(luaContext));
}

/**
 * Publishes the `CMauiCursor:SetDefaultTexture(...)` Lua binder.
 */
moho::CScrLuaInitForm* moho::func_CMauiCursorSetDefaultTexture_LuaFuncDef()
{
  static CScrLuaBinder binder(
    moho::SCR_UserLuaInitSet(),
    "SetDefaultTexture",
    &moho::cfunc_CMauiCursorSetDefaultTexture,
    &moho::CScrLuaMetatableFactory<moho::CMauiCursor>::Instance(),
    "CMauiCursor",
    kCursorSetDefaultTextureHelpText
  );
  return &binder;
}

/**
 * Reads one cursor object plus texture/hotspot Lua args and updates cursor
 * default texture/hotspot lanes.
 */
int moho::cfunc_CMauiCursorSetDefaultTextureL(
  LuaPlus::LuaState* const state
)
{
  moho::SCR_ExpectExactArgs(state, 4, kCursorSetDefaultTextureHelpText);

  LuaPlus::LuaObject cursorObject(LuaPlus::LuaStackObject(state, 1));
  CMauiCursor* const cursor = ResolveCursorFromLuaObjectOrError(cursorObject, state);

  LuaPlus::LuaStackObject textureArg(state, 2);
  const char* texturePath = lua_tostring(state->m_state, 2);
  if (texturePath == nullptr) {
    LuaPlus::LuaStackObject::TypeError(&textureArg, "string");
    texturePath = "";
  }
  ApplyCursorDefaultTexture(cursor, texturePath);

  LuaPlus::LuaStackObject hotspotYArg(state, 4);
  if (lua_type(state->m_state, 4) != LUA_TNUMBER) {
    LuaPlus::LuaStackObject::TypeError(&hotspotYArg, "integer");
  }
  const int hotspotY = static_cast<int>(lua_tonumber(state->m_state, 4));

  LuaPlus::LuaStackObject hotspotXArg(state, 3);
  if (lua_type(state->m_state, 3) != LUA_TNUMBER) {
    LuaPlus::LuaStackObject::TypeError(&hotspotXArg, "integer");
  }
  const int hotspotX = static_cast<int>(lua_tonumber(state->m_state, 3));

  (void)SetCursorDefaultHotspotXY(cursor, hotspotX, hotspotY);
  return 0;
}

/**
 * Unwraps raw Lua callback context and forwards to
 * `cfunc_CMauiCursorSetNewTextureL`.
 */
int moho::cfunc_CMauiCursorSetNewTexture(
  lua_State* const luaContext
)
{
  return cfunc_CMauiCursorSetNewTextureL(ResolveBindingState(luaContext));
}

/**
 * Publishes the `CMauiCursor:SetNewTexture(...)` Lua binder.
 */
moho::CScrLuaInitForm* moho::func_CMauiCursorSetNewTexture_LuaFuncDef()
{
  static CScrLuaBinder binder(
    moho::SCR_UserLuaInitSet(),
    "SetNewTexture",
    &moho::cfunc_CMauiCursorSetNewTexture,
    &moho::CScrLuaMetatableFactory<moho::CMauiCursor>::Instance(),
    "CMauiCursor",
    kCursorSetNewTextureHelpText
  );
  return &binder;
}

/**
 * Reads one cursor plus texture/hotspot Lua args and updates active cursor
 * texture/hotspot lanes.
 */
int moho::cfunc_CMauiCursorSetNewTextureL(
  LuaPlus::LuaState* const state
)
{
  moho::SCR_ExpectExactArgs(state, 4, kCursorSetNewTextureHelpText);

  LuaPlus::LuaStackObject textureArg(state, 2);
  const char* texturePath = lua_tostring(state->m_state, 2);
  if (texturePath == nullptr) {
    LuaPlus::LuaStackObject::TypeError(&textureArg, "string");
    texturePath = "";
  }

  LuaPlus::LuaObject cursorObject(LuaPlus::LuaStackObject(state, 1));
  CMauiCursor* const cursor = ResolveCursorFromLuaObjectOrError(cursorObject, state);
  cursor->SetTexture(texturePath);

  LuaPlus::LuaStackObject hotspotYArg(state, 4);
  if (lua_type(state->m_state, 4) != LUA_TNUMBER) {
    LuaPlus::LuaStackObject::TypeError(&hotspotYArg, "integer");
  }
  const int hotspotY = static_cast<int>(lua_tonumber(state->m_state, 4));

  LuaPlus::LuaStackObject hotspotXArg(state, 3);
  if (lua_type(state->m_state, 3) != LUA_TNUMBER) {
    LuaPlus::LuaStackObject::TypeError(&hotspotXArg, "integer");
  }
  const int hotspotX = static_cast<int>(lua_tonumber(state->m_state, 3));

  (void)SetCursorHotspotXY(cursor, hotspotX, hotspotY);
  return 0;
}

/**
 * Unwraps raw Lua callback context and forwards to
 * `cfunc_CMauiCursorResetToDefaultL`.
 */
int moho::cfunc_CMauiCursorResetToDefault(
  lua_State* const luaContext
)
{
  return cfunc_CMauiCursorResetToDefaultL(ResolveBindingState(luaContext));
}

/**
 * Publishes the `CMauiCursor:ResetToDefault()` Lua binder.
 */
moho::CScrLuaInitForm* moho::func_CMauiCursorResetToDefault_LuaFuncDef()
{
  static CScrLuaBinder binder(
    moho::SCR_UserLuaInitSet(),
    "ResetToDefault",
    &moho::cfunc_CMauiCursorResetToDefault,
    &moho::CScrLuaMetatableFactory<moho::CMauiCursor>::Instance(),
    "CMauiCursor",
    kCursorResetToDefaultHelpText
  );
  return &binder;
}

/**
 * Resolves one cursor object and restores active texture/hotspot lanes from
 * default cursor state.
 */
int moho::cfunc_CMauiCursorResetToDefaultL(
  LuaPlus::LuaState* const state
)
{
  moho::SCR_ExpectExactArgs(state, 1, kCursorResetToDefaultHelpText);

  LuaPlus::LuaObject cursorObject(LuaPlus::LuaStackObject(state, 1));
  CMauiCursor* const cursor = ResolveCursorFromLuaObjectOrError(cursorObject, state);
  cursor->ResetToDefault();
  return 0;
}

/**
 * Unwraps raw Lua callback context and forwards to `cfunc_CMauiCursorHideL`.
 */
int moho::cfunc_CMauiCursorHide(
  lua_State* const luaContext
)
{
  return cfunc_CMauiCursorHideL(ResolveBindingState(luaContext));
}

/**
 * Publishes the `CMauiCursor:Hide()` Lua binder.
 */
moho::CScrLuaInitForm* moho::func_CMauiCursorHide_LuaFuncDef()
{
  static CScrLuaBinder binder(
    moho::SCR_UserLuaInitSet(),
    "Hide",
    &moho::cfunc_CMauiCursorHide,
    &moho::CScrLuaMetatableFactory<moho::CMauiCursor>::Instance(),
    "CMauiCursor",
    kCursorShowHelpText
  );
  return &binder;
}

/**
 * Resolves one cursor object and marks it hidden in runtime cursor state
 * lanes.
 */
int moho::cfunc_CMauiCursorHideL(
  LuaPlus::LuaState* const state
)
{
  moho::SCR_ExpectExactArgs(state, 1, kCursorShowHelpText);

  LuaPlus::LuaObject cursorObject(LuaPlus::LuaStackObject(state, 1));
  CMauiCursor* const cursor = ResolveCursorFromLuaObjectOrError(cursorObject, state);
  (void)SetCursorShowingAndMarkDirty(cursor, false);
  return 0;
}

/**
 * Unwraps raw Lua callback context and forwards to `cfunc_CMauiCursorShowL`.
 */
int moho::cfunc_CMauiCursorShow(
  lua_State* const luaContext
)
{
  return cfunc_CMauiCursorShowL(ResolveBindingState(luaContext));
}

/**
 * Publishes the `CMauiCursor:Show()` Lua binder.
 */
moho::CScrLuaInitForm* moho::func_CMauiCursorShow_LuaFuncDef()
{
  static CScrLuaBinder binder(
    moho::SCR_UserLuaInitSet(),
    "Show",
    &moho::cfunc_CMauiCursorShow,
    &moho::CScrLuaMetatableFactory<moho::CMauiCursor>::Instance(),
    "CMauiCursor",
    kCursorShowHelpText
  );
  return &binder;
}

/**
 * Resolves one cursor object and marks it visible in runtime cursor state
 * lanes.
 */
int moho::cfunc_CMauiCursorShowL(
  LuaPlus::LuaState* const state
)
{
  moho::SCR_ExpectExactArgs(state, 1, kCursorShowHelpText);

  LuaPlus::LuaObject cursorObject(LuaPlus::LuaStackObject(state, 1));
  CMauiCursor* const cursor = ResolveCursorFromLuaObjectOrError(cursorObject, state);
  (void)SetCursorShowingAndMarkDirty(cursor, true);
  return 0;
}

/**
 * A NaN (the cursor over the sky) or a value outside the int range gives the integer indefinite 0x80000000,
 * whose low 16 bits are 0.
 */
moho::CursorCell moho::CursorOccupancyCell(
  const float x,
  const float z
) noexcept
{
  return CursorCell{
    static_cast<std::int16_t>(fa::RoundToInt(x - 0.5f)),
    static_cast<std::int16_t>(fa::RoundToInt(z - 0.5f)),
  };
}

/**
 * Publishes the cursor's engine stats for the world view's camera. For `WorldCamera`: the cursor's world position, the
 * terrain elevation under it, its occupancy cell, the camera's LOD metric there.
 */
void moho::UIWorldViewUpdateCursorEngineStats(
  CUIWorldView* const worldView,
  const moho::math::Vector3f& cursorWorldPosition
)
{
  moho::CameraImpl* const camera = worldView->mCamera.get();

  if (_stricmp(camera->CameraGetName(), "WorldCamera") == 0) {
    const fa::string positionText =
      scfa::STR_Printf("x=%.2f,y=%.2f,z=%.2f", cursorWorldPosition.x, cursorWorldPosition.y, cursorWorldPosition.z);
    EnsureEngineStringStat(gCameraCursorPositionStat, "Camera_Cursor_Position")->SetValue(positionText);

    StoreEngineFloatStat(
      gCameraCursorElevationStat,
      "Camera_Cursor_Elevation",
      SampleCursorTerrainElevation(*worldView, cursorWorldPosition)
    );

    const CursorCell cell = CursorOccupancyCell(cursorWorldPosition.x, cursorWorldPosition.z);
    const fa::string cellText = scfa::STR_Printf("x=%i,z=%i", cell.x, cell.z);
    EnsureEngineStringStat(gCameraCursorOCellStat, "Camera_Cursor_OCell")->SetValue(cellText);

    StoreCursorLodAndFocusStats(
      *camera,
      cursorWorldPosition,
      gCameraCursorLodMetricStat,
      "Camera_Cursor_LODMetric",
      gCameraFocusDistanceStat,
      "Camera_FocusDistance"
    );
  }

  if (_stricmp(camera->CameraGetName(), "MiniMap") == 0) {
    StoreCursorLodAndFocusStats(
      *camera,
      cursorWorldPosition,
      gMinimapCursorLodMetricStat,
      "Minimap_Cursor_LODMetric",
      gMinimapFocusDistanceStat,
      "Minimap_FocusDistance"
    );
  }
}

/**
 * Commits pending cursor texture/visibility state to the active D3D device.
 */
void moho::MAUI_UpdateCursor(
  CMauiCursor* const cursor
)
{
  if (cursor == nullptr) {
    return;
  }

  // Added in our engine implementation (issue #879): the window system draws the cursor over the scaled picture, so it
  // grows with it.
  if (const float scale = platform::window::PictureScale(); scale != scfa::gal::gCursorScale) {
    scfa::gal::gCursorScale = scale;
    cursor->mNeedsUpdate = true;
  }

  if (!cursor->mNeedsUpdate) {
    return;
  }

  CD3DDevice* const device = D3D_GetDevice();
  if (device == nullptr) {
    return;
  }

  cursor->mNeedsUpdate = false;

  scfa::gal::Device* const galDevice = scfa::gal::Device::GetInstance();
  scfa::gal::DeviceContext* const deviceContext = galDevice != nullptr ? galDevice->GetDeviceContext() : nullptr;
  const scfa::gal::Head* primaryHead = nullptr;
  if (deviceContext != nullptr && deviceContext->GetHeadCount() > 0) {
    primaryHead = &deviceContext->GetHead(0u);
  }

  if (cursor->mTexture.get() != nullptr) {
    (void)device->SetCursor(cursor->mHotspotX, cursor->mHotspotY, cursor->mTexture);
  }

  const bool shouldShowCursor =
    cursor->mIsShowing || (primaryHead != nullptr && !primaryHead->mWindowed && ui_WindowedAlwaysShowsCursor);
  (void)device->ShowCursor(shouldShowCursor);
}
