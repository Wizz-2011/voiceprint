#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
把 addons/voiceprint/bin/ 中的构建产物复制到 addons/voiceprint/lib/。

产物示例：
    voiceprint.windows.release.x86_64.dll
    libvoiceprint.linux.release.x86_64.so
    libvoiceprint.macos.release.arm64.dylib
    libvoiceprint.android.release.arm64.so
    libvoiceprint.android.release.arm32.so
    libvoiceprint.android.release.x86_64.so
"""

import argparse
import os
import re
import shutil
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BIN_DIR = os.path.join(ROOT, "addons", "voiceprint", "bin")
LIB_ROOT = os.path.join(ROOT, "addons", "voiceprint", "lib")
GDEXTENSION = os.path.join(
    ROOT,
    "addons",
    "voiceprint",
    "voiceprint.gdextension",
)

BINARY_EXT = (".dll", ".so", ".dylib")

# 同时匹配有 lib 前缀和无 lib 前缀的 voiceprint 二进制名称。
NAME_PATTERN = re.compile(
    r"^(?:lib)?voiceprint\."
    r"(?P<platform>[a-z0-9_]+)\."
    r"(?P<target>[a-z_]+)\."
    r"(?P<arch>[a-z0-9_-]+)\."
    r"(?:so|dll|dylib)$"
)


def parse_name(file_name):
    """解析产物名，返回 (platform, target, arch)，无法解析时返回 None。"""
    match = NAME_PATTERN.match(file_name)
    if not match:
        return None

    return (
        match.group("platform"),
        match.group("target"),
        match.group("arch"),
    )


def publish_arch(platform, arch):
    """将构建架构映射为发布目录架构。"""
    if platform == "android":
        if arch == "arm64":
            return "arm64-v8a"
        if arch == "arm32":
            return "armeabi-v7a"

    return arch


def main():
    parser = argparse.ArgumentParser(
        description="把 addons/voiceprint/bin/ 的构建产物复制到 lib/"
    )
    parser.add_argument(
        "--dry-run",
        action="store_true",
        help="只打印计划，不实际复制",
    )
    parser.add_argument(
        "--clean",
        action="store_true",
        help="复制前删除 lib/ 下已有的二进制",
    )
    args = parser.parse_args()

    if not os.path.isdir(BIN_DIR):
        print("找不到构建输出目录：{}".format(BIN_DIR))
        return 1

    gdextension_text = ""
    if os.path.isfile(GDEXTENSION):
        with open(
            GDEXTENSION,
            "r",
            encoding="utf-8",
            errors="replace",
        ) as handle:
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
                    path = os.path.join(arch_dir, name)
                    if name.lower().endswith(BINARY_EXT):
                        os.remove(path)
                        print(
                            "[clean] {}".format(
                                os.path.relpath(path, ROOT)
                            )
                        )

    candidates = sorted(
        name
        for name in os.listdir(BIN_DIR)
        if name.lower().endswith(BINARY_EXT)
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
        destination_arch = publish_arch(platform, arch)

        source = os.path.join(BIN_DIR, name)
        target_dir = os.path.join(
            LIB_ROOT,
            platform,
            destination_arch,
        )
        destination = os.path.join(target_dir, name)
        relative_destination = os.path.relpath(destination, ROOT)

        size_mb = os.path.getsize(source) / (1024.0 * 1024.0)

        print(
            "[{}] {} → {}（{:.1f} MB, {}/{})".format(
                "DRY" if args.dry_run else "COPY",
                name,
                relative_destination,
                size_mb,
                platform,
                target,
            )
        )

        if not args.dry_run:
            os.makedirs(target_dir, exist_ok=True)
            shutil.copy2(source, destination)
            copied += 1

        if gdextension_text:
            expected_path = (
                "res://addons/voiceprint/lib/{}/{}/{}"
                .format(platform, destination_arch, name)
            )
            if expected_path not in gdextension_text:
                print(
                    "[WARN] .gdextension 中缺少条目：{}".format(
                        expected_path
                    )
                )
                problems += 1

    print("-" * 74)

    if args.dry_run:
        print(
            "dry-run 结束，共 {} 个候选；去掉 --dry-run 即可实际复制"
            .format(len(candidates))
        )
    else:
        print("已复制 {} 个文件到 addons/voiceprint/lib/".format(copied))

    if problems:
        print(
            "有 {} 处需要处理（命名不规范或 .gdextension 缺少条目），"
            "见上面的 WARN。".format(problems)
        )
        return 1

    print("发布完成")
    return 0


if __name__ == "__main__":
    sys.exit(main())