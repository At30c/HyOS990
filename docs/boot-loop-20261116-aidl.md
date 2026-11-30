# Loop after the AIDL integration — capture from 16/11/2026

Logs obtained via ADB with the device already in recovery, without rebooting, mounting new
partitions or writing files to the device. Capture preserved in
`out/diagnostics/boot-20261116.UK5VVJ/`, with inventory, SHA256SUMS and summary.
cache/hyos990-logs, pstore, data/hyos990-logs, four tombstones with their protobufs and the
mqsas folder were copied. The recovery dmesg was saved separately.

## Evidence from the system boot

- `tombstones/tombstone_02`, lines 13–14: SurfaceFlinger/RenderEngine receives SIGABRT,
  `output buffer not gpu writeable`. The stack reaches
  SkiaRenderEngine::drawLayersInternal during primeShaderCache.
- In the same tombstone, lines 7267–7274 and 7328–7336: Gralloc logs
  `ion_open failed with Permission denied`; 1440x3200 and 384x384 allocations fail with -12,
  before the abort. The Exynos990GraphicsCompat backend is loaded.
- `cache-hyos990-logs/slot-0/dmesg-current.txt`: read AVC on `ion`, with tcontext
  `u:object_r:device:s0`, affects allocator, Composer, SurfaceFlinger, bootanimation and
  mediacodec. Strong indication of a wrong label on the ION node; do not treat the -12 error
  alone as proof of lack of RAM. Labeling and access must be fixed/checked before attributing
  the failure to the bridge's GPU metadata. Other property AVCs also exist, with no
  individual causality shown.
- `tombstone_00`, `01` and `03`: the ARM32 service android.hardware.audio.service receives
  SIGABRT: `Binder threadpool cannot be shrunk after starting`. The stack goes through
  libbinder ProcessState::setThreadPoolMaxThreadCount, libbinder_ndk
  ABinderProcess_setThreadPoolMaxThreadCount and the service main. It is a failure
  independent of the graphics allocation, not a missing library error.
- Persisted dmesg, line 9400: at 60.425 s,
  `HyOS990 boot timer: prazo de 60 segundos vencido; recovery`. This is the observed
  mechanism of return to recovery; do not confuse it with the initial failure.

The new Composer appears running in the AVCs, and the tombstone records the bridge's Gralloc
backend loaded. This does not prove working rendering. No Composer tombstone was identified
in this capture; the preserved graphics crash is SurfaceFlinger's.

## Limits and next steps

last_kmsg, sec_log and some ramoops files in cache are empty; the useful record is in
dmesg-current/first_kmsg and the tombstones. In data there is only a dmesg-current.txt.tmp,
preserved as partial. Pmsg/console include recovery messages and were not used to attribute
the failures to the system.

Next steps: check the file_contexts/ueventd rule that labels /dev/ion and the expected
types/permissions; check the initialization order of the audio service's Binder pool. No
patch, build or flash done in this capture.
