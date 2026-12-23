FetchContent_GetProperties(arduinojson)
add_executable(PluginEventBudgetTest
  DrainTest.cpp
  ${REPO_ROOT}/src/util/PluginEvents.cpp
  ${REPO_ROOT}/src/util/PluginHttp.cpp
)
target_include_directories(PluginEventBudgetTest PRIVATE
  stubs ${REPO_ROOT}/src ${REPO_ROOT}/lib/FsHelpers ${REPO_ROOT}/lib/Memory
)
target_include_directories(PluginEventBudgetTest SYSTEM PRIVATE ${arduinojson_SOURCE_DIR}/src)
target_link_libraries(PluginEventBudgetTest PRIVATE crosspoint_test_common GTest::gtest_main)
gtest_discover_tests(PluginEventBudgetTest)
