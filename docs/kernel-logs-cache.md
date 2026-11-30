# Kernel logs on the CACHE and DATA partitions

Our own patches 0003–0008 in `patches/kernel/extremekrnl/hyos990/`
implement the collection directly in ExtremeKRNL, under GPL-2.0, preserving the
Samsung, Linux and ExtremeXT credits. It does not use an Android service, a collection script
or an init trigger. CACHE does not depend on DATA. Requires `CONFIG_SEC_DEBUG_LAST_KMSG`.

A dedicated kernel task tries to save every second until the first copy,
then every 30 seconds, until the boot timer receives the
`sys.boot_completed` confirmation. Since patch `0014` (20/11/2026), from then on copies are only
made on demand (reboot or shutdown): the periodic 2 MiB printk copy with
`logbuf_lock` caused Bluetooth audio dropouts every 30 s. It follows the root and namespaces of PID 1 and
temporarily uses its credentials, keeping the SELinux checks. Before
normal reboots/shutdowns, the caller requests a copy from the task and waits
at most 3 seconds; it does no I/O itself nor waits for the collector mutex.
The partition is located by the GPT label CACHE, without hardcoding a block number,
and mounted by the kernel as ext4 at `/dev/.hyos990-cache-root` when needed.

The module `system/Persistent logs on cache` only replaces the `/cache` link to
`/data/cache` with a real directory in the system-as-root image. It does not delete the link
target nor install RC commands; this module is not a requirement of the current collector.
Collection depends on having an accessible root,
a writable ext4 CACHE and normal kernel execution; it does not depend on Android
finishing boot. A failure before those requirements may produce no copy.

The files go to `/cache/hyos990-logs/slot-0` through `slot-3`, one slot per
boot that manages to save. Periodic collections update the same slot.
`next-slot` indicates the next slot and `snapshot.txt` records reason, time and
slot, plus counters of missing and failed sources. The kernel syncs
files and directories, including the parent of hyos990-logs. Collected sources:

- `dmesg-current.txt`, directly from the printk buffer, up to 2 MiB;
- `/proc/last_kmsg`, `first_kmsg`, `sec_log`, `reset_reason` and `cmdline`, up to
  2 MiB per source;
- pstore: `console-ramoops`, `console-ramoops-0`, `dmesg-ramoops-0/1` and
  `pmsg-ramoops-0`, up to 64 KiB per source.

A missing source produces an empty file and a printk diagnostic. The proc sources
may describe the current or previous boot depending on the driver; they are not all
records of the same boot. The set of published files takes up to about
33 MiB per destination; temporaries and metadata may consume additional space.
Before each write, it checks space for the data plus a 4 MiB margin, without
reserving that space against other concurrent processes.

The 32 KiB ramoops reservation stays at the same address, split into 16 KiB for
crash records, 8 KiB for continuous console and 8 KiB for pmsg. The old TWRP
uses another layout and may not interpret this data in RAM. The ext4 copies
are independent of that interpretation.

There is no VFS write in the context of panic, watchdog or emergency_restart: those
paths do not allow operations that may sleep. In those cases what remains is the last
periodic copy, if completed, and the ramoops in RAM. A storage hang,
abrupt reset during the write, mount namespace change or SELinux
denials may prevent the copy. Writing is best effort and requires a real
test on the device; compiling the objects does not prove physical persistence.

Entering Download mode may lose the records in RAM. Flashing a CACHE image,
including the CSC one used to open recovery, replaces the partition and also deletes
these copies. With CACHE mounted in recovery, the collection is:

```bash
adb pull /cache/hyos990-logs out/logs/cache-kernel
```

To include the kernel and the mount directory in new images:

```bash
./build.sh y2slte --from kernel
# or ./build.sh y2s --from kernel
```

In this delivery only the three changed C objects were compiled with the original
clang r450784d, and the module was applied to the LTE port. No full kernel,
boot/AP was generated and no flash was performed. Physical writing has not been tested yet.

## Additional copy at the DATA root

Patch 0004 also writes to `/data/hyos990-logs/slot-0` through `slot-3`, through the
same kernel code, with an independent counter. CACHE and DATA are attempted
independently. DATA is only used when `/data` is the root of an
ext4 or F2FS mount; the kernel does not mount, format or unlock DATA to collect.
The folder sits directly in `/data`, outside `/sdcard`. Permissions and limits
are the same as CACHE (up to approximately 33 MiB more).

If boot fails before DATA is mounted, only CACHE can receive a copy.
Encryption, SELinux permissions and storage failures may still prevent
writing. Format Data deletes this copy. In recovery, with DATA accessible:

```bash
adb pull /data/hyos990-logs out/logs/data-kernel
```

## Fix for mounting independently of the ROM

In the check of 15/11/2026, the Image read from the installed boot had a SHA-256
identical to the generated one and contained the collector identifiers. However, the EROFS
metadata of the installed system partition showed `/cache` as a symlink (11 bytes).
The previous code rejected that path and depended on rebuilding system with
the port module. That dependency went against the goal of autonomy.

Patch 0006 mounts CACHE by the kernel itself at `/dev/.hyos990-cache-root`,
creating the directory in the device tmpfs, without following or changing the ROM's
`/cache`. The data lives in the same `hyos990-logs` folder of the CACHE partition and is
seen as `/cache/hyos990-logs` when recovery mounts that partition.
The module that prepares a real `/cache` remains compatible, but is no longer a requirement
of the collector. DATA still requires being mounted beforehand; that did not change.

Local evidence in `out/analysis/cachelogs/boot-instalado*` and
`system-metadados-instalado.img` (only the first 8 MiB, to inspect the
metadata). The identified mount error explains a concrete block, but
does not prove it was the only boot failure. Without a collector log from that boot, there
is no confirmation of the DATA failure point. No flash or reboot in this analysis.

## Second check and tracking of mounts

In the collection `out/logs/verificacao-cache-data-20261115.2GxUMI`, CACHE and DATA
were mounted in recovery, without the collector folders; pstore empty. The Image
read from boot matches the local one (SHA-256
`56b75839231144c5004e1efaf65dfac4ec91c6468419a261f341ae6e350b2c39`)
and contains the private path of patch 0006. last_kmsg/sec_log record the
DINFOM/RAMBASE cleanup by the bootloader and the TWRP kernel, with no collector error preserved.
It was not possible to establish the exact cause of the missing copies.

Patch 0007 fixes two limits identified in the review: the thread now
also tracks the mount namespace of PID 1, with references protected
by task_lock, in addition to its private root. This allows seeing mounts when
init switches namespaces. Before, tracking only the root did not guarantee that
visibility. Until the first completed copy, it retries every second, avoiding
waiting 30 seconds if /dev or the partition were not yet accessible.
After the first copy, it returns to the 30-second interval. printk messages
include thread start, destination and error code, with rate limiting.

These fixes were verified by compiling the C object, not by running
in the device kernel. They do not prove which condition failed in that boot. No
flash/reboot in this check; a new kernel must be generated and tested. The
limits of SELinux, storage, panic and buffer loss through Download remain.

## Full flow audit

Patch 0008 adds copying in the thread with temporary PID 1 credentials,
pstore mounted by the kernel at `/dev/.hyos990-pstore`, reboot requests with
a maximum wait of 3 seconds, publication through temporary/fsync/rename, checking
of directories and temporaries, a space margin and detection of partial failures.
Details, evidence and limits in [kernel-logs-audit.md](kernel-logs-audit.md).
Publication is atomic per file, not per slot. If a disk operation
hangs in the collector, the reboot wait times out and proceeds; the collection on
DATA may not be reached because the attempts are sequential.

## Persistence confirmed and fix for repeated copies

On 15/11/2026 the user confirmed files on CACHE, but not on DATA. ADB
collection in `out/logs/cache-confirmada-20261115.Ssh6Ap`: slot-0 with current dmesg and
proc sources, periodic snapshot with missing=5/failures=0 (five empty pstore
sources). That summary only describes the sources of that destination, not DATA success.

The last_kmsg preserved in recovery brought the subsequent attempts:
CACHE/pstore EACCES (-13), DATA ENODEV (-19), at 33 s and at the reboot at 60 s.
The timer recorded expiry at 60.425 s and the recovery destination. The first
CACHE copy is physically confirmed, but the later update failed.

An error was found in the collector itself: hyos_cache_mkdir also required root:0700
on the private mount point already covered by the mount. At that moment it sees the mode of the root
of the ext4/pstore, which need not be 0700. Patch 0010 first checks the mounted
filesystem and only requires private mode when it still needs to mount.
It preserves the device/magic check and that of the root:0700 log directories.
This removes one concrete cause of EACCES; it does not eliminate any other denials.

DATA returns ENODEV from the validation of the ext4/F2FS mount root directory.
Being mounted in recovery does not prove it was mounted in the collector's context during
Android. DATA was not force-mounted/unlocked nor was fstab changed in this
check. This destination remains pending; the real collection allows investigating
the mount phases without attributing the absence to an undemonstrated write error.

New test tests/test_cache_mount_reuse.sh compiles real C functions with simulated
mounts: it reuses CACHE/pstore without going through the private mkdir again,
rejects the wrong device/filesystem and creates a missing mount. Collector object
compiled with the original clang. No new Image/ZIP generated, no flash or reboot.
