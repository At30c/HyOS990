// HyOS990: interface declaration reconstructed for interoperability from the transaction codes and
// parcel layout of the Qualcomm vendor.qti.hardware.wifidisplaysession_aidl V1 NDK library of HyperOS
// (nezha). Method order gives the transaction codes (alphabetical, from 1). By At30c, GPL-3.0-or-later.
package vendor.qti.hardware.wifidisplaysession_aidl;

import vendor.qti.hardware.wifidisplaysession_aidl.VideoInfo;

@VintfStability
interface IWifiDisplaySessionVideoTrackCb {
    int resetFrameSkip(long clientData);
    int setFreeBuffer(long clientData, long bufferId);
    int trackInfoUpdated(long clientData, in VideoInfo info);
    int trackPause(long clientData);
    int trackResume(long clientData);
    int trackStart(long clientData);
    int trackStop(long clientData);
}
