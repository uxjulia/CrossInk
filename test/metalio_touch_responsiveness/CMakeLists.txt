set(TOUCH_SDK ${REPO_ROOT}/freeink-sdk/libs/hardware/InputManager)
add_executable(MetalioTouchResponsivenessTest MetalioTouchResponsivenessTest.cpp
  ${TOUCH_SDK}/src/InputManager.cpp
  ${REPO_ROOT}/src/components/TouchRegistry.cpp)
target_include_directories(MetalioTouchResponsivenessTest PRIVATE stubs
  ${TOUCH_SDK}/test/host/metalio_stubs ${TOUCH_SDK}/include
  ${REPO_ROOT}/freeink-sdk/libs/hardware/BoardConfig/include
  ${REPO_ROOT}/src/components ${REPO_ROOT}/lib/hal)
target_compile_definitions(MetalioTouchResponsivenessTest PRIVATE FREEINK_DEVICE_METALIO_EINK4_PLUS=1
  ARDUINO_USB_CDC_ON_BOOT=1 FREEINK_METALIO_PLUS_FRONT_PAGE_KEYS=1)
target_compile_options(MetalioTouchResponsivenessTest PRIVATE -UNDEBUG -Wno-unused-parameter)
target_link_libraries(MetalioTouchResponsivenessTest PRIVATE crosspoint_test_common)
add_test(NAME MetalioTouchResponsivenessTest COMMAND MetalioTouchResponsivenessTest)
