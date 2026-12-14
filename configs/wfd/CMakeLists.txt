# HyOS990: NDK build of the HyOS990 Wi-Fi Display source session service (modules/exynos990/wfd),
# vendor.qti.hardware.wifidisplaysession_aidl V1 NDK code compiled in. By At30c, GPL-3.0-or-later.
cmake_minimum_required(VERSION 3.22)
project(hyos990_wfd CXX)
foreach(variable WFD_SOURCE_DIR WFD_GENERATED_DIR WFD_LINK_DIR WFD_INCLUDE_DIRS)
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
file(GLOB_RECURSE AIDL_SOURCES "${WFD_GENERATED_DIR}/src/*.cpp")
file(GLOB WFD_SOURCES "${WFD_SOURCE_DIR}/*.cpp")
add_executable(wfd ${WFD_SOURCES} ${AIDL_SOURCES})
set_target_properties(wfd PROPERTIES OUTPUT_NAME vendor.qti.hardware.wifidisplaysession-service.hyos990)
set_source_files_properties(${AIDL_SOURCES} PROPERTIES COMPILE_OPTIONS "-Wno-error")
target_include_directories(wfd PRIVATE "${WFD_SOURCE_DIR}" "${WFD_GENERATED_DIR}/include"
    ${WFD_INCLUDE_DIRS})
target_link_libraries(wfd PRIVATE "${WFD_LINK_DIR}/libbinder_ndk.so"
    "${WFD_LINK_DIR}/android.hardware.common-V2-ndk.so" "${WFD_LINK_DIR}/libbase.so"
    "${WFD_LINK_DIR}/libcutils.so" "${WFD_LINK_DIR}/liblog.so" "${WFD_LINK_DIR}/libc++.so")

# Audio HAL module "wfd" (audio.wfd.default.so): the WFD proxy output, PCM to the service above.
foreach(variable WFD_AUDIO_HAL_INCLUDE_DIRS)
    if(NOT DEFINED ${variable})
        message(FATAL_ERROR "${variable} is required")
    endif()
endforeach()
add_library(wfd_audio_hal SHARED "${WFD_SOURCE_DIR}/audio_hal/audio_hw_wfd.cpp")
set_target_properties(wfd_audio_hal PROPERTIES OUTPUT_NAME audio.wfd.default PREFIX ""
    CXX_VISIBILITY_PRESET hidden)
target_include_directories(wfd_audio_hal PRIVATE "${WFD_SOURCE_DIR}" ${WFD_AUDIO_HAL_INCLUDE_DIRS}
    ${WFD_INCLUDE_DIRS})
target_link_libraries(wfd_audio_hal PRIVATE "${WFD_LINK_DIR}/liblog.so")
