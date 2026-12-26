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
  ResourceManagerTests.cpp
  CrashReportTests.cpp
  CommandLineRedactTests.cpp
  CrashUploadTests.cpp
  BugReportTests.cpp
  TelemetryTests.cpp
  LoggingTests.cpp
  PaceLogTests.cpp
  HeapTests.cpp
  FastCoresTests.cpp
  ConsoleTests.cpp
  LocFormatTests.cpp
  LaunchArgsTests.cpp
  CpuBudgetTests.cpp
  NetworkPanelScaleTests.cpp
  BackgroundRuleTests.cpp
  FirstUseSettingsTests.cpp
  HitMarkOverlapsTests.cpp
  ListReadAheadTests.cpp
  ThreadWorkTests.cpp
  LoaderLiftWindowsTests.cpp
)
target_link_libraries(scfa_core_tests PRIVATE scfa_engine gtest_main)
set_target_properties(scfa_core_tests PROPERTIES FOLDER "Tests/Core")
add_test(NAME core COMMAND scfa_core_tests)
# A first use is over once another test had it: these start a program of their own.
add_test(NAME core_first_log_name COMMAND scfa_core_tests
  --gtest_filter=FirstUseSettings.EveryThreadGetsTheWholeDiagnosticsLogName --gtest_fail_if_no_test_selected)
add_test(NAME core_first_wait_handles COMMAND scfa_core_tests
  --gtest_filter=FirstUseSettings.EveryThreadGetsTheSameWaitHandleSet --gtest_fail_if_no_test_selected)
add_test(NAME core_first_report_name COMMAND scfa_core_tests
  --gtest_filter=FirstUseSettings.EveryThreadGetsTheWholeNewestReportName --gtest_fail_if_no_test_selected)
set_tests_properties(core core_first_log_name core_first_wait_handles core_first_report_name
  PROPERTIES LABELS "Core")
