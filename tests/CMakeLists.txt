# Engine tests: console programs linked against the engine's own objects
# (scfa_engine, src/CMakeLists.txt). Use GoogleTest (gtest / gtest_main) for all
# tests instead of custom test harnesses.
#
#   cmake --build --preset clang-x64-release --target scfa_tests
#   ctest --test-dir build/clang-x64-release --output-on-failure
#
# scfa_tests builds every executable here that links gtest (cmake/ScfaTests.cmake).

add_executable(scfa_net_tests EXCLUDE_FROM_ALL net/NetRobustnessTests.cpp)
target_link_libraries(scfa_net_tests PRIVATE scfa_engine gtest_main)
if(SCFA_SERVER_MODE)
  target_compile_definitions(scfa_net_tests PRIVATE SCFA_SERVER_MODE=1) # the lobby's host on a game server
endif()
set_target_properties(scfa_net_tests PROPERTIES FOLDER "Tests/Existing")
add_test(NAME net_robustness COMMAND scfa_net_tests)
set_tests_properties(net_robustness PROPERTIES LABELS "Existing")

# Peer transports of the UDP connector (issue #232): two connectors in one
# process, over their sockets and through transports.
add_executable(scfa_peer_transport_tests EXCLUDE_FROM_ALL net/PeerTransportTests.cpp)
target_link_libraries(scfa_peer_transport_tests PRIVATE scfa_engine gtest)
set_target_properties(scfa_peer_transport_tests PROPERTIES FOLDER "Tests/Existing")
add_test(NAME net_peer_transport COMMAND scfa_peer_transport_tests)
set_tests_properties(net_peer_transport PROPERTIES LABELS "Existing")

# One argument in a command line as CommandLineToArgvW reads it back (src/platform/CommandLineQuote.h), checked against
# CommandLineToArgvW itself; Linux and macOS run the same file on GetCommandLine (cmake/ScfaPosix.cmake).
add_executable(scfa_command_line_quote_tests EXCLUDE_FROM_ALL platform/CommandLineQuoteTests.cpp)
target_include_directories(scfa_command_line_quote_tests PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(scfa_command_line_quote_tests PRIVATE gtest_main shell32)
set_target_properties(scfa_command_line_quote_tests PROPERTIES FOLDER "Tests/Platform")
add_test(NAME command_line_quote COMMAND scfa_command_line_quote_tests)
set_tests_properties(command_line_quote PROPERTIES LABELS "Platform")

# The bits of a NaN are a PC's on every machine (src/platform/NanSign.h, issue #978), and nothing in the engine goes
# round that; Linux, macOS and Android run the same file (cmake/ScfaPosix.cmake).
add_executable(scfa_nan_sign_tests EXCLUDE_FROM_ALL platform/NanSignTests.cpp)
target_include_directories(scfa_nan_sign_tests PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(scfa_nan_sign_tests PRIVATE gtest_main)
target_compile_definitions(scfa_nan_sign_tests PRIVATE "SCFA_NAN_SIGN_SOURCE_DIR=\"${PROJECT_SOURCE_DIR}\"")
set_target_properties(scfa_nan_sign_tests PROPERTIES FOLDER "Tests/Platform")
add_test(NAME nan_sign COMMAND scfa_nan_sign_tests)
set_tests_properties(nan_sign PROPERTIES LABELS "Platform")

# platform::net (issue #259): loopback sockets and the socket events the lockstep transport
# waits on; Linux runs the same file on NetPosix.cpp (cmake/ScfaPosix.cmake).
add_executable(scfa_platform_net_tests EXCLUDE_FROM_ALL net/PlatformNetTests.cpp)
target_link_libraries(scfa_platform_net_tests PRIVATE scfa_engine gtest_main)
set_target_properties(scfa_platform_net_tests PROPERTIES FOLDER "Tests/Net")
add_test(NAME platform_net COMMAND scfa_platform_net_tests)
set_tests_properties(platform_net PROPERTIES LABELS "Net")

# What the lobby puts on the wire for another player (LOBMSG_NewPeer): the Windows game's
# bytes; Linux runs the same file (cmake/ScfaPosix.cmake).
add_executable(scfa_lobby_wire_tests EXCLUDE_FROM_ALL net/MatchLobbyWireTests.cpp)
target_link_libraries(scfa_lobby_wire_tests PRIVATE scfa_engine gtest_main)
set_target_properties(scfa_lobby_wire_tests PROPERTIES FOLDER "Tests/Net")
add_test(NAME lobby_wire COMMAND scfa_lobby_wire_tests)
set_tests_properties(lobby_wire PROPERTIES LABELS "Net")

# Who simulates and who carries whom in a game where the slower PCs are carried (moho/net/CarryChoice.h, issue #722).
add_executable(scfa_carry_choice_tests EXCLUDE_FROM_ALL net/CarryChoiceTests.cpp net/CarryPlanTests.cpp
  net/StateVoteTests.cpp)
target_link_libraries(scfa_carry_choice_tests PRIVATE scfa_engine gtest_main)
set_target_properties(scfa_carry_choice_tests PROPERTIES FOLDER "Tests/Net")
add_test(NAME carry_choice COMMAND scfa_carry_choice_tests)
set_tests_properties(carry_choice PROPERTIES LABELS "Net")

# A multiplayer save passed over the lobby link to a player who hasn't got it (moho/net/SessionSave.cpp, issue #576):
# host and player in one process.
add_executable(scfa_session_save_transfer_tests EXCLUDE_FROM_ALL net/SessionSaveTransferTests.cpp)
target_link_libraries(scfa_session_save_transfer_tests PRIVATE scfa_engine gtest_main)
set_target_properties(scfa_session_save_transfer_tests PROPERTIES FOLDER "Tests/Net")
add_test(NAME session_save_transfer COMMAND scfa_session_save_transfer_tests)
set_tests_properties(session_save_transfer PROPERTIES LABELS "Net")

# The game's TCP stream (moho/net/CNetTCPBuf.cpp), launcher link's link and a live replay's stream: what
# a read takes straight from the socket counts; Linux runs the same file (cmake/ScfaPosix.cmake).
add_executable(scfa_tcp_stream_tests EXCLUDE_FROM_ALL net/TcpStreamTests.cpp)
target_link_libraries(scfa_tcp_stream_tests PRIVATE scfa_engine gtest_main)
set_target_properties(scfa_tcp_stream_tests PROPERTIES FOLDER "Tests/Net")
add_test(NAME net_tcp_stream COMMAND scfa_tcp_stream_tests)
set_tests_properties(net_tcp_stream PROPERTIES LABELS "Net")

add_executable(scfa_fast_retransmit_tests EXCLUDE_FROM_ALL net/FastRetransmitTests.cpp)
target_link_libraries(scfa_fast_retransmit_tests PRIVATE scfa_engine gtest_main)
set_target_properties(scfa_fast_retransmit_tests PROPERTIES FOLDER "Tests/Existing")
add_test(NAME net_fast_retransmit COMMAND scfa_fast_retransmit_tests)
set_tests_properties(net_fast_retransmit PROPERTIES LABELS "Existing")

# The game channel (net_GameChannel): two connectors whose transports offer it carry their streams on a net channel
# over loss, in order, and close as shipped; with the switch off they use the shipped DATA packets.
add_executable(scfa_game_channel_tests EXCLUDE_FROM_ALL net/GameChannelTests.cpp)
target_link_libraries(scfa_game_channel_tests PRIVATE scfa_engine gtest_main)
set_target_properties(scfa_game_channel_tests PROPERTIES FOLDER "Tests/Net")
add_test(NAME net_game_channel COMMAND scfa_game_channel_tests)
set_tests_properties(net_game_channel PROPERTIES LABELS "Net")

# Network measurements (docs/measurements/NETWORK_MEASUREMENTS.md): beat delivery between N players over an impaired in-process
# network, per carrier and console variables; one JSON object per run for tools/netbench. Not a test.
add_executable(scfa_netbench EXCLUDE_FROM_ALL net/NetBench.cpp)
target_link_libraries(scfa_netbench PRIVATE scfa_engine)
set_target_properties(scfa_netbench PROPERTIES FOLDER "Tools")

# The end of a UDP connector: Destroy, its thread's goodbyes, then the connector deleted with its
# socket and event; Linux runs the same file (cmake/ScfaPosix.cmake).
add_executable(scfa_udp_connector_lifetime_tests EXCLUDE_FROM_ALL net/UdpConnectorLifetimeTests.cpp)
target_link_libraries(scfa_udp_connector_lifetime_tests PRIVATE scfa_engine gtest_main)
set_target_properties(scfa_udp_connector_lifetime_tests PROPERTIES FOLDER "Tests/Net")
add_test(NAME net_udp_connector_lifetime COMMAND scfa_udp_connector_lifetime_tests)
set_tests_properties(net_udp_connector_lifetime PROPERTIES LABELS "Net")

# libjuice gathering against a STUN/TURN server (issue #228), run by hand:
#   scfa_juice_gather <host> <port> [<turn user> <turn password>]
add_executable(scfa_juice_gather EXCLUDE_FROM_ALL netlink/JuiceGatherTest.cpp)
target_link_libraries(scfa_juice_gather PRIVATE scfa_juice scfa_codegen)

# netlink (issue #229): JSON, signalling and SDP checks, then two links in one
# process. --bind <address> where inbound UDP to 0.0.0.0 is dropped. Also our
# relayed-candidate pairing rule (RelayPairingTests.cpp); its probe reads
# libjuice's internal headers, which only that C file sees.
add_executable(scfa_netlink_tests EXCLUDE_FROM_ALL netlink/NetlinkTests.cpp netlink/RelayPairingTests.cpp
  netlink/GameCountersTests.cpp netlink/ThreadPlacerTests.cpp netlink/RelayPairingProbe.c)
set_source_files_properties(netlink/RelayPairingProbe.c PROPERTIES
  INCLUDE_DIRECTORIES "${SCFA_DEPENDENCIES_DIR}/libjuice/src;${SCFA_DEPENDENCIES_DIR}/libjuice/include/juice"
  COMPILE_DEFINITIONS "WIN32_LEAN_AND_MEAN;NOMINMAX;_CRT_SECURE_NO_WARNINGS")
target_link_libraries(scfa_netlink_tests PRIVATE scfa_netlink scfa_codegen gtest)
set_target_properties(scfa_netlink_tests PROPERTIES FOLDER "Tests/Existing")
add_test(NAME netlink COMMAND scfa_netlink_tests)
# The program's one thread for delayed copies is placed by the first test that uses it, so each of these has a process of
# its own; in the run of all they skip.
foreach(_scfa_alone DelayedCopyCloseFromAnotherThreadWaitsForThePlacer DelayedCopyPlacerClosingItsOwnLinkSkipsTheSend)
  add_test(NAME netlink_${_scfa_alone} COMMAND scfa_netlink_tests --gtest_filter=*.${_scfa_alone})
  set_tests_properties(netlink_${_scfa_alone} PROPERTIES FAIL_REGULAR_EXPRESSION "SKIPPED;Running 0 tests")
endforeach()
set_tests_properties(netlink PROPERTIES LABELS "Existing")

# libdatachannel (issue #238): two local peers open an unordered, unreliable
# data channel and echo datagrams. --bind <address> as above.
add_executable(scfa_datachannel_test EXCLUDE_FROM_ALL netlink/DataChannelTest.cpp)
target_link_libraries(scfa_datachannel_test PRIVATE scfa_datachannel scfa_codegen)
set_target_properties(scfa_datachannel_test PROPERTIES CXX_STANDARD 17)
if(MSVC)
  target_compile_options(scfa_datachannel_test PRIVATE /EHsc)
endif()

add_executable(scfa_profiler_tests EXCLUDE_FROM_ALL profiling/ProfilerFacadeTests.cpp)
target_include_directories(scfa_profiler_tests PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(scfa_profiler_tests PRIVATE gtest_main)
set_target_properties(scfa_profiler_tests PROPERTIES FOLDER "Tests/Existing")
add_test(NAME profiler_facade COMMAND scfa_profiler_tests)
set_tests_properties(profiler_facade PROPERTIES LABELS "Existing")

# Post-process shaders (src/moho/render/SmaaShader.h, PostShader.h, FxaaShader.h): the real HLSL runs on a software Direct3D 11
# device (WARP) over synthetic images whose answer is known.
#
#   cmake --build --preset clang-x64-release --target scfa_postprocess_tests
add_executable(scfa_postprocess_tests EXCLUDE_FROM_ALL postprocess/PostProcessTests.cpp)
target_include_directories(scfa_postprocess_tests PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_compile_features(scfa_postprocess_tests PRIVATE cxx_std_20)
target_link_libraries(scfa_postprocess_tests PRIVATE gtest_main)
if(WIN32)
  target_link_libraries(scfa_postprocess_tests PRIVATE d3d11 d3dcompiler)
endif()
set_target_properties(scfa_postprocess_tests PROPERTIES FOLDER "Tests/Render")
add_test(NAME post_process_shaders COMMAND scfa_postprocess_tests)
set_tests_properties(post_process_shaders PROPERTIES LABELS "Render")

# Render scale (src/scfa/gal/backends/common/RenderScale.h): the arithmetic, and the upscale / sharpen shaders run on a software
# Direct3D 11 device (WARP).
#
#   cmake --build --preset clang-x64-release --target scfa_renderscale_tests
# The blur behind the interface's glass (src/moho/render/GlassBlur.h) as well: the same picture as frame.fx's passes make.
add_executable(scfa_renderscale_tests EXCLUDE_FROM_ALL renderscale/RenderScaleTests.cpp renderscale/GlassBlurTests.cpp)
target_include_directories(scfa_renderscale_tests PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_compile_features(scfa_renderscale_tests PRIVATE cxx_std_20)
target_link_libraries(scfa_renderscale_tests PRIVATE gtest_main)
if(WIN32)
  target_link_libraries(scfa_renderscale_tests PRIVATE d3d11 d3dcompiler)
endif()
set_target_properties(scfa_renderscale_tests PROPERTIES FOLDER "Tests/Render")
add_test(NAME render_scale COMMAND scfa_renderscale_tests)
set_tests_properties(render_scale PROPERTIES LABELS "Render")
# The share of the window the 3D picture is drawn at, without a device.
add_executable(scfa_render_share_tests EXCLUDE_FROM_ALL renderscale/RenderShareTests.cpp)
target_include_directories(scfa_render_share_tests PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(scfa_render_share_tests PRIVATE gtest_main)
set_target_properties(scfa_render_share_tests PROPERTIES FOLDER "Tests/Render")
add_test(NAME render_share COMMAND scfa_render_share_tests)
set_tests_properties(render_share PROPERTIES LABELS "Render")

# Added in our engine implementation: where two height grids differ, the parts of the terrain normal map a replay
# seek encodes again (src/moho/terrain/HeightDiff.h, ren_NormalMapDiff).
add_executable(scfa_height_diff_tests EXCLUDE_FROM_ALL terrain/HeightDiffTests.cpp)
target_include_directories(scfa_height_diff_tests PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(scfa_height_diff_tests PRIVATE gtest_main)
set_target_properties(scfa_height_diff_tests PROPERTIES FOLDER "Tests/Render")
add_test(NAME height_diff COMMAND scfa_height_diff_tests)
set_tests_properties(height_diff PROPERTIES LABELS "Render")

# Added in our engine implementation (issue #566): which graphics card a renderer draws on
# (src/scfa/gal/backends/common/AdapterPick.h).
add_executable(scfa_adapter_pick_tests EXCLUDE_FROM_ALL gal/AdapterPickTests.cpp)
target_include_directories(scfa_adapter_pick_tests PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(scfa_adapter_pick_tests PRIVATE gtest_main)
set_target_properties(scfa_adapter_pick_tests PROPERTIES FOLDER "Tests/Render")
add_test(NAME adapter_pick COMMAND scfa_adapter_pick_tests)
set_tests_properties(adapter_pick PROPERTIES LABELS "Render")

# Added in our engine implementation (d3d_StateFilter): which state calls a recording command list already holds
# (src/scfa/gal/backends/common/RepeatedState.h), header-only, no device.
add_executable(scfa_repeated_state_tests EXCLUDE_FROM_ALL gal/RepeatedStateTests.cpp)
target_include_directories(scfa_repeated_state_tests PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(scfa_repeated_state_tests PRIVATE gtest_main)
set_target_properties(scfa_repeated_state_tests PROPERTIES FOLDER "Tests/Render")
add_test(NAME repeated_state COMMAND scfa_repeated_state_tests)
set_tests_properties(repeated_state PROPERTIES LABELS "Render")

# Added in our engine implementation (ren_RenderScaleFps): the share of the view the world is drawn at follows the
# frame rate (src/scfa/gal/backends/common/DynamicResolution.h), header-only, no device.
add_executable(scfa_dynamic_resolution_tests EXCLUDE_FROM_ALL gal/DynamicResolutionTests.cpp)
target_include_directories(scfa_dynamic_resolution_tests PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(scfa_dynamic_resolution_tests PRIVATE gtest_main)
set_target_properties(scfa_dynamic_resolution_tests PROPERTIES FOLDER "Tests/Render")
add_test(NAME dynamic_resolution COMMAND scfa_dynamic_resolution_tests)
set_tests_properties(dynamic_resolution PROPERTIES LABELS "Render")

# Added in our engine implementation (d3d_SlowFrameLog): where the time of a slow frame went
# (src/scfa/gal/backends/common/SlowFrame.h), header-only, no device.
add_executable(scfa_slow_frame_tests EXCLUDE_FROM_ALL gal/SlowFrameTests.cpp)
target_include_directories(scfa_slow_frame_tests PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(scfa_slow_frame_tests PRIVATE gtest_main)
set_target_properties(scfa_slow_frame_tests PROPERTIES FOLDER "Tests/Render")
add_test(NAME slow_frame COMMAND scfa_slow_frame_tests)
set_tests_properties(slow_frame PROPERTIES LABELS "Render")

# Added in our engine implementation (ren_LongFrameLog, ren_ReleaseThread): what the long frame log says and how often,
# and the thread that runs driver calls behind the frames; no device.
find_package(Threads REQUIRED)
add_executable(scfa_long_frame_tests EXCLUDE_FROM_ALL gal/LongFrameTests.cpp
               ${CMAKE_SOURCE_DIR}/src/scfa/gal/LongFrameLines.cpp)
target_include_directories(scfa_long_frame_tests PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(scfa_long_frame_tests PRIVATE gtest_main Threads::Threads)
target_compile_options(scfa_long_frame_tests PRIVATE /EHsc)
set_target_properties(scfa_long_frame_tests PROPERTIES FOLDER "Tests/Render")
add_test(NAME long_frame COMMAND scfa_long_frame_tests)
set_tests_properties(long_frame PROPERTIES LABELS "Render")

# Added in our engine implementation: the stable shadow box (ren_ShadowStable) and the ground outside the view
# that shades it (ren_ShadowGround), pure maths with no device.
add_executable(scfa_shadow_fit_tests EXCLUDE_FROM_ALL render/ShadowStableFitTests.cpp render/ShadowCasterRegionTests.cpp)
target_include_directories(scfa_shadow_fit_tests PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(scfa_shadow_fit_tests PRIVATE gtest_main)
set_target_properties(scfa_shadow_fit_tests PROPERTIES FOLDER "Tests/Render")
add_test(NAME shadow_stable_fit COMMAND scfa_shadow_fit_tests)
set_tests_properties(shadow_stable_fit PROPERTIES LABELS "Render")

# Added in our engine implementation (ren_HiddenUnits): units behind the ground. Which materials count and the pass's
# constants, and the real HLSL on a software Direct3D 11 device (WARP) over frames whose ground and units are placed
# by hand (src/moho/render/HiddenUnitsShader.h).
#
#   cmake --build --preset clang-x64-release --target scfa_hidden_units_tests
add_executable(scfa_hidden_units_tests EXCLUDE_FROM_ALL render/HiddenUnitsTests.cpp render/HiddenUnitsShaderTests.cpp)
target_include_directories(scfa_hidden_units_tests PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_compile_features(scfa_hidden_units_tests PRIVATE cxx_std_20)
target_link_libraries(scfa_hidden_units_tests PRIVATE gtest_main d3d11 d3dcompiler)
set_target_properties(scfa_hidden_units_tests PROPERTIES FOLDER "Tests/Render")
add_test(NAME hidden_units COMMAND scfa_hidden_units_tests)
set_tests_properties(hidden_units PROPERTIES LABELS "Render")

# Added in our engine implementation (ren_RayPoints): how many points the ray-traced passes trace over a view, and the
# real HLSL that brings them to its pixels, on a software Direct3D 11 device (WARP) over boxes and hills placed by hand
# (src/moho/render/RayPoints.h, RayPointsShader.h).
add_executable(scfa_ray_points_tests EXCLUDE_FROM_ALL render/RayPointsGridTests.cpp render/RayPointsTests.cpp)
target_include_directories(scfa_ray_points_tests PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_compile_features(scfa_ray_points_tests PRIVATE cxx_std_20)
target_link_libraries(scfa_ray_points_tests PRIVATE gtest_main d3d11 d3dcompiler)
set_target_properties(scfa_ray_points_tests PROPERTIES FOLDER "Tests/Render")
add_test(NAME ray_points COMMAND scfa_ray_points_tests)
set_tests_properties(ray_points PROPERTIES LABELS "Render")

# Added in our engine implementation (ren_LightLayer): which call of a view draws the light layer, and the real HLSL that
# packs its points and puts them on the frame, on a software Direct3D 11 device (WARP) against the separate passes
# (src/moho/render/LightLayerPlan.h, LightLayerShader.h).
add_executable(scfa_light_layer_tests EXCLUDE_FROM_ALL render/LightLayerPlanTests.cpp render/LightLayerTests.cpp)
target_include_directories(scfa_light_layer_tests PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_compile_features(scfa_light_layer_tests PRIVATE cxx_std_20)
target_link_libraries(scfa_light_layer_tests PRIVATE gtest_main d3d11 d3dcompiler)
set_target_properties(scfa_light_layer_tests PROPERTIES FOLDER "Tests/Render")
add_test(NAME light_layer COMMAND scfa_light_layer_tests)
set_tests_properties(light_layer PROPERTIES LABELS "Render")

# Added in our engine implementation: the cheaper forms of the full-view passes. Which rows of a view the computed sky
# shows in (ren_SkySimRows, src/moho/render/SkyRows.h), and the real HLSL of the sky, the height fog, the interface's
# mark in an HDR frame, the anti-aliasing and the sharpening on a software Direct3D 11 device (WARP), each drawn the old
# way and the new one (ren_SkySimRows, ren_AtmospherePack, ren_HdrUiCut, ren_TaaTiles, ren_OutputDirect).
add_executable(scfa_frame_chain_tests EXCLUDE_FROM_ALL render/SkyRowsTests.cpp render/FrameChainShaderTests.cpp)
target_include_directories(scfa_frame_chain_tests PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_compile_features(scfa_frame_chain_tests PRIVATE cxx_std_20)
target_link_libraries(scfa_frame_chain_tests PRIVATE gtest_main d3d11 d3dcompiler)
set_target_properties(scfa_frame_chain_tests PROPERTIES FOLDER "Tests/Render")
add_test(NAME frame_chain COMMAND scfa_frame_chain_tests)
set_tests_properties(frame_chain PROPERTIES LABELS "Render")

# Added in our engine implementation: the circles of vision the fog of war leaves out (ren_FogCover). Header only.
add_executable(scfa_vision_cover_tests EXCLUDE_FROM_ALL render/VisionCoverTests.cpp)
target_include_directories(scfa_vision_cover_tests PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_compile_features(scfa_vision_cover_tests PRIVATE cxx_std_20)
target_link_libraries(scfa_vision_cover_tests PRIVATE gtest_main)
set_target_properties(scfa_vision_cover_tests PROPERTIES FOLDER "Tests/Render")
add_test(NAME vision_cover COMMAND scfa_vision_cover_tests)
set_tests_properties(vision_cover PROPERTIES LABELS "Render")

# Added in our engine implementation: the interface's bulk copy of retained quads (ui_BulkReplay) flushes where one
# at a time would. Header only.
add_executable(scfa_append_capped_tests EXCLUDE_FROM_ALL render/AppendCappedTests.cpp)
target_include_directories(scfa_append_capped_tests PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(scfa_append_capped_tests PRIVATE gtest_main)
set_target_properties(scfa_append_capped_tests PROPERTIES FOLDER "Tests/Render")
add_test(NAME append_capped COMMAND scfa_append_capped_tests)
set_tests_properties(append_capped PROPERTIES LABELS "Render")

# Added in our engine implementation (ren_ShieldRipples): where a wave on a shield dome enters a dome overlapping it.
# Header only.
add_executable(scfa_shield_ripple_tests EXCLUDE_FROM_ALL render/ShieldRippleMathTests.cpp)
target_include_directories(scfa_shield_ripple_tests PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(scfa_shield_ripple_tests PRIVATE gtest_main)
set_target_properties(scfa_shield_ripple_tests PROPERTIES FOLDER "Tests/Render")
add_test(NAME shield_ripple_math COMMAND scfa_shield_ripple_tests)
set_tests_properties(shield_ripple_math PROPERTIES LABELS "Render")

# Added in our engine implementation (issue #553): the Visual preset's decisions (src/moho/render/VisualPreset.cpp):
# weak graphics cards, the preset table and the preset a profile matches. No device, no Lua.
add_executable(scfa_visual_preset_tests EXCLUDE_FROM_ALL render/VisualPresetTests.cpp
  ${CMAKE_SOURCE_DIR}/src/moho/render/VisualPreset.cpp)
target_include_directories(scfa_visual_preset_tests PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(scfa_visual_preset_tests PRIVATE gtest_main)
set_target_properties(scfa_visual_preset_tests PROPERTIES FOLDER "Tests/Render")
add_test(NAME visual_preset COMMAND scfa_visual_preset_tests)
set_tests_properties(visual_preset PROPERTIES LABELS "Render")
# The class of a device and what its new profiles start on (src/moho/render/DeviceClass.cpp, issue #666). No device, no
# Lua.
add_executable(scfa_device_class_tests EXCLUDE_FROM_ALL render/DeviceClassTests.cpp
  ${CMAKE_SOURCE_DIR}/src/moho/render/DeviceClass.cpp ${CMAKE_SOURCE_DIR}/src/moho/render/VisualPreset.cpp)
target_include_directories(scfa_device_class_tests PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(scfa_device_class_tests PRIVATE gtest_main)
set_target_properties(scfa_device_class_tests PROPERTIES FOLDER "Tests/Render")
add_test(NAME device_class COMMAND scfa_device_class_tests)
set_tests_properties(device_class PROPERTIES LABELS "Render")
# Both against the registry the engine builds (every table entry a registered feature with those states).
add_executable(scfa_visual_preset_registry_tests EXCLUDE_FROM_ALL render/VisualPresetRegistryTests.cpp)
target_link_libraries(scfa_visual_preset_registry_tests PRIVATE scfa_engine gtest_main)
set_target_properties(scfa_visual_preset_registry_tests PROPERTIES FOLDER "Tests/Render")
add_test(NAME visual_preset_registry COMMAND scfa_visual_preset_registry_tests)
set_tests_properties(visual_preset_registry PROPERTIES LABELS "Render")

# Added in our engine implementation: EffectScan.h against the std::regex patterns it replaced, on
# generated text. The SFD movie header parser on synthetic headers (moved from tools/sfd-inspect); no
# engine needed.
add_executable(scfa_sfd_parser_tests EXCLUDE_FROM_ALL movie/SfdHeaderParserTests.cpp
  ${CMAKE_SOURCE_DIR}/src/moho/movie/sfd/SfdHeaderParser.cpp)
target_include_directories(scfa_sfd_parser_tests PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(scfa_sfd_parser_tests PRIVATE gtest_main)
set_target_properties(scfa_sfd_parser_tests PROPERTIES FOLDER "Tests/Movie")
add_test(NAME sfd_header_parser COMMAND scfa_sfd_parser_tests)
set_tests_properties(sfd_header_parser PROPERTIES LABELS "Movie")

add_executable(scfa_effect_scan_tests EXCLUDE_FROM_ALL effect_scan/EffectScanTests.cpp)
target_include_directories(scfa_effect_scan_tests PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(scfa_effect_scan_tests PRIVATE gtest_main)
set_target_properties(scfa_effect_scan_tests PROPERTIES FOLDER "Tests/Existing")
add_test(NAME effect_scan COMMAND scfa_effect_scan_tests)
set_tests_properties(effect_scan PROPERTIES LABELS "Existing")

# Added in our engine implementation (dedicated-server plan WP9.1): the server's encoder of the sim's effect
# operations, its per-view effects lane and the lane's reader; plan WP9.3: the client's applier of the lane.
add_executable(scfa_effect_op_encoder_tests EXCLUDE_FROM_ALL server/EffectOpEncoderTests.cpp server/EffectOpRouterTests.cpp
  server/EffectLaneApplierTests.cpp
  ${CMAKE_SOURCE_DIR}/src/server/EffectOpEncoder.cpp ${CMAKE_SOURCE_DIR}/src/server/EffectOpRouter.cpp
  ${CMAKE_SOURCE_DIR}/src/remote/wire/EffectLane.cpp ${CMAKE_SOURCE_DIR}/src/remote/client/EffectLaneApplier.cpp)
target_include_directories(scfa_effect_op_encoder_tests PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(scfa_effect_op_encoder_tests PRIVATE gtest_main)
set_target_properties(scfa_effect_op_encoder_tests PROPERTIES FOLDER "Tests/Headless")
add_test(NAME effect_op_encoder COMMAND scfa_effect_op_encoder_tests)
set_tests_properties(effect_op_encoder PROPERTIES LABELS "Headless")

# Added in our engine implementation (dedicated-server plan WP10.9, WPR.14): the server-mode client's
# interpolation buffer, its beat synthesis and the display model they run under, on scripted view arrivals; no
# engine needed.
add_executable(scfa_interp_buffer_tests EXCLUDE_FROM_ALL remote/InterpBufferTests.cpp
  ${CMAKE_SOURCE_DIR}/src/remote/client/InterpBuffer.cpp ${CMAKE_SOURCE_DIR}/src/remote/client/BeatSynthesis.cpp
  ${CMAKE_SOURCE_DIR}/src/remote/client/DisplayModel.cpp ${CMAKE_SOURCE_DIR}/src/remote/client/BeatClock.cpp)
target_include_directories(scfa_interp_buffer_tests PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(scfa_interp_buffer_tests PRIVATE gtest_main)
set_target_properties(scfa_interp_buffer_tests PROPERTIES FOLDER "Tests/Headless")
add_test(NAME interp_buffer COMMAND scfa_interp_buffer_tests)
set_tests_properties(interp_buffer PROPERTIES LABELS "Headless")

# Added in our engine implementation (docs/servers/CLIENT_SERVER.md "Own units on the client"): the server-mode client's
# prediction of its own units against a scripted server; no engine needed.
add_executable(scfa_own_unit_predictor_tests EXCLUDE_FROM_ALL remote/OwnUnitPredictorTests.cpp remote/WalkPhaseTests.cpp
  remote/PredictRouteTests.cpp ${CMAKE_SOURCE_DIR}/src/remote/client/OwnUnitPredictor.cpp
  ${CMAKE_SOURCE_DIR}/src/remote/client/PredictRoute.cpp ${CMAKE_SOURCE_DIR}/src/remote/client/BeatSynthesis.cpp)
target_include_directories(scfa_own_unit_predictor_tests PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(scfa_own_unit_predictor_tests PRIVATE gtest_main)
set_target_properties(scfa_own_unit_predictor_tests PROPERTIES FOLDER "Tests/Headless")
add_test(NAME own_unit_predictor COMMAND scfa_own_unit_predictor_tests)
set_tests_properties(own_unit_predictor PROPERTIES LABELS "Headless")

# Added in our engine implementation (issue #480, docs/playing/TOUCH_CONTROLS.md): the touch controls' gestures
# (src/platform/touch) and the rules of the touch scheme Griff (src/moho/ui/Griff*.h), on scripted fingers; no engine,
# SDL or system needed. scfa_codegen holds the floating point to the engine's rules: the gestures' numbers are compared
# exactly.
add_executable(scfa_touch_tests EXCLUDE_FROM_ALL
  touch/TouchInputTests.cpp touch/TouchStrokeTests.cpp touch/TouchRailTests.cpp touch/TouchDraftTests.cpp
  touch/TouchUndoTests.cpp touch/TouchGriffHandleTests.cpp touch/TouchCoversTests.cpp touch/TouchPageInputTests.cpp
  touch/TapTargetTests.cpp touch/ListDragTests.cpp touch/GriffDraftTests.cpp touch/GriffUndoTests.cpp
  touch/GriffLassoTests.cpp touch/GriffEdgeTests.cpp
  touch/GriffGroupsTests.cpp touch/GriffPlaceTests.cpp touch/GriffTapTests.cpp touch/GriffCameraTests.cpp
  touch/GriffCrowdTests.cpp touch/GriffSkirtsTests.cpp touch/GriffCameraClearTests.cpp touch/HostQueueTests.cpp
  touch/ScreenSizeTests.cpp touch/HeldTipTests.cpp
  ${CMAKE_SOURCE_DIR}/src/platform/touch/TouchInput.cpp ${CMAKE_SOURCE_DIR}/src/platform/touch/Stroke.cpp
  ${CMAKE_SOURCE_DIR}/src/platform/touch/Rail.cpp ${CMAKE_SOURCE_DIR}/src/platform/touch/Draft.cpp
  ${CMAKE_SOURCE_DIR}/src/platform/touch/PageInput.cpp)
target_include_directories(scfa_touch_tests PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_compile_features(scfa_touch_tests PRIVATE cxx_std_20)
target_link_libraries(scfa_touch_tests PRIVATE scfa_codegen gtest_main)
set_target_properties(scfa_touch_tests PROPERTIES FOLDER "Tests/Touch")
add_test(NAME touch_controls COMMAND scfa_touch_tests)
set_tests_properties(touch_controls PROPERTIES LABELS "Touch")

# Added in our engine implementation: where UserDecal:SetOrientation puts a decal's corner so
# it stays centred.
add_executable(scfa_scripted_decal_tests EXCLUDE_FROM_ALL scripted_decal/PlacementTests.cpp)
target_include_directories(scfa_scripted_decal_tests PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(scfa_scripted_decal_tests PRIVATE gtest_main)
set_target_properties(scfa_scripted_decal_tests PROPERTIES FOLDER "Tests/Render")
add_test(NAME scripted_decal_placement COMMAND scfa_scripted_decal_tests)
set_tests_properties(scripted_decal_placement PROPERTIES LABELS "Render")

# Added in our engine implementation: ImageCodec's DDS writer against the d3dx11_43.dll the
# process loads, so the same exe checks Microsoft's on Windows and Wine's under Wine; and BC1 to
# BC3 on the CPU, as the Vulkan backend decodes them for a device without BC textures, against
# DirectXTex and WARP, and the formats it holds them in (VulkanCore.h, hence the Vulkan headers).
add_executable(scfa_image_codec_tests EXCLUDE_FROM_ALL image_codec/ImageCodecTests.cpp
  image_codec/BlockCompressionTests.cpp image_codec/BlockCompressionCodecTests.cpp
  image_codec/BlockCompressionWarpTests.cpp image_codec/D3dx11TextureTests.cpp)
target_include_directories(scfa_image_codec_tests PRIVATE ${SCFA_DEPENDENCIES_DIR}/vulkan/include)
target_link_libraries(scfa_image_codec_tests PRIVATE scfa_engine gtest_main)
set_target_properties(scfa_image_codec_tests PROPERTIES FOLDER "Tests/Existing")
add_test(NAME image_codec COMMAND scfa_image_codec_tests)
set_tests_properties(image_codec PROPERTIES LABELS "Existing")

# The DDS topology rule is shared with D3D11 and can be checked without D3DX/WARP.
add_executable(scfa_texture_quality_tests EXCLUDE_FROM_ALL image_codec/TextureQualityTests.cpp)
target_include_directories(scfa_texture_quality_tests PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(scfa_texture_quality_tests PRIVATE gtest_main)
set_target_properties(scfa_texture_quality_tests PROPERTIES FOLDER "Tests/Existing")
add_test(NAME texture_quality COMMAND scfa_texture_quality_tests)
set_tests_properties(texture_quality PROPERTIES LABELS "Existing")

# Added in our engine implementation (dedicated-server plan WPL.23): golden
# sim-math tests (tests/sim_math). Built with every build, and run right after
# it: a change that moves one result of the simulation's parity-sensitive
# arithmetic fails the build. `scfa_sim_math_tests --generate <file>` rewrites
# the golden file (only on Windows x64, see the source).
add_executable(scfa_sim_math_tests sim_math/SimMathTests.cpp sim_math/SimKernelTests.cpp sim_math/CrtMathPathTests.cpp)
target_link_libraries(scfa_sim_math_tests PRIVATE scfa_engine gtest)
set_target_properties(scfa_sim_math_tests PROPERTIES FOLDER "Tests/Existing")
set(_scfa_sim_math_golden "${CMAKE_CURRENT_SOURCE_DIR}/sim_math/golden.txt")
# The x86 build's recorded differences from the x64 golden (the file's header
# gives the reason).
set(_scfa_sim_math_known "${CMAKE_CURRENT_SOURCE_DIR}/sim_math/known_windows-${SCFA_TARGET_ARCH}.txt")
target_compile_definitions(scfa_sim_math_tests PRIVATE
  SCFA_SIM_MATH_GOLDEN="${_scfa_sim_math_golden}"
)
if(EXISTS "${_scfa_sim_math_known}")
  target_compile_definitions(scfa_sim_math_tests PRIVATE
    SCFA_SIM_MATH_KNOWN="${_scfa_sim_math_known}"
  )
endif()
set(_scfa_sim_math_args "${_scfa_sim_math_golden}")
if(EXISTS "${_scfa_sim_math_known}")
  list(APPEND _scfa_sim_math_args --known "${_scfa_sim_math_known}")
endif()
if(EXISTS "${_scfa_sim_math_golden}")
  add_custom_command(TARGET scfa_sim_math_tests POST_BUILD
    COMMAND "$<TARGET_FILE:scfa_sim_math_tests>" ${_scfa_sim_math_args}
    COMMENT "Checking the simulation's arithmetic against tests/sim_math/golden.txt"
    VERBATIM)
  add_test(NAME sim_math COMMAND "$<TARGET_FILE:scfa_sim_math_tests>" ${_scfa_sim_math_args})
  set_tests_properties(sim_math PROPERTIES LABELS "Existing")
endif()

# The x87 blocks of the 32-bit engine, inlined between SSE instructions (src/legacy/math/X87Block.h). A program of its own,
# which takes the engine's mathematics alone, so that each pull request can build it for x86 in a short time
# (.github/workflows/windows-commands.yml). A processor passes the tests in any case; the look at the finished program
# (cmake/ScfaX87Registers.cmake) is what finds a block that lets a value live on, on every computer.
if(SCFA_ARCH_X86)
  add_executable(scfa_x87_block_tests sim_math/X87BlockTests.cpp "${PROJECT_SOURCE_DIR}/src/legacy/math/X87Math.cpp"
    "${PROJECT_SOURCE_DIR}/src/legacy/math/Libm.cpp")
  target_include_directories(scfa_x87_block_tests PRIVATE "${PROJECT_SOURCE_DIR}/src")
  target_link_libraries(scfa_x87_block_tests PRIVATE gtest_main)
  set_target_properties(scfa_x87_block_tests PROPERTIES FOLDER "Tests/Existing")
  scfa_check_x87_registers(scfa_x87_block_tests)
  add_test(NAME x87_block COMMAND scfa_x87_block_tests)
  set_tests_properties(x87_block PROPERTIES LABELS "Existing")
endif()

# Golden tests of the engine's geometry types (tests/math_types): every vector,
# quaternion, which the engine used until December 2026. Built with every build
# and run right after it, like sim_math. `scfa_math_types_tests --generate <file>`
# rewrites the golden file (Windows x64 only).
add_executable(scfa_math_types_tests math_types/MathTypesTests.cpp)
target_link_libraries(scfa_math_types_tests PRIVATE scfa_engine gtest)
set_target_properties(scfa_math_types_tests PROPERTIES FOLDER "Tests/Existing")
set(_scfa_math_types_golden "${CMAKE_CURRENT_SOURCE_DIR}/math_types/golden.txt")
if(EXISTS "${_scfa_math_types_golden}")
  add_custom_command(TARGET scfa_math_types_tests POST_BUILD
    COMMAND "$<TARGET_FILE:scfa_math_types_tests>" "${_scfa_math_types_golden}"
    COMMENT "Checking the geometry types against tests/math_types/golden.txt"
    VERBATIM)
  add_test(NAME math_types COMMAND "$<TARGET_FILE:scfa_math_types_tests>" "${_scfa_math_types_golden}")
  set_tests_properties(math_types PROPERTIES LABELS "Existing")
endif()

# Added in our engine implementation (replay timeline): reading a replay's length leaves
# the stream as it was, and the keyframes the viewer saves itself keep to 5% of the time (tests/replay).
add_executable(scfa_replay_scan_tests EXCLUDE_FROM_ALL replay/ReplayScanTests.cpp replay/ReplayKeyframePacingTests.cpp)
target_link_libraries(scfa_replay_scan_tests PRIVATE scfa_engine gtest_main)
set_target_properties(scfa_replay_scan_tests PROPERTIES FOLDER "Tests/Existing")
add_test(NAME replay_scan COMMAND scfa_replay_scan_tests)
set_tests_properties(replay_scan PROPERTIES LABELS "Existing")

# Recorded games played back by headless with every checksum compared (tests/replay); skipped
# without SCFA_REPLAY_DATA. Games take minutes, hence the timeout.
add_executable(scfa_replay_playback_tests EXCLUDE_FROM_ALL replay/ReplayPlaybackTests.cpp)
target_link_libraries(scfa_replay_playback_tests PRIVATE gtest_main)
# No engine library, so no force-included platform/PlatformDefines.h: the test includes it from src.
target_include_directories(scfa_replay_playback_tests PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_compile_definitions(scfa_replay_playback_tests PRIVATE SCFA_HEADLESS_EXE="$<TARGET_FILE:headless>"
  SCFA_REPLAY_ZOO_DIR="${CMAKE_CURRENT_SOURCE_DIR}/replay/zoo")
if(SCFA_SERVER_MODE)
  # The server's checks (--seats, --oracle-check, --view-frames, ...) exist only in a server-mode headless.
  target_compile_definitions(scfa_replay_playback_tests PRIVATE SCFA_HEADLESS_SERVER_MODE=1)
endif()
add_dependencies(scfa_replay_playback_tests headless)
set_target_properties(scfa_replay_playback_tests PROPERTIES FOLDER "Tests/Replay")
add_test(NAME replay_playback COMMAND scfa_replay_playback_tests)
set_tests_properties(replay_playback PROPERTIES LABELS "Replay" TIMEOUT 7200)

# docs/servers/CLIENT_SERVER.md: the server program runs on Windows too (a player's game hosts it), so its seats, control
# channel, replay log, army board and TCP listeners are tested here as on Linux (cmake/ScfaPosix.cmake).
if(SCFA_SERVER_MODE)
  add_executable(scfa_seat_tests EXCLUDE_FROM_ALL server/SeatTests.cpp server/ControlChannelTests.cpp
    server/ReplayLogTests.cpp server/ArmyBoardTests.cpp server/ListenerLimitTests.cpp server/SaveVoteTests.cpp server/RecoveryTests.cpp
    server/HostedLaunchTests.cpp server/ServerViewsTests.cpp
    ${CMAKE_SOURCE_DIR}/src/server/SeatIntake.cpp ${CMAKE_SOURCE_DIR}/src/server/ArmyBoard.cpp
    ${CMAKE_SOURCE_DIR}/src/server/ObserverListener.cpp ${CMAKE_SOURCE_DIR}/src/server/ControlChannel.cpp
    ${CMAKE_SOURCE_DIR}/src/server/ControlListener.cpp ${CMAKE_SOURCE_DIR}/src/server/RestListener.cpp
    ${CMAKE_SOURCE_DIR}/src/server/ReplayLog.cpp ${CMAKE_SOURCE_DIR}/src/server/LiveReplaySender.cpp
    ${CMAKE_SOURCE_DIR}/src/server/RoomRelay.cpp ${CMAKE_SOURCE_DIR}/src/server/RoomScriptData.cpp
    ${CMAKE_SOURCE_DIR}/src/server/RoomSignaller.cpp ${CMAKE_SOURCE_DIR}/src/server/RecoveryFeed.cpp
    ${CMAKE_SOURCE_DIR}/src/server/HostedLaunch.cpp ${CMAKE_SOURCE_DIR}/src/update/Utf8Path.cpp
    ${CMAKE_SOURCE_DIR}/src/server/ServerNet.cpp ${CMAKE_SOURCE_DIR}/src/server/ServerViews.cpp
    ${CMAKE_SOURCE_DIR}/src/server/EffectOpEncoder.cpp ${CMAKE_SOURCE_DIR}/src/server/EffectOpRouter.cpp
    ${CMAKE_SOURCE_DIR}/src/server/EffectOpRecorder.cpp
    # The lobby relay's client side and a client's view messages (on Windows the game's own sources, not scfa_sim's).
    ${CMAKE_SOURCE_DIR}/src/remote/client/ServerRelayConnector.cpp
    ${CMAKE_SOURCE_DIR}/src/remote/client/ServerViewClient.cpp)
  target_include_directories(scfa_seat_tests PRIVATE "${PROJECT_SOURCE_DIR}/src")
  target_link_libraries(scfa_seat_tests PRIVATE scfa_sim scfa_netchannel scfa_monocypher gtest_main)
  target_compile_definitions(scfa_seat_tests PRIVATE SCFA_SERVER_MODE=1)
  set_target_properties(scfa_seat_tests PROPERTIES FOLDER "Tests/Server")
  add_test(NAME server_seat COMMAND scfa_seat_tests)
  set_tests_properties(server_seat PROPERTIES LABELS "Server")
endif()

# CZipFile reads entries whose data starts at or past 2 GiB.
add_executable(scfa_zip_offset_tests EXCLUDE_FROM_ALL zip/ZipOffsetTests.cpp)
target_link_libraries(scfa_zip_offset_tests PRIVATE scfa_engine gtest_main)
set_target_properties(scfa_zip_offset_tests PROPERTIES FOLDER "Tests/Existing")
add_test(NAME zip_offset COMMAND scfa_zip_offset_tests)
set_tests_properties(zip_offset PROPERTIES LABELS "Existing")

# Added in our engine implementation: scfa-lua.nx2, FAF UI Lua that scfa-re ships, is used only
# for the FAF files it was made from (moho/misc/ScfaLuaOverrides.h).
add_executable(scfa_fa_lua_tests EXCLUDE_FROM_ALL zip/ScfaLuaOverridesTests.cpp)
target_link_libraries(scfa_fa_lua_tests PRIVATE scfa_engine gtest_main)
# The archive the build ships, which the engine's zip reader must be able to read whole.
include("${PROJECT_SOURCE_DIR}/cmake/ScfaLuaArchive.cmake")
add_dependencies(scfa_fa_lua_tests scfa_fa_lua_archive)
target_compile_definitions(scfa_fa_lua_tests PRIVATE
  "SCFA_FA_LUA_ARCHIVE=\"${SCFA_FA_LUA_ARCHIVE}\"" "SCFA_FA_LUA_SOURCE=\"${SCFA_FA_LUA_DIR}\"")
set_target_properties(scfa_fa_lua_tests PROPERTIES FOLDER "Tests/Zip")
add_test(NAME fa_lua_overrides COMMAND scfa_fa_lua_tests)
set_tests_properties(fa_lua_overrides PROPERTIES LABELS "Zip")

# Added in our engine implementation: sealed console lines (moho/console/ConsoleTrailSeal.h).
add_executable(scfa_console_trail_tests EXCLUDE_FROM_ALL console/ConsoleTrailSealTests.cpp console/ConsoleTrailHookTests.cpp)
target_link_libraries(scfa_console_trail_tests PRIVATE scfa_engine gtest_main)
set_target_properties(scfa_console_trail_tests PROPERTIES FOLDER "Tests/Console")
add_test(NAME console_trail_seal COMMAND scfa_console_trail_tests)
set_tests_properties(console_trail_seal PROPERTIES LABELS "Console")

# Added in our engine implementation (#247): the user preferences from several
# threads at once (tests/prefs); fails without USER_PreferencesLock.
add_executable(scfa_prefs_thread_tests EXCLUDE_FROM_ALL prefs/PrefsThreadTests.cpp)
target_link_libraries(scfa_prefs_thread_tests PRIVATE scfa_engine gtest_main)
set_target_properties(scfa_prefs_thread_tests PROPERTIES FOLDER "Tests/Existing")
add_test(NAME prefs_threads COMMAND scfa_prefs_thread_tests)
set_tests_properties(prefs_threads PROPERTIES LABELS "Existing")

# Added in our engine implementation: the skeleton a model builds the first time it is asked for, from a model
# made in memory (tests/resource): its bones, one skeleton for threads that ask together, what it keeps alive.
add_executable(scfa_scm_skeleton_tests EXCLUDE_FROM_ALL resource/ScmSkeletonTests.cpp)
target_link_libraries(scfa_scm_skeleton_tests PRIVATE scfa_engine gtest_main)
set_target_properties(scfa_scm_skeleton_tests PROPERTIES FOLDER "Tests/Existing")
add_test(NAME scm_skeleton COMMAND scfa_scm_skeleton_tests)
set_tests_properties(scm_skeleton PROPERTIES LABELS "Existing")

# Added in our engine implementation (dedicated-server plan WPL.4, WPR.11): what
# the static initialisers of scfa_main's objects registered (tests/registry).
add_executable(scfa_registration_dump EXCLUDE_FROM_ALL registry/RegistrationDump.cpp)
target_link_libraries(scfa_registration_dump PRIVATE scfa_engine)

# Added in our engine implementation (dedicated-server plan WPL.4, WPR.11): every map in a
# list loaded with the client's and the headless terrain resource, compared
# (tests/terrain). Needs the game data: run it from a folder staged like the game's bin
# folder with --maps <list> /init <init.lua>; without them its test is skipped.
add_executable(scfa_terrain_check EXCLUDE_FROM_ALL terrain/TerrainCheck.cpp)
target_link_libraries(scfa_terrain_check PRIVATE scfa_engine gtest)
set_target_properties(scfa_terrain_check PROPERTIES FOLDER "Tests/Terrain")

# Added in our engine implementation (dedicated-server plan WPR.21): the
# difffuzz targets on the engine's objects.
set(SCFA_MATH_DUMP_ENGINE scfa_engine)
include("${CMAKE_SOURCE_DIR}/tools/difffuzz/dump.cmake")
add_subdirectory(remote)

add_subdirectory(memory)
add_subdirectory(tread_rotation)
add_subdirectory(core)
add_subdirectory(diagnostics)
add_subdirectory(containers)
add_subdirectory(lua)
add_subdirectory(gal)
add_subdirectory(reflection)
add_subdirectory(render_math)
add_subdirectory(startup)
add_subdirectory(netcore)

# Entity update scroll snapshots and payload ownership.
add_executable(scfa_recon_scroll_packet_tests EXCLUDE_FROM_ALL sim/ReconScrollPacketTests.cpp)
target_link_libraries(scfa_recon_scroll_packet_tests PRIVATE scfa_engine gtest_main)
set_target_properties(scfa_recon_scroll_packet_tests PROPERTIES FOLDER "Tests/Existing")
add_test(NAME recon_scroll_packet COMMAND scfa_recon_scroll_packet_tests)
set_tests_properties(recon_scroll_packet PROPERTIES TIMEOUT 120 LABELS "Existing")

# Allied range-ring sync overrides (Sim -> SSyncData).
add_executable(scfa_allied_range_rings_tests EXCLUDE_FROM_ALL sim/AlliedRangeRingsTests.cpp)
target_link_libraries(scfa_allied_range_rings_tests PRIVATE scfa_engine gtest_main)
set_target_properties(scfa_allied_range_rings_tests PROPERTIES FOLDER "Tests/Sim")
add_test(NAME allied_range_rings COMMAND scfa_allied_range_rings_tests)
set_tests_properties(allied_range_rings PROPERTIES TIMEOUT 120 LABELS "Sim")

# Allied intel range-ring profile classification and unit-mode filtering.
add_executable(scfa_allied_range_filter_tests EXCLUDE_FROM_ALL render/AlliedRangeFilterTests.cpp)
target_link_libraries(scfa_allied_range_filter_tests PRIVATE scfa_engine gtest_main)
set_target_properties(scfa_allied_range_filter_tests PROPERTIES FOLDER "Tests/Render")
add_test(NAME allied_range_filter COMMAND scfa_allied_range_filter_tests)
set_tests_properties(allied_range_filter PROPERTIES TIMEOUT 120 LABELS "Render")

# The /NUMA node search with the processor counts the POSIX shim reports on large hosts (issue #639).
add_executable(scfa_numa_node_search_tests EXCLUDE_FROM_ALL sim/NumaNodeSearchTests.cpp)
target_include_directories(scfa_numa_node_search_tests PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(scfa_numa_node_search_tests PRIVATE gtest_main)
set_target_properties(scfa_numa_node_search_tests PROPERTIES FOLDER "Tests/Sim")
add_test(NAME numa_node_search COMMAND scfa_numa_node_search_tests)
set_tests_properties(numa_node_search PROPERTIES TIMEOUT 60 LABELS "Sim")

# Added in our engine implementation: the default animation skeleton saved through a pose's
# shared_ptr (issue #578).
add_executable(scfa_default_skeleton_archive_tests EXCLUDE_FROM_ALL sim/DefaultSkeletonArchiveTests.cpp)
target_link_libraries(scfa_default_skeleton_archive_tests PRIVATE scfa_engine gtest_main)
set_target_properties(scfa_default_skeleton_archive_tests PROPERTIES FOLDER "Tests/Sim")
add_test(NAME default_skeleton_archive COMMAND scfa_default_skeleton_archive_tests)
set_tests_properties(default_skeleton_archive PROPERTIES LABELS "Sim")

# Added in our engine implementation: a pose update reuses the pose it retired earlier once the client let go of it
# (sim_PoseSpare).
add_executable(scfa_pose_spare_tests EXCLUDE_FROM_ALL sim/PoseSpareTests.cpp)
target_link_libraries(scfa_pose_spare_tests PRIVATE scfa_engine gtest_main)
set_target_properties(scfa_pose_spare_tests PROPERTIES FOLDER "Tests/Sim")
add_test(NAME pose_spare COMMAND scfa_pose_spare_tests)
set_tests_properties(pose_spare PROPERTIES LABELS "Sim")

# Added in our engine implementation: client-side transport cargo drop
# pre-orders.
add_executable(scfa_transport_preorder_tests EXCLUDE_FROM_ALL sim/TransportPreOrdersTests.cpp)
target_link_libraries(scfa_transport_preorder_tests PRIVATE scfa_engine gtest_main)
set_target_properties(scfa_transport_preorder_tests PROPERTIES FOLDER "Tests/Sim")
add_test(NAME transport_preorders COMMAND scfa_transport_preorder_tests)
set_tests_properties(transport_preorders PROPERTIES LABELS "Sim")

# Added in our engine implementation: the sim job stream's FinishAll with the pool's one worker
# held by an older job.
add_executable(scfa_jobstream_tests EXCLUDE_FROM_ALL sim/JobStreamTests.cpp)
target_link_libraries(scfa_jobstream_tests PRIVATE scfa_engine gtest_main)
set_target_properties(scfa_jobstream_tests PROPERTIES FOLDER "Tests/Sim")
add_test(NAME jobstream COMMAND scfa_jobstream_tests)
set_tests_properties(jobstream PROPERTIES LABELS "Sim")

# Added in our engine implementation: the Lua collections' own worker pool (lua_GcWorkers).
add_executable(scfa_collector_pool_tests EXCLUDE_FROM_ALL sim/CollectorPoolTests.cpp)
target_link_libraries(scfa_collector_pool_tests PRIVATE scfa_engine gtest_main)
set_target_properties(scfa_collector_pool_tests PROPERTIES FOLDER "Tests/Sim")
add_test(NAME collector_pool COMMAND scfa_collector_pool_tests)
set_tests_properties(collector_pool PROPERTIES TIMEOUT 60 LABELS "Sim")

# Added in our engine implementation: where an engineer stands to build its queued buildings (sim_FixBuildFromReach).
add_executable(scfa_build_reach_tests EXCLUDE_FROM_ALL sim/BuildReachTests.cpp)
target_link_libraries(scfa_build_reach_tests PRIVATE scfa_engine gtest_main)
set_target_properties(scfa_build_reach_tests PROPERTIES FOLDER "Tests/Sim")
add_test(NAME build_reach COMMAND scfa_build_reach_tests)
set_tests_properties(build_reach PROPERTIES TIMEOUT 60 LABELS "Sim")

# Added in our engine implementation: the checksum warning headless reads back is the one the sim writes (issue #864).
add_executable(scfa_sim_checksum_message_tests EXCLUDE_FROM_ALL sim/SimChecksumMessageTests.cpp)
target_link_libraries(scfa_sim_checksum_message_tests PRIVATE gtest_main)
target_include_directories(scfa_sim_checksum_message_tests PRIVATE "${PROJECT_SOURCE_DIR}/src")
set_target_properties(scfa_sim_checksum_message_tests PROPERTIES FOLDER "Tests/Sim")
add_test(NAME sim_checksum_message COMMAND scfa_sim_checksum_message_tests)
set_tests_properties(sim_checksum_message PROPERTIES TIMEOUT 60 LABELS "Sim")

# Added in our engine implementation: the load records of headless --load-trace (issue #779).
add_executable(scfa_sim_load_trace_tests EXCLUDE_FROM_ALL sim/SimLoadTraceTests.cpp)
target_link_libraries(scfa_sim_load_trace_tests PRIVATE scfa_engine gtest_main)
set_target_properties(scfa_sim_load_trace_tests PROPERTIES FOLDER "Tests/Sim")
add_test(NAME sim_load_trace COMMAND scfa_sim_load_trace_tests)
set_tests_properties(sim_load_trace PROPERTIES LABELS "Sim")

# Added in our engine implementation: the sim-speed probe's curve text and when it is measured again (issue #779).
add_executable(scfa_sim_probe_curve_tests EXCLUDE_FROM_ALL sim/SimProbeCurveTests.cpp sim/SimProbeMeasureTests.cpp sim/SimProbePumpTests.cpp ${CMAKE_SOURCE_DIR}/src/headless/SimProbeCurve.cpp ${CMAKE_SOURCE_DIR}/src/headless/SimProbeMeasure.cpp)
target_link_libraries(scfa_sim_probe_curve_tests PRIVATE scfa_engine gtest_main)
set_target_properties(scfa_sim_probe_curve_tests PROPERTIES FOLDER "Tests/Sim")
add_test(NAME sim_probe_curve COMMAND scfa_sim_probe_curve_tests)
set_tests_properties(sim_probe_curve PROPERTIES LABELS "Sim")

# Added in our engine implementation: headless plays a replay only with the mod versions it was recorded with.
add_executable(scfa_replay_mod_check_tests EXCLUDE_FROM_ALL sim/ReplayModCheckTests.cpp ${CMAKE_SOURCE_DIR}/src/headless/ReplayModCheck.cpp)
target_link_libraries(scfa_replay_mod_check_tests PRIVATE scfa_engine gtest_main)
set_target_properties(scfa_replay_mod_check_tests PROPERTIES FOLDER "Tests/Sim")
add_test(NAME replay_mod_check COMMAND scfa_replay_mod_check_tests)
set_tests_properties(replay_mod_check PROPERTIES LABELS "Sim")

# Added in our engine implementation: a packed keyframe is there only when it is whole and within its limits.
add_executable(scfa_keyframe_file_tests EXCLUDE_FROM_ALL sim/KeyframeFileTests.cpp
  "${PROJECT_SOURCE_DIR}/src/headless/KeyframeFile.cpp" "${PROJECT_SOURCE_DIR}/src/moho/sim/SimKeyframeHeader.cpp")
# Without the engine, so that Windows runs it for each pull request (.github/workflows/windows-commands.yml).
target_include_directories(scfa_keyframe_file_tests PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_compile_definitions(scfa_keyframe_file_tests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX _CRT_SECURE_NO_WARNINGS)
target_link_libraries(scfa_keyframe_file_tests PRIVATE scfa_codegen scfa_zstd gtest_main)
set_target_properties(scfa_keyframe_file_tests PROPERTIES FOLDER "Tests/Sim")
add_test(NAME keyframe_file COMMAND scfa_keyframe_file_tests)
set_tests_properties(keyframe_file PROPERTIES LABELS "Sim")

# Added in our engine implementation: the lobby's sim-speed prediction against tools/simspeed/lobby.py (issue #779).
add_executable(scfa_sim_speed_predict_tests EXCLUDE_FROM_ALL sim/SimSpeedPredictTests.cpp sim/SimSpeedReportTests.cpp ${CMAKE_SOURCE_DIR}/src/headless/SimSpeedPredict.cpp ${CMAKE_SOURCE_DIR}/src/headless/SimSpeedReport.cpp ${CMAKE_SOURCE_DIR}/src/headless/SimProbeCurve.cpp)
target_link_libraries(scfa_sim_speed_predict_tests PRIVATE scfa_engine gtest_main)
set_target_properties(scfa_sim_speed_predict_tests PROPERTIES FOLDER "Tests/Sim")
add_test(NAME sim_speed_predict COMMAND scfa_sim_speed_predict_tests)
set_tests_properties(sim_speed_predict PROPERTIES LABELS "Sim")

# Added in our engine implementation: queue reorder plans (doing a queued order first, dropping an
# order on another).
add_executable(scfa_queue_reorder_tests EXCLUDE_FROM_ALL sim/QueueReorderPlanTests.cpp ${CMAKE_SOURCE_DIR}/src/moho/ui/QueueReorderPlan.cpp)
target_include_directories(scfa_queue_reorder_tests PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(scfa_queue_reorder_tests PRIVATE gtest_main)
set_target_properties(scfa_queue_reorder_tests PROPERTIES FOLDER "Tests/Sim")
add_test(NAME queue_reorder COMMAND scfa_queue_reorder_tests)
set_tests_properties(queue_reorder PROPERTIES LABELS "Sim")

# Added in our engine implementation: an attack-move of factories alone is their rally point, any other script order
# goes to every unit.
add_executable(scfa_script_order_route_tests EXCLUDE_FROM_ALL sim/ScriptOrderRouteTests.cpp)
target_include_directories(scfa_script_order_route_tests PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(scfa_script_order_route_tests PRIVATE gtest_main)
set_target_properties(scfa_script_order_route_tests PROPERTIES FOLDER "Tests/Sim")
add_test(NAME script_order_route COMMAND scfa_script_order_route_tests)
set_tests_properties(script_order_route PROPERTIES LABELS "Sim")

# Added in our engine implementation: water bodies filled over a height field
# (.plans/water-levels/PLAN.md).
add_executable(scfa_water_bodies_tests EXCLUDE_FROM_ALL sim/WaterBodiesTests.cpp ${CMAKE_SOURCE_DIR}/src/moho/sim/WaterBodies.cpp ${CMAKE_SOURCE_DIR}/src/moho/sim/WaterRivers.cpp)
target_include_directories(scfa_water_bodies_tests PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(scfa_water_bodies_tests PRIVATE gtest_main)
set_target_properties(scfa_water_bodies_tests PROPERTIES FOLDER "Tests/Sim")
add_test(NAME water_bodies COMMAND scfa_water_bodies_tests)
set_tests_properties(water_bodies PROPERTIES LABELS "Sim")

# Added in our engine implementation: the derivation of a river's level field, flow and falls
# (docs/modding/RIVERS.md).
add_executable(scfa_water_rivers_tests EXCLUDE_FROM_ALL sim/WaterRiversTests.cpp ${CMAKE_SOURCE_DIR}/src/moho/sim/WaterBodies.cpp ${CMAKE_SOURCE_DIR}/src/moho/sim/WaterRivers.cpp)
target_include_directories(scfa_water_rivers_tests PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(scfa_water_rivers_tests PRIVATE gtest_main)
set_target_properties(scfa_water_rivers_tests PROPERTIES FOLDER "Tests/Sim")
add_test(NAME water_rivers COMMAND scfa_water_rivers_tests)
set_tests_properties(water_rivers PROPERTIES LABELS "Sim")

# Added in our engine implementation: the map's water queries with water bodies.
add_executable(scfa_water_bodies_map_tests EXCLUDE_FROM_ALL sim/WaterBodiesMapTests.cpp)
target_link_libraries(scfa_water_bodies_map_tests PRIVATE scfa_engine gtest_main)
set_target_properties(scfa_water_bodies_map_tests PROPERTIES FOLDER "Tests/Sim")
add_test(NAME water_bodies_map COMMAND scfa_water_bodies_map_tests)
set_tests_properties(water_bodies_map PROPERTIES TIMEOUT 120 LABELS "Sim")

# Added in our engine implementation: path cluster builds whose boundary contacts outgrow the node list's inline
# storage.
add_executable(scfa_cluster_build_tests EXCLUDE_FROM_ALL sim/ClusterBuildTests.cpp)
target_link_libraries(scfa_cluster_build_tests PRIVATE scfa_engine gtest_main)
set_target_properties(scfa_cluster_build_tests PROPERTIES FOLDER "Tests/Sim")
add_test(NAME cluster_build COMMAND scfa_cluster_build_tests)
set_tests_properties(cluster_build PROPERTIES TIMEOUT 30 LABELS "Sim")

# Added in our engine implementation: a path search without the cluster edges that can't change it
# (sim_PathSkipReached).
add_executable(scfa_path_reached_nodes_tests EXCLUDE_FROM_ALL sim/PathReachedNodesTests.cpp)
target_link_libraries(scfa_path_reached_nodes_tests PRIVATE scfa_engine gtest_main)
set_target_properties(scfa_path_reached_nodes_tests PROPERTIES FOLDER "Tests/Sim")
add_test(NAME path_reached_nodes COMMAND scfa_path_reached_nodes_tests)
set_tests_properties(path_reached_nodes PROPERTIES TIMEOUT 300 LABELS "Sim")

# Added in our engine implementation: intel grid writes held on worker threads and made later, grouped by grid.
add_executable(scfa_intel_grid_deferred_tests EXCLUDE_FROM_ALL sim/IntelGridDeferredTests.cpp)
target_link_libraries(scfa_intel_grid_deferred_tests PRIVATE scfa_engine gtest_main)
set_target_properties(scfa_intel_grid_deferred_tests PROPERTIES FOLDER "Tests/Sim")
add_test(NAME intel_grid_deferred COMMAND scfa_intel_grid_deferred_tests)
set_tests_properties(intel_grid_deferred PROPERTIES TIMEOUT 60 LABELS "Sim")

# Same-walk retries for attached entities, sleeping tasks, and what wakes an idle steering (sim_SteeringSleep).
add_executable(scfa_task_stage_tests EXCLUDE_FROM_ALL sim/SteeringSleepTests.cpp sim/TaskStageTests.cpp)
target_link_libraries(scfa_task_stage_tests PRIVATE scfa_engine gtest_main)
set_target_properties(scfa_task_stage_tests PROPERTIES FOLDER "Tests/Sim")
add_test(NAME task_stage COMMAND scfa_task_stage_tests)
set_tests_properties(task_stage PROPERTIES TIMEOUT 30 LABELS "Sim")

# A scenario whose map didn't load is loaded again on the next request; what a session's end leaves behind: nothing.
add_executable(scfa_wld_session_loader_tests EXCLUDE_FROM_ALL sim/WldSessionLoaderTests.cpp
  sim/MapFileLimitsTests.cpp sim/SimDriverStateTests.cpp sim/WldSessionEndTests.cpp)
target_link_libraries(scfa_wld_session_loader_tests PRIVATE scfa_engine gtest_main)
set_target_properties(scfa_wld_session_loader_tests PROPERTIES FOLDER "Tests/Sim")
add_test(NAME wld_session_loader COMMAND scfa_wld_session_loader_tests)
set_tests_properties(wld_session_loader PROPERTIES TIMEOUT 30 LABELS "Sim")

# Lua coroutine tests (coroutine.create / resume / yield / status / wrap).
add_executable(scfa_coroutine_tests EXCLUDE_FROM_ALL lua/CoroutineTests.cpp)
target_link_libraries(scfa_coroutine_tests PRIVATE scfa_engine gtest_main)
set_target_properties(scfa_coroutine_tests PROPERTIES FOLDER "Tests/Existing")
add_test(NAME lua_coroutine COMMAND scfa_coroutine_tests)
set_tests_properties(lua_coroutine PROPERTIES LABELS "Existing")

# Added in our engine implementation: the MSDF font cook (issue #306), with FreeType and msdfgen
# linked statically.
add_executable(scfa_msdf_cook_tests EXCLUDE_FROM_ALL font/MsdfFontCookTests.cpp ${CMAKE_SOURCE_DIR}/src/moho/render/font/MsdfFontCook.cpp)
target_include_directories(scfa_msdf_cook_tests PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(scfa_msdf_cook_tests PRIVATE scfa_freetype scfa_msdfgen scfa_zstd gtest)
set_target_properties(scfa_msdf_cook_tests PROPERTIES FOLDER "Tests/Existing")
add_test(NAME msdf_font_cook COMMAND scfa_msdf_cook_tests)
set_tests_properties(msdf_font_cook PROPERTIES LABELS "Existing")

# Added in our engine implementation: fuzzes what a mod's font goes through (issue #305).
# SCFA_FONTFUZZ_SANITIZE adds AddressSanitizer to it and to the two font libraries, so build it in
# a folder of its own.
option(SCFA_FONTFUZZ_SANITIZE "Build scfa_fontfuzz and the font libraries with AddressSanitizer" OFF)
add_executable(scfa_fontfuzz EXCLUDE_FROM_ALL ${CMAKE_SOURCE_DIR}/tools/fontfuzz/FontFuzz.cpp
  ${CMAKE_SOURCE_DIR}/src/moho/render/font/MsdfFontCheck.cpp
  ${CMAKE_SOURCE_DIR}/src/moho/render/font/MsdfFontCook.cpp)
target_include_directories(scfa_fontfuzz PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(scfa_fontfuzz PRIVATE scfa_freetype scfa_msdfgen scfa_zstd)
if(SCFA_FONTFUZZ_SANITIZE)
  foreach(_target scfa_fontfuzz scfa_freetype scfa_msdfgen)
    target_compile_options(${_target} PRIVATE -fsanitize=address -fno-omit-frame-pointer -g)
  endforeach()
  target_link_options(scfa_fontfuzz PRIVATE -fsanitize=address)
endif()

# Added in our engine implementation: the checks and limits on a mod's font (issue #305). Without a folder it
# reads Windows' Arial.
if(WIN32)
  add_executable(scfa_msdf_safety_tests EXCLUDE_FROM_ALL font/MsdfFontSafetyTests.cpp
    ${CMAKE_SOURCE_DIR}/src/moho/render/font/MsdfFontCheck.cpp
    ${CMAKE_SOURCE_DIR}/src/moho/render/font/MsdfFontCook.cpp)
  target_include_directories(scfa_msdf_safety_tests PRIVATE ${CMAKE_SOURCE_DIR}/src)
  target_link_libraries(scfa_msdf_safety_tests PRIVATE scfa_freetype scfa_msdfgen scfa_zstd gtest)
  set_target_properties(scfa_msdf_safety_tests PROPERTIES FOLDER "Tests/Existing")
  add_test(NAME msdf_font_safety COMMAND scfa_msdf_safety_tests)
  set_tests_properties(msdf_font_safety PROPERTIES LABELS "Existing")
endif()

# Group all existing test executables into a custom target.
set(_scfa_existing_test_targets
  scfa_net_tests
  scfa_peer_transport_tests
  scfa_fast_retransmit_tests
  scfa_game_channel_tests
  scfa_netlink_tests
  scfa_profiler_tests
  scfa_effect_scan_tests
  scfa_image_codec_tests
  scfa_texture_quality_tests
  scfa_sim_math_tests
  scfa_math_types_tests
  scfa_replay_scan_tests
  scfa_prefs_thread_tests
  scfa_zip_offset_tests
  scfa_recon_scroll_packet_tests
  scfa_coroutine_tests
  scfa_msdf_cook_tests
  scfa_tread_rotation_tests
)
if(TARGET scfa_netchannel_tests)
  list(APPEND _scfa_existing_test_targets scfa_netchannel_tests)
endif()
if(TARGET scfa_gamelink_tests)
  list(APPEND _scfa_existing_test_targets scfa_gamelink_tests)
endif()
if(TARGET scfa_remote_tests)
  list(APPEND _scfa_existing_test_targets scfa_remote_tests)
endif()
if(TARGET scfa_msdf_safety_tests)
  list(APPEND _scfa_existing_test_targets scfa_msdf_safety_tests)
endif()
add_custom_target(existing_tests DEPENDS ${_scfa_existing_test_targets})
set_target_properties(existing_tests PROPERTIES FOLDER "Tests/Existing")

add_subdirectory(vulkan)

# Water effect source patches (src/moho/terrain/water/WaterEffectPatch, WaterReflectionPatch): pure C++, compiled on its own. SCFA_STOCK_FX_DIR (the folder with FAF's
# stock water2.fx) switches on the checks against the real shader.
#
#   cmake --build --preset clang-x64-release --target scfa_water_tests
add_executable(scfa_water_tests EXCLUDE_FROM_ALL water/WaterEffectPatchTests.cpp
               ${CMAKE_SOURCE_DIR}/src/moho/terrain/water/WaterEffectPatch.cpp
               ${CMAKE_SOURCE_DIR}/src/moho/terrain/water/WaterReflectionPatch.cpp)
target_include_directories(scfa_water_tests PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_compile_definitions(scfa_water_tests PRIVATE SCFA_WATER_HD_FX="${CMAKE_SOURCE_DIR}/data/scfa/effects/water_hd.fx")
target_compile_features(scfa_water_tests PRIVATE cxx_std_20)
target_link_libraries(scfa_water_tests PRIVATE gtest_main)

add_test(NAME water_effect_patch COMMAND scfa_water_tests)

# Rivers, render side (src/moho/terrain/water/RiverFlow.h, RiverFlowPatch.cpp; docs/modding/RIVERS.md): the speed, the white water, the flow texture's texels, the two
# phases of the scrolled normals and the water2.fx patch. Pure C++. SCFA_STOCK_FX_DIR (the folder with FAF's stock water2.fx) switches on the checks against the real shader.
#
#   cmake --build --preset clang-x64-release --target scfa_river_flow_tests
add_executable(scfa_river_flow_tests EXCLUDE_FROM_ALL water/RiverFlowTests.cpp
               ${CMAKE_SOURCE_DIR}/src/moho/terrain/water/RiverFlowPatch.cpp)
target_include_directories(scfa_river_flow_tests PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_compile_features(scfa_river_flow_tests PRIVATE cxx_std_20)
target_compile_definitions(scfa_river_flow_tests PRIVATE SCFA_WATER_HD_FX="${CMAKE_SOURCE_DIR}/data/scfa/effects/water_hd.fx")
target_link_libraries(scfa_river_flow_tests PRIVATE gtest_main)
set_target_properties(scfa_river_flow_tests PROPERTIES FOLDER "Tests/Render")
add_test(NAME river_flow COMMAND scfa_river_flow_tests)
set_tests_properties(river_flow PROPERTIES LABELS "Render")

# Banks of the water bodies (src/moho/terrain/water/WaterBanks.h, WaterBankGrowth.cpp, WaterBankPatch.cpp; docs/graphics/WATER_SIMULATION.md, "Banks"): the growth of a river's water over the
# pits beside it and the water2.fx patch of the cut-out mask. Pure C++. SCFA_STOCK_FX_DIR (the folder with FAF's stock water2.fx) switches on the checks against the real shader.
#
#   cmake --build --preset clang-x64-release --target scfa_water_bank_tests
add_executable(scfa_water_bank_tests EXCLUDE_FROM_ALL water/WaterBankTests.cpp
               ${CMAKE_SOURCE_DIR}/src/moho/terrain/water/WaterBankGrowth.cpp
               ${CMAKE_SOURCE_DIR}/src/moho/terrain/water/WaterBankPatch.cpp
               ${CMAKE_SOURCE_DIR}/src/moho/terrain/water/RiverFlowPatch.cpp)
target_include_directories(scfa_water_bank_tests PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_compile_features(scfa_water_bank_tests PRIVATE cxx_std_20)
target_compile_definitions(scfa_water_bank_tests PRIVATE SCFA_WATER_HD_FX="${CMAKE_SOURCE_DIR}/data/scfa/effects/water_hd.fx")
target_link_libraries(scfa_water_bank_tests PRIVATE gtest_main)
set_target_properties(scfa_water_bank_tests PROPERTIES FOLDER "Tests/Render")
add_test(NAME water_banks COMMAND scfa_water_bank_tests)
set_tests_properties(water_banks PROPERTIES LABELS "Render")

# The wave simulation's patch of the detailed water (PatchWaterDetail, WaterSimulation.cpp) on the shipped water_hd.fx:
# the relief's share of the bend (issue #658) and the ocean patch after it. The engine's objects; the Linux client's in
# cmake/ScfaPosixClient.cmake, so CI's Linux job runs it.
#
#   cmake --build --preset clang-x64-release --target scfa_water_detail_patch_tests
add_executable(scfa_water_detail_patch_tests EXCLUDE_FROM_ALL water/WaterDetailPatchTests.cpp)
target_compile_definitions(scfa_water_detail_patch_tests PRIVATE SCFA_WATER_HD_FX="${CMAKE_SOURCE_DIR}/data/scfa/effects/water_hd.fx")
target_link_libraries(scfa_water_detail_patch_tests PRIVATE scfa_engine gtest_main)
set_target_properties(scfa_water_detail_patch_tests PROPERTIES FOLDER "Tests/Render")
add_test(NAME water_detail_patch COMMAND scfa_water_detail_patch_tests)
set_tests_properties(water_detail_patch PROPERTIES LABELS "Render")

# Dynamic light pool (src/moho/render/lights): pure C++, compiled on its own, no engine objects.
#
#   cmake --build --preset clang-x64-release --target scfa_light_tests
add_executable(scfa_light_tests EXCLUDE_FROM_ALL lights/LightCollectorTests.cpp lights/LightGridTests.cpp lights/LightEffectPatchTests.cpp lights/LightTextureTests.cpp lights/LightMeshEmissionTests.cpp lights/LightWaterLevelTests.cpp
               ${CMAKE_SOURCE_DIR}/src/moho/render/lights/LightCollector.cpp
               ${CMAKE_SOURCE_DIR}/src/moho/render/lights/LightGrid.cpp
               ${CMAKE_SOURCE_DIR}/src/moho/render/lights/LightEffectPatch.cpp
               ${CMAKE_SOURCE_DIR}/src/moho/render/lights/WreckGlowPatch.cpp
               ${CMAKE_SOURCE_DIR}/src/moho/render/lights/LightTexture.cpp
               ${CMAKE_SOURCE_DIR}/src/moho/render/lights/LightMeshEmission.cpp
               ${CMAKE_SOURCE_DIR}/src/moho/terrain/water/WaterEffectPatch.cpp)
target_include_directories(scfa_light_tests PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_compile_features(scfa_light_tests PRIVATE cxx_std_20)

add_test(NAME dynamic_lights COMMAND scfa_light_tests)

# Shadow filter effect patch (src/moho/render/shadow): pure text in, text out. With SCFA_STOCK_FX_DIR set it patches FAF's stock effects.
#
#   cmake --build --preset clang-x64-release --target scfa_shadow_tests
add_executable(scfa_shadow_tests EXCLUDE_FROM_ALL shadow/ShadowEffectPatchTests.cpp
               ${CMAKE_SOURCE_DIR}/src/moho/render/shadow/ShadowEffectPatch.cpp
               ${CMAKE_SOURCE_DIR}/src/moho/render/lights/LightEffectPatch.cpp)
target_include_directories(scfa_shadow_tests PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_compile_features(scfa_shadow_tests PRIVATE cxx_std_20)

add_test(NAME shadow_filter_patch COMMAND scfa_shadow_tests)

# Modern lighting effect patch (src/moho/render/lighting): pure text in, text out. With SCFA_STOCK_FX_DIR set it patches FAF's
# stock effects and checks that the shadow filter, water level and dynamic light patches still apply after it.
#
#   cmake --build --preset clang-x64-release --target scfa_modern_lighting_tests
add_executable(scfa_modern_lighting_tests EXCLUDE_FROM_ALL lighting/ModernLightingPatchTests.cpp lighting/SkyIrradianceTests.cpp
               ${CMAKE_SOURCE_DIR}/src/moho/render/lighting/ModernLightingPatch.cpp
               ${CMAKE_SOURCE_DIR}/src/moho/render/lighting/SkyIrradiance.cpp
               ${CMAKE_SOURCE_DIR}/src/moho/render/lights/LightTexture.cpp
               ${CMAKE_SOURCE_DIR}/src/moho/render/shadow/ShadowEffectPatch.cpp
               ${CMAKE_SOURCE_DIR}/src/moho/render/lights/LightEffectPatch.cpp
               ${CMAKE_SOURCE_DIR}/src/moho/terrain/water/TerrainWaterLevelPatch.cpp
               ${CMAKE_SOURCE_DIR}/src/moho/terrain/water/WaterEffectPatch.cpp)
target_include_directories(scfa_modern_lighting_tests PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_compile_features(scfa_modern_lighting_tests PRIVATE cxx_std_20)
target_link_libraries(scfa_modern_lighting_tests PRIVATE gtest_main)

add_test(NAME modern_lighting_patch COMMAND scfa_modern_lighting_tests)

# The map environment's arithmetic (src/moho/render/environment/EnvironmentModel, docs/modding/MAP_ENVIRONMENT.md):
# the hour from game time, the light at an hour, weather programmes, fog at dawn, exposure at night. Pure C++.
#
#   cmake --build --preset clang-x64-release --target scfa_environment_tests
add_executable(scfa_environment_tests EXCLUDE_FROM_ALL environment/EnvironmentModelTests.cpp
               ${CMAKE_SOURCE_DIR}/src/moho/render/environment/EnvironmentModel.cpp
               ${CMAKE_SOURCE_DIR}/src/moho/render/environment/EnvironmentSpec.cpp)
target_include_directories(scfa_environment_tests PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_compile_features(scfa_environment_tests PRIVATE cxx_std_20)
target_link_libraries(scfa_environment_tests PRIVATE gtest_main)

add_test(NAME environment_model COMMAND scfa_environment_tests)

# Native layout of the declarative interface layer (src/moho/ui/UiLayoutSolver, ui_NativeLayout): pure C++.
#
#   cmake --build --preset clang-x64-release --target scfa_ui_layout_tests
add_executable(scfa_ui_layout_tests EXCLUDE_FROM_ALL ui/UiLayoutSolverTests.cpp
               ${CMAKE_SOURCE_DIR}/src/moho/ui/UiLayoutSolver.cpp)
target_include_directories(scfa_ui_layout_tests PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_compile_features(scfa_ui_layout_tests PRIVATE cxx_std_20)
target_link_libraries(scfa_ui_layout_tests PRIVATE gtest_main)

add_test(NAME ui_layout_solver COMMAND scfa_ui_layout_tests)

# Decal early-out patch of terrain.fx (src/moho/terrain/TerrainDecalPatch, ren_DecalEarlyOut): pure text in, text out. With
# SCFA_STOCK_FX_DIR set it patches FAF's stock terrain.fx and checks that the patches after it in the chain still apply.
#
#   cmake --build --preset clang-x64-release --target scfa_terrain_decal_tests
add_executable(scfa_terrain_decal_tests EXCLUDE_FROM_ALL terrain/TerrainDecalPatchTests.cpp
               ${CMAKE_SOURCE_DIR}/src/moho/terrain/TerrainDecalPatch.cpp
               ${CMAKE_SOURCE_DIR}/src/moho/render/lighting/ModernLightingPatch.cpp
               ${CMAKE_SOURCE_DIR}/src/moho/render/lights/LightTexture.cpp
               ${CMAKE_SOURCE_DIR}/src/moho/render/shadow/ShadowEffectPatch.cpp
               ${CMAKE_SOURCE_DIR}/src/moho/render/lights/LightEffectPatch.cpp
               ${CMAKE_SOURCE_DIR}/src/moho/terrain/water/TerrainWaterLevelPatch.cpp
               ${CMAKE_SOURCE_DIR}/src/moho/terrain/water/WaterEffectPatch.cpp)
target_include_directories(scfa_terrain_decal_tests PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_compile_features(scfa_terrain_decal_tests PRIVATE cxx_std_20)
target_link_libraries(scfa_terrain_decal_tests PRIVATE gtest_main)

add_test(NAME terrain_decal_patch COMMAND scfa_terrain_decal_tests)

# Patch of terrain.fx that reads only the ground's layers that show (src/moho/terrain/TerrainStrataPatch,
# ren_TerrainStrataSkip): pure text in, text out. With SCFA_STOCK_FX_DIR set it patches FAF's stock terrain.fx and checks
# that the patches after it in the chain still apply.
#
#   cmake --build --preset clang-x64-release --target scfa_terrain_strata_tests
add_executable(scfa_terrain_strata_tests EXCLUDE_FROM_ALL terrain/TerrainStrataPatchTests.cpp
               ${CMAKE_SOURCE_DIR}/src/moho/terrain/TerrainStrataPatch.cpp
               ${CMAKE_SOURCE_DIR}/src/moho/terrain/TerrainDecalPatch.cpp
               ${CMAKE_SOURCE_DIR}/src/moho/render/lighting/ModernLightingPatch.cpp
               ${CMAKE_SOURCE_DIR}/src/moho/render/lights/LightTexture.cpp
               ${CMAKE_SOURCE_DIR}/src/moho/render/shadow/ShadowEffectPatch.cpp
               ${CMAKE_SOURCE_DIR}/src/moho/render/lights/LightEffectPatch.cpp
               ${CMAKE_SOURCE_DIR}/src/moho/terrain/water/TerrainWaterLevelPatch.cpp
               ${CMAKE_SOURCE_DIR}/src/moho/terrain/water/WaterEffectPatch.cpp)
target_include_directories(scfa_terrain_strata_tests PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_compile_features(scfa_terrain_strata_tests PRIVATE cxx_std_20)
target_link_libraries(scfa_terrain_strata_tests PRIVATE gtest_main)

add_test(NAME terrain_strata_patch COMMAND scfa_terrain_strata_tests)

# Ambient occlusion (src/scfa/gal/backends/common/AmbientOcclusion.h): the arithmetic, and the shaders run on a software Direct3D 11 device (WARP).
#
#   cmake --build --preset clang-x64-release --target scfa_ao_tests
if(WIN32)
  add_executable(scfa_ao_tests EXCLUDE_FROM_ALL ao/AmbientOcclusionTests.cpp)
  target_include_directories(scfa_ao_tests PRIVATE ${CMAKE_SOURCE_DIR}/src)
  target_compile_features(scfa_ao_tests PRIVATE cxx_std_20)
  target_link_libraries(scfa_ao_tests PRIVATE d3d11 d3dcompiler)
  add_test(NAME ambient_occlusion COMMAND scfa_ao_tests)
endif()

# The terrain's water level map and the terrain.fx patch that computes the tint under water bodies per pixel
# (src/moho/terrain/water/WaterLevelTexel.h, TerrainWaterLevelPatch): pure C++. SCFA_STOCK_FX_DIR (the folder with FAF's stock terrain.fx)
# switches on the checks against the real shader.
#
#   cmake --build --preset clang-x64-release --target scfa_terrain_water_tests
add_executable(scfa_terrain_water_tests EXCLUDE_FROM_ALL water/TerrainWaterLevelTests.cpp
               ${CMAKE_SOURCE_DIR}/src/moho/terrain/water/TerrainWaterLevelPatch.cpp)
target_include_directories(scfa_terrain_water_tests PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_compile_features(scfa_terrain_water_tests PRIVATE cxx_std_20)
target_link_libraries(scfa_terrain_water_tests PRIVATE gtest_main)

add_test(NAME terrain_water_levels COMMAND scfa_terrain_water_tests)

# The body tracker of the wave simulation (src/moho/terrain/water/HullDisplacement.h): a still body is only kept.
#
#   cmake --build --preset clang-x64-release --target scfa_water_body_tracker_tests
add_executable(scfa_water_body_tracker_tests EXCLUDE_FROM_ALL water/WaterBodyTrackerTests.cpp)
target_include_directories(scfa_water_body_tracker_tests PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_compile_features(scfa_water_body_tracker_tests PRIVATE cxx_std_20)
target_link_libraries(scfa_water_body_tracker_tests PRIVATE gtest_main)

add_test(NAME water_body_tracker COMMAND scfa_water_body_tracker_tests)

# The simulation per water of a map with water bodies, the checks that need no GPU (src/moho/terrain/water/ShoreField.h, WaterDomains.h;
# the checks that run the compute shader are in the water lab, tools/watersimlab.py domains). Pure C++, no engine objects.
#
#   cmake --build --preset clang-x64-release --target scfa_water_domain_tests
add_executable(scfa_water_domain_tests EXCLUDE_FROM_ALL water/WaterDomainTests.cpp)
target_compile_features(scfa_water_domain_tests PRIVATE cxx_std_20)
target_link_libraries(scfa_water_domain_tests PRIVATE gtest_main)

add_test(NAME water_domains COMMAND scfa_water_domain_tests)
# Added in our engine implementation: the waterfalls and rapids of a river (src/moho/terrain/water/WaterfallPlan,
# docs/modding/RIVERS.md): the emitters a river gives, the curtain strips, rates, budget, frustum test, game clock.
# Pure C++, no engine objects.
#
#   cmake --build --preset clang-x64-release --target scfa_waterfall_tests
add_executable(scfa_waterfall_tests EXCLUDE_FROM_ALL water/WaterfallTests.cpp
               ${CMAKE_SOURCE_DIR}/src/moho/terrain/water/WaterfallPlan.cpp
               ${CMAKE_SOURCE_DIR}/src/moho/sim/WaterRivers.cpp)
target_include_directories(scfa_waterfall_tests PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_compile_features(scfa_waterfall_tests PRIVATE cxx_std_20)
target_link_libraries(scfa_waterfall_tests PRIVATE gtest_main)
set_target_properties(scfa_waterfall_tests PROPERTIES FOLDER "Tests/Water")
add_test(NAME water_waterfalls COMMAND scfa_waterfall_tests)


# Rendering-only bounded terrain splat output; no game data or renderer required.
add_executable(scfa_splat_budget_tests EXCLUDE_FROM_ALL terrain/splat_budget/SplatBudgetTests.cpp)
target_link_libraries(scfa_splat_budget_tests PRIVATE scfa_engine gtest_main)
set_target_properties(scfa_splat_budget_tests PROPERTIES FOLDER "Tests/Terrain")
add_test(NAME splat_budget COMMAND scfa_splat_budget_tests)
set_tests_properties(splat_budget PROPERTIES TIMEOUT 120 LABELS "Terrain")

# Regression for lua damage stack; no game data required.
add_executable(scfa_damage_callback_stack_tests EXCLUDE_FROM_ALL "lua/DamageCallbackStackTests.cpp")
target_link_libraries(scfa_damage_callback_stack_tests PRIVATE scfa_engine gtest_main)
set_target_properties(scfa_damage_callback_stack_tests PROPERTIES FOLDER "Tests/Sim")
add_test(NAME damage_callback_stack COMMAND scfa_damage_callback_stack_tests)
set_tests_properties(damage_callback_stack PROPERTIES LABELS "Sim")

# Regression for collision allocator; no game data required.
add_executable(scfa_occupation_manager_tests EXCLUDE_FROM_ALL "collision_allocator/OccupationManagerTests.cpp")
target_link_libraries(scfa_occupation_manager_tests PRIVATE scfa_engine gtest_main)
set_target_properties(scfa_occupation_manager_tests PROPERTIES FOLDER "Tests/Sim")
add_test(NAME occupation_manager COMMAND scfa_occupation_manager_tests)
set_tests_properties(occupation_manager PROPERTIES LABELS "Sim")

include(${CMAKE_SOURCE_DIR}/src/editor/graph/presets/EmbedGraphs.cmake)
scfa_embed_terrain_graphs(_scfa_terrain_graph_files)
# The map editor's terrain field library (src/editor/terrain, from FAF Studio): golden checksums at every thread count,
# the Generate ops, the interop ops. Engine independent.
add_executable(scfa_editor_field_tests EXCLUDE_FROM_ALL editor/FieldTests.cpp editor/FieldLandTests.cpp editor/FieldInteropTests.cpp editor/ErosionTests.cpp
  editor/MapTexturesTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/tools/EdMapTextures.cpp
  editor/FieldStackTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/tools/EdFieldStack.cpp
  editor/GroundKindTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/tools/EdGroundKind.cpp
  editor/MaskGenTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/tools/EdMaskGen.cpp
  editor/RecipeTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/tools/EdRecipes.cpp
  editor/RoundSixFieldTests.cpp
  editor/RoundSevenFieldTests.cpp
  editor/RoundEightFieldTests.cpp
  editor/RoundNineFieldTests.cpp
  editor/TextureSetsTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/tools/EdTexScale.cpp ${CMAKE_SOURCE_DIR}/src/editor/tools/EdTextureSets.cpp
  editor/SlopeRulesTests.cpp
  editor/ErosionSuiteTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/tools/EdErosionSuite.cpp
  editor/ScToolsTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/tools/EdScTools.cpp
  editor/TerrainChecksTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/tools/EdTerrainChecks.cpp
  editor/MapLayoutTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/tools/EdMapLayout.cpp
  editor/LayoutMarkersTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/tools/EdLayoutMarkers.cpp
  editor/AlphaGenTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/tools/EdAlphaGen.cpp
  editor/MissionTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/tools/EdMission.cpp
  editor/ModProjectTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/doc/EdModProject.cpp
  editor/EffectMergeTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/doc/EdEffectMerge.cpp ${CMAKE_SOURCE_DIR}/src/editor/doc/EdEmitter.cpp
  editor/UnitLabTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/tools/EdUnitLab.cpp
  editor/EditorModsTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/doc/EdEditorMods.cpp
  editor/UnitIconTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/tools/EdUnitIcon.cpp
  editor/RoundTwoFieldTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/tools/EdKeptPaths.cpp ${CMAKE_SOURCE_DIR}/src/editor/doc/EdJsonTree.cpp
  ${CMAKE_SOURCE_DIR}/src/editor/tools/EdSkeleton.cpp ${CMAKE_SOURCE_DIR}/src/editor/tools/EdDetailPass.cpp
  ${CMAKE_SOURCE_DIR}/src/editor/tools/EdMissionImport.cpp
  editor/SelectModesTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/tools/EdSelectModes.cpp
  editor/ViewMenuTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/ui/EdViewMenu.cpp
  editor/ScenarioInfoTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/doc/EdScenarioInfo.cpp
  editor/AssetCatalogTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/tools/EdAssetCatalog.cpp ${CMAKE_SOURCE_DIR}/src/editor/doc/EdEmitter.cpp
  editor/TerrainGraphTests.cpp ${_scfa_terrain_graph_files} ${CMAKE_SOURCE_DIR}/src/editor/graph/EdTerrainGraph.cpp ${CMAKE_SOURCE_DIR}/src/editor/graph/EdTerrainNodes.cpp
  ${CMAKE_SOURCE_DIR}/src/editor/graph/EdNodeGraph.cpp ${CMAKE_SOURCE_DIR}/src/editor/doc/EdJson.cpp
  ${CMAKE_SOURCE_DIR}/src/editor/terrain/EdErosion.cpp ${CMAKE_SOURCE_DIR}/src/editor/terrain/EdFieldEro2.cpp
  ${CMAKE_SOURCE_DIR}/src/editor/terrain/EdFieldCore.cpp ${CMAKE_SOURCE_DIR}/src/editor/terrain/EdFieldFilt.cpp ${CMAKE_SOURCE_DIR}/src/editor/terrain/EdFieldGen.cpp ${CMAKE_SOURCE_DIR}/src/editor/terrain/EdFieldLand.cpp ${CMAKE_SOURCE_DIR}/src/editor/terrain/EdFieldSc.cpp ${CMAKE_SOURCE_DIR}/src/editor/terrain/EdFieldPath.cpp ${CMAKE_SOURCE_DIR}/src/editor/terrain/EdFieldInterop.cpp)
target_include_directories(scfa_editor_field_tests PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_compile_definitions(scfa_editor_field_tests PRIVATE SCFA_FIELD_CASES="${CMAKE_CURRENT_SOURCE_DIR}/editor/data/field_cases.lua"
  SCFA_EROSION_CASES="${CMAKE_CURRENT_SOURCE_DIR}/editor/data/erosion_cases.lua"
  SCFA_TERRAIN_GRAPHS="${CMAKE_CURRENT_SOURCE_DIR}/editor/data/graphs")
target_compile_options(scfa_editor_field_tests PRIVATE /EHsc -Wno-unused-function)
target_link_libraries(scfa_editor_field_tests PRIVATE gtest_main)
set_target_properties(scfa_editor_field_tests PROPERTIES FOLDER "Tests/Editor")
add_test(NAME editor_field COMMAND scfa_editor_field_tests)

# The map editor height brush, symmetry check, height files and undo (src/editor/tools, src/editor/undo): exact symmetry,
# byte-exact undo, height images read back as written.
add_executable(scfa_editor_brush_tests EXCLUDE_FROM_ALL editor/HeightBrushTests.cpp editor/HeightHistoryTests.cpp editor/SymmetryCheckTests.cpp editor/HeightFileTests.cpp
  editor/NewMapTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/doc/EdNewMap.cpp
  editor/PreviewTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/doc/EdPreview.cpp
  editor/MaskBrushTests.cpp editor/MaskEncodingTests.cpp editor/MaskBrushOptionsTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/tools/EdMaskBrush.cpp
  editor/BrushLibraryTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/tools/EdBrushLibrary.cpp
  editor/SymmetryFollowTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/tools/EdSymmetryFollow.cpp
  editor/ArrangeTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/tools/EdArrange.cpp
  editor/FindReplaceTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/tools/EdFindReplace.cpp
  editor/ScatterTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/tools/EdScatter.cpp
  editor/ModalTransformTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/tools/EdModalTransform.cpp
  editor/LooksTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/doc/EdLooks.cpp
  editor/WaterMaskTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/tools/EdWaterMasks.cpp
  editor/InteropTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/tools/EdInterop.cpp
  editor/ShaderProfileTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/tools/EdShaderProfiles.cpp
  editor/LayerConvertTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/tools/EdLayerConvert.cpp
  editor/SymmetrizeTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/tools/EdSymmetrize.cpp ${CMAKE_SOURCE_DIR}/src/editor/terrain/EdFieldSc.cpp
  editor/SaveFileTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/doc/EdSaveFile.cpp
  editor/MarkerTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/tools/EdMarkers.cpp
  editor/CameraFrameTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/tools/EdCameraFrame.cpp
  editor/ResizeTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/tools/EdResize.cpp
  editor/TerrainPathTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/tools/EdTerrainPath.cpp
  editor/TextureFilesTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/tools/EdTextureFiles.cpp
  editor/ScmTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/tools/EdScm.cpp
  editor/DecalShapeTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/tools/EdDecalShape.cpp
  editor/UnitTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/doc/EdUnits.cpp
  editor/UnitFateTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/doc/EdUnitFate.cpp
  editor/GroupOptionsTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/doc/EdGroupOptions.cpp
  editor/LuaSyntaxTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/doc/EdLuaSyntax.cpp
  editor/ViewStateTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/doc/EdViewState.cpp
  editor/AdaptiveModelTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/doc/EdAdaptiveModel.cpp
  editor/CheckTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/tools/EdChecks.cpp
  editor/ShaderSlotTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/tools/EdShaderSlots.cpp
  editor/NodeGraphTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/graph/EdNodeGraph.cpp
  editor/EmitterTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/doc/EdEmitter.cpp
  editor/EffectGraphTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/graph/EdEffectGraph.cpp
  editor/TextureGraphTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/graph/EdTextureGraph.cpp
  editor/PathingTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/tools/EdPathing.cpp
  editor/PackageTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/doc/EdPackage.cpp
  editor/WaterPresetTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/doc/EdWaterPreset.cpp ${CMAKE_SOURCE_DIR}/src/editor/doc/EdJson.cpp
  editor/LightingTests.cpp editor/ColourTextTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/doc/EdLighting.cpp
  editor/MarkerPresetTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/doc/EdMarkerPreset.cpp
  editor/UnitPresetTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/doc/EdUnitPreset.cpp
  editor/LayerPresetTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/doc/EdLayerPreset.cpp
  editor/PropPaintTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/doc/EdPropPaint.cpp
  editor/SkyboxTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/doc/EdSkybox.cpp
  editor/WaveTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/tools/EdWaves.cpp
  editor/TerrainTypeTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/tools/EdTerrainTypes.cpp
  editor/ImageChunkTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/doc/EdImageChunks.cpp
  editor/ViewAidTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/tools/EdViewAids.cpp
  editor/ArmySlotTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/tools/EdArmySlots.cpp
  editor/AdaptiveTablesTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/doc/EdAdaptiveTables.cpp
  editor/RecentMapsTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/doc/EdRecentMaps.cpp
  editor/VaultTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/doc/EdVault.cpp
  editor/FafApiTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/doc/EdFafApi.cpp
  editor/CommandsTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/ui/EdCommands.cpp ${CMAKE_SOURCE_DIR}/src/editor/ui/EdWindowChrome.cpp
  editor/KeymapTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/ui/EdKeymap.cpp
  editor/RoundSixTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/doc/EdStrataThemes.cpp
  editor/RoundSevenTests.cpp
  editor/RoundEightTests.cpp
  editor/RoundNineTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/ui/EdPerf.cpp
  editor/WorkspacesTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/ui/EdWorkspaces.cpp
  editor/StatusTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/ui/EdStatus.cpp
  editor/SettingsTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/ui/EdSettings.cpp
  editor/TerrainExtrasTests.cpp
  editor/MeshImportTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/tools/EdMeshImport.cpp
  editor/RoundTwoAssetTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/doc/EdLuaTable.cpp ${CMAKE_SOURCE_DIR}/src/editor/doc/EdJsonTree.cpp
  ${CMAKE_SOURCE_DIR}/src/editor/tools/EdUnitWizard.cpp ${CMAKE_SOURCE_DIR}/src/editor/tools/EdScaAnim.cpp
  ${CMAKE_SOURCE_DIR}/src/editor/tools/EdMeshData.cpp ${CMAKE_SOURCE_DIR}/src/editor/tools/EdMeshScan.cpp
  editor/BuildersTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/tools/EdBuilders.cpp
  editor/ObjectsExtrasTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/tools/EdMapStats.cpp
  editor/EnvironmentExtrasTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/doc/EdLookMoods.cpp
  editor/ShellExtrasTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/doc/EdUserFiles.cpp ${CMAKE_SOURCE_DIR}/src/editor/ui/EdFramePacing.cpp ${CMAKE_SOURCE_DIR}/src/editor/ui/EdTipTally.cpp
  editor/HomeModelTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/ui/EdHomeModel.cpp
  editor/AutosaveTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/doc/EdAutosave.cpp
  editor/HistoryTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/ui/EdHistory.cpp
  editor/HelpTopicsTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/ui/EdHelpTopics.cpp
  editor/ProblemsTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/ui/EdProblems.cpp
  editor/CanvasFitTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/ui/EdCanvasFit.cpp
  editor/DdsSizeTests.cpp
  editor/LuaApiTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/doc/EdLuaApi.cpp
  editor/DebugRulesTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/EdDebugRules.cpp
  editor/UnitCatalogTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/ui/EdUnitCatalog.cpp
  editor/LayoutTests.cpp
  editor/WaterBodiesEditTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/doc/EdWaterBodies.cpp ${CMAKE_SOURCE_DIR}/src/editor/doc/EdLuaText.cpp
  ${CMAKE_SOURCE_DIR}/src/moho/sim/WaterBodies.cpp ${CMAKE_SOURCE_DIR}/src/moho/sim/WaterRivers.cpp
  ${CMAKE_SOURCE_DIR}/src/editor/tools/EdHeightBrush.cpp ${CMAKE_SOURCE_DIR}/src/editor/tools/EdSymmetryCheck.cpp
  ${CMAKE_SOURCE_DIR}/src/editor/terrain/EdErosion.cpp ${CMAKE_SOURCE_DIR}/src/editor/terrain/EdFieldCore.cpp
  ${CMAKE_SOURCE_DIR}/src/editor/tools/EdHeightFile.cpp
  ${CMAKE_SOURCE_DIR}/src/editor/undo/EdHeightHistory.cpp)
target_include_directories(scfa_editor_brush_tests PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_compile_definitions(scfa_editor_brush_tests PRIVATE SCFA_UNITWIZ_DATA="${CMAKE_SOURCE_DIR}/src/editor/tools/data/unitwizdata.lua"
  SCFA_THEMES_DATA="${CMAKE_SOURCE_DIR}/src/editor/tools/data/envlib_themes.lua")
# The terrain library (Water erode, Rain and Deposit) turns running out of memory into an op error.
target_compile_options(scfa_editor_brush_tests PRIVATE /EHsc)
# The zlib that the engine links, the same on both architectures (src/CMakeLists.txt).
target_link_libraries(scfa_editor_brush_tests PRIVATE gtest_main scfa_online ole32 windowscodecs scfa_zlib winhttp crypt32 shell32)
set_target_properties(scfa_editor_brush_tests PROPERTIES FOLDER "Tests/Editor")
add_test(NAME editor_height_brush COMMAND scfa_editor_brush_tests)
set_tests_properties(editor_height_brush PROPERTIES LABELS "Editor")

# The material editor's DDS files, read back by the engine's own decoder (so it links the engine).
add_executable(scfa_editor_bake_tests EXCLUDE_FROM_ALL editor/TextureBakeTests.cpp editor/SoundMuteTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/graph/EdTextureBake.cpp
  ${CMAKE_SOURCE_DIR}/src/editor/graph/EdTextureGraph.cpp ${CMAKE_SOURCE_DIR}/src/editor/graph/EdNodeGraph.cpp ${CMAKE_SOURCE_DIR}/src/editor/doc/EdJson.cpp
  editor/ThemeTests.cpp ${CMAKE_SOURCE_DIR}/src/editor/ui/EdTheme.cpp)
target_include_directories(scfa_editor_bake_tests PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(scfa_editor_bake_tests PRIVATE scfa_engine gtest_main)
set_target_properties(scfa_editor_bake_tests PROPERTIES FOLDER "Tests/Editor")
add_test(NAME editor_texture_bake COMMAND scfa_editor_bake_tests)
set_tests_properties(editor_texture_bake PROPERTIES LABELS "Editor")

# Added in our engine implementation: the cue AudioEngine::Play hands out, which outlives a rebuild of
# the XACT engine on a new sound output (src/moho/audio/RecoverableCue.h). Fake XACT cues and banks;
# no audio device.
add_executable(scfa_audio_tests EXCLUDE_FROM_ALL audio/AudioCueRecoveryTests.cpp audio/DistantSoundsTests.cpp
  audio/MissingVoicesTests.cpp audio/ScriptSoundReapTests.cpp)
target_include_directories(scfa_audio_tests PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(scfa_audio_tests PRIVATE scfa_engine gtest_main)
set_target_properties(scfa_audio_tests PROPERTIES FOLDER "Tests/Audio")
add_test(NAME audio_cue_recovery COMMAND scfa_audio_tests)
set_tests_properties(audio_cue_recovery PROPERTIES LABELS "Audio")

# A developer window takes its owner only when shown (src/platform/sdl/ToolWindow.cpp, issue #593). It
# makes real windows, so it skips where the window system can't start.
add_executable(scfa_shell_tool_window_tests EXCLUDE_FROM_ALL shell/ToolWindowOwnerTests.cpp)
target_link_libraries(scfa_shell_tool_window_tests PRIVATE scfa_engine gtest_main)
set_target_properties(scfa_shell_tool_window_tests PROPERTIES FOLDER "Tests/Shell")
add_test(NAME shell_tool_window_owner COMMAND scfa_shell_tool_window_tests)
set_tests_properties(shell_tool_window_owner PROPERTIES LABELS "Shell")

# The shell's mouse events from window-system events: wheel positions on the screen, as
# WM_MOUSEWHEEL's (src/platform/shell/mouse.h). Shell.cpp is a client file, in scfa_engine here;
# the Linux client links it into the client alone.
add_executable(scfa_shell_mouse_tests EXCLUDE_FROM_ALL shell/ShellMouseEventTests.cpp
  shell/ShellQuitTests.cpp)
target_link_libraries(scfa_shell_mouse_tests PRIVATE scfa_engine gtest_main)
set_target_properties(scfa_shell_mouse_tests PROPERTIES FOLDER "Tests/Shell")
add_test(NAME shell_mouse COMMAND scfa_shell_mouse_tests)
set_tests_properties(shell_mouse PROPERTIES LABELS "Shell")

# Which ways to close the game ask first (src/platform/shell/QuitRequest.h, issue #881): header-only, no window.
add_executable(scfa_quit_request_tests EXCLUDE_FROM_ALL shell/QuitRequestTests.cpp)
target_include_directories(scfa_quit_request_tests PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(scfa_quit_request_tests PRIVATE gtest_main)
set_target_properties(scfa_quit_request_tests PROPERTIES FOLDER "Tests/Shell")
add_test(NAME quit_request COMMAND scfa_quit_request_tests)
set_tests_properties(quit_request PROPERTIES LABELS "Shell")

# The core of the drawing code (src/scfa/view), without a graphics card or a window: the sizes of a frame. And which
# window sizes a profile may hold (src/moho/app/WindowSize.h).
add_executable(scfa_display_rule_tests EXCLUDE_FROM_ALL view/ScreenSpacesTests.cpp app/WindowSizeTests.cpp
  "${PROJECT_SOURCE_DIR}/src/scfa/view/ScreenSpaces.cpp")
target_include_directories(scfa_display_rule_tests PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(scfa_display_rule_tests PRIVATE gtest_main)
set_target_properties(scfa_display_rule_tests PROPERTIES FOLDER "Tests/Shell")
add_test(NAME display_rules COMMAND scfa_display_rule_tests)
set_tests_properties(display_rules PROPERTIES LABELS "Shell")

# Full screen, at a resolution of the picture's own and in a display mode of its own, with the game's real windows on a
# desktop of their own that is never shown and with a stand-in for the display: no test changes the monitor's mode.
# Windows only: the desktop and the calls it replaces are Windows'.
if(SCFA_PLATFORM_WINDOWS)
  add_executable(scfa_fullscreen_window_tests EXCLUDE_FROM_ALL shell/FullscreenWindowTests.cpp)
  target_link_libraries(scfa_fullscreen_window_tests PRIVATE scfa_engine gtest_main)
  set_target_properties(scfa_fullscreen_window_tests PROPERTIES FOLDER "Tests/Shell")
  add_test(NAME fullscreen_window COMMAND scfa_fullscreen_window_tests)
  set_tests_properties(fullscreen_window PROPERTIES LABELS "Shell")

  # The keyboard read once for many key checks (src/platform/windows/KeyboardRead.h) against real key presses. It skips
  # unless SCFA_KEYS_NEEDED is set: the keys go to whatever window is in front.
  add_executable(scfa_keyboard_read_tests EXCLUDE_FROM_ALL platform/KeyboardReadTests.cpp)
  target_include_directories(scfa_keyboard_read_tests PRIVATE "${PROJECT_SOURCE_DIR}/src")
  target_link_libraries(scfa_keyboard_read_tests PRIVATE gtest_main user32)
  set_target_properties(scfa_keyboard_read_tests PROPERTIES FOLDER "Tests/Shell")
  add_test(NAME keyboard_read COMMAND scfa_keyboard_read_tests)
  set_tests_properties(keyboard_read PROPERTIES LABELS "Shell")
endif()

# The mouse buttons each queued SDL event carries (src/platform/sdl/MouseButtonState.h): header-only, no window.
add_executable(scfa_mouse_button_state_tests EXCLUDE_FROM_ALL shell/MouseButtonStateTests.cpp)
target_include_directories(scfa_mouse_button_state_tests PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(scfa_mouse_button_state_tests PRIVATE SDL3::Headers gtest_main)
set_target_properties(scfa_mouse_button_state_tests PROPERTIES FOLDER "Tests/Shell")
add_test(NAME mouse_button_state COMMAND scfa_mouse_button_state_tests)
set_tests_properties(mouse_button_state PROPERTIES LABELS "Shell")

# The sizes nobody chose, the 3D picture's share of the window, and who may give the display another mode: header-only
# code, and the sources themselves. No window.
add_executable(scfa_display_tests EXCLUDE_FROM_ALL shell/DefaultSizeTests.cpp platform/DisplayModeRuleTests.cpp
  platform/DisplayModesTests.cpp)
target_include_directories(scfa_display_tests PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_compile_definitions(scfa_display_tests PRIVATE SCFA_TEST_SRC_DIR="${PROJECT_SOURCE_DIR}/src")
target_link_libraries(scfa_display_tests PRIVATE gtest_main)
set_target_properties(scfa_display_tests PROPERTIES FOLDER "Tests/Shell")
add_test(NAME display COMMAND scfa_display_tests)
set_tests_properties(display PROPERTIES LABELS "Shell")

add_executable(scfa_slab_tests EXCLUDE_FROM_ALL entity/FixedSlabPoolTests.cpp)
target_link_libraries(scfa_slab_tests PRIVATE scfa_engine gtest_main)
set_target_properties(scfa_slab_tests PROPERTIES FOLDER "Tests/Sim")
add_test(NAME slab_tests COMMAND scfa_slab_tests)
set_tests_properties(slab_tests PROPERTIES LABELS "Sim")

# Swap-chain decisions (src/scfa/gal/backends/dxgi/DxgiSwapChainPolicy.h): header-only, no device.
# Windows only: the header uses DXGI's own headers, which the Linux builds of scfa_tests don't have.
if(SCFA_PLATFORM_WINDOWS)
  add_executable(scfa_dxgi_tests EXCLUDE_FROM_ALL dxgi/SwapChainPolicyTests.cpp)
  target_include_directories(scfa_dxgi_tests PRIVATE ${CMAKE_SOURCE_DIR}/src)
  target_compile_features(scfa_dxgi_tests PRIVATE cxx_std_20)
  target_link_libraries(scfa_dxgi_tests PRIVATE gtest_main)
  set_target_properties(scfa_dxgi_tests PROPERTIES FOLDER "Tests/Existing")
  add_test(NAME dxgi_swap_chain_policy COMMAND scfa_dxgi_tests)
  set_tests_properties(dxgi_swap_chain_policy PROPERTIES LABELS "Existing")
endif()

# scfa_online (src/online, .plans/ingame-launcher WP1): JSON, URL encoding, the sealed token store, a WebSocket echo on
# 127.0.0.1, and FAF's sign-in against canned answers (no network). Linux and macOS build the same file in
# cmake/ScfaPosixClient.cmake.
if(SCFA_PLATFORM_WINDOWS)
  # With the launcher's paths as text (issue #522); Linux and macOS: scfa_win32_shim_tests.
  add_executable(scfa_online_tests EXCLUDE_FROM_ALL online/OnlineTests.cpp online/LauncherPathTextTests.cpp
    online/LauncherHandoffTests.cpp online/DiscordPresenceTests.cpp online/HostedGameTests.cpp online/UpdateRulesTests.cpp
    online/SimulatingProgramTests.cpp
    online/HostReachTests.cpp online/MapGeneratorTests.cpp ${CMAKE_SOURCE_DIR}/src/moho/app/MapGenerator.cpp
    online/FetchedFilesTests.cpp ${CMAKE_SOURCE_DIR}/src/moho/app/FetchedFiles.cpp
    online/KeptReplaysTests.cpp ${CMAKE_SOURCE_DIR}/src/moho/app/KeptReplays.cpp
    online/GameFilesUpdateTests.cpp online/ResumableDownloadTests.cpp online/SteamLinkTests.cpp
    online/PhoneShareTests.cpp online/QrCodeTests.cpp
    ${CMAKE_SOURCE_DIR}/src/moho/app/LauncherPaths.cpp ${CMAKE_SOURCE_DIR}/src/moho/app/SharedMods.cpp
    ${CMAKE_SOURCE_DIR}/src/moho/misc/GameFilesUpdate.cpp)
  target_compile_options(scfa_online_tests PRIVATE /EHsc)
  target_compile_definitions(scfa_online_tests PRIVATE _CRT_SECURE_NO_WARNINGS)
  target_link_libraries(scfa_online_tests PRIVATE scfa_online scfa_update scfa_mbedtls gtest_main scfa_zlib scfa_zstd)
  # The Steam client's library and overlay, as stand-ins the Steam status loads (issue #560, SteamLinkTests.cpp).
  add_library(scfa_fake_steamclient MODULE EXCLUDE_FROM_ALL online/FakeSteamClient.cpp)
  add_library(scfa_fake_steamoverlay MODULE EXCLUDE_FROM_ALL online/FakeSteamOverlay.cpp)
  foreach(_fake scfa_fake_steamclient scfa_fake_steamoverlay)
    target_include_directories(${_fake} PRIVATE "${CMAKE_SOURCE_DIR}/src")
    set_target_properties(${_fake} PROPERTIES FOLDER "Tests/Online")
  endforeach()
  add_dependencies(scfa_online_tests scfa_fake_steamclient scfa_fake_steamoverlay)
  target_compile_definitions(scfa_online_tests PRIVATE
    "SCFA_FAKE_STEAMCLIENT=\"$<TARGET_FILE:scfa_fake_steamclient>\""
    "SCFA_FAKE_STEAMOVERLAY=\"$<TARGET_FILE:scfa_fake_steamoverlay>\"")
  set_target_properties(scfa_online_tests PROPERTIES FOLDER "Tests/Online")
  include("${CMAKE_SOURCE_DIR}/cmake/ScfaTestParts.cmake")
  scfa_add_test_in_parts(online 4 scfa_online_tests) # most of its time is waiting
  set_tests_properties(online_1 online_2 online_3 online_4 PROPERTIES LABELS "Online")
  # scfa-re-setup and scfa_update (issue #648).
  add_subdirectory(setup)
endif()
# The rules of the launch commands and of the caches.
add_subdirectory(launch)
# The planner of `scfa check --plan`.
add_subdirectory(plan)

# The UI's own pictures (moho/ui/UiArt.cpp, the in-game launcher): icons from SVG elements, rounded boxes, the PNG
# bytes and the table the texture loader reads them from.
add_executable(scfa_ui_art_tests EXCLUDE_FROM_ALL ui/UiArtTests.cpp)
target_link_libraries(scfa_ui_art_tests PRIVATE scfa_engine gtest_main)
set_target_properties(scfa_ui_art_tests PROPERTIES FOLDER "Tests/UI")
add_test(NAME ui_art COMMAND scfa_ui_art_tests)
set_tests_properties(ui_art PROPERTIES LABELS "UI")

# The interface's vector shapes (moho/ui/UiShape.h): signed distances, layers and quads the GPU draws them from;
# its transitions' easing (moho/ui/UiTransition.h); when the busy spinner shows (moho/ui/UiBusy.h); which units show
# bars (moho/ui/UnitBars.h); the list of interface images prefetched while a game loads
# (moho/render/textures/UiTexturePrefetch.h); the range rings' grid (moho/render/RangeField.h); and
# the draw passes' kept blocks (moho/ui/UiKeptBlocks.h); and when a set of a layout value changes nothing
# (moho/ui/UiLazyVar.h).
add_executable(
  scfa_ui_shape_tests EXCLUDE_FROM_ALL ui/UiShapeTests.cpp ui/UiShapeLuaTests.cpp ui/UiTransitionTests.cpp
  ui/UiRgbaAtlasTests.cpp ui/UiVecPackTests.cpp ui/UiVecSvgTests.cpp ui/UiRasterCacheTests.cpp ui/UiBusyTests.cpp
  ui/UiTexturePrefetchTests.cpp ui/UnitBarsTests.cpp ui/RangeFieldTests.cpp
  ui/UiKeptBlocksTests.cpp
  ui/UiFrameListTests.cpp
  ui/UiQuietFramesTests.cpp
  ui/UiLazyVarTests.cpp
)
target_link_libraries(scfa_ui_shape_tests PRIVATE scfa_engine gtest_main)
set_target_properties(scfa_ui_shape_tests PROPERTIES FOLDER "Tests/UI")
add_test(NAME ui_shape COMMAND scfa_ui_shape_tests)
set_tests_properties(ui_shape PROPERTIES LABELS "UI")

# The cell under the cursor that the `Camera_Cursor_OCell` engine stat shows (moho/ui/CursorCell.h).
add_executable(scfa_ui_cursor_tests EXCLUDE_FROM_ALL ui/CursorCellTests.cpp)
target_link_libraries(scfa_ui_cursor_tests PRIVATE scfa_engine gtest_main)
set_target_properties(scfa_ui_cursor_tests PROPERTIES FOLDER "Tests/UI")
add_test(NAME ui_cursor COMMAND scfa_ui_cursor_tests)
set_tests_properties(ui_cursor PROPERTIES LABELS "UI")

# The window's mouse capture goes with the Maui event mapper that took it (moho/ui/CMauiEventMapper.cpp): a frame
# replaced while the mouse is captured no longer leaves the window holding every mouse event.
add_executable(scfa_ui_capture_tests EXCLUDE_FROM_ALL ui/MouseCaptureTests.cpp)
target_link_libraries(scfa_ui_capture_tests PRIVATE scfa_engine gtest_main)
set_target_properties(scfa_ui_capture_tests PROPERTIES FOLDER "Tests/UI")
add_test(NAME ui_capture COMMAND scfa_ui_capture_tests)
set_tests_properties(ui_capture PROPERTIES LABELS "UI")

# Planned factory ghost selection and pre-orders switch and state tests
add_executable(scfa_planned_factory_preorders_tests EXCLUDE_FROM_ALL sim/PlannedFactoryPreOrdersTests.cpp)
target_link_libraries(scfa_planned_factory_preorders_tests PRIVATE scfa_engine gtest_main)
set_target_properties(scfa_planned_factory_preorders_tests PROPERTIES FOLDER "Tests/Sim")
add_test(NAME planned_factory_preorders COMMAND scfa_planned_factory_preorders_tests)
set_tests_properties(planned_factory_preorders PROPERTIES LABELS "Sim")

# Where a building may be placed over another unit, with Queue Over Dying Structures (ui_QueueOverDying) on and off, and
# where one goes whose place is taken, with Snap Blocked Buildings (ui_SnapBlockedBuildings, BuildSnapTests.cpp). Linux
# and macOS build the same file in cmake/ScfaPosixClient.cmake.
add_executable(scfa_build_placement_tests EXCLUDE_FROM_ALL sim/BuildPlacementTests.cpp sim/BuildSnapTests.cpp)
target_link_libraries(scfa_build_placement_tests PRIVATE scfa_engine gtest_main)
set_target_properties(scfa_build_placement_tests PROPERTIES FOLDER "Tests/Sim")
add_test(NAME build_placement COMMAND scfa_build_placement_tests)
set_tests_properties(build_placement PROPERTIES LABELS "Sim")

# Added in our engine implementation: a released command issue helper on a unit's command queue (server mode). Linux
# and macOS build the same file in cmake/ScfaPosixClient.cmake.
add_executable(scfa_user_command_queue_tests EXCLUDE_FROM_ALL sim/UserCommandQueueTests.cpp)
target_link_libraries(scfa_user_command_queue_tests PRIVATE scfa_engine gtest_main)
set_target_properties(scfa_user_command_queue_tests PROPERTIES FOLDER "Tests/Sim")
add_test(NAME user_command_queue COMMAND scfa_user_command_queue_tests)
set_tests_properties(user_command_queue PROPERTIES LABELS "Sim")

# Added in our engine implementation: the particle.fx source patch of the low-resolution and soft particles
# (src/moho/particles/ParticleEffectPatch): pure text, no engine objects. SCFA_STOCK_FX_DIR (a folder with FAF's
# particle.fx) switches on the check of the real file.
add_executable(scfa_particle_tests EXCLUDE_FROM_ALL particles/ParticleEffectPatchTests.cpp
  ${CMAKE_SOURCE_DIR}/src/moho/particles/ParticleEffectPatch.cpp)
target_include_directories(scfa_particle_tests PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_compile_features(scfa_particle_tests PRIVATE cxx_std_20)
target_link_libraries(scfa_particle_tests PRIVATE gtest_main)
set_target_properties(scfa_particle_tests PROPERTIES FOLDER "Tests/Render")
add_test(NAME particle_effect_patch COMMAND scfa_particle_tests)
set_tests_properties(particle_effect_patch PROPERTIES LABELS "Render")

# Added in our engine implementation: the bright-effect patches of particle.fx, mesh.fx and frame.fx
# (src/moho/render/EffectCoverPatch): pure text, no engine objects. SCFA_STOCK_FX_DIR (a folder with FAF's effect
# files) switches on the check of the real files.
add_executable(scfa_effect_cover_tests EXCLUDE_FROM_ALL render/EffectCoverPatchTests.cpp
  ${CMAKE_SOURCE_DIR}/src/moho/render/EffectCoverPatch.cpp
  ${CMAKE_SOURCE_DIR}/src/moho/particles/ParticleEffectPatch.cpp)
target_include_directories(scfa_effect_cover_tests PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_compile_features(scfa_effect_cover_tests PRIVATE cxx_std_20)
target_link_libraries(scfa_effect_cover_tests PRIVATE gtest_main)
set_target_properties(scfa_effect_cover_tests PROPERTIES FOLDER "Tests/Render")
add_test(NAME effect_cover_patch COMMAND scfa_effect_cover_tests)
set_tests_properties(effect_cover_patch PROPERTIES LABELS "Render")

# Added in our engine implementation: the stratum mask size rules
# (src/moho/terrain/StratumMaskSize.h), header-only.
add_executable(scfa_stratum_mask_tests EXCLUDE_FROM_ALL terrain/StratumMaskSizeTests.cpp)
target_include_directories(scfa_stratum_mask_tests PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_compile_features(scfa_stratum_mask_tests PRIVATE cxx_std_20)
target_link_libraries(scfa_stratum_mask_tests PRIVATE gtest_main)
set_target_properties(scfa_stratum_mask_tests PROPERTIES FOLDER "Tests/Render")
add_test(NAME stratum_mask_size COMMAND scfa_stratum_mask_tests)
set_tests_properties(stratum_mask_size PROPERTIES LABELS "Render")

# CFormationInstance / CAiFormationInstance dispatch through IUnit* for non-Unit implementations (UserUnit)
add_executable(scfa_formation_iunit_tests EXCLUDE_FROM_ALL ai/FormationInstanceIUnitTests.cpp)
target_link_libraries(scfa_formation_iunit_tests PRIVATE scfa_engine gtest_main)
set_target_properties(scfa_formation_iunit_tests PROPERTIES FOLDER "Tests/Sim")
add_test(NAME formation_iunit COMMAND scfa_formation_iunit_tests)
set_tests_properties(formation_iunit PROPERTIES LABELS "Sim")

# Pure text selection, wrapping, and severity-block helpers for Moho Log (F9) (`src/moho/app/LogViewModel.h`).
add_executable(scfa_log_view_model_tests EXCLUDE_FROM_ALL app/LogViewModelTests.cpp)
target_include_directories(scfa_log_view_model_tests PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(scfa_log_view_model_tests PRIVATE gtest_main)
set_target_properties(scfa_log_view_model_tests PROPERTIES FOLDER "Tests/UI")
add_test(NAME log_view_model COMMAND scfa_log_view_model_tests)
set_tests_properties(log_view_model PROPERTIES LABELS "UI")

# Axis-aligned quad, MSDF glyph, and line clipping helpers (`src/moho/render/d3d/PrimClip.h`).
add_executable(scfa_prim_clip_tests EXCLUDE_FROM_ALL render/PrimClipTests.cpp)
target_link_libraries(scfa_prim_clip_tests PRIVATE scfa_engine gtest_main)
set_target_properties(scfa_prim_clip_tests PROPERTIES FOLDER "Tests/Render")
add_test(NAME prim_clip COMMAND scfa_prim_clip_tests)
set_tests_properties(prim_clip PROPERTIES LABELS "Render")

# Coarser triangle lists generated for models (moho/mesh/MeshAutoLod.h): what they keep (bones, seams) and which one
# a view picks.
add_executable(scfa_mesh_auto_lod_tests EXCLUDE_FROM_ALL mesh/MeshAutoLodTests.cpp)
target_link_libraries(scfa_mesh_auto_lod_tests PRIVATE scfa_engine gtest_main)
set_target_properties(scfa_mesh_auto_lod_tests PROPERTIES FOLDER "Tests/Render")
add_test(NAME mesh_auto_lod COMMAND scfa_mesh_auto_lod_tests)
set_tests_properties(mesh_auto_lod PROPERTIES LABELS "Render")

# Added in our engine implementation: the mesh.fx source patch that moves the bones into the bone palette texture
# (src/moho/mesh/MeshBoneEffectPatch): pure text, no engine objects. SCFA_STOCK_FX_DIR (a folder with FAF's mesh.fx)
# switches on the check of the real file.
add_executable(scfa_mesh_bone_patch_tests EXCLUDE_FROM_ALL mesh/MeshBoneEffectPatchTests.cpp
  ${CMAKE_SOURCE_DIR}/src/moho/mesh/MeshBoneEffectPatch.cpp)
target_include_directories(scfa_mesh_bone_patch_tests PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_compile_features(scfa_mesh_bone_patch_tests PRIVATE cxx_std_20)
target_link_libraries(scfa_mesh_bone_patch_tests PRIVATE gtest_main)
set_target_properties(scfa_mesh_bone_patch_tests PROPERTIES FOLDER "Tests/Render")
add_test(NAME mesh_bone_patch COMMAND scfa_mesh_bone_patch_tests)
set_tests_properties(mesh_bone_patch PROPERTIES LABELS "Render")

# Added in our engine implementation: the text of the geometry debug view's panel (src/moho/render/GeometryDebugText):
# pure text, no engine objects.
add_executable(scfa_geometry_debug_tests EXCLUDE_FROM_ALL render/GeometryDebugTextTests.cpp
  ${CMAKE_SOURCE_DIR}/src/moho/render/GeometryDebugText.cpp)
target_include_directories(scfa_geometry_debug_tests PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_compile_features(scfa_geometry_debug_tests PRIVATE cxx_std_20)
target_link_libraries(scfa_geometry_debug_tests PRIVATE gtest_main)
set_target_properties(scfa_geometry_debug_tests PROPERTIES FOLDER "Tests/Render")
add_test(NAME geometry_debug_text COMMAND scfa_geometry_debug_tests)
set_tests_properties(geometry_debug_text PROPERTIES LABELS "Render")

# Every GoogleTest executable above and in the subdirectories. Keep this last: it sees only the
# targets defined before it, so a test added below it is never built by scfa_tests and ctest
# reports it as Not Run.
include(ScfaTests)
scfa_add_tests_target("${CMAKE_CURRENT_SOURCE_DIR}")
