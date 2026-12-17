# Unit tests for scfa/core: streams, binary readers and writers, hashes, archives,
# the small utils and the timer. They make their own inputs; files go to a
# temporary folder each test removes.
#
#   cmake --build --preset clang-x64-release --target scfa_core_tests
#   ctest --test-dir build/clang-x64-release -L Core --output-on-failure
add_executable(scfa_core_tests EXCLUDE_FROM_ALL
  CoreTestSupport.cpp
  StreamTests.cpp
  BinaryIoTests.cpp
  IoStreamTests.cpp
  HashTests.cpp
  ArchiveTests.cpp
  UtilTests.cpp
  StatItemTests.cpp
  ProbeWatchTests.cpp
  DiskWatchTests.cpp
  CrashReportTests.cpp
  CommandLineRedactTests.cpp
  CrashUploadTests.cpp
  TelemetryTests.cpp
  LoggingTests.cpp
  HeapTests.cpp
  FastCoresTests.cpp
  ConsoleTests.cpp
  LocFormatTests.cpp
  LaunchArgsTests.cpp
  CpuBudgetTests.cpp
  BackgroundRuleTests.cpp
)
target_link_libraries(scfa_core_tests PRIVATE scfa_engine gtest_main)
set_target_properties(scfa_core_tests PROPERTIES FOLDER "Tests/Core")
add_test(NAME core COMMAND scfa_core_tests)
set_tests_properties(core PROPERTIES LABELS "Core")
