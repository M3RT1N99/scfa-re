# Unit tests for src/lua, the game's Lua 5.0 / LuaPlus fork: the language through the parser and
# the VM, the standard libraries the game opens, the LuaObject C++ API, the SCR byte stream,
# string.dump and both collectors. Expected values come from the Lua 5.0 reference manual and,
# where the fork differs.
#
#   cmake --build --preset clang-x64-release --target scfa_lua_tests
#   ctest --test-dir build/clang-x64-release -L Lua --output-on-failure
#
# CoroutineTests.cpp and DamageCallbackStackTests.cpp in this folder are separate executables,
# registered in tests/CMakeLists.txt.
add_executable(scfa_lua_tests EXCLUDE_FROM_ALL
  LuaTestSupport.cpp
  LuaLanguageTests.cpp
  LuaMetatableTests.cpp
  LuaOrdersHookTests.cpp
  LuaParserTests.cpp
  LuaBaseLibTests.cpp
  LuaStringLibTests.cpp
  LuaTableLibTests.cpp
  LuaMathLibTests.cpp
  LuaDebugLibTests.cpp
  LuaObjectApiTests.cpp
  LuaSerializeTests.cpp
  LuaGcTests.cpp
  LuaLauncherIconsTests.cpp
  ScrDebugHooksTests.cpp
  LuaCrashDumpTests.cpp
  LuaLauncherUpdatesTests.cpp
  LuaLauncherWidgetsTests.cpp
  LuaLauncherDownloadsTests.cpp
  LuaLauncherNotifyTests.cpp
  LuaUiScaleTests.cpp
  LuaMassFabsTests.cpp
  LuaWindowedMenuTests.cpp
  LuaLauncherModsTests.cpp
  LuaLobbyRoomTests.cpp
  LuaLobbySeatTests.cpp
  LuaOptionsAdvancedTests.cpp
  LuaOptionsDeviceClassTests.cpp
  LuaPrefsMoveTests.cpp
  LuaLobbyOrderCheckTests.cpp
  LuaLobbyWindowedTests.cpp
  LuaBuildModeHookTests.cpp
  LuaGriffHudTests.cpp
  LuaGriffCameraTests.cpp
  LuaGriffKeysTests.cpp
  LuaLobbyPingTests.cpp
  LuaLobbyEscTests.cpp
  LuaLobbyIceDebugTests.cpp
  LuaLobbyRatingTests.cpp
  LuaLobbyInvitationsTests.cpp
  LuaLobbyConnectionTestTests.cpp
  LuaLobbyInstantAssistTests.cpp
  ScrImportTests.cpp
  ScrFromLuaTests.cpp
)
target_link_libraries(scfa_lua_tests PRIVATE scfa_engine gtest_main)
target_compile_definitions(scfa_lua_tests PRIVATE
  "SCFA_LAUNCHER_UPDATES_LUA=\"${PROJECT_SOURCE_DIR}/data/scfa/modules/lua/ui/launcher/updates.lua\""
  "SCFA_LAUNCHER_LUA_DIR=\"${PROJECT_SOURCE_DIR}/data/scfa/modules/lua/ui/launcher\""
  "SCFA_GRIFF_LUA_DIR=\"${PROJECT_SOURCE_DIR}/data/scfa/modules/lua/ui/griff\""
  "SCFA_USER_INIT_LUA=\"${PROJECT_SOURCE_DIR}/data/scfa/lua/userInit.lua\""
  "SCFA_HOOK_LUA_DIR=\"${PROJECT_SOURCE_DIR}/data/scfa/lua\"")
set_target_properties(scfa_lua_tests PROPERTIES FOLDER "Tests/Lua")
add_test(NAME lua COMMAND scfa_lua_tests)
set_tests_properties(lua PROPERTIES LABELS "Lua")
