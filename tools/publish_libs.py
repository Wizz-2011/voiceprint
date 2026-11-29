#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
tools/publish_libs.py —— 把 addons/voiceprint/bin/ 的编译产物复制到入库目录

用法（仓库根目录执行）：
    python tools/publish_libs.py --dry-run        # 只打印将要执行的复制
    python tools/publish_libs.py                  # 实际复制
    python tools/publish_libs.py --clean          # 先清空 lib/ 下的二进制再复制

规则：
    1. 产物命名由 SConstruct 决定，形如：
         voiceprint.windows.release.x86_64.dll
         libvoiceprint.linux.release.x86_64.so
         libvoiceprint.macos.release.arm64.dylib
         libvoiceprint.android.release.arm64-v8a.so
    2. 平台 / target / 架构从文件名解析，复制到
         addons/voiceprint/lib/<platform>/<arch>/
    3. 复制后会校验 voiceprint.gdextension 中是否存在对应路径条目；
       缺失说明 .gdextension 需要补条目（本脚本不会自动改 .gdextension）。
    4. 只处理二进制扩展名：.dll / .so / .dylib
"""

import argparse
import os
import re
import shutil
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BIN_DIR = os.path.join(ROOT, "addons", "voiceprint", "bin")
LIB_ROOT = os.path.join(ROOT, "addons", "voiceprint", "lib")
GDEXTENSION = os.path.join(ROOT, "addons", "voiceprint", "voiceprint.gdextension")

BINARY_EXT = (".dll", ".so", ".dylib")

# 形如 libvoiceprint.linux.release.x86_64.so / voiceprint.windows.release.x86_64.dll
NAME_PATTERN = re.compile(
    r"^lib?voiceprint\.(?P<platform>[a-z0-9_]+)\.(?P<target>[a-z_]+)\.(?P<arch>[a-z0-9_\-]+)\.(?:so|dll|dylib)$"
)


def parse_name(file_name):
    match = NAME_PATTERN.match(file_name)
    if not match:
        return None
    return match.group("platform"), match.group("target"), match.group("arch")


def main():
    parser = argparse.ArgumentParser(description="把编译产物复制到 addons/voiceprint/lib/")
    parser.add_argument("--dry-run", action="store_true", help="只打印计划，不实际复制")
    parser.add_argument("--clean", action="store_true", help="复制前删除 lib/ 下已有的二进制")
    args = parser.parse_args()

    if not os.path.isdir(BIN_DIR):
        print("找不到编译输出目录：{}".format(BIN_DIR))
        print("请先执行：python tools/build_all.py --platforms <平台> --sherpa")
        return 1

    gdextension_text = ""
    if os.path.isfile(GDEXTENSION):
        with open(GDEXTENSION, "r", encoding="utf-8", errors="replace") as handle:
            gdextension_text = handle.read()
    else:
        print("[WARN] 找不到 {}，将跳过条目校验".format(GDEXTENSION))

    if args.clean and os.path.isdir(LIB_ROOT) and not args.dry_run:
        for platform in sorted(os.listdir(LIB_ROOT)):
            platform_dir = os.path.join(LIB_ROOT, platform)
            if not os.path.isdir(platform_dir):
                continue
            for arch in sorted(os.listdir(platform_dir)):
                arch_dir = os.path.join(platform_dir, arch)
                if not os.path.isdir(arch_dir):
                    continue
                for name in sorted(os.listdir(arch_dir)):
                    if name.lower().endswith(BINARY_EXT):
                        os.remove(os.path.join(arch_dir, name))
                        print("[clean] {}".format(os.path.relpath(os.path.join(arch_dir, name), ROOT)))

    candidates = sorted(
        name for name in os.listdir(BIN_DIR) if name.lower().endswith(BINARY_EXT)
    )
    if not candidates:
        print("bin/ 下没有二进制产物：{}".format(sorted(os.listdir(BIN_DIR))))
        return 1

    copied = 0
    problems = 0

    for name in candidates:
        parsed = parse_name(name)
        if parsed is None:
            print("[SKIP] 无法解析命名的文件：{}".format(name))
            problems += 1
            continue

        platform, target, arch = parsed
        source = os.path.join(BIN_DIR, name)
        target_dir = os.path.join(LIB_ROOT, platform, arch)
        destination = os.path.join(target_dir, name)
        rel_destination = os.path.relpath(destination, ROOT)

        size_mb = os.path.getsize(source) / (1024.0 * 1024.0)
        print("[{}] {} → {}（{:.1f} MB, {}/{}）".format(
            "DRY" if args.dry_run else "COPY", name, rel_destination, size_mb, platform, target))

        if not args.dry_run:
            os.makedirs(target_dir, exist_ok=True)
            shutil.copy2(source, destination)
            copied += 1

        if gdextension_text:
            expected = "res://addons/voiceprint/lib/{}/{}/{}".format(platform, arch, name)
            if expected not in gdextension_text:
                print("      [WARN] .gdextension 中缺少条目：{}".format(expected))
                problems += 1

    print("-" * 74)
    if args.dry_run:
        print("dry-run 结束，共 {} 个候选；去掉 --dry-run 即可实际复制".format(len(candidates)))
    else:
        print("已复制 {} 个文件到 addons/voiceprint/lib/".format(copied))

    if problems:
        print("有 {} 处需要处理（命名不规范或 .gdextension 缺少条目），见上面的 WARN。".format(problems))
        return 1

    print("下一步：git lfs status 确认被 LFS 接管，然后 git add addons/voiceprint/lib")
    return 0


if __name__ == "__main__":
    sys.exit(main())
