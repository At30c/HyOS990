// HyOS990: interface declaration reconstructed for interoperability from the transaction codes and
// parcel layout of the Qualcomm vendor.qti.hardware.wifidisplaysession_aidl V1 NDK library of HyperOS
// (nezha). Method order gives the transaction codes (alphabetical, from 1). By At30c, GPL-3.0-or-later.
package vendor.qti.hardware.wifidisplaysession_aidl;

import vendor.qti.hardware.wifidisplaysession_aidl.Uibc_key_event_parms;
import vendor.qti.hardware.wifidisplaysession_aidl.Uibc_rotate_event_parms;
import vendor.qti.hardware.wifidisplaysession_aidl.Uibc_scroll_event_parms;
import vendor.qti.hardware.wifidisplaysession_aidl.Uibc_touch_event_parms;
import vendor.qti.hardware.wifidisplaysession_aidl.Uibc_zoom_event_parms;

@VintfStability
parcelable Uibc_event_parms {
    Uibc_touch_event_parms touch;
    Uibc_key_event_parms key;
    Uibc_zoom_event_parms zoom;
    Uibc_scroll_event_parms scroll;
    Uibc_rotate_event_parms rotate;
}
