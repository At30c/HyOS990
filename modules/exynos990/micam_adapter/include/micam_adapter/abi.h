// HyOS990: ABI of the Xiaomi MIVI camera framework (rodin, HyperOS 4, MediaTek build) towards the
// platform adapter library libmicamera_adapter.so. Written by At30c from the binary analysis in
// docs/micam-adapter.md (vtable dumps, AIDL <-> micam conversion functions, callers); no Xiaomi
// source or header was available. GPL-3.0-or-later.
//
// Build with the platform libc++ ABI namespace (_LIBCPP_ABI_NAMESPACE=__1): every std:: type
// below crosses the library boundary. Virtual slot order and return conventions follow the rodin
// binaries; method names come from the exported symbols, or slotNN when the slot has no symbol.
// Structures marked "prefix" are allocated by the framework: only the decoded leading members
// are declared and the adapter must never allocate or copy them.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <shared_mutex>
#include <string>
#include <unordered_map>
#include <vector>

struct camera_metadata;
struct native_handle;

class MiMetadata;
namespace adapter { class MetaImplBase; }

// --- Metadata (libcom.xiaomi.metadatautils) --------------------------------------------------

// MetaImplBase::createMetadata(meta, ownership): TAKE hands the camera_metadata over (the
// implementation frees it), anything else leaves it with the caller (the implementation copies).
enum OwnerShip : int {
    OWNERSHIP_TAKE = 0,
    OWNERSHIP_KEEP = 1,
};

// Pending write in the MiMetadata cache (MiMetadata::update only fills the cache; toAndroidMeta
// flushes it through MetaImplBase::update(map)). Types are the AOSP camera_metadata types.
struct Content {
    std::vector<uint8_t> data;  // @0
    uint8_t type;               // @24
    size_t count;               // @32
};

// Result of a lookup; an empty entry is all zero with type 6 (NUM_TYPES).
struct MiEntry {
    uint32_t tag;        // @0
    uint32_t reserved4;  // @4
    int32_t type;        // @8
    uint32_t reserved12; // @12
    size_t count;        // @16
    const void* data;    // @24 (points into the implementation's storage)
};

// The framework's metadata object (224 bytes): implementation shared_ptr@0, write cache map@16,
// a second map@40, std::shared_mutex@64, flags@204, two words@208. Only constructed through the
// exported constructors of libcom.xiaomi.metadatautils.so.
class MiMetadata {
public:
    explicit MiMetadata(std::shared_ptr<adapter::MetaImplBase> impl);
    MiMetadata(const camera_metadata* meta, OwnerShip ownership);
    ~MiMetadata();
    const camera_metadata* toAndroidMeta() const;
    bool isEmpty() const;
    MiMetadata(const MiMetadata&) = delete;
    MiMetadata& operator=(const MiMetadata&) = delete;

private:
    alignas(8) unsigned char storage_[224];
};

namespace adapter {

// Base of the metadata implementation. MiMetadata locks mutex at +24 from outside (shared for
// reads, exclusive for writes), so the layout up to 168 is fixed; derived data starts at 168.
class MetaImplBase : public std::enable_shared_from_this<MetaImplBase> {
public:
    MetaImplBase() = default;
    virtual ~MetaImplBase() = default;
    virtual int remove(const char* name) = 0;
    virtual int remove(uint32_t tag) = 0;
    virtual int update(const char* name, void* data, int type, size_t count) = 0;
    virtual int update(uint32_t tag, void* data, int type, size_t count) = 0;
    virtual int update(const MetaImplBase& other) = 0;
    virtual int update(const std::map<uint32_t, std::shared_ptr<Content>>& entries) = 0;
    virtual std::string toStringByTags(const std::set<uint32_t>& tags,
                                       const std::vector<const char*>* names) const;
    virtual std::string toString() const;
    virtual void dump(int fd, int verbosity, int indentation) = 0;
    virtual std::shared_ptr<void> getMemoryInfo() = 0;
    virtual bool isEmptyImpl() const = 0;
    virtual size_t getEntryCountImpl() const = 0;
    virtual MiEntry findImpl(const char* name) const = 0;
    virtual MiEntry findImpl(uint32_t tag) const = 0;
    virtual std::shared_ptr<MetaImplBase> cloneImpl() = 0;
    virtual void safeguardImpl() {}
    // Pointer owned by the implementation, valid until the next change.
    virtual const camera_metadata* toAndroidMetaImpl() = 0;
    // New copy owned by the caller.
    virtual camera_metadata* toAndroidMetaReleaseImpl() = 0;

    std::shared_mutex mutex;  // @24 (140 bytes, 4-byte aligned)
};

}  // namespace adapter

// --- Core <-> adapter structures (namespace micam) ---------------------------------------------

namespace micam {

class IMicamDevice;
class IMicamDeviceSession;
class IMicamDeviceCallback;
class IMicamOfflineSession;     // not used: offline sessions are refused
class IMicamProviderCallback;
struct CameraOfflineSessionInfo;      // not used
struct CameraIdAndStreamCombination;  // not used

enum class TorchMode : int32_t { OFF = 0, ON = 1 };
// Same values as the AIDL camera.common enums (passed through unchanged by
// mivi::service::AidlCameraProvider) and as the camera3 module callbacks.
enum class CameraDeviceStatus : int32_t { NOT_PRESENT = 0, PRESENT = 1, ENUMERATING = 2 };
enum class TorchModeStatus : int32_t { NOT_AVAILABLE = 0, AVAILABLE_OFF = 1, AVAILABLE_ON = 2 };
enum class DeviceState : int64_t { NORMAL = 0 };
enum class RequestTemplate : int32_t {
    PREVIEW = 1, STILL_CAPTURE = 2, VIDEO_RECORD = 3, VIDEO_SNAPSHOT = 4,
    ZERO_SHUTTER_LAG = 5, MANUAL = 6,
};
enum class BufferRequestStatus : int32_t {
    OK = 0, FAILED_PARTIAL = 1, FAILED_CONFIGURING = 2, FAILED_ILLEGAL_ARGUMENTS = 3,
    FAILED_UNKNOWN = 4,
};
// Owner of an internal stream (written by the core's StreamWraper).
enum class StreamOwner : int32_t {};

// Status returned by most interface methods: 0 is success, the rest follow the AIDL
// ServiceSpecificException codes of the camera HAL (ILLEGAL_ARGUMENT 1, ... OPERATION_NOT_SUPPORTED 6,
// INTERNAL_ERROR 8).
enum Status : int32_t {
    OK = 0,
    ILLEGAL_ARGUMENT = 1,
    CAMERA_IN_USE = 2,
    MAX_CAMERAS_IN_USE = 3,
    OPERATION_NOT_SUPPORTED = 6,
    CAMERA_DISCONNECTED = 7,
    INTERNAL_ERROR = 8,
};

struct Stream {  // 168 bytes
    int32_t id;                                // @0
    int32_t streamType;                        // @4
    uint32_t width;                            // @8
    uint32_t height;                           // @12
    int32_t format;                            // @16
    uint32_t reserved20;                       // @20
    uint64_t usage;                            // @24
    uint32_t bufferSize;                       // @32
    int32_t dataSpace;                         // @36
    int32_t rotation;                          // @40
    int32_t physicalCameraId;                  // @44 (-1 or the numeric id)
    int32_t groupId;                           // @48
    uint32_t reserved52;                       // @52
    std::vector<int32_t> sensorPixelModesUsed; // @56
    int64_t dynamicRangeProfile;               // @80
    int64_t useCase;                           // @88
    int32_t colorSpace;                        // @96
    StreamOwner owner;                         // @100
    uint8_t reserved104[64];                   // @104 POD, zero
};

struct StreamConfiguration {  // prefix
    std::vector<Stream> streams;              // @0
    int32_t operationMode;                    // @24
    uint32_t reserved28;                      // @28
    std::shared_ptr<MiMetadata> sessionParams; // @32
    int32_t streamConfigCounter;              // @48
    bool multiResolutionInputImage;           // @52
};

struct HalStream {  // 40 bytes
    int32_t id;                 // @0
    int32_t overrideFormat;     // @4
    uint64_t producerUsage;     // @8
    uint64_t consumerUsage;     // @16
    int32_t maxBuffers;         // @24
    int32_t overrideDataSpace;  // @28
    int32_t physicalCameraId;   // @32
    bool supportOffline;        // @36
};

struct HalStreamConfiguration {  // prefix
    std::vector<HalStream> streams;  // @0
};

struct StreamBuffer {  // 88 bytes
    int32_t streamId;                  // @0
    uint32_t reserved4;                // @4
    const native_handle* buffer;       // @8 (from the session buffer cache)
    std::shared_ptr<void> coreData0;   // @16 (filled by the core)
    std::shared_ptr<void> coreData1;   // @32 (filled by the core)
    uint64_t bufferId;                 // @48
    int32_t status;                    // @56
    int32_t acquireFence;              // @60 (fd, -1 if none)
    int32_t reserved64;                // @64
    int32_t releaseFence;              // @68 (fd, -1 if none)
    uint64_t reserved72[2];            // @72 POD, zero
};

struct PhysicalCameraSetting {  // 24 bytes
    int32_t physicalCameraId;            // @0
    std::shared_ptr<MiMetadata> settings; // @8
};

struct CaptureRequest {  // 168 bytes
    uint32_t frameNumber;                                    // @0
    StreamBuffer inputBuffer;                                // @8
    std::vector<StreamBuffer> outputBuffers;                 // @96
    std::shared_ptr<MiMetadata> settings;                    // @120
    std::vector<PhysicalCameraSetting> physicalCameraSettings; // @136
    int32_t inputWidth;                                      // @160
    int32_t inputHeight;                                     // @164
};

struct BufferCache {  // 16 bytes
    int32_t streamId;  // @0
    uint64_t bufferId; // @8
};

struct PhysicalCameraMetadata {  // 24 bytes
    int32_t physicalCameraId;            // @0
    std::shared_ptr<MiMetadata> metadata; // @8
};

struct CaptureResult {  // 168 bytes
    uint32_t frameNumber;                                      // @0
    std::vector<StreamBuffer> outputBuffers;                   // @8
    StreamBuffer inputBuffer;                                  // @32
    uint32_t partialResult;                                    // @120
    std::shared_ptr<MiMetadata> result;                        // @128
    std::vector<PhysicalCameraMetadata> physicalCameraMetadata; // @144
};

struct ShutterMsg {  // 24 bytes
    uint32_t frameNumber;      // @0
    int64_t timestamp;         // @8
    int64_t readoutTimestamp;  // @16
};

struct ErrorMsg {  // 24 bytes
    uint32_t frameNumber;    // @0
    int32_t errorStreamId;   // @4
    uint64_t reserved8;      // @8
    int32_t errorCode;       // @16 (1 device, 2 request, 3 result, 4 buffer)
};

struct NotifyMsg {  // 32 bytes
    int32_t type;  // @0 (1 error, 2 shutter)
    union {
        ErrorMsg error;
        ShutterMsg shutter;
    } msg;         // @8
};

struct BufferRequest {  // 8 bytes
    int32_t streamId;              // @0
    int32_t numBuffersRequested;   // @4
};

struct StreamBufferRet {  // 40 bytes
    int32_t streamId;                  // @0
    uint32_t reserved4;                // @4
    int32_t status;                    // @8 (0 when buffers are present)
    std::vector<StreamBuffer> buffers; // @16
};

struct VendorTag {  // 40 bytes
    uint32_t tagId;       // @0
    std::string tagName;  // @8
    int32_t tagType;      // @32 (AOSP camera_metadata type)
};

struct VendorTagSection {  // 48 bytes
    std::string sectionName;      // @0
    std::vector<VendorTag> tags;  // @24
};

struct CameraResourceCost {  // 32 bytes
    int32_t resourceCost;                  // @0
    std::vector<int32_t> conflictingDevices; // @8
};

// Read by CustomizationIntf::createImageBuffer.
struct BufferParam {
    int32_t format;     // @0 (Android HAL pixel format)
    uint32_t width;     // @4
    uint32_t height;    // @8
    uint64_t usage;     // @16
    std::string name;   // @24
};

class IMicamProvider {
public:
    virtual ~IMicamProvider() = default;
    virtual int setCallback(const std::shared_ptr<IMicamProviderCallback>& callback) = 0;
    virtual int getVendorTags(std::vector<VendorTagSection>& sections) = 0;
    virtual int getCameraIdList(std::vector<int>& ids) = 0;
    virtual int getDeviceInterface(int id, std::shared_ptr<IMicamDevice>& device) = 0;
    virtual int notifyDeviceStateChange(DeviceState state) = 0;
    virtual int getConcurrentStreamingCameraIds(std::vector<std::vector<int>>& ids) = 0;
    virtual int isConcurrentStreamCombinationSupported(
            std::vector<CameraIdAndStreamCombination>& configs, bool& supported) = 0;
    virtual int overrideVendorTagSection(std::vector<VendorTagSection>& sections) = 0;
};

// Implemented by the core (and by mivi::service::AidlCameraProvider); camera ids are the adapter ids.
class IMicamProviderCallback {
public:
    virtual ~IMicamProviderCallback() = default;
    virtual void cameraDeviceStatusChange(int id, CameraDeviceStatus status) = 0;
    virtual void torchModeStatusChange(int id, TorchModeStatus status) = 0;
    virtual void physicalCameraDeviceStatusChange(int id, int physicalId, CameraDeviceStatus status) = 0;
};

class IMicamDevice {
public:
    virtual ~IMicamDevice() = default;
    virtual int getResourceCost(CameraResourceCost& cost) = 0;
    virtual int getCameraCharacteristics(std::shared_ptr<MiMetadata>& characteristics) = 0;
    virtual int setTorchMode(TorchMode mode) = 0;
    virtual int open(const std::shared_ptr<IMicamDeviceCallback>& callback,
                     std::shared_ptr<IMicamDeviceSession>& session) = 0;
    virtual int dumpState(int fd, const std::vector<std::string>& args) = 0;
    virtual int getPhysicalCameraCharacteristics(int id,
                                                 std::shared_ptr<MiMetadata>& characteristics) = 0;
    virtual int isStreamCombinationSupported(const StreamConfiguration& config, bool& supported) = 0;
    virtual int turnOnTorchWithStrengthLevel(int level) = 0;
    virtual int getTorchStrengthLevel(int& level) = 0;
};

class IMicamDeviceSession {
public:
    virtual ~IMicamDeviceSession() = default;
    virtual int constructDefaultRequestSettings(RequestTemplate type,
                                                std::shared_ptr<MiMetadata>& settings) = 0;
    virtual int configureStreams(const StreamConfiguration& config,
                                 HalStreamConfiguration& halConfig) = 0;
    virtual int processCaptureRequest(const std::vector<CaptureRequest>& requests,
                                      const std::vector<BufferCache>& cachesToRemove,
                                      uint32_t& numRequestProcessed) = 0;
    virtual int flush() = 0;
    virtual int close() = 0;
    virtual int signalStreamFlush(const std::vector<int>& streamIds, uint32_t streamConfigCounter) = 0;
    virtual int isReconfigurationRequired(const std::shared_ptr<MiMetadata>& oldParams,
                                          const std::shared_ptr<MiMetadata>& newParams,
                                          bool& required) = 0;
    virtual int switchToOffline(const std::vector<int>& streamsToKeep,
                                CameraOfflineSessionInfo& info,
                                std::shared_ptr<IMicamOfflineSession>& session) = 0;
    virtual int repeatingRequestEnd(int frameNumber, const std::vector<int>& streamIds) = 0;
};

class IMicamDeviceCallback {
public:
    virtual ~IMicamDeviceCallback() = default;
    virtual void processCaptureResult(const std::vector<CaptureResult>& results) = 0;
    virtual void notify(const std::vector<NotifyMsg>& msgs) = 0;
    virtual void requestStreamBuffers(
            const std::vector<BufferRequest>& requests,
            std::function<void(BufferRequestStatus, const std::vector<StreamBufferRet>&)> done) = 0;
    virtual void returnStreamBuffers(const std::vector<StreamBuffer>& buffers) = 0;
};

// Image buffer handed to plugins; getHandle's return convention is not verified yet.
class IImageBuffer {
public:
    virtual ~IImageBuffer() = default;
    virtual int getFormat() const = 0;
    virtual uint32_t getWidth() const = 0;
    virtual uint32_t getHeight() const = 0;
    virtual size_t getBufStridesInBytes(size_t plane) const = 0;
    virtual size_t getBufSizeInBytes(size_t plane) const = 0;
    virtual size_t getPlaneCount() const = 0;
    virtual size_t getBufferSize() const = 0;
    virtual int getFd() const = 0;
    virtual void* getBufVA(size_t plane) const = 0;
    virtual const native_handle* getHandle() const = 0;
};

}  // namespace micam

// --- Platform information (adapter::PlatformInfoHolder) ----------------------------------------

namespace miholder {
enum MiSensorType : int32_t {};
enum PositionFlag : int32_t {};
struct PlatformBuffer;
struct ShiftData;
struct FovAlignStreamingData;
struct EISShiftData;
struct SATDebugInfo;
struct aiSceneTuningResult;
struct MiSize;
struct MiRect;
struct Hal3APolicy;
struct SYNCCACHE_CONTROL;
// getFaceData result: 504-byte POD (the MTK version zeroes all of it first).
struct MiFaceData {
    uint8_t raw[504];
};
}  // namespace miholder

namespace miFs {
enum FeatureSettingType : int32_t {};
struct MiCustomFeatureParam;
struct MiAppModuleParam;
}  // namespace miFs

namespace adapter {

// Sensor sample vectors whose element type is unknown: the adapter only returns them empty, and
// an empty std::vector has the same layout for every element type.
using OpaqueVector = std::vector<uint8_t>;

// 80 virtual slots (listing index 2..81 in out/analysis/micam-adapter/rodin-adapter.vt). The
// defaults are the MTK ones: "ret", 0, -1, 1, or an empty object.
class PlatformInfoHolder {
public:
    virtual ~PlatformInfoHolder() = default;                                            // 2, 3
    virtual void init() {}                                                              // 4
    virtual void uninit() {}                                                            // 5
    virtual int getPhysicalCameraIds(std::shared_ptr<MiMetadata> meta, std::vector<int>& ids) {
        return 0;                                                                       // 6
    }
    virtual int slot7() { return -1; }                                                  // 7
    virtual int slot8() { return 1; }                                                   // 8
    virtual void slot9() {}                                                             // 9
    virtual int slot10() { return 0; }                                                  // 10
    virtual int slot11() { return 0; }                                                  // 11
    virtual int slot12() { return 0; }                                                  // 12
    virtual int slot13() { return 0; }                                                  // 13
    virtual int slot14() { return 0; }                                                  // 14
    virtual int createFDInstance(const char* name, int id) { return 0; }                // 15
    virtual int slot16() { return 0; }                                                  // 16
    virtual int slot17() { return 0; }                                                  // 17
    virtual bool enableSensor(const char* name, miholder::MiSensorType type, uint32_t rate) {
        return false;                                                                   // 18
    }
    virtual int slot19() { return 0; }                                                  // 19
    virtual bool disableSensor(const char* name, miholder::MiSensorType type) { return false; } // 20
    virtual miholder::MiFaceData getFaceData(int64_t ts, int64_t tolerance, int8_t type, int id);
    virtual int slot22() { return 0; }                                                  // 22
    virtual OpaqueVector getAccData(const char* name, int count) { return {}; }         // 23
    virtual OpaqueVector getGyroData(const char* name, int count) { return {}; }        // 24
    virtual OpaqueVector sensorData25(const char* name, int count) { return {}; }       // 25
    virtual OpaqueVector sensorData26(const char* name, int count) { return {}; }       // 26
    virtual OpaqueVector sensorData27(const char* name, int count) { return {}; }       // 27
    virtual OpaqueVector sensorData28(const char* name, int count) { return {}; }       // 28
    virtual OpaqueVector getOISData(const char* name, int count) { return {}; }         // 29
    virtual OpaqueVector getAFData(const char* name, int count) { return {}; }          // 30
    virtual std::unordered_map<uint32_t, uint32_t> getSensorId2RoleIdMap() { return {}; } // 31
    virtual int getBufferHandle(miholder::PlatformBuffer* buffer) { return 0; }         // 32
    virtual int returnBufferHandle(miholder::PlatformBuffer* buffer) { return 0; }      // 33
    virtual int fillBuffer(miholder::PlatformBuffer* buffer) { return 0; }              // 34
    virtual int addShiftData(const miholder::ShiftData& data, bool storage) { return 0; } // 35
    virtual int getShiftData(miholder::ShiftData& data, int64_t ts) { return 0; }       // 36
    virtual int addStorageShiftDatasMap(int64_t ts) { return 0; }                       // 37
    virtual int addStorageShiftData(int64_t ts) { return 0; }                           // 38
    virtual int clearStorageShiftDatasMap() { return 0; }                               // 39
    virtual int addFovAlignData(const miholder::FovAlignStreamingData& data) { return 0; } // 40
    virtual int getFovAlignData(miholder::FovAlignStreamingData& data, miholder::PositionFlag flag) {
        return 0;                                                                       // 41
    }
    virtual int addEisShiftData(const miholder::EISShiftData& data) { return 0; }       // 42
    virtual int getEisShiftData(miholder::EISShiftData& data, miholder::PositionFlag flag) {
        return 0;                                                                       // 43
    }
    virtual int addMotionVideoResult(const int64_t& result) { return 0; }               // 44
    virtual int getMotionVideoResult(int64_t& result) { return 0; }                     // 45
    virtual int addMotionCapStatus(const int& status) { return 0; }                     // 46
    virtual int resetMotionCapStatus() { return 0; }                                    // 47
    virtual int getMotionCapStatus(int& status) { return 0; }                           // 48
    virtual int addDxgVideoStatus(const int& status) { return 0; }                      // 49
    virtual int getDxgVideoStatus(int& status) { return 0; }                            // 50
    virtual int addSATDebugInfo(const miholder::SATDebugInfo& info) { return 0; }       // 51
    virtual int getSATDebugInfo(miholder::SATDebugInfo& info, uint32_t frame) { return 0; } // 52
    virtual int addAiSceneTuningResult(const miholder::aiSceneTuningResult& result) { return 0; } // 53
    virtual int getAiSceneTuningResult(miholder::aiSceneTuningResult& result, uint32_t frame) {
        return 0;                                                                       // 54
    }
    virtual int addTripodValue(uint32_t value) { return 0; }                            // 55
    virtual int getTripodValue(uint32_t& value) { return 0; }                           // 56
    virtual int getRawResById(int id) { return 0; }                                     // 57
    virtual int getSensorSize(int id, uint32_t mode, miholder::MiSize& size) { return 0; } // 58
    virtual int getSensorSize(int id, int roleId, uint32_t mode, int scenario, miholder::MiSize& size,
                              uint8_t flag, bool binning) {
        return 0;                                                                       // 59
    }
    virtual int getSensorFPS(int id, uint32_t mode, int& fps) { return 0; }             // 60
    virtual std::set<uint32_t> getSeamlessSwitchSupported(std::vector<int> ids) { return {}; } // 61
    virtual int get3APolicy(int id, miholder::Hal3APolicy& policy) { return 0; }        // 62
    virtual int getSensorRawFmtType(int id, uint32_t& type) { return 0; }               // 63
    virtual int getSensorStatusMap(uint32_t id, std::unordered_map<uint32_t, uint32_t>& map) {
        return 0;                                                                       // 64
    }
    virtual int getPoweredOnSensorList(uint32_t id, std::vector<uint32_t>& list) { return 0; } // 65
    virtual int getMainYuvSize(uint32_t id,
                               std::unordered_map<uint32_t, miholder::MiSize>& sizes) {
        return 0;                                                                       // 66
    }
    virtual int getConfigCropRegion(const std::shared_ptr<const MiMetadata>& meta,
                                    miholder::MiRect& region) {
        return 0;                                                                       // 67
    }
    virtual int grallocExtraPerform(const native_handle** handle, int64_t op) { return 0; } // 68
    virtual int getDxgSensorMode(int& mode) { return 0; }                               // 69
    virtual int getCurMasterCameraID(uint32_t& id) { return 0; }                        // 70
    virtual int getCaptureDoneState(uint32_t& state) { return 0; }                      // 71
    virtual int syncPlatformBuffer(void* buffer, const miholder::SYNCCACHE_CONTROL& control) {
        return 0;                                                                       // 72
    }
    virtual int setFovRefineInfo(std::vector<uint32_t>& info) { return 0; }             // 73
    virtual int getFovRefineInfo(std::vector<uint32_t>& info) { return 0; }             // 74
    virtual int updateFaceData(int64_t ts, int64_t tolerance, int8_t type,
                               std::shared_ptr<MiMetadata>& meta) {
        return 0;                                                                       // 75
    }
    virtual int slot76() { return 0; }                                                  // 76
    virtual int addAsdInfo(uint64_t frame, std::string& info) { return 0; }             // 77
    virtual std::string getSpecificAsdInfo(uint64_t frame) { return {}; }               // 78
    virtual int queryFeatureSetting(std::shared_ptr<MiMetadata>& meta, uint32_t& feature,
                                    std::vector<std::shared_ptr<MiMetadata>>& out, uint32_t mode) {
        return 0;                                                                       // 79
    }
    virtual void slot80() {}                                                            // 80
    virtual int getDeviceOrientation(int id) { return 0; }                              // 81
};

class FeatureSettingDec {
public:
    virtual ~FeatureSettingDec() = default;
    virtual bool isSupported() { return false; }
    virtual void updateMeta(std::shared_ptr<MiMetadata>& meta) {}
    virtual int updateCustomFeature(miFs::MiCustomFeatureParam& param, bool enable) { return 0; }
    virtual int updateAppModuleName(miFs::MiAppModuleParam& param, bool enable) { return 0; }
};

class CustomizationIntf {
public:
    virtual ~CustomizationIntf() = default;
    virtual std::shared_ptr<MetaImplBase> createMetadata() = 0;
    virtual std::shared_ptr<MetaImplBase> createMetadata(const camera_metadata* meta,
                                                         OwnerShip ownership) = 0;
    // 0 on success.
    virtual int convertNameToId(const char* name, uint32_t* tag) = 0;
    virtual std::shared_ptr<micam::IImageBuffer> createImageBuffer(const micam::BufferParam& param) = 0;
    // MTK post-processing mediator; no Exynos equivalent.
    virtual std::shared_ptr<void> createMediator() { return {}; }
    virtual bool isPrivateImageBufferFormat(int format) { return false; }
    virtual void slot10() {}
};

// Returned by extern "C" GetInstance() (dlsym'd by metadatautils, the policy, the sensor policy,
// the FPS checker and most plugins).
class AdapterManager {
public:
    virtual ~AdapterManager() = default;
    virtual int Init() = 0;
    virtual CustomizationIntf* GetCustomization() = 0;
    virtual std::shared_ptr<PlatformInfoHolder> GetHolderInstance() = 0;
    virtual std::shared_ptr<FeatureSettingDec> GetFeatureSettingDecisionInstance(
            miFs::FeatureSettingType type) = 0;
};

}  // namespace adapter

// The only symbol libmicamera_hal_core.so imports from libmicamera_adapter.so.
std::shared_ptr<micam::IMicamProvider> getAdapterProviderInstance();
extern "C" adapter::AdapterManager* GetInstance();
