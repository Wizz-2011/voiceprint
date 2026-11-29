#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
tools/build_all.py —— 一次性编译各平台库并收集到 addons/voiceprint/bin/

用法（仓库根目录执行）：
    python tools/build_all.py --platforms linux --targets release
    python tools/build_all.py --platforms linux,windows,macos --targets debug,release
    python tools/build_all.py --platforms android --archs arm64-v8a,armeabi-v7a --sherpa
    python tools/build_all.py --dry-run                 # 只打印将要执行的命令

说明：
    1. 只是调用 scons，不修改任何源码；编译失败会打印该平台的命令与退出码，继续编译下一个平台；
    2. 默认 arch 映射：linux/windows 用 x86_64，macos 用 arm64，android 用 arm64-v8a；
       arm 相关平台可显式传 --archs；
    3. --sherpa 会追加 sherpa_onnx=yes（不传则编译"无推理"版本，用于验证骨架）；
    4. 产物名由 SConstruct 决定，本脚本只负责编译并做存在性检查；
       入库请再执行 python tools/publish_libs.py。
"""

import argparse
import glob
import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BIN_DIR = os.path.join(ROOT, "addons", "voiceprint", "bin")

DEFAULT_ARCH = {
    "linux": "x86_64",
    "windows": "x86_64",
    "macos": "arm64",
    "android": "arm64-v8a",
}

SUPPORTED_PLATFORMS = ["linux", "windows", "macos", "android"]


def expected_name(platform, target, arch):
    lib = "voiceprint"
    if platform == "windows":
        return "{}.windows.{}.{}.dll".format(lib, target, arch)
    if platform == "macos":
        return "lib{}.macos.{}.{}.dylib".format(lib, target, arch)
    if platform == "android":
        return "lib{}.android.{}.{}.so".format(lib, target, arch)
    return "lib{}.linux.{}.{}.so".format(lib, target, arch)


def run_build(platform, target, arch, use_sherpa, dry_run):
    cmd = [
        "scons",
        "platform={}".format(platform),
        "target={}".format(target),
        "arch={}".format(arch),
    ]
    if use_sherpa:
        cmd.append("sherpa_onnx=yes")

    print("-" * 74)
    print("[编译] {}".format(" ".join(cmd)))

    if dry_run:
        return True

    try:
        completed = subprocess.run(cmd, cwd=ROOT)
    except FileNotFoundError:
        print("  [FAIL] 找不到 scons，请先 pip install scons")
        return False

    if completed.returncode != 0:
        print("  [FAIL] scons 退出码 {}".format(completed.returncode))
        return False

    artifact = os.path.join(BIN_DIR, expected_name(platform, target, arch))
    if os.path.isfile(artifact):
        size_mb = os.path.getsize(artifact) / (1024.0 * 1024.0)
        print("  [OK] {}（{:.1f} MB）".format(os.path.relpath(artifact, ROOT), size_mb))
        return True

    print("  [WARN] 编译成功但未在预期路径找到产物：{}".format(os.path.relpath(artifact, ROOT)))
    print("         实际 bin/ 内容：{}".format(sorted(os.path.basename(p) for p in glob.glob(os.path.join(BIN_DIR, '*')))))
    return False


def main():
    parser = argparse.ArgumentParser(description="批量编译 Voiceprint GDExtension")
    parser.add_argument("--platforms", default="linux",
                        help="逗号分隔，可选：linux,windows,macos,android（默认 linux）")
    parser.add_argument("--targets", default="release", help="逗号分隔，可选：debug,release（默认 release）")
    parser.add_argument("--archs", default="", help="逗号分隔；留空则用各平台默认架构")
    parser.add_argument("--sherpa", action="store_true", help="追加 sherpa_onnx=yes")
    parser.add_argument("--dry-run", action="store_true", help="只打印命令，不执行")
    args = parser.parse_args()

    platforms = [p.strip() for p in args.platforms.split(",") if p.strip()]
    targets = [t.strip() for t in args.targets.split(",") if t.strip()]
    archs = [a.strip() for a in args.archs.split(",") if a.strip()]

    unknown = [p for p in platforms if p not in SUPPORTED_PLATFORMS]
    if unknown:
        print("不支持的平台：{}（当前支持 {}）".format(", ".join(unknown), ", ".join(SUPPORTED_PLATFORMS)))
        return 1

    print("=" * 74)
    print("Voiceprint 批量编译")
    print("平台：{}  目标：{}  架构：{}  sherpa-onnx：{}".format(
        ",".join(platforms), ",".join(targets),
        ",".join(archs) if archs else "按平台默认", "yes" if args.sherpa else "no"))
    print("输出目录：{}".format(os.path.relpath(BIN_DIR, ROOT)))
    print("=" * 74)

    failures = []
    for platform in platforms:
        platform_archs = archs if archs else [DEFAULT_ARCH.get(platform, "x86_64")]
        for target in targets:
            for arch in platform_archs:
                if not run_build(platform, target, arch, args.sherpa, args.dry_run):
                    failures.append("{} {} {}".format(platform, target, arch))

    print("=" * 74)
    if failures:
        print("以下组合失败（{}）：".format(len(failures)))
        for item in failures:
            print("  - {}".format(item))
        return 1

    print("全部编译成功。下一步：python tools/publish_libs.py --dry-run 预览入库路径")
    return 0


if __name__ == "__main__":
    sys.exit(main())
