#!/usr/bin/env python3
"""HyOS990: prints the inputs, outputs (shape, type, quantization) and op counts of TFLite models.

By At30c, GPL-3.0-or-later. Outside the builder (NPU converter environment of setup.sh):
  out/tools/npu-convert/venv/bin/python modules/exynos990/npu/convert/inspect_tflite.py MODEL...
Shows whether a converted model is fully INT8 and which ops the EDEN NPU compiler will see.
Files without the TFL3 identifier (Samsung's NPU_NFD_P4.7.tflite) are refused by the interpreter.
"""
import sys

from ai_edge_litert.interpreter import Interpreter

for path in sys.argv[1:]:
    try:
        it = Interpreter(model_path=path)
        it.allocate_tensors()
    except ValueError as error:
        print(f"{path}: {error}")
        continue
    ops = {}
    for op in it._get_ops_details():
        ops[op["op_name"]] = ops.get(op["op_name"], 0) + 1
    print(path.rsplit("/", 1)[-1])
    for d in it.get_input_details():
        print("  in ", d["shape"], d["dtype"].__name__, d["quantization"])
    for d in it.get_output_details():
        print("  out", d["shape"], d["dtype"].__name__, d["quantization"])
    print("  ops", dict(sorted(ops.items())))
