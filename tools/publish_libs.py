#!/usr/bin/env python3
# -*- coding: utf-8 -*-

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

NAME_PATTERN = re.compile(
    r"^lib?voiceprint\.(?P<platform>[a-z0-9_]+)"
    r"\.(?P<target>[a-z_]+)"
    r"\.(?P<arch>[a-z0-9_\-]+)"
    r"\.(?:so|dll|dylib)$"
)

def parse_name(file_name):
    match = NAME_PATTERN.match(file_name)
    if not match:
        return None
    return (
        match.group("platform"),
        match.group("target"),
        match.group("arch"),
    )

def main():
    parser = argparse.ArgumentParser(
        description="把 addons/voiceprint/bin 的编译产物复制到入库目录"
    )
    parser.add_argument("--dry-run", action="store_true")
    parser.add_argument("--clean", action="store_true")
    args = parser.parse_args()

    if not os.path.isdir(BIN_DIR):
        print("找不到编译输出目录：{}".format(BIN_DIR))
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
        print("[WARN] 找不到 {}".format(GDEXTENSION))

    if args.clean and os.path.isdir(LIB_ROOT) and not args.dry_run:
        for platform in os.listdir(LIB_ROOT):
            platform_dir = os.path.join(LIB_ROOT, platform)
            if not os.path.isdir(platform_dir):
                continue
            for arch in os.listdir(platform_dir):
                arch_dir = os.path.join(platform_dir, arch)
                if not os.path.isdir(arch_dir):
                    continue
                for name in os.listdir(arch_dir):
                    path = os.path.join(arch_dir, name)
                    if name.lower().endswith(BINARY_EXT):
                        os.remove(path)
                        print("[clean] {}".format(
                            os.path.relpath(path, ROOT)
                        ))

    candidates = sorted(
        name
        for name in os.listdir(BIN_DIR)
        if name.lower().endswith(BINARY_EXT)
    )

    if not candidates:
        print("bin/ 下没有二进制产物")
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

        publish_arch = arch
        if platform == "android":
            if arch == "arm64":
                publish_arch = "arm64-v8a"
            elif arch == "arm32":
                publish_arch = "armeabi-v7a"

        target_dir = os.path.join(LIB_ROOT, platform, publish_arch)
        destination = os.path.join(target_dir, name)
        rel_destination = os.path.relpath(destination, ROOT)

        size_mb = os.path.getsize(source) / (1024.0 * 1024.0)

        print(
            "[{}] {} → {}（{:.1f} MB, {}/{})".format(
                "DRY" if args.dry_run else "COPY",
                name,
                rel_destination,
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
            expected = "res://addons/voiceprint/lib/{}/{}/{}".format(
                platform,
                publish_arch,
                name,
            )
            if expected not in gdextension_text:
                print("[WARN] .gdextension 中缺少条目：{}".format(
                    expected
                ))
                problems += 1

    print("-" * 74)

    if args.dry_run:
        print("dry-run 结束，共 {} 个候选".format(len(candidates)))
    else:
        print("已复制 {} 个文件到 addons/voiceprint/lib/".format(copied))

    if problems:
        print(
            "有 {} 处需要处理（命名不规范或 "
            ".gdextension 缺少条目），见上面的 WARN。".format(
                problems
            )
        )
        return 1

    print("发布完成")
    return 0

if __name__ == "__main__":
    sys.exit(main())