# Binder interfaces HyperOS calls (from the nezha donor proxies, 27/11/2026)

Method lists read from the exported `Bp*` symbols of the donor NDK libraries
(`vendor/lib64/*-ndk.so`); transaction codes, parcel order and the meaning of each argument are
still to be read from the proxies and from the system clients (see `mapping.md`).

## `vendor.qti.hardware.perf2.IPerf/default` (Qualcomm perf HAL, V1)

Library `vendor.qti.hardware.perf2-V1-ndk.so`.

```
int  perfLockAcquire(int handle, int duration, int[] boostsList, int[] reserved)
void perfLockRelease(int handle, int[] reserved)
int  perfLockAcqAndRelease(int handle, int duration, int[] boostsList, int[] reserved)
void perfLockCmd(int cmd, int reserved)
int  perfHint(int hint, String pkgName, int duration, int type, int[] reserved)
int  perfHintAcqRel(int handle, int hint, String pkgName, int duration, int type, int[] reserved)
int  perfHintRenew(int handle, int hint, String pkgName, int duration, int type, int[] reserved)
void perfHintAsync(int handle, int hint, String pkgName, int duration, int type, int[] reserved)
int  perfProfile(int handle, int profile, int reserved)
void perfEvent(int eventId, String pkgName, int[] reserved)
int  perfGetFeedback(int featureId, String pkgName, int[] reserved)
int  perfAsyncRequest(int cmd, String userDataStr, int[] params)
String perfSyncRequest(int cmd, String userDataStr, int[] params)
String perfGetProp(String prop, String defaultVal)
int  perfSetProp(String prop, String value)
int  perfCallbackRegister(IPerfCallback callback, int clientId)
int  perfCallbackDeregister(IPerfCallback callback, int clientId)
```

Callback `IPerfCallback.notifyCallback(int hint, String userDataStr, int userData1,
int userData2, int[] reserved)`. Argument names follow the Qualcomm convention; the C++ proxy only
gives the types.

## `vendor.xiaomi.hardware.uniperf.IUniperf/default` (Xiaomi, V1)

Library `vendor.xiaomi.hardware.uniperf-V1-ndk.so`.

```
void perfHintAsync(long handle, int hint, int duration, int type, String pkgName, int[] params)
void perfHintUpdate(long handle, long newHandle, int hint, int duration, int type, String pkgName, int[] params)
void perfLockAcquireAsync(long handle, int duration, int[] boostsList, int[] params)
void perfLockAcquireUpdate(long handle, long newHandle, int duration, int[] boostsList, int[] params)
void perfReleaseAsync(long handle, int[] params)
void perfSetFreqlevel(long handle, int duration, int[] levels, int[] params)
void perfSetFreqlevelUpdate(long handle, long newHandle, int duration, int[] levels, int[] params)
int  perfGetFeedback(int featureId, String pkgName, int arg, int[] params)
String perfGetProp(String prop, String defaultVal)
bool perfEnableAsyncBinderFlag(int flag)
void perfSetMiSchedRelaxed(int arg)
void perfSetMiSchedSync(int arg)
int  perfGetPidQos(int pid)
int  perfGetTidQos(int tid)
bool perfSetTidQos(int tid, int qos, bool enable)
bool perfSetTidQosLevel(int tid, int qos, int level)
bool perfSetTaskRtg(int tid, int group)
bool perfResetTaskRtg(int tid)
```

The per-thread QoS (`*TidQos*`), the related thread group (`*TaskRtg`) and `perfSetMiSched*`
need kernel support (Xiaomi mi_sched / RTG on WALT); on Exynos they map to EMS (task boost,
ontime, prefer-perf) through the `hyperos_perf` driver.

## `vendor.xiaomi.aidl.mipowerhal.IMiPowerHalAIDLService/default` (Xiaomi, V2)

Library `vendor.xiaomi.aidl.mipowerhal-V2-ndk.so`. Power statistics for the battery/power
features, not performance:

```
bool enableProcessCpuTime(bool enable)
ICpuStatData[] getCpuStats()     IGpuStatData[] getGpuStats()     IDDRStatData[] getDDRStats()
IDDRStatDataMtk getDDRStatsMtk() IModemStatData[] getModemStats() IWifiStatData getWifiTime()
IWifiLpRatioData getWifiLpRatio() ISocketInfo[] getActiveSocketInfo()
bool sendCmdtoNative(int cmd, String arg)
bool registerCallback(IMiPowerHalAIDLCallback cb)   bool unregisterCallback(IMiPowerHalAIDLCallback cb)
bool registerHalCallback(String name, IMiPowerHalAIDLCallback cb)   bool unregisterHalCallback(String name)
```

Callback `IMiPowerHalAIDLCallback.notifyCommon(IGenericEvent event)`. Lower priority than the
two perf interfaces; it may be served later with the Exynos statistics (cpufreq time-in-state,
Mali DVFS time-in-state, DVFS manager MIF).

## Transaction codes (read from the `Bp*` proxies, 27/11/2026)

`oneway` = the proxy passes `FLAG_ONEWAY`; the others are synchronous (the client waits for the
reply), all with the vendor-stability flag. The HAL must answer the synchronous ones at once.

| Code | `IPerf` method | | Code | `IUniperf` method | |
|---|---|---|---|---|---|
| 1 | perfAsyncRequest | sync | 1 | perfLockAcquireAsync | oneway |
| 2 | perfCallbackDeregister | sync | 2 | perfLockAcquireUpdate | oneway |
| 3 | perfCallbackRegister | sync | 3 | perfHintAsync | oneway |
| 4 | perfEvent | oneway | 4 | perfHintUpdate | oneway |
| 5 | perfGetFeedback | sync | 5 | perfReleaseAsync | oneway |
| 6 | perfGetProp | sync | 6 | perfSetTidQos | sync |
| 7 | perfHint | sync | 7 | perfSetTidQosLevel | sync |
| 8 | perfHintAcqRel | sync | 8 | perfGetPidQos | sync |
| 9 | perfHintRenew | sync | 9 | perfGetTidQos | sync |
| 10 | perfLockAcqAndRelease | sync | 10 | perfSetTaskRtg | sync |
| 11 | perfLockAcquire | sync | 11 | perfResetTaskRtg | sync |
| 12 | perfLockCmd | sync | 12 | perfEnableAsyncBinderFlag | sync |
| 13 | perfLockRelease | sync | 13 | perfSetMiSchedRelaxed | oneway |
| 14 | perfProfile | sync | 14 | perfSetMiSchedSync | oneway |
| 15 | perfSetProp | sync | 15 | perfSetFreqlevel | oneway |
| 16 | perfSyncRequest | sync | 16 | perfSetFreqlevelUpdate | oneway |
| 17 | perfHintAsync | oneway | 17 | perfGetFeedback | sync |
| | | | 18 | perfGetProp | sync |

`perfHint`/`perfLockAcquire` (sync) return the handle the client later passes to
`perfLockRelease`; the HAL must allocate it locally and reply without waiting for the kernel.
