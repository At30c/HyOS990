# Samsung kernel protections in HyOS990

Survey of 14/11/2026 on the S20+ tree (`exynos9830-y2sxxx_defconfig`,
firmware `G986BXXSNHYB1`), done for daily use of the HyperOS port and for
KernelSU-Next, which the user wants always enabled. The decisions are applied in
`configs/kernel/hyos990.config`.

## Sources

- Code of the tree itself (`fs/exec.c`, `security/selinux/hooks.c`,
  `security/samsung/defex_lsm/`, `arch/arm64/Kconfig`).
- Exynos 990 kernels with legacy KernelSU-Next: `narunc/exynos990-g981b-ksun-susfs`
  (S20 5G, `arch/arm64/configs/ksu.config`) and
  `enchantedglycerin/exynos990-KernelSU-Next-SuSFS` (tested on the G985F); both
  use the same fragment. `ExtremeXT/android_kernel_samsung_exynos990`
  (ExtremeKRNL) does not disable these options in its fragment, only KPROBES.

## Disabled

| Option | What it does | Why disable it |
|---|---|---|
| `UH`, `FASTUH_RKP`, `UH_RKP_FIMC_CHECK`, `UH_PDBT`, `UH_LKM_BLOCK` | Samsung hypervisor (uH) with RKP; kernel pages only modifiable by the hypervisor; module blocking | Prerequisite of KDP; KernelSU changes structures that RKP protects. Both repositories above disable it. |
| `KDP_CRED`, `KDP_NS`, `KDP_DMAP` | Credentials and mounts only created through the protected path; any divergence calls `panic("RKP CRED PROTECTION VIOLATION")` (`security_integrity_current()`) | Incompatible with KernelSU (it swaps credentials directly) and costs one hypervisor call per credential and per mount; Android 17 creates many mount namespaces (APEX, apps). |
| `SECURITY_DEFEX` | Kills root processes outside a list of 205 One UI paths (`defex_rules.c`, *safeplace*) and detects privilege escalation | HyperOS binaries are not on the list. With an unlocked bootloader DEFEX stays inactive (`boot_state_unlocked`), but that depends on the bootloader command line. |
| `FIVE`, `PROCA` | Knox attestation of Samsung-signed binaries (xattr `security.five`) | No consumers in HyperOS; only a cost on every execution. |
| `SECURITY_DSMS`, `HDM` | Telemetry for `dsmsd`; Knox hardware policies | No corresponding service in HyperOS. |
| `RKP_CFP`, `RKP_CFP_JOPP` | Control-flow integrity (only with Samsung's internal clang) | User decision: disabled, as in the surveyed kernels; the build compiler is the system clang. |
| `SEC_DEBUG_BAD_STACK_CAREFULLY` | Debug variant of stack overflow handling | Uses a never-defined symbol in `entry.S`; LLVM's integrated assembler rejects it. |
| `MPTCP` | Samsung MPTCP (Download Booster) | No user space in HyperOS; TCP functions restructured by CIP. |

## Kept

- **SELinux** with `SECURITY_SELINUX_DEVELOP=y` (allows permissive during the
  port). Always-enforcing mode (`CONFIG_ALWAYS_ENFORCE`) is only compiled when
  the `SEC_BUILD_OPTION_*` variables of Samsung's build are defined;
  `scripts/kernel.sh` removes them from the environment.
- **dm-verity**, `SEC_DEBUG` (reboot reason, logs), `SAMSUNG_PRODUCT_SHIP`.
- **SDP/DDAR/FSCRYPT_SDP** (Knox encryption): inert without Samsung's `vold`;
  kept as in the surveyed kernels.
- **KNOX_NCM**: Knox network monitoring, inert without the service.

## Notes

- The KDP check in `exec` (`invalid_drive`, "Illegal Execution" panic)
  is already disabled in Samsung's code (`#if 0`).
- Unlocking the bootloader permanently trips Knox (Samsung Pay/Wallet,
  Secure Folder). This is independent of these options.
