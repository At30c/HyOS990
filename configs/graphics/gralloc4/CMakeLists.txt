# HyOS990: the AIDL allocator V2 and the Stable-C mapper over Arm's HIDL gralloc 4.0 of the
# LineageOS vendor (modules/exynos990/graphics_aidl/src/gralloc4), by At30c, GPL-3.0-or-later.
# Built like the audio and gatekeeper HALs: the NDK clang with the platform libc++ ABI (__1),
# linked against the real libraries (the vendor libc++, libhidlbase, libutils, libcutils and the
# system LLNDK liblog and libbinder_ndk), because the HIDL callbacks are std::function objects that
# cross into the Arm libraries.
cmake_minimum_required(VERSION 3.16)
project(hyos_graphics_gralloc4 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_SKIP_RPATH TRUE)
set(S "${GRAPHICS_SOURCE_DIR}")
set(B "${HIDL_BASE_DIR}")
set(L "${GRAPHICS4_LINK_DIR}")
add_compile_definitions(BINDER_STABILITY_SUPPORT __ANDROID_VENDOR__ ANDROID _LIBCPP_ABI_NAMESPACE=__1)
include_directories("${S}/src" "${S}/include" "${HIDL_GENERATED_DIR}"
    "${B}/system/libhidl/base/include" "${B}/system/libhidl/transport/include"
    "${B}/system/libhwbinder/include" "${B}/system/libbase/include" "${B}/system/logging/liblog/include"
    "${B}/system/core/libcutils/include" "${B}/system/core/libutils/include"
    "${B}/system/core/libsystem/include" "${B}/system/libfmq/include" "${B}/system/libfmq/base"
    "${BINDER_SOURCE_DIR}/include_cpp" "${BINDER_SOURCE_DIR}/include_ndk" "${BINDER_SOURCE_DIR}/include_platform")
add_compile_options(-O2 -fvisibility=hidden -fno-rtti -fno-exceptions -Wall -Wextra)
add_link_options(-nostdlib++ -Wl,--no-undefined -Wl,--build-id=sha1)
set(OWN_SOURCES "${S}/src/gralloc4/mapper4.cpp" "${S}/src/gralloc4/hidl4_backend.cpp"
    "${S}/src/gralloc4/allocator4_service.cpp")
set_source_files_properties(${OWN_SOURCES} PROPERTIES COMPILE_OPTIONS -Werror)
set(HIDL_LIBS "${L}/libhidlbase.so" "${L}/libutils.so" "${L}/libcutils.so" "${L}/liblog.so" "${L}/libc++.so" dl)

add_library(mapper4 SHARED "${S}/src/gralloc4/mapper4.cpp" "${S}/src/gralloc4/hidl4_backend.cpp")
set_target_properties(mapper4 PROPERTIES OUTPUT_NAME mapper.exynos990_compat.so PREFIX "" SUFFIX "")
target_link_libraries(mapper4 PRIVATE ${HIDL_LIBS})

file(GLOB_RECURSE ALLOCATOR_SOURCES "${GRAPHICS_GENERATED_DIR}/allocator/src/*.cpp")
set_source_files_properties(${ALLOCATOR_SOURCES} PROPERTIES
    COMPILE_OPTIONS -Wno-deprecated-anon-enum-enum-conversion)
add_executable(allocator4 "${S}/src/gralloc4/allocator4_service.cpp" "${S}/src/gralloc4/hidl4_backend.cpp"
    ${ALLOCATOR_SOURCES})
target_include_directories(allocator4 PRIVATE "${GRAPHICS_GENERATED_DIR}/allocator/include")
set_target_properties(allocator4 PROPERTIES OUTPUT_NAME android.hardware.graphics.allocator-V2-service.exynos990)
target_link_libraries(allocator4 PRIVATE "${L}/libbinder_ndk.so" ${HIDL_LIBS})

# Device test (not installed): allocates through the AIDL allocator, imports with the installed
# Stable-C mapper and compares with Arm's mapper called directly (tests/gralloc4_check.cpp).
add_executable(gralloc4_check "${S}/tests/gralloc4_check.cpp" "${S}/src/gralloc4/hidl4_backend.cpp"
    ${ALLOCATOR_SOURCES})
target_include_directories(gralloc4_check PRIVATE "${GRAPHICS_GENERATED_DIR}/allocator/include")
set_target_properties(gralloc4_check PROPERTIES OUTPUT_NAME hyos_gralloc4_check)
target_link_libraries(gralloc4_check PRIVATE "${L}/libbinder_ndk.so" ${HIDL_LIBS})
