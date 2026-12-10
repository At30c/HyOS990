#!/usr/bin/env python3
"""HyOS990: converts an ONNX model to an INT8 TFLite model for the Exynos 990 NPU (EDEN).

By At30c, GPL-3.0-or-later. Outside the builder (owner's Python exception of 09/12/2026); run it
with the environment of setup.sh:

  out/tools/npu-convert/venv/bin/python modules/exynos990/npu/convert/convert.py \\
      --onnx MODEL.onnx --out DIR [--calib DIR_OF_IMAGES | --calib-random N] \\
      [--mean 0.485 0.456 0.406] [--std 0.229 0.224 0.225] [--scale 255]

The conversion and the post-training quantization are done by onnx2tf (PINTO0309, MIT). The
calibration images are resized to the model input (NCHW or NHWC is read from the ONNX input) and
normalized as (pixel / scale - mean) / std, which must match how the model was trained.
--calib-random only checks the tool chain: random calibration gives useless quantization ranges.
Outputs in DIR: the float32 TFLite, the INT8 one with float input/output
(*_integer_quant.tflite) and the fully INT8 one (*_full_integer_quant.tflite).
"""
import argparse
import os
import sys

import numpy as np
import onnx


def input_layout(model_path):
    model = onnx.load(model_path)
    initializers = {i.name for i in model.graph.initializer}
    inputs = [i for i in model.graph.input if i.name not in initializers]
    if len(inputs) != 1:
        sys.exit(f"expected one image input, found {len(inputs)}")
    dims = [d.dim_value for d in inputs[0].type.tensor_type.shape.dim]
    if len(dims) != 4:
        sys.exit(f"expected a 4-D image input, found {dims}")
    nchw = dims[1] in (1, 3, 4) and dims[3] not in (1, 3, 4)
    h, w, c = (dims[2], dims[3], dims[1]) if nchw else (dims[1], dims[2], dims[3])
    if not h or not w:
        sys.exit("the input has dynamic height/width; export the model with a fixed size")
    shape = f"1,{c},{h},{w}" if nchw else f"1,{h},{w},{c}"
    return inputs[0].name, h, w, c, shape


def calibration(args, h, w, c):
    if args.calib_random:
        rng = np.random.default_rng(0)
        return rng.random((args.calib_random, h, w, c), dtype=np.float32) * args.scale
    from PIL import Image
    names = sorted(n for n in os.listdir(args.calib)
                   if n.lower().endswith((".jpg", ".jpeg", ".png", ".bmp", ".webp")))
    if not names:
        sys.exit(f"no images in {args.calib}")
    batch = []
    for name in names[: args.calib_max]:
        image = Image.open(os.path.join(args.calib, name)).convert("L" if c == 1 else "RGB")
        batch.append(np.asarray(image.resize((w, h), Image.BILINEAR), dtype=np.float32).reshape(h, w, c))
    return np.stack(batch)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--onnx", required=True)
    parser.add_argument("--out", required=True)
    source = parser.add_mutually_exclusive_group(required=True)
    source.add_argument("--calib", help="directory of calibration images")
    source.add_argument("--calib-random", type=int, metavar="N", help="N random samples (tool check only)")
    parser.add_argument("--calib-max", type=int, default=200)
    parser.add_argument("--mean", type=float, nargs="+", default=[0.0])
    parser.add_argument("--std", type=float, nargs="+", default=[1.0])
    parser.add_argument("--scale", type=float, default=255.0)
    parser.add_argument("--backend", default="tf_converter", choices=["tf_converter", "flatbuffer_direct"])
    args = parser.parse_args()

    name, h, w, c, shape = input_layout(args.onnx)
    print(f"input {name}: {h}x{w}x{c}")
    data = calibration(args, h, w, c) / args.scale  # onnx2tf applies (x - mean) / std itself
    mean = np.array(args.mean * (c if len(args.mean) == 1 else 1), dtype=np.float32).reshape(1, 1, 1, c)
    std = np.array(args.std * (c if len(args.std) == 1 else 1), dtype=np.float32).reshape(1, 1, 1, c)
    os.makedirs(args.out, exist_ok=True)
    calib_path = os.path.join(args.out, "calibration.npy")
    np.save(calib_path, data.astype(np.float32))
    print(f"calibration: {data.shape[0]} samples")

    # Fix the batch to 1 and fold the graph (onnxsim, Apache-2.0) in a copy: a dynamic batch leaves
    # SHAPE/GATHER/PACK/FILL ops around reshapes, which the NPU cannot run. onnx2tf may also rewrite
    # its input, so the source is never handed to it.
    import onnxsim
    model = onnx.load(args.onnx)
    batch = next(i for i in model.graph.input if i.name == name).type.tensor_type.shape.dim[0]
    batch.ClearField("dim_param")
    batch.dim_value = 1
    model, ok = onnxsim.simplify(model)
    if not ok:
        sys.exit("onnxsim could not validate the simplified model")
    work_onnx = os.path.join(args.out, "source.onnx")
    onnx.save(model, work_onnx)
    import onnx2tf
    onnx2tf.convert(
        input_onnx_file_path=work_onnx,
        output_folder_path=args.out,
        output_integer_quantized_tflite=True,
        custom_input_op_name_np_data_path=[[name, calib_path, mean, std]],
        # A fixed input shape lets the graph be folded: a dynamic batch leaves SHAPE/FILL ops that
        # the INT8 quantizer (and the NPU) cannot take.
        overwrite_input_shape=[f"{name}:{shape}"],
        # TensorFlow Lite Converter: onnx2tf's own flatbuffer builder takes fewer ops in INT8
        tflite_backend=args.backend,
        non_verbose=True,
    )
    for entry in sorted(os.listdir(args.out)):
        if entry.endswith(".tflite"):
            print(f"{entry}: {os.path.getsize(os.path.join(args.out, entry))} bytes")


if __name__ == "__main__":
    main()
