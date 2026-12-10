#!/usr/bin/env python3
"""Make a plain .tflite file loadable by the Samsung EDEN runtime (1.6.23).

Two things in libeden_model.so (TfLiteConverter) refuse or crash on files
written by the standard TFLite converters; both are fixed by appending data at
the end of the flatbuffer and repointing offsets, so nothing else moves:

1. validateNNC accepts a model only if the file identifier is "ENNC" or
   Model.description starts with "programmatic model" (what the Samsung tools
   write). The description is replaced with that string.
2. CreateEdenOperand reads Buffer.data of every tensor's buffer without
   checking that the field is present. Standard converters omit it on empty
   buffers (buffer 0 and every activation tensor), which crashed the runtime
   with SIGSEGV. Each such buffer gets a new Buffer table with an empty data
   vector.
3. CreateEdenOperand also reads scale[0] and zero_point[0] of any tensor that
   has a quantization table, without checking them; converters write an
   empty table on non-quantized tensors. Those tensors get a new table with
   scale [0.0] and zero_point [0] (TFLite's "not quantized").

Usage: eden_compat.py IN.tflite OUT.tflite [--text "programmatic model"]
"""
import argparse
import struct
import sys

MODEL_SUBGRAPHS = 2  # tflite schema field ids
MODEL_DESCRIPTION = 3
MODEL_BUFFERS = 4
BUFFER_DATA = 0
SUBGRAPH_TENSORS = 0
TENSOR_SHAPE = 0
TENSOR_QUANTIZATION = 4
QUANT_SCALE = 2
QUANT_ZERO_POINT = 3


def u32(data, pos):
    return struct.unpack_from("<I", data, pos)[0]


def table_field(data, table, field):
    """Absolute position of a table field, or None when it is absent."""
    vtable = table - struct.unpack_from("<i", data, table)[0]
    vt_size = struct.unpack_from("<H", data, vtable)[0]
    slot = 4 + 2 * field
    if slot + 2 > vt_size:
        return None
    off = struct.unpack_from("<H", data, vtable + slot)[0]
    return table + off if off else None


def align(data, n=4):
    while len(data) % n:
        data.append(0)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("src")
    ap.add_argument("dst")
    ap.add_argument("--text", default="programmatic model")
    args = ap.parse_args()

    data = bytearray(open(args.src, "rb").read())
    if len(data) < 8 or data[4:8] != b"TFL3":
        sys.exit(f"{args.src}: not a TFL3 flatbuffer")
    root = u32(data, 0)

    # 1. description
    field = table_field(data, root, MODEL_DESCRIPTION)
    if field is None:
        sys.exit("Model.description is not set; cannot repoint it")
    old = field + u32(data, field)
    print(f"description: {bytes(data[old + 4:old + 4 + u32(data, old)])!r} -> {args.text!r}")
    align(data)
    new = len(data)
    text = args.text.encode()
    data += struct.pack("<I", len(text)) + text + b"\0"
    struct.pack_into("<I", data, field, new - field)

    # 2. buffers without data
    field = table_field(data, root, MODEL_BUFFERS)
    if field is None:
        sys.exit("Model.buffers is not set")
    vec = field + u32(data, field)
    count = u32(data, vec)
    fixed = 0
    for i in range(count):
        entry = vec + 4 + 4 * i
        table = entry + u32(data, entry)
        if table_field(data, table, BUFFER_DATA) is not None:
            continue
        # vtable {size 6, object 8, data at +4}, table {soffset, uoffset}, empty vector
        align(data)
        vt = len(data)
        data += struct.pack("<HHH", 6, 8, 4) + b"\0\0"
        t = len(data)
        data += struct.pack("<iI", t - vt, 4) + struct.pack("<I", 0)
        struct.pack_into("<I", data, entry, t - entry)
        fixed += 1
    print(f"buffers: {count}, given an empty data vector: {fixed}")

    # 3. tensors: quantization without scale/zero_point, missing shape
    field = table_field(data, root, MODEL_SUBGRAPHS)
    subgraphs = field + u32(data, field)
    tensors_total = quant_fixed = no_shape = 0
    for s in range(u32(data, subgraphs)):
        entry = subgraphs + 4 + 4 * s
        sg = entry + u32(data, entry)
        field = table_field(data, sg, SUBGRAPH_TENSORS)
        if field is None:
            continue
        tvec = field + u32(data, field)
        for t in range(u32(data, tvec)):
            tentry = tvec + 4 + 4 * t
            tensor = tentry + u32(data, tentry)
            tensors_total += 1
            if table_field(data, tensor, TENSOR_SHAPE) is None:
                no_shape += 1
            qfield = table_field(data, tensor, TENSOR_QUANTIZATION)
            if qfield is None:
                continue
            quant = qfield + u32(data, qfield)
            sfield = table_field(data, quant, QUANT_SCALE)
            zfield = table_field(data, quant, QUANT_ZERO_POINT)
            scales = zeros = None
            if sfield is not None:
                v = sfield + u32(data, sfield)
                scales = list(struct.unpack_from(f"<{u32(data, v)}f", data, v + 4))
            if zfield is not None:
                v = zfield + u32(data, zfield)
                zeros = list(struct.unpack_from(f"<{u32(data, v)}q", data, v + 4))
            if scales and zeros:
                continue
            scales = scales or [0.0]
            zeros = zeros or [0] * len(scales)
            # vtable {size 12, object 12, min -, max -, scale +4, zero_point +8}
            align(data)
            vt = len(data)
            data += struct.pack("<6H", 12, 12, 0, 0, 4, 8)
            align(data)
            qt = len(data)
            data += b"\0" * 12
            align(data)
            sv = len(data)
            data += struct.pack(f"<I{len(scales)}f", len(scales), *scales)
            while len(data) % 8 != 4:
                data.append(0)
            zv = len(data)
            data += struct.pack(f"<I{len(zeros)}q", len(zeros), *zeros)
            struct.pack_into("<iII", data, qt, qt - vt, sv - (qt + 4), zv - (qt + 8))
            struct.pack_into("<I", data, qfield, qt - qfield)
            quant_fixed += 1
    print(f"tensors: {tensors_total}, quantization completed: {quant_fixed}, "
          f"without shape: {no_shape}")
    if no_shape:
        print("warning: tensors without shape crash EDEN (shape is read unchecked)")

    align(data)
    open(args.dst, "wb").write(data)
    print(f"written {args.dst}")


if __name__ == "__main__":
    main()
