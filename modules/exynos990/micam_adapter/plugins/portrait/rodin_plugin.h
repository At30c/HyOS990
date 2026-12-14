// SPDX-License-Identifier: GPL-3.0-or-later
// HyOS990: the plugin ABI of rodin's MIVI engine (libmialgoengine, PluginWraper base, no RTTI)
// for the portrait plugins, from the binary analysis in docs/micam-adapter.md (the same layout as
// plugins/hwproc/plugin.cpp): the vtable slots, the 88-byte MiaNodeInterface, ProcessRequestInfo
// (input and output std::map<uint32_t, std::vector<ImageParams>>) and the 224-byte ImageParams.
// By At30c, GPL-3.0-or-later.
#pragma once

#include <cstdint>
#include <cstring>
#include <map>
#include <string>
#include <vector>

// libcom.xiaomi.pluginutils.so (rodin vendor): the provider registry and the provider constants.
namespace mialgo2 {
class Provider;
class ProviderManager {
public:
    bool add(Provider* provider);
};
}  // namespace mialgo2
struct PluginWraperProvider {
    static const std::string PLUMA_PROVIDER_TYPE;
    static const unsigned int PLUMA_INTERFACE_VERSION;
};

// MiMetadata (libcom.xiaomi.metadatautils, rodin vendor): the two find overloads.
struct MiEntry {
    uint32_t tag;
    uint32_t reserved4;
    int32_t type;
    uint32_t reserved12;
    size_t count;
    const void* data;
};
class MiMetadata {
public:
    MiEntry find(unsigned int tag) const;
    MiEntry find(const char* name) const;
};

namespace hyos::rodin {

// ImageParams: 224 bytes. format@0, width@4, height@8, stride@40, scanline@44, the logical
// camera's metadata (shared_ptr<MiMetadata>)@48, the physical camera's @64, numberOfPlanes@96,
// plane fds int[]@100, plane addresses uint8_t*[]@112.
struct ImageParams {
    alignas(8) uint8_t raw[224];
};
static_assert(sizeof(ImageParams) == 224);

template <typename T>
T field(const ImageParams& p, size_t offset) {
    T v;
    std::memcpy(&v, p.raw + offset, sizeof v);
    return v;
}

using PortMap = std::map<uint32_t, std::vector<ImageParams>>;
static_assert(sizeof(PortMap) == 24);

struct ProcessRequestInfo {
    PortMap inputBuffersMap;   // @0
    PortMap outputBuffersMap;  // @24
};

// mialgo2::MiImageBuffer (libcom.xiaomi.pluginutils): what slot 19 fills.
struct MiImageBuffer {
    uint32_t format, width, height, stride, scanline, numberOfPlanes;
    uint8_t* plane[3];
    int fd[7];
    uint32_t field76;
};

// MiaNodeInterface: the owner node, then function pointers taking it first (88 bytes).
struct MiaNodeInterface {
    void* owner;
    void* fn[10];
};
static_assert(sizeof(MiaNodeInterface) == 88);

// The plugin base: virtual slot order of rodin's PluginWraper (docs/micam-adapter.md), with the
// defaults of rodin's memcpy plugin. Derived plugins override initialize, processRequest,
// flushRequest and destroy.
class Plugin {
public:
    virtual int initialize(void* createInfo, MiaNodeInterface nodeInterface) {  // 2
        node_ = nodeInterface;
        // CreateInfo: nodeInstance std::string @8.
        if (createInfo) instance_ = *reinterpret_cast<const std::string*>(static_cast<const char*>(createInfo) + 8);
        return 0;
    }
    virtual int preProcess(void*) { return 0; }                                  // 3
    virtual bool needPreProcess(void*) { return false; }                         // 4
    virtual int processRequest(ProcessRequestInfo* info) = 0;                    // 5
    virtual int processRequestV2(void*) { return 0; }                            // 6
    virtual void slot7(void*, void*, bool* out) { *out = false; }                // 7
    virtual void slot8(void*, void*, bool* out) { *out = false; }                // 8
    virtual void customizeOutBufferFormats(void*, const void*, const void*, const void*) {}  // 9
    virtual int postProcess() { return 0; }                                      // 10
    virtual int flushRequest(void*) { return 0; }                                // 11
    virtual void destroy() {}                                                    // 12
    virtual bool isEnabled(void*) { return true; }                               // 13
    virtual void reset() {}                                                      // 14
    virtual int slot15() { return -1; }                                          // 15
    virtual int slot16() { return -1; }                                          // 16
    virtual ~Plugin() = default;                                                 // 17, 18
    virtual void imageParamsToBuffer(const ImageParams* in, MiImageBuffer* out) {  // 19
        out->format = field<uint32_t>(*in, 0);
        out->width = field<uint32_t>(*in, 4);
        out->height = field<uint32_t>(*in, 8);
        out->stride = field<uint32_t>(*in, 40);
        out->scanline = field<uint32_t>(*in, 44);
        out->numberOfPlanes = field<uint32_t>(*in, 96);
        for (uint32_t i = 0; i < out->numberOfPlanes && i < 3; ++i) {
            out->plane[i] = field<uint8_t*>(*in, 112 + 8 * i);
            out->fd[i] = field<int>(*in, 100 + 4 * i);
        }
        out->field76 = field<uint32_t>(*in, 24);
    }
    virtual bool isPreProcessed() { return false; }                              // 20
    virtual bool supportPreProcess() { return false; }                           // 21

protected:
    MiaNodeInterface node_{};
    std::string instance_;
};

// The provider: what miviconnect hands to ProviderManager::add.
template <typename P>
class Provider {
public:
    explicit Provider(const char* name) : name_(name) {}
    virtual ~Provider() = default;                                                            // 2, 3
    virtual unsigned int getVersion() { return PluginWraperProvider::PLUMA_INTERFACE_VERSION; }  // 4
    virtual std::string getType() { return PluginWraperProvider::PLUMA_PROVIDER_TYPE; }          // 5
    virtual void* create() { return new P(); }                                                // 6
    virtual std::string getName() { return name_; }                                           // 7

private:
    std::string name_;
};

// The first image of a port, or nullptr.
inline const ImageParams* first(const PortMap& map, uint32_t port) {
    auto it = map.find(port);
    return it == map.end() || it->second.empty() ? nullptr : &it->second[0];
}

}  // namespace hyos::rodin
