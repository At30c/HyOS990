# Exynos 990 NPU through the Samsung EDEN runtime

The HyperOS (rodin) camera plugins that use AI run MediaTek NPU programs (MDLA 5.3), which cannot
run on the Exynos 990 (`docs/camera-hyperos.md`, Plugins). The replacement plan is to take open
models (TFLite) and run them on the S20+'s own NPU, with the GPU for what the NPU cannot take.
This document records what the vendor offers for that, the API as reconstructed here, and the
probe that tests it.

## What the phone already has (checked 09/12/2026)

Nothing has to be imported: the NPU stack is complete in the LineageOS 24.0 y2s vendor and the
kernel.

- **Kernel:** `CONFIG_EXYNOS_NPU=y`, `CONFIG_VISION_CORE=y` and the NPU governors in both device
  configs (`out/kernel/build-lineage/<device>/.config`); the device node is `/dev/vertex10`
  (`u:object_r:npu_device:s0`, mode set in `init.exynos990.rc`). The loader kernel
  (`configs/kernel/lineage/loader.config`) leaves vision/NPU out, the real kernel has it.
- **Runtime:** Samsung EDEN 1.6.22/1.6.23, 29 libraries in `vendor/lib64` (`libeden_rt`,
  `libeden_ud_npu`/`_gpu`/`_cpu`/`_dsp`, `libeden_model`, `libeden_nn`, `libeden_nn_on_vendor`)
  and an **on-device NPU compiler** (`libnpu_compiler`, `libsait_npu_compiler`, `libnpuc_*`).
  `ro.vendor.eden.devices=CPU1_GPU1_NPU2` (two NPU cores).
- **Model format:** a `.tflite` flatbuffer. Through the C API (`OpenEdenModel`) the NPU only
  runs models that carry a precompiled NPU program (NCP) inside: Samsung's
  `vendor/firmware/NPU_NFD_P4.7.tflite` (the camera face detector loaded by `libvpl.so`) holds
  `NFDV3_p4.7_no_neg_sh_ir_ncp_object.bin`. A plain model is converted and sent to the GPU user
  driver instead (run of 09/12/2026, below). The on-device compiler libraries are linked only by
  the NNAPI service `eden-drv`, which is the route for plain models.
- **Services:** `vendor.samsung_slsi.hardware.eden_runtime@1.0-service` (HIDL) and the NNAPI HAL
  `android.hardware.neuralnetworks@1.3-service.eden-drv`. HyperOS ships the
  `com.android.neuralnetworks` APEX, so apps can reach the NPU through NNAPI as well.
- **SELinux:** `hal_camera_default` already has `npu_device` `ioctl read write map open` and
  `data_eden_file` search: the camera HAL process (where the MIVI plugins run) may use the
  in-process runtime without new rules.

## The C API

Samsung publishes no header. `modules/exynos990/npu/eden_api.h` declares it from the binaries:
function names and argument types from the C++ symbols of `libeden_nn.so` /
`libeden_nn_on_vendor.so` (`eden::nn::EdenNN::*` keep their signatures), structure layouts and
enum values from how `libvpl.so` fills them (`VPL_NnEngineEden::Init`/`Run`,
`VPL_NnEngineFactory`, `VPL_EdenRequestsHandler`, `edenNotify`).

- Two libraries with the same C exports: `libeden_nn.so` runs the runtime in the calling process
  (`libeden_rt` → `/dev/vertex10`; what libVPL uses), `libeden_nn_on_vendor.so` forwards to the
  `eden_runtime` HIDL service (`libeden_rt_stub_vendor.edensdk.samsung.so`, `libion_exynos`).
- Flow (libVPL): `InitializeTarget(4)` for NPU / `(2)` for GPU, else `Initialize()`;
  `OpenEdenModel(file, &id, options)`; `AllocateInputBuffers`/`AllocateOutputBuffers` (EDEN
  allocates; `EdenBuffer {addr, size}` per tensor); `ExecuteModel(request, &requestId,
  preference)` returns at once and the runtime calls `callback->notify(&callback->requestId,
  value)` when done (libVPL waits up to 10 s for `requestId` to leave -1); `FreeBuffers`,
  `CloseModel`, `Shutdown`.
- `EdenPreference {hw, mode, word8}`: hw 0 all, 1 NPU, 2 GPU, 3 CPU; mode 0 normal, 1 boost
  (libVPL's `edenHwType`/`edenBoostMode`); the third word is not known (0).
- `EdenModelFile`: format 1 with a path (libVPL opens `.tflite` files this way). `EdenModelOptions`
  is 160 bytes; libVPL sets words 16/20/24/28 to 5, 25000, -1, 1 (meanings not known) — the probe
  copies them.

## Probe: `modules/exynos990/npu/eden_probe.c`

Built with `bash scripts/npu_probe_build.sh` (NDK of the `camera` group, links libc/libdl only;
output `out/npu/eden_probe`). On the phone, push `eden_probe`, `eden_run.sh` and the models to
`/data/local/tmp/npu`, then as root:

```sh
sh /data/local/tmp/npu/eden_run.sh /data/local/tmp/npu/NPU_NFD_P4.7.tflite | cat        # known good
sh /data/local/tmp/npu/eden_run.sh /data/local/tmp/npu/mobilenet_v1_1.0_224_quant.tflite | cat
sh /data/local/tmp/npu/eden_run.sh --hw gpu /data/local/tmp/npu/selfie_segmenter.tflite | cat
```

`eden_run.sh` binds the probe over a vendor executable path in a private mount namespace (the
vendor linker section, as for the camera probes). Options: `--service` (HIDL path),
`--hw all|npu|gpu|cpu`, `--boost`, `--simple` (`OpenModel` with a preference instead of the
options), `--runs N`, `--input FILE`, `--as-hal` (drop to cameraserver and `hal_camera_default`
first; the model then has to be readable by that domain). It prints the open time (which
includes the compile), every buffer with its shape words, the run times and a checksum and byte
statistics of each output.

Test models in `out/npu/models` (not committed): the NFD model copied from the vendor,
`mobilenet_v1_1.0_224_quant.tflite` (TensorFlow hosted models, Apache-2.0, UINT8 quantized;
sha256 `ecc3a67c…7d20dd`) and the MediaPipe `selfie_segmenter.tflite` (float16, Apache-2.0;
sha256 `191ac952…26658b`), plus `mobilenetv2_int8.tflite` from the converter below (ONNX Model
Zoo `mobilenetv2-12.onnx`, Apache-2.0, sha256 `c0c3f76d…432ad5`; output sha256 `e4715b72…efa9e6`;
calibrated with random data, so only for the tool chain and timing, not for accuracy). The NFD
file has no `TFL3` identifier: the standard TFLite interpreter refuses it, EDEN takes it.

## Converter: `modules/exynos990/npu/convert/` (Python, outside the builder)

The owner opened an exception to the no-Python rule for this case only (09/12/2026, AGENTS rule
5): `build.sh`, `scripts/` and the tests stay Python-free and only use converted `.tflite` files.

- `setup.sh`: installs uv (pinned in `scripts/dependencies.sh`, `HYOS_NPU_UV_*`, SHA-256 of the
  release) and a Python 3.12 environment in `out/tools/npu-convert` from `requirements.lock`
  (hash-pinned; `--relock` resolves `requirements.in` again). TensorFlow 2.22, onnx2tf 2.6.9,
  onnx 1.20, onnxsim, LiteRT; about 4.2 GB.
- `convert.py --onnx MODEL.onnx --out DIR (--calib IMAGES | --calib-random N) [--mean ..]
  [--std ..] [--scale 255]`: fixes the batch to 1 and folds the graph (onnxsim), then onnx2tf
  (PINTO0309, MIT) with the TensorFlow Lite Converter backend writes float32/float16 and INT8
  variants; `*_full_integer_quant.tflite` is INT8 end to end. Calibration images are resized to
  the model input and normalized as the model was trained. onnx2tf's own `flatbuffer_direct`
  backend refused MobileNetV2 in INT8 (`FILL`), so `tf_converter` is the default.
- `inspect_tflite.py MODEL...`: inputs/outputs with type and quantization, and op counts.

Checked 09/12/2026: MobileNetV2 converts to a fully INT8 model whose ops are only `CONV_2D`,
`DEPTHWISE_CONV_2D`, `ADD`, `PAD`, `MEAN` and `FULLY_CONNECTED` (without the batch fix it kept
`SHAPE`/`GATHER`/`PACK`/`CAST`/`STRIDED_SLICE`/`TRANSPOSE`). Models published only as TFLite
(MediaPipe) need an ONNX or SavedModel source to be requantized; PyTorch models are exported to
ONNX first (PyTorch is not in the environment yet).

- `eden_compat.py IN OUT`: makes a standard `.tflite` loadable by the EDEN C API (see the run
  below for the three checks it works around). The result is for EDEN only: the standard TFLite
  interpreter refuses it (empty `data` on non-constant buffers).

## First run on the phone (09/12/2026, 0.2.9, y2slte)

Device check: `/dev/vertex10` present, `eden_runtime` and `neuralnetworks_hal_service_eden_drv`
running, NNAPI `IDevice/eden-drv` 1.0–1.3 registered, `com.android.neuralnetworks` APEX present.
Logs and outputs in `out/npu/device-20261209/`.

- **The NPU runs, and the reconstructed API is right.** `NPU_NFD_P4.7.tflite` on the NPU: open
  (with the NCP load) 91–98 ms, run 6.3–9.1 ms (mean 7.3 ms over 10 runs; 11 ms warm-up), three
  outputs with the shapes 20x15x33, 40x30x33, 10x7x33 and non-zero data; the same with all
  targets initialized. Kernel log shows the NPU powering up and down (`npu_system_suspend`).
- **Run from the vendor linker namespace only:** started directly, `libeden_nn.so` fails to load
  (`libGLES_mali.so` not found from `libeden_ud_gpu.so`); `eden_run.sh` is needed.
- **Plain TFLite models through the C API** (`libeden_model.so`, `TfLiteConverter`), three blocks
  found by disassembly, each worked around by `eden_compat.py`:
  1. `validateNNC` accepts a file only if its identifier is `ENNC` or `Model.description` starts
     with `programmatic model` (error 1002 otherwise).
  2. `CreateEdenOperand` reads `Buffer.data` without checking it; converters omit it on empty
     buffers → SIGSEGV.
  3. It also reads `scale[0]`/`zero_point[0]` of any quantization table unchecked; converters
     write empty tables on non-quantized tensors → SIGSEGV.
  After that the model is built (`EdenModel::SetCompatible` still logs an invalid `compatible`
  value and falls back to "LegacyModel_CAFFE"; MobileNetV2 logs `ParseAddOptions: tflCoeff is
  null`), and the runtime **hands it to the GPU user driver, not the NPU**: with only the NPU
  initialized it crashes on the GPU driver's null mutex; with all targets the GPU driver refuses
  it (`UDModel::initialize` fails on `CONV_2D` for MobileNet v1 UINT8, on `PAD` for MobileNetV2
  INT8; error 1019) and the process then crashes in `libGLES_mali.so`. `HARD_SWISH` (op 117,
  MediaPipe selfie) is not supported at all by this converter.
- **Conclusion:** the C API's NPU path takes precompiled NCP models only. Plain models need the
  compiler, which only `eden-drv` (NNAPI) links. Next test: the same models through NNAPI with
  `eden-drv` as the only accelerator (TensorFlow Lite `benchmark_model` with the NNAPI delegate,
  or a small NNAPI client of our own); if NNAPI compiles them for the NPU, the camera plugins use
  NNAPI (or the compiler's own API) instead of `OpenEdenModel`.

## Which open models fit (plan)

The NPU of 2020 takes quantized CNNs (convolution, depthwise, pooling, concatenation); EDEN sends
what it cannot place to the GPU or CPU. Candidates per HyperOS plugin are in
`docs/camera-hyperos.md` (Plugins). For the NPU: MediaPipe selfie and gesture models, face and
object detectors, DeepLabV3-MobileNet (sky/scene), MobileNet/EfficientNet-Lite (scene
detection), PMRID (RAW denoise), Real-ESRGAN compact (SR), all as INT8 TFLite. Transformers
(Depth Anything) and models with unusual operators (NAFNet, RIFE warping) are for the GPU. The
MediaTek models themselves cannot be converted: they ship compiled for MDLA, with no `.tflite`.

Next: the NNAPI run above; then a MIVI plugin that opens its model once and runs it per frame
in the camera HAL process, through whichever route compiles for the NPU.
