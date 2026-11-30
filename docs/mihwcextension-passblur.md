# PassBlur dependency on `IMiHwcExtension`

## Chain confirmed in the donor binary

In the nezha Qualcomm executable, `0x53b40` calls
`AIBinder_setExtension` for the QTI client and `0x53bb0` publishes the
default Composer. The Xiaomi implementation calls the
`BnMiHwcExtension` constructor at `0x54e20` and follows its own registration path
at `0x54194`, which calls `AServiceManager_addService`. The registration
messages in the binary and the VINTF manifest corroborate this distinction.

In `libmisurfaceflinger.so`, the range `0x635bc–0x6369c` compares the
privacy mode with the previous one. On a change, it allocates eight bytes and
builds a vector with a single `int64_t` containing the new mode.
The call at `0x63694` is equivalent to `execMiCommands(1, 0, {newMode})`.
The code then caches the mode. The value `2` appears as the
client's fallback. The meaning of the values in the Qualcomm backend and
the link with PassBlur drawing remain unconfirmed.

Status: read-only investigation, interrupted at the user's request before
any patch, build, image generation, package, flash or reboot. This
document consolidates the collection `out/analysis/blur-live-20261117/`, the previous boot
logs and the mapping between the Xiaomi chain and the Exynos AIDL Composer.

## 1. Measured symptoms

The collection `out/analysis/blur-live-20261117/logcat.txt` records the sequence:

- `:5978` and `:5979`: `bgDrawFirstFrame retain pending passblur target id=2031 ...`
  and `id=2032 ... for next-frame retry`.
- `:5980`: `MiOutput: PassBlur nothing to draw for ...Launcher#2032`.
- `:5982`: `MI-SF : MiSurfaceFlingerImpl::setPrivacyMode AidlIntf is null`.
- `:5984`: `pass blur is NULL! widget_id=... blur_mode=1 blur_state=valid → clear cache & show transparent`.

Counts in the same capture:

| Text | Occurrences |
|---|---:|
| `PassBlur nothing to draw` | 192 |
| `MiSurfaceFlingerImpl::setPrivacyMode AidlIntf is null` | 192 |
| `retain pending passblur target` | 384 |
| `pass blur is NULL` | 136 |
| `show transparent` | 136 |

`out/analysis/blur-live-20261117/services.txt` and `logcat.txt` itself do not
contain `IMiHwcExtension/default`. The denial appears in earlier collections:

- `out/logs/logcat-boot.txt:4628` and `:4754`: `avc: denied { find }` for
  `vendor.xiaomi.hardware.display.mihwcextension.IMiHwcExtension/default`,
  `scontext=u:r:surfaceflinger:s0`,
  `tcontext=u:object_r:default_android_service:s0`, `permissive=0`.
- `out/logs/boot-pos-configuracao-20261117T162314Z/logcat-live.txt:475`.
- `out/logs/xiaomiaccount-loop-20261117T172141Z/logcat-all.txt:424`.

Other boot lines in `out/logs/logcat-boot.txt`:

- `:13689`: `[Primary display] privacy mode changed: -1 -> 0`.
- `:13691`: `MiSurfaceFlingerImpl::setPrivacyMode AidlIntf is null`.
- `:4749`: `ParseQsyncConfig: qsync_support:0`.
- `:4750`: `Qsync does not support!`.
- `:31030`: `DEVICE_ENABLE_PRIVACY = false`.

## 2. Properties and animations

The two suspect properties are not adjustments introduced by the port:

- `out/extract/hyperos/nezha/OS4.0.5.0.XPACNXM/fs/system/system/build.prop:194`:
  `ro.launcher.blur.appLaunch=0`.
- `out/extract/hyperos/nezha/OS4.0.5.0.XPACNXM/fs/system_ext/etc/build.prop:82`:
  `ro.miui.ui.font.animation=disable`.

The same values are in `out/port/y2slte/fs/system/system/build.prop:194` and
`out/port/y2slte/fs/system_ext/etc/build.prop:82`. The port's `system_ext`
`build.prop` is identical to the extracted one; the `system` one differs overall,
but keeps those two lines.

In `out/analysis/blur-live-20261117/getprop.txt`:

- `:1119`: `[ro.launcher.blur.appLaunch]: [0]`.
- `:1169`: `[ro.miui.ui.font.animation]: [disable]`.

`ro.miui.ui.font.animation` is used by
`out/port/y2slte/build/0e9230fe160ec11c/provision/smali/miuix/animation/font/VarFontUtils.smali:566-603`
as the key of `isFontAnimDisabled()`; that is, it affects font animation, not the
global window/transition animation.

`animator_duration_scale` does not exist in any stock/port `*.prop` nor in the
settings files of the collection. In
`out/analysis/blur-live-20261117/settings-global.txt` only these appear:

- `:332`: `transition_animation_scale=1.0`.
- `:369`: `window_animation_scale=1.0`.

The code reads the key with a fallback in
`out/port/y2slte/build/5e3bf2abdc9823c6/services/smali_classes4/com/android/server/wm/WindowManagerService.smali:7848-7867`,
so the absence of the key does not, by itself, prove that animation is off. Changing
these three properties before fixing the HAL would introduce another variable without
explaining the AVC and the `AidlIntf is null`.

## 3. What the donor publishes

The Xiaomi interface is declared in the Qualcomm Composer manifest, not in a
separate daemon:

- `out/extract/hyperos/nezha/OS4.0.5.0.XPACNXM/fs/vendor/etc/init/vendor.qti.hardware.display.composer-service.rc:1`:
  `service vendor.qti.hardware.display.composer /vendor/bin/hw/vendor.qti.hardware.display.composer-service`.
- The same RC declares `interface aidl android.hardware.graphics.composer3.IComposer/default`
  and `onrestart restart surfaceflinger`.
- `out/extract/hyperos/nezha/OS4.0.5.0.XPACNXM/fs/vendor/etc/vintf/manifest/vendor.qti.hardware.display.composer-service3_v4.xml:25-33`:
  `<name>vendor.xiaomi.hardware.display.mihwcextension</name>`, `<version>2</version>`,
  `<fqname>IMiHwcExtension/default</fqname>`.
- `out/extract/hyperos/nezha/OS4.0.5.0.XPACNXM/fs/system/system/etc/vintf/compatibility_matrix.device.xml:2451-2458`:
  the system matrix accepts versions `1-3`.
- `out/extract/hyperos/nezha/OS4.0.5.0.XPACNXM/fs/vendor/etc/selinux/vendor_service_contexts:212`:
  `vendor.xiaomi.hardware.display.mihwcextension.IMiHwcExtension/default u:object_r:vendor_hal_hwcextension_xiaomi_service:s0`.
- `vendor_sepolicy.cil:4759-4760` defines the type; `:18810` allows `find` to
  `hal_graphics_composer_client`; `:18812` allows `add find` to
  `hal_graphics_composer_server`.

The binary
`out/extract/hyperos/nezha/OS4.0.5.0.XPACNXM/fs/vendor/bin/hw/vendor.qti.hardware.display.composer-service`
contains `IMiHwcExtension` and `BnMiHwcExtension`; `llvm-nm` shows references to
`IMiHwcExtension::descriptor` and `BnMiHwcExtension::createBinder()`. It also
depends on Qualcomm libraries (`vendor.qti.hardware.display.composer3-V4-ndk.so`,
`vendor.qti.hardware.display.config-V13-ndk.so`, `libsdmcore.so`), which must not
be imported.

The generated AIDL libraries are separate and carry no Qualcomm dependencies:

- `out/extract/hyperos/nezha/OS4.0.5.0.XPACNXM/fs/vendor/lib64/vendor.xiaomi.hardware.display.mihwcextension-V2-ndk.so`.
- `out/port/y2slte/fs/system_ext/lib/vendor.xiaomi.hardware.display.mihwcextension-V3-ndk.so`.
- `out/port/y2slte/fs/system_ext/lib64/vendor.xiaomi.hardware.display.mihwcextension-V3-ndk.so`.

They depend only on `libbinder_ndk.so`, `libc++.so`, `libc.so`, `libm.so` and
`libdl.so`. The port copied the V3 libraries into `system_ext`, but registered no
service nor SELinux context/type.

## 4. What the Xiaomi consumer calls

In `out/port/y2slte/fs/system_ext/lib64/libmisurfaceflinger.so`:

- `MiHwcExtensionService::getOrConnectAidlIntf()` calls
  `AServiceManager_checkService@plt` at `0x8cdb4` and
  `IMiHwcExtension::fromBinder@plt` at `0x8cdcc`.
- `MiHwcExtensionService::setQsyncMode(int,QsyncMode)` calls
  `getOrConnectAidlIntf()` at `0x8d1f4`.
- `MiSurfaceFlingerImpl::setPrivacyMode(android::compositionengine::Output const*)`
  starts at `0x634c8` and calls `MiHwcExtensionService::execMiCommands(...)` at
  `0x63694`, with integer argument `1` and a vector on the stack; the full content
  of that vector has not been decoded yet.
- Strings present: full service name, `Failed to retrieve mi hwc AIDL binder`,
  `MiSurfaceFlingerImpl::setPrivacyMode AidlIntf is null`, `Got MiHwcExtension service`,
  `MiHwcExtension interface is null`, `Cannot access MiHwcExtension AIDL service`.

The message `PassBlur nothing to draw for %s` exists in
`out/port/y2slte/fs/system_ext/lib64/libsurfaceflinger.so` at the same position as in the
stock library (`strings` line 5897). The same file contains
`DisplayDevice::enablePrivacyShieldOverlay(int)`,
`SurfaceFlinger::enablePrivacyShieldOverlay(int)`,
`MiSurfaceFlingerStub::setPassBlurDrawingState(bool)`, `BackgroundBlurRadius`,
`BlurRegions` and `RenderEngine::BlurAlgorithm::KawaseDualFilterV2`.

The V3 interface was reconstructed from symbols; the AIDL hash found is
`ce8af91aee202e2b3a17c2937288f9d544bead16` (V2:
`20be543ce280cfc2041b1bca548314b178bdff7c`). Observed transactions:

| ID | Method |
|---:|---|
| 1 | `setQsyncMode(int, QsyncMode)` |
| 2 | `setPanelBrightness(int, int)` |
| 3 | `getPanelBrightness(int, int*)` |
| 4 | `notifyVirtualDisplayStatusToHwc(int)` |
| 5 | `hwcExtensionSetFeature(int, FeatureId, int)` |
| 6 | `notifyLayerFlagToHwc(int)` |
| 7 | `registerCallback(shared_ptr<IMiHwcExtensionCallback>, int*)` |
| 8 | `execMiCommands(int, long, vector<long>, int*)` |
| 9 | `sendMVInfo(int, vector<float>)` |
| 10 | `setMiPowerMode(long, int)` |
| 11 | `updateHWCCaseStatus(int, int, int, int)` |
| `0xffffff` | `getInterfaceVersion(int*)` |
| `0xfffffe` | `getInterfaceHash(string*)` |

There is also the callback `IMiHwcExtensionCallback::onHwcRequest(int, long, vector<long>, int*)`.
There is no `.aidl` source, generated header or AIDL snapshot of the interface in the extractions;
the methods above come from symbols and strings, without running Android binaries.

## 5. Open hypotheses

Two hypotheses coexist and neither has been proven nor excluded by the other:

1. **Index 0 guard in PassBlur**, recorded at the top of `AGENTS.md` and
   `CLAUDE.md`: the dump shows two `PassBlur` entries, Launcher#2032 with index 0 and
   NotificationShade with index 1; `cbz w27` at `0x615534` would discard precisely
   index 0. Static conclusion correlated with dumpsys, without dynamic
   instrumentation.
2. **Missing AIDL extension**, documented in this file: `surfaceflinger` gets
   `denied { find }`, `AidlIntf` stays null and the privacy/pass blur path
   does not complete, making the client show transparency.

No patch was applied for either. The priority order still needs
to be decided by the user; the symptoms are compatible with both layers.

## 6. Mapping to the Exynos Composer

The local contract has no Xiaomi hooks:

- `modules/exynos990/graphics_aidl/src/composer3_service_main.cpp:15-28` registers
  only `android.hardware.graphics.composer3.IComposer/default`.
- `out/port/y2slte/fs/vendor/etc/vintf/manifest/android.hardware.graphics.composer3-exynos990.xml:1-7`
  declares only Composer V5.
- `out/port/y2slte/fs/vendor/etc/init/android.hardware.graphics.composer3-service.exynos990.rc:1-6`
  starts only `vendor.graphics.composer3-exynos990`.
- No file in `modules/exynos990/graphics_aidl`, `port/`, `docs/` contains
  `PassBlur`, `IMiHwcExtension`, `MiHwcExtension`, `mihwcextension`,
  `setPrivacyMode` or `AidlIntf`.
- `modules/exynos990/graphics_aidl/include/hardware/hwcomposer2.h` does not expose
  `HWC2_FUNCTION_*` for blur, privacy, Qsync or Xiaomi extensions.
- `composer/aidl/android/hardware/graphics/composer3/LayerCommand.aidl:92-139`
  covers blend, color, composition, dataspace, frame and alpha; it does not cover blur/privacy.
- `DisplayCommand.aidl:19-36` covers layers, client target and brightness; it does not cover
  Xiaomi hooks.
- `src/composer3_contract.cpp:2008-2011` deliberately ignores brightness
  hints because the Exynos HWC2 has no equivalent entry.

Real conversion points in the local Composer:

| Area | File and lines |
|---|---|
| Command execution | `src/composer3_contract.cpp:968-1234` |
| Display/layer commands | `src/composer3_contract.cpp:1814-1836`, `:1869-2012` |
| Layer creation/destruction | `src/composer3_contract.cpp:900-947` |
| Config/vsync/power | `src/composer3_contract.cpp:1237-1267`, `:1319-1337`, `:1694-1711` |
| Callbacks | `src/composer3_contract.cpp:949-966` |
| validate/accept/present | `src/composer3_contract.cpp:1008-1127` |
| HWC2 backend | `src/hwc2_backend_state.cpp:119`, `:222`, `:271`, `:277`, `:350`, `:374`, `:382`, `:391`, `:400`, `:409`, `:417`, `:426`, `:437`, `:449`, `:628`, `:636`, `:644` |

Possible translation, without importing the Qualcomm Composer:

| Xiaomi call | Status in the port | Conversion to study |
|---|---|---|
| `setPrivacyMode` / `execMiCommands` | `libmisurfaceflinger.so:0x63694`, command `1`; payload not decoded | Keep state in the shim and convert to client composition/marked layers |
| `notifyLayerFlagToHwc` | Does not exist in the local AIDL/HWC2 | Map by `layer id` and force `Composition::CLIENT` in `applyLayerCommand`/`validate` |
| `hwcExtensionSetFeature` | Does not exist locally | Toggle in the shim; unknown features must be logged and refused/controlled no-op |
| `setQsyncMode` | Log says `qsync_support:0` | At most map to config/vsync; do not report real Qsync |
| `setPanelBrightness` / `getPanelBrightness` | Existing AIDL hints, ignored by the contract | Do not convert in the Composer; would require a real backlight/lights HAL path |
| `notifyVirtualDisplayStatusToHwc` | Virtual displays refused at `:1830`, `:1413`, `:1417` | Controlled no-op with log |
| `registerCallback` / `onHwcRequest` | No local infrastructure | Implement only if some real caller depends on it |

Do not call internal `libsurfaceflinger.so` symbols from the vendor: they are an
unstable ABI and not a HAL interface.

## 7. Recommended architecture, not implemented

The direction requested by the user is to observe the original calls and convert them to the
Exynos Composer, not to create a neutral stub. The future implementation must:

1. Register `vendor.xiaomi.hardware.display.mihwcextension.IMiHwcExtension/default`
   in the same process as the Exynos Composer, sharing state without new IPC.
2. Generate AIDL with the observed package, method order, version and hash;
   confirm whether the final version should be 2 (donor manifest) or 3 (copied `.so`
   and client), without mixing descriptors.
3. Add a separate VINTF manifest, an entry in `vendor_service_contexts`, an equivalent SELinux
   type and minimal `find`/`add` rules, without permissive and without
   broad allows.
4. Connect `notifyLayerFlagToHwc` and `hwcExtensionSetFeature` to the
   composition state of `composer3_contract.cpp`.
5. Decode the vector of `execMiCommands(1, 0, {...})` before implementing a
   real effect; until then, any neutral response is an experiment, not a fix.
6. Do not copy `onrestart restart surfaceflinger` from the Qualcomm RC to the new
   service, to avoid a loop if it crashes.
7. Do not change the three animation/blur properties before validating the HAL.

## 8. Pending validation

After any future implementation, validate on the device, with authorization:

- `service list | grep -i mihwcextension`.
- Absence of the `{ find }` AVC for `IMiHwcExtension/default`.
- Absence of `MiSurfaceFlingerImpl::setPrivacyMode AidlIntf is null`.
- `PassBlur nothing to draw` and `pass blur is NULL` reduced to zero.
- Presence of `Got MiHwcExtension service`, a string already present in the client.
- Blur/privacy drawn by client composition, without a Composer3 crash.

None of this was executed. No patch, build, image, package, flash or reboot
was done in this delivery; the user asked to stop and document.
