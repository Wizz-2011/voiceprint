#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
tools/preflight.py —— 发布前自检（比 check_env.py 更严格，面向“要对外发布”）

用法（仓库根目录执行）：
    python tools/preflight.py
    python tools/preflight.py --strict        # WARN 也算失败（推荐发布时使用）
    python tools/preflight.py --json

检查项：
    1. 入库二进制：addons/voiceprint/lib 下每个文件都能被 voiceprint.gdextension 找到；
    2. .gdextension：entry_symbol 与 src/voiceprint.cpp 的导出函数一致；
    3. 三处版本号一致（plugin.cfg / plugin.gd / src/voiceprint.cpp 宏）；
    4. 模型：文件存在、MANIFEST 有 SHA256、SHA256 匹配；
    5. 合规材料：LICENSE、NOTICE、models/NOTICE、models/LICENSE-CAMPPHUS（Apache-2.0 全文是否补齐）；
    6. 示例场景齐全；
    7. 源码清单与 SConstruct 的 sources 列表一致（防止漏编某个 .cpp）。

返回码：0 = 无 FAIL（--strict 时无 WARN 也无 FAIL）；1 = 否则。
"""

import argparse
import hashlib
import json
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

PASS = "PASS"
WARN = "WARN"
FAIL = "FAIL"

results = []


def add(level, name, detail=""):
    results.append((level, name, detail))


def read_text(rel_path):
    path = os.path.join(ROOT, rel_path)
    if not os.path.isfile(path):
        return None
    with open(path, "r", encoding="utf-8", errors="replace") as handle:
        return handle.read()


def sha256_of(path):
    digest = hashlib.sha256()
    with open(path, "rb") as handle:
        for block in iter(lambda: handle.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


# ---------------------------------------------------------------------------
def check_libs_and_gdextension():
    gdextension_rel = "addons/voiceprint/voiceprint.gdextension"
    text = read_text(gdextension_rel)
    if text is None:
        add(FAIL, "voiceprint.gdextension", "文件不存在")
        return
    add(PASS, "voiceprint.gdextension", "存在")

    entry_symbol = None
    for line in text.splitlines():
        stripped = line.strip()
        if stripped.startswith(";"):
            continue
        if stripped.startswith("entry_symbol"):
            parts = stripped.split("=", 1)
            if len(parts) == 2:
                entry_symbol = parts[1].strip().strip('"')
            break

    cpp_text = read_text("src/voiceprint.cpp") or ""
    if entry_symbol and entry_symbol in cpp_text:
        add(PASS, "entry_symbol", entry_symbol)
    else:
        add(FAIL, "entry_symbol", "未在 src/voiceprint.cpp 中找到导出函数：{}".format(entry_symbol))

    lib_root = os.path.join(ROOT, "addons", "voiceprint", "lib")
    binaries = []
    if os.path.isdir(lib_root):
        for platform in sorted(os.listdir(lib_root)):
            platform_dir = os.path.join(lib_root, platform)
            if not os.path.isdir(platform_dir):
                continue
            for arch in sorted(os.listdir(platform_dir)):
                arch_dir = os.path.join(platform_dir, arch)
                if not os.path.isdir(arch_dir):
                    continue
                for name in sorted(os.listdir(arch_dir)):
                    if name.lower().endswith((".dll", ".so", ".dylib")):
                        binaries.append((platform, arch, name))

    if not binaries:
        add(WARN, "入库二进制", "lib/ 下没有二进制；发布前请先 build_all + publish_libs")
        return

    missing = 0
    for platform, arch, name in binaries:
        expected = "res://addons/voiceprint/lib/{}/{}/{}".format(platform, arch, name)
        if expected not in text:
            add(FAIL, "lib 条目缺失", expected)
            missing += 1
    if missing == 0:
        add(PASS, "入库二进制", "{} 个文件均已在 .gdextension 中登记".format(len(binaries)))


def check_versions():
    cfg = read_text("addons/voiceprint/plugin.cfg") or ""
    gd = read_text("addons/voiceprint/plugin.gd") or ""
    cpp = read_text("src/voiceprint.cpp") or ""

    cfg_version = None
    match = re.search(r'^version\s*=\s*"([^"]+)"', cfg, re.MULTILINE)
    if match:
        cfg_version = match.group(1)

    gd_version = None
    match = re.search(r'PLUGIN_VERSION\s*:=\s*"([^"]+)"', gd)
    if match:
        gd_version = match.group(1)

    cpp_version = None
    match = re.search(r'#define\s+VOICEPRINT_PLUGIN_VERSION\s+"([^"]+)"', cpp)
    if match:
        cpp_version = match.group(1)

    versions = [v for v in (cfg_version, gd_version, cpp_version) if v]
    if len(versions) != 3:
        add(FAIL, "版本号", "无法读取三处版本：cfg={} gd={} cpp={}".format(cfg_version, gd_version, cpp_version))
    elif len(set(versions)) == 1:
        add(PASS, "版本号一致", versions[0])
    else:
        add(FAIL, "版本号", "不一致：plugin.cfg={} plugin.gd={} cpp={}".format(cfg_version, gd_version, cpp_version))


def check_models():
    models_dir = os.path.join(ROOT, "models")
    manifest_path = os.path.join(models_dir, "MANIFEST.json")

    if not os.path.isfile(manifest_path):
        add(FAIL, "models/MANIFEST.json", "文件不存在")
        return

    with open(manifest_path, "r", encoding="utf-8") as handle:
        manifest = json.load(handle)

    entries = manifest.get("models", [])
    if not entries:
        add(FAIL, "models/MANIFEST.json", "没有任何模型条目")
        return

    for entry in entries:
        name = entry.get("file", "<unknown>")
        path = os.path.join(models_dir, name)
        if not os.path.isfile(path):
            add(FAIL, name, "模型文件缺失，请运行 python tools/fetch_models.py")
            continue

        expected_hash = entry.get("sha256")
        if not expected_hash:
            add(WARN, name, "MANIFEST 未登记 SHA256（运行 fetch_models.py 回填）")
            continue

        actual = sha256_of(path)
        if actual.lower() == str(expected_hash).lower():
            add(PASS, name, "SHA256 匹配")
        else:
            add(FAIL, name, "SHA256 不匹配：期望 {}，实际 {}".format(expected_hash, actual))


def check_license_material():
    if os.path.isfile(os.path.join(ROOT, "LICENSE")):
        add(PASS, "LICENSE", "存在")
    else:
        add(FAIL, "LICENSE", "缺失（插件本体许可证）")

    if os.path.isfile(os.path.join(ROOT, "NOTICE")):
        add(PASS, "NOTICE", "存在")
    else:
        add(FAIL, "NOTICE", "缺失（第三方声明汇总）")

    if os.path.isfile(os.path.join(ROOT, "models", "NOTICE")):
        add(PASS, "models/NOTICE", "存在")
    else:
        add(FAIL, "models/NOTICE", "缺失（模型来源与版权声明）")

    license_path = os.path.join(ROOT, "models", "LICENSE-CAMPPHUS")
    if not os.path.isfile(license_path):
        add(FAIL, "models/LICENSE-CAMPPHUS", "缺失")
        return

    size = os.path.getsize(license_path)
    if size > 5000:
        add(PASS, "models/LICENSE-CAMPPHUS", "已包含完整正文（{} 字节）".format(size))
    else:
        add(WARN, "models/LICENSE-CAMPPHUS", "当前是说明文件（{} 字节），发布前运行 fetch_models.py 换成 Apache-2.0 全文".format(size))


def check_examples():
    scenes = [
        "examples/minimal/minimal.tscn",
        "examples/mic_capture/mic_capture.tscn",
        "examples/embedding_check/embedding_check.tscn",
        "examples/enroll_verify/enroll_verify.tscn",
    ]
    missing = [s for s in scenes if not os.path.isfile(os.path.join(ROOT, s))]
    if missing:
        add(FAIL, "示例场景", "缺失：{}".format(", ".join(missing)))
    else:
        add(PASS, "示例场景", "{} 个场景齐全".format(len(scenes)))


def check_sources_match_sconstruct():
    sconstruct = read_text("SConstruct") or ""
    cpp_files = []
    for base, _dirs, files in os.walk(os.path.join(ROOT, "src")):
        for name in files:
            if name.endswith(".cpp"):
                cpp_files.append(os.path.relpath(os.path.join(base, name), ROOT).replace("\\", "/"))

    missing_in_sconstruct = [f for f in sorted(cpp_files) if f not in sconstruct]
    if missing_in_sconstruct:
        add(FAIL, "SConstruct 源码清单", "未列出：{}".format(", ".join(missing_in_sconstruct)))
    else:
        add(PASS, "SConstruct 源码清单", "{} 个 .cpp 均已列出".format(len(cpp_files)))


def main():
    parser = argparse.ArgumentParser(description="Voiceprint 发布前自检")
    parser.add_argument("--strict", action="store_true", help="WARN 也算失败")
    parser.add_argument("--json", action="store_true", help="以 JSON 输出")
    args = parser.parse_args()

    check_libs_and_gdextension()
    check_versions()
    check_models()
    check_license_material()
    check_examples()
    check_sources_match_sconstruct()

    fail_count = sum(1 for level, _, _ in results if level == FAIL)
    warn_count = sum(1 for level, _, _ in results if level == WARN)
    pass_count = sum(1 for level, _, _ in results if level == PASS)

    if args.json:
        print(json.dumps({
            "results": [{"level": l, "name": n, "detail": d} for l, n, d in results],
            "summary": {"pass": pass_count, "warn": warn_count, "fail": fail_count},
        }, ensure_ascii=False, indent=2))
    else:
        print("=" * 74)
        print("Voiceprint 发布前自检（preflight）")
        print("=" * 74)
        for level, name, detail in results:
            suffix = " —— {}".format(detail) if detail else ""
            print("[{}] {}{}".format(level, name, suffix))
        print("-" * 74)
        print("结果：PASS {} / WARN {} / FAIL {}".format(pass_count, warn_count, fail_count))
        if fail_count == 0 and warn_count == 0:
            print("可以发布。")
        elif fail_count == 0:
            print("可以发布，但建议先处理 WARN（尤其是 LICENSE-CAMPPHUS 未补齐全文）。")
        else:
            print("存在 FAIL，修好后重跑。")

    if fail_count > 0:
        return 1
    if args.strict and warn_count > 0:
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
