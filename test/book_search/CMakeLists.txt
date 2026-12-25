add_executable(BookSearchTest BookSearchTest.cpp ${REPO_ROOT}/lib/Epub/Epub/htmlEntities.cpp
  ${REPO_ROOT}/src/activities/reader/BookTextScanner.cpp)
target_include_directories(BookSearchTest PRIVATE ../chapter_html_slim_parser/stubs
  ${REPO_ROOT}/lib/Epub ${REPO_ROOT}/lib/Utf8 ${REPO_ROOT}/lib/Memory ${REPO_ROOT}/src/activities/reader)
target_link_libraries(BookSearchTest PRIVATE crosspoint_test_common GTest::gtest_main)
gtest_discover_tests(BookSearchTest)
