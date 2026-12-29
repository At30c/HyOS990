# Continuous integration (GitHub Actions)

`.github/workflows/tests.yml` runs on every push and pull request (and by hand). The runner
(`ubuntu-24.04`) installs the `system`, `tests`, `hyperos`, `avb`, `extract` and `package` groups of
`scripts/dependencies.sh`, in that order, as `./build.sh deps` would (apt first, then the pinned
downloads and the android-tools and erofs-utils builds into `out/tools`), and runs the suites that
need nothing built or downloaded from firmware. `install` ends with a check that also covers
tools of other groups, and two groups depend on each other (`avb` checks `simg2img`, which
`package` installs through apt; `package` checks `avbroot` from `avb`), so the job installs every
group first and then runs `check` for each, which must pass (run 49196640532 stopped there). The repository's `out/` is used, as on the owner's machine: some
suites read `out/tools` and create their temporary directories in `out/`. `out/tools` is cached by
the hash of `scripts/dependencies.sh` and `scripts/android_tools.sh`.

Suites run (21): `audio_dependencies`, `blobs`, `build`, `cache_logs`, `device_check`,
`display_brightness`, `display_config_groups`, `downloader`, `extractor`, `logging_cache`,
`lpa_global`, `package`, `patch_vbmeta`, `port`, `recovery_failures`, `recovery_images`, `stamp_rom`, `up_param`, `vibrator_he` (both since 25/12/2026), `exec_modes` (26/12/2026: module files under bin/ keep the executable mode in Git), `windows_share` (26/12/2026: the Windows folder, with stand-ins for the Windows tools).

Left out, with the reason (13/12/2026):

| Suite | Why |
|---|---|
| `audio_binder` | needs the HIDL audio built (`scripts/audio_build.sh`) |
| `graphics_install` | needs the port and the graphics built |
| `ota_publish` | needs the payload tools in `out/tools` (passes with the local `out/`) |
| `provision_finddevice` | needs apktool (`apk` group) and the real Provision APK |
| `dependencies` | fails on the owner's machine too: the `extract` group now builds android-tools, which stops under the test's mocked `PATH` before the final check the test expects |

First runs: 49194403652 failed in the dependency step (`install` takes one group); 49194492232 ran
the suites with `HYOS_OUT_DIR` in the runner's temporary directory: 11 passed, `blobs`,
`device_check` and `lpa_global` failed for the missing repository `out/` and `out/tools`
(`lpunpack`), `recovery_images` for `img2simg` (`package` group). `tests/test_extractor.sh` now
puts `out/tools/android-tools/bin` on `PATH` before looking for `lpmake` (the catalog installs it
there; it only passed where that directory was already on `PATH`). Simulated on a clean worktree
of the commit with the six groups: all 16 suites pass.

## Full build (`.github/workflows/build.yml`, 14/12/2026)

Every build of a device, started by hand (`gh workflow run build.yml -f device=y2slte -f sbl_ref=main
-f ota_base=latest`): since 25/12/2026 the owner builds only here, the OTA included (nothing heavy runs
on the owner's machine). One `ubuntu-24.04` job (6 h limit) runs, in order:

1. checks out this repository and the public At30c/ShitBootloader next to it (where
   `scripts/kernel_slot.sh` looks for it), at `sbl_ref`;
2. frees the preinstalled toolchains and puts `out/` on the larger of `/` and `/mnt` (a clean build
   peaks near 100 GB: donor 10 GB downloaded and 21 GB extracted, port 13 GB, kernel objects up to
   20 GB, images and packages 14 GB, tools 14 GB);
3. restores the release keys from the `HYOS_RELEASE_KEYS` secret (base64 of a tar.gz of
   `~/.hyos990-keys`, never printed). Only the owner creates it, from the owner's machine:
   `tar -C ~/.hyos990-keys -cz . | base64 -w0 | gh secret set HYOS_RELEASE_KEYS --repo At30c/HyOS990`
   (it exists since 14/12/2026). Since 23/12/2026 a run without it signs with the public AOSP test
   keys (`scripts/release_keys.sh` falls back to them), warns, and names the artifact `...-testkeys`:
   a test build whose OTA cannot update a device running a release build (before, the job stopped);
4. `./build.sh <device> --to deps`; the donor is pinned to the nezha blob recipe (`blobs/nezha`, the
   HyperOS of the last release: the catalog lists only the newest one and drops older versions), so
   `blobs.sh fetch nezha --local` downloads that package and takes the nezha camera blobs, and
   `./build.sh <device> --from extract --to extract` extracts it (the download stage is skipped) and
   the pinned LineageOS vendor, whose ZIP comes from a draft release of this repository when one
   keeps it (`inputs-lineage-y2s-20261121` for the 21/11 nightly, which left the LineageOS mirror;
   drafts are only visible with push access, hence `contents: write`; nothing is pushed) and
   otherwise, since 23/12/2026, from the official mirror (`HYOS_LINEAGE_VENDOR_URL`, the 19/12
   nightly of `bases-0.4.0`), SHA-256 checked either way; the donor package stays for the
   first-stage ramdisk of the package stage; HyperOS packages download with aria2c over every
   Xiaomi host that answers (`scripts/downloader.sh`, the same logic as `scripts/blobs.sh`);
4b. since 23/12/2026, the ShitBootloader's own dependencies (`scripts/dependencies.sh install` of that
   repository: mkbootimg, `stb_truetype.h` and the Roboto font in its `out/tools`, with HyOS990's NDK
   r25c as `SBL_NDK_DIR`, as `scripts/kernel_slot.sh` passes it). Run 51306292179 passed the downloads,
   the extraction, kernel, port and images in about 55 minutes and stopped on them in the package stage
   (the new job-log tail showed it); the 14/12 runs most likely stopped there too;
5. the rodin camera blobs (`blobs.sh fetch rodin --local --prune`) and the global eSIM LPA
   (`lpa_global.sh fetch`: the global package pinned in `configs/lpa-global.conf`, the one of the
   0.2.9 LPA, because the catalog lists only the newest global builds and some come without an MD5;
   then `lpa_global.sh prepare`, which checks the LPA files against the pin, `blobs.sh fetch
   nezha_global --local --prune` (the same package carries the Gboard of `product/Gboard`), and the
   package is deleted);
5b. every other blob recipe named by `BLOBS=` in the `module.conf` files of the device's layers that
   is not in place yet, fetched with `--local --prune` (since 25/12/2026: the stock S20+ 5G firmware of
   `blobs/y2s`, 7.3 GB from the Samsung server through samloader, for `vendor/Samsung face unlock`);
   without this step the port stage fetches a missing recipe itself and keeps its package; the step
   installs the `blobs` and `blobs-samsung` tool groups first when a recipe is missing (samloader is not
   a build dependency: run 51846463187 stopped on it);
6. `./build.sh <device> --from kernel --to package --format zip` (the loader and the slot images
   are built from the checked-out ShitBootloader) and `scripts/ota_payload.sh <device>` (full A/B
   OTA, in `out/ota/<device>-lineage`);
6a. since 25/12/2026, unless `ota_base` is `none`, the incremental A/B OTA from a published version
   (`latest` by default): the donor and vendor extractions and downloads are deleted first (about
   30 GB), `scripts/ota_base.sh <device> --version <v>` rebuilds the base from that version's full
   OTA in At30c/HyOS990-OTA (manifest of `OTA_MANIFEST`, relative parts from the release of that
   version, size and MD5 of the manifest, every image checked against the payload SHA-256 by
   `scripts/payload_extract.pl`, version and timestamp read from its `system.img`), and
   `scripts/ota_payload.sh <device> --base <dir> --delta-only` makes the incremental next to the
   full one; a failure leaves the full OTA and a warning. Those images are the ones a device runs
   after that build (full OTA, incremental or recovery ZIP, all from the same images), so the saved
   bases of `out/ota/base` (`scripts/ota_publish.sh save-base`) are no longer needed here. A local
   build whose base was never published (an Actions artifact the device runs) takes it from that
   full OTA ZIP instead: `scripts/ota_base.sh <device> --zip FILE` (29/12/2026; same payload SHA-256
   checks, version and timestamp from its `system.img`). Such a base is not for a release: it gets
   `release=no`, its incrementals `base_release=no`, and `scripts/ota_publish.sh` leaves them out;
6b. keeps the compiler caches across runs (a runner starts empty): `actions/cache` restores the
   newest `ccache-<device>-*` cache (`out/.cache/ccache-kernel` of `scripts/lineage_kernel.sh`, about
   1 GB for the real and the loader kernel, and `~/.cache/ccache` of the android-tools and
   erofs-utils builds) before the dependencies and saves a new one after the build step, also when
   it failed, with `ccache -s` in the log; the repository cache limit is 10 GB, oldest evicted first;
7. uploads the recovery ZIP, the full and incremental OTA ZIPs with their `ota_info*.txt` and
   `origin.txt` (until 25/12/2026 the collect step looked for the OTA in `out/package`, where it is not:
   the 0.4.1 artifact had no OTA), `loader.img`, `boot_slot.img` and `SHA256SUMS` as the
   artifact `HyOS990-<device>-<version>-<commit>` (7 days); on failure, `out/logs/` (7 days) and,
   since 23/12/2026, the last 120 lines of the build log in the job log itself (kept 90 days): the
   cause of the failure of run 49375154357 (14/12, build step after 1 h 8 min) was lost with its
   log artifact.

Running it on a branch: `gh workflow run build.yml --ref bases-0.4.0 -f device=y2slte -f sbl_ref=main`.

First complete run: 51317742409 (23/12/2026, `bases-0.4.0` at 6e36942, 0.4.1 with HyperOS 4.0.7.0):
every step passed in 2 h 6 min (kernel to package and the full OTA), signed with the release keys of
the secret; artifact `HyOS990-y2slte-0.4.1-6e36942`, 6.6 GB. The local build of the same version
took 37 min from base to images on a warm `out/` (no download, extraction or kernel).

Releases (publishing to At30c/HyOS990-OTA) need their own
workflow and a token with write access to that repository; not written yet (`docs/ota-updater.md`
keeps the local release flow).

Flaky once: on f5027e6 (run 49282338667, first attempt) `test_build` stopped right after its
standalone extract stage (`build.sh extract --keep-intermediate --reextract`, then the dry run whose
output goes to a file), with no message in the log; the rerun of the failed job passed and the
suite passes on a clean worktree of the same commit. Cause unknown; if it repeats, make the suite
print that dry-run log on failure.
