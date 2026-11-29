#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
tools/fetch_models.py —— 下载声纹模型并回填 models/MANIFEST.json 的 SHA256

用法（仓库根目录执行）：
    python tools/fetch_models.py                  # 下载缺失模型 + 回填哈希 + 拉取许可证全文
    python tools/fetch_models.py --update-hash     # 不下载，只对已存在文件重算 SHA256/大小
    python tools/fetch_models.py --no-license      # 不拉取 Apache-2.0 全文

说明：
    1. 模型权重按 MANIFEST.json 中的 download_url 下载，来源固定为上游官方发布地址；
    2. 下载后计算 SHA256 与 size_bytes 并写回 MANIFEST（保持其余字段不变）；
    3. 若 models/LICENSE-CAMPPHUS 不存在，会从 apache.org 拉取 Apache-2.0 全文，
       满足「随模型附许可证」的要求；
    4. 本脚本只访问公开的 HTTPS 地址，不涉及任何私有服务。
"""

import argparse
import hashlib
import json
import os
import sys
import urllib.request

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
MODELS_DIR = os.path.join(ROOT, "models")
MANIFEST_PATH = os.path.join(MODELS_DIR, "MANIFEST.json")
LICENSE_URL = "https://www.apache.org/licenses/LICENSE-2.0.txt"
LICENSE_PATH = os.path.join(MODELS_DIR, "LICENSE-CAMPPHUS")


def sha256_of(path):
    digest = hashlib.sha256()
    with open(path, "rb") as handle:
        for block in iter(lambda: handle.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def load_manifest():
    with open(MANIFEST_PATH, "r", encoding="utf-8") as handle:
        return json.load(handle)


def save_manifest(manifest):
    with open(MANIFEST_PATH, "w", encoding="utf-8") as handle:
        json.dump(manifest, handle, ensure_ascii=False, indent=2)
        handle.write("\n")


def download(url, target):
    print("  下载 {} -> {}".format(url, target))
    tmp_path = target + ".part"
    with urllib.request.urlopen(url, timeout=120) as response:
        with open(tmp_path, "wb") as handle:
            while True:
                chunk = response.read(1024 * 256)
                if not chunk:
                    break
                handle.write(chunk)
    os.replace(tmp_path, target)


def update_entry(entry):
    path = os.path.join(MODELS_DIR, entry["file"])
    if not os.path.isfile(path):
        return None
    size = os.path.getsize(path)
    digest = sha256_of(path)
    entry["size_bytes"] = size
    entry["sha256"] = digest
    print("  {}  size={} bytes  sha256={}".format(entry["file"], size, digest))
    return digest


def ensure_license():
    if os.path.isfile(LICENSE_PATH):
        size = os.path.getsize(LICENSE_PATH)
        if size > 5000:
            print("  LICENSE-CAMPPHUS 已存在（{} 字节），跳过".format(size))
            return True
        print("  LICENSE-CAMPPHUS 内容过短（{} 字节），重新拉取".format(size))
    try:
        download(LICENSE_URL, LICENSE_PATH)
    except Exception as exc:  # noqa: BLE001 - 网络异常统一提示
        print("  [WARN] 拉取 Apache-2.0 全文失败：{}".format(exc))
        print("         请手动下载 {} 并保存为 models/LICENSE-CAMPPHUS".format(LICENSE_URL))
        return False
    print("  apache 许可证已保存：{}".format(LICENSE_PATH))
    return True


def main():
    parser = argparse.ArgumentParser(description="下载 Voiceprint 声纹模型并回填 MANIFEST")
    parser.add_argument("--update-hash", action="store_true", help="只对已有文件重算 SHA256，不下载")
    parser.add_argument("--no-license", action="store_true", help="不拉取 Apache-2.0 许可证全文")
    parser.add_argument("--force", action="store_true", help="即使哈希匹配也重新下载")
    args = parser.parse_args()

    if not os.path.isfile(MANIFEST_PATH):
        print("找不到 models/MANIFEST.json，无法继续。")
        return 1

    manifest = load_manifest()
    entries = manifest.get("models", [])
    if not entries:
        print("MANIFEST.json 中没有任何模型条目。")
        return 1

    print("=" * 74)
    print("Voiceprint 模型获取工具")
    print("models 目录：{}".format(MODELS_DIR))
    print("=" * 74)

    failures = 0
    for entry in entries:
        name = entry.get("file", "<unknown>")
        target = os.path.join(MODELS_DIR, name)
        print("[模型] {}".format(entry.get("name", name)))

        exists = os.path.isfile(target)
        need_download = not exists or args.force

        if exists and not args.force and not args.update_hash:
            current = sha256_of(target)
            expected = entry.get("sha256")
            if expected and current == expected:
                print("  已存在且 SHA256 匹配，跳过下载")
                need_download = False
            elif expected:
                print("  已存在但 SHA256 不匹配（期望 {}，实际 {}），重新下载".format(expected, current))
            else:
                print("  MANIFEST 中尚无 SHA256，仅回填（如需重下请加 --force）")

        if need_download and not args.update_hash:
            url = entry.get("download_url")
            if not url:
                print("  [FAIL] MANIFEST 缺少 download_url")
                failures += 1
                continue
            try:
                download(url, target)
            except Exception as exc:  # noqa: BLE001
                print("  [FAIL] 下载失败：{}".format(exc))
                print("         可手动下载：{}".format(url))
                print("         保存为：{}".format(target))
                failures += 1
                continue

        if os.path.isfile(target):
            if update_entry(entry) is None:
                failures += 1
        else:
            print("  [FAIL] 文件仍不存在：{}".format(target))
            failures += 1

    if not args.no_license:
        ensure_license()

    save_manifest(manifest)
    print("-" * 74)
    print("MANIFEST 已更新：{}".format(MANIFEST_PATH))
    if failures:
        print("有 {} 个模型未就绪，请按上面的提示处理。".format(failures))
        print("下一步：python tools/verify_models.py")
        return 1

    print("全部模型就绪。下一步：python tools/verify_models.py 校验，然后 git lfs track 并提交。")
    return 0


if __name__ == "__main__":
    sys.exit(main())
