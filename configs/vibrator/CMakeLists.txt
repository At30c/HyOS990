# HyOS990: NDK build of the HyOS990 vibrator HAL (modules/exynos990/vibrator), AIDL
# android.hardware.vibrator V2 and vendor.hardware.vibratorfeature.IVibratorExt NDK code compiled in.
# By At30c, GPL-3.0-or-later.
cmake_minimum_required(VERSION 3.22)
project(hyos990_vibrator CXX)
foreach(variable VIBRATOR_SOURCE_DIR VIBRATOR_GENERATED_DIR VIBRATOR_LINK_DIR VIBRATOR_INCLUDE_DIRS)
    if(NOT DEFINED ${variable})
        message(FATAL_ERROR "${variable} is required")
    endif()
endforeach()
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_EXTENSIONS ON)
set(CMAKE_SKIP_RPATH ON)
# Vendor defaults of Soong; platform libc++ ABI of the vendor libc++.so.
add_compile_definitions(BINDER_STABILITY_SUPPORT __ANDROID_VENDOR__ __ANDROID_VNDK__
    _LIBCPP_ABI_NAMESPACE=__1)
add_compile_options(-O2 -fno-rtti -fno-exceptions -Wall -Werror -Wno-unused-parameter
    -Wno-deprecated-anon-enum-enum-conversion)
add_link_options(-nostdlib++ -Wl,--as-needed -Wl,--no-undefined -Wl,--build-id=sha1)
file(GLOB_RECURSE AIDL_SOURCES "${VIBRATOR_GENERATED_DIR}/src/*.cpp")
add_executable(vibrator
    "${VIBRATOR_SOURCE_DIR}/service.cpp"
    "${VIBRATOR_SOURCE_DIR}/Vibrator.cpp"
    "${VIBRATOR_SOURCE_DIR}/VibratorExt.cpp"
    "${VIBRATOR_SOURCE_DIR}/HePattern.cpp"
    ${AIDL_SOURCES})
set_target_properties(vibrator PROPERTIES OUTPUT_NAME android.hardware.vibrator-service.samsung)
set_source_files_properties(${AIDL_SOURCES} PROPERTIES COMPILE_OPTIONS "-Wno-error")
target_include_directories(vibrator PRIVATE "${VIBRATOR_SOURCE_DIR}" "${VIBRATOR_GENERATED_DIR}/include"
    ${VIBRATOR_INCLUDE_DIRS})
target_link_libraries(vibrator PRIVATE "${VIBRATOR_LINK_DIR}/libbinder_ndk.so"
    "${VIBRATOR_LINK_DIR}/libbase.so" "${VIBRATOR_LINK_DIR}/liblog.so" "${VIBRATOR_LINK_DIR}/libc++.so")
# Device test of IVibratorExt (modules/exynos990/vibrator/tests/ext_probe.cpp), published in test/.
add_executable(ext_probe "${VIBRATOR_SOURCE_DIR}/tests/ext_probe.cpp" ${AIDL_SOURCES})
set_target_properties(ext_probe PROPERTIES OUTPUT_NAME hyos_vibrator_ext_probe)
target_include_directories(ext_probe PRIVATE "${VIBRATOR_GENERATED_DIR}/include" ${VIBRATOR_INCLUDE_DIRS})
target_link_libraries(ext_probe PRIVATE "${VIBRATOR_LINK_DIR}/libbinder_ndk.so"
    "${VIBRATOR_LINK_DIR}/libbase.so" "${VIBRATOR_LINK_DIR}/liblog.so" "${VIBRATOR_LINK_DIR}/libc++.so")
