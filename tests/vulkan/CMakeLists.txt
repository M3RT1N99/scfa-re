# What DeviceVulkan checks against a device's limits (VulkanLimits.h): header-only, SDK structs only.
add_executable(scfa_vulkan_limits_tests EXCLUDE_FROM_ALL LimitsTests.cpp)
target_include_directories(scfa_vulkan_limits_tests PRIVATE
  ${CMAKE_CURRENT_LIST_DIR}/../../src
  ${SCFA_DEPENDENCIES_DIR}/vulkan/include)
target_link_libraries(scfa_vulkan_limits_tests PRIVATE gtest_main)
set_target_properties(scfa_vulkan_limits_tests PROPERTIES FOLDER "Tests/Vulkan")
add_test(NAME vulkan_limits COMMAND scfa_vulkan_limits_tests)
set_tests_properties(vulkan_limits PROPERTIES LABELS "Vulkan" TIMEOUT 120)

# The allocator is compiled directly, without the engine or a Vulkan driver.
add_executable(scfa_vulkan_allocator_tests EXCLUDE_FROM_ALL
  MemoryAllocatorTests.cpp
  ${CMAKE_CURRENT_LIST_DIR}/../../src/scfa/gal/backends/vulkan/VulkanMemoryAllocator.cpp)
target_include_directories(scfa_vulkan_allocator_tests PRIVATE
  ${CMAKE_CURRENT_LIST_DIR}/../../src
  ${SCFA_DEPENDENCIES_DIR}/vulkan/include)
target_link_libraries(scfa_vulkan_allocator_tests PRIVATE gtest_main)
if(WIN32)
  target_compile_definitions(scfa_vulkan_allocator_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
endif()
if(MSVC)
  target_compile_options(scfa_vulkan_allocator_tests PRIVATE /EHsc)
endif()
set_target_properties(scfa_vulkan_allocator_tests PROPERTIES FOLDER "Tests/Vulkan")
add_test(NAME vulkan_allocator COMMAND scfa_vulkan_allocator_tests)
set_tests_properties(vulkan_allocator PROPERTIES LABELS "Vulkan" TIMEOUT 120)

# What stands in for Vulkan 1.3 on an older device (Vulkan11.h), compiled directly over a table of noting functions.
add_executable(scfa_vulkan_11_tests EXCLUDE_FROM_ALL
  Vulkan11Tests.cpp
  ${CMAKE_CURRENT_LIST_DIR}/../../src/scfa/gal/backends/vulkan/Vulkan11.cpp)
target_include_directories(scfa_vulkan_11_tests PRIVATE
  ${CMAKE_CURRENT_LIST_DIR}/../../src
  ${SCFA_DEPENDENCIES_DIR}/vulkan/include)
target_link_libraries(scfa_vulkan_11_tests PRIVATE gtest_main)
if(WIN32)
  target_compile_definitions(scfa_vulkan_11_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
endif()
if(MSVC)
  target_compile_options(scfa_vulkan_11_tests PRIVATE /EHsc)
endif()
set_target_properties(scfa_vulkan_11_tests PROPERTIES FOLDER "Tests/Vulkan")
add_test(NAME vulkan_11 COMMAND scfa_vulkan_11_tests)
set_tests_properties(vulkan_11 PROPERTIES LABELS "Vulkan" TIMEOUT 120)

# What a failed call a frame stands on leads to (VulkanFrameFailure.h): header-only, SDK structs only.
add_executable(scfa_vulkan_frame_failure_tests EXCLUDE_FROM_ALL FrameFailureTests.cpp)
target_include_directories(scfa_vulkan_frame_failure_tests PRIVATE
  ${CMAKE_CURRENT_LIST_DIR}/../../src
  ${SCFA_DEPENDENCIES_DIR}/vulkan/include)
target_link_libraries(scfa_vulkan_frame_failure_tests PRIVATE gtest_main)
set_target_properties(scfa_vulkan_frame_failure_tests PROPERTIES FOLDER "Tests/Vulkan")
add_test(NAME vulkan_frame_failure COMMAND scfa_vulkan_frame_failure_tests)
set_tests_properties(vulkan_frame_failure PROPERTIES LABELS "Vulkan" TIMEOUT 120)

# Attachment barriers between dynamic-rendering instances: header-only, SDK structs only.
add_executable(scfa_vulkan_attachment_tests EXCLUDE_FROM_ALL AttachmentBarrierTests.cpp)
target_include_directories(scfa_vulkan_attachment_tests PRIVATE
  ${CMAKE_CURRENT_LIST_DIR}/../../src
  ${SCFA_DEPENDENCIES_DIR}/vulkan/include)
target_link_libraries(scfa_vulkan_attachment_tests PRIVATE gtest_main)
set_target_properties(scfa_vulkan_attachment_tests PROPERTIES FOLDER "Tests/Vulkan")
add_test(NAME vulkan_attachment_barriers COMMAND scfa_vulkan_attachment_tests)
set_tests_properties(vulkan_attachment_barriers PROPERTIES LABELS "Vulkan" TIMEOUT 120)

# What a swap chain is made with on a surface (VulkanSwapChain.h): header-only, SDK structs only.
add_executable(scfa_vulkan_swapchain_tests EXCLUDE_FROM_ALL SwapChainTests.cpp)
target_include_directories(scfa_vulkan_swapchain_tests PRIVATE
  ${CMAKE_CURRENT_LIST_DIR}/../../src
  ${SCFA_DEPENDENCIES_DIR}/vulkan/include)
target_link_libraries(scfa_vulkan_swapchain_tests PRIVATE gtest_main)
set_target_properties(scfa_vulkan_swapchain_tests PROPERTIES FOLDER "Tests/Vulkan")
add_test(NAME vulkan_swap_chain COMMAND scfa_vulkan_swapchain_tests)
set_tests_properties(vulkan_swap_chain PROPERTIES LABELS "Vulkan" TIMEOUT 120)

# The pipeline cache file (PipelineCacheVulkan.h): header check against the device, stale temporaries; no driver.
add_executable(scfa_vulkan_cache_tests EXCLUDE_FROM_ALL PipelineCacheFileTests.cpp)
target_include_directories(scfa_vulkan_cache_tests PRIVATE
  ${CMAKE_CURRENT_LIST_DIR}/../../src
  ${SCFA_DEPENDENCIES_DIR}/vulkan/include)
target_link_libraries(scfa_vulkan_cache_tests PRIVATE scfa_engine gtest_main)
set_target_properties(scfa_vulkan_cache_tests PROPERTIES FOLDER "Tests/Vulkan")
add_test(NAME vulkan_pipeline_cache COMMAND scfa_vulkan_cache_tests)
set_tests_properties(vulkan_pipeline_cache PROPERTIES LABELS "Vulkan" TIMEOUT 120)

# When the pipeline cache's file is written (PipelineCacheSchedule.h): header-only, no SDK.
add_executable(scfa_vulkan_cache_schedule_tests EXCLUDE_FROM_ALL PipelineCacheScheduleTests.cpp)
target_include_directories(scfa_vulkan_cache_schedule_tests PRIVATE ${CMAKE_CURRENT_LIST_DIR}/../../src)
target_link_libraries(scfa_vulkan_cache_schedule_tests PRIVATE gtest_main)
set_target_properties(scfa_vulkan_cache_schedule_tests PROPERTIES FOLDER "Tests/Vulkan")
add_test(NAME vulkan_pipeline_cache_schedule COMMAND scfa_vulkan_cache_schedule_tests)
set_tests_properties(vulkan_pipeline_cache_schedule PROPERTIES LABELS "Vulkan" TIMEOUT 120)

# When a head lets go of its window surface and takes the next (VulkanSurfaceLifecycle.h): header-only, no SDK.
add_executable(scfa_vulkan_surface_lifecycle_tests EXCLUDE_FROM_ALL SurfaceLifecycleTests.cpp)
target_include_directories(scfa_vulkan_surface_lifecycle_tests PRIVATE ${CMAKE_CURRENT_LIST_DIR}/../../src)
target_link_libraries(scfa_vulkan_surface_lifecycle_tests PRIVATE gtest_main)
set_target_properties(scfa_vulkan_surface_lifecycle_tests PROPERTIES FOLDER "Tests/Vulkan")
add_test(NAME vulkan_surface_lifecycle COMMAND scfa_vulkan_surface_lifecycle_tests)
set_tests_properties(vulkan_surface_lifecycle PROPERTIES LABELS "Vulkan" TIMEOUT 120)
