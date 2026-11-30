# Boot timer in the kernel

The project's own patch `0009-temporizador-de-boot-60-segundos.patch` starts a kernel task in
`kernel_init_freeable`, right after `workqueue_init`, before the driver initcalls and before the
userspace `/init` runs. The countdown uses the monotonic time since the kernel started
(`ktime_get_boottime_seconds`); it does not start at the boot animation, at early-init or when
DATA is mounted.

The incremental patch `0011-temporizador-de-boot-5-minutos.patch` raises the default deadline
to **300 seconds**, after a first boot was interrupted in the middle of `dex2oat` by the
previous limit. `0013-falhas-para-fastboot.patch` (19/11/2026) changes the target to
**fastboot**; `0023-failures-to-recovery.patch` (26/11/2026, also `0011` in the LineageOS kernel)
changes it back to **recovery**. If there is no success confirmation, the task calls
`kernel_restart("recovery")` (`"bootloader"` from 19/11 to 26/11/2026). That goes through the log copy
request, with a maximum wait of 3 seconds in the caller, then through device shutdown and
reboot. So 300 seconds is the deadline to request recovery, not an absolute limit for the
screen to change. It does not format DATA/CACHE or flash anything.

## Confirmation and installation

The `system/Boot timer` module installs a rule in `/system/etc/init/hyos-boot-watchdog.rc`:

```text
on property:sys.boot_completed=1
    write /proc/hyos_boot_watchdog 1
```

The rule only cancels the timer. Starting the countdown and deciding to reboot belong to the
kernel and do not depend on this rule running. The proc interface requires root and
CAP_SYS_BOOT, accepts a true confirmation and does not allow re-arming after success. An atomic
state swap settles the race between confirmation and expiry. A confirmation after expiry
returns ETIMEDOUT.

The module adds a specific genfscon for `/hyos_boot_watchdog` using `proc_panic`, a type that
already exists and that init can write in the port policy, without allowing generic writes to
proc. The genfscon is idempotent; a conflict is an error.

**The system image containing the confirmation module must also be installed. Only swapping
the kernel on a ROM without this rule makes the timer reboot into recovery after 300 seconds,
even if Android has booted.**

To generate the updated set, without flashing:

```bash
./build.sh y2slte --from kernel
```

Building only the kernel/ZIP is still available, but it does not install the rule in the system
partition. In this delivery the module was applied to the LTE port; no new image, ZIP or device
installation was made.

## Control and limits

The kernel command line argument `hyos.boot_timeout=0` disables the feature. Values from 1 to
3600 set the deadline in seconds; an invalid value keeps the default. It is not a build.sh CLI
option. The compiled default is 300.

The timer is not armed if the command line identifies `bootmode=2`, `androidboot.mode=recovery`,
`charger`, `charger-only`, `download` or `androidboot.fastbootd=true`. The comparison requires
the whole token so that values like bootmode=20 are not confused. If it cannot create the proc
interface or the thread, it logs an error and does not arm. The TWRP kernel does not receive
this patch automatically.

When accessible, `cat /proc/hyos_boot_watchdog` shows the deadline, the time since the kernel
started and the state: 0 waiting, 1 confirmed, 2 expired. The printk log records arming,
confirmation and expiry. The kernel must keep scheduling tasks for the timer to run. A full CPU
hang, permanently disabled IRQs or a blocked reboot path can prevent the recovery. It does not
replace a hardware watchdog. A very early hang can happen before the Exynos reset handler is
installed; in that case `kernel_restart` does not guarantee the recovery reason reaches the
bootloader.

The timer does not check whether frames reached the screen; the confirmation used is
`sys.boot_completed`. If Android finishes booting but has a black screen, the timer is cancelled
anyway. If a legitimate first boot takes more than five minutes, the chosen deadline also
interrupts that boot.

## Validation

The device test on 16/11/2026 confirmed the real path: the boot animation started at about
18.93 seconds, but `sys.boot_completed` never reached 1. At 60.46 seconds the kernel logged the
expiry and rebooted explicitly with the `recovery` command. So in that boot the return was not
caused by RescueParty, `sys.powerctl` or an init fatal failure. Reaching the boot animation does
not cancel the timer; only the confirmation documented above does. The evidence is in
`out/diagnostics/bootanimation-20261116.lOjcqE`.

`tests/test_boot_timer.sh` compiles the real C functions for the deadline, modes, confirmation
and thread with a simulated clock/reboot. It covers the 299/300 second boundary, the recovery
target, early/late/repeated confirmation, privilege, invalid/disabling parameters and token
exclusions. It also checks the RC and the idempotent policy update on both targets. It does not
wait five minutes or reboot devices. The real race between CPUs and the effective permissions
after the policy loads still depend on device testing.

The incremental patch was applied to the prepared ExtremeKRNL tree and the real C test passed
with the 300 deadline. The RC confirmation stays exclusively on `sys.boot_completed=1`. No full
kernel build, package or device test of the new deadline in this delivery.
