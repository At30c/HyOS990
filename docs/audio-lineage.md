# LineageOS HIDL 6.0 audio for the Exynos 990

## State validated in isolation — 17/11/2026

The boot diagnosis showed that the service loaded the HyperOS `libbinder_ndk.so` next to the
VNDK30 `libbinder.so` and failed on a `BBinder` symbol. The fix removes the optional Binder
NDK/AIDL path from `service.cpp` and keeps only C++ Binder on `/dev/vndbinder`, hwbinder and
the HIDL 6.0 interfaces. It is in `patches/audio/0002-strictly-hidl-service.patch`; the
service is not linked to `libbinder_ndk.so` and the checks reject that dependency or
`ABinder*` symbols.

The first integration revealed two further problems: the manifest registered libraries by
the mutable path in `out/port` and, after that, a clean base showed a missing transitive
`libprocessgroup.so`. Pool `v2` solved both: it publishes `LINK-INPUTS.sha256` from
immutable copies and recursively closes the non-Bionic `DT_NEEDED` dependencies.

The next boot located the last source of the Binder mix: the closure picked the HyperOS
`libmediautils.so` for `dumpMemoryAddresses`, and that Android 17 library requires
`libbinder_ndk.so`. The build now locates the Samsung SM-G986B extraction and prefers VNDK30,
Samsung `vendor/lib`, Samsung `vendor/lib/vndk`, Samsung `system/lib` and only then the
mutable area of the port. The Samsung copy
(`74ba0326f3052a1e8eb28dbbcd7e9aa5b2926fbe7b07127d209cf056becefb1b`)
replaced the HyperOS one
(`9186b1473e68d5ac8f1801361c5910b38206528a2fc03b1495fb386b94b3b31c`), and the pool and
the installation reject any transitive `libbinder_ndk.so`.

The following logcat, however, showed that the Samsung `libmediautils.so` itself is
incompatible with the VNDK30 `libutils.so`: it requires
`_ZNK7android7RefBase22incStrongRequireStrongEPKv`, a symbol VNDK30 does not export.
Replacing the global `libutils.so` is not safe: the HyperOS one requires
`_ZNSt3__122__libcpp_verbose_abortEPKcz` and the Samsung one would change the ABI of all
ARM32 blobs. The symbol came only from the `-m` diagnostic option, which calls
`dumpMemoryAddresses`; the impls also use `android::base::LogMessage` and `ShouldLog`,
already provided by the VNDK30 `libbase.so`. The new patch
`patches/audio/0003-remove-mediautils-diagnostics.patch` replaces that call with a fixed
message, CMake builds the prepared `Device.cpp` and the link no longer includes
`libmediautils.so`. The installation removes a leftover of the library when its hash still
matches the old manifest.

The real result is `out/audio/y2slte/resultado.WnTZ49`, with `current` pointing to it; the
SHA-256 of the service remains
`77239c0f9affb0e90e6721c848e864537cb4023106e44a59969015dfb80196fe`. Passed:
`tests/test_audio_binder.sh` (seven artifacts, absence of `libbinder_ndk.so` and
`libmediautils.so` in `LINK-INPUTS`/`DT_NEEDED`), `tests/test_audio_install.sh` (isolated
installation, removal of the leftover, reapplication and rejected corruption), plus syntax,
`test_build`, `test_dependencies` and `test_port`. The mandatory routine was run with
`./build.sh y2slte --from base --to images --fast`, log
`out/logs/build/20261117T142446Z.hgaFSa.log`: 19/19 modules applied, apps recomposed and six
EROFS images generated in `out/images/y2slte`, with `system.img` and `vendor.img` regenerated
and signed. No package, flash, reboot or change on the device was made in this delivery.

During the recovery `scripts/port.sh` was also fixed: `--output` is now normalized to an
absolute path before being handed to the modules. The failure happened because a relative
path started being resolved inside the module folder. This fix was validated again by the
port suite.

## Binder pool fix — 16/11/2026

Real tombstones showed `Binder threadpool cannot be shrunk after starting`: in the loaded
set, C++ and NDK reach the same ProcessState and the one-thread configuration happened after
the start. The builder now applies local patch 0001 to a copy in out, configuring before
starting through both APIs. It keeps the vndbinder driver and hwbinder; origin/license
preserved. The module checks BUILD-INPUTS.sha256 to recompile when the recipe/patch changes.
Real test of the ARM32 object in tests/test_audio_binder.sh. Details and limits in
docs/selinux-hyperos.md; operation on the device is still pending. (02/01/2027: the test was
removed; no module installs this ARM32 service since the LineageOS vendor base, and
`scripts/audio_build.sh` is still used only for its `--stage host` hidl-gen.)

## Integration into the build module — 16/11/2026

The installation is concentrated in `scripts/audio_build.sh`, without a second installer
script. The build publishes `current` only when it finishes. Usage:

```bash
# Build and install into the local port.
bash scripts/audio_build.sh y2slte --install
# Reuse the existing publication, without recompiling.
bash scripts/audio_build.sh y2slte --stage install
```

`--port-dir` and `--output` are still available. The audio part of `port/vendor/LineageOS/` (`audio/apply.sh`)
calls this routine in the patches stage; if `current` does not exist, it prepares the build
first. The publication is specific to the target folder, without automatically selecting
the result of the other device.

The seven artifacts are installed in vendor/bin/hw, vendor/lib and vendor/lib/hw. The
DT_NEEDED dependencies are walked recursively: libraries missing from the vendor are copied
from the folders of the verified link inputs. When a dependency also exists in the vendor
root, the exact input recorded in `LINK-INPUTS.sha256` wins; this prevents a library from
another Android version from silently replacing the ABI used at link time. Repeated
basenames with different paths are rejected as ambiguous. Each ELF walked must be ARM32; a
dependency not found stops before the artifacts are copied to the vendor.
libc/libm/libdl/libdl_android are still provided by the base ARM32 runtime. SHA256SUMS and
LINK-INPUTS are verified; NOTICE-AOSP and the origin are kept in vendor/etc/audio-lineage,
together with the RUNTIME-SHA256SUMS inventory of the copied files.

The main manifest migrates only audio core/effects from 5.0 to 6.0. The Samsung RC is kept,
with its permissions/groups/capabilities, and receives the 6.0 interfaces. The physical
audio.primary drivers and Samsung effects are kept. The executable context is
hal_audio_default_exec, using the hal_audio_default domain and rules already present in the
Samsung policy. The installation requires these types, updates vendor_file_contexts and the
module declares the context for the image. The port automatically registers the new files
and their modes in fs_config. No broad permissions, permissive domain or allow rules without
AVC evidence are added. If the test on the device reveals new denials, the specific rules
will still have to be evaluated from the logs.

A new publication changes the module hash in the port; changes to the recipes also
invalidate its installation. To recompile after changing sources/recipes, run the command
with `--install`. Direct installation calls delegate to the patches stage to register files,
modes and contexts in the builder state; afterwards just run images/package. The internal
routine does not call patches again when it was already started by the module, avoiding
recursion.

The test `tests/test_audio_install.sh` uses real ELFs already published in an isolated
vendor; it checks copying, manifest/contexts, policy preservation, reapplication without
duplicating interfaces and rejection of a corrupted artifact. It also injects the Android 37
`libbase.so` that caused the OMX crash and proves it is replaced by the VNDK 30 one, which
exports the old variant of `WriteStringToFd`. It does not replace a linker, symbol, VINTF and
SELinux test at runtime on the device. The following sections record the history before the
integration.

The integration was reapplied to the real y2slte port by the patches stage and the audio was
recompiled because the recipe changed. The `vendor.img`, the recovery ZIP, the AP for TWRP
and the 17/11 kernel ZIP were generated. A first attempt ran out of space during userdata;
old temporary files were removed and the repeated `package` finished. There was no flash. To
redo only the artifacts:

```bash
./build.sh y2slte images package
```

## Build implemented — 16/11/2026

Created `scripts/audio_build.sh`, with configurations in
`configs/audio/host/CMakeLists.txt` and `configs/audio/device/CMakeLists.txt`. Full build run
successfully using the local y2slte port.

```bash
bash scripts/audio_build.sh y2slte
```

The script also accepts y2s, `--jobs N` (default 4), `--port-dir FOLDER` and
`--output FOLDER`. It honors HYOS_OUT_DIR and HYOS_TOOLS_DIR. Default output:
`out/audio/<target>/`, with logs per step and the result in `resultado.XXXXXX/`.

Stages selectable with `--stage`:

| Stage | Operation |
|---|---|
| host | Builds hidl-gen, libbase and parts of liblog for the computer, using Clang, CMake, Ninja, Bison, Flex, OpenSSL and JsonCpp |
| generate | Uses the built hidl-gen and AIDL33 to generate HIDL headers and AIDL C++ code |
| build | Generates the headers and compiles/links the ARM32 implementations, utilities and service; requires host already prepared |
| all | Runs host, generation and build; default |

There are nine HIDL packages and four AIDL modules declared in the catalog. The AIDL sources
are read from the Android.bp files by the new `audio_dependencies.sh --sources` mode; there
is no second manual copy of the file lists. The common audio interface receives VINTF
flags/version 1. The generators only produce files in out.

The runtime used for linking comes from the selected port. The script reads
ro.vndk.version in the vendor (30 in the test), extracts the ARM32 libraries from the
matching APEX with unzip/debugfs without root and selects 21 libraries from the port/VNDK.
It does not use Qualcomm audio libraries nor the old Exynoobs binaries as substitutes for
the build. The inputs are copied to a folder identified by hash and recorded in
LINK-INPUTS.sha256 in the result.

The build uses the platform libc++ (`std::__1`), without RTTI/exceptions, and not the app
runtime `std::__ndk1`. It also compiles the original FmqInternal.cpp inside the
implementations, with hidden symbols: the recent headers need verification/log methods that
are not in the old FMQ runtime. These methods keep the original checks; they are not empty
functions. The memory diagnostic that called `dumpMemoryAddresses` was removed by patch
`0003`, because all available variants of `libmediautils.so` are incompatible with the
VNDK30 `libutils.so` or reintroduce Binder NDK. The global FMQ library was not replaced.

Published result: service android.hardware.audio.service, implementations
android.hardware.audio@6.0-impl.so and android.hardware.audio.effect@6.0-impl.so, plus four
common/core/effect helper libraries. Seven files in vendor/bin/hw, vendor/lib and
vendor/lib/hw, all ELF32/ARM. The publication uses an explicit list and does not include old
files left in the object folder. It includes SHA256SUMS, NOTICE-AOSP, ORIGEM.txt and records
of the inputs/recipes.

The linker uses --no-undefined. The script also checks the architecture of the published
files and rejects RPATH/RUNPATH or dependencies with absolute paths. Sources use a shared
lock during the build; preparation uses an exclusive lock. Simultaneous builds on the same
output are rejected. CMake/Ninja keep the objects; generation and copying of the inputs may
cause recompilation or relinking even without a functional change, with no promise of a
fully no-op build.

Real check: hidl-gen built, nine HIDL packages and four AIDL modules generated, service and
libraries linked without direct undefined symbols, seven ARM32 ELFs published. Bash syntax,
catalog tests and the audio dependency test passed; the extended test covers the transitive
lookup of source files and rejection of a missing file. The audio group now gathers 37
tools/packages; all present in the observed environment, including libjsoncpp-dev. No apt was
run by the build script.

**Integration into the real port and boot are still pending.** The script only installs into
the port when called by the module/its own stage; it does not change the existing HIDL5
manifest outside that stage, does not swap RC services on its own and does not generate
firmware. The real build test was on the y2slte target; y2s is selectable but did not have a
recent full build. Successful linking and isolated installation do not prove the resolution
of libraries in the Android linker namespaces nor working audio; the remaining dependencies
and the interfaces still need to be observed in the vendor process. No Android binary was run
on the host, no device was rebooted or flashed.

Logs of the runs in out/analysis/audio-lineage/script-build-final.log and
out/audio/y2slte/logs. The sections below record the previous state of the work.

## State: dependencies cataloged — 16/11/2026

The `audio` group in `scripts/dependencies.sh` now declares the tools, development packages,
toolchain, AIDL generator and sources needed by the declared dependencies of the audio
targets. The earlier sections below describe the initial import; the catalog and toolchain
pending items recorded there were handled in this update.

```bash
# Show what will be installed, without changing the system.
bash scripts/dependencies.sh plan audio
# Install prerequisites, prepare the sources and check the graph.
bash scripts/audio_sources.sh deps
# Diagnosis only: tools, sources and transitive modules.
bash scripts/audio_sources.sh check-build-deps
```

`dependencies.sh install audio` and `install all` also prepare and audit the sources after
checking the tools. This includes the `./build.sh deps` stage. Only the central installer
uses sudo for the apt packages. None of these commands builds the HAL or installs files into
the port.

| Dependency group | Declaration and origin |
|---|---|
| Host | Bash, Git, Perl, CMake, Ninja, pkg-config, GCC/G++, Make, Bison, Flex, dpkg-query and utilities; apt packages in the catalog |
| Host development | libssl-dev, libjsoncpp-dev and zlib1g-dev; apt |
| Android compiler and sysroot | NDK r25c, revision 25.2.9519653, LLVM 14; Google download pinned by SHA-256 |
| Target | armv7a-linux-androideabi, API 30, sysroot with ARM32 Bionic and libc++ |
| AIDL generator | build-tools 33.0.2, matching the Android 13 reference; Google download with SHA-256, separate from the SDK 37 used for signing |
| HIDL generator | sources of hidl-gen, hashing, host_utils and utils; AOSP13 commit pinned and dependencies included in the graph; still needs to be built |
| Android libraries/interfaces | 28 partial projects with pinned commits; selection in the central catalog |

There are 31 tools/packages in the group. The diagnosis counts missing and incompatible
items and returns an error if anything is pending. NDK and AIDL are checked by receipt and
hash of the installed content. Development apt packages are checked with dpkg-query, without
confusing them with executables in PATH.

The NDK installs only the toolchain/sysroot and metadata in out/tools/audio; it does not use
ndk-build, repo, Python or venv. The `android-ndk` compiler is a wrapper script for the
ARM32/API30 Clang++. `android-aidl` uses SDK 33 in out/tools/apk. Both require a Linux x86_64
host. Originals, licenses and previous files remain preserved. Downloads are reused by hash.

The source selections were fixed and extended: `audio/6.0` was missing from the first
selection, as well as libmediahelper, Binder/Permission, imported graphics interfaces, AIDL
conversions, libhwbinder, Bionic, JNI, helper libraries and parts of the HIDL generator. An
existing clean tree can receive the extension of the partial checkout; local changes still
cause a rejection.

`scripts/audio_dependencies.sh` walks transitive dependencies from the targets
`android.hardware.audio@6.0-impl`, `android.hardware.audio.effect@6.0-impl`,
`android.hardware.audio.service` and `hidl-gen`. It examines `.bp` definitions, defaults,
libraries, headers, imports and references to filegroups. It resolves names of modules
generated from AIDL/HIDL. Real result: **164 modules examined, zero missing definitions**.
The check is conservative, including dependencies of conditional variants.

Limit of the audit: it checks literal declarations and available definitions; it does not
fully interpret Soong, does not generate code and does not prove that all combinations of
headers, ABI and build options are compatible. It is not a complete Android tree. Still to
implement: the build of the targets, including the hidl-gen executable and the generated
AIDL/HIDL code, and validation of the resulting binaries against the Samsung vendor and
HyperOS 17.

Checks for this update:

- Official NDK/SDK downloads checked against the published SHA-1 values and the SHA-256
  values pinned in the catalog; sources obtained at the declared commits.
- NDK r25c and AIDL 33.0.2 installed locally; a C++ example compiled into an ELF32/ARM
  library and a test C++ parcelable generated with AIDL33.
- Bash syntax, the catalog test and `tests/test_audio_dependencies.sh` passed. The tests
  cover transitive absence, generated aliases, sources in other `.bp` files, missing count,
  SDK 33/37 separation and rejection of a corrupted NDK before extracting or running it.
- The real diagnosis finds only `libjsoncpp-dev` missing on the host; it is cataloged for apt
  installation. No apt package was installed in this delivery.

Evidence in `out/analysis/audio-lineage/dependencias/`. No HAL build, image, firmware
package, installation on the device or flash was done.

## Later decision: prioritize our own build — 16/11/2026

The user preferred to obtain the source base to build, instead of installing old binaries.
Twelve partial repositories were prepared, with pinned commits, in
`out/tools/audio-lineage/base-lineage-20.0/` (34 MiB in the initial preparation). The
originals and their licenses remain intact. The earlier material in
out/analysis/audio-lineage/fontes is still preserved.

The new `scripts/audio_sources.sh` uses only Bash and Git, without repo, Python or venv.
URLs, commits and folder selection live exclusively in the catalog scripts/dependencies.sh.
There is no full clone of the work trees: partial, shallow Git, with selection of the
relevant folders and root files, including the license declarations. Git metadata allows
checking the commit and detecting changes; a diverging destination is preserved and causes
an error.

```bash
bash scripts/audio_sources.sh plan
bash scripts/audio_sources.sh prepare
bash scripts/audio_sources.sh check
```

It honors HYOS_OUT_DIR and HYOS_TOOLS_DIR. It is not a new automatic stage of build.sh and
does not add binaries to the port. The existing deps stage already installs the six tools
needed for the preparation; it does not install a complete Android platform.

| Path in the base | Selected content |
|---|---|
| hardware/interfaces | audio core/common/effect, HIDL6 and shared implementation |
| frameworks/av | audio foundation, conversions, effects, media libraries and utilities |
| frameworks/native | Binder and selected support libraries |
| system/libhidl | HIDL transport, base and memory |
| system/libfmq | message queue headers |
| system/core | cutils, utils, VNDK support and processgroup |
| system/media | audio types, audio_utils, audio_route and alsa_utils |
| hardware/libhardware | legacy audio headers and modules |
| system/logging | liblog |
| system/libbase | sources and headers of the base library |
| system/memory/libmemunreachable | diagnostic library required by the implementation |
| system/tools/hidl | sources of the HIDL generator and utilities |

Implementation reference: LineageOS 20/Android 13. AOSP complements pinned at the revision of
tag android-13.0.0_r75. This does not change the Android of the donor ROM. The confirmed
Android.bp targets are android.hardware.audio@6.0-impl,
android.hardware.audio.effect@6.0-impl and android.hardware.audio.service. The ARM32
variants will have to be selected for the legacy Samsung access.

**This is a selected source base, not yet a complete Android tree or a standalone build.**
Still missing: preparing/validating the build system, the product with ARM32 support,
toolchain and additional transitive dependencies, including AIDL/HIDL generation. There is
no supported command yet to generate these libraries in HyOS990. The NDK alone does not
replace these dependencies. Neither repo nor an Android build that invokes Python was run;
the project's environment restriction remains in force. The choice of a build environment
without Python remains pending; it is not a capability implemented by the preparer.

Real checks: download of the 12 commits, check of origin/HEAD/clean tree and selected
folders, second check run, Bash syntax and the dependency catalog test. Logs in
out/analysis/audio-lineage. No build, image, installation, reboot or flash.

Before that decision, the public Exynoobs ZIP lineage-19.1-20220323-UNOFFICIAL-y2s.zip was
obtained in out/downloads/lineage/y2s; published SHA-256 checked:
664eef33297ef2d83c9b91dab450dbff8ec692a7723dc8f31683ebb76a65609a.
Origin reference: <https://github.com/Exynoobs/OTA/releases/tag/y2s-20220323>.
Only the vendor image was rebuilt, via transfer.list/Brotli/Bash/debugfs, without mounting
or root. Service, 6.0 implementations and audio helper modules extracted in
out/tools/audio-lineage/lineage-19.1-20220323. The binary import was stopped when the user
prioritized sources: it is not a complete dependency set nor a candidate ready for
installation. Nothing was copied to the port.

## Material brought in on 16/11/2026

Selected sources in `out/analysis/audio-lineage/fontes/`, without cloning whole projects and
without modifying third-party files:

- `interfaces/`: 6.0 interfaces and shared implementation of audio, effects and service from
  LineageOS/AOSP, commit `91fa300c9e17925cd9e6a422f2590eb475d695a0` of
  <https://github.com/LineageOS/android_hardware_interfaces/tree/lineage-20.0/audio>.
- `exynos990/`: audio configuration, manifest, blob list, extraction script and parameter
  shim from Exynoobs, commit `623671c531182657b30d45498c20944777d36a5e` of
  <https://github.com/Exynoobs/android_device_samsung_exynos990-common/tree/lineage-20>.

The original AOSP/LineageOS headers, Apache-2.0, are preserved. The Exynos adaptation is a
community effort; it does not represent official LineageOS support for the device.
`out/analysis/audio-lineage/SHA256SUMS` records the files obtained. `tree.json`,
`commit.json` and `arquivos.txt` record the selection of the implementation. The references
accompany the sources; no Samsung blob was downloaded in this step.

## What it can solve

The Exynoobs tree selects `android.hardware.audio@6.0-impl:32` and
`android.hardware.audio.effect@6.0-impl:32`. The manifest declares DevicesFactory and
EffectsFactory 6.0. This interface matches one of the versions the HyperOS framework looks
for, unlike the current 5.0 registered by the vendor. This makes the implementation a
candidate to solve the version selection; it does not prove that audio works nor that the
whole boot failure is solved.

The implementation opens legacy modules through libhardware. Physical access stays in the
Samsung blobs. The Exynoobs shim adapts `g_sco_samplerate` from `bt_wbs`; the original script
adds the dependency and replaces the symbol in the audio blob. Do not apply this patch
blindly to the current blob: names and content differ between Samsung versions. The original
uses `audio.primary.exynos990.so`, while our extraction contains the components
`audio.primary.default.so` and `audio.sec_primary`.

## State and next steps

**Source import finished; build and activation in the port pending.** These are not ready
libraries. The existing kernel/Clang build does not replace the Android Soong environment
with HIDL generation and platform dependencies. Neither the port manifest nor the HAL 5.0 in
use was changed.

To finish the integration, it is necessary to:

1. Prepare a compatible Android environment that generates ARM32; build the service, 6.0
   implementations, interfaces and utilities required by the Android.bp files. The service
   at this revision also depends on `libbinder_ndk`, unlike the Samsung service currently
   installed.
2. Audit DT_NEEDED, symbols and VNDK of the produced libraries against the real Samsung
   vendor. The build dependencies have not yet been cataloged nor installed by `deps`; there
   is no supported build command for these sources in HyOS990 in this delivery.
3. Adapt the opening of the physical module and configurations to the current Samsung blob;
   keep the effects path and needed Samsung extensions.
4. Create a port module that installs the validated set, replaces the 5.0 declarations with
   6.0 and avoids duplicated services/instances. Only then test registration, device opening
   and audioserver stability on the device.

Do not copy only interfaces, rename 5.0 impls or change only the manifest number. No build,
image, package or flash was done.
