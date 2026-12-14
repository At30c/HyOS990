// HyOS990: interface declaration reconstructed for interoperability from the transaction codes and
// parcel layout of the Qualcomm vendor.qti.hardware.wifidisplaysession_aidl V1 NDK library of HyperOS
// (nezha). Method order gives the transaction codes (alphabetical, from 1). By At30c, GPL-3.0-or-later.
package vendor.qti.hardware.wifidisplaysession_aidl;

import vendor.qti.hardware.wifidisplaysession_aidl.AudioInfo;
import vendor.qti.hardware.wifidisplaysession_aidl.VideoInfo;

@VintfStability
parcelable MediaInfo {
    @VintfStability
    parcelable TrackInfo {
        AudioInfo audioInfo;
        VideoInfo videoInfo;
    }
    int int0;
    TrackInfo trackInfo;
}
