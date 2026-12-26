# macOS compatibility (not tested)

Nothing in the builder has been run on macOS. This page records what would and would not work,
from reading the scripts and the dependency catalog (25/12/2026).

## Native macOS: not supported

- The builder is Bash written for GNU/Linux: it reads `/proc` (progress bars, the WSL check), uses
  `flock`, GNU coreutils (`sha256sum`, `md5sum`, `readlink -m`, `stat -c`) and GNU `sed`/`grep`
  options, and `scripts/dependencies.sh` installs packages with apt. macOS ships BSD tools and Bash 3.2.
- Several pinned tools are Linux x86_64 binaries, and the catalog refuses other hosts: the NDK r25c
  used by the HAL builds, the Android Clang r450784d, the ExtremeKRNL mkbootimg/mkdtimg and the
  build-tools 37.0.0 (apksigner, zipalign).
- The image stages need Linux file system tools: e2fsprogs (`debugfs`, `mke2fs`), erofs-utils,
  f2fs-tools, `simg2img`, `lpunpack`/`lpmake`, and FUSE mounts (`fuse2fs`, `erofsfuse`) in
  `scripts/unpack_partitions.sh`.
- The `out/` disk used so far is ext4, which macOS does not mount without third-party drivers.

## What would work

1. **GitHub Actions.** Since 25/12/2026 the builds, images and OTA packages are made by
   [build.yml](../.github/workflows/build.yml) on GitHub's Ubuntu runners, and the blobs by
   [blobs.yml](../.github/workflows/blobs.yml). From a Mac, `git` and `gh` are enough to start runs
   (`gh workflow run`) and download their artifacts. The helper scripts that start runs for you, such
   as `scripts/blobs.sh fetch`, still expect the GNU tools, so run them from the Linux environment
   below.
2. **A Linux virtual machine or container** on the Mac (UTM, Lima, OrbStack, Docker Desktop) with
   Ubuntu. The builder runs unchanged inside, with the repository and `out/` on the guest's own Linux
   file system, not on a folder shared with macOS (the same rule as WSL2 and `/mnt/c`).
   - Intel Mac: an x86_64 guest runs everything as on a Linux PC.
   - Apple Silicon: the guest is arm64. The x86_64-only tools listed above need x86_64 emulation
     inside the guest (Rosetta for Linux, which Apple's virtualization offers to Linux VMs on
     macOS 13 or later, or a fully emulated x86_64 guest, much slower), or arm64 replacements added
     to the catalog. jq, yq, samloader and the updater already have aarch64 entries.
3. **Phone tools natively on macOS.** adb and fastboot (Android SDK platform-tools for macOS) and
   Heimdall (macOS builds, libusb) work without the Linux environment. `scripts/wsl_check.sh`,
   usbipd-win and `mount_out_disk.bat` are for Windows and do not apply.
