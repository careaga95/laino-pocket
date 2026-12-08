add_executable(PocketSyncPlanTest
  PocketSyncPlanTest.cpp
  PocketReadReceiptsTest.cpp
  PocketAppsTest.cpp
  ${REPO_ROOT}/src/activities/pocket/PocketAppsParser.cpp
  ${REPO_ROOT}/src/activities/pocket/PocketSyncPlan.cpp
  ${REPO_ROOT}/src/activities/pocket/PocketReadReceipts.cpp
  ${REPO_ROOT}/src/activities/pocket/PocketReading.cpp
)

target_include_directories(PocketSyncPlanTest PRIVATE
  ${REPO_ROOT}/src/activities/pocket
  ${ARDUINOJSON_INCLUDE_DIR}
)

target_link_libraries(PocketSyncPlanTest PRIVATE
  crosspoint_test_common
  GTest::gtest_main
)

gtest_discover_tests(PocketSyncPlanTest)
