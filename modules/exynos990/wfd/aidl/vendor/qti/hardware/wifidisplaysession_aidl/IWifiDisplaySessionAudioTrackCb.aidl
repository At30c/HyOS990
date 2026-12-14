// HyOS990: interface declaration reconstructed for interoperability from the transaction codes and
// parcel layout of the Qualcomm vendor.qti.hardware.wifidisplaysession_aidl V1 NDK library of HyperOS
// (nezha). Method order gives the transaction codes (alphabetical, from 1). By At30c, GPL-3.0-or-later.
package vendor.qti.hardware.wifidisplaysession_aidl;

import vendor.qti.hardware.wifidisplaysession_aidl.MediaInfo;

@VintfStability
interface IWifiDisplaySessionAudioTrackCb {
    int audioProxyClosed(long clientData);
    int isProxyAvailable(long clientData);
    int pause(long clientData);
    int resume(long clientData);
    int start(long clientData);
    int stop(long clientData);
    int trackInfoUpdated(long clientData, in MediaInfo info);
}
