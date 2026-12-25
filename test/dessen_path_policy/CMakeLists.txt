add_executable(DessenPathPolicyTest DessenPathPolicyTest.cpp)
target_include_directories(DessenPathPolicyTest PRIVATE ${REPO_ROOT}/src ${REPO_ROOT}/lib/FsHelpers)
target_link_libraries(DessenPathPolicyTest PRIVATE crosspoint_test_common GTest::gtest_main)
gtest_discover_tests(DessenPathPolicyTest)
