# OTA through the HyperOS Updater

Work started on 22/11/2026, at the user's request: update the system over OTA reusing
Xiaomi's updater (`com.android.updater`), as ShitStockMod did with Samsung's FotaAgent
(`unica/mods/fotaagent` of the fork `At30c/ShitStockModOrSomething`, UN1CA base by Salvo
Giangreco, GPL-3.0-or-later), and make sure the modified Updater is not replaced by
updates.

## Status

| Part | Status |
|---|---|
| Protection against updating the Updater (and every modified system app) | Implemented in `services.jar`; compiled; not tested on the device |
| ROM identification (`ro.hyos.*`) and content-based timestamp | Implemented; synthetic test passed |
| Module `product/ROM updater` (query, part proxy, TWRP, Xiaomi hosts) | Implemented on 23/11; isolated `compile.sh` passed; not tested on the device |
| `last_status` in the `updater-script` and `hyos_build_info.txt` in the ZIP | Implemented on 23/11; `test_package` passed |
| Publishing (`scripts/ota_publish.sh`: parts, manifest, release) | Implemented on 23/11; `test_ota_publish` passed; nothing published |
| Releases repository (`OTA_MANIFEST`) | `At30c/HyOS990-OTA` (public, created on 23/11 only for updates) |
| A/B OTA through the Updater (29/11) | `UpdateQuery` sends `IncrementRom`/`LatestRom` with the Xiaomi `Payload` + `ABOption {"download": 4}`; `ota_payload.sh` makes the A/B OTA ZIP (small entries first); `ota_publish.sh` adds `payload`; **validated end to end on 29/11 with a local test release** (download, MD5, applyPayload, reboot to the other slot, merge) |
| Incrementals (29/11) | `ota_payload.sh --base`, `incrementals` in the manifest, `UpdateQuery` offers the one matching `ro.hyos.timestamp` as `IncrementRom`; **validated end to end on 29/11** (119 MB 0.2.1 → 0.2.2 through the Updater, applied, booted `_a`, merged) |
| ZIP signature and `otacerts.zip` | Unnecessary in this flow: the Updater does not call `RecoverySystem.verifyPackage` and TWRP does not check signatures by default |

## A/B path (since 29/11/2026)

HyOS990 runs virtual A/B with an encrypted `/data` (LineageOS vendor base), so the TWRP path below
can no longer work: the recovery cannot read the CE storage where the Updater downloads the ZIP.
The HyperOS Updater already has the A/B client (`com.android.updater.abupdate`), used when
`ro.boot.slot_suffix` is set (`f0/l.B0()`):

- `RomInfo` reads `LatestRom.Payload` (`FILEHASH`, `FILESIZE`, `METAHASH`, `METASIZE`,
  `BINOFFSET`; `Payload.isValid()` needs all five non-zero) and `UpdateInfo` reads the root
  `ABOption` (`download`: 1 update_engine first, 2 downloader first, 3 update_engine only, 4
  downloader only; `H.d3`).
- With the downloader the ZIP goes through PartProxy and the MD5 check as before, then
  `UpdateEngineClient` calls `UpdateEngine.applyPayload(AssetFileDescriptor, headers)` on the file
  at `BINOFFSET`, with `FILE_HASH`/`FILE_SIZE`/`METADATA_HASH`/`METADATA_SIZE` headers. The
  "Erase" flag of `RomInfo` would add `POWERWASH=1` (data wipe); `UpdateQuery` never sends it.
- The main screen only shows `IncrementRom` (`UpdateActivity`: `K0.l = UpdateInfo.incremental != null`);
  `LatestRom` alone is the menu's full package. `UpdateQuery` sends both.
- `UpdateEngineClient.readFileFromZip` walks the ZIP with a `ZipInputStream`, so the small entries
  go before `payload.bin`.
- `UpdateQuery` turns a manifest build with `"payload": {"file_hash", "file_size", "metadata_hash",
  "metadata_size", "offset"}` into that response with `download` 4 and skips builds without it on
  A/B devices.
- Package: `scripts/ota_payload.sh` now writes `HyOS990_<device>_<version>_ota.zip` (payload.bin
  stored, payload_properties.txt, hyos_build_info.txt, META-INF/com/android/metadata) and
  `ota_info.txt` with the offset; it checks the CrAU magic and FILE_HASH at that offset.
  `scripts/ota_publish.sh prepare` picks the newest A/B OTA ZIP first and adds `payload`.

The flow below is the original (non-A/B) path.

## Flow

1. **Query.** The Updater calls `y.b()` from its button and its scheduler. The body is now
   `io.hyos.ota.UpdateQuery.json()`: it reads `ro.hyos.device`, `ro.hyos.version`, `ro.hyos.timestamp` and
   `ro.hyos.ota.manifest`, downloads the manifest (up to 1 MiB, 30 s) and builds the same JSON response as the
   decrypted `miotaV3.php`, handed to `new UpdateInfo(String, Context)`:
   - no newer build: only `CurrentRom` (the Updater shows the system as up to date);
   - newer build (greater `timestamp` and same `device`): `LatestRom` with `version`,
     `filename`, `filesize` (`"6577.0M"`), `md5`, `changelog` in `{"txt": ...}` cards and
     `MirrorList` with the local proxy;
   - network failure or invalid manifest: `IOException`, which the Updater shows as a connection
     error.
2. **Download.** The Updater uses `DownloadManager` with the mirror URL + `version` + `/` +
   `filename` (`com.android.updater.A`). The mirror is `http://127.0.0.1:47822/`, served by
   `io.hyos.ota.PartProxy` (adapted from ShitStockMod's `PartProxy`): it joins the release
   parts (each below 2 GiB) and serves `Range`, so progress, resume and the MD5
   check remain Xiaomi's. Each transfer is bound to the active network and is cut if it
   changes (respects "Wi-Fi only"). The Updater's `network_security_config` allows HTTP only for
   `127.0.0.1`, because `DownloadManager` applies the network policy of the app that requested the
   download. The package goes to `/storage/emulated/0/<public folder>/downloaded_rom/`.
3. **Installation.** All installation paths go through `H$l`, including the password
   confirmation through Settings. At its start, `io.hyos.ota.RecoveryScript.prepare()` writes
   `/cache/recovery/openrecoveryscript` (`install /data/media/0/...` and `reboot`) and deletes the
   previous `last_status`. The Updater proceeds to `RecoverySystem.installPackage`, which reboots
   into recovery. TWRP does not read `--update_package` (it reads the commands before mounting `/cache`),
   but it runs the `openrecoveryscript`. If the user cancels the password, the script is deleted on the
   next Updater start (`RecoveryScript.onStart`, only in the main process).
4. **Result.** The ZIP's `updater-script` writes `INSTALL_ERROR` to
   `/cache/recovery/last_status` right at the start and `INSTALL_SUCCESS` at the end. After boot, the
   Updater (`H.j3`) declares success when the local version (`f0/l.R()`) equals the installed
   version; otherwise, it shows the error read from `last_status`. `R()` used to read
   `ro.mi.os.version.incremental` (fixed at OS4.0.5.0.XPACNXM) and now prefers
   `ro.hyos.version`. That is why **every release needs a new `VERSION`**.

## Edits to the Updater (`port/product/ROM updater/compile.sh`)

| Point | Edit |
|---|---|
| `y.b()` | Body replaced by `UpdateQuery.json()`; the `activeRom` query (type 9) returns `null` |
| `f0/m` (hosts) | `update.miui.com` and `update.intl.miui.com` become `*.invalid` (RFC 2606): `miotaV3`, `activeRom`, `stat`, `carrierChannel` and `incompatibleAppsList` do not reach Xiaomi |
| `f0/l.R()` | Prefers `ro.hyos.version` (version shown and checked after installation) |
| `H$l.a()` | `RecoveryScript.prepare(path)` at the start |
| `Application.onCreate` | `RecoveryScript.onStart(this)`: cleans up an old script and resumes the proxy |
| `res/xml/network_security_config.xml` | `127.0.0.1` with HTTP |

Each edit requires a single match, otherwise the build fails. The new classes (`io.hyos.ota`, Java
source in `port/product/ROM updater/java`, compiled during the build with `javac` against stubs, `d8` and
apktool's baksmali) go into their own dex. The APK is signed with the project key and is
protected by the rule below. Tools from the catalog group `ota-updater`.

Xiaomi push (`xmpush`, process `:pushservice`) was not changed.

## Manifest

URL in `ro.hyos.ota.manifest`, written by `scripts/stamp_rom.sh` from
`OTA_MANIFEST` in `configs/version.conf` (`https://` only; the Updater replaces `{device}` with `ro.hyos.device`). With
GitHub releases, `https://github.com/OWNER/REPOSITORY/releases/latest/download/ota-{device}.json`
always points to the newest release.

```json
{
  "device": "y2slte",
  "builds": [
    { "version": "0.2.0", "timestamp": 1795500000,
      "filename": "HyOS990_y2slte_0.2.0.zip", "size": 6896518262,
      "md5": "<md5 of the whole ZIP>", "changelog": ["Change 1", "Change 2"],
      "parts": [ { "url": "HyOS990_y2slte_0.2.0.zip.001", "size": 2097152000 }, … ] }
  ]
}
```

- `timestamp` is the build's `ro.hyos.timestamp`; only builds with a timestamp greater than the
  device's are offered, and the newest wins.
- Part URLs may be relative to the manifest and may redirect; the host must accept
  `Range` (GitHub releases do). The sum of the parts must equal `size`.
- Without `parts`, `url` (or `filename`) points to the whole file.
- One ROM for several models (`SHARED_DEVICES`, 20/12/2026): `prepare` writes one manifest per device with the
  same files (`HyOS990_S20Plus_<version>.zip.NNN`) and `upload` sends them all. Phones on 0.3.2 or older read
  `ota-y2slte.json`, which stays.
- Top-level entries with `base_timestamp` are ignored; incrementals live in `builds[].incrementals` (see "Incremental OTA").

## Publishing

```bash
# 1. Change VERSION in configs/version.conf, generate images and the recovery ZIP
./build.sh y2slte --from base --to package --format zip
# 2. 2000 MiB parts and manifest in out/ota/y2slte/<version>/ (no network)
scripts/ota_publish.sh prepare --device y2slte --changelog changelog.txt
# 3. Draft release with the parts and the manifest
scripts/ota_publish.sh upload --device y2slte
# 4. Publish: only then does the manifest under latest/download take effect
gh release edit <version> -R OWNER/REPOSITORY --draft=false --latest
```

`prepare` reads version and timestamp from the `hyos_build_info.txt` that `package.sh` copies from the
`system.img` itself to the root of the ZIP. A ZIP without that file (older than 23/11) is refused.

## Protection against updates

The signature alone does not protect: the HyOS990 platform patch (`HyosPlatformSignature`,
UN1CA base) gives system apps signed with the project key the platform's
`SigningDetails`, and an official Xiaomi APK, signed with the platform key, would pass the
update check.

New rule in the module `system/Platform signature`: **a system app signed with the project
key only accepts updates signed with the project key.**

- `HyosPlatformSignature.setCustomSignatures` (already called during the boot scan for each system
  app with the project key) records the package name in a protected set.
- `InstallPackageHelper.preparePackageLI`: in the replace branch, the persistent app test
  (`PackageSetting.isPersistent`, which already refuses to update persistent apps with
  "Persistent apps are not updateable") goes, in the non-persistent case, through
  `HyosPlatformSignature.updateBlocked(pkgName, parsedPackage)`. A protected package with a new APK
  without the project key fails with `PrepareFailure(-7)` (`INSTALL_FAILED_UPDATE_INCOMPATIBLE`)
  and the message "Update blocked by HyOS990…", and `system_server` logs the refusal
  with the tag `HyOS990`.
- The block sits inside the `try` range of the original `PrepareFailure` (after its `throw`),
  to inherit the `catchall` that releases the PackageManager lock.
- The ROM OTA replaces the partitions and does not go through this installation. Updates made with the
  project key remain possible.
- Discarded alternative: `android:persistent="true"` on the Updater would also block, but would keep
  the process always in memory.

Verification: `compile.sh` run in isolation on the original `services.jar` (located edits:
`applyPolicy` with `isSystemApp=v0`; `preparePackageLI` with `isPersistent=v7`, `pkgName=v3`,
`parsedPackage=v5`; 23,790 classes, +1). Not tested on the device: an ART verifier error
would bring down `system_server` at boot.

## Device validation (pending)

1. With `OTA_MANIFEST` set and a release published with a greater timestamp:
   `adb logcat -s HyOS990-OTA Updater2 UpdateDownloader VersionUtils`.
2. Check: query ("update X"), proxy ("proxy: GET …"), complete download with MD5,
   `openrecoveryscript written`, installation in TWRP and, after boot, the success message.
3. Known risks: the HyperOS `DownloadProvider` may refuse `127.0.0.1`; the Updater's UI
   logic may require fields that the Xiaomi server sends and the manifest lacks
   (`UpdateInfo` uses `optString`/`optJSONObject`, so missing fields do not break parsing);
   the ART verifier may reject the edited smali.

## Data wipe and local packages (studied 29/11/2026, future addition)

Read from the decompiled Updater of the port build (`out/port/<device>-lineage/build/*/updater`),
after the user asked about its "install and erase data" option. Nothing implemented.

**Who decides.** The wipe is never a free user choice: the server sends `Erase` in the ROM entry.

| Path | Source of the wipe | Effect |
|---|---|---|
| Online A/B (ours) | `LatestRom.Erase` → `RomInfo.erase` (`H.F5`, `startDownloadLocked`) | `H.H5` (`tellAbSystemUpdate`, message 0x10, `arg1` = erase) → `H$p` → `H$g` → `UpdateEngineClient.update`/`updatePackage(file, uri, isErase, payload, isEnterprise)`, which adds `POWERWASH=1` (and `ENTERPRISE=1`) to the `applyPayload` headers |
| Local package ("Choose update package") | `PkgRom.Erase` from the query of type 1 (`H.Q3` → `y(context, H$k, 1, path, uri)`) | `onCheckLocalPackageWipeData` (`J0$g.a1`) → `J0.T1`: `Erase` 2 = suggestion with an "Erase data" checkbox (`K3`, `check_local_package_suggest_wipe_*`), 1 = mandatory "Erase and update" (`o3`, `check_local_package_wipe_*`), 0 = plain install; confirmation through `J0.p3` (`confirm_local_package_wipe_*`) and `H.S` (`confirmWipe`) → `O3`/`P3` (`installInternalLocked`), the same `POWERWASH=1` on A/B |
| Non-A/B (recovery) | the same `RomInfo.erase` | extra `erase` to `com.android.settings.MiuiConfirmLockPasswordInstall` (`H$l`); our `RecoveryScript` ignores it |

Xiaomi uses it for downgrades ("You're going to revert to the system version %s. Your personal
data will be erased."). `ABOption.download` also has UPDATE_ENGINE_FIRST 1, DOWNLOADER_FIRST 2,
UPDATE_ENGINE_ONLY 3 and DOWNLOADER_ONLY 4 (ours).

**Why `UpdateQuery` never sends `Erase`:**

1. `POWERWASH` only writes `--wipe_data` to the bootloader message in misc; the Samsung S-Boot
   does not read it, so nothing is wiped after the update, and the command stays in misc for a
   later recovery boot (whether OrangeFox acts on it was not checked).
2. Wiping `/data` before the virtual A/B merge destroys the COW images in `/data/gsi/ota` and
   the new slot no longer boots; the AOSP recovery calls `SnapshotManager::HandleImminentDataWipe()`
   first, TWRP 12.1 probably does not.

**Local packages do not work today.** The replaced `y.b()` ignores the query type and returns
the normal response, without `PkgRom`, so "Choose update package" cannot validate a ZIP (from
the code, not tested). `UpdateEngineClient` already reads `payload_properties.txt` and the
payload offset from a local ZIP.

**Future addition (agreed with the user, 29/11/2026):**

1. Answer the type 1 query in `UpdateQuery` with a `PkgRom` built from the chosen ZIP
   (`ota_info.txt`/`payload_properties.txt`, device and timestamp checks), always `Erase=0`.
2. Only if downgrade/"install and erase" is wanted: our own path instead of `POWERWASH`, working
   with S-Boot and virtual A/B (merge or cancel the snapshot, then format), tested on the device.

## Old builds: how the Updater picks the package (studied 29/11/2026)

Read from the decompiled Updater (`UpdateInfo`, `q0.F`, `H`, `MainActivity2`, `policy.Policy`,
`AutoDownloadManager`). Nothing changed.

**The server decides; the client mostly trusts it.** The response can carry `CurrentRom` (what the
server thinks is installed), `IncrementRom` (delta from the installed build), `LatestRom` (full
package), `CrossRom` and `PkgRom` (local package check). There is no client-side "too old" rule
and no chain of intermediate versions: a device far behind simply gets no `IncrementRom` from the
Xiaomi server, only `LatestRom`.

**Incremental or full** (`q0.F.a`, log tag `VersionUtils`, "checkOtaType"): the incremental type is
kept only if none of these applies, otherwise the full package (`LatestRom`) is used:

- `IncrementRom` and `LatestRom` have the same `md5` ("same checksum"; what HyOS990 sends, since
  `IncrementRom` is a copy of the full build);
- the last failed target (`last_fail_version`) is the same version: after a failed incremental the
  next attempt is full (also logged with the update_engine error code `ab_update_engine_errorcode`);
- `OtaService.chooseOtaType()` returns `OTA_FULL`;
- "CurrentRom not Same With Server": the file name of the last installed package (saved by the
  Updater) differs from `CurrentRom.filename` (`isCurrentRomSameWithServer`), so a delta could
  apply to the wrong base.

**`CrossRom` is not for old builds.** It feeds the "switch version" menu (`SwitchVersionActivity` /
`SwitchSystemVersionActivity`, `switch_type`): moving to another channel (stable, beta,
developer). `CrossRomCode` 2000 means available; 2016 (`0x7e0`) requires a Xiaomi account login;
other codes show their `message`.

**Forced updates.** `RomInfo.forceUpdate` = 1 together with a server `Policy` lets the Updater
download, install (`canAutoInstall`, `H.K2`) and even reboot (`canAutoReboot`, `H.L2`) on its own,
inside a time window (`smartDownload` start/end) with enough battery (`batteryStatus`); the
`Policy` fields `download` (manual/auto), `updateD`/`updateS` (install), `rebootD`/`rebootS`
(reboot: auto, manual, auto only when not plugged) and `result` (how the result is notified) set
the behaviour. `demoForceUpgrade` is the same for retail demo units. Other package types:
`Express` (6), `ONLY_COTA` (7, carrier config), `ONLY_APEX` (8), `ONLY_XMS` (9) and `ONLY_PATCH`
(10) for modular updates.

**What it means for HyOS990** (`UpdateQuery` sends only full builds, no policy):

- Any old build updates straight to the newest one: the A/B payload is a full image of every
  dynamic partition, so there is no base requirement and no intermediate step. The only checks are
  `device`, `timestamp` greater than `ro.hyos.timestamp`, and update_engine's `max_timestamp`
  (refuses a payload older than the installed build date) and signature (`otacerts.zip`).
- A build older than the first A/B OTA support (before 0.2.0) cannot use this path; it needs a full
  ZIP install from the recovery.
- The kernel is not in the payload: a device several versions behind keeps its kernel; when a
  release needs a newer kernel, the release notes must point to the kernel ZIP.
- Incrementals: done on 29/11 (next section), with `IncrementRom` only for devices on exactly that
  base and the full package kept as `LatestRom`.
- Forced or automatic installs are possible later (security fixes) by sending `forceUpdate` and a
  `Policy`; not used now, and it would reboot testers' phones on its own.

## Incremental OTA (29/11/2026)

Built on the incremental payload prototype (`docs/virtual-ab.md`).

- **Generation:** `bash scripts/ota_payload.sh y2slte --base out/ota/base/<version>` writes the full
  package as before plus `HyOS990_<device>_<version>_from_<base>_ota.zip` and
  `ota_info_from_<base>.txt` (with `base_version`/`base_timestamp`). The base directory holds the
  base build's images, `base.txt` (`version=`, `timestamp=`) and `SHA256SUMS` (checked first).
  `HYOS_OTA_DELTA_FULL` (default `system_dlkm`, ext4, modified by the device) lists the partitions
  sent full inside the incremental. `META-INF/com/android/metadata` gets `pre-build-incremental`.
- **Size (18/12/2026):** the base and the new images must use the same EROFS compression (both
  `lz4hc,9`, no `--fast`; `ota_payload.sh` checks the `compression` file `images.sh` writes and
  `save-base` keeps), and payload_packer patch 0004 finds source blocks at any offset (a file that grows
  moves every later file in an EROFS image). 0.3.1 from 0.3.0: 227 MB, against about 6 GB for 0.3.0
  from 0.2.9; checked by rebuilding the 0.3.1 images from the 0.3.0 ones with payload_dumper 0.8.4
  (`diff_ota`, `out/tools/ota/dumper`): identical.
  Patch 0005 (same day): partly matched chunks are split into copies and diffs, and the diffs are valid
  BSDF2/brotli `BROTLI_BSDIFF` patches; the same 0.3.0 to 0.3.1 update is 13 MB (checked the same way).
  **On the device (19/12/2026):** the 0.3.1 to 0.3.2 incremental (23.6 MB, 902 `BROTLI_BSDIFF` operations,
  minor version 4) was installed through the Updater from a local manifest: applied in ~45 s, verified,
  slot kernel written. The donor update_engine accepts minor versions 2 to 10 and sends operation 10 to
  bspatch (read in its code before the test).
- **Several bases (24/12/2026):** `ota_payload.sh --base DIR --delta-only` makes only the incremental, next to a
  full package of the same images already in the output directory (its `origin.txt` hashes are checked), and
  deletes or rewrites nothing else there. So one full package gets incrementals from the published release and
  from a build that was never published (0.4.2: from 0.3.3, which the testers have, and from 0.4.1 on the
  developer's phone). A base of a build that was never published is saved by hand with the `save-base` steps
  (`out/ota/base/0.4.1`), because `save-base` deletes the other bases.
- **Manifest:** `ota_publish.sh prepare` adds every incremental found next to the full ZIP:
  `builds[0].incrementals = [{base_version, base_timestamp, filename, size, md5, parts, payload}]`,
  split like the full package (`HyOS990_<device>_<version>_from_<base>.zip.NNN`).
- **Base store:** `ota_publish.sh upload` ends with `save-base` (also an action of its own): the
  images listed in the OTA `origin.txt` are copied to `out/ota/base/<version>/` (hashes checked; a
  rebuilt image is refused) with `base.txt`/`SHA256SUMS`, and the older bases are deleted (only the
  last release is kept, user decision). The 0.2.1 base was copied from the device instead
  (`base.txt` notes it).
- **Updater (`UpdateQuery`):** on A/B, the incremental whose `base_timestamp` equals
  `ro.hyos.timestamp` becomes `IncrementRom` (own filename, md5, size, parts and `Payload`); the
  full build stays `LatestRom`. Without a matching base, `IncrementRom` repeats the full entry as
  before. `PartProxy` now serves every file of the offer (`arquivos` preference: `{file: parts}`;
  the old single-file keys are still read).
- **Updater fallbacks kept** (studied above): it uses the full package after a failed incremental
  for the same version (`last_fail_version`), when `OtaService.chooseOtaType()` asks for it, or
  when its saved `current_rom_file_name` differs from `CurrentRom.filename`. That name is only saved
  from a `LatestRom` whose filename contains the installed version; versions must not be prefixes of
  each other (`0.2.1` is contained in `0.2.10`). The manifest never offers the installed build, but
  after an update through the Updater its cached response (`version_json.xml`) still names the full
  package of the build now installed: on 0.4.0 (installed through the Updater) the saved
  `HyOS990_S20Plus_0.4.0.zip` made "checkOtaType: CurrentRom not Same With Server" turn the 0.4.1
  incremental into the full package (23/12/2026). Since then `UpdateQuery` removes
  `current_rom_file_name` from `com.android.updater.UPDATER_PREF` whenever it offers an
  incremental (that incremental already matches `ro.hyos.timestamp` exactly). On the phone the
  0.4.1 install went through after removing the key by hand (`sed` on the XML drops the file's MLS
  categories: restore `u:object_r:app_data_file:s0:c512,c768` with `chcon`).

**End-to-end test (29/11/2026).** Device on 0.2.1 (slot `_b`, timestamp 1795998437); test build
0.2.2 (timestamp 1796002358, never published) served from the PC (busybox httpd + `adb reverse`,
`ro.hyos.ota.manifest` set with `resetprop`, the new `Updater.apk` bind-mounted over the installed
one). Log: `incremental from 0.2.1 (1795998437)`, `update 0.2.2 (..., incremental and full)`,
`checkOtaType: origin romType is 1` (no fallback rule fired), PartProxy `GET
/0.2.2/HyOS990_y2slte_0.2.2_from_0.2.1.zip` (124,986,225 bytes; the DownloadManager closes its
probing connections early, which PartProxy logs as "transfer interrupted"), `onDownloadComplete`,
`tellAbSystemUpdate ... isErase:false`, signature verified, 3482/3482 operations in ~40 s, reboot to
`_a` with `ro.hyos.version=0.2.2`, merge completed (`snapshotctl dump`: `Update state: none`).
One `avc: denied { unlink }` on `/metadata/ota/merge_stats`: that file was `unlabeled`/0666, left
by the earlier manual `update_engine_client` test (18:25); after `restorecon` it is
`ota_metadata_file`. Not a ROM bug. The full-package fallback (base mismatch) was not exercised on
the device; `UpdateQuery` then repeats the full entry, as validated earlier the same day.

## Kernel slots and the postinstall step (01/12/2026)

With the ShitBootloader loader in the boot partition (see AGENTS), each system slot has its own
kernel: `/mnt/rescue/hyos990-boot/boot_<a|b>.img` on prism. The payload marks `system` with
`run_postinstall` (`system/bin/hyos_kernel_slot`, EROFS, not optional), so update_engine mounts the
new system after writing it and runs the script with the target slot. The script copies
`system/etc/hyos990/boot_slot.img` of the new system to prism. Neither the Updater nor
`update_engine_client` needs a change: both run the postinstall unless `RUN_POST_INSTALL=0` is passed.

On 25/12/2026 the splash commit rewrote `hyos_kernel_slot` and dropped its executable mode in Git
(100755 to 100644). The image still got 0755, but `scripts/ota_payload.sh` checked the mode on the
fresh Actions checkout, skipped `--postinstall` without a word, and the 0.4.4 OTA (run 51865494853) had
`run_postinstall: false` on every partition: installed on the S20+ on 26/12, it wrote neither the slot
kernel nor the splash (the kernel was copied to prism by hand). Fixed on 26/12: the mode is back,
`ota_payload.sh` now fails when the slot image is built but the script is not executable, and
`tests/test_exec_modes.sh` checks the Git mode of every module file under `bin/`.

Two points found when 0.2.3 failed on the device (01/12/2026, "Optimizing system" in the Updater,
`Postinst command failed with code: 127`):

- **Label.** update_engine mounts the new EROFS system with `defcontext=`, so the label stored in the
  image counts. The program must be `postinstall_exec`, like `otapreopt_script`: update_engine may
  not execute `system_file`, the `execve` failed with `EACCES`, and libbrillo reports that as 127.
  The AVC was lost to the audit rate limit. The module's `file_contexts.txt` sets the label.
- **Policy of the old system.** The postinstall runs in the `postinstall` domain of the policy of the
  system being updated, not the new one. 0.2.2 has no prism rules for `postinstall` (`search` on
  `cache_file` denied), so a write failure only warns and exits 0; failing would cancel the whole
  update. The new system copies its own kernel to prism at boot (`hyos_rescue.sh kernel-slot`). With
  the ShitBootloader loader, an update from 0.2.2 therefore needs `boot_b.img` copied by hand before
  the reboot; otherwise the loader falls back to slot `_a` and update_engine rolls the update back.

## The loader reaches the boot partition through the system (02/12/2026, 0.2.5)

An A/B payload cannot write `boot` (a single partition outside the slots), and the postinstall runs
under the old system's policy. Devices updated by OTA from a plain-boot install therefore never got
the ShitBootloader loader, and a newer loader could not reach devices that already had one. Since
0.2.5 the system carries the loader boot.img in `system/etc/hyos990/loader.img` (filled by
`scripts/kernel_slot.sh` next to `boot_slot.img`), and the new system installs it itself:

- `on property:sys.boot_completed=1` runs `hyos_rescue.sh loader` (vendor rescue module, domain
  `hyos_rescue`, `exec_background`). Nothing happens when `boot` already starts with the shipped
  loader, when a kernel trial is pending, or when this loader's SHA-256 is in
  `/cache/shitbootloader/loader_tried` (its trial failed before).
- It installs only on a confirmed boot of the active slot: `bootloader_control` in misc (magic
  `BCAB`, the running slot has `successful_boot` and the highest priority), and only when prism holds
  this system's kernel for the running slot (`boot_<slot>.img` equal to `boot_slot.img`).
- Order: checked copy of the whole boot partition to prism `boot_prev.img`; kernel trial
  `/cache/shitbootloader/kernel_trial` (`slot=_<slot>`, `restore=boot_prev.img`) and `loader_tried`;
  `dd` of the loader with fsync, read back and compared. On a mismatch `boot_prev.img` is written
  back at once and the trial removed. If the next two boots through the new loader fail, the loader
  itself restores `boot_prev.img` (ShitBootloader rollback; tested on the device on 02/12/2026).
- The running slot comes from `/proc/cmdline` (`androidboot.slot_suffix`, put there by the kernel
  patch `0001` or the loader's kexec). `toybox_vendor` has no `getprop`: the `kernel-slot` copy at
  boot used it and never ran before 0.2.5 (no `kernel slot copied` log, a hand-written `boot_b.img`
  survived the boot), which is fixed by the same change.
- SELinux (vendor CIL of the rescue module): `proc_cmdline` read, `misc_block_device` read,
  `boot_block_device` read/write, files in `cache_file`. Reading misc from a vendor domain is against
  an AOSP neverallow; init compiles the split policy without neverallow checks, as for the other
  rules of the port.
- The service runs as `root cache`: `/cache` is `system:cache 0770` and the domain has no
  `dac_override`, so as `root root` it could not enter `/cache` (found in the device test below).

Device test (02/12/2026): plain boot written back (sha256 14268d50…), 0.2.4 slot `_b` booted without
the loader; the 0.2.5 incremental applied with update_engine_client (188 s, `kSuccess`) and its
postinstall wrote `boot_a.img` to prism by itself (`hyos_kernel_slot: kernel for slot a written to
prism`, the 0.2.4 policy allows it). On the 0.2.5 boot of slot `_a` the install copied `boot_prev.img`,
then refused safely: `cannot write the kernel trial; not installed` (`dac_override` and
`dac_read_search` denied on `/cache`); boot unchanged. Fixed in the RC (group `cache`), not rebuilt:
the rest was checked by running `hyos_rescue.sh loader` as root (KernelSU), which wrote the trial and
the loader (sha256 769297fe…, read back). Next boot: the loader kexec'd slot `_a` (`kernel trial of
slot _a started`); the boot after: `kernel trial of slot _a passed (confirmed boot)`, trial file
removed, loader kept in `boot`. The automatic install with the `cache` group still needs one boot of a
build that has it.
