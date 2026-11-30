# HyOS990: NDK build of the AOSP default boot control HAL (android.hardware.boot-service.default,
# hardware/interfaces boot/aidl/default) with libboot_control, libbootloader_message and libfstab
# compiled in, as the static_libs of its Android.bp. By At30c, GPL-3.0-or-later.
cmake_minimum_required(VERSION 3.22)
project(hyos990_bootctl CXX)
foreach(variable BOOTCTL_SOURCE_DIR BOOTCTL_GENERATED_DIR BOOTCTL_LINK_DIR BOOTCTL_INCLUDE_DIRS)
    if(NOT DEFINED ${variable})
        message(FATAL_ERROR "${variable} is required")
    endif()
endforeach()
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_EXTENSIONS ON)
set(CMAKE_SKIP_RPATH ON)
set(root "${BOOTCTL_SOURCE_DIR}")
# Vendor defaults of Soong plus libboot_control_defaults (-D_FILE_OFFSET_BITS=64) and the vendor
# variant of libfstab (-DNO_SKIP_MOUNT). Platform libc++ ABI of the VNDK libc++.so.
add_compile_definitions(BINDER_STABILITY_SUPPORT __ANDROID_VENDOR__ __ANDROID_VNDK__
    _LIBCPP_ABI_NAMESPACE=__1 _FILE_OFFSET_BITS=64 NO_SKIP_MOUNT
    # LineageOS board offset of the bootloader message in misc; 0 is the AOSP layout.
    BOARD_RECOVERY_BLDRMSG_OFFSET=0)
add_compile_options(-O2 -fno-rtti -fno-exceptions -Wall -Wno-unused-parameter)
add_link_options(-nostdlib++ -Wl,--as-needed -Wl,--no-undefined -Wl,--build-id=sha1)
file(GLOB_RECURSE AIDL_SOURCES "${BOOTCTL_GENERATED_DIR}/src/*.cpp")
add_executable(bootctl
    "${root}/hardware/interfaces/boot/aidl/default/main.cpp"
    "${root}/hardware/interfaces/boot/aidl/default/BootControl.cpp"
    "${root}/hardware/interfaces/boot/1.1/default/boot_control/libboot_control.cpp"
    "${root}/bootable/recovery/bootloader_message/bootloader_message.cpp"
    "${root}/system/core/fs_mgr/libfstab/fstab.cpp"
    "${root}/system/core/fs_mgr/libfstab/boot_config.cpp"
    "${root}/system/core/fs_mgr/libfstab/slotselect.cpp"
    ${AIDL_SOURCES})
set_target_properties(bootctl PROPERTIES OUTPUT_NAME android.hardware.boot-service.default)
target_include_directories(bootctl PRIVATE
    "${root}/hardware/interfaces/boot/aidl/default"
    "${root}/hardware/interfaces/boot/1.1/default/boot_control/include"
    "${root}/hardware/interfaces/boot/1.1/default/boot_control"
    "${root}/bootable/recovery/bootloader_message/include"
    "${root}/system/core/fs_mgr/libfstab"
    "${root}/system/core/fs_mgr/libfstab/include"
    "${root}/system/gsid/include"
    "${BOOTCTL_GENERATED_DIR}/include"
    ${BOOTCTL_INCLUDE_DIRS})
target_link_libraries(bootctl PRIVATE "${BOOTCTL_LINK_DIR}/libbinder_ndk.so"
    "${BOOTCTL_LINK_DIR}/libbase.so" "${BOOTCTL_LINK_DIR}/liblog.so" "${BOOTCTL_LINK_DIR}/libc++.so")
# android-15.0.0_r36 libbase pieces that the VNDK v30 libbase.so lacks (HexString, Tokenize and
# the posix_strerror_r wrapper strings.cpp needs),
# with their own headers; upstream links libbase statically.
add_library(libbase_extra OBJECT "${root}/system/libbase/hex.cpp" "${root}/system/libbase/strings.cpp"
    "${root}/system/libbase/posix_strerror_r.cpp")
target_include_directories(libbase_extra PRIVATE "${root}/system/libbase/include")
target_link_libraries(bootctl PRIVATE libbase_extra)
