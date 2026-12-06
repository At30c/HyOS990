// HyOS990: compile-time checks of micam_adapter/abi.h against the offsets decoded from the rodin
// binaries (docs/micam-adapter.md). By At30c, GPL-3.0-or-later.
#include "micam_adapter/abi.h"

#pragma clang diagnostic ignored "-Winvalid-offsetof"

#define AT(type, member, offset) static_assert(offsetof(type, member) == (offset), #type "::" #member)
#define SIZE(type, size) static_assert(sizeof(type) == (size), "sizeof " #type)

static_assert(sizeof(std::string) == 24 && sizeof(std::vector<int>) == 24, "libc++ layout");
static_assert(sizeof(std::shared_ptr<void>) == 16, "libc++ layout");
// bionic pthread types are 4-byte aligned: 40 + 48 + 48 + 4, so the derived data of
// MetaImplBase (mutex@24) starts at the next 8-byte boundary, 168.
SIZE(std::shared_mutex, 140);
SIZE(std::set<uint32_t>, 24);
using U32Map = std::unordered_map<uint32_t, uint32_t>;
SIZE(U32Map, 40);
SIZE(std::function<void()>, 48);

SIZE(Content, 40);
AT(Content, type, 24);
AT(Content, count, 32);
SIZE(MiEntry, 32);
AT(MiEntry, type, 8);
AT(MiEntry, count, 16);
AT(MiEntry, data, 24);
SIZE(MiMetadata, 224);

// Derived data starts at 168 (the MTK implementation keeps its IMetadata there).
AT(adapter::MetaImplBase, mutex, 24);
SIZE(adapter::MetaImplBase, 168);

using namespace micam;
SIZE(Stream, 168);
AT(Stream, usage, 24);
AT(Stream, bufferSize, 32);
AT(Stream, physicalCameraId, 44);
AT(Stream, groupId, 48);
AT(Stream, sensorPixelModesUsed, 56);
AT(Stream, dynamicRangeProfile, 80);
AT(Stream, useCase, 88);
AT(Stream, colorSpace, 96);
AT(Stream, owner, 100);
AT(StreamConfiguration, operationMode, 24);
AT(StreamConfiguration, sessionParams, 32);
AT(StreamConfiguration, streamConfigCounter, 48);
AT(StreamConfiguration, multiResolutionInputImage, 52);
SIZE(HalStream, 40);
AT(HalStream, producerUsage, 8);
AT(HalStream, consumerUsage, 16);
AT(HalStream, maxBuffers, 24);
AT(HalStream, physicalCameraId, 32);
AT(HalStream, supportOffline, 36);
SIZE(StreamBuffer, 88);
AT(StreamBuffer, buffer, 8);
AT(StreamBuffer, coreData0, 16);
AT(StreamBuffer, coreData1, 32);
AT(StreamBuffer, bufferId, 48);
AT(StreamBuffer, status, 56);
AT(StreamBuffer, acquireFence, 60);
AT(StreamBuffer, releaseFence, 68);
SIZE(PhysicalCameraSetting, 24);
SIZE(CaptureRequest, 168);
AT(CaptureRequest, inputBuffer, 8);
AT(CaptureRequest, outputBuffers, 96);
AT(CaptureRequest, settings, 120);
AT(CaptureRequest, physicalCameraSettings, 136);
AT(CaptureRequest, inputWidth, 160);
AT(CaptureRequest, inputHeight, 164);
SIZE(BufferCache, 16);
SIZE(PhysicalCameraMetadata, 24);
SIZE(CaptureResult, 168);
AT(CaptureResult, outputBuffers, 8);
AT(CaptureResult, inputBuffer, 32);
AT(CaptureResult, partialResult, 120);
AT(CaptureResult, result, 128);
AT(CaptureResult, physicalCameraMetadata, 144);
SIZE(ShutterMsg, 24);
AT(ShutterMsg, timestamp, 8);
AT(ShutterMsg, readoutTimestamp, 16);
AT(ErrorMsg, errorStreamId, 4);
AT(ErrorMsg, errorCode, 16);
SIZE(NotifyMsg, 32);
AT(NotifyMsg, msg, 8);
SIZE(BufferRequest, 8);
SIZE(StreamBufferRet, 40);
AT(StreamBufferRet, status, 8);
AT(StreamBufferRet, buffers, 16);
SIZE(VendorTag, 40);
AT(VendorTag, tagName, 8);
AT(VendorTag, tagType, 32);
SIZE(VendorTagSection, 48);
AT(VendorTagSection, tags, 24);
SIZE(CameraResourceCost, 32);
AT(CameraResourceCost, conflictingDevices, 8);
AT(BufferParam, usage, 16);
AT(BufferParam, name, 24);
SIZE(miholder::MiFaceData, 504);
