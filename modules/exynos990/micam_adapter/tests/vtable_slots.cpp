// HyOS990: host test of the virtual slot order of micam_adapter/abi.h against the rodin vtable
// listings (out/analysis/micam-adapter/rodin-adapter.vt, listing index - 2 = slot). The Itanium C++
// ABI lays out vtables the same way on x86_64 and AArch64, so this runs on the build host; the
// pointer-to-virtual-member representation is 1 + byte offset in the vtable.
// By At30c, GPL-3.0-or-later.
#include <cstdio>
#include <cstring>

#include "micam_adapter/abi.h"

static int failures;

template <typename F>
static void expect(const char* name, F fn, long slot) {
    static_assert(sizeof(F) == 2 * sizeof(long), "Itanium member function pointer");
    long raw[2];
    memcpy(raw, &fn, sizeof(raw));
    long got = (raw[0] - 1) / static_cast<long>(sizeof(void*));
    if ((raw[0] & 1) == 0 || got != slot) {
        printf("FAIL %s: slot %ld, expected %ld\n", name, got, slot);
        ++failures;
    }
}

// Listing index from the rodin dump; slots 0 and 1 are the destructors.
#define SLOT(cls, method, listing) expect(#cls "::" #method, &cls::method, (listing) - 2)
#define SLOT_AS(cls, method, type, listing) \
    expect(#cls "::" #method, static_cast<type>(&cls::method), (listing) - 2)

int main() {
    using namespace micam;
    SLOT(IMicamProvider, setCallback, 4);
    SLOT(IMicamProvider, getVendorTags, 5);
    SLOT(IMicamProvider, getCameraIdList, 6);
    SLOT(IMicamProvider, getDeviceInterface, 7);
    SLOT(IMicamProvider, notifyDeviceStateChange, 8);
    SLOT(IMicamProvider, getConcurrentStreamingCameraIds, 9);
    SLOT(IMicamProvider, isConcurrentStreamCombinationSupported, 10);
    SLOT(IMicamProvider, overrideVendorTagSection, 11);

    SLOT(IMicamDevice, getResourceCost, 4);
    SLOT(IMicamDevice, getCameraCharacteristics, 5);
    SLOT(IMicamDevice, setTorchMode, 6);
    SLOT(IMicamDevice, open, 7);
    SLOT(IMicamDevice, dumpState, 8);
    SLOT(IMicamDevice, getPhysicalCameraCharacteristics, 9);
    SLOT(IMicamDevice, isStreamCombinationSupported, 10);
    SLOT(IMicamDevice, turnOnTorchWithStrengthLevel, 11);
    SLOT(IMicamDevice, getTorchStrengthLevel, 12);

    SLOT(IMicamDeviceSession, constructDefaultRequestSettings, 4);
    SLOT(IMicamDeviceSession, configureStreams, 5);
    SLOT(IMicamDeviceSession, processCaptureRequest, 6);
    SLOT(IMicamDeviceSession, flush, 7);
    SLOT(IMicamDeviceSession, close, 8);
    SLOT(IMicamDeviceSession, signalStreamFlush, 9);
    SLOT(IMicamDeviceSession, isReconfigurationRequired, 10);
    SLOT(IMicamDeviceSession, switchToOffline, 11);
    SLOT(IMicamDeviceSession, repeatingRequestEnd, 12);

    // VendorCameraSession in libmicamera_hal_core: [13]..[16] after its session slots; the
    // callback interface is its second base, so its own listing starts again at 4.
    SLOT(IMicamDeviceCallback, processCaptureResult, 4);
    SLOT(IMicamDeviceCallback, notify, 5);
    SLOT(IMicamDeviceCallback, requestStreamBuffers, 6);
    SLOT(IMicamDeviceCallback, returnStreamBuffers, 7);

    // rodin-libmicamera_aidl_provider.vt (AidlCameraProvider, IMicamProviderCallback base).
    SLOT(IMicamProviderCallback, cameraDeviceStatusChange, 4);
    SLOT(IMicamProviderCallback, torchModeStatusChange, 5);
    SLOT(IMicamProviderCallback, physicalCameraDeviceStatusChange, 6);

    SLOT(IImageBuffer, getFormat, 4);
    SLOT(IImageBuffer, getWidth, 5);
    SLOT(IImageBuffer, getHeight, 6);
    SLOT(IImageBuffer, getBufStridesInBytes, 7);
    SLOT(IImageBuffer, getBufSizeInBytes, 8);
    SLOT(IImageBuffer, getPlaneCount, 9);
    SLOT(IImageBuffer, getBufferSize, 10);
    SLOT(IImageBuffer, getFd, 11);
    SLOT(IImageBuffer, getBufVA, 12);
    SLOT(IImageBuffer, getHandle, 13);

    using adapter::MetaImplBase;
    SLOT_AS(MetaImplBase, remove, int (MetaImplBase::*)(const char*), 4);
    SLOT_AS(MetaImplBase, remove, int (MetaImplBase::*)(uint32_t), 5);
    SLOT_AS(MetaImplBase, update, int (MetaImplBase::*)(const char*, void*, int, size_t), 6);
    SLOT_AS(MetaImplBase, update, int (MetaImplBase::*)(uint32_t, void*, int, size_t), 7);
    SLOT_AS(MetaImplBase, update, int (MetaImplBase::*)(const MetaImplBase&), 8);
    SLOT_AS(MetaImplBase, update,
            int (MetaImplBase::*)(const std::map<uint32_t, std::shared_ptr<Content>>&), 9);
    SLOT(MetaImplBase, toStringByTags, 10);
    SLOT(MetaImplBase, toString, 11);
    SLOT(MetaImplBase, dump, 12);
    SLOT(MetaImplBase, getMemoryInfo, 13);
    SLOT(MetaImplBase, isEmptyImpl, 14);
    SLOT(MetaImplBase, getEntryCountImpl, 15);
    SLOT_AS(MetaImplBase, findImpl, MiEntry (MetaImplBase::*)(const char*) const, 16);
    SLOT_AS(MetaImplBase, findImpl, MiEntry (MetaImplBase::*)(uint32_t) const, 17);
    SLOT(MetaImplBase, cloneImpl, 18);
    SLOT(MetaImplBase, safeguardImpl, 19);
    SLOT(MetaImplBase, toAndroidMetaImpl, 20);
    SLOT(MetaImplBase, toAndroidMetaReleaseImpl, 21);

    using adapter::CustomizationIntf;
    SLOT_AS(CustomizationIntf, createMetadata,
            std::shared_ptr<MetaImplBase> (CustomizationIntf::*)(), 4);
    SLOT_AS(CustomizationIntf, createMetadata,
            std::shared_ptr<MetaImplBase> (CustomizationIntf::*)(const camera_metadata*, OwnerShip), 5);
    SLOT(CustomizationIntf, convertNameToId, 6);
    SLOT(CustomizationIntf, createImageBuffer, 7);
    SLOT(CustomizationIntf, createMediator, 8);
    SLOT(CustomizationIntf, isPrivateImageBufferFormat, 9);
    SLOT(CustomizationIntf, slot10, 10);

    using adapter::AdapterManager;
    SLOT(AdapterManager, Init, 4);
    SLOT(AdapterManager, GetCustomization, 5);
    SLOT(AdapterManager, GetHolderInstance, 6);
    SLOT(AdapterManager, GetFeatureSettingDecisionInstance, 7);

    using adapter::FeatureSettingDec;
    SLOT(FeatureSettingDec, isSupported, 4);
    SLOT(FeatureSettingDec, updateMeta, 5);
    SLOT(FeatureSettingDec, updateCustomFeature, 6);
    SLOT(FeatureSettingDec, updateAppModuleName, 7);

    using adapter::PlatformInfoHolder;
    SLOT(PlatformInfoHolder, init, 4);
    SLOT(PlatformInfoHolder, uninit, 5);
    SLOT(PlatformInfoHolder, getPhysicalCameraIds, 6);
    SLOT(PlatformInfoHolder, slot9, 9);
    SLOT(PlatformInfoHolder, createFDInstance, 15);
    SLOT(PlatformInfoHolder, enableSensor, 18);
    SLOT(PlatformInfoHolder, disableSensor, 20);
    SLOT(PlatformInfoHolder, getFaceData, 21);
    SLOT(PlatformInfoHolder, getAccData, 23);
    SLOT(PlatformInfoHolder, getGyroData, 24);
    SLOT(PlatformInfoHolder, getOISData, 29);
    SLOT(PlatformInfoHolder, getAFData, 30);
    SLOT(PlatformInfoHolder, getSensorId2RoleIdMap, 31);
    SLOT(PlatformInfoHolder, getBufferHandle, 32);
    SLOT(PlatformInfoHolder, addShiftData, 35);
    SLOT(PlatformInfoHolder, addFovAlignData, 40);
    SLOT(PlatformInfoHolder, addMotionVideoResult, 44);
    SLOT(PlatformInfoHolder, addSATDebugInfo, 51);
    SLOT(PlatformInfoHolder, addTripodValue, 55);
    SLOT(PlatformInfoHolder, getRawResById, 57);
    SLOT_AS(PlatformInfoHolder, getSensorSize,
            int (PlatformInfoHolder::*)(int, uint32_t, miholder::MiSize&), 58);
    SLOT_AS(PlatformInfoHolder, getSensorSize,
            int (PlatformInfoHolder::*)(int, int, uint32_t, int, miholder::MiSize&, uint8_t, bool), 59);
    SLOT(PlatformInfoHolder, getSensorFPS, 60);
    SLOT(PlatformInfoHolder, getSeamlessSwitchSupported, 61);
    SLOT(PlatformInfoHolder, get3APolicy, 62);
    SLOT(PlatformInfoHolder, grallocExtraPerform, 68);
    SLOT(PlatformInfoHolder, getFovRefineInfo, 74);
    SLOT(PlatformInfoHolder, updateFaceData, 75);
    SLOT(PlatformInfoHolder, addAsdInfo, 77);
    SLOT(PlatformInfoHolder, getSpecificAsdInfo, 78);
    SLOT(PlatformInfoHolder, queryFeatureSetting, 79);
    SLOT(PlatformInfoHolder, slot80, 80);
    SLOT(PlatformInfoHolder, getDeviceOrientation, 81);

    if (failures == 0) printf("vtable slots: all match the rodin listings\n");
    return failures == 0 ? 0 : 1;
}
