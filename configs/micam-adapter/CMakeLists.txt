# HyOS990: NDK build of the Exynos MIVI adapter (modules/exynos990/micam_adapter): the platform
# library libmicamera_adapter.so of the Xiaomi MIVI camera framework and the provider service.
# Linked against the platform libc++ ABI (std::__1) of the port vendor. By At30c, GPL-3.0-or-later.
cmake_minimum_required(VERSION 3.22)
project(hyos990_micam_adapter CXX)
foreach(variable MICAM_SOURCE_DIR MICAM_LINK_DIR MICAM_INCLUDE_DIRS)
    if(NOT DEFINED ${variable})
        message(FATAL_ERROR "${variable} is required")
    endif()
endforeach()
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_EXTENSIONS ON)
set(CMAKE_SKIP_RPATH ON)
# CAMERA_64BIT_USAGE: the camera3 header layout of the LineageOS device config (scripts/camera_build.sh).
add_compile_definitions(CAMERA_64BIT_USAGE BINDER_STABILITY_SUPPORT __ANDROID_VENDOR__ __ANDROID_VNDK__
    _LIBCPP_ABI_NAMESPACE=__1)
# No RTTI, as the MTK adapter (its vtables have no typeinfo).
add_compile_options(-O2 -fno-rtti -fno-exceptions -fvisibility=hidden -fvisibility-inlines-hidden
    -Wall -Wextra -Werror -Wno-unused-parameter)
add_link_options(-nostdlib++ -Wl,--as-needed -Wl,--no-undefined -Wl,--build-id=sha1)
include_directories("${MICAM_SOURCE_DIR}/include" ${MICAM_INCLUDE_DIRS})

add_library(micamera_adapter SHARED
    "${MICAM_SOURCE_DIR}/src/abi_check.cpp"
    "${MICAM_SOURCE_DIR}/src/adapter.cpp"
    "${MICAM_SOURCE_DIR}/src/config.cpp"
    "${MICAM_SOURCE_DIR}/src/gralloc.cpp"
    "${MICAM_SOURCE_DIR}/src/metadata.cpp"
    "${MICAM_SOURCE_DIR}/src/provider.cpp"
    "${MICAM_SOURCE_DIR}/src/record_format.cpp"
    "${MICAM_SOURCE_DIR}/src/session.cpp"
    "${MICAM_SOURCE_DIR}/src/tags.cpp")
set_target_properties(micamera_adapter PROPERTIES OUTPUT_NAME micamera_adapter)
target_link_options(micamera_adapter PRIVATE -Wl,-soname,libmicamera_adapter.so)
# libcom.xiaomi.metadatautils (rodin): MiMetadata. libhardware, libcutils (port vendor): gralloc import.
foreach(lib libcom.xiaomi.metadatautils libhardware libcutils libcamera_metadata liblog libc++)
    target_link_libraries(micamera_adapter PRIVATE "${MICAM_LINK_DIR}/${lib}.so")
endforeach()
target_link_libraries(micamera_adapter PRIVATE dl)

add_executable(service "${MICAM_SOURCE_DIR}/service/main.cpp"
    "${MICAM_SOURCE_DIR}/service/processgroup_compat.cpp"
    "${MICAM_SOURCE_DIR}/service/scaler.cpp"
    "${MICAM_SOURCE_DIR}/service/camera_manager_test.cpp")
# Test only: catches the exception of the interposed getCameraDevice (camera_manager_test.cpp).
set_source_files_properties("${MICAM_SOURCE_DIR}/service/camera_manager_test.cpp" PROPERTIES
    COMPILE_OPTIONS "-fexceptions")
set_target_properties(service PROPERTIES OUTPUT_NAME hyos_micam_service)
# The rodin provider library pulls in the whole MIVI stack, which is not a link input.
# SetTaskProfiles: the rodin libprocessgroup entry point, exported for libcameraopt.
# libui: rodin's, from /vendor/lib64/mivi (RUNPATH), as the first NEEDED. The MIVI core was built
# with its GraphicBuffer layout: it allocates 256 bytes per GraphicBuffer, and the LineageOS
# libui uses more (04/12/2026: heap overrun, crash in ~GraphicBuffer). The linker loads one
# libui.so per soname, so the whole process (core, adapter, Samsung HAL) uses this one.
target_link_options(service PRIVATE -Wl,--allow-shlib-undefined
    -Wl,--export-dynamic-symbol=SetTaskProfiles
    -Wl,--export-dynamic-symbol=hyos_micam_resize
    -Wl,--export-dynamic-symbol=_ZNK5mihal13CameraManager15getCameraDeviceEi
    -Wl,--export-dynamic-symbol=_ZZN7mialgo215MiaPlatformInfo11getInstanceEvE8instance
    -Wl,--export-dynamic-symbol=_ZGVZN7mialgo215MiaPlatformInfo11getInstanceEvE8instance -Wl,--no-as-needed
    -Wl,--enable-new-dtags -Wl,-rpath,/vendor/lib64/mivi)
target_link_libraries(service PRIVATE "${MICAM_LINK_DIR}/rodin-libui/libui.so" dl)
foreach(lib libmicamera_aidl_provider libbinder_ndk liblog libc++)
    target_link_libraries(service PRIVATE "${MICAM_LINK_DIR}/${lib}.so")
endforeach()

# Device probe of the sessions (tests/session_probe.cpp): goes into the test kit only.
add_executable(probe "${MICAM_SOURCE_DIR}/tests/session_probe.cpp")
set_target_properties(probe PROPERTIES OUTPUT_NAME hyos_micam_probe)
target_link_libraries(probe PRIVATE micamera_adapter)
foreach(lib libcom.xiaomi.metadatautils libcamera_metadata libnativewindow libc++)
    target_link_libraries(probe PRIVATE "${MICAM_LINK_DIR}/${lib}.so")
endforeach()

# libmialgoengine_custom.so: the engine customization library (custom/engine_custom.cpp). Only
# GetInstance is exported. libcom.xiaomi.metadatautils: MiMetadata::find (the request settings
# handed to the pruner); libc++: the engine's std::map/std::set of disabled ports.
add_library(mialgoengine_custom SHARED "${MICAM_SOURCE_DIR}/custom/engine_custom.cpp")
set_target_properties(mialgoengine_custom PROPERTIES OUTPUT_NAME mialgoengine_custom)
target_link_options(mialgoengine_custom PRIVATE -Wl,-soname,libmialgoengine_custom.so
    "-Wl,--version-script=${MICAM_SOURCE_DIR}/custom/exports.map")
foreach(lib libcom.xiaomi.metadatautils liblog libc++)
    target_link_libraries(mialgoengine_custom PRIVATE "${MICAM_LINK_DIR}/${lib}.so")
endforeach()

# hyos_misys_service: a minimal Xiaomi IMiSysImpl confined to /data/vendor/camera (the HyperOS
# camera app copies the MIVI watermark layouts through it; service/misys_service.cpp).
add_executable(misys "${MICAM_SOURCE_DIR}/service/misys_service.cpp" "${MICAM_SOURCE_DIR}/service/misys_files.cpp")
set_target_properties(misys PROPERTIES OUTPUT_NAME hyos_misys_service)
foreach(lib libbinder_ndk liblog libc++)
    target_link_libraries(misys PRIVATE "${MICAM_LINK_DIR}/${lib}.so")
endforeach()
