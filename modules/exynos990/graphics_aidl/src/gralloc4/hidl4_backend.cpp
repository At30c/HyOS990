// Copyright (c) 2026 At30c
// SPDX-License-Identifier: GPL-3.0-or-later
//
// HyOS990: backend4.h over Arm's HIDL gralloc 4.0 of the LineageOS vendor, loaded in the process
// like the passthrough HIDL transport does (dlopen of the -impl library, HIDL_FETCH_IMapper and
// HIDL_FETCH_IAllocator), without hwservicemanager. Built with the platform C++ ABI (libc++ __1,
// the vendor libc++.so, libhidlbase, libutils, libcutils) because the HIDL callbacks are
// std::function objects that cross into the Arm libraries. The interface headers are generated
// by hidl-gen from the LineageOS hardware/interfaces .hal files (scripts/graphics_build.sh).
// By At30c, GPL-3.0-or-later.

#include <android/hardware/graphics/allocator/4.0/IAllocator.h>
#include <android/hardware/graphics/mapper/4.0/IMapper.h>
#include <cutils/native_handle.h>
#include <dlfcn.h>
#include <string.h>
#include <unistd.h>

#include <mutex>
#include <string>
#include <vector>

#include "gralloc4/backend4.h"

extern "C" int __android_log_print(int priority, const char* tag, const char* format, ...);
#define LOGE(...) __android_log_print(6, "HyosGralloc4", __VA_ARGS__)

namespace hyos::gralloc4 {

namespace {

using ::android::sp;
using ::android::hardware::hidl_handle;
using ::android::hardware::hidl_string;
using ::android::hardware::hidl_vec;
using ::android::hardware::Return;
using IAllocator4 = ::android::hardware::graphics::allocator::V4_0::IAllocator;
using IMapper4 = ::android::hardware::graphics::mapper::V4_0::IMapper;
using Error4 = ::android::hardware::graphics::mapper::V4_0::Error;
using PixelFormat = ::android::hardware::graphics::common::V1_2::PixelFormat;

constexpr char kMapperLibrary[] = "/vendor/lib64/hw/android.hardware.graphics.mapper@4.0-impl.so";
constexpr char kAllocatorLibrary[] = "/vendor/lib64/hw/android.hardware.graphics.allocator@4.0-impl.so";

// A failed HIDL transaction (none should happen in process) counts as NO_RESOURCES below.
int32_t code(Error4 e) { return static_cast<int32_t>(e); }

template <typename T>
T* fetch(const char* path, const char* symbol, std::string* error) {
    void* library = dlopen(path, RTLD_NOW | RTLD_LOCAL);
    if (!library) {
        const char* why = dlerror();
        *error = std::string(path) + ": " + (why ? why : "dlopen failed");
        return nullptr;
    }
    using Fetch = T* (*)(const char*);
    auto entry = reinterpret_cast<Fetch>(dlsym(library, symbol));
    if (!entry) {
        *error = std::string(symbol) + " missing in " + path;
        return nullptr;
    }
    T* object = entry("default");
    if (!object) *error = std::string(symbol) + "(\"default\") returned null";
    return object;
}

IMapper4::MetadataType toHidl(const MetadataType& type) {
    IMapper4::MetadataType t;
    t.name = type.name;
    t.value = type.value;
    return t;
}

MetadataType fromHidl(const IMapper4::MetadataType& type) { return {std::string(type.name), type.value}; }

IMapper4::BufferDescriptorInfo toHidl(const DescriptorInfo& info) {
    IMapper4::BufferDescriptorInfo d;
    d.name = info.name;
    d.width = info.width;
    d.height = info.height;
    d.layerCount = info.layerCount;
    d.format = static_cast<PixelFormat>(info.format);
    d.usage = info.usage;
    d.reservedSize = info.reservedSize;
    return d;
}

int releaseFenceFd(const hidl_handle& fence) {
    const native_handle_t* h = fence.getNativeHandle();
    if (!h || h->numFds < 1 || h->data[0] < 0) return -1;
    return dup(h->data[0]);
}

void entries(const IMapper4::BufferDump& dump, std::vector<MetadataEntry>* out) {
    out->clear();
    out->reserve(dump.metadataDump.size());
    for (const auto& m : dump.metadataDump)
        out->push_back({fromHidl(m.metadataType), std::vector<uint8_t>(m.metadata.begin(), m.metadata.end())});
}

class Hidl4 final : public Backend {
  public:
    bool load(bool withAllocator, std::string* error) {
        if (!mapper_) mapper_ = fetch<IMapper4>(kMapperLibrary, "HIDL_FETCH_IMapper", error);
        if (!mapper_) return false;
        if (withAllocator && !allocator_)
            allocator_ = fetch<IAllocator4>(kAllocatorLibrary, "HIDL_FETCH_IAllocator", error);
        return !withAllocator || allocator_;
    }

    int32_t importBuffer(const native_handle_t* raw, buffer_handle_t* imported) override {
        int32_t e = kNoResources;
        *imported = nullptr;
        auto r = mapper_->importBuffer(hidl_handle(raw), [&](Error4 error, void* buffer) {
            e = code(error);
            if (error == Error4::NONE) *imported = static_cast<buffer_handle_t>(buffer);
        });
        return r.isOk() ? e : kNoResources;
    }

    int32_t freeBuffer(buffer_handle_t buffer) override {
        auto r = mapper_->freeBuffer(const_cast<native_handle_t*>(buffer));
        return r.isOk() ? code(r) : kNoResources;
    }

    int32_t transportSize(buffer_handle_t buffer, uint32_t* fds, uint32_t* ints) override {
        int32_t e = kNoResources;
        auto r = mapper_->getTransportSize(const_cast<native_handle_t*>(buffer),
                                           [&](Error4 error, uint32_t numFds, uint32_t numInts) {
                                               e = code(error);
                                               *fds = numFds;
                                               *ints = numInts;
                                           });
        return r.isOk() ? e : kNoResources;
    }

    int32_t lock(buffer_handle_t buffer, uint64_t usage, int32_t left, int32_t top, int32_t width,
                 int32_t height, int acquireFence, void** data) override {
        IMapper4::Rect rect{left, top, width, height};
        NATIVE_HANDLE_DECLARE_STORAGE(storage, 1, 0);
        hidl_handle fence;
        if (acquireFence >= 0) {
            native_handle_t* h = native_handle_init(storage, 1, 0);
            h->data[0] = acquireFence;
            fence = h;  // borrowed: the caller closes the fd
        }
        int32_t e = kNoResources;
        auto r = mapper_->lock(const_cast<native_handle_t*>(buffer), usage, rect, fence,
                               [&](Error4 error, void* address) {
                                   e = code(error);
                                   if (error == Error4::NONE) *data = address;
                               });
        return r.isOk() ? e : kNoResources;
    }

    int32_t unlock(buffer_handle_t buffer, int* releaseFence) override {
        int32_t e = kNoResources;
        auto r = mapper_->unlock(const_cast<native_handle_t*>(buffer), [&](Error4 error, const hidl_handle& fence) {
            e = code(error);
            if (error == Error4::NONE) *releaseFence = releaseFenceFd(fence);
        });
        return r.isOk() ? e : kNoResources;
    }

    int32_t flush(buffer_handle_t buffer, int* releaseFence) override {
        int32_t e = kNoResources;
        auto r = mapper_->flushLockedBuffer(const_cast<native_handle_t*>(buffer),
                                            [&](Error4 error, const hidl_handle& fence) {
                                                e = code(error);
                                                if (error == Error4::NONE) *releaseFence = releaseFenceFd(fence);
                                            });
        return r.isOk() ? e : kNoResources;
    }

    int32_t reread(buffer_handle_t buffer) override {
        auto r = mapper_->rereadLockedBuffer(const_cast<native_handle_t*>(buffer));
        return r.isOk() ? code(r) : kNoResources;
    }

    int32_t get(buffer_handle_t buffer, const MetadataType& type, std::vector<uint8_t>* value) override {
        int32_t e = kNoResources;
        auto r = mapper_->get(const_cast<native_handle_t*>(buffer), toHidl(type),
                              [&](Error4 error, const hidl_vec<uint8_t>& bytes) {
                                  e = code(error);
                                  if (error == Error4::NONE) value->assign(bytes.begin(), bytes.end());
                              });
        return r.isOk() ? e : kNoResources;
    }

    int32_t set(buffer_handle_t buffer, const MetadataType& type, const uint8_t* value, size_t size) override {
        hidl_vec<uint8_t> bytes;
        bytes.setToExternal(const_cast<uint8_t*>(value), size, false);
        auto r = mapper_->set(const_cast<native_handle_t*>(buffer), toHidl(type), bytes);
        return r.isOk() ? code(r) : kNoResources;
    }

    int32_t listSupported(std::vector<MetadataDescription>* types) override {
        int32_t e = kNoResources;
        auto r = mapper_->listSupportedMetadataTypes(
                [&](Error4 error, const hidl_vec<IMapper4::MetadataTypeDescription>& list) {
                    e = code(error);
                    if (error != Error4::NONE) return;
                    types->clear();
                    for (const auto& d : list)
                        types->push_back({fromHidl(d.metadataType), std::string(d.description), d.isGettable,
                                          d.isSettable});
                });
        return r.isOk() ? e : kNoResources;
    }

    int32_t dumpBuffer(buffer_handle_t buffer, std::vector<MetadataEntry>* out) override {
        int32_t e = kNoResources;
        auto r = mapper_->dumpBuffer(const_cast<native_handle_t*>(buffer),
                                     [&](Error4 error, const IMapper4::BufferDump& dump) {
                                         e = code(error);
                                         if (error == Error4::NONE) entries(dump, out);
                                     });
        return r.isOk() ? e : kNoResources;
    }

    int32_t dumpBuffers(std::vector<std::vector<MetadataEntry>>* out) override {
        int32_t e = kNoResources;
        auto r = mapper_->dumpBuffers([&](Error4 error, const hidl_vec<IMapper4::BufferDump>& dumps) {
            e = code(error);
            if (error != Error4::NONE) return;
            out->clear();
            out->resize(dumps.size());
            for (size_t i = 0; i < dumps.size(); ++i) entries(dumps[i], &(*out)[i]);
        });
        return r.isOk() ? e : kNoResources;
    }

    int32_t reservedRegion(buffer_handle_t buffer, void** region, uint64_t* size) override {
        int32_t e = kNoResources;
        auto r = mapper_->getReservedRegion(const_cast<native_handle_t*>(buffer),
                                            [&](Error4 error, void* address, uint64_t bytes) {
                                                e = code(error);
                                                if (error == Error4::NONE) {
                                                    *region = address;
                                                    *size = bytes;
                                                }
                                            });
        return r.isOk() ? e : kNoResources;
    }

    int32_t isSupported(const DescriptorInfo& info, bool* supported) override {
        int32_t e = kNoResources;
        *supported = false;
        auto r = mapper_->isSupported(toHidl(info), [&](Error4 error, bool ok) {
            e = code(error);
            *supported = error == Error4::NONE && ok;
        });
        return r.isOk() ? e : kNoResources;
    }

    int32_t allocate(const DescriptorInfo& info, uint32_t count, uint32_t* stride,
                     std::vector<native_handle_t*>* buffers) override {
        int32_t e = kNoResources;
        hidl_vec<uint8_t> descriptor;  // IMapper@4.0 BufferDescriptor: vec<uint8_t>
        auto r = mapper_->createDescriptor(toHidl(info), [&](Error4 error, const hidl_vec<uint8_t>& d) {
            e = code(error);
            if (error == Error4::NONE) descriptor = d;
        });
        if (!r.isOk()) return kNoResources;
        if (e != kNone) return e;
        return allocateWith(descriptor, count, stride, buffers);
    }

    int32_t allocateDescriptor(const std::vector<uint8_t>& bytes, uint32_t count, uint32_t* stride,
                               std::vector<native_handle_t*>* buffers) override {
        if (bytes.empty()) return kBadDescriptor;
        hidl_vec<uint8_t> descriptor;
        descriptor.setToExternal(const_cast<uint8_t*>(bytes.data()), bytes.size(), false);
        return allocateWith(descriptor, count, stride, buffers);
    }

  private:
    int32_t allocateWith(const hidl_vec<uint8_t>& descriptor, uint32_t count, uint32_t* stride,
                         std::vector<native_handle_t*>* buffers) {
        if (!allocator_) return kUnsupported;
        int32_t e = kNoResources;
        buffers->clear();
        auto r = allocator_->allocate(descriptor, count,
                                      [&](Error4 error, uint32_t s, const hidl_vec<hidl_handle>& handles) {
                                          e = code(error);
                                          if (error != Error4::NONE) return;
                                          *stride = s;
                                          for (const hidl_handle& h : handles) {
                                              native_handle_t* copy = native_handle_clone(h.getNativeHandle());
                                              if (!copy) {
                                                  e = kNoResources;
                                                  break;
                                              }
                                              buffers->push_back(copy);
                                          }
                                      });
        if (!r.isOk()) e = kNoResources;
        if (e == kNone && buffers->size() != count) e = kNoResources;
        if (e != kNone) {
            for (native_handle_t* h : *buffers) {
                native_handle_close(h);
                native_handle_delete(h);
            }
            buffers->clear();
        }
        return e;
    }

    sp<IMapper4> mapper_;
    sp<IAllocator4> allocator_;
};

}  // namespace

Backend* hidl4Backend(bool withAllocator, const char** error) {
    static std::mutex lock;
    static Hidl4* backend = nullptr;
    static std::string reason;
    std::lock_guard<std::mutex> guard(lock);
    if (!backend) backend = new Hidl4;
    if (backend->load(withAllocator, &reason)) return backend;
    LOGE("%s", reason.c_str());
    if (error) *error = reason.c_str();
    return nullptr;
}

}  // namespace hyos::gralloc4
