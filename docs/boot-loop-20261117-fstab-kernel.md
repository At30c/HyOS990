# Short reboot after the new kernel: old `fstab` in the ZIP

## Result

The short reboot observed on 17/11/2026 was not caused by the boot timer. The first stage of
`init` exited at 2.670 seconds because it could not mount `/product`; then the kernel
panicked because PID 1 terminated:

```text
init: Failed to mount /product: Invalid argument
init: Failed to mount required partitions early ...
Kernel panic - not syncing: Attempted to kill init task group! exitcode=0x00007f00
```

`system` was tried as ext4, F2FS and EROFS and mounted as EROFS. For `product`, `init` only
tried ext4. The dump of the first block of `product` shows the EROFS magic `e2 e1 f5 e0` at
offset `0x400`, so the image was not ext4 and the absence of the EROFS alternative in the
`fstab` directly explains the failure.

## Origin of the incompatibility

The `boot.img` read from the device partition has SHA-256:

```text
9b48cc8b7bda6f8482fbc4ea8a002c9f581794fda594a6aa1aa043af1546b125
```

The value is identical to the `boot.img` of
`out/package/y2slte/HyOS990_kernel_y2slte_20261117.zip`. That ZIP was created before the
current reapplication of the port and its ramdisk contains only ext4 entries for `product`,
`vendor` and `odm`; it still contains the old encryption options.

The current `out/port/y2slte/fs/vendor/etc/fstab.exynos990` already contains the EROFS
alternatives for `product`, `vendor`, `odm` and `system_ext`, as well as `mi_ext`. So there
is no need to recompile the kernel or rebuild the partition images: only the kernel package
has to be redone after the port patches:

```bash
./build.sh y2slte package --format kernel
```

Before flashing, the new ZIP must be checked by extracting its `boot.img` and verifying that
the ramdisk contains `product /product erofs`. The command above was not run in this
investigation, following the user's decision to do the generation locally.

## Evidence and limits

The evidence was preserved in `out/diagnostics/boot-loop-curto-20261117.ZYgxIY/`, including
`proc_last_kmsg`, pstore files, a remote inventory and a read-only read of the `boot`
partition. The `bootlog.txt` and `dmesg-current.txt.tmp` present in `/data` belong to the
previous 60-second test and were not used to attribute this failure.

There was no build, image generation, packaging, flashing or reboot in this investigation.
The diagnosis proves the cause of this reboot at 2.67 seconds, but does not predict the
result of the later boot stages once the `fstab` is fixed.
