# Raw2Yuv: developing the Samsung RAW for the MIVI RAW plugins

The rodin ArcSoft RAW plugins (RAW HDR, super night, RAW SR; `docs/micam-raw-plugins.md`) read RAW
and write RAW. On rodin, the MediaTek ISP develops the result into YUV through the `hwproc`
`Raw2Yuv*` graph nodes. The Exynos 990 has no such reprocess path through the Samsung HAL, so this
step is ours. The owner decided on 08/12/2026: the Mali GPU first, the Exynos ISP once the GPU
path is stable. The code sits behind one interface so the backend can change without touching the
plugin chain.

State (08/12/2026): the development core is built, tested on the host and run on the phone (GPU
and CPU). It is not yet in the `hwproc` plugin, the graphs or the adapter's capture sessions.

## Code

`modules/exynos990/micam_adapter/plugins/hwproc/`:

| File | Content |
| --- | --- |
| `raw2yuv.h` | The interface: `RawImage`, `YuvImage` (NV21 or NV12), `Params`, `Raw2Yuv::develop`, `createCpu`, `createOpenCl` |
| `raw2yuv_cpu.cpp` | The CPU reference (threads), and the default sRGB curve |
| `raw2yuv_cl.cpp` | The OpenCL backend: the same math in two kernels, the vendor `libOpenCL.so` loaded at run time |

The OpenCL headers are the Khronos OpenCL-Headers (Apache-2.0, tag v2026.05.29), pinned in
`scripts/dependencies.sh` (`HYOS_CAMERA_SOURCE_PROJECTS`). `scripts/camera_build.sh` fetches them
into `out/tools/camera-hyos/src/opencl/headers`. There is no link input: the Mali driver
(`/vendor/lib64/libOpenCL.so` → `egl/libGLES_mali.so`) is opened with `dlopen`, so the plugin still
loads where there is no GPU driver.

## The development

Every backend runs the same steps, per frame:

1. Black and white level: `(raw - black[c]) / (white - black[c])`. The Samsung RAW16 is 10 bits
   with the black already subtracted (black 0, white 1023).
2. Lens shading: our measured 17×13 map (`android.statistics.lensShadingMap`, bilinear per
   channel). The adapter puts the map of the lens that took the frame into the result.
3. White balance: `android.colorCorrection.gains` of the frame, then a clip at 1, so a saturated
   highlight stays neutral.
4. Demosaic: Malvar, He and Cutler, "High-quality linear interpolation for demosaicing of
   Bayer-patterned color images" (ICASSP 2004). These are the published 5×5 filters. Edges are
   mirrored, keeping the colour filter parity.
5. Colour: `android.colorCorrection.transform` of the frame (3×3, row-major).
6. Tone: a curve sampled uniformly over linear [0, 1]. The default is the sRGB curve.
7. YUV: full-range BT.601 (JFIF), luma per pixel, the mean chroma of each 2×2 block, NV21 or NV12.

The per-channel arrays follow the Android order [R, Geven, Godd, B]. `channelOf(cfa, x, y)` maps a
position to it for the four colour filter arrangements.

The Samsung frame result carries everything per frame. A dump on 08/12/2026 at ISO 500 under warm
light gave:

- gains R 1.909, G 1, G 1, B 2.10;
- transform rows 1.969 −0.867 −0.090 / −0.332 1.621 −0.281 / 0.090 −0.910 1.824;
- neutral point 0.523 1 0.476.

The characteristics add the D65/A colour transforms and forward matrices (illuminants 21 and 17).
The result's tonemap curve is identity (0 0 1 1), so the ISP's tone is not published.

## Tests

- **Host** (`tests/raw2yuv_test.cpp`, run by `scripts/micam_adapter_build.sh`). A synthetic linear
  scene (grey ramp, colour gradient, patches with sharp edges, a blown highlight) goes backwards
  through a camera: lens fall-off, white balance gains, Bayer mosaic, 10-bit quantization. It is
  then developed again. Results:
  - luma 56.4 dB and chroma 60.8 dB PSNR against the scene;
  - the grey ramp stays within 1 of neutral chroma;
  - the highlight is Y 255 at neutral chroma;
  - a flat field spreads 1 level with the map, 39 without;
  - all four CFA patterns reach the same PSNR;
  - NV12 is NV21 with the chroma swapped.
- **Device** (`tests/raw2yuv_tool.cpp`, `hyos_raw2yuv`, test kit only). It runs
  `hyos_raw2yuv RAW16 PARAMS OUT [RUNS]` and develops the frame on the GPU and the CPU. It compares
  the two, times them and writes `OUT.nv21` and `OUT-cpu.nv21`. PARAMS is a text file with the keys
  `size`, `cfa`, `white`, `black`, `gains`, `ccm`, `lsc GW GH ...` and `tone N ...`. It runs from
  `/vendor/bin/hw` in the kit's vendor overlay, so the vendor `libOpenCL.so` is visible.
- **Host comparison** (`tests/raw2yuv_compare.cpp`, built by the build script). It compares a
  developed frame with the Samsung ISP's YUV of the same moment and prints:
  - the means;
  - the framing (best luma correlation over scale and shift);
  - an 8×6 grid of Y/Cb/Cr differences;
  - luma percentiles;
  - a 64-point tone curve that maps our luma histogram onto the ISP's;
  - `ours.bmp` and `isp.bmp`.
- The capture: the session probe with `--raw 1 --yuv 1 --yuvsize 4032x3024 --rawcount 1` and a
  YUV preview stream (`--preview 0 --size 1440x1080`) on the same request. `--results N` dumps the
  colour data of the frame results. The probe now also prints rational entries and the colour
  characteristics.

## On the phone (08/12/2026, wide camera, 4032×3024)

| | Time |
| --- | --- |
| OpenCL set-up (kernel build, once) | 286 ms |
| GPU, first frame | 91 ms |
| GPU, warm | 34–37 ms (upload and read-back of the whole frame included) |
| CPU, 8 threads | 281–286 ms |

- The device is `Mali-G77 r0p1`. GPU and CPU outputs differ by at most 1 level in luma and chroma.
- Against the Samsung ISP's YUV of the same frame:
  - **Framing:** the same (luma correlation 0.957 at scale 1.00, no shift).
  - **Colour, with the sRGB curve:** close. The mean tile difference is 0.7 (Cb) and 1.1 (Cr),
    so the white balance and colour matrix are applied right.
  - **Luma, with the sRGB curve:** ours has less contrast. Percentiles 5/25/50/75/95 were
    49/80/100/121/208 against the ISP's 33/73/110/148/202.
  - **With the fitted tone curve:** the global luma matches (37/76/109/147/202). What is left is
    radial: the centre up to 12 below the ISP, the corners up to 18 above. Either the ISP keeps
    part of the lens fall-off or it adds local tone. The chroma drifts a little (Cr +2 to +5),
    because a per-channel curve raises saturation.

## Next steps

1. **Tuning, owner's choice:**
   - a default tone curve fitted over several scenes (one scene is not enough);
   - whether to keep part of the fall-off like the ISP;
   - applying the tone on luminance instead of per channel, to keep saturation;
   - denoising before the demosaic for high ISO.
2. **Done 09/12/2026, the `hwproc` plugin:** our `com.xiaomi.plugin.hwproc` develops a RAW16
   input in its `Raw2Yuv*` nodes (GPU, CPU fallback) from the frame metadata, and copies it in the
   `Raw2Raw*` nodes (`plugins/hwproc/plugin.cpp`).
3. **Zero copy:** import the DMA-BUF of the input and output buffers
   (`cl_arm_import_memory_dma_buf`) instead of copying the whole frame in and out.
4. **Done 09/12/2026 for the super night, the capture path:** `scripts/micam_graphs.pl --raw`
   keeps the RAW plugin and `Raw2Yuv*` nodes in the named pipelines; `scripts/micam_stack.sh`
   keeps RAW16 in the modes of `raw_signatures` and grafts the RAW chain into the photo graph.
   Tested in the kit: the photo mode's auto super night saves a JPEG developed here
   (`docs/micam-raw-plugins.md`, "Auto super night in the photo mode"). RAW HDR and SR next.
5. Later, the Exynos ISP backend behind the same interface.
