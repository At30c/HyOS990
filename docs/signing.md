# Platform signature and APK/JAR packaging

Work from 14/11/2026. **Nothing was tested on the device**; the checks below are build and
format checks.

## Goal (user request)

The system must accept the HyperOS platform signature **and** a key chosen by the project,
for now the public AOSP test key (`security/aosp_platform`), and everything the port changes
must be signed with that key. The patch is explicitly based on the UN1CA signature patch.

## Base: UN1CA signature patch

[UN1CA](https://github.com/salvogiangri/UN1CA), `unica/patches/signature`
(`customize.sh` and `services.jar/0001-Allow-custom-platform-signature.patch`), by
**salvogiangri and ata-kaner**, GPL-3.0-or-later, in the version of the fork
`At30c/ShitStockModOrSomething`. From the original come:

- the key certificate embedded in hexadecimal (DER) in `services.jar`;
- `createSignatures` (list of `android.content.pm.Signature`);
- `signedWithCustomSignatures` (comparison with `PackageManagerServiceUtils.compareSignatureArrays`);
- `setCustomSignatures`: the package signed with the key receives the `SigningDetails` of
  the platform package (`android`) and is marked with `setSignedWithPlatformKey(true)`.

## Adaptations to HyperOS 17

| UN1CA (One UI) | HyOS990 (HyperOS 17) |
|---|---|
| Edits `InstallPackageHelper` (new field, constructor, 3 calls) and changes the signature of `applyPolicy` | Logic in its own class, `com.android.server.pm.HyosPlatformSignature` (last dex); only `ScanPackageUtils.applyPolicy` is edited, without changing signatures or calls |
| Reads `mPm` and `mPlatformPackage` directly (public on Samsung) | On HyperOS they are private (ART would reject with `IllegalAccessError`); uses the `platformPkg` that `applyPolicy` already receives |
| Swaps the `SigningDetails` after `collectCertificatesLI` in `scanPackageForInitLI` | Swaps in `applyPolicy`; the `scanPackageNew` call runs after the certificates are collected, at boot and when installing updates |
| Applies to any package | **System apps only** (`isSystemApp`: system partitions and their updates) |

The restriction to system apps is a security measure: the AOSP key is public, and without it
any regular app signed with that key would gain platform privileges.

Edit made by `compile.sh` (located by pattern, not by line number; fails if it does not
find exactly one occurrence):

```smali
    if-nez v1, :cond_e        # compareSignatures with the platform != 0
    goto :goto_9              # = signed by the platform
    :cond_e
    if-eqz v0, :hyos_no_project_key             # v0 = isSystemApp
    invoke-static {p0, p2}, Lcom/android/server/pm/HyosPlatformSignature;->setCustomSignatures(...)Z
    move-result v1
    if-nez v1, :goto_9
    :hyos_no_project_key
    move v2, v3               # original: not signed by the platform
```

## Pieces

| File | Role |
|---|---|
| `port/system/Platform signature/` | Module: `compile.sh` (decompiles `services.jar` **from the extraction**, applies the patch, recompiles and checks), `smali/HyosPlatformSignature.smali`, `remove.txt` (`oat/arm64/services.{odex,vdex,art}`, profile and fs-verity metadata, which become invalid) |
| `scripts/sign_apk.sh` | Single source of the key (`HYOS_SIGN_KEY`, default `aosp_platform`): `sign`, `align` (JAR), `verify`, `check`, `cert-hex`, `key-id` |
| `scripts/dex_info.sh` | Version and class count of the dex files (including DEX 041 containers), to check decompilation/recompilation |
| `scripts/port.sh` | `SIGN=true` (default) in `module.conf`: every APK the module adds or changes **in any partition** (`files/`, `apply.sh`, `compile.sh`) is signed; `SIGN=false` keeps the original signature; the key identity enters the module hash (changing the key re-signs) |
| Catalog group 8 | `java` (17+), apktool 3.0.3, apksigner and zipalign from build-tools 37.0.0 |

Original APKs that no module touches keep the factory signature (Xiaomi's, accepted
normally). Re-signing everything would break apps with their own key (media, apps updated by
the store). Framework jars are not signed (Android does not verify them).

## Packaging requirements handled

- `resources.arsc` uncompressed and 4-byte aligned (Android 11+, targetSdk 30+).
- Native libraries `lib/<abi>/*.so` uncompressed and page-aligned, at 16 KB
  (`zipalign -P 16 4`), valid on 4 and 16 KB kernels. Side effect: the APK grows.
- Framework JAR dex files uncompressed and aligned (as in the original; `apktool.yml`
  has `doNotCompress: dex`), `META-INF/MANIFEST.MF` kept (`apktool b --copy-original`).
- Old v1 signatures removed; `zipalign` always before `apksigner`; v1+v2+v3.
- APEX (15/11/2026): `apex_payload.img`, `apex_pubkey` and `resources.arsc` uncompressed,
  `zipalign 4096` and `apksigner --alignment-preserved true` (without it apksigner realigns
  to 4 bytes and apexd does not mount the payload). The payload has its own AVB signature
  (`scripts/avb.sh`); see `docs/bpf-kernel-419.md`.

## DEX 041

Scan of the 726 HyperOS 17 jars/APKs (893 dex): 035 (98), 037 (60), 038 (100), 039 (632)
and **041 (3)**, only in Google apps (GoogleExtShared, GooglePrintRecommendationService,
GoogleServicesFramework), each with a single dex in the container. None from Xiaomi;
`services.jar` and `framework.jar` are 039. apktool 3.0.3 reads 041 without loss
(GoogleServicesFramework: 658 of 658 classes) and recompiles to 039, which ART accepts. Since
a 041 container with several dex files would make an old tool silently drop classes,
`compile.sh` checks the classes with `dex_info.sh` before and after. Jars inside APEXes were
not scanned.

## Checks (14/11/2026)

- `sign_apk.sh` with `MiGameCenterSDKService.apk` (40 compressed `.so`): `.so` and
  `resources.arsc` uncompressed, 16 KB alignment checked, v1/v2/v3 valid, 20,259 classes
  before and after.
- Real `compile.sh`: 23,789 classes decompiled = 23,789 in the dex; result with 23,790
  (+ `HyosPlatformSignature`), DEX 039, same entries as the original jar, dex uncompressed
  and aligned; the edited section was checked by decompiling the result.
- `./build.sh --from patches --to apps`: module applied, `oat` removed, second run without
  redoing anything. The recompiled jar has identical content between runs (CRC of all
  entries); only the date of the zip entries changes.
- `tests/test_port.sh`: signing in `files/` (product), `apply.sh` (vendor) and `compile.sh`,
  `SIGN=false` and key change.

## Limitations and pending items

- Not tested on the device: `system_server` boot without `services.odex` (JIT compilation,
  as in UN1CA) and real acceptance of the key.
- The key is public: before distributing, replace it with a private key in `security/`
  (same file names or `HYOS_SIGN_KEY`) and redo the port.
- Updating a system app signed with the project key, installed from outside (new package),
  goes through the same `applyPolicy`, but was not tested.

## Signed JARs (14/11/2026)

User request: the signature also applies to jars, "AVB style". `scripts/sign_apk.sh sign`
accepts JAR: uncompressed dex, `zipalign 4` and **v1** signature (JAR signing:
`META-INF/<key>.SF` and `.RSA`); v2/v3 are APK only. `apksigner verify` does not check JARs
(it requires `AndroidManifest.xml`) and `jarsigner` belongs to the JDK, so the check is done
with `openssl`: PKCS#7 signature of the `.SF`, certificate equal to the key's, digest of
`MANIFEST.MF` in the `.SF` and digest of each entry. Tested: signed jar accepted; unsigned
jar and tampered jar rejected. `port.sh` signs every `.jar` a module adds or changes (like
the APKs); the `services.jar` in the work_dir is signed and checked. Android does not verify
the signature of framework jars: it serves to trace the origin and check integrity during
the build.

## AVB with the project key (14/11/2026)

User request: the signature also applies to the generated images, AVB style. Implemented in
`scripts/avb.sh` and wired to the `images` and `package` stages. **Not tested on the
device** (the HyOS990 kernel does not build yet).

### Tool and key

- **avbroot 3.37.1** (chenxiaolong, Rust, GPL-3.0-only), catalog group 9: the newest one
  published at least two weeks earlier (3.39.1 was 4 days old). SHA-256 published in the
  release checked (`ca8e1e02…e4a3`). The official `avbtool` is Python, forbidden in the
  project.
- **AVB key:** `security/avb/testkey_rsa4096.pem`, the AOSP AVB test key
  (`platform/external/avb`, tag `android-15.0.0_r1`), identical to the one UN1CA uses in the
  footers. The APK platform key (`aosp_platform`) **does not work**: it uses RSA exponent 3,
  and the AVB format requires 65537. `HYOS_AVB_KEY` changes the key; the PKCS#8 copy
  (avbroot does not read PKCS#1) and the AVB public key are in `out/tools/avb/keys/`.

### What is signed

| Piece | How |
|---|---|
| Partition images (all EROFS since 15/11/2026) | `avb pack` with the description of the original image of the same partition, saved by the extractor in `config/avb/<image>.toml`: hash tree (dm-verity v1, sha256), FEC (2 roots) and properties recalculated; smallest possible size |
| `boot.img` and `dtbo.img`/`dtbo_lte.img` | signed hash footer, at the factory partition size (61,865,984 and 8,388,608 bytes) |
| `vbmeta.img` | built from the factory one and signed (SHA256_RSA4096) |

The vbmeta keeps the factory bootloader descriptors (`bootloader`, `harx`, `keystorage`,
`ldfw`, `tzsw`), the chains of `recovery`, `prism` and `optics` (Samsung key) and the
properties; it swaps the trees for those of the 6 HyOS990 images and, with a kernel,
**chains `boot` (rollback location 1, free) and `dtbo` to the project key**, so that the
kernel-only zip does not depend on the ROM's vbmeta. Without a kernel (`--no-kernel`), boot
and dtbo stay the factory ones. `--avb-flags` (`build.sh` and `package.sh`): `0` =
verification enabled (default), `3` = disabled. The kernel has `DM_VERITY` and
`DM_VERITY_FEC` enabled. The fstab gained `avb` on `system_ext` and `mi_ext` (fstab module).

### Check (`scripts/avb.sh verify`)

1. Each HyOS990 image referenced by the vbmeta: footer signed with the project key and all
   data (tree, FEC or hash).
2. Consistency: the descriptor in the vbmeta is identical to the one in the image footer.
3. Full chain with the factory partitions (boot, dtbo, recovery, prism, optics and the
   bootloader ones, from the extracted package; sparse images converted with `simg2img` in
   `out/tmp`).

Samsung's factory `prism.img` (CSC and HOME_CSC) **does not match its own tree** on the
computer, even without any change (final content defined on the device). Therefore step 3
only accepts data failures of factory `prism`/`optics`, and only if no signature failed; any
other failure stops packaging.

### Checks

- Isolated tests: original image re-signed; footer generated for a raw image; wrong
  partition name rejected; image with one byte changed rejected; restored image accepted.
- Real build (`patches` → `package`, no kernel): the 6 images signed (3 re-signed, 3
  recreated with tree and FEC), vbmeta built and checked (6 images with data and
  consistency; full chain, only the known prism warning) and Odin AP generated. The recovery
  zip was interrupted because systemd-oomd killed VS Code (see below). Redone in its own
  group, the `package` stage finished (8.0 GB AP and 7.3 GB zip, both in `SHA256SUMS`, with
  the same `vbmeta.img`); not flashed to the device.
- Bug fixed: `avb.sh` left a temporary folder when it failed (`exit` does not trigger the
  `RETURN` trap); the folders are now removed on exit.

### Memory (10 GB of RAM)

systemd-oomd killed the VS Code process group at 22:53 (5.7 GB, high memory pressure): the
build was running inside it, and writing multi-GB files (lz4, brotli) fills the page cache.
For the heavy stages, run outside VS Code or in a group of its own with a memory cap:
`systemd-run --user --scope -p MemoryHigh=5G -p MemoryMax=7G --same-dir ./build.sh …`.

### Pending items

- Validation on the device: acceptance of the vbmeta with a private key by the Samsung
  bootloader (orange state), the `boot` chain (Samsung chains `dtbo`, not `boot`) and
  dm-verity enabled with the EROFS images.
- Public key: replace with a private key before distributing.
