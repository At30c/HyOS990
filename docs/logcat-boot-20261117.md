# First boot logcat over ADB — 17/11/2026

The file `out/logs/logcat-boot.txt` was captured by the user during boot.
The version used to close the `epoll_pwait2` diagnosis has 32,192,913 bytes,
227,849 lines and SHA-256
`ae71be16246449fad8454b54969d9797ab7917b29fa1ef83857ed6c3875a2f3f`; the previous
hash `e8d92c8895bf7fcc5b4a53d524295ecc9a4eaf8210e0f16bffc6a166e2909d9e`
corresponded to the 6.4 MiB capture. This validates on the device the temporary RC that
selects ADB-only USB; the previous composition with `conn_gadget` no longer prevented
the connection. The sections below preserve the history of the intermediate causes;
the cause of the current loop is closed in the last section.

## Main cause of the loop

zygote64 aborts during the preload of `android.media.CamcorderProfile`. The
sequence repeats in PIDs 8041, 8213, 8369 and 8505:

```text
MediaProfiles: Profiles xml path: /vendor/etc/media_profiles_vendor.xml
MediaProfiles: frameworks/av/media/libmedia/MediaProfiles.cpp:1743
CHECK((fp = fopen(xml, "r"))) failed.
```

The stack goes through `MediaProfiles::createInstanceFromXmlFile`,
`CamcorderProfile.native_init` and `ZygoteInit.preloadClasses`. The port contains the
property `media.settings.xml=/vendor/etc/media_profiles_vendor.xml`, but the
vendor only has `/vendor/etc/media_profiles_V1_0.xml`, identical by SHA-256 to the
file from the Samsung extraction. Therefore, the immediate cause is the mismatched
file name, not SELinux nor the timer. After four aborts zygote still
does not finish boot; at 60 seconds the timer reboots into recovery.

The fix was implemented in the module
`vendor/Samsung multimedia compatibility`: it creates the relative link
`media_profiles_vendor.xml -> media_profiles_V1_0.xml`, refuses to overwrite a
regular file and fixes a divergent link on reapplication. The isolated test and
the application to the real `y2slte` port passed. The next boot still needs to
confirm that zygote finishes the preload.

## Secondary blockers observed

- `vendor.media.omx` does not start because `libavservices_minijail.so` looks for the
  variant of `android::base::WriteStringToFd` that takes `borrowed_fd`, absent
  from the resolved `libbase`. It is an independent ABI/library incompatibility.
  Inspection confirmed that the service and the library are ARM32/API30 and expect
  `WriteStringToFd(const std::string&, borrowed_fd)`. The installed
  `vendor/lib/libbase.so` is the Android37 ARM32 one and only exports the
  `std::string_view` form. The VNDK30 ARM32 libbase, on the other hand, exports exactly the
  expected symbol.
- The origin of the conflict was traced to the audio installer: the `current` result
  was linked against the correct VNDK30 libbase, but the DT_NEEDED closure of the
  install step prefers a library that already exists in `vendor/lib` over the
  exact entries recorded in `LINK-INPUTS.sha256`. Thus a leftover Android37 libbase
  was preserved, recorded in the audio module's operations and started
  shadowing the VNDK for all ARM32 vendor blobs. Fixing only the OMX service
  does not solve the problem; the installer must publish the exact VNDK30 ABI or not
  copy VNDK libraries to the vendor root.
- The installer was fixed to give precedence to the exact entries of
  `LINK-INPUTS.sha256` by library name, before looking for a copy already
  existing in the vendor. Duplicate names with different origins are now
  rejected. The test deliberately injects the old Android 37 `libbase.so` and
  confirms that it is replaced by the VNDK 30 one, including by the symbol
  `WriteStringToFd(const std::string&, borrowed_fd)`. The fix was rebuilt
  and installed in the real port.
- The HIDL audio service tries the 6.0, 5.0 and 4.0 implementations and ends with
  `Could not register Audio Core API`. The log also records a `dlopen` failure of the
  5.0 implementation. This remains independent of the zygote abort.
- SurfaceFlinger and SystemUI produced frames; the graphics path got past the
  previous failures. The timer, not these services, performed the observed reboot.
- `crash_dump64` could not attach to zygote, but the logcat preserved the complete
  assertion and stack, making the tombstone unnecessary to close
  this immediate cause.

## Update: next blocker in `libmediautils.so`

The most recent capture confirms that zygote finished the preload and that
`boot_progress_system_run` was emitted. The Build ID of the installed service
(`aca5b690c632d6face1abf8a562bda3939d90f7e`) was the same as the local publication,
so the next abort was not a stale artifact. Now `audiohalservice` fails
with `Could not register Audio Core API` because the `dlopen` of
`android.hardware.audio@6.0-impl.so` does not find
`_ZNK7android7RefBase22incStrongRequireStrongEPKv`, required by
`/vendor/lib/libmediautils.so` and absent from the VNDK30 `libutils.so`.

The Samsung and HyperOS variants of `libmediautils.so` did not solve the problem:
Samsung's (`74ba0326…`) also requires that symbol, and HyperOS's (`9186b147…`)
still drags in `libbinder_ndk.so`. Replacing the global `libutils.so` was
discarded because HyperOS's requires `_ZNSt3__122__libcpp_verbose_abortEPKcz` and
Samsung's would change the ABI of all ARM32 blobs. Since the problematic symbol
only came from the `-m`/`dumpMemoryAddresses` diagnostics, the patch
`patches/audio/0003-remover-diagnostico-mediautils.patch` was created; linking no longer
includes `libmediautils.so`, and the VNDK30 `libbase.so` still provides the log
symbols used by the impls. The installation also removes the old leftover when the
hash still matches the previous manifest.

The fixed `vendor.img`, the recovery ZIP and the AP of 17/11 were generated. The
first AP creation stopped for lack of space; after removing only
abandoned `.work.*` temporaries, the repeated `package` completed and left no
temporaries. The previous packages were preserved. No flash was performed.
The HIDL audio registration error remains independent and may be the next
blocker after these two fixes.

## Current cause: `epoll_pwait2` missing from the kernel

The 32 MiB logcat records several boots. In all of them `system_server` and
`com.android.provision` reach `sys.boot_completed=1` and the cancellation of the
timer (`HyOS990 boot timer: boot confirmado, temporizador cancelado`) before
failing. This rules out the timer as the cause of the abort and confirms that the reboot did not
come from `sys.powerctl`, `watchdog` or `SCOPED_DEVICE_CONFIG_RESET` recorded in the
log.

The immediate failure is `ENOSYS` in `epoll_pwait2`:

```text
W Looper: Poll failed with an unexpected error: Function not implemented
F libc    : Fatal signal 6 (SIGABRT), code -1 (SI_QUEUE) in tid ... (RenderThread)
F libc    : Abort message: 'RenderThread Looper POLL_ERROR!'
```

The code path is closed by three points:

- `out/tools/erofs-utils/src/src/core/libutils/Looper.cpp:249-270` calls
  `epoll_wait(mEpollFd.get(), eventItems, EPOLL_MAX_EVENTS, timeoutMillis)` and
  returns `POLL_ERROR` when the syscall fails with an error other than `EINTR`.
- The HyperOS version of `RenderThread` uses `Looper::pollOnce(timespec)`, which calls
  `Looper::pollInnerNs`; the symbols
  `_ZN7android6Looper10pollOnceNsE8timespecPiS2_PPv` and
  `_ZN7android6Looper11pollInnerNsE8timespec` exist in the base's `libutils.so`.
- The disassembly of `pollInnerNs` shows `bl 0x21950 <epoll_pwait2@plt>` and the
  relocations of `libutils.so` contain `epoll_pwait2@LIBC_V`; `libhwui.so`
  imports the `pollOnceNs` symbol.

The kernel `4.19.325-cip119-st3-ExtremeKRNL-Nexus-v1+` had no `__NR_epoll_pwait2`
in `include/uapi/asm-generic/unistd.h` nor an entry in the AArch64/AArch32 tables;
that is why the syscall fell into `ENOSYS`. The `RenderThread` failure brings down the active
process and, when it hits `system_server`, the runtime aborts. Line
`104354` shows `system_server` as a caller of `libutils.so` in the same pattern.

The fix was made by our own patch
`patches/kernel/extremekrnl/hyos990/0012-epoll-pwait2.patch`. It registers
syscall 441, implements `SYSCALL_DEFINE6(epoll_pwait2, ...)` and the compat variant,
converts the `timespec` to milliseconds with validation and rounding up,
preserves the manual signal mask of the 4.19 kernel and reuses `do_epoll_pwait`.
`checksyscalls.sh` passed and the affected objects (`fs/eventpoll.o`,
`kernel/sys_ni.o`, `arch/arm64/kernel/sys.o` and `arch/arm64/kernel/sys32.o`) were
compiled with ExtremeKRNL's original Clang.

The patch was validated on a clean tree with `git apply --check --verbose`, passed
`git diff --check` and had the `hyos990/SHA256SUMS` manifest updated. The series was
reapplied by `scripts/extremekrnl.sh` and the final receipt is at
`out/kernel/state/49f6878a9985136c.patches`. The patch hash is
`62e989db0284c38b4ccc75d42f0d59a74bb7e686268297c46564035a386e9129`.

The mandatory routine `./build.sh y2slte --from base --to images --fast` completed
base, 19/19 modules, apps and six EROFS images in
`out/logs/build/20261117T151654Z.K1OdKo.log`. Then, `./build.sh y2slte kernel --fast`
completed the full build in
`out/logs/build/20261117T154804Z.IQKYRd.log`, after an incremental resume of the
attempt interrupted by a time limit. The `vmlinux` exports
`__arm64_sys_epoll_pwait2`, `__arm64_compat_sys_epoll_pwait2` and `do_epoll_pwait`.
The `Image` has SHA-256
`1014143373bb07c036aaca7364d08e4f568d7281d0309153c1e207b60197bcff` and the
`boot.img`, `d449d0ea26cd15d22a808a2645167abec63b61fa2ca4be9cc278ee370ddf0751`.
The ZIP `out/package/y2slte/HyOS990_kernel_y2slte_20261117.zip` has SHA-256
`f6d3e5dd5cfe65f6cced353726f477cf95b4a4d555fd6e79d9dd147dbc4842c8` and passed
`unzip -t`. Also passed: `bash -n build.sh scripts/*.sh tests/*.sh`,
`test_build`, `test_dependencies`, `test_port`, `test_audio_binder`,
`test_audio_install`, `test_graphics_install` and `test_kernel`. No ROM AP/ZIP
was rebuilt; there was no flash or reboot. The next boot still has to be validated on the device.
