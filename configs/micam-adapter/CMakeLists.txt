# HyOS990: NDK build of the Exynos MIVI adapter (modules/exynos990/micam_adapter): the platform
# library libmicamera_adapter.so of the Xiaomi MIVI camera framework and the provider service.
# Linked against the platform libc++ ABI (std::__1) of the port vendor. By At30c, GPL-3.0-or-later.
cmake_minimum_required(VERSION 3.22)
project(hyos990_micam_adapter CXX)
foreach(variable MICAM_SOURCE_DIR MICAM_FUSION_DIR MICAM_LINK_DIR MICAM_INCLUDE_DIRS)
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
    "${MICAM_SOURCE_DIR}/src/hwscaler.cpp"
    "${MICAM_SOURCE_DIR}/src/metadata.cpp"
    "${MICAM_SOURCE_DIR}/src/provider.cpp"
    "${MICAM_SOURCE_DIR}/src/record_format.cpp"
    "${MICAM_SOURCE_DIR}/src/session.cpp"
    "${MICAM_SOURCE_DIR}/src/tags.cpp"
    "${MICAM_SOURCE_DIR}/src/yuv_copy.cpp")
set_target_properties(micamera_adapter PROPERTIES OUTPUT_NAME micamera_adapter)
target_link_options(micamera_adapter PRIVATE -Wl,-soname,libmicamera_adapter.so)
# libcom.xiaomi.metadatautils (rodin): MiMetadata. libhardware, libcutils (port vendor): gralloc import.
# libnativewindow: the anchor preview buffers of the seamless zoom camera (src/session.cpp).
foreach(lib libcom.xiaomi.metadatautils libhardware libcutils libcamera_metadata libnativewindow liblog libc++)
    target_link_libraries(micamera_adapter PRIVATE "${MICAM_LINK_DIR}/${lib}.so")
endforeach()
target_link_libraries(micamera_adapter PRIVATE dl)

add_executable(service "${MICAM_SOURCE_DIR}/service/main.cpp"
    "${MICAM_SOURCE_DIR}/service/jpeg_compat.cpp"
    "${MICAM_SOURCE_DIR}/src/hwjpeg.cpp"
    "${MICAM_SOURCE_DIR}/service/mapper_compat.cpp"
    "${MICAM_SOURCE_DIR}/service/nezha_compat.cpp"
    "${MICAM_SOURCE_DIR}/service/processgroup_compat.cpp"
    "${MICAM_SOURCE_DIR}/service/scaler.cpp"
    "${MICAM_SOURCE_DIR}/service/swflip_compat.cpp"
    "${MICAM_SOURCE_DIR}/service/copy_compat.cpp"
    "${MICAM_SOURCE_DIR}/service/dmabufheap_compat.cpp"
    "${MICAM_SOURCE_DIR}/service/streambuffer_compat.cpp"
    "${MICAM_SOURCE_DIR}/src/hwscaler.cpp"
    "${MICAM_SOURCE_DIR}/service/camera_manager_test.cpp")
# Test only: catches the exception of the interposed getCameraDevice (camera_manager_test.cpp).
set_source_files_properties("${MICAM_SOURCE_DIR}/service/camera_manager_test.cpp" PROPERTIES
    COMPILE_OPTIONS "-fexceptions")
set_target_properties(service PROPERTIES OUTPUT_NAME hyos_micam_service)
# The nezha entry points missing from rodin's helper libraries (service/nezha_compat.cpp): the
# nezha portrait plugins import them, so the executable exports them like SetTaskProfiles.
set(NEZHA_COMPAT_SYMBOLS
    _ZN7midebug21gMiCamOfflineLogGroupE
    _ZN7midebug21gMiCamOfflineLogLevelE
    _ZN7midebug3Log18catchLogEncryptLogEjPKciS2_cS2_z
    _ZN7mialgo211PluginUtils25printAndroidAndOfflineLogEiPKcS2_z
    _ZN7mialgo211PluginUtils10dumpToFileEPKcPNS_13MiImageBufferEPNSt3__112basic_stringIcNS5_11char_traitsIcEENS5_9allocatorIcEEEE
    _ZN7mialgo211PluginUtils22generateJsonFileOfDumpENSt3__112basic_stringIcNS1_11char_traitsIcEENS1_9allocatorIcEEEERNS1_3mapIjNS1_6vectorIS7_NS5_IS7_EEEENS1_4lessIjEENS5_INS1_4pairIKjSB_EEEEEEjjP9MiaParamsP10CreateInfoP14PreProcessInfoP18ProcessRequestInfo
    _ZN7mialgo221PluginPerfLockManagerC1EjNS_14Perf_Lock_AlgoEb
    _ZN7mialgo221PluginPerfLockManagerD1Ev
    _ZN8DFXEventC1E12DFXErrorCode
    _ZN8DFXEventD1Ev
    _ZN8DFXEvent15setErrorPictureENSt3__112basic_stringIcNS0_11char_traitsIcEENS0_9allocatorIcEEEE
    _ZN8DFXEvent16setSkynetMessageENSt3__112basic_stringIcNS0_11char_traitsIcEENS0_9allocatorIcEEEE
    _ZN8DFXEvent9putStringERKNSt3__112basic_stringIcNS0_11char_traitsIcEENS0_9allocatorIcEEEES8_b
    _ZN9CameraDFX11GetExifInfoENSt3__112basic_stringIcNS0_11char_traitsIcEENS0_9allocatorIcEEEE
    _ZN9CameraDFX11ReportToDFXE12DFXErrorCodei
    _ZN9CameraDFX11ReportToDFXER8DFXEventi)
set(NEZHA_COMPAT_EXPORTS)
foreach(symbol ${NEZHA_COMPAT_SYMBOLS})
    list(APPEND NEZHA_COMPAT_EXPORTS "-Wl,--export-dynamic-symbol=${symbol}")
endforeach()
# The GraphicBufferMapper entry points of service/mapper_compat.cpp (the MIVI core and engine query
# raw handles, which the HIDL mapper 4.0 of the LineageOS vendor of 19/12/2026 refuses).
set(MAPPER_COMPAT_SYMBOLS
    _ZN7android19GraphicBufferMapper17getAllocationSizeEPK13native_handlePm
    _ZN7android19GraphicBufferMapper8getWidthEPK13native_handlePm
    _ZN7android19GraphicBufferMapper9getHeightEPK13native_handlePm
    _ZN7android19GraphicBufferMapper15getPlaneLayoutsEPK13native_handlePNSt3__16vectorIN4aidl7android8hardware8graphics6common11PlaneLayoutENS4_9allocatorISB_EEEE
    _ZN7android19GraphicBufferMapper4lockEPK13native_handlejRKNS_4RectEPPv
    _ZN7android19GraphicBufferMapper6unlockEPK13native_handlePNS_4base14unique_fd_implINS4_13DefaultCloserEEE)
set(MAPPER_COMPAT_EXPORTS)
foreach(symbol ${MAPPER_COMPAT_SYMBOLS})
    list(APPEND MAPPER_COMPAT_EXPORTS "-Wl,--export-dynamic-symbol=${symbol}")
endforeach()
# The libjpeg entry points of service/jpeg_compat.cpp: the photo JPEG of rodin's swjpegencode goes to
# the Exynos hardware encoder (src/hwjpeg.cpp); the rest stays on the vendor libjpeg.so.
set(JPEG_COMPAT_SYMBOLS jpeg_start_compress jpeg_write_raw_data jpeg_finish_compress jpeg_abort_compress
    jpeg_destroy_compress)
set(JPEG_COMPAT_EXPORTS)
foreach(symbol ${JPEG_COMPAT_SYMBOLS})
    list(APPEND JPEG_COMPAT_EXPORTS "-Wl,--export-dynamic-symbol=${symbol}")
endforeach()
# The rodin provider library pulls in the whole MIVI stack, which is not a link input.
# SetTaskProfiles: the rodin libprocessgroup entry point, exported for libcameraopt.
# libui: rodin's, from /vendor/lib64/mivi (RUNPATH), as the first NEEDED. The MIVI core was built
# with its GraphicBuffer layout: it allocates 256 bytes per GraphicBuffer, and the LineageOS
# libui uses more (04/12/2026: heap overrun, crash in ~GraphicBuffer). The linker loads one
# libui.so per soname, so the whole process (core, adapter, Samsung HAL) uses this one.
target_link_options(service PRIVATE -Wl,--allow-shlib-undefined
    -Wl,--export-dynamic-symbol=SetTaskProfiles
    -Wl,--export-dynamic-symbol=hyos_mapper_nv12m_chroma
    ${MAPPER_COMPAT_EXPORTS}
    ${JPEG_COMPAT_EXPORTS}
    -Wl,--export-dynamic-symbol=hyos_micam_resize
    -Wl,--export-dynamic-symbol=hyos_ion_alloc
    # rodin's swflip mirror on the MSCL (service/swflip_compat.cpp): MiSwFlipPlugin::process.
    -Wl,--export-dynamic-symbol=_ZN14MiSwFlipPlugin7processEPN7mialgo213MiImageBufferES2_i
    # The copies between the photo nodes on the MSCL (service/copy_compat.cpp): PluginUtils::miCopyBuffer.
    -Wl,--export-dynamic-symbol=_ZN7mialgo211PluginUtils12miCopyBufferEPNS_13MiImageBufferES2_
    # The MIVI stack's DMA-BUF heap allocations on the legacy ION (service/dmabufheap_compat.cpp).
    -Wl,--export-dynamic-symbol=DmabufHeapAllocSystem
    -Wl,--export-dynamic-symbol=DmabufHeapAlloc
    # The core's copies between stream buffers by layout (service/streambuffer_compat.cpp).
    -Wl,--export-dynamic-symbol=_ZN5mihal18StreamBufferWraper23copyFromIdenticalFormatERKS0_NSt3__110shared_ptrI10MiMetadataEE
    -Wl,--export-dynamic-symbol=_ZNK5mihal13CameraManager15getCameraDeviceEi
    -Wl,--export-dynamic-symbol=_ZZN7mialgo215MiaPlatformInfo11getInstanceEvE8instance
    -Wl,--export-dynamic-symbol=_ZGVZN7mialgo215MiaPlatformInfo11getInstanceEvE8instance
    ${NEZHA_COMPAT_EXPORTS} -Wl,--no-as-needed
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

# Device test of the MSCL hardware scaler client (tests/mscl_test.cpp, src/hwscaler.cpp): test kit only.
add_executable(mscl_test "${MICAM_SOURCE_DIR}/tests/mscl_test.cpp" "${MICAM_SOURCE_DIR}/src/hwscaler.cpp")
set_target_properties(mscl_test PROPERTIES OUTPUT_NAME hyos_mscl_test)
foreach(lib libnativewindow liblog libc++)
    target_link_libraries(mscl_test PRIVATE "${MICAM_LINK_DIR}/${lib}.so")
endforeach()

# Device test of the GDC warp client (tests/gdc_test.cpp, src/hwgdc.cpp): test kit only.
add_executable(gdc_test "${MICAM_SOURCE_DIR}/tests/gdc_test.cpp" "${MICAM_SOURCE_DIR}/src/hwgdc.cpp")
set_target_properties(gdc_test PROPERTIES OUTPUT_NAME hyos_gdc_test)
foreach(lib libnativewindow liblog libc++)
    target_link_libraries(gdc_test PRIVATE "${MICAM_LINK_DIR}/${lib}.so")
endforeach()

# Device test of the SMFC hardware JPEG client against libjpeg (tests/smfc_test.cpp, src/hwjpeg.cpp):
# test kit only. Links the vendor libjpeg.so (encode and decode for the comparison).
add_executable(smfc_test "${MICAM_SOURCE_DIR}/tests/smfc_test.cpp" "${MICAM_SOURCE_DIR}/src/hwjpeg.cpp")
set_target_properties(smfc_test PROPERTIES OUTPUT_NAME hyos_smfc_test)
foreach(lib libjpeg liblog libc++)
    target_link_libraries(smfc_test PRIVATE "${MICAM_LINK_DIR}/${lib}.so")
endforeach()

# Device test of the RAW to YUV development on the GPU and the CPU (tests/raw2yuv_tool.cpp,
# plugins/hwproc/raw2yuv*): test kit only. OpenCL is loaded at run time (dl), not linked.
add_executable(raw2yuv_tool "${MICAM_SOURCE_DIR}/tests/raw2yuv_tool.cpp"
    "${MICAM_SOURCE_DIR}/plugins/hwproc/raw2yuv_cpu.cpp" "${MICAM_SOURCE_DIR}/plugins/hwproc/raw2yuv_cl.cpp"
    "${MICAM_SOURCE_DIR}/plugins/hwproc/localtone.cpp")
set_target_properties(raw2yuv_tool PROPERTIES OUTPUT_NAME hyos_raw2yuv)
target_compile_options(raw2yuv_tool PRIVATE -O3)
target_link_libraries(raw2yuv_tool PRIVATE "${MICAM_LINK_DIR}/libc++.so" dl)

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

# The GPU MFNR kernels (plugins/hwproc/mfnr_kernels.cl) as a C++ string for mfnr_cl.cpp, written at
# configure time (only when they change); the host test compiles the same file as C++.
file(READ "${MICAM_SOURCE_DIR}/plugins/hwproc/mfnr_kernels.cl" MFNR_KERNELS)
file(CONFIGURE OUTPUT "${CMAKE_BINARY_DIR}/generated/mfnr_kernels_cl.h" CONTENT
    "// Generated by configs/micam-adapter/CMakeLists.txt from plugins/hwproc/mfnr_kernels.cl.\nconst char kMfnrKernels[] = R\"MFNRCL(${MFNR_KERNELS})MFNRCL\";\n" @ONLY)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${MICAM_SOURCE_DIR}/plugins/hwproc/mfnr_kernels.cl")

# com.xiaomi.plugin.hwproc.so: our CPU replacement of rodin's MediaTek hwproc engine plugin, the
# multi-frame noise reduction of the photo graphs, the RAW16 burst merge of the super night node
# and the RAW16 development of the Raw2Yuv nodes (plugins/hwproc). Only miviconnect is exported;
# libcom.xiaomi.pluginutils (rodin): ProviderManager::add and the provider constants;
# libcom.xiaomi.metadatautils: MiMetadata::find (the frame metadata); dl: the vendor
# libOpenCL.so, opened at run time.
add_library(hwproc_plugin SHARED "${MICAM_SOURCE_DIR}/plugins/hwproc/plugin.cpp"
    "${MICAM_SOURCE_DIR}/plugins/hwproc/mfnr.cpp" "${MICAM_SOURCE_DIR}/plugins/hwproc/mfnr_cl.cpp"
    "${MICAM_SOURCE_DIR}/plugins/hwproc/raw2yuv_cpu.cpp"
    "${MICAM_SOURCE_DIR}/plugins/hwproc/raw2yuv_cl.cpp" "${MICAM_SOURCE_DIR}/plugins/hwproc/rawmerge.cpp"
    "${MICAM_SOURCE_DIR}/plugins/hwproc/localtone.cpp" "${MICAM_SOURCE_DIR}/plugins/hwproc/rawsr.cpp"
    "${MICAM_SOURCE_DIR}/plugins/hwproc/yuvtone.cpp" "${MICAM_SOURCE_DIR}/src/hwgdc.cpp")
set_target_properties(hwproc_plugin PROPERTIES PREFIX "" OUTPUT_NAME com.xiaomi.plugin.hwproc)
target_include_directories(hwproc_plugin PRIVATE "${CMAKE_BINARY_DIR}/generated")
target_compile_options(hwproc_plugin PRIVATE -O3)
target_link_options(hwproc_plugin PRIVATE -Wl,-soname,com.xiaomi.plugin.hwproc.so
    "-Wl,--version-script=${MICAM_SOURCE_DIR}/plugins/hwproc/exports.map")
foreach(lib libcom.xiaomi.pluginutils libcom.xiaomi.metadatautils liblog libc++)
    target_link_libraries(hwproc_plugin PRIVATE "${MICAM_LINK_DIR}/${lib}.so")
endforeach()
target_link_libraries(hwproc_plugin PRIVATE dl)

# Device test of the GPU MFNR against the CPU on a synthetic burst (tests/mfnr_tool.cpp): test kit only.
add_executable(mfnr_tool "${MICAM_SOURCE_DIR}/tests/mfnr_tool.cpp" "${MICAM_SOURCE_DIR}/plugins/hwproc/mfnr.cpp"
    "${MICAM_SOURCE_DIR}/plugins/hwproc/mfnr_cl.cpp")
set_target_properties(mfnr_tool PROPERTIES OUTPUT_NAME hyos_mfnr)
target_include_directories(mfnr_tool PRIVATE "${CMAKE_BINARY_DIR}/generated")
target_compile_options(mfnr_tool PRIVATE -O3)
target_link_libraries(mfnr_tool PRIVATE "${MICAM_LINK_DIR}/libc++.so" dl)

# com.xiaomi.plugin.capbokeh.so and com.xiaomi.plugin.capdepth.so: the rear portrait nodes with
# rodin's plugin ABI (plugins/portrait; nezha's builds have the Qualcomm engine's). capbokeh opens
# nezha's libmiphone_capture_bokeh.so and capdepth nezha's libmiphone_capture_depth.so at run time
# (dl); capdepth hands its parameters as nlohmann JSON (header only, no exceptions: JSON_NOEXCEPTION).
# Only miviconnect is exported.
foreach(portrait capbokeh capdepth)
    add_library(${portrait}_plugin SHARED "${MICAM_SOURCE_DIR}/plugins/portrait/${portrait}.cpp")
    set_target_properties(${portrait}_plugin PROPERTIES PREFIX "" OUTPUT_NAME com.xiaomi.plugin.${portrait})
    target_compile_options(${portrait}_plugin PRIVATE -O2)
    target_link_options(${portrait}_plugin PRIVATE -Wl,-soname,com.xiaomi.plugin.${portrait}.so
        "-Wl,--version-script=${MICAM_SOURCE_DIR}/plugins/portrait/exports.map")
    foreach(lib libcom.xiaomi.pluginutils liblog libc++)
        target_link_libraries(${portrait}_plugin PRIVATE "${MICAM_LINK_DIR}/${lib}.so")
    endforeach()
    target_link_libraries(${portrait}_plugin PRIVATE dl)
endforeach()
target_compile_definitions(capdepth_plugin PRIVATE JSON_NOEXCEPTION)

# libneuron_runtime.8.so: a pass-through stand-in for the MediaTek Neuron runtime that rodin's
# ArcSoft super night opens for its NPU stages (plugins/neuron). Test kit only; only the
# NeuronRuntime_* entry points are exported.
add_library(neuron_passthrough SHARED "${MICAM_SOURCE_DIR}/plugins/neuron/neuron_passthrough.cpp")
set_target_properties(neuron_passthrough PROPERTIES OUTPUT_NAME neuron_runtime.8)
target_link_options(neuron_passthrough PRIVATE -Wl,-soname,libneuron_runtime.8.so
    "-Wl,--version-script=${MICAM_SOURCE_DIR}/plugins/neuron/exports.map")
foreach(lib liblog libc++)
    target_link_libraries(neuron_passthrough PRIVATE "${MICAM_LINK_DIR}/${lib}.so")
endforeach()

# libhyos_nezha.so: the adapter in nezha's layout (nezha/nezha_adapter.cpp) for nezha's portrait
# plugins (the dual calibration), installed as /odm/lib64/libhyos_nezha.so; scripts/micam_stack.sh
# points their /odm/lib64/libmicamera_adapter.so path at it. Only GetInstance is exported; it
# reaches our main adapter at run time (dl), not at link time.
add_library(nezha_adapter SHARED "${MICAM_SOURCE_DIR}/nezha/nezha_adapter.cpp")
set_target_properties(nezha_adapter PROPERTIES OUTPUT_NAME hyos_nezha)
target_link_options(nezha_adapter PRIVATE -Wl,-soname,libhyos_nezha.so)
foreach(lib liblog libc++)
    target_link_libraries(nezha_adapter PRIVATE "${MICAM_LINK_DIR}/${lib}.so")
endforeach()
target_link_libraries(nezha_adapter PRIVATE dl)

# Empty libmtkcam_metadata.so and libgralloc_extra.so (stubs/empty.cpp): DT_NEEDED of rodin's RAW
# plugins, which import nothing from them.
foreach(stub mtkcam_metadata gralloc_extra)
    add_library(stub_${stub} SHARED "${MICAM_SOURCE_DIR}/stubs/empty.cpp")
    set_target_properties(stub_${stub} PROPERTIES OUTPUT_NAME ${stub})
    target_link_options(stub_${stub} PRIVATE -nostdlib++ -Wl,-soname,lib${stub}.so)
endforeach()
# libtriplepreview_interface.so and libtriplecapture_interface.so: our pass-through for the Samsung
# triple fusion UniPlugins (modules/exynos990/camera/fusion, one source, FUSION_NAME per library).
# The Exynos HAL loads them for the seamless zoom camera 20, framework camera 0; the LineageOS
# vendor lacks them, and without them the HAL fails the first request of camera 20 and the rear
# camera never gives a frame (11/12/2026, 14/12/2026). Built by hand into the test kit until
# 14/12/2026. Only create_plugin_handle is exported.
foreach(fusion preview capture)
    add_library(fusion_${fusion} SHARED "${MICAM_FUSION_DIR}/fusion_plugin.cpp")
    set_target_properties(fusion_${fusion} PROPERTIES OUTPUT_NAME triple${fusion}_interface)
    target_link_options(fusion_${fusion} PRIVATE -Wl,-soname,libtriple${fusion}_interface.so)
    foreach(lib liblog libc++)
        target_link_libraries(fusion_${fusion} PRIVATE "${MICAM_LINK_DIR}/${lib}.so")
    endforeach()
    target_link_libraries(fusion_${fusion} PRIVATE dl)
endforeach()
target_compile_definitions(fusion_preview PRIVATE "FUSION_NAME=\"TriplePreviewPlugin\"")
target_compile_definitions(fusion_capture PRIVATE "FUSION_NAME=\"TripleCapturePlugin\"")
