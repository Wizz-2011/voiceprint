#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
tools/check_env.py —— Voiceprint 插件构建环境自检（里程碑 2）

用法（在仓库根目录执行）：
    python tools/check_env.py
    python tools/check_env.py --verbose

输出：逐项 PASS / WARN / FAIL 清单，末尾给出下一步建议。
返回码：0 = 所有 FAIL 项为 0（允许存在 WARN）；1 = 存在 FAIL。

检查内容：
    1. Python 版本（>= 3.8）
    2. git 与 git-lfs 可用性（影响模型/二进制拉取，缺失只 WARN）
    3. scons 是否安装及其版本
    4. C++ 编译器可用性（cl / g++ / clang++ / cc，或 CXX 环境变量）
    5. thirdparty/godot-cpp 是否存在，是否支持 api_version 变量
    6. addons/voiceprint/voiceprint.gdextension 是否存在，
       且 entry_symbol 与 src/voiceprint.cpp 中导出符号一致
    7. src/voiceprint.h、src/voiceprint.cpp、addons/voiceprint/plugin.cfg 是否齐全，
       三处版本号（plugin.cfg / 插件脚本 / C++ 宏）是否一致
    8. .gitattributes 是否覆盖必需的 LFS 规则
    9. models/ 目录与默认模型权重是否存在（里程碑 2 阶段允许缺失，只 WARN）
"""

import os
import re
import shutil
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

PASS = "PASS"
WARN = "WARN"
FAIL = "FAIL"

results = []  # [(level, name, detail)]


def add_result(level, name, detail=""):
    results.append((level, name, detail))


def read_text(rel_path):
    path = os.path.join(ROOT, rel_path)
    if not os.path.isfile(path):
        return None
    with open(path, "r", encoding="utf-8", errors="replace") as handle:
        return handle.read()


# ---------------------------------------------------------------------------
# 1. Python 版本
# ---------------------------------------------------------------------------
def check_python():
    version = sys.version_info
    text = "{}.{}.{}".format(version.major, version.minor, version.micro)
    if version >= (3, 8):
        add_result(PASS, "Python 版本", text)
    else:
        add_result(FAIL, "Python 版本", "{}（需要 >= 3.8）".format(text))


# ---------------------------------------------------------------------------
# 2. git / git-lfs
# ---------------------------------------------------------------------------
def check_git():
    git_path = shutil.which("git")
    if git_path is None:
        add_result(WARN, "git", "未找到 git：无法校验 LFS 状态（不影响编译）")
        return
    add_result(PASS, "git", git_path)

    try:
        output = subprocess.run(
            ["git", "lfs", "version"],
            cwd=ROOT,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            timeout=15,
        )
    except (OSError, subprocess.SubprocessError) as exc:
        add_result(WARN, "git-lfs", "调用 git lfs 失败：{}".format(exc))
        return

    if output.returncode == 0:
        add_result(PASS, "git-lfs", output.stdout.decode("utf-8", "replace").strip())
    else:
        add_result(
            WARN,
            "git-lfs",
            "git lfs 不可用，模型与预编译库无法拉取；安装方法见 https://git-lfs.com",
        )


# ---------------------------------------------------------------------------
# 3. scons
# ---------------------------------------------------------------------------
def check_scons():
    scons_path = shutil.which("scons")
    if scons_path is None:
        add_result(
            FAIL,
            "scons",
            "未找到 scons。安装：pip install scons（需要 >= 4.0）",
        )
        return

    version_text = ""
    try:
        output = subprocess.run(
            [scons_path, "--version"],
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            timeout=20,
        )
        raw = output.stdout.decode("utf-8", "replace")
        match = re.search(r"(\d+\.\d+\.\d+)", raw)
        if match:
            version_text = match.group(1)
    except (OSError, subprocess.SubprocessError):
        pass

    add_result(PASS, "scons", "{} {}".format(scons_path, version_text).strip())


# ---------------------------------------------------------------------------
# 4. C++ 编译器
# ---------------------------------------------------------------------------
def check_compiler():
    env_cxx = os.environ.get("CXX", "").strip()
    if env_cxx:
        resolved = shutil.which(env_cxx)
        if resolved:
            add_result(PASS, "C++ 编译器（CXX）", resolved)
            return
        add_result(WARN, "C++ 编译器（CXX）", "CXX={} 未在 PATH 中找到".format(env_cxx))

    for candidate in ("cl", "g++", "clang++", "cc", "clang"):
        found = shutil.which(candidate)
        if found:
            add_result(PASS, "C++ 编译器", found)
            return

    add_result(
        FAIL,
        "C++ 编译器",
        "未找到 cl / g++ / clang++ / cc。Windows 请安装 Visual Studio Build Tools，"
        "Linux 安装 build-essential，macOS 执行 xcode-select --install",
    )


# ---------------------------------------------------------------------------
# 5. godot-cpp
# ---------------------------------------------------------------------------
def check_godot_cpp():
    sconstruct = os.path.join(ROOT, "thirdparty", "godot-cpp", "SConstruct")
    if not os.path.isfile(sconstruct):
        add_result(
            FAIL,
            "thirdparty/godot-cpp",
            "不存在。执行：git submodule update --init --recursive "
            "（或手动 git clone https://github.com/godotengine/godot-cpp thirdparty/godot-cpp）",
        )
        return

    add_result(PASS, "thirdparty/godot-cpp", sconstruct)

    godotcpp_py = os.path.join(ROOT, "thirdparty", "godot-cpp", "tools", "godotcpp.py")
    text = None
    if os.path.isfile(godotcpp_py):
        with open(godotcpp_py, "r", encoding="utf-8", errors="replace") as handle:
            text = handle.read()

    if text is None:
        add_result(
            WARN,
            "godot-cpp api_version",
            "未找到 tools/godotcpp.py，无法确认是否支持 api_version（需查证）",
        )
        return

    if "api_version" in text:
        add_result(PASS, "godot-cpp api_version", "支持 api_version 变量（SConstruct 中传入 4.7）")
    else:
        add_result(
            FAIL,
            "godot-cpp api_version",
            "当前 godot-cpp 不支持 api_version，请切换到 master(v10) 分支",
        )


# ---------------------------------------------------------------------------
# 6. .gdextension 与导出符号
# ---------------------------------------------------------------------------
def check_gdextension():
    text = read_text(os.path.join("addons", "voiceprint", "voiceprint.gdextension"))
    if text is None:
        add_result(FAIL, "voiceprint.gdextension", "文件不存在")
        return

    add_result(PASS, "voiceprint.gdextension", "存在")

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

    if not entry_symbol:
        add_result(FAIL, "entry_symbol", "未在 [configuration] 中找到 entry_symbol")
        return

    cpp_text = read_text(os.path.join("src", "voiceprint.cpp")) or ""
    if entry_symbol in cpp_text:
        add_result(PASS, "entry_symbol", entry_symbol)
    else:
        add_result(
            FAIL,
            "entry_symbol",
            "{} 在 src/voiceprint.cpp 中找不到对应导出函数".format(entry_symbol),
        )

    compat = re.search(r'compatibility_minimum\s*=\s*"([^"]+)"', text)
    if compat:
        add_result(PASS, "compatibility_minimum", compat.group(1))
    else:
        add_result(FAIL, "compatibility_minimum", "未设置，可能导致加载到不兼容的引擎")


# ---------------------------------------------------------------------------
# 7. 源码与版本号一致性
# ---------------------------------------------------------------------------
def check_sources_and_version():
    for rel_path in (os.path.join("src", "voiceprint.h"), os.path.join("src", "voiceprint.cpp")):
        if os.path.isfile(os.path.join(ROOT, rel_path)):
            add_result(PASS, rel_path, "存在")
        else:
            add_result(FAIL, rel_path, "缺少源码文件")

    plugin_cfg = read_text(os.path.join("addons", "voiceprint", "plugin.cfg"))
    if plugin_cfg is None:
        add_result(FAIL, "plugin.cfg", "文件不存在")
        return

    cfg_version = None
    match = re.search(r'^version\s*=\s*"([^"]+)"', plugin_cfg, re.MULTILINE)
    if match:
        cfg_version = match.group(1)
        add_result(PASS, "plugin.cfg version", cfg_version)
    else:
        add_result(FAIL, "plugin.cfg version", "缺少 version 字段")

    cpp_text = read_text(os.path.join("src", "voiceprint.cpp")) or ""
    cpp_version = None
    match = re.search(r"#define\s+VOICEPRINT_PLUGIN_VERSION\s+\"([^\"]+)\"", cpp_text)
    if match:
        cpp_version = match.group(1)
        add_result(PASS, "C++ 版本宏", cpp_version)
    else:
        add_result(FAIL, "C++ 版本宏", "未找到 VOICEPRINT_PLUGIN_VERSION")

    gd_text = read_text(os.path.join("addons", "voiceprint", "plugin.gd")) or ""
    gd_version = None
    match = re.search(r'PLUGIN_VERSION\s*:=\s*"([^"]+)"', gd_text)
    if match:
        gd_version = match.group(1)
        add_result(PASS, "plugin.gd 版本", gd_version)

    versions = [v for v in (cfg_version, cpp_version, gd_version) if v]
    if len(set(versions)) > 1:
        add_result(
            WARN,
            "版本号一致性",
            "三处版本号不一致：plugin.cfg={} / cpp={} / gd={}".format(
                cfg_version, cpp_version, gd_version
            ),
        )


# ---------------------------------------------------------------------------
# 8. .gitattributes LFS 规则
# ---------------------------------------------------------------------------
def check_gitattributes():
    text = read_text(".gitattributes")
    if text is None:
        add_result(FAIL, ".gitattributes", "文件不存在，模型与二进制将直接进主历史")
        return

    required = ["*.onnx", "*.a", "*.lib", "*.so", "*.dylib", "*.dll", "*.wasm"]
    missing = [pattern for pattern in required if pattern not in text]
    if missing:
        add_result(FAIL, ".gitattributes", "缺少 LFS 规则：{}".format(", ".join(missing)))
    else:
        add_result(PASS, ".gitattributes", "已覆盖 {}".format(", ".join(required)))


# ---------------------------------------------------------------------------
# 9. 模型目录
# ---------------------------------------------------------------------------
def check_models():
    models_dir = os.path.join(ROOT, "models")
    if not os.path.isdir(models_dir):
        add_result(FAIL, "models/", "目录不存在")
        return

    add_result(PASS, "models/", "存在")

    default_model = os.path.join(
        models_dir, "3dspeaker_speech_campplus_sv_zh-cn_16k-common.onnx"
    )
    if os.path.isfile(default_model):
        size_mb = os.path.getsize(default_model) / (1024.0 * 1024.0)
        add_result(PASS, "CAM++ 模型权重", "存在，{:.1f} MB".format(size_mb))
    else:
        add_result(
            WARN,
            "CAM++ 模型权重",
            "尚未放置（里程碑 2 阶段正常，里程碑 4 前需放入 models/ 并记录 SHA256）",
        )

    manifest = os.path.join(models_dir, "MANIFEST.json")
    if os.path.isfile(manifest):
        add_result(PASS, "models/MANIFEST.json", "存在")
    else:
        add_result(WARN, "models/MANIFEST.json", "尚未创建（里程碑 6 提供）")


# ---------------------------------------------------------------------------
# 主流程
# ---------------------------------------------------------------------------
def main():
    verbose = "--verbose" in sys.argv

    print("=" * 74)
    print("Voiceprint 插件环境自检（里程碑 2）")
    print("仓库根目录：{}".format(ROOT))
    print("系统平台：{} / Python {}".format(sys.platform, sys.version.split()[0]))
    print("=" * 74)

    check_python()
    check_git()
    check_scons()
    check_compiler()
    check_godot_cpp()
    check_gdextension()
    check_sources_and_version()
    check_gitattributes()
    check_models()

    fail_count = 0
    warn_count = 0
    for level, name, detail in results:
        if level == FAIL:
            fail_count += 1
        elif level == WARN:
            warn_count += 1
        detail_text = " —— {}".format(detail) if (detail and (verbose or level != PASS)) else ""
        print("[{}] {}{}".format(level, name, detail_text))

    print("-" * 74)
    print("结果：PASS {} 项 / WARN {} 项 / FAIL {} 项".format(
        len(results) - fail_count - warn_count, warn_count, fail_count
    ))

    if fail_count == 0:
        print("下一步：按 README.md 的“各平台编译命令”执行 scons，")
        print("产物在 addons/voiceprint/bin/，复制到 addons/voiceprint/lib/<平台>/<架构>/ 后")
        print("用 Godot 4.7 打开 examples/minimal/minimal.tscn 验证。")
        return 0

    print("存在 FAIL 项，请先按上面的提示修复后再构建。")
    return 1


if __name__ == "__main__":
    sys.exit(main())
