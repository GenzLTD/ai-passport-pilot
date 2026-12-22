#!/usr/bin/env python3
"""把 device-link-v1 的测试向量 JSON 转成可被主机测试直接 include 的 C 头文件。

单一真源在 ImartOS 仓库的 docs/device-link-v1.vectors.json；
本仓库的 tests/vectors/ 只是副本，见该目录下的 SOURCE.txt。

生成的数组按 C 结构体对齐，测试侧只依赖这些结构，不解析 JSON。
"""

from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path


def c_bytes(name: str, data: bytes) -> str:
    lines = []
    for offset in range(0, len(data), 12):
        chunk = data[offset : offset + 12]
        body = ", ".join(f"0x{byte:02x}" for byte in chunk)
        lines.append(f"    {body},")
    return (
        f"static const unsigned char {name}[] = {{\n"
        + "\n".join(lines)
        + ("\n" if lines else "")
        + "};\n"
    )


def c_string(value: str) -> str:
    escaped = value.replace("\\", "\\\\").replace('"', '\\"')
    return f'"{escaped}"'


def build_header(vectors: dict, source_name: str) -> str:
    parts: list[str] = []
    parts.append("/* 由 tools/vectors2h.py 生成，请勿手改。 */\n")
    parts.append(f"/* 来源：{source_name}（contract={vectors.get('contract')}）*/\n\n")
    parts.append("#ifndef DEVICE_LINK_VECTORS_H\n#define DEVICE_LINK_VECTORS_H\n\n")
    parts.append("#include <stdbool.h>\n#include <stddef.h>\n\n")

    parts.append(
        "typedef struct {\n"
        "    const char *id;\n"
        "    const unsigned char *data;\n"
        "    size_t len;\n"
        "} dl_vec_blob_t;\n\n"
    )
    parts.append(
        "typedef struct {\n"
        "    const char *id;\n"
        "    const unsigned char *data;\n"
        "    size_t len;\n"
        "    size_t chunk;\n"
        "    size_t expect_frames;\n"
        "} dl_vec_reassembly_t;\n\n"
    )
    parts.append(
        "typedef struct {\n"
        "    const char *id;\n"
        "    const unsigned char *data;\n"
        "    size_t len;\n"
        "    const char *code;\n"
        "    bool expect_disconnect;\n"
        "} dl_vec_error_t;\n\n"
    )

    blobs: dict[str, bytes] = {}

    frame_entries: list[str] = []
    for index, frame in enumerate(vectors.get("frames", [])):
        raw = frame["raw"].encode("utf-8")
        key = f"dl_vec_frame_{index}"
        blobs[key] = raw
        parts.append(c_bytes(key, raw))
        frame_entries.append(
            f'    {{ {c_string(frame["id"])}, {key}, sizeof({key}) }},'
        )

    parts.append(
        "static const dl_vec_blob_t dl_frame_vectors[] = {\n"
        + "\n".join(frame_entries)
        + "\n};\n\n"
    )

    frame_lookup = {frame["id"]: f"dl_vec_frame_{i}" for i, frame in enumerate(vectors.get("frames", []))}

    reassembly_entries: list[str] = []
    for index, case in enumerate(vectors.get("reassembly_cases", [])):
        if "raw" in case:
            raw = case["raw"].encode("utf-8")
            key = f"dl_vec_reasm_{index}"
            blobs[key] = raw
            parts.append(c_bytes(key, raw))
        else:
            key = frame_lookup[case["frame"]]
        writes = case.get("writes") or [len(blobs[key])]
        chunk = writes[0] if writes[0] > 0 else len(blobs[key])
        expect = case.get("expect", {})
        expect_frames = int(expect.get("frames", 1))
        reassembly_entries.append(
            f'    {{ {c_string(case["id"])}, {key}, sizeof({key}), {chunk}, {expect_frames} }},'
        )

    parts.append(
        "static const dl_vec_reassembly_t dl_reassembly_vectors[] = {\n"
        + "\n".join(reassembly_entries)
        + "\n};\n\n"
    )

    error_entries: list[str] = []
    for index, case in enumerate(vectors.get("error_cases", [])):
        if "raw" in case:
            raw = case["raw"].encode("utf-8")
        else:
            prefix = case.get("raw_prefix", "").encode("utf-8")
            padding = int(case.get("raw_padding_bytes", 0))
            raw = prefix + b"x" * padding
        key = f"dl_vec_error_{index}"
        blobs[key] = raw
        parts.append(c_bytes(key, raw))
        expect = case.get("expect", {})
        error_entries.append(
            f'    {{ {c_string(case["id"])}, {key}, sizeof({key}), '
            f'{c_string(expect.get("code", ""))}, '
            f'{"true" if expect.get("disconnect") else "false"} }},'
        )

    parts.append(
        "static const dl_vec_error_t dl_error_vectors[] = {\n"
        + "\n".join(error_entries)
        + "\n};\n\n"
    )

    parts.append(
        f"static const size_t dl_frame_vector_count = {len(frame_entries)};\n"
        f"static const size_t dl_reassembly_vector_count = {len(reassembly_entries)};\n"
        f"static const size_t dl_error_vector_count = {len(error_entries)};\n\n"
    )
    parts.append("#endif /* DEVICE_LINK_VECTORS_H */\n")
    return "".join(parts)


def main(argv: list[str]) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--json", required=True, help="device-link-v1.vectors.json 路径")
    parser.add_argument("--out", required=True, help="生成的头文件路径")
    args = parser.parse_args(argv)

    json_path = Path(args.json)
    out_path = Path(args.out)

    with json_path.open("r", encoding="utf-8") as handle:
        vectors = json.load(handle)

    header = build_header(vectors, json_path.name)

    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_text(header, encoding="utf-8", newline="\n")
    print(f"vectors2h: {json_path.name} -> {out_path} "
          f"(frames={len(vectors.get('frames', []))}, "
          f"reassembly={len(vectors.get('reassembly_cases', []))}, "
          f"errors={len(vectors.get('error_cases', []))})")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
