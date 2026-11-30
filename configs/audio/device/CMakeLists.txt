# HyOS990: ARM32 HIDL 6.0 audio. Lists derived from the AOSP Android.bp files
# (Apache-2.0); the original sources keep their authorship and license.
cmake_minimum_required(VERSION 3.16)
project(hyos_audio_device LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_SKIP_RPATH TRUE)
set(S "${AUDIO_SOURCE_ROOT}")
set(A "${S}/hardware/interfaces/audio")
set(L "${AUDIO_LINK_DIR}")
if(NOT AUDIO_DEVICE_SOURCE)
    set(AUDIO_DEVICE_SOURCE "${A}/core/all-versions/default/Device.cpp")
endif()
include_directories("${AUDIO_GENERATED_DIR}" "${A}/common/all-versions/default"
    "${A}/common/all-versions/default/include" "${A}/common/all-versions/util/include"
    "${A}/core/all-versions/default/include" "${A}/core/all-versions/default/util/include"
    "${A}/effect/all-versions/default" "${A}/effect/all-versions/default/util/include"
    "${S}/system/libhidl/base/include" "${S}/system/libhidl/transport/include"
    "${S}/system/libhidl/libhidlmemory/include" "${S}/system/libhwbinder/include"
    "${S}/system/libfmq/include" "${S}/system/libfmq/base" "${S}/system/libbase/include"
    "${S}/system/logging/liblog/include" "${S}/system/core/libcutils/include"
    "${S}/system/core/libutils/include" "${S}/system/core/libsystem/include"
    "${S}/system/media/audio/include" "${S}/system/media/audio_effects/include"
    "${S}/system/media/audio_utils/include" "${S}/hardware/libhardware/include"
    "${S}/frameworks/native/libs/binder/include" "${S}/frameworks/native/libs/binder/ndk/include_ndk"
    "${S}/frameworks/native/libs/binder/ndk/include_cpp" "${S}/frameworks/native/libs/nativebase/include"
    "${S}/frameworks/native/libs/binder/ndk/include_platform"
    "${S}/frameworks/av/media/libaudiofoundation/include" "${S}/frameworks/av/media/libaudioclient/include"
    "${S}/frameworks/av/media/libmedia/include" "${S}/frameworks/av/media/utils/include"
    "${S}/frameworks/av/media/libmediahelper/include" "${S}/frameworks/av/media/libeffects/factory/include"
    "${S}/system/memory/libmemunreachable/include" "${S}/external/fmtlib/include")
add_compile_definitions(__ANDROID_VENDOR__ ANDROID MAJOR_VERSION=6 MINOR_VERSION=0 _LIBCPP_ABI_NAMESPACE=__1)
add_compile_options(-fno-rtti -fno-exceptions "SHELL:-include cstdint"
    "SHELL:-include \"${A}/common/all-versions/util/include/common/all-versions/VersionMacro.h\"")
add_link_options(-nostdlib++ -Wl,--no-undefined -Wl,--build-id=sha1)
function(audio_library target soname)
    add_library(${target} SHARED ${ARGN})
    set_target_properties(${target} PROPERTIES OUTPUT_NAME "${soname}" PREFIX "" SUFFIX "")
    target_link_libraries(${target} PRIVATE "${L}/liblog.so" "${L}/libutils.so"
        "${L}/libhidlbase.so" "${L}/libc++.so")
endfunction()
audio_library(common_util android.hardware.audio.common-util.so "${A}/common/all-versions/default/EffectMap.cpp")
audio_library(common6_util android.hardware.audio.common@6.0-util.so
    "${A}/common/all-versions/default/HidlUtils.cpp" "${A}/common/all-versions/default/HidlUtilsCommon.cpp"
    "${A}/common/all-versions/default/UuidUtils.cpp")
target_link_libraries(common6_util PRIVATE common_util "${L}/android.hardware.audio.common@6.0.so")
audio_library(core6_util android.hardware.audio@6.0-util.so "${A}/core/all-versions/default/util/CoreUtils.cpp")
target_link_libraries(core6_util PRIVATE common6_util "${L}/android.hardware.audio@6.0.so" "${L}/android.hardware.audio.common@6.0.so")
audio_library(effect6_util android.hardware.audio.effect@6.0-util.so "${A}/effect/all-versions/default/util/EffectUtils.cpp")
target_link_libraries(effect6_util PRIVATE common6_util "${L}/android.hardware.audio.effect@6.0.so" "${L}/android.hardware.audio.common@6.0.so")
set(CORE_SOURCES DevicesFactory.cpp ParametersUtil.cpp PrimaryDevice.cpp Stream.cpp StreamIn.cpp StreamOut.cpp)
list(TRANSFORM CORE_SOURCES PREPEND "${A}/core/all-versions/default/")
audio_library(core6_impl android.hardware.audio@6.0-impl.so "${AUDIO_DEVICE_SOURCE}" ${CORE_SOURCES} "${S}/system/libfmq/FmqInternal.cpp")
target_link_libraries(core6_impl PRIVATE core6_util common6_util common_util "${L}/libbase.so" "${L}/libcutils.so"
    "${L}/libfmq.so" "${L}/libhardware.so" "${L}/libmedia_helper.so"
    "${L}/libaudiofoundation.so" "${L}/libmemunreachable.so"
    "${L}/android.hardware.audio@6.0.so" "${L}/android.hardware.audio.common@6.0.so")
set(EFFECT_SOURCES AcousticEchoCancelerEffect.cpp AudioBufferManager.cpp AutomaticGainControlEffect.cpp
    BassBoostEffect.cpp DownmixEffect.cpp Effect.cpp EffectsFactory.cpp EnvironmentalReverbEffect.cpp
    EqualizerEffect.cpp LoudnessEnhancerEffect.cpp NoiseSuppressionEffect.cpp PresetReverbEffect.cpp
    VirtualizerEffect.cpp VisualizerEffect.cpp)
list(TRANSFORM EFFECT_SOURCES PREPEND "${A}/effect/all-versions/default/")
audio_library(effect6_impl android.hardware.audio.effect@6.0-impl.so ${EFFECT_SOURCES} "${S}/system/libfmq/FmqInternal.cpp")
set_source_files_properties("${S}/system/libfmq/FmqInternal.cpp" PROPERTIES COMPILE_OPTIONS "-fvisibility=hidden")
target_link_libraries(effect6_impl PRIVATE effect6_util common6_util common_util "${L}/libaudioutils.so" "${L}/libbase.so"
    "${L}/libcutils.so" "${L}/libeffects.so" "${L}/libfmq.so" "${L}/libhidlmemory.so"
    "${L}/android.hidl.memory@1.0.so" "${L}/android.hardware.audio.effect@6.0.so"
    "${L}/android.hardware.audio.common@6.0.so")
if(NOT AUDIO_SERVICE_SOURCE)
    message(FATAL_ERROR "Provide the service.cpp prepared by the audio build script")
endif()
add_executable(audio_service "${AUDIO_SERVICE_SOURCE}")
set_target_properties(audio_service PROPERTIES OUTPUT_NAME android.hardware.audio.service)
target_link_libraries(audio_service PRIVATE "${L}/libbinder.so" "${L}/libcutils.so"
    "${L}/libhidlbase.so" "${L}/libhardware.so" "${L}/libutils.so" "${L}/liblog.so" "${L}/libc++.so")
