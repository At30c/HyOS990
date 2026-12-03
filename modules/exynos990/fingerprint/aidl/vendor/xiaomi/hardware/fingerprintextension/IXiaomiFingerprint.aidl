/*
 * HyOS990: the Xiaomi fingerprint extension as HyperOS calls it, reconstructed from the client
 * stub in miui-services.jar (vendor.xiaomi.hardware.fingerprintextension.IXiaomiFingerprint,
 * VERSION 1, HASH 1ed45089cc89154986c15fc1c591d72e9ac7ae0d): one method, transaction 1.
 */
package vendor.xiaomi.hardware.fingerprintextension;

@VintfStability
interface IXiaomiFingerprint {
    int extCmd(int cmd, int param);
}
