// Copyright (c) 2026 At30c
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// HyOS990: the gralloc 4 backend of the AIDL graphics chain (22-23/12/2026).
//
// The LineageOS 24.0 nightlies of the Exynos 990 moved from the gralloc1 module (gralloc.universal990)
// to Arm's HIDL gralloc 4.0 (android.hardware.graphics.allocator@4.0-impl.so and
// android.hardware.graphics.mapper@4.0-impl.so). The Xiaomi MIVI camera core waits for the AIDL
// allocator and loads the Stable-C mapper it names, so the chain is rebuilt over those two HIDL
// implementations: the AIDL allocator V2 service (allocator4_service.cpp) and the Stable-C mapper
// (mapper4.cpp) both talk to this interface. hidl4_backend.cpp implements it over the Arm
// libraries loaded in the process (HIDL_FETCH_IMapper and HIDL_FETCH_IAllocator, the passthrough
// entry points), with the platform C++ ABI; the host test (tests/gralloc4_test.cpp) implements it
// with a fake, so the translation is checked on the PC.
//
// Every int32_t result is an android.hardware.graphics.mapper@4.0::Error value, which has the
// same numbers as AIMapper_Error. No HIDL type crosses this interface.

#include <cutils/native_handle.h>
#include <stddef.h>
#include <stdint.h>

#include <string>
#include <vector>

namespace hyos::gralloc4 {

enum Error : int32_t {
    kNone = 0,
    kBadDescriptor = 1,
    kBadBuffer = 2,
    kBadValue = 3,
    kNoResources = 5,
    kUnsupported = 7,
};

struct MetadataType {
    std::string name;
    int64_t value = 0;
};

// IMapper@4.0 BufferDescriptorInfo.
struct DescriptorInfo {
    std::string name;
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t layerCount = 0;
    int32_t format = 0;
    uint64_t usage = 0;
    uint64_t reservedSize = 0;
};

struct MetadataDescription {
    MetadataType type;
    std::string description;
    bool gettable = false;
    bool settable = false;
};

struct MetadataEntry {
    MetadataType type;
    std::vector<uint8_t> value;
};

class Backend {
  public:
    virtual ~Backend() = default;

    // Mapper.
    virtual int32_t importBuffer(const native_handle_t* raw, buffer_handle_t* imported) = 0;
    virtual int32_t freeBuffer(buffer_handle_t buffer) = 0;
    virtual int32_t transportSize(buffer_handle_t buffer, uint32_t* fds, uint32_t* ints) = 0;
    // acquireFence is borrowed (-1 for none): the caller keeps and closes it.
    virtual int32_t lock(buffer_handle_t buffer, uint64_t usage, int32_t left, int32_t top,
                         int32_t width, int32_t height, int acquireFence, void** data) = 0;
    // *releaseFence is a new descriptor owned by the caller, or -1.
    virtual int32_t unlock(buffer_handle_t buffer, int* releaseFence) = 0;
    virtual int32_t flush(buffer_handle_t buffer, int* releaseFence) = 0;
    virtual int32_t reread(buffer_handle_t buffer) = 0;
    // The value in the gralloc 4 encoding (MetadataType header, then the value), which is also the
    // Stable-C encoding.
    virtual int32_t get(buffer_handle_t buffer, const MetadataType& type, std::vector<uint8_t>* value) = 0;
    virtual int32_t set(buffer_handle_t buffer, const MetadataType& type, const uint8_t* value,
                        size_t size) = 0;
    virtual int32_t listSupported(std::vector<MetadataDescription>* types) = 0;
    virtual int32_t dumpBuffer(buffer_handle_t buffer, std::vector<MetadataEntry>* entries) = 0;
    virtual int32_t dumpBuffers(std::vector<std::vector<MetadataEntry>>* buffers) = 0;
    virtual int32_t reservedRegion(buffer_handle_t buffer, void** region, uint64_t* size) = 0;

    // Allocator (the service only). The handles are raw clones owned by the caller
    // (native_handle_close and native_handle_delete).
    virtual int32_t isSupported(const DescriptorInfo& info, bool* supported) = 0;
    virtual int32_t allocate(const DescriptorInfo& info, uint32_t count, uint32_t* stride,
                             std::vector<native_handle_t*>* buffers) = 0;
    // An IMapper@4.0 descriptor (AIDL allocator V1 callers).
    virtual int32_t allocateDescriptor(const std::vector<uint8_t>& descriptor, uint32_t count,
                                       uint32_t* stride, std::vector<native_handle_t*>* buffers) = 0;
};

// The backend over the Arm HIDL 4.0 libraries of the vendor (hidl4_backend.cpp), created once per
// process; withAllocator also loads the allocator. nullptr, with *error set, when they cannot be
// loaded.
Backend* hidl4Backend(bool withAllocator, const char** error);

}  // namespace hyos::gralloc4
