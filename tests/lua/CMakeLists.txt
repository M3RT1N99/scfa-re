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
  LuaConstructionHookTests.cpp
  LuaSpecialGridTests.cpp
  LuaParserTests.cpp
  LuaBaseLibTests.cpp
  LuaStringLibTests.cpp
  LuaTableLibTests.cpp
  LuaMathLibTests.cpp
  LuaDebugLibTests.cpp
  LuaObjectApiTests.cpp
  LuaSaveDialogTests.cpp
  LuaChatSettingsTests.cpp
  LuaMissionLogTests.cpp
  LuaNotifyTests.cpp
  LuaLoadingScreenTests.cpp
  LuaGlassLevelTests.cpp
  LuaHotbuildSetsTests.cpp
  LuaPanelMotionTests.cpp
  LuaBattleWindowsTests.cpp
  LuaWindowMotionTests.cpp
  LuaSerializeTests.cpp
  LuaKeyframeTests.cpp
  LuaGcTests.cpp
  LuaGcThreadsTests.cpp
  LuaGcIncrementalTests.cpp
  LuaLauncherIconsTests.cpp
  LuaLauncherLangTests.cpp
  ScrDebugHooksTests.cpp
  ScrMauiItemListTests.cpp
  LuaCrashDumpTests.cpp
  LuaLauncherUpdatesTests.cpp
  LuaLauncherWidgetsTests.cpp
  LuaCountryTipTests.cpp
  LuaLauncherGeneratedMapTests.cpp
  LuaLauncherHostTests.cpp
  LuaLauncherDownloadsTests.cpp
  LuaLauncherReplaysTests.cpp
  LuaLauncherPreloadTests.cpp
  LuaLauncherProfileFileTests.cpp
  LuaLauncherNotifyTests.cpp
  LuaLauncherBugReportTests.cpp
  LuaLauncherHostedMenuTests.cpp
  LuaLauncherOptionsLogTests.cpp
  LuaKeysPageTests.cpp
  LuaLauncherGameSortTests.cpp
  LuaLauncherObserveTests.cpp
  LuaUiKitTests.cpp
  LuaUiScaleTests.cpp
  ScrMauiBitmapTests.cpp
  LuaServerFocusNoticeTests.cpp
  LuaMassFabsTests.cpp
  LuaWindowedMenuTests.cpp
  LuaLauncherModsTests.cpp
  LuaLobbyRoomTests.cpp
  LuaRoomAlertsTests.cpp
  LuaLobbyGlassTests.cpp
  LuaLobbyEntryTests.cpp
  LuaLobbySeatTests.cpp
  LuaLobbyKickTests.cpp
  LuaLobbyReloadTests.cpp
  LuaOptionsAdvancedTests.cpp
  LuaOptionsDeviceClassTests.cpp
  LuaPrefsMoveTests.cpp
  LuaRoomLinkReconnectTests.cpp
  LuaLobbyOrderCheckTests.cpp
  LuaLobbyWindowedTests.cpp
  LuaBuildModeHookTests.cpp
  LuaNanSignTests.cpp
  LuaGriffHudTests.cpp
  LuaGriffCameraTests.cpp
  LuaGriffDraftTests.cpp
  LuaGriffKeysTests.cpp
  LuaTouchTipsTests.cpp
  LuaChatPlaceTests.cpp
  LuaReplayEventsTests.cpp
  LuaLobbyPingTests.cpp
  LuaLobbyEscTests.cpp
  LuaLobbyIceDebugTests.cpp
  LuaLobbySeatOrderTests.cpp
  LuaLobbyInvitationsTests.cpp
  LuaLobbyConnectionTestTests.cpp
  LuaLobbyInstantAssistTests.cpp
  LuaLobbyHandicapTests.cpp
  LuaLobbyCarriedPlayersTests.cpp
  LuaLobbyServerModsTests.cpp
  LuaLobbySpectatorDelayTests.cpp
  LuaMarkerPlateTests.cpp
  LuaSignsTests.cpp
  LuaLobbyMapTests.cpp
  LuaLauncherJoinModsTests.cpp
  LuaEscQuitTests.cpp
  LuaCampaignBriefingTests.cpp
  LuaCampaignTests.cpp
  LuaCoopHostTests.cpp
  LuaAiTargetTests.cpp
  LuaLanguageOptionTests.cpp
  LuaRegistryTests.cpp
  LuaRestrictionsTests.cpp
  ScrImportTests.cpp
  ScrMauiMovieTests.cpp
  ScrFromLuaTests.cpp
  ScrTextureDimensionsTests.cpp
  ScrSelectUnitsTests.cpp
)
target_link_libraries(scfa_lua_tests PRIVATE scfa_engine gtest_main)
target_compile_definitions(scfa_lua_tests PRIVATE
  "SCFA_LAUNCHER_UPDATES_LUA=\"${PROJECT_SOURCE_DIR}/data/scfa/modules/lua/ui/launcher/updates.lua\""
  "SCFA_LAUNCHER_LUA_DIR=\"${PROJECT_SOURCE_DIR}/data/scfa/modules/lua/ui/launcher\""
  "SCFA_GRIFF_LUA_DIR=\"${PROJECT_SOURCE_DIR}/data/scfa/modules/lua/ui/griff\""
  "SCFA_GAME_UI_LUA_DIR=\"${PROJECT_SOURCE_DIR}/data/scfa/modules/lua/ui/game\""
  "SCFA_USER_INIT_LUA=\"${PROJECT_SOURCE_DIR}/data/scfa/lua/userInit.lua\""
  "SCFA_HOOK_LUA_DIR=\"${PROJECT_SOURCE_DIR}/data/scfa/lua\""
  "SCFA_FA_LUA_DIR=\"${PROJECT_SOURCE_DIR}/data/fa-lua\"")
set_target_properties(scfa_lua_tests PROPERTIES FOLDER "Tests/Lua")
add_test(NAME lua COMMAND scfa_lua_tests --gtest_filter=-LuaGcThreads.*)
# The sim's worker threads and the collector's bit arrays stay once a thread collected as the sim's: a program of its own.
add_test(NAME lua_gc_threads COMMAND scfa_lua_tests --gtest_filter=LuaGcThreads.* --gtest_fail_if_no_test_selected)
set_tests_properties(lua lua_gc_threads PROPERTIES LABELS "Lua")
