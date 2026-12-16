add_executable(PocketNotesTest
  PocketNotesTest.cpp
  ${REPO_ROOT}/src/activities/pocket/PocketNotes.cpp
)

target_include_directories(PocketNotesTest PRIVATE
  ${REPO_ROOT}/src/activities/pocket
  ${ARDUINOJSON_INCLUDE_DIR}
)

target_link_libraries(PocketNotesTest PRIVATE
  crosspoint_test_common
  GTest::gtest_main
)

gtest_discover_tests(PocketNotesTest)
