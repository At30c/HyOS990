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

Suites run (16): `audio_dependencies`, `blobs`, `build`, `cache_logs`, `device_check`,
`display_brightness`, `display_config_groups`, `downloader`, `extractor`, `logging_cache`,
`lpa_global`, `package`, `patch_vbmeta`, `recovery_failures`, `recovery_images`, `stamp_rom`.

Left out, with the reason (13/12/2026):

| Suite | Why |
|---|---|
| `audio_binder` | needs the HIDL audio built (`scripts/audio_build.sh`) |
| `graphics_install` | needs the port and the graphics built |
| `ota_publish` | needs the payload tools in `out/tools` (passes with the local `out/`) |
| `provision_finddevice` | needs apktool (`apk` group) and the real Provision APK |
| `port` | fails on the owner's machine too: `fs_set` in `scripts/port.sh` passes the line through `awk -v`, which drops the backslashes of escaped file_contexts paths (`new\.conf`) |
| `dependencies` | fails on the owner's machine too: the `extract` group now builds android-tools, which stops under the test's mocked `PATH` before the final check the test expects |

First runs: 49194403652 failed in the dependency step (`install` takes one group); 49194492232 ran
the suites with `HYOS_OUT_DIR` in the runner's temporary directory: 11 passed, `blobs`,
`device_check` and `lpa_global` failed for the missing repository `out/` and `out/tools`
(`lpunpack`), `recovery_images` for `img2simg` (`package` group). `tests/test_extractor.sh` now
puts `out/tools/android-tools/bin` on `PATH` before looking for `lpmake` (the catalog installs it
there; it only passed where that directory was already on `PATH`). Simulated on a clean worktree
of the commit with the six groups: all 16 suites pass.

## Full build (`.github/workflows/build.yml`, 14/12/2026)

A test build of one device, started by hand (`gh workflow run build.yml -f device=y2slte
-f sbl_ref=main`). One `ubuntu-24.04` job (6 h limit) runs, in order:

1. checks out this repository and the public At30c/ShitBootloader next to it (where
   `scripts/kernel_slot.sh` looks for it), at `sbl_ref`;
2. frees the preinstalled toolchains and puts `out/` on the larger of `/` and `/mnt` (a clean build
   peaks near 100 GB: donor 10 GB downloaded and 21 GB extracted, port 13 GB, kernel objects up to
   20 GB, images and packages 14 GB, tools 14 GB);
3. restores the release keys from the `HYOS_RELEASE_KEYS` secret (base64 of a tar.gz of
   `~/.hyos990-keys`, set with `gh secret set`, never printed) and stops when it is missing, so a
   build never falls back to the public test keys;
4. `./build.sh <device> --to deps`; the donor is pinned to the nezha blob recipe (`blobs/nezha`, the
   HyperOS of the last release: the catalog lists only the newest one and drops older versions), so
   `blobs.sh fetch nezha --local` downloads that package and takes the nezha camera blobs, and
   `./build.sh <device> --from extract --to extract` extracts it (the download stage is skipped) and
   the pinned LineageOS vendor, whose ZIP comes from the draft release `inputs-lineage-y2s-20261121`
   of this repository (the nightly left the LineageOS mirror; drafts are only visible with push
   access, hence `contents: write`; nothing is pushed); the donor package is deleted once extracted; HyperOS packages download with aria2c over every Xiaomi host that answers
   (`scripts/downloader.sh`, the same logic as `scripts/blobs.sh`);
5. the rodin camera blobs (`blobs.sh fetch rodin --local --prune`) and the global eSIM LPA
   (`lpa_global.sh fetch`: the global package pinned in `configs/lpa-global.conf`, the one of the
   0.2.9 LPA, because the catalog lists only the newest global builds and some come without an MD5;
   then `lpa_global.sh prepare`, which checks the LPA files against the pin, and the package is
   deleted);
6. `./build.sh <device> --from kernel --to package --format zip` (the loader and the slot images
   are built from the checked-out ShitBootloader) and `scripts/ota_payload.sh <device>` (full A/B
   OTA, no incremental: the OTA base images live only on the owner's machine);
6b. keeps the compiler caches across runs (a runner starts empty): `actions/cache` restores the
   newest `ccache-<device>-*` cache (`out/.cache/ccache-kernel` of `scripts/lineage_kernel.sh`, about
   1 GB for the real and the loader kernel, and `~/.cache/ccache` of the android-tools and
   erofs-utils builds) before the dependencies and saves a new one after the build step, also when
   it failed, with `ccache -s` in the log; the repository cache limit is 10 GB, oldest evicted first;
7. uploads the recovery ZIP, the full OTA ZIP, `loader.img`, `boot_slot.img` and `SHA256SUMS` as the
   artifact `HyOS990-<device>-<version>-<commit>` (7 days); on failure, `out/logs/`.

Releases (publishing to At30c/HyOS990-OTA) need their own
workflow and a token with write access to that repository; not written yet (`docs/ota-updater.md`
keeps the local release flow).

Flaky once: on f5027e6 (run 49282338667, first attempt) `test_build` stopped right after its
standalone extract stage (`build.sh extract --keep-intermediate --reextract`, then the dry run whose
output goes to a file), with no message in the log; the rerun of the failed job passed and the
suite passes on a clean worktree of the same commit. Cause unknown; if it repeats, make the suite
print that dry-run log on failure.
