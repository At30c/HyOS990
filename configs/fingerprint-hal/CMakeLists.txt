# HyOS990: NDK build of the HyOS990 fingerprint HAL (modules/exynos990/fingerprint), derived from the
# LineageOS Samsung AIDL fingerprint HAL. The frozen AIDL NDK libraries of the vendor are linked
# (fingerprint V4, biometrics.common V4, keymaster V4, biometrics.common.util); only the Xiaomi
# extension is compiled in. By At30c, GPL-3.0-or-later.
cmake_minimum_required(VERSION 3.22)
project(hyos990_fingerprint CXX)
foreach(variable FP_SOURCE_DIR FP_GENERATED_DIR FP_LINK_DIR FP_INCLUDE_DIRS)
    if(NOT DEFINED ${variable})
        message(FATAL_ERROR "${variable} is required")
    endif()
endforeach()
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_EXTENSIONS ON)
set(CMAKE_SKIP_RPATH ON)
add_compile_definitions(BINDER_STABILITY_SUPPORT __ANDROID_VENDOR__ __ANDROID_VNDK__
    _LIBCPP_ABI_NAMESPACE=__1)
add_compile_options(-O2 -fno-rtti -fno-exceptions -Wall -Wno-unused-parameter
    -Wno-deprecated-anon-enum-enum-conversion)
add_link_options(-nostdlib++ -Wl,--as-needed -Wl,--no-undefined -Wl,--build-id=sha1)
file(GLOB_RECURSE EXT_SOURCES "${FP_GENERATED_DIR}/src/vendor/*.cpp")
add_executable(fingerprint
    "${FP_SOURCE_DIR}/CancellationSignal.cpp"
    "${FP_SOURCE_DIR}/Fingerprint.cpp"
    "${FP_SOURCE_DIR}/LegacyHAL.cpp"
    "${FP_SOURCE_DIR}/LockoutTracker.cpp"
    "${FP_SOURCE_DIR}/Session.cpp"
    "${FP_SOURCE_DIR}/XiaomiFingerprint.cpp"
    "${FP_SOURCE_DIR}/service.cpp"
    ${EXT_SOURCES})
set_target_properties(fingerprint PROPERTIES OUTPUT_NAME android.hardware.biometrics.fingerprint-service.samsung)
target_include_directories(fingerprint PRIVATE "${FP_SOURCE_DIR}" "${FP_GENERATED_DIR}/include"
    ${FP_INCLUDE_DIRS})
foreach(lib libbinder_ndk libbase liblog libhardware libc++
        android.hardware.biometrics.fingerprint-V4-ndk android.hardware.biometrics.common-V4-ndk
        android.hardware.keymaster-V4-ndk android.hardware.biometrics.common.util)
    target_link_libraries(fingerprint PRIVATE "${FP_LINK_DIR}/${lib}.so")
endforeach()
