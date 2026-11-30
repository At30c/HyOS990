# HyOS990: adaptation of the build*.sh scripts by At30c (GPL-3.0-or-later).
cmake_minimum_required(VERSION 3.16)
project(hyos_graphics LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_SKIP_RPATH TRUE)
add_compile_definitions(BINDER_STABILITY_SUPPORT __ANDROID_VENDOR__)
set(S "${GRAPHICS_SOURCE_DIR}")
set(L "${GRAPHICS_LINK_DIR}")
include_directories("${S}/include" "${S}/src"
    "${BINDER_SOURCE_DIR}/include_cpp" "${BINDER_SOURCE_DIR}/include_ndk"
    "${BINDER_SOURCE_DIR}/include_platform")
add_compile_options(-O2 -fvisibility=hidden -Wall -Wextra -Werror
    -Wno-error=deprecated-declarations)
add_link_options(-Wl,--no-undefined -Wl,--build-id=sha1)
function(graphics_shared target name)
    add_library(${target} SHARED ${ARGN})
    set_target_properties(${target} PROPERTIES OUTPUT_NAME "${name}" PREFIX "" SUFFIX "")
endfunction()
set(BASE_LIBS "${L}/libhardware.so" "${L}/libcutils.so" "${L}/liblog.so" dl)
graphics_shared(compat libexynos990_graphics_compat.so "${S}/src/graphics_backend.cpp")
target_link_libraries(compat PRIVATE ${BASE_LIBS} -static-libstdc++)
graphics_shared(mapper mapper.exynos990_compat.so "${S}/src/mapper.cpp")
target_link_libraries(mapper PRIVATE compat ${BASE_LIBS} -static-libstdc++)
file(GLOB_RECURSE ALLOCATOR_SOURCES "${GRAPHICS_GENERATED_DIR}/allocator/src/*.cpp")
file(GLOB_RECURSE COMPOSER_SOURCES "${GRAPHICS_GENERATED_DIR}/composer/src/*.cpp")
# AIDL33 combines anonymous Binder flag enums in generated C++20 code.
set_source_files_properties(${ALLOCATOR_SOURCES} ${COMPOSER_SOURCES} PROPERTIES
    COMPILE_OPTIONS -Wno-deprecated-anon-enum-enum-conversion)
add_executable(allocator "${S}/src/allocator_service.cpp" ${ALLOCATOR_SOURCES})
target_include_directories(allocator PRIVATE "${GRAPHICS_GENERATED_DIR}/allocator/include")
set_target_properties(allocator PROPERTIES OUTPUT_NAME android.hardware.graphics.allocator-V2-service.exynos990)
target_link_libraries(allocator PRIVATE compat ${BASE_LIBS} "${L}/libbinder_ndk.so" -static-libstdc++)
graphics_shared(contract libexynos990_composer3_contract.so "${S}/src/composer3_contract.cpp"
    "${S}/src/hwc2_backend.cpp" "${S}/src/hwc2_backend_state.cpp" ${COMPOSER_SOURCES})
target_include_directories(contract PRIVATE "${GRAPHICS_GENERATED_DIR}/composer/include")
target_link_libraries(contract PRIVATE compat ${BASE_LIBS} "${L}/libbinder_ndk.so"
    "${L}/android.hardware.graphics.composer3-V5-ndk.so" -static-libstdc++)
graphics_shared(cxxshim libcomposer3_cxxshim.so "${S}/src/composer3_cxxshim.c")
target_link_options(cxxshim PRIVATE -nostdlib -nodefaultlibs)
add_executable(composer "${S}/src/composer3_service_main.cpp")
set_target_properties(composer PROPERTIES OUTPUT_NAME android.hardware.graphics.composer3-service.exynos990)
target_link_libraries(composer PRIVATE contract "${L}/libbinder_ndk.so" "${L}/liblog.so" dl -static-libstdc++)
