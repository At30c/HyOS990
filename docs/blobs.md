# Blobs from other devices (`blobs/`)

Some features take Xiaomi files from the HyperOS ROM of a device other than the nezha donor. The
first case is the Xiaomi MIVI camera framework, which comes from the MediaTek **rodin** ROM (Redmi
Turbo 4 China, see [micam-adapter.md](micam-adapter.md)). Xiaomi binaries are never committed. The
repository keeps only a **recipe** per source device, and `scripts/blobs.sh` turns the recipe into
the files under `out/blobs/<device>/`.

The **nezha** recipe (10/12/2026) covers files of the donor's own ROM that the port does not
otherwise carry: the rear portrait plugins of its Qualcomm MIVI build, their libraries, parameters
and a dual calibration ([micam-portrait.md](micam-portrait.md)). Its fetch uses the full local donor
extraction when it is present.

The **y2s** recipe (25/12/2026) is the first **Samsung** one (`SOURCE=samsung`): the face HAL of the
last stock S20+ 5G firmware, G986BXXSNHYB1, whose SEC_FR trusted app is the one the LineageOS vendor
ships ([face-unlock.md](face-unlock.md)). See [Samsung recipes](#samsung-recipes).

```
blobs/
  rodin/
    device-blob.conf        # where the files come from
    proprietary-files.txt   # which files, with the SHA-256 of each
  nezha/
    device-blob.conf
    proprietary-files.txt
```

## `device-blob.conf`

`KEY=value` lines. The file is read as data, never executed.

| Key | Required | Meaning |
|---|---|---|
| `DEVICE` | yes | Codename. Must match the directory name. |
| `NAME` | no | Marketing name, for listings. |
| `REGION` | yes | `CN` or `Global`. |
| `REGION_SUFFIX` | yes | Version suffix, for example `CNXM` or `MIXM`. Same as the downloader's `--region`. |
| `METHOD` | yes | `Fastboot`. Only Fastboot packages are supported. |
| `BRANCH` | no | Catalog channel. Default `Stable`. |
| `HYPEROS` | yes | Exact HyperOS version, for example `OS4.0.4.0.XOJCNXM`. |
| `ANDROID` | yes | Android major version of the ROM. |
| `DATE`, `SIZE` | no | Catalog date and size, for listings. |
| `PACKAGE`, `URL`, `MD5` | yes | Package file name, HTTPS link and MD5. The download is checked against the MD5. |
| `VENDOR_BUILD`, `VENDOR_ANDROID` | no | Build of the partitions the files come from. On rodin these are an older, Android 15 based build (vendor freeze). |
| `TIMESTAMP` | no | `ro.<partition>.build.date.utc` of those partitions. Recorded for modules or patches that need to know the exact build. |
| `PARTITIONS` | no | Partitions the files come from. Default `vendor odm`. A listed path outside them is refused. |
| `USED_BY` | no | Modules that use the files. |

The recipe keeps the URL and the MD5, so the version can still be downloaded after the official
catalog stops listing it. `fetch` builds a one-entry catalog from the recipe for
`scripts/downloader.sh`.

## `proprietary-files.txt`

One `<sha256>  <partition path>` line per file, in `sha256sum` format. Comments start with `#`.
A line with only a path gets its hash from `bash scripts/blobs.sh update DEVICE`.

## Commands

```
bash scripts/blobs.sh list                       # recipes and whether they are fetched
bash scripts/blobs.sh fetch rodin                # GitHub Actions (default)
bash scripts/blobs.sh fetch rodin --local        # on this machine
bash scripts/blobs.sh path rodin                 # out/blobs/rodin (fails if missing or stale)
bash scripts/blobs.sh id rodin                   # recipe hash
bash scripts/blobs.sh update rodin [--extract DIR]
bash scripts/blobs.sh archive rodin              # the whole vendor-side images (GitHub Actions)
bash scripts/blobs.sh archive rodin --local      # the same, downloading the package here
bash scripts/blobs.sh conf-id rodin              # archive identity (device-blob.conf only)
bash scripts/blobs.sh scan nezha_global          # "<sha256>  <path>" of every file of the recipe partitions
```

`fetch` gets the files in one of three ways:

1. **Full local extraction.** If `out/extract/hyperos/<device>/<version>/fs` already exists from
   earlier work, the files are copied from it and nothing is downloaded.
2. **GitHub Actions (default).** This keeps the package (10.3 GB for rodin) off the user's PC.
   - `fetch` starts [.github/workflows/blobs.yml](../.github/workflows/blobs.yml) with `gh`.
   - The runner downloads the package, extracts only the recipe partitions and uploads the listed
     files as an artifact named `blobs-<device>-<recipe id>`, kept for 3 days.
   - `fetch` downloads the artifact and checks every SHA-256 again.
   - An artifact that has not expired is reused, so a second machine downloads only the files.
   - Requirements: `gh` logged in, and `blobs/<device>/` pushed to the repository. `fetch` compares
     the remote recipe with the local one first.
   - `HYOS_BLOBS_REPO` (default: the `origin` remote) and `HYOS_BLOBS_REF` (default `main`)
     choose where the workflow runs.
3. **Local (`--local`).** The package goes to `out/downloads/` through `scripts/downloader.sh`
   (resume and MD5). Only the needed partitions are extracted, without FUSE and without the full
   extraction:
   - `tar` takes `images/super.img` out of the package;
   - `simg2img` converts it if it is sparse;
   - `lpunpack -p <partition>_a` (or `<partition>`) splits out each partition;
   - `fsck.erofs --extract` unpacks it.

   The work directory is deleted at the end. The package stays unless `--prune` is given.

Each way ends in `out/blobs/<device>/` with:
- the listed files, in the partition tree;
- `device-blob.conf`;
- `ORIGIN.txt`, naming the way the files arrived;
- `.ready`, holding the recipe hash. If the recipe changes, `path` fails until the next `fetch`;
- `SHA256SUMS` (29/12/2026), generated from the stored files. `fetch` and `path` take the blobs as in
  place only when the recipe matches *and* every stored file matches it; a changed or missing file
  makes `fetch` get them again. A store from before that date is checked once against the recipe
  list and gets its `SHA256SUMS`.

The rule holds for every blob, today's and every new recipe: there is no other path for files taken
from another ROM. Since 29/12/2026 the global eSIM LPA is a blob too (`blobs/nezha_global`, next to the
Gboard), instead of `scripts/lpa_global.sh`.

In the port, a module with `BLOBS=` (the MIVI camera: `BLOBS=rodin nezha`; the eSIM LPA and the
Gboard: `BLOBS=nezha_global`) follows the same rule before its `apply.sh` and its `compile.sh`: blobs in place go on as they are; missing ones are fetched **on this machine**
(`--local`: the package downloaded, only the listed files extracted and stored with their SHA-256).
`HYOS_BLOBS_MODE=remote` makes the port use GitHub Actions instead. The port never passes `--prune`:
the donor's full extraction is the clean base the other modules patch, and it must stay.

The tools are in the `blobs` and `blobs-remote` groups of `scripts/dependencies.sh`.

### Archive of the whole vendor side

`archive` keeps the complete `vendor`, `odm`, `vendor_dlkm` and `odm_dlkm` partitions of the
recipe's ROM (the dlkm ones when the super has them), for analysis (the camera plugins not in the
list yet, their libraries) and for `update` without downloading the ROM again (08/12/2026).

- The runner (workflow input `mode=archive`) downloads the package, unpacks `super.img` and uploads
  the partition images as they are (EROFS, already compressed; modes, owners and SELinux contexts
  kept), with `SHA256SUMS` and `device-blob.conf`, as the artifact
  `blobs-<device>-archive-<conf id>`, kept for 3 days. Its identity is `device-blob.conf` alone:
  changing the file list does not redo it.
- Locally the images go to `out/blobs-archive/<device>/<version>/`, are checked against
  `SHA256SUMS` and extracted into `out/extract/hyperos/<device>/<version>/fs/`, the full local
  extraction that `fetch` and `update` already use.
- `--local` does the same with the package downloaded on this machine.
- Nothing goes into the repository or a release. Keeping the images online for longer than the
  artifact would need a private place (a private repository), which is the owner's choice.

### Scan for a new recipe

`scan` (24/12/2026) lists every regular file of the recipe partitions (`PARTITIONS`) as
`<sha256>  <partition path>`, the `proprietary-files.txt` format, so a new recipe can be written
without downloading the ROM on this PC: copy the lines needed into the list, push and `fetch`.

- The runner (workflow input `mode=scan`) downloads the package, extracts the partitions, hashes every
  file and uploads only the listing as the artifact `blobs-<device>-scan-<conf id>` (3 days).
- Locally the listing goes to `out/blobs-scan/<device>/<version>.sha256`; `--local` makes it on this
  machine.
- First use: `blobs/nezha_global` (the global package of the eSIM LPA, `PARTITIONS=mi_ext product`),
  2,127 files, run 51539557710; Gboard is `product/app/LatinImeGoogle/LatinImeGoogle.apk`, fetched by run
  51541028444 for `product/Gboard`.

**Note:** the repository is public, so while the artifact is kept (3 days), any logged-in GitHub
user can download it. These are the same files that already ship inside the ROM images and the OTA.

## Samsung recipes

`SOURCE=samsung` in `device-blob.conf` takes the files from a stock Samsung firmware instead of a
HyperOS package (`blobs/y2s`, 25/12/2026, for the Samsung face unlock). Its keys:

| Key | Required | Meaning |
|---|---|---|
| `SOURCE` | yes | `samsung` (the default is `xiaomi`). |
| `DEVICE` | yes | Codename, the directory name. |
| `MODEL`, `CSC` | yes | Samsung model (`SM-G986B`) and region (`DBT`). |
| `VERSION` | yes | The version as the Samsung server reports it (`samloader check-update`): `PDA/CSC/MODEM/BOOTLOADER`. |
| `PACKAGE` | yes | Name of the decrypted firmware zip in `out/downloads/samsung/<device>/`. |
| `PARTITIONS` | yes | Partitions of the super the files come from. |
| `ANDROID`, `NAME`, `DATE`, `SIZE`, `USED_BY` | `ANDROID` yes | As for the Xiaomi recipes. |
| `FIRMWARE_FILES` | no | Files of the firmware tars for `firmware`, as `TAR:FILE` (`BL:up_param.bin`); left out of the recipe id. |

The download goes through samloader (topjohnwu/samloader-rs 2.2.0, pinned in the catalog group
`blobs-samsung`), which asks the Samsung server for that exact version and decrypts the zip. The AP tar
is streamed out of the zip (never written), its `super.img.lz4` decompressed and unsparsed, the
partitions lpunpacked, and ext4 images (this firmware) extracted with `debugfs rdump` (no mount, no
FUSE; EROFS as usual). The paths in `proprietary-files.txt` are image paths: a system-as-root
system image lists `system/system/lib64/...`. The Samsung server gives no checksum to pin, so the
per-file SHA-256 is the check. `fetch`, `scan` and the workflow work as for the other recipes;
`archive` does not.

`firmware` (25/12/2026) takes the `FIRMWARE_FILES` of a Samsung recipe out of the firmware tars
(BL, AP, CP or CSC), streamed from the zip like the AP tar; a `FILE.lz4` member is decompressed. By
default the runner (workflow input `mode=firmware`) does it and only the files come back, as the
artifact `blobs-<device>-firmware-<conf id>` (3 days), into `out/blobs-firmware/<device>/<version>/`
with `SHA256SUMS` and `ORIGIN.txt`; `--local` downloads the firmware here. `blobs/y2s` lists
`BL:up_param.bin`, the images the S20+ 5G bootloader draws (its `logo.jpg` is the boot splash).
`FIRMWARE_FILES` is not part of the recipe id (`id`), so adding files does not refetch the listed
blobs or redo the modules that use them.

```bash
bash scripts/blobs.sh firmware y2s   # out/blobs-firmware/y2s/G986BXXSNHYB1/up_param.bin
```

## In the port

A module declares the recipes it uses with `BLOBS=<device> [...]` in `module.conf`:
- the apps stage runs `scripts/blobs.sh fetch <device>` before the module's `compile.sh`;
- the recipe hash is part of the module hash, so a new recipe rebuilds the module.

`vendor/Xiaomi MIVI camera` has `BLOBS=rodin`. Its scripts (`micam_adapter_build.sh`,
`micam_stack.sh`) read `bash scripts/blobs.sh path rodin`. It also installs the recipe as
`/vendor/etc/hyos_micam/rodin-blob.conf`, so the image records which device, region, version and
build the camera files came from.

`vendor/Samsung face unlock` (devices/y2s) has `BLOBS=y2s` and installs the recipe as
`/vendor/etc/hyos_face/y2s-blob.conf`.

## Changing the version

1. Change `HYPEROS`, `PACKAGE`, `URL`, `MD5`, `DATE` and `SIZE` in `device-blob.conf`. Change
   `VENDOR_BUILD` and `TIMESTAMP` too, from the new `vendor`/`odm` build.prop.
2. Download and extract the new ROM once:
   ```
   scripts/downloader.sh hyperos download ...
   scripts/extractor.sh hyperos extract --input ...
   ```
3. Run `bash scripts/blobs.sh update <device>` to refresh the hashes. A file that no longer exists
   fails, with its path.
4. If the stack needs a file that is not on the list, `micam_stack.sh` fails and names it. Add the
   path and run `update` again.
5. Push the recipe, then run `fetch`.

The rodin list was generated on 06/12/2026 from the files the camera stack copied when built from
the full extraction (240 files, 86 MB). The library closure was resolved against the LineageOS
24.0 y2s vendor: libraries that vendor already has are not listed. The stack built from
`out/blobs/rodin` gave the same tree and MANIFEST as the build from the full extraction.

## Download speed and the first Actions runs

Xiaomi serves each package from several hosts under the same path (`xiaomi_hosts` in
`scripts/blobs.sh`; a recipe may add more with `MIRRORS=`). `fetch` probes each host with an 8 MiB
range, then downloads with `aria2c` over 16 connections split across every host that answered. The
downloader then checks the MD5 of the file.

A single connection is not enough. The Xiaomi hosts throttle it after the first megabytes. On
06/12/2026 the first Actions runs downloaded with one curl connection:

| Run | Result |
|---|---|
| 47716298974 | android-tools did not build: `libbz2-dev` was not declared (now in `scripts/android_tools.sh`). |
| 47716714870 | timed out at 90 min, package at 29% (cdnorg, about 0.6 MB/s). |
| 47726529499 | timed out at 3 h, package at 64%. cdnorg gave 5.8 MB/s in the probe, then throttled. |
| 47746865638 (07/12, aria2c) | **passed in 8 min.** The 9.6 GiB package came from cdnorg and the Singapore Aliyun bucket at up to ~400 MiB/s. The download, extraction and copy step took 3 min 47 s. The 240 files that came back were identical to the local `out/blobs/rodin`. |
