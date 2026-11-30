# Audit of the kernel log collector — 15/11/2026

The review found additional flaws in the implementation, besides the `/cache` link and the
mount visibility already fixed. They were fixed by our own patch
`0008-auditoria-io-e-reboot-dos-logs.patch`, applied after 0003–0007. This does not
establish which of them occurred in the previous tests: the buffers collected in recovery
did not preserve the collector diagnosis from that boot.

## Flaws demonstrable in the previous code

| Problem | Consequence | Fix |
|---|---|---|
| Collector I/O and mutex in the reboot caller itself | Unbounded wait for storage or a concurrent collection | Request to the kernel task, maximum wait of 3 seconds; caller without I/O |
| Use of the kthread's initial credentials after the policy is loaded | Does not guarantee mount/create permissions; the kernel also goes through the LSMs | Reference to the PID 1 credentials, override/revert only in the collector; policy and SELinux preserved |
| Reading `/sys/fs/pstore` without mounting that filesystem | ramoops files missing if init fails before that mount | Optional own mount at `/dev/.hyos990-pstore`; failure does not prevent printk/proc |
| Truncation of the copy before the new write finishes | Loss of the previous copy if the read or write fails | Read the source first; write a temporary file, fsync, rename in the same directory and fsync the parent |
| Two truncations/fsyncs per present source | Unnecessary I/O and a longer window without a copy | One temporary write per source |
| Success announced before checking the directory fsync | Positive message despite a persistence error | Errors propagated; syncs the slot, root and parent of the logs folder |
| Source errors overwritten by the final status | Manifest did not show a partial copy | Separate counters of absences and failures in the snapshot and printk |
| Loops trusted that the position advanced on every positive return | A source/driver with invalid behavior could hang the collector | Progress and limit checks; EIO return |
| Temporary file could be a special file/hardlink or have unexpected owner/mode | Blocking or improper truncation of a pre-existing file | O_NONBLOCK/O_NOFOLLOW, regular root:0600 file with one link, validation before truncating |
| Existing directories accepted without checking owner/mode | Did not guarantee the announced privacy | Requires root:0700 directories; rejects incompatible ones without changing their content |
| Failure to create the thread/fs_struct had insufficient diagnosis | Did not distinguish an unavailable collector from a missing source | Explicit start, error and unavailability messages on reboot |
| Writing without checking available space | Could consume the rest of CACHE/DATA | Requires space for the file plus a 4 MiB margin; without deleting third-party content |

The permissions reference is the local code `security/selinux/hooks.c`, the VFS hooks in
`fs/namespace.c`/`fs/namei.c` and the port policy in
`out/port/y2slte/fs/system/system/etc/selinux/plat_sepolicy.cil`. The explicit rules of the
kernel domain do not generically authorize the whole operation; this is a real limit of the
previous design, not proof of an AVC in the failed boot. SELinux was not disabled, no
security hook was removed and PID 1 was not modified. The borrowed credentials remain
subject to all normal checks.

## Current flow

The thread creates a private fs_struct and follows the root/namespaces of PID 1 with
protected references. For each collection, it temporarily uses its credentials, prepares
the optional pstore, tries CACHE and DATA in sequence and restores the credentials. Each
destination keeps four slots and its own counter.

On a normal reboot, the caller copies the reason into a bounded buffer, increments a request
number, wakes the thread and waits up to 3 seconds. Requests that arrive during a collection
stay pending; the thread acknowledges the number it read, and does not clear later requests.
The acknowledgment means the attempt finished; it does not guarantee success on disk. If the
collector is not available, it does not wait.

The 3-second limit only protects the reboot caller. It does not cancel a disk operation
stuck in the thread. A hang on CACHE can still prevent the DATA attempt in that run, since
there is a single collector. Failures that return normally on CACHE do not prevent trying
DATA.

Publishing by rename protects each file; it is not a transaction over all the files of the
slot. A reset can leave files from different moments, or an incomplete `.tmp`. The published
set takes about 33 MiB per destination; temporary files and metadata need more space. The
margin check does not reserve blocks against other writers. Formatting or deleting the cache
to make room is never done.

## Checks performed

- Build of the three affected objects with Android Clang r450784d:
  `sec_debug_last_kmsg.o`, `kernel/reboot.o` and `debug-snapshot-pstore.o`.
- `tests/test_kernel_cache_io.sh` extracts the C functions for writing, copying and the
  reboot request from the real tree and compiles them with GCC, replacing VFS/wait with
  controlled simulations. It checks partial I/O, read errors, absence, lack of progress,
  fsync, publication, lack of space, type/hardlink and a request without I/O in the caller,
  including the deadline and an unavailable collector.
- The test simulates rename/VFS/wait: it does not measure time in the kernel, and does not
  prove the VFS implementation of rename, mounting, SELinux or physical persistence.
- Test of the directory module for both targets, Bash syntax, diff without invalid
  whitespace and SHA-256 integrity of the series. The 0003–0008 series was also applied to a
  temporary copy of the previous base and compared to the tree.

The build records are in `out/analysis/cachelogs/verificar-auditoria.log`. There was no build
of the Image/full kernel, no ZIP generation, flash or reboot. The review still needs to be
validated on the device with the new kernel.

## Remaining limits

Failure before the thread starts, panic/watchdog/emergency_restart, a stuck disk, DATA not
mounted/unlocked, security denials, a read-only/corrupted/full partition and power loss can
prevent logs in files. Ramoops stays in RAM; the bootloader/Download mode can erase this
evidence. Flashing CACHE or formatting DATA erases the files of the respective partition.
The cadence is up to 30 seconds after the first copy, plus the I/O time; it is not
continuous real-time writing. pstore sources may represent the previous boot, while
dmesg-current comes from the printk of the running boot.

To validate:

```bash
./build.sh y2slte kernel
# Install the generated ZIP and test the boot; the builder does not flash.
# In recovery, with the partitions accessible:
adb pull /cache/hyos990-logs out/logs/cache-kernel
adb pull /data/hyos990-logs out/logs/data-kernel
```
