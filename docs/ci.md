# Continuous integration (GitHub Actions)

`.github/workflows/tests.yml` runs on every push and pull request (and by hand). The runner
(`ubuntu-24.04`) installs the `system` and `tests` groups of `scripts/dependencies.sh`, as
`./build.sh deps` would, with `HYOS_OUT_DIR` in the runner's temporary directory, and runs the
suites that need nothing built or downloaded beforehand.

Suites run (15): `audio_dependencies`, `blobs`, `build`, `cache_logs`, `device_check`,
`display_brightness`, `display_config_groups`, `downloader`, `logging_cache`, `lpa_global`,
`package`, `patch_vbmeta`, `recovery_failures`, `recovery_images`, `stamp_rom`.

Left out, with the reason (13/12/2026, each suite run with an empty `out/`):

| Suite | Why |
|---|---|
| `audio_binder` | needs the HIDL audio built (`scripts/audio_build.sh`) |
| `graphics_install` | needs the port and the graphics built |
| `ota_publish` | needs the payload tools in `out/tools` (passes with the local `out/`) |
| `extractor` | needs `lpmake` (android-tools build, `extract` group) |
| `provision_finddevice` | needs apktool (`apk` group) and the real Provision APK |
| `port` | fails on the owner's machine too: `fs_set` in `scripts/port.sh` passes the line through `awk -v`, which drops the backslashes of escaped file_contexts paths (`new\.conf`) |
| `dependencies` | fails on the owner's machine too: the `extract` group now builds android-tools, which stops under the test's mocked `PATH` before the final check the test expects |

`extractor` and `provision_finddevice` can join once the job installs their groups; `port` and
`dependencies` once fixed.

The camera build, full builds and OTA releases are not in CI yet (`docs/ota-updater.md` keeps the
release flow).
