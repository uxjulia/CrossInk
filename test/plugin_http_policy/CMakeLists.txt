add_executable(PluginHttpPolicyTest PluginHttpPolicyTest.cpp ${REPO_ROOT}/src/util/UrlUtils.cpp)
target_include_directories(PluginHttpPolicyTest PRIVATE ${REPO_ROOT}/src)
target_link_libraries(PluginHttpPolicyTest PRIVATE crosspoint_test_common GTest::gtest_main ArduinoJson)
gtest_discover_tests(PluginHttpPolicyTest)
