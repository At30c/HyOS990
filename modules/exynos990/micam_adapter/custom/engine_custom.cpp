// HyOS990: libmialgoengine_custom.so, the platform customization library of the Xiaomi MIVI
// algorithm engine (libmialgoengine/libmicamera_hal_core dlopen it and call GetInstance()).
//
// The interface is the one of rodin's mialgo2::CustomizationManagerImpl (MediaTek build; vtable
// layouts read from its .data.rel.ro on 05/12/2026, see docs/micam-adapter.md):
//   manager:   dtor, deleting dtor, Init() -> int, GetPrunerCustomization(), GetSessionCustomization(),
//              CreatePlatformBufferAllocator(const std::string&) -> std::shared_ptr (through x8)
//   pruner:    dtor x2, disablePortSelect (void), lookForDisableNodesForPreAnchorProc (void),
//              nodeBypassRuleSelect (int, 0), customizedForBokeh (void), customizeFinal (void),
//              slot 7 (a 24-byte object returned through x8, empty), slot 8 (void)
//   session:   dtor x2, prepareForExifUpdate, updateExifInfo, getFaceExifInfo (void), slot 5 (true)
//   allocator: dtor x2, allocateGrallocBuffer (int), allocateIonBuffer (int), releaseBuffer,
//              isFormatSupport (bool)
// The MediaTek pruner disables MediaTek graph ports and nodes; on Exynos the graphs are our own
// (scripts/micam_graphs.pl). disablePortSelect cuts the sink scalers of the video graphs whose
// sink has no buffer in the request (below); the other pruning hooks leave the graph unchanged.
// The allocator supports no format, so the engine allocates its intermediate buffers itself.
// Written from the observed interface only, no Xiaomi code. By At30c, GPL-3.0-or-later.
#define LOG_TAG "hyos_micam_custom"

#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>

#include <log/log.h>

// MiMetadata (libcom.xiaomi.metadatautils): only find(const char*), whose entry is the one in
// micam_adapter/abi.h (that header also declares the adapter's own GetInstance).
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
    MiEntry find(const char* name) const;
};

namespace mialgo2 {

// One disabled port of a node instance (rodin's mialgo2::disablePort, 8 bytes): output != 0 cuts
// the links leaving that output port, 0 the links into that input port
// (PipelinePruner::pipelinePortPrune). The sets order it by output * 100 + port, as the MediaTek
// pruner and the engine do.
struct disablePort {
    int32_t port;
    int32_t output;
    bool operator<(const disablePort& other) const {
        return output * 100 + port < other.output * 100 + other.port;
    }
};

}  // namespace mialgo2

namespace {

using DisabledPorts = std::map<std::string, std::set<mialgo2::disablePort>>;

// A 24-byte object (std::vector/std::string sized) returned empty: non-trivial, so the
// AArch64 ABI returns it through x8 like the MediaTek slot 7 (stp xzr, xzr, [x8]; str xzr, [x8, #16]).
struct Empty24 {
    void* a = nullptr;
    void* b = nullptr;
    void* c = nullptr;
    ~Empty24() {}
};

// std::shared_ptr layout, returned through x8.
struct EmptySharedPtr {
    void* object = nullptr;
    void* control = nullptr;
    ~EmptySharedPtr() {}
};

// Highest sink port of a MIVI graph (rodin's graphs use SinkBuffer..SinkBuffer3).
constexpr int kMaxSinkPort = 2;

struct Pruner {
    virtual ~Pruner() {}

    // disablePortSelect(bool, const std::string& pipeline, std::shared_ptr<MiMetadata> settings,
    // unsigned, map<string, set<disablePort>>& disabled, int&, std::vector<MiaFrameInfo>&).
    // The engine calls it for every request. rodin's video graphs end in the preview (port 0),
    // recording (port 1) and video snapshot (port 2) sinks; the HAL core puts the number of
    // outputs of the request in xiaomi.video.output.count, and the MediaTek pruner cuts the
    // branches past it (MtkPrunerCustomization.cpp:485, "normal video cur outputcount"). Without
    // that, every preview-only video request asked the HAL for a recording and a snapshot buffer,
    // the HAL failed the whole request and the preview never reached the app (06/12/2026). Our
    // graphs give each sink past port 0 a scaler named hyosScaleInstance<port>
    // (scripts/micam_graphs.pl), so those scalers are cut on both sides. The map key is
    // "<pipeline>_<instance>", as the engine names its nodes; unknown instances are ignored.
    virtual void disablePortSelect(bool, const std::string& pipeline, const void* settings,
                                   unsigned, DisabledPorts& disabled, int&, void*) {
        auto meta = static_cast<const std::shared_ptr<MiMetadata>*>(settings);
        if (!meta || !*meta) return;
        nightBranch(pipeline, **meta, disabled);
        MiEntry entry = (*meta)->find("xiaomi.video.output.count");
        if (!entry.count || !entry.data) return;
        int count = *static_cast<const int32_t*>(entry.data);
        if (count != lastCount_) {
            ALOGI("%s: video outputs %d (was %d), sink scalers past port %d cut", pipeline.c_str(),
                  count, lastCount_, count - 1);
            lastCount_ = count;
        }
        if (count < 1) return;
        for (int port = count; port <= kMaxSinkPort; ++port) {
            auto& ports = disabled[pipeline + "_hyosScaleInstance" + std::to_string(port)];
            ports.insert({0, 0});
            ports.insert({0, 1});
        }
    }
    virtual void lookForDisableNodesForPreAnchorProc(long, long) {}
    virtual int nodeBypassRuleSelect(long, long, long, long, long, long, long) { return 0; }
    virtual void customizedForBokeh(long, long, long, long, long) {}
    virtual void customizeFinal(long, long, long, long, long) {}
    virtual Empty24 slot7(long, long, long, long) { return Empty24(); }
    virtual void slot8(long, long, long, long) {}

private:
    // The photo graphs that carry the super night RAW branch next to their YUV branch
    // (scripts/micam_stack.sh night_grafts: SourceBuffer:0 RAW16 -> RawSuperlightInstance -> ...
    // -> Raw2YuvInstance -> swjpegInstance1, beside SourceBuffer:3 -> virtualInstanceBssToGainmap
    // -> MfnrInstance -> ... -> swjpegInstance1). The engine keeps every link whatever ports got an
    // image, so the encoder waited for the branch that had none (09/12/2026). The super night
    // photographer sets xiaomi.supernight.raw.enabled on its burst: then the YUV branch is cut
    // (into its first node, out of the MFNR node), otherwise the RAW branch (into the ArcSoft node,
    // out of Raw2Yuv). Other graphs have none of these instances in this combination.
    void nightBranch(const std::string& pipeline, const MiMetadata& meta, DisabledPorts& disabled) {
        {
            std::lock_guard<std::mutex> lock(seenLock_);
            if (seen_.insert(pipeline).second) ALOGI("pruner: pipeline %s", pipeline.c_str());
        }
        if (pipeline != "FrontSingleSnapshot") return;
        // The RAW HDR photographer's burst (xiaomi.hdr.raw.enabled, 10/12/2026) takes the same RAW
        // branch: our merge and the Raw2Yuv local tone map make the HDR photo. So does the super
        // resolution photographer's (xiaomi.superResolution.enabled, a zoomed photo, 10/12/2026):
        // the RawSuperlight node then runs our RAW super resolution (plugins/hwproc/rawsr.h).
        auto flag = [&](const char* name) {
            MiEntry entry = meta.find(name);
            return entry.count > 0 && entry.data != nullptr && *static_cast<const uint8_t*>(entry.data) != 0;
        };
        const bool superNight = flag("xiaomi.supernight.raw.enabled");
        const bool hdr = flag("xiaomi.hdr.raw.enabled");
        const bool sr = flag("xiaomi.superResolution.enabled");
        const bool night = superNight || hdr || sr;
        if (night != lastNight_) {
            ALOGI("%s: RAW branch %s%s", pipeline.c_str(), night ? "on" : "off",
                  superNight ? " (super night)" : (hdr ? " (RAW HDR)" : (sr ? " (super resolution)" : "")));
            lastNight_ = night;
        }
        if (night) {
            disabled[pipeline + "_virtualInstanceBssToGainmap"].insert({3, 0});
            disabled[pipeline + "_MfnrInstance"].insert({0, 1});
        } else {
            disabled[pipeline + "_RawSuperlightInstance"].insert({0, 0});
            disabled[pipeline + "_Raw2YuvInstance"].insert({0, 1});
        }
    }

    int lastCount_ = -1;  // for the log only
    bool lastNight_ = false;
    std::mutex seenLock_;         // the realtime and offline sessions prune from their own threads
    std::set<std::string> seen_;  // pipeline names already logged (a handful per session)
};

struct Session {
    virtual ~Session() {}
    virtual void prepareForExifUpdate(long, long, long, long) {}
    virtual void updateExifInfo(long, long, long) {}
    virtual void getFaceExifInfo(long, long, long, long) {}
    virtual bool slot5(long, long, long, long) { return true; }
};

struct Allocator {
    virtual ~Allocator() {}
    virtual int allocateGrallocBuffer(uint32_t, uint32_t, uint32_t, uint64_t, const void*&,
                                      uint32_t&, long, void*&) { return -1; }
    virtual int allocateIonBuffer(uint32_t, uint32_t, uint32_t, uint8_t*&, uint32_t&, int&, long,
                                  void*&) { return -1; }
    virtual void releaseBuffer(void*) {}
    virtual bool isFormatSupport(uint32_t) { return false; }
};

Pruner gPruner;
Session gSession;

struct Manager {
    virtual ~Manager() {}
    virtual int Init() { return 0; }
    virtual Pruner* GetPrunerCustomization() { return &gPruner; }
    virtual Session* GetSessionCustomization() { return &gSession; }
    virtual EmptySharedPtr CreatePlatformBufferAllocator(const void*) { return EmptySharedPtr(); }
};

Manager gManager;

}  // namespace

extern "C" __attribute__((visibility("default"))) void* GetInstance() { return &gManager; }
