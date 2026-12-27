# HyOS990: android.hardware.camera.provider-service.samsung for the Exynos 9611 (modules/exynos9611/camera_provider),
# built by scripts/camera_provider_build.sh. Sources: the LineageOS Samsung AIDL camera provider, device and session
# classes, the AOSP camera common helpers (CameraModule and the session patched by the module's patches) and
# libaidlcommonsupport's NativeHandle.cpp; lists derived from their Android.bp files (Apache-2.0, authorship kept).
cmake_minimum_required(VERSION 3.16)
project(hyos_camera_provider LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_SKIP_RPATH ON)
add_compile_definitions(ANDROID __ANDROID_VENDOR__ _LIBCPP_ABI_NAMESPACE=__1 ${PROVIDER_DEFINES})
add_compile_options("SHELL:-include cmath" -O2 -fno-rtti -fno-exceptions -fvisibility=hidden -fvisibility-inlines-hidden
    -Wall -Wno-unused-parameter -Wno-unused-variable -Wno-unused-function -Wno-deprecated-declarations
    -Wno-unused-private-field -Wno-macro-redefined)
add_link_options(-nostdlib++ -Wl,--as-needed -Wl,--no-undefined -Wl,--build-id=sha1 -pie)
include_directories(${PROVIDER_INCLUDE_DIRS})

set(H "${PROVIDER_HW}")
set(S "${PROVIDER_SAMSUNG}")
add_executable(provider
    "${S}/aidl/camera/provider/service.cpp"
    "${S}/aidl/camera/provider/CameraProvider.cpp"
    "${PROVIDER_PATCHED_DIR}/CameraModule.cpp"
    "${H}/camera/common/default/CameraMetadata.cpp"
    "${H}/camera/common/default/VendorTagDescriptor.cpp"
    "${PROVIDER_PATCHED_DIR}/HandleImporter.cpp"
    "${H}/camera/common/default/SimpleThread.cpp"
    "${S}/aidl/camera/common/SamsungCameraModule.cpp"
    "${S}/aidl/camera/device/CameraDevice.cpp"
    "${PROVIDER_PATCHED_DIR}/CameraDeviceSession.cpp"
    "${S}/aidl/camera/device/convert.cpp"
    "${H}/common/support/NativeHandle.cpp")
# The patched session includes "CameraDeviceSession.h" from its own directory.
target_include_directories(provider PRIVATE "${S}/aidl/camera/device")
set_target_properties(provider PROPERTIES OUTPUT_NAME android.hardware.camera.provider-service.samsung)
foreach(lib android.hardware.camera.provider-V1-ndk android.hardware.camera.device-V1-ndk
        android.hardware.camera.common-V1-ndk android.hardware.common-V2-ndk android.hardware.common.fmq-V1-ndk
        android.hardware.graphics.common-V7-ndk libfmq libbase libcutils libutils libhardware libui libgralloctypes
        libhidlbase libcamera_metadata libbinder_ndk liblog libc++)
    target_link_libraries(provider PRIVATE "${PROVIDER_LINK_DIR}/${lib}.so")
endforeach()
target_link_libraries(provider PRIVATE dl)
