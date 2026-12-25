# HyOS990: libhyos_secure_camera.so (modules/exynos990/seccam), built by scripts/seccam_build.sh.
# Sources: modules/exynos990/seccam/src, the LineageOS Samsung AIDL camera device classes, the AOSP camera
# common helpers (CameraModule patched by modules/exynos990/seccam/patches) and libaidlcommonsupport's
# NativeHandle.cpp; lists derived from their Android.bp files (Apache-2.0, authorship kept).
cmake_minimum_required(VERSION 3.16)
project(hyos_seccam LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_SKIP_RPATH ON)
add_compile_definitions(ANDROID __ANDROID_VENDOR__ _LIBCPP_ABI_NAMESPACE=__1 CAMERA_64BIT_USAGE)
add_compile_options("SHELL:-include cmath" -O2 -fno-rtti -fno-exceptions -fvisibility=hidden -fvisibility-inlines-hidden
    -Wall -Wno-unused-parameter -Wno-unused-variable -Wno-unused-function -Wno-deprecated-declarations
    -Wno-unused-private-field -Wno-macro-redefined)
add_link_options(-nostdlib++ -Wl,--as-needed -Wl,--no-undefined -Wl,--build-id=sha1)
include_directories(${SECCAM_INCLUDE_DIRS})

set(H "${SECCAM_HW}")
set(S "${SECCAM_SAMSUNG}")
add_library(seccam SHARED
    "${SECCAM_SOURCE_DIR}/src/secure_provider.cpp"
    "${SECCAM_PATCHED_DIR}/CameraModule.cpp"
    "${H}/camera/common/default/CameraMetadata.cpp"
    "${H}/camera/common/default/VendorTagDescriptor.cpp"
    "${SECCAM_PATCHED_DIR}/HandleImporter.cpp"
    "${H}/camera/common/default/SimpleThread.cpp"
    "${S}/aidl/camera/common/SamsungCameraModule.cpp"
    "${S}/aidl/camera/device/CameraDevice.cpp"
    "${SECCAM_PATCHED_DIR}/CameraDeviceSession.cpp"
    "${S}/aidl/camera/device/convert.cpp"
    "${H}/common/support/NativeHandle.cpp")
# The patched session (patches/0003) includes "CameraDeviceSession.h" from its own directory.
target_include_directories(seccam PRIVATE "${S}/aidl/camera/device")
set_target_properties(seccam PROPERTIES OUTPUT_NAME hyos_secure_camera)
target_link_options(seccam PRIVATE -Wl,-soname,libhyos_secure_camera.so)
foreach(lib android.hardware.camera.provider-V2-ndk android.hardware.camera.device-V2-ndk
        android.hardware.camera.common-V1-ndk android.hardware.common-V2-ndk android.hardware.common.fmq-V1-ndk
        android.hardware.graphics.common-V7-ndk libfmq libbase libcutils libutils libhardware libui
        libcamera_metadata libbinder_ndk liblog libc++)
    target_link_libraries(seccam PRIVATE "${SECCAM_LINK_DIR}/${lib}.so")
endforeach()
target_link_libraries(seccam PRIVATE dl)
