# MIUI keyboard bar for Gboard (21/12/2026)

HyperOS draws a strip below the keyboard with a keyboard switch button (left) and the clipboard
(right). It only showed with the keyboards of the base (Xiaomi builds of iFlytek, Sogou and Baidu,
and `com.xiaomi.type`), not with Gboard.

## How it works

- `ro.miui.support_miui_ime_bottom=1` (already set by the donor).
- Keyboard process: `InputMethodService` calls `InputMethodServiceInjector.addMiuiBottomView`
  (`system_ext/framework/miui-framework.jar`). `isCanLoadPlugin` requires the property and
  `isImeSupport`: the keyboard package must be in the `sImeMinVersionSupport` table (filled in the
  class initializer, package → minimum version code). Only then it loads the bar plugin.
- The plugin is `com.miui.inputmethod.InputMethodBottomManager` in `MIUIFrequentPhrase.apk`
  (`com.miui.phrase`, `product/app`), loaded into the keyboard process. It keeps its own copy of the
  table (version check in `addMiuiBottomView`, keyboard switch list `getSupportIme`, clipboard).
- `miui-services.jar` (`InputMethodManagerServiceImpl.customizedInputMethodList`) only groups the
  keyboards in the switch menu; not needed for the bar.

## Changes

- `port/system_ext/Gboard keyboard bar`: Gboard (`com.google.android.inputmethod.latin`, any
  version) added to `InputMethodServiceInjector.sImeMinVersionSupport`.
- `port/product/Gboard keyboard bar`: Gboard added to the plugin table, and `HyosGboardBar` (own
  smali) clears the bottom padding of the Gboard `InputView`. Gboard pads it by the navigation bar
  inset (55 px on the M21s, read from a `cmd window dump-visible-window-views` dump: `InputView`
  `paddingBottom=55`, MIUI bar 151 px), which the bar already covers, so an empty band showed between
  the keys and the bar. The padding is cleared from `changeViewForMiuiBottom` and, when Gboard sets it
  again, before the next frame is drawn (a pre-draw listener that cancels that frame, at most twice in a
  row), only while the bar is visible. A first attempt that moved the bar up with a negative margin was
  undone: the plugin's height logic compensated it and the last key row went under the bar.
- The first version cleared the padding from a layout listener. That only laid the view out again: the
  IME window (height `WRAP_CONTENT`) kept the padded height until the next full traversal, so on the
  S20+ (0.4.2) a black band of the padding's height showed when the keyboard opened and went away at the
  first key press. Clearing it before drawing and cancelling the frame makes the next traversal measure
  the keyboard again and resize the window (24/12/2026).
- Clipboard (24/12/2026): the bar's history lives in the plugin app's `InputProvider`
  (`content://com.miui.phrase.input.provider`, process `com.miui.phrase`), which only answers callers in a
  package list (`com.baidu.input_mi`, `com.iflytek.inputmethod.miui`, `com.sohu.inputmethod.sogou.xiaomi`,
  `com.xiaomi.type`) and, for inserts (the keyboard's chunked transfer), callers whose certificate SHA-1
  is in a list of five. The plugin runs in Gboard's process, so the provider refused it
  (`非支持的白名单应用`, then `SecurityException: Permission Denied: 非法应用禁止访问数据`) and the clipboard
  stayed empty. Gboard is added to the package list and its certificates to the SHA-1 list: the original
  `38918a453d07199354f8b19af05ec6562ced5788` (Gboard rotated its key, and `GET_SIGNATURES` returns the
  original one) and the current `bd32424203e0fb25f36b57e5aa356f9bdd1da998` (from `apksigner verify
  --print-certs` of Gboard 18.8.4).

## Boot image

`miui-framework.jar` is on the boot classpath. With the changed jar the prebuilt framework boot image
no longer matches: in the live test zygote mapped only the ART `boot.art`/`boot.oat`, and app images
were rejected ("Boot image checksum mismatch"). The device's odrefresh is expected to compile a boot
image into `/data` on the next real boot (it already compiles the changed system server jars there);
to check after the first image with these modules.

## Tests

On the M21s (bind mounts of the rebuilt jar and APK, framework restart): the bar appears with Gboard,
the switch and clipboard buttons are there, and with the padding fix Gboard sits right on the bar
(confirmed by the owner). The module build was checked against the port: its `miui-framework.jar` dex
is identical to the tested one.

On the S20+ (0.4.2, 24/12/2026, bind mount of the rebuilt and signed `MIUIFrequentPhrase.apk`): the owner
reported the black band (above) and an always empty clipboard. With the clipboard fix the keyboard got the
8 saved entries (`mCurrentImeClipboardList = 8`), the chunked insert passed (`分块 0/ 传输成功`) and the owner
confirmed copying and pasting from the bar. The pre-draw padding fix is in the same APK.

## Testing notes

- `cmd window dump-visible-window-views` writes a zip with one view hierarchy per visible window (the binary
  `ViewHierarchyEncoder` format: maps of property index to value, and the index to name table in the last map). That is
  where the 55 px `paddingBottom` of the Gboard `InputView` and the 151 px of the bar were read.
- Bind mounts stacked on the same target, with shared mount propagation, made the earlier source files show the newest
  content: each new version was pushed as a new file in its own directory before mounting it.
- `am force-stop` on the current keyboard made the system pick `com.xiaomi.type` as the default keyboard; killing the
  process keeps the choice.

## Gboard as the system keyboard (24/12/2026)

At the owner's request Gboard replaces the Xiaomi CN keyboards: `port/product/Gboard` removes `app/SogouIME`, `app/MiType`,
`data-app/BaiduIME` and `data-app/iFlytekIME` (the security keyboard `MIUISecurityInputMethod`, used in password
fields, stays) and installs `product/app/LatinImeGoogle/LatinImeGoogle.apk` from the nezha global ROM (the package of
the eSIM LPA, `blobs/nezha_global`, found with `scripts/blobs.sh scan`), unchanged (Google's certificates, original
`38918a45…` and current `bd324242…`, the same lineage as the Play Store Gboard, which keeps updating it). A missing path
only warns, so the M21s (only `MiType`) takes the same module. In the M21s 0.4.3 image (installed by OTA on 24/12):
Gboard is the default keyboard, Sogou and MiType are gone.

Android keeps the `/data/app` copies of these keyboards when an OTA removes them from product, in two ways:
- Baidu and iFlytek came from `product/data-app`, which Android copies to `/data/app` on the first boot (seen on the
  M21s after the 0.4.3 update: `/data/app/BaiduIME/`, `/data/app/iFlytekIME/`);
- the Xiaomi store (`com.xiaomi.market`) updates the keyboards over the system or data-app copies: on the owner's S20+
  (0.4.3 by OTA, 24/12) it had updated Baidu, iFlytek and Xiaomi Type on 10/12, so all three stayed as ordinary apps
  in `/data/app/~~...`.

The module also ships `hyos_ime_cleanup` (`/product/etc/init/hyos-ime-cleanup.rc`, `/product/bin/hyos_ime_cleanup.sh`):
at `sys.boot_completed`, as shell (like `hyos_no2g`; `pm uninstall` needs DELETE_PACKAGES), it uninstalls
`com.baidu.input_mi`, `com.iflytek.inputmethod.miui`, `com.xiaomi.type` and `com.sohu.inputmethod.sogou.xiaomi` when
their `/data/app` copy is the preinstall one or was installed by the Xiaomi store; a keyboard installed some other way
stays. It runs once per device: the marker `/data/local/tmp/.hyos_ime_cleanup`, written when nothing failed, stops
later runs, so a keyboard the user installs again later is left alone. Tested: the first version (preinstall paths
only) as shell on the M21s 0.4.3 (both removed, Gboard stays the default); the current version as a dry run on the
S20+ 0.4.3 (as shell, uninstall replaced with echo: the three store copies found, marker written, nothing removed).
The init service itself waits for the next image (0.4.4).
