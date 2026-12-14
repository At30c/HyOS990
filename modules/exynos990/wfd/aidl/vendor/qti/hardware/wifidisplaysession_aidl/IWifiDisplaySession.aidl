// HyOS990: interface declaration reconstructed for interoperability from the transaction codes and
// parcel layout of the Qualcomm vendor.qti.hardware.wifidisplaysession_aidl V1 NDK library of HyperOS
// (nezha). Method order gives the transaction codes (alphabetical, from 1). By At30c, GPL-3.0-or-later.
package vendor.qti.hardware.wifidisplaysession_aidl;

import vendor.qti.hardware.wifidisplaysession_aidl.DeviceInfo;
import vendor.qti.hardware.wifidisplaysession_aidl.IWifiDisplaySessionCb;
import vendor.qti.hardware.wifidisplaysession_aidl.WFDRuntimeCommands;

@VintfStability
interface IWifiDisplaySession {
    void createSession(in IWifiDisplaySessionCb cb, long clientData, in DeviceInfo local,
            in DeviceInfo peer, out int[] status, out long[] instance);
    int destroysession(long instance);
    int disableUIBCSession(long instance, int id);
    int enableUIBCSession(long instance, int id);
    int executeRuntimeCmd(long instance, WFDRuntimeCommands cmd);
    void getCommonResolutionBitmap(long instance, out int[] status, out long[] bitmap);
    void getConfigItems(long instance, out int[] status, out String[] items);
    void getNegotiatedResolutionBitmap(long instance, out int[] status, out long[] bitmap);
    void getSessionResolution(long instance, out int[] status, out int[] width, out int[] height);
    int negotiateRtpTransportType(long instance, int transportType, int bufferLengthMs, int port);
    int pause(long instance);
    int play(long instance);
    int queryTCPSupport(long instance);
    int sendAvFormatChange(long instance, int codec, int profile, int level, int formatType,
            long value, in int[] resParams);
    int sendIDRRequest(long instance);
    int setAVMode(long instance, int mode);
    int setBitrateValue(long instance, int value);
    int setDecoderLatencyValue(long instance, int latency);
    int setRtpTransportType(long instance, int transportType);
    int setSessionResolution(long instance, int formatType, long value, in int[] resParams);
    int setUIBCSession(long instance, int id);
    int standby(long instance);
    int start(long instance);
    int startUIBCDataPath(long instance);
    int stop(long instance);
    int stopUIBCDataPath(long instance);
    int tcpPlaybackControlCmd(long instance, int cmdType, int cmdVal);
    int teardown(long instance, boolean isRTSP);
}
