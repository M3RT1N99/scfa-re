# scfa_online: talking to FAF and to our servers, shared by the map editor and the game's launcher
# (.plans/ingame-launcher, WP1-WP2): JSON, URL encoding, FAF's sign-in and lobby, and the platform:: parts they stand
# on (HTTP and WebSocket requests, the sealed token store, running a helper program), and the Discord status (a local
# pipe or socket to the Discord app, issue #561), and the game known to the player's Steam client (the installed
# client's own steamclient and overlay libraries, issue #560). Added in our engine implementation.

add_library(scfa_online STATIC
  ControlService.cpp
  DiscordPresence.cpp
  FafAuth.cpp
  FafChat.cpp
  FafServerSession.cpp
  FafUid.cpp
  FafReplay.cpp
  FafVault.cpp
  GameLink.cpp
  HostedGame.cpp
  Json.cpp
  LaunchArgs.cpp
  LauncherHandoff.cpp
  PhoneShare.cpp
  QrCode.cpp
  ReplayRelay.cpp
  SteamLink.cpp
  "${PROJECT_SOURCE_DIR}/src/online/link/LinkWire.cpp"
  Url.cpp
  Zip.cpp)
target_include_directories(scfa_online PUBLIC "${PROJECT_SOURCE_DIR}/src")
# FAF's public key for the lobby's unique_id, read from FAF's faf-uid program at configure time (issue #542).
include("${PROJECT_SOURCE_DIR}/cmake/ScfaFafUidKey.cmake")
scfa_faf_uid_key("${CMAKE_CURRENT_BINARY_DIR}/generated/online/FafUidKey.h")
target_include_directories(scfa_online PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
if(SCFA_PLATFORM_WINDOWS)
  target_sources(scfa_online PRIVATE
    "${PROJECT_SOURCE_DIR}/src/platform/windows/HttpWindows.cpp"
    "${PROJECT_SOURCE_DIR}/src/platform/windows/LocalSocketWindows.cpp"
    "${PROJECT_SOURCE_DIR}/src/platform/windows/ProcessWindows.cpp"
    "${PROJECT_SOURCE_DIR}/src/platform/windows/SecretStoreWindows.cpp"
    FafUidMachineWindows.cpp)
  # oleaut32 and wbemuuid: WMI for the unique_id's computer details; Mbed TLS: its RSA and AES (FafUid.cpp); iphlpapi:
  # the networks Share to phone announces itself on (PhoneShare.cpp).
  target_link_libraries(scfa_online PUBLIC winhttp crypt32 ws2_32 shell32 ole32 oleaut32 wbemuuid iphlpapi)
  target_link_libraries(scfa_online PRIVATE scfa_mbedtls)
else()
  # Linux and macOS: BSD sockets with Mbed TLS (the build's scfa_mbedtls, cmake/deps/libdatachannel).
  target_sources(scfa_online PRIVATE
    "${PROJECT_SOURCE_DIR}/src/platform/posix/HttpPosix.cpp"
    "${PROJECT_SOURCE_DIR}/src/platform/posix/LocalSocketPosix.cpp"
    "${PROJECT_SOURCE_DIR}/src/platform/posix/ProcessPosix.cpp"
    "${PROJECT_SOURCE_DIR}/src/platform/posix/SecretStorePosix.cpp")
  if(SCFA_PLATFORM_ANDROID)
    target_sources(scfa_online PRIVATE FafUidMachineAndroid.cpp)
  else()
    target_sources(scfa_online PRIVATE FafUidMachinePosix.cpp)
  endif()
  find_package(Threads REQUIRED)
  # dlopen for the Steam client's library (SteamLink.cpp), in libdl before glibc 2.34.
  target_link_libraries(scfa_online PUBLIC scfa_mbedtls Threads::Threads ${CMAKE_DL_LIBS})
endif()
# zlib and zstd: the replay vault's .fafreplay files (FafReplay.cpp).
target_link_libraries(scfa_online PRIVATE scfa_codegen zlib123 scfa_zstd)
set_target_properties(scfa_online PROPERTIES FOLDER "net")

# scfa-online-probe: signs in to FAF's lobby and prints what it sees (WP2's check, local stacks and the live server).
add_executable(scfa_online_probe EXCLUDE_FROM_ALL probe/ProbeMain.cpp)
target_link_libraries(scfa_online_probe PRIVATE scfa_online scfa_codegen)
# The token and data folders come from plain getenv, as scfa_netlink reads its settings.
target_compile_definitions(scfa_online_probe PRIVATE _CRT_SECURE_NO_WARNINGS)
set_target_properties(scfa_online_probe PROPERTIES OUTPUT_NAME "scfa-online-probe" FOLDER "net")
