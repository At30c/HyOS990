// Copyright (c) 2026 At30c
// SPDX-License-Identifier: GPL-3.0-or-later
//
// HyOS990: the Stable-C mapper (AIMapper version 5, mapper.exynos990_compat.so) over Arm's HIDL
// mapper 4.0 of the LineageOS gralloc 4 vendor (backend4.h). Every call goes to the Arm mapper
// with the same meaning; the metadata bytes pass through (the gralloc 4 encoding is the Stable-C
// one). What this layer adds:
// - STRIDE (a StandardMetadataType gralloc 4 does not know) from the first plane of PLANE_LAYOUTS;
// - read-only queries and metadata writes on a raw handle that was not imported here go through a
//   temporary import (the Xiaomi MIVI camera engine asks the size and layout of buffers it never
//   imported, as with the gralloc1 mapper.cpp);
// - ALLOCATION_SIZE is at most the size of the DMA-BUF in data[0] (the MIVI engine maps data[0]
//   with that length; multi-fd buffers such as the Exynos NV12M keep only the luma there);
// - lock with an all-zero region locks the whole buffer, and the acquire fence is always closed
//   (AIMapper owns it, the HIDL mapper borrows it).
// By At30c, GPL-3.0-or-later. The AIMapper header is AOSP's (Apache-2.0).

#include <android/hardware/graphics/mapper/IMapper.h>
#include <errno.h>
#include <poll.h>
#include <string.h>
#include <sys/types.h>
#include <unistd.h>

#include <deque>
#include <mutex>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

#include "gralloc4/backend4.h"
#include "gralloc4/metadata4.h"

extern "C" int __android_log_print(int priority, const char* tag, const char* format, ...);
#define LOGE(...) __android_log_print(6, "HyosMapper4", __VA_ARGS__)
#define LOGW(...) __android_log_print(5, "HyosMapper4", __VA_ARGS__)

namespace hyos::gralloc4 {

namespace {

Backend* gTestBackend = nullptr;

Backend* backend() {
    if (gTestBackend) return gTestBackend;
    static Backend* const loaded = [] {
        const char* error = nullptr;
        Backend* b = hidl4Backend(false, &error);
        if (!b) LOGE("Arm mapper 4.0 not loaded: %s", error ? error : "unknown");
        return b;
    }();
    return loaded;
}

std::mutex gImportedLock;
std::unordered_set<const native_handle_t*> gImported;

bool tracked(buffer_handle_t buffer) {
    std::lock_guard<std::mutex> lock(gImportedLock);
    return gImported.count(buffer) != 0;
}

bool plausibleHandle(const native_handle_t* h) {
    return h && h->version == static_cast<int>(sizeof(native_handle_t)) && h->numFds >= 0 &&
           h->numInts >= 0 && h->numFds + h->numInts <= 1024;
}

AIMapper_Error mapperError(int32_t e) { return static_cast<AIMapper_Error>(e); }

// Runs fn on the buffer; when the Arm mapper refuses a handle that was not imported here, runs it
// again on a temporary import of that handle.
template <typename Fn>
int32_t onBuffer(Backend* b, buffer_handle_t buffer, Fn&& fn) {
    int32_t e = fn(buffer);
    if (e != kBadBuffer || tracked(buffer) || !plausibleHandle(buffer)) return e;
    buffer_handle_t temporary = nullptr;
    if (b->importBuffer(buffer, &temporary) != kNone || !temporary) return e;
    e = fn(temporary);
    b->freeBuffer(temporary);
    return e;
}

int32_t getValue(Backend* b, buffer_handle_t buffer, const MetadataType& type, std::vector<uint8_t>* value) {
    return onBuffer(b, buffer, [&](buffer_handle_t h) {
        value->clear();
        return b->get(h, type, value);
    });
}

int32_t copyOut(const std::vector<uint8_t>& value, void* destination, size_t size) {
    if (value.size() > static_cast<size_t>(INT32_MAX)) return -AIMAPPER_ERROR_NO_RESOURCES;
    if (destination && value.size() <= size) memcpy(destination, value.data(), value.size());
    return static_cast<int32_t>(value.size());
}

void limitAllocationSize(buffer_handle_t buffer, std::vector<uint8_t>* value) {
    uint64_t size = 0;
    if (buffer->numFds < 1 || !decodeStandardInteger(*value, kAllocationSize, &size)) return;
    const off_t end = lseek(buffer->data[0], 0, SEEK_END);
    if (end > 0 && static_cast<uint64_t>(end) < size)
        *value = encodeStandardInteger(kAllocationSize, static_cast<uint64_t>(end));
}

AIMapper_Error importBuffer(const native_handle_t* handle, buffer_handle_t* out) {
    if (!out) return AIMAPPER_ERROR_BAD_VALUE;
    *out = nullptr;
    if (!plausibleHandle(handle)) return AIMAPPER_ERROR_BAD_BUFFER;
    Backend* b = backend();
    if (!b) return AIMAPPER_ERROR_NO_RESOURCES;
    buffer_handle_t imported = nullptr;
    const int32_t e = b->importBuffer(handle, &imported);
    if (e != kNone) return mapperError(e);
    if (!imported) return AIMAPPER_ERROR_NO_RESOURCES;
    {
        std::lock_guard<std::mutex> lock(gImportedLock);
        gImported.insert(imported);
    }
    *out = imported;
    return AIMAPPER_ERROR_NONE;
}

AIMapper_Error freeBuffer(buffer_handle_t buffer) {
    Backend* b = backend();
    if (!buffer || !b) return AIMAPPER_ERROR_BAD_BUFFER;
    {
        // Forgotten first: the Arm mapper may give the same address to the next import.
        std::lock_guard<std::mutex> lock(gImportedLock);
        gImported.erase(buffer);
    }
    return mapperError(b->freeBuffer(buffer));
}

AIMapper_Error getTransportSize(buffer_handle_t buffer, uint32_t* fds, uint32_t* ints) {
    Backend* b = backend();
    if (!buffer || !b) return AIMAPPER_ERROR_BAD_BUFFER;
    if (!fds || !ints) return AIMAPPER_ERROR_BAD_VALUE;
    return mapperError(b->transportSize(buffer, fds, ints));
}

AIMapper_Error lock(buffer_handle_t buffer, uint64_t usage, ARect region, int acquireFence, void** data) {
    struct Closer {
        int fd;
        ~Closer() {
            if (fd >= 0) close(fd);
        }
    } closer{acquireFence};
    Backend* b = backend();
    if (!buffer || !b) return AIMAPPER_ERROR_BAD_BUFFER;
    if (!data) return AIMAPPER_ERROR_BAD_VALUE;
    *data = nullptr;
    int64_t left = region.left, top = region.top;
    int64_t width = static_cast<int64_t>(region.right) - region.left;
    int64_t height = static_cast<int64_t>(region.bottom) - region.top;
    if (region.left == 0 && region.top == 0 && region.right == 0 && region.bottom == 0) {
        std::vector<uint8_t> value;
        uint64_t w = 0, h = 0;
        if (getValue(b, buffer, {kStandardName, kWidth}, &value) != kNone ||
            !decodeStandardInteger(value, kWidth, &w) ||
            getValue(b, buffer, {kStandardName, kHeight}, &value) != kNone ||
            !decodeStandardInteger(value, kHeight, &h))
            return AIMAPPER_ERROR_BAD_BUFFER;
        width = static_cast<int64_t>(w);
        height = static_cast<int64_t>(h);
    }
    if (left < 0 || top < 0 || width < 0 || height < 0 || width > INT32_MAX || height > INT32_MAX)
        return AIMAPPER_ERROR_BAD_VALUE;
    return mapperError(b->lock(buffer, usage, static_cast<int32_t>(left), static_cast<int32_t>(top),
                               static_cast<int32_t>(width), static_cast<int32_t>(height), acquireFence, data));
}

AIMapper_Error unlock(buffer_handle_t buffer, int* releaseFence) {
    Backend* b = backend();
    if (!buffer || !b) return AIMAPPER_ERROR_BAD_BUFFER;
    if (!releaseFence) return AIMAPPER_ERROR_BAD_VALUE;
    *releaseFence = -1;
    return mapperError(b->unlock(buffer, releaseFence));
}

AIMapper_Error flushLockedBuffer(buffer_handle_t buffer) {
    Backend* b = backend();
    if (!buffer || !b) return AIMAPPER_ERROR_BAD_BUFFER;
    int fence = -1;
    const int32_t e = b->flush(buffer, &fence);
    if (fence >= 0) {
        // AIMapper has no fence here: the flush is complete when the call returns.
        pollfd p{fence, POLLIN, 0};
        int r;
        do {
            r = poll(&p, 1, 3000);
        } while (r < 0 && errno == EINTR);
        if (r == 0) LOGW("flush fence not signaled after 3 s");
        close(fence);
    }
    return mapperError(e);
}

AIMapper_Error rereadLockedBuffer(buffer_handle_t buffer) {
    Backend* b = backend();
    if (!buffer || !b) return AIMAPPER_ERROR_BAD_BUFFER;
    return mapperError(b->reread(buffer));
}

int32_t getStandardMetadata(buffer_handle_t buffer, int64_t type, void* destination, size_t size) {
    Backend* b = backend();
    if (!buffer || !b) return -AIMAPPER_ERROR_BAD_BUFFER;
    std::vector<uint8_t> value;
    int32_t e;
    if (type == kStride) {
        // Always ours, never the backend's: it must be what allocator4_service.cpp returned.
        uint64_t width = 0;
        e = getValue(b, buffer, {kStandardName, kWidth}, &value);
        if (e == kNone && !decodeStandardInteger(value, kWidth, &width)) e = kBadBuffer;
        if (e == kNone) {
            std::vector<uint8_t> planes;
            if (getValue(b, buffer, {kStandardName, kPlaneLayouts}, &planes) != kNone) planes.clear();
            value = encodeStandardU32(kStride, strideFor(planes, static_cast<uint32_t>(width)));
        }
    } else {
        e = getValue(b, buffer, {kStandardName, type}, &value);
    }
    if (e != kNone) return -e;
    if (type == kAllocationSize) limitAllocationSize(buffer, &value);
    return copyOut(value, destination, size);
}

int32_t getMetadata(buffer_handle_t buffer, AIMapper_MetadataType type, void* destination, size_t size) {
    if (!type.name) return -AIMAPPER_ERROR_UNSUPPORTED;
    if (strcmp(type.name, kStandardName) == 0) return getStandardMetadata(buffer, type.value, destination, size);
    Backend* b = backend();
    if (!buffer || !b) return -AIMAPPER_ERROR_BAD_BUFFER;
    std::vector<uint8_t> value;
    const int32_t e = getValue(b, buffer, {type.name, type.value}, &value);
    if (e != kNone) return -e;
    return copyOut(value, destination, size);
}

AIMapper_Error setValue(buffer_handle_t buffer, const MetadataType& type, const void* data, size_t size) {
    Backend* b = backend();
    if (!buffer || !b) return AIMAPPER_ERROR_BAD_BUFFER;
    if (!data && size) return AIMAPPER_ERROR_BAD_VALUE;
    return mapperError(onBuffer(b, buffer, [&](buffer_handle_t h) {
        return b->set(h, type, static_cast<const uint8_t*>(data), size);
    }));
}

AIMapper_Error setStandardMetadata(buffer_handle_t buffer, int64_t type, const void* data, size_t size) {
    return setValue(buffer, {kStandardName, type}, data, size);
}

AIMapper_Error setMetadata(buffer_handle_t buffer, AIMapper_MetadataType type, const void* data, size_t size) {
    if (!type.name) return AIMAPPER_ERROR_UNSUPPORTED;
    return setValue(buffer, {type.name, type.value}, data, size);
}

// The list must stay valid for the life of the process: built once, never changed after.
struct SupportedList {
    std::mutex lock;
    bool built = false;
    std::deque<std::string> strings;
    std::vector<AIMapper_MetadataTypeDescription> items;
};

SupportedList& supportedList() {
    static SupportedList* const list = new SupportedList;
    return *list;
}

AIMapper_Error listSupportedMetadataTypes(const AIMapper_MetadataTypeDescription** list, size_t* count) {
    if (!list || !count) return AIMAPPER_ERROR_BAD_VALUE;
    SupportedList& s = supportedList();
    std::lock_guard<std::mutex> guard(s.lock);
    if (!s.built) {
        Backend* b = backend();
        std::vector<MetadataDescription> types;
        if (!b || b->listSupported(&types) != kNone) return AIMAPPER_ERROR_UNSUPPORTED;
        bool stride = false;
        for (const MetadataDescription& t : types)
            stride = stride || (t.type.name == kStandardName && t.type.value == kStride);
        if (!stride) types.push_back({{kStandardName, kStride}, "", true, false});
        s.items.reserve(types.size());
        for (const MetadataDescription& t : types) {
            AIMapper_MetadataTypeDescription d{};
            s.strings.push_back(t.type.name);
            d.metadataType.name = s.strings.back().c_str();
            d.metadataType.value = t.type.value;
            if (!t.description.empty()) {
                s.strings.push_back(t.description);
                d.description = s.strings.back().c_str();
            }
            d.isGettable = t.gettable;
            d.isSettable = t.settable;
            s.items.push_back(d);
        }
        s.built = true;
    }
    *list = s.items.data();
    *count = s.items.size();
    return AIMAPPER_ERROR_NONE;
}

void report(const std::vector<MetadataEntry>& entries, AIMapper_DumpBufferCallback callback, void* context) {
    for (const MetadataEntry& e : entries)
        callback(context, {e.type.name.c_str(), e.type.value}, e.value.data(), e.value.size());
}

AIMapper_Error dumpBuffer(buffer_handle_t buffer, AIMapper_DumpBufferCallback callback, void* context) {
    Backend* b = backend();
    if (!buffer || !b) return AIMAPPER_ERROR_BAD_BUFFER;
    if (!callback) return AIMAPPER_ERROR_BAD_VALUE;
    std::vector<MetadataEntry> entries;
    const int32_t e = onBuffer(b, buffer, [&](buffer_handle_t h) {
        entries.clear();
        return b->dumpBuffer(h, &entries);
    });
    if (e != kNone) return mapperError(e);
    report(entries, callback, context);
    return AIMAPPER_ERROR_NONE;
}

AIMapper_Error dumpAllBuffers(AIMapper_BeginDumpBufferCallback begin, AIMapper_DumpBufferCallback callback,
                              void* context) {
    Backend* b = backend();
    if (!b) return AIMAPPER_ERROR_NO_RESOURCES;
    if (!begin || !callback) return AIMAPPER_ERROR_BAD_VALUE;
    std::vector<std::vector<MetadataEntry>> buffers;
    const int32_t e = b->dumpBuffers(&buffers);
    if (e != kNone) return mapperError(e);
    for (const std::vector<MetadataEntry>& entries : buffers) {
        begin(context);
        report(entries, callback, context);
    }
    return AIMAPPER_ERROR_NONE;
}

AIMapper_Error getReservedRegion(buffer_handle_t buffer, void** region, uint64_t* size) {
    Backend* b = backend();
    if (!buffer || !b) return AIMAPPER_ERROR_BAD_BUFFER;
    if (!region || !size) return AIMAPPER_ERROR_BAD_VALUE;
    *region = nullptr;
    *size = 0;
    return mapperError(b->reservedRegion(buffer, region, size));
}

AIMapper gMapper = {
        .version = AIMAPPER_VERSION_5,
        .v5 = {
                .importBuffer = importBuffer,
                .freeBuffer = freeBuffer,
                .getTransportSize = getTransportSize,
                .lock = lock,
                .unlock = unlock,
                .flushLockedBuffer = flushLockedBuffer,
                .rereadLockedBuffer = rereadLockedBuffer,
                .getMetadata = getMetadata,
                .getStandardMetadata = getStandardMetadata,
                .setMetadata = setMetadata,
                .setStandardMetadata = setStandardMetadata,
                .listSupportedMetadataTypes = listSupportedMetadataTypes,
                .dumpBuffer = dumpBuffer,
                .dumpAllBuffers = dumpAllBuffers,
                .getReservedRegion = getReservedRegion,
        },
};

}  // namespace

// The host test injects a fake backend before loading the mapper.
void setMapperBackendForTest(Backend* b) { gTestBackend = b; }

}  // namespace hyos::gralloc4

extern "C" __attribute__((visibility("default"))) uint32_t ANDROID_HAL_STABLEC_VERSION = AIMAPPER_VERSION_5;

extern "C" __attribute__((visibility("default"))) AIMapper_Error AIMapper_loadIMapper(AIMapper** implementation) {
    if (!implementation) return AIMAPPER_ERROR_BAD_VALUE;
    if (!hyos::gralloc4::backend()) return AIMAPPER_ERROR_UNSUPPORTED;
    *implementation = &hyos::gralloc4::gMapper;
    return AIMAPPER_ERROR_NONE;
}
