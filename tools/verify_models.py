#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
tools/verify_models.py —— 按 models/MANIFEST.json 校验模型文件的 SHA256 与大小

用法（仓库根目录执行）：
    python tools/verify_models.py
    python tools/verify_models.py --strict      # 把 WARN 也视为失败
    python tools/verify_models.py --json        # 输出机器可读结果

判定：
    PASS  文件存在，size 与 sha256 均与 MANIFEST 一致
    WARN  文件存在，但 MANIFEST 中 sha256/size 为 null（尚未运行 fetch_models.py 回填）
    FAIL  文件缺失、大小不符或哈希不符

返回码：0 = 无 FAIL（--strict 时可能因 WARN 返回 1）；1 = 存在 FAIL。
"""

import argparse
import hashlib
import json
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
MODELS_DIR = os.path.join(ROOT, "models")
MANIFEST_PATH = os.path.join(MODELS_DIR, "MANIFEST.json")

PASS = "PASS"
WARN = "WARN"
FAIL = "FAIL"


def sha256_of(path):
    digest = hashlib.sha256()
    with open(path, "rb") as handle:
        for block in iter(lambda: handle.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def verify():
    results = []

    if not os.path.isfile(MANIFEST_PATH):
        return [(FAIL, "MANIFEST.json", "文件不存在：{}".format(MANIFEST_PATH))]

    with open(MANIFEST_PATH, "r", encoding="utf-8") as handle:
        manifest = json.load(handle)

    entries = manifest.get("models", [])
    if not entries:
        return [(FAIL, "MANIFEST.json", "没有任何模型条目")]

    for entry in entries:
        name = entry.get("file", "<unknown>")
        path = os.path.join(MODELS_DIR, name)

        if not os.path.isfile(path):
            results.append((FAIL, name, "文件缺失，请运行 python tools/fetch_models.py"))
            continue

        actual_size = os.path.getsize(path)
        actual_hash = sha256_of(path)

        expected_size = entry.get("size_bytes")
        expected_hash = entry.get("sha256")

        if expected_hash is None or expected_size is None:
            results.append((
                WARN,
                name,
                "MANIFEST 尚未登记 SHA256/大小；请运行 python tools/fetch_models.py --update-hash",
            ))
            continue

        if actual_size != expected_size:
            results.append((FAIL, name, "大小不符：期望 {}，实际 {}".format(expected_size, actual_size)))
            continue

        if actual_hash.lower() != str(expected_hash).lower():
            results.append((FAIL, name, "SHA256 不符：期望 {}，实际 {}".format(expected_hash, actual_hash)))
            continue

        dim = entry.get("embedding_dim")
        dim_text = "，embedding_dim={}".format(dim) if dim else ""
        results.append((PASS, name, "{} 字节 / SHA256 匹配{}".format(actual_size, dim_text)))

    return results


def main():
    parser = argparse.ArgumentParser(description="校验 Voiceprint 模型文件完整性")
    parser.add_argument("--strict", action="store_true", help="把 WARN 也视为失败")
    parser.add_argument("--json", action="store_true", help="以 JSON 输出结果")
    args = parser.parse_args()

    results = verify()

    fail_count = sum(1 for level, _, _ in results if level == FAIL)
    warn_count = sum(1 for level, _, _ in results if level == WARN)
    pass_count = sum(1 for level, _, _ in results if level == PASS)

    if args.json:
        payload = {
            "results": [{"level": l, "file": f, "detail": d} for l, f, d in results],
            "summary": {"pass": pass_count, "warn": warn_count, "fail": fail_count},
        }
        print(json.dumps(payload, ensure_ascii=False, indent=2))
    else:
        print("=" * 74)
        print("Voiceprint 模型完整性校验")
        print("目录：{}".format(MODELS_DIR))
        print("=" * 74)
        for level, name, detail in results:
            print("[{}] {} —— {}".format(level, name, detail))
        print("-" * 74)
        print("结果：PASS {} / WARN {} / FAIL {}".format(pass_count, warn_count, fail_count))
        if fail_count == 0 and warn_count == 0:
            print("全部模型校验通过，可以提交入库（记得让 Git LFS 接管 *.onnx）。")
        elif fail_count == 0:
            print("没有失败项，但存在未登记的哈希，建议运行 fetch_models.py --update-hash 后重新校验。")
        else:
            print("存在失败项，请修复后重试。")

    if fail_count > 0:
        return 1
    if args.strict and warn_count > 0:
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
