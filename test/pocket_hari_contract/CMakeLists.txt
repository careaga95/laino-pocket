add_executable(PocketHariContractTest
  PocketHariContractTest.cpp
  ${REPO_ROOT}/src/activities/pocket/PocketSnapshot.cpp
  ${REPO_ROOT}/src/activities/pocket/PocketSnapshotParser.cpp
  ${REPO_ROOT}/src/activities/pocket/PocketReading.cpp
  ${REPO_ROOT}/src/activities/pocket/PocketReadingParser.cpp
  ${REPO_ROOT}/src/activities/pocket/PocketAppsParser.cpp
)

target_include_directories(PocketHariContractTest PRIVATE
  ${REPO_ROOT}/src/activities/pocket
  ${ARDUINOJSON_INCLUDE_DIR}
)

target_compile_definitions(PocketHariContractTest PRIVATE
  HARI_CONTRACT_DIR="${REPO_ROOT}/test/contract/hari"
)

target_link_libraries(PocketHariContractTest PRIVATE
  crosspoint_test_common
  GTest::gtest_main
)

gtest_discover_tests(PocketHariContractTest)
