cmake_minimum_required(VERSION 3.16)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  project(hyphenation_pack_tests LANGUAGES CXX)
  set(REPO_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../..")
  enable_testing()
endif()
add_executable(HyphenationPackTest HyphenationPackTest.cpp ${REPO_ROOT}/lib/HyphenationPack/HyphenationPack.cpp)
target_include_directories(HyphenationPackTest PRIVATE ${REPO_ROOT}/lib/HyphenationPack ${REPO_ROOT}/lib/Memory)
target_compile_features(HyphenationPackTest PRIVATE cxx_std_20)
target_compile_options(HyphenationPackTest PRIVATE -Wall -Wextra -Werror -UNDEBUG)
add_test(NAME HyphenationPackTest COMMAND HyphenationPackTest)
find_package(Python3 REQUIRED COMPONENTS Interpreter)
add_test(NAME HyphenationPackageTest COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/package_test.py
  ${REPO_ROOT} $<TARGET_FILE:HyphenationPackTest>)
add_test(NAME HyphenationCatalogExporterTest COMMAND
  ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/catalog_test.py ${REPO_ROOT})

# Exercise the application store, real bank validation and real language
# registry using disposable host flash/SD images, not a mocked lookup.
find_package(Threads REQUIRED)
foreach(target LazyHyphenationPackStoreTest EagerHyphenationPackStoreTest MetalioHyphenationPackStoreTest)
  add_executable(${target} HyphenationPackStoreTest.cpp
    ${REPO_ROOT}/src/HyphenationPackStore.cpp
    ${REPO_ROOT}/lib/HyphenationPack/HyphenationPack.cpp
    ${REPO_ROOT}/lib/AssetCacheStorage/AssetCacheStorage.cpp
    ${REPO_ROOT}/lib/HalFlashPartition/HalFlashPartition.cpp
    ${REPO_ROOT}/lib/LanguageCache/LanguageCache.cpp
    ${REPO_ROOT}/lib/Epub/Epub/hyphenation/LanguageRegistry.cpp
    ${REPO_ROOT}/lib/Epub/Epub/hyphenation/HyphenationCommon.cpp
    ${REPO_ROOT}/lib/Utf8/Utf8.cpp)
  target_include_directories(${target} PRIVATE stubs ${REPO_ROOT}/test/language_cache/stubs
    ${REPO_ROOT}/src ${REPO_ROOT}/lib/HyphenationPack ${REPO_ROOT}/lib/AssetCacheStorage
    ${REPO_ROOT}/lib/HalFlashPartition ${REPO_ROOT}/lib/LanguageCache
    ${REPO_ROOT}/lib/Epub ${REPO_ROOT}/lib/Utf8 ${REPO_ROOT}/lib/Memory)
  target_compile_definitions(${target} PRIVATE SIMULATOR)
  target_compile_features(${target} PRIVATE cxx_std_20)
  target_compile_options(${target} PRIVATE -Wall -Wextra -Werror -UNDEBUG)
  target_link_libraries(${target} PRIVATE Threads::Threads)
endforeach()
target_compile_definitions(LazyHyphenationPackStoreTest PRIVATE SIMULATOR_DEVICE_X4_PRO CROSSINK_SCALABLE_FONTS=1)
target_compile_definitions(EagerHyphenationPackStoreTest PRIVATE CROSSINK_SCALABLE_FONTS=0)
target_compile_definitions(MetalioHyphenationPackStoreTest PRIVATE SIMULATOR_DEVICE_METALIO_EINK4_PLUS CROSSINK_SCALABLE_FONTS=1)
foreach(mode blank external list remove install validate failed concurrent corrupt deferred eager-sd)
  add_test(NAME LazyHyphenationPackStoreTest-${mode} COMMAND LazyHyphenationPackStoreTest ${mode})
endforeach()
add_test(NAME EagerHyphenationPackStoreTest COMMAND EagerHyphenationPackStoreTest eager)

add_test(NAME MetalioHyphenationPackStoreTest COMMAND MetalioHyphenationPackStoreTest eager-sd)
add_test(NAME MetalioHyphenationPackInstallTest COMMAND MetalioHyphenationPackStoreTest install-sd)
