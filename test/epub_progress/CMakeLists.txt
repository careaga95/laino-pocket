add_executable(EpubProgressTest
  EpubProgressTest.cpp
)

target_include_directories(EpubProgressTest PRIVATE
  ${REPO_ROOT}/src/activities/reader
)

target_link_libraries(EpubProgressTest PRIVATE
  crosspoint_test_common
  GTest::gtest_main
)

gtest_discover_tests(EpubProgressTest)
