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
  the keys and the bar. The padding is cleared from `changeViewForMiuiBottom` and from a layout
  listener when Gboard sets it again, only while the bar is visible. A first attempt that moved the
  bar up with a negative margin was undone: the plugin's height logic compensated it and the last key
  row went under the bar.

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
is identical to the tested one. Not tested on the S20+.

## Testing notes

- `cmd window dump-visible-window-views` writes a zip with one view hierarchy per visible window (the binary
  `ViewHierarchyEncoder` format: maps of property index to value, and the index to name table in the last map). That is
  where the 55 px `paddingBottom` of the Gboard `InputView` and the 151 px of the bar were read.
- Bind mounts stacked on the same target, with shared mount propagation, made the earlier source files show the newest
  content: each new version was pushed as a new file in its own directory before mounting it.
- `am force-stop` on the current keyboard made the system pick `com.xiaomi.type` as the default keyboard; killing the
  process keeps the choice.
