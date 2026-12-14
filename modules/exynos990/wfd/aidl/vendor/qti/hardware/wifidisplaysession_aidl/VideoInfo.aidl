// HyOS990: interface declaration reconstructed for interoperability from the transaction codes and
// parcel layout of the Qualcomm vendor.qti.hardware.wifidisplaysession_aidl V1 NDK library of HyperOS
// (nezha). Method order gives the transaction codes (alphabetical, from 1). By At30c, GPL-3.0-or-later.
package vendor.qti.hardware.wifidisplaysession_aidl;

@VintfStability
parcelable VideoInfo {
    // Field order as printed by the HyperOS client toString (V2 appends hdrInfo, is10BitProfile).
    int nHeight;
    int nWidth;
    int nFrameRate;
    int nMinBuffersReq;
    int nCanSkipFrames;
    int nMaxFrameSkipIntervalMs;
    int nIDRIntervalMs;
    // 0 = WFD_SESSION_VIDEO_FORMAT_YCbCr, 1 = WFD_SESSION_VIDEO_FORMAT_ARGB32
    int eColorFmt;
    boolean bEnableUBWC;
}
