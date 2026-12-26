# Mali driver update (survey, 25/12/2026)

The Exynos 990 Mali-G77 (and the Exynos 9611 Mali-G72) run Samsung's last driver, from Android 13,
which declares **Vulkan 1.1**. The Android 15, 16 and 17 Vulkan profiles build on Vulkan 1.3, and on
HyperOS 4 the whole UI already renders with Vulkan (SurfaceFlinger `debug.renderengine.backend=skiavkthreaded`,
HWUI `ro.hwui.use_vulkan=true`), so every Vulkan fix reaches every frame. This page records what
was surveyed to update the driver. Nothing is in the port yet.

The Mali driver has two parts that must speak the same kernel interface version ("UK version"):

- the kernel driver (`mali_kbase`, GPL, published with each kernel source and by Arm);
- the user-space driver (`libGLES_mali.so`, with Vulkan through `vulkan.mali.so` and OpenCL; closed,
  taken from a donor vendor).

## Current state

| | S20+ (y2s/y2slte) | M21s (f41) |
|---|---|---|
| GPU | Mali-G77 MP11 (`Mali-G77 11 cores r0p1 0x9080`) | Mali-G72 MP3 |
| User space | `r38p1-01bet0`, `v1.r38p1-01bet0-mbs2v41` | r38p1 |
| Vulkan | 1.1.213 (feature 1.1.0, dEQP level 2020-03-01) | 1.1.213 |
| Kernel driver | `bv_r38p1`, UK 11.35 | `bv_r38p1` (`exynos9611-f41_defconfig`) |
| Gralloc | mapper 4.0 passthrough, allocator 4.0 + AIDL allocator V2, `/dev/ion` (no dma-buf heaps) | |

Every Exynos 990 kernel of the owner stops at `r38p1-01bet0` (HyOS990-kernel `lineage`, `master`,
`cip-merge`; SSM_990v2BYEXTREME, the kernel the ShiStockModForSomeLowDevices Actions build), and so do all
23 branches of android_kernel_samsung_universal9611 and HyOS990-kernel-9611. The 9611 trees moved the
M21s from the stock r32p1 (F415F firmware, Android 12) to the r38p1 of the Android 13 Exynos 9611
devices; that is the newest Samsung driver for both SoCs.

## Donor 1: Motorola Edge 40 (lyriq)

Dimensity 8020 (MT6893), Mali-G77 MC9: the same GPU. Android 15 `V1TLS35.73-60-3-8`, read from the
GitLab Android-Dumps dump (`motorola/lyriq`).

- User space `r49p1-03bet0`; kernel module `mali_kbase_mt6893_r49.ko`, `r49p1-03bet0 (UK version 11.46)`,
  built for 6.6.89 (android15 GKI). Declares `android.hardware.vulkan.version-1_3` and dEQP level 2024-03-01.
- The G77 (`tTRx`, `Mali-G77`) is in the user-space product list.
- It links MediaTek platform libraries, which an Exynos port would have to stub or shim:

  | Library | Symbols used | What |
  |---|---|---|
  | `libged` | 5 | frame and CPU hints (`ged_create`, `ged_fr_swd_mark_frame`, `ged_gpu_hint_cpu`...) |
  | `libgpud` | 219 | debug flags (`gpudIsEnabled`...) and per-call GL/Vulkan/EGL/CL hooks |
  | `libgpu_aux` | 10 | MediaTek AUX format conversion (`GpuAuxDoConversionIfNeedV2`...) |
  | `libgralloc_extra` | 3 | `gralloc_extra_query`, `gralloc_extra_perform`, `gralloc_extra_sf_set_status` |
  | `libladder`, `libgralloc_metadata`, `libgralloctypes_mtk` | 0 | only DT_NEEDED |

  Plus mapper 4.0, allocator V2, graphics.common V5, `libdmabufheap` and `libion`; MediaTek runs an
  `arm.mali.platform-service.mediatek` and reads `/vendor/etc/mali_platform.config`.
- Needs the r49p1 kernel driver (UK 11.35 to 11.46) with the Exynos 990 platform code
  (`drivers/gpu/arm/exynos`, kept apart from the kbase tree). Its kbase targets kernel 6.6, closer to
  the shared 6.18 kernel than r38p1. Risk: an MTK build may not know the Exynos private YUV formats
  (GPU composition of video and camera layers).

## Donor 2: Galaxy M35 5G (m35x)

Exynos 1380, Mali-G68 MP5 (Valhall, the G77's generation), Samsung gralloc. Recipe `blobs/m35x`
(`SOURCE=samsung`, SM-M356B XXV `M356BXXSBEZL1`, December 2026) on the `gpu-survey` branch (deleted after the survey); vendor scan
run 51874451489, file fetch run 51875423556 (`out/blobs/m35x`).

- The vendor is still Android 13 (`TP1A.220624.014`, SDK 33, VNDK 33) on the newest firmware.
- User space `r38p1-01eac0`: the S20+ release, a later build. It declares **Vulkan 1.3**
  (`android.hardware.vulkan.version` 4206592 = 1.3.0) and dEQP level 2022-03-01.
- The G77 (`tTRx`, `Mali-G77`) is in its product list.
- It links what the S20+ driver links (`libion_exynos`, `libgralloctypes`, `libhidlbase`...) plus
  mapper 4.0 and the gralloc 4 metadata decoders; its mapper uses `arm.graphics` `ArmMetadataType`.
- Same kernel driver release, so it may run on the current r38p1 kernel unchanged (to check: the UK
  minor of `01eac0`).

## Device test (25/12/2026)

`modules/exynos990/mali/tests/vkprobe.c` on this S20+ (owner's go-ahead), the installed driver first:
Vulkan 1.1.213, driver `v1.r38p1-01bet0-mbs2v41`, conformance 1.3.1.0, 87 device extensions (timeline
semaphore, buffer device address, descriptor indexing, inline uniform block, subgroup size control, ASTC HDR...;
no dynamic rendering, synchronization2 or maintenance4), GLES 3.2 with 105 extensions; buffer fill,
AHardwareBuffer clear and GLES clear all correct.

The M35 user space, bind-mounted for the probe only, is refused by its own check:

```
ERROR: The DDK (built for 0x90020000 r1p1 status range [0..15]) is not compatible with this Mali GPU device,
/dev/mali0 detected as 0x9080 r0p1 status 1.
```

Samsung builds the user-space driver for one GPU: the M35 check (found at `0x17b3ddc`) masks the GPU id
(`(id << 16) & 0xf00fffff`) and accepts only the models `0x9002`/`0x9004` (tBEx/lBEx, the G78 family the
G68 belongs to), then compares the revision. The S20+ driver accepts `0x9000` (tTRx, the G77) and
`0x9004`, with the revision read from a data structure. The `Mali-G77` string in every product list is
only a name table. After the run the installed files kept their hashes and no mount was left.

So no Samsung build can replace the S20+ driver: the Exynos 990 was Samsung's only Mali-G77, and its
newest build is the installed r38p1. The newer G77 drivers are MediaTek ones (Dimensity 1000 to 1300,
8020, 8050). The Edge 40 code holds a single GPU model immediate, `0x9000`, so it is built for the G77;
whether it accepts the S20+ revision (r0p1) can only be seen once an r49p1 kernel driver runs. That path
needs the r49p1 kbase with the Exynos 990 platform code and stubs for the MediaTek libraries; it fits
the 6.18 kernel work, since that kbase targets kernel 6.6.

**Decision (owner, 25/12/2026):** the driver update waits for the shared 6.18 kernel (At30c/HyAndSSM-Kernel).
Then: the r49p1 kbase with the Exynos 990 platform code, stubs for libged, libgpud, libgpu_aux and
libgralloc_extra, and the Edge 40 user space tested with `vkprobe --bind` first. Nothing is done on the
4.19 kernel.

The open source driver (Mesa Panfrost/PanVK) is not an option yet: PanVK had no Valhall v9 (G57/G77)
support in July 2025, and the upstream panfrost kernel driver only comes with the 6.18 kernel.
