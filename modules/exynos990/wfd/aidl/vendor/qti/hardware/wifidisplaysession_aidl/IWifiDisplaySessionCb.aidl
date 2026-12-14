// HyOS990: interface declaration reconstructed for interoperability from the transaction codes and
// parcel layout of the Qualcomm vendor.qti.hardware.wifidisplaysession_aidl V1 NDK library of HyperOS
// (nezha). Method order gives the transaction codes (alphabetical, from 1). By At30c, GPL-3.0-or-later.
package vendor.qti.hardware.wifidisplaysession_aidl;

import vendor.qti.hardware.wifidisplaysession_aidl.Uibc_event_t;
import vendor.qti.hardware.wifidisplaysession_aidl.WFDMediaTrackType;

@VintfStability
interface IWifiDisplaySessionCb {
    int notify(long instance, String eventName, in String[] params);
    int notifyMediaTrackCreated(long instance, long trackObj, WFDMediaTrackType type);
    int notifyMediaTrackDeleted(long instance, long trackObj);
    int notifyUIBCGenericEvent(in Uibc_event_t event, long instance);
    int notifyUIBCHIDEvent(in byte[] report, byte length, byte type);
}
