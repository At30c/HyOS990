// HyOS990: interface declaration reconstructed for interoperability from the transaction codes and
// parcel layout of the Qualcomm vendor.qti.hardware.wifidisplaysession_aidl V1 NDK library of HyperOS
// (nezha). Method order gives the transaction codes (alphabetical, from 1). By At30c, GPL-3.0-or-later.
package vendor.qti.hardware.wifidisplaysession_aidl;

import vendor.qti.hardware.wifidisplaysession_aidl.IWifiDisplaySessionAudioTrackCb;
import vendor.qti.hardware.wifidisplaysession_aidl.MediaInfo;

@VintfStability
interface IWifiDisplaySessionAudioTrack {
    void createMediaTrack(long trackObj, long clientData, in IWifiDisplaySessionAudioTrackCb cb,
            out long[] status, out long[] instance, in String name);
    void destroyMediaTrack(long instance);
    void getTrackInfo(long instance, out int[] status, out MediaInfo info);
    void setProxyAvailability(long instance, boolean available);
    void setProxyInvalid(long instance);
}
