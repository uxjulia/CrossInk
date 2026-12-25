add_executable(EpubGrayscaleTest EpubGrayscaleTest.cpp
  ${REPO_ROOT}/src/activities/reader/EpubGrayscale.cpp)
target_include_directories(EpubGrayscaleTest PRIVATE stubs ../memory_policy/stubs raster_stubs
  ${REPO_ROOT}/lib/Epub ${REPO_ROOT}/lib/GfxRenderer ${REPO_ROOT}/lib/Memory ${REPO_ROOT}/lib/MemoryBudget
  ${REPO_ROOT}/lib/Serialization ${REPO_ROOT}/src/activities/reader)
target_compile_definitions(EpubGrayscaleTest PRIVATE ARDUINO_ARCH_ESP32=1 CROSSINK_MEMORY_TEST=1)
target_link_libraries(EpubGrayscaleTest PRIVATE crosspoint_test_common GTest::gtest_main)
gtest_discover_tests(EpubGrayscaleTest PROPERTIES ENVIRONMENT "UBSAN_OPTIONS=halt_on_error=1")

# Real text/glyph rasterization with a memory-only display and storage backend.
add_executable(EpubTextGrayscaleTest EpubTextGrayscaleTest.cpp FontRenderingTest.cpp
  ${REPO_ROOT}/lib/GfxRenderer/GfxRenderer.cpp
  ${REPO_ROOT}/lib/GfxRenderer/Bitmap.cpp
  ${REPO_ROOT}/lib/GfxRenderer/BitmapHelpers.cpp
  ${REPO_ROOT}/lib/GfxRenderer/FontCacheManager.cpp
  ${REPO_ROOT}/lib/EpdFont/EpdFont.cpp
  ${REPO_ROOT}/lib/EpdFont/EpdFontFamily.cpp
  ${REPO_ROOT}/lib/InflateReader/InflateReader.cpp
  ${REPO_ROOT}/lib/EpdFont/FontDecompressor.cpp
  ${REPO_ROOT}/lib/EpdFont/SdCardFont.cpp
  ${REPO_ROOT}/lib/Epub/Epub/blocks/TextBlock.cpp
  ${REPO_ROOT}/src/activities/reader/FootnoteLinkTargets.cpp
  ${REPO_ROOT}/lib/Epub/Epub/Page.cpp
  ${REPO_ROOT}/lib/Epub/Epub/RuledLineLayout.cpp
  ${REPO_ROOT}/lib/Epub/Epub/hyphenation/HyphenationCommon.cpp
  ${REPO_ROOT}/lib/Memory/BuildScratch.cpp
  ${REPO_ROOT}/lib/Utf8/Utf8.cpp
  ${REPO_ROOT}/lib/MiniBidi/BidiUtils.cpp
  ${REPO_ROOT}/lib/MiniBidi/minibidi.c
  ${REPO_ROOT}/lib/uzlib/src/tinflate.c
  ${REPO_ROOT}/lib/uzlib/src/uzlib_checksums.c)
target_include_directories(EpubTextGrayscaleTest PRIVATE raster_stubs
  ${REPO_ROOT}/include ${REPO_ROOT}/src/activities/reader
  ${REPO_ROOT}/freeink-sdk/libs/display/FreeInkDisplay/include
  ${REPO_ROOT}/lib/GfxRenderer ${REPO_ROOT}/lib/ScreenCalibration ../memory_policy/stubs
  ${REPO_ROOT}/lib/Epub ${REPO_ROOT}/lib/EpdFont ${REPO_ROOT}/lib/Memory
  ${REPO_ROOT}/lib/Serialization ${REPO_ROOT}/lib/Utf8 ${REPO_ROOT}/lib/MiniBidi
  ${REPO_ROOT}/lib/miniz/src ${REPO_ROOT}/lib/InflateReader ${REPO_ROOT}/lib/uzlib/src)
target_compile_definitions(EpubTextGrayscaleTest PRIVATE LOG_LEVEL=2 ARDUINO_ARCH_ESP32=1 CROSSINK_MEMORY_TEST=1
  CROSSINK_APP_CAP_TOUCH=0 CROSSINK_APP_CAP_USB_DRIVE=0)
target_link_libraries(EpubTextGrayscaleTest PRIVATE crosspoint_test_common GTest::gtest_main)
gtest_discover_tests(EpubTextGrayscaleTest PROPERTIES ENVIRONMENT "UBSAN_OPTIONS=halt_on_error=1")

add_executable(RetainedPxcCacheTest RetainedPxcCacheTest.cpp
  ${REPO_ROOT}/src/activities/reader/EpubGrayscale.cpp)
target_include_directories(RetainedPxcCacheTest PRIVATE stubs ../memory_policy/stubs raster_stubs
  ${REPO_ROOT}/lib/Epub ${REPO_ROOT}/lib/GfxRenderer ${REPO_ROOT}/lib/Memory ${REPO_ROOT}/lib/MemoryBudget
  ${REPO_ROOT}/lib/Serialization ${REPO_ROOT}/src/activities/reader)
target_compile_definitions(RetainedPxcCacheTest PRIVATE ARDUINO_ARCH_ESP32=1 CROSSINK_MEMORY_TEST=1)
target_link_libraries(RetainedPxcCacheTest PRIVATE crosspoint_test_common GTest::gtest_main)
gtest_discover_tests(RetainedPxcCacheTest PROPERTIES ENVIRONMENT "UBSAN_OPTIONS=halt_on_error=1")

add_executable(DeferredGrayscaleTest DeferredGrayscaleTest.cpp)
target_include_directories(DeferredGrayscaleTest PRIVATE stubs ../memory_policy/stubs
  ${REPO_ROOT}/lib/Memory ${REPO_ROOT}/src/activities/reader)
target_compile_definitions(DeferredGrayscaleTest PRIVATE ARDUINO_ARCH_ESP32=1 CROSSINK_MEMORY_TEST=1)
target_link_libraries(DeferredGrayscaleTest PRIVATE crosspoint_test_common GTest::gtest_main)
gtest_discover_tests(DeferredGrayscaleTest)

add_executable(ImageViewerGrayscaleTest ImageViewerGrayscaleTest.cpp)
target_include_directories(ImageViewerGrayscaleTest PRIVATE stubs ../memory_policy/stubs
  ${REPO_ROOT}/src/activities/util)
target_link_libraries(ImageViewerGrayscaleTest PRIVATE crosspoint_test_common GTest::gtest_main)
gtest_discover_tests(ImageViewerGrayscaleTest)

# Exercise real text/renderer scan paths with instrumented scalable glyph hooks.
get_target_property(idle_text_sources EpubTextGrayscaleTest SOURCES)
list(REMOVE_ITEM idle_text_sources EpubTextGrayscaleTest.cpp)
get_target_property(idle_text_includes EpubTextGrayscaleTest INCLUDE_DIRECTORIES)
get_target_property(idle_text_definitions EpubTextGrayscaleTest COMPILE_DEFINITIONS)
add_executable(IdleTextScanTest IdleTextScanTest.cpp ${idle_text_sources})
target_include_directories(IdleTextScanTest PRIVATE scalable_stubs ${idle_text_includes})
target_compile_definitions(IdleTextScanTest PRIVATE ${idle_text_definitions} CROSSINK_SCALABLE_FONTS=1)
target_link_libraries(IdleTextScanTest PRIVATE crosspoint_test_common GTest::gtest_main)
gtest_discover_tests(IdleTextScanTest)

target_link_libraries(EpubTextGrayscaleTest PRIVATE host_indic_shaper)
target_link_libraries(IdleTextScanTest PRIVATE host_indic_shaper)

# Exercise the same bitmap path without enabling debug statistics.
add_executable(FontStatsReleaseTest FontStatsReleaseTest.cpp
  ${REPO_ROOT}/lib/EpdFont/FontDecompressor.cpp
  ${REPO_ROOT}/lib/InflateReader/InflateReader.cpp
  ${REPO_ROOT}/lib/Utf8/Utf8.cpp
  ${REPO_ROOT}/lib/uzlib/src/tinflate.c
  ${REPO_ROOT}/lib/uzlib/src/uzlib_checksums.c)
target_include_directories(FontStatsReleaseTest PRIVATE raster_stubs ../memory_policy/stubs
  ${REPO_ROOT}/lib/EpdFont ${REPO_ROOT}/lib/Memory ${REPO_ROOT}/lib/Utf8
  ${REPO_ROOT}/lib/InflateReader ${REPO_ROOT}/lib/uzlib/src)
target_compile_definitions(FontStatsReleaseTest PRIVATE LOG_LEVEL=1 ARDUINO_ARCH_ESP32=1 CROSSINK_MEMORY_TEST=1)
target_link_libraries(FontStatsReleaseTest PRIVATE crosspoint_test_common GTest::gtest_main)
gtest_discover_tests(FontStatsReleaseTest)
