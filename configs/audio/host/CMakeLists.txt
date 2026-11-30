# HyOS990: native build of hidl-gen, without Soong or Python.
# Sources and reference lists: AOSP Android.bp (Apache-2.0),
# system/tools/hidl, system/libbase and system/logging; original authorship preserved.
cmake_minimum_required(VERSION 3.16)
project(hyos_audio_host LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)
find_package(BISON REQUIRED)
find_package(FLEX REQUIRED)
find_package(OpenSSL REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(JSONCPP REQUIRED IMPORTED_TARGET jsoncpp)
set(S "${AUDIO_SOURCE_ROOT}")
set(H "${S}/system/tools/hidl")
include_directories("${S}/system/libbase/include" "${S}/system/logging/liblog/include"
    "${S}/system/core/libcutils/include" "${S}/system/core/libutils/include"
    "${S}/external/fmtlib/include")
set(LOG_SOURCES log_event_list.cpp log_event_write.cpp logger_name.cpp logger_read.cpp
    logger_write.cpp logprint.cpp properties.cpp)
list(TRANSFORM LOG_SOURCES PREPEND "${S}/system/logging/liblog/")
add_library(audio_host_log STATIC ${LOG_SOURCES})
target_compile_definitions(audio_host_log PRIVATE LIBLOG_LOG_TAG=1006 SNET_EVENT_LOG_TAG=1397638484)
set(BASE_SOURCES abi_compatibility.cpp chrono_utils.cpp cmsg.cpp file.cpp hex.cpp logging.cpp
    mapped_file.cpp parsebool.cpp parsenetaddress.cpp posix_strerror_r.cpp process.cpp
    properties.cpp stringprintf.cpp strings.cpp threads.cpp errors_unix.cpp)
list(TRANSFORM BASE_SOURCES PREPEND "${S}/system/libbase/")
add_library(audio_host_base STATIC ${BASE_SOURCES} "${S}/external/fmtlib/src/format.cc")
set_source_files_properties("${S}/system/libbase/hex.cpp" PROPERTIES COMPILE_OPTIONS "-include;cstdint")
target_link_libraries(audio_host_base PUBLIC audio_host_log pthread)
BISON_TARGET(HidlParser "${H}/hidl-gen_y.yy" "${CMAKE_CURRENT_BINARY_DIR}/hidl-gen_y.cpp"
    DEFINES_FILE "${CMAKE_CURRENT_BINARY_DIR}/hidl-gen_y.h")
FLEX_TARGET(HidlLexer "${H}/hidl-gen_l.ll" "${CMAKE_CURRENT_BINARY_DIR}/hidl-gen_l.cpp")
ADD_FLEX_BISON_DEPENDENCY(HidlLexer HidlParser)
file(GLOB HIDL_SOURCES "${H}/*.cpp" "${H}/utils/*.cpp" "${H}/host_utils/*.cpp" "${H}/hashing/*.cpp")
add_executable(hidl-gen ${HIDL_SOURCES} ${BISON_HidlParser_OUTPUTS} ${FLEX_HidlLexer_OUTPUTS})
target_include_directories(hidl-gen PRIVATE "${H}" "${CMAKE_CURRENT_BINARY_DIR}"
    "${H}/utils/include" "${H}/host_utils/include" "${H}/hashing/include"
    "${H}/utils/include/hidl-util" "${H}/host_utils/include/hidl-util"
    "${S}/system/libhwbinder/include")
target_compile_options(hidl-gen PRIVATE -Wno-deprecated-declarations
    "SHELL:-include cstdint" "SHELL:-include cstring" "SHELL:-include algorithm")
target_link_libraries(hidl-gen PRIVATE audio_host_base PkgConfig::JSONCPP OpenSSL::Crypto)
