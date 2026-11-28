#!/usr/bin/env python
# -*- coding: utf-8 -*-
"""
Voiceprint GDExtension 构建入口（里程碑 5：注册 / 验证 / 识别 + 本地声纹库）

用法示例：
    scons platform=linux target=release arch=x86_64 sherpa_onnx=yes
    scons platform=windows target=debug arch=x86_64 sherpa_onnx=yes
    scons platform=macos target=release arch=arm64 sherpa_onnx=yes
    scons platform=android target=release arch=arm64-v8a sherpa_onnx=yes

关键说明：
1. godot-cpp 没有 4.6 / 4.7 的 tagged release，必须用 master（v10），
   并通过 SCons 变量 api_version 声明引擎版本。
2. sherpa_onnx 默认 no：不链接推理库也能编译（embedding/注册/验证/识别会返回错误码 2104）。
   传 sherpa_onnx=yes 才定义 VOICEPRINT_WITH_SHERPA_ONNX 并链接 C API。
3. 可用参数覆盖路径：
     sherpa_root=thirdparty/sherpa-onnx     sherpa-onnx 解压根目录（含 sherpa-onnx/c-api/c-api.h）
     sherpa_lib_dir=<自定路径>               存放 libsherpa-onnx-c-api 与 libonnxruntime 的目录
   默认库目录为 <sherpa_root>/build/<platform>/<arch>。
4. 源码显式列出（SCons 的 Glob 默认不递归子目录）。
5. 产物输出到 addons/voiceprint/bin/（被 .gitignore 忽略），验收后复制到
   addons/voiceprint/lib/<平台>/<架构>/ 入库。
"""

import os

# ---------------------------------------------------------------------------
# 1. target 别名
# ---------------------------------------------------------------------------
TARGET_ALIAS = {
    "debug": "template_debug",
    "release": "template_release",
    "editor": "editor",
    "template_debug": "template_debug",
    "template_release": "template_release",
}

requested_target = ARGUMENTS.get("target", "template_debug")
resolved_target = TARGET_ALIAS.get(requested_target, "template_debug")

# ---------------------------------------------------------------------------
# 2. godot-cpp（api_version 必须显式声明）
# ---------------------------------------------------------------------------
env = SConscript(
    "thirdparty/godot-cpp/SConstruct",
    {"api_version": "4.7", "target": resolved_target},
)

# ---------------------------------------------------------------------------
# 3. 可选依赖：sherpa-onnx（Apache-2.0，内置 ONNX Runtime，MIT）
# ---------------------------------------------------------------------------
sherpa_onnx = ARGUMENTS.get("sherpa_onnx", "no")
sherpa_root = ARGUMENTS.get("sherpa_root", "thirdparty/sherpa-onnx")

env.Append(CPPPATH=["src/", "src/audio/", "src/speaker/"])

if sherpa_onnx == "yes":
    platform_key = env["platform"]
    arch_key = env.get("arch", "x86_64")
    default_lib_dir = os.path.join(sherpa_root, "build", platform_key, arch_key)
    sherpa_lib_dir = ARGUMENTS.get("sherpa_lib_dir", default_lib_dir)

    c_api_header = os.path.join(sherpa_root, "sherpa-onnx", "c-api", "c-api.h")
    if not os.path.isfile(c_api_header):
        Exit(
            "[voiceprint] 未找到 {}。请先把 sherpa-onnx 源码/预编译包放到 {}，"
            "或改用 sherpa_onnx=no 构建不含推理的版本。".format(c_api_header, sherpa_root)
        )

    env.Append(CPPPATH=[os.path.join(sherpa_root, "sherpa-onnx", "c-api")])
    env.Append(CPPDEFINES=["VOICEPRINT_WITH_SHERPA_ONNX"])
    env.Append(LIBPATH=[sherpa_lib_dir])
    env.Append(LIBS=["sherpa-onnx-c-api", "onnxruntime"])

    if env["platform"] == "windows":
        env.Append(LIBS=["ws2_32", "dbghelp", "ole32"])

    print("[voiceprint] sherpa-onnx 已启用：include={} libs={}".format(
        os.path.join(sherpa_root, "sherpa-onnx", "c-api"), sherpa_lib_dir))
else:
    print("[voiceprint] sherpa-onnx 未启用（sherpa_onnx=no），推理相关 API 将返回错误码 2104")

# ---------------------------------------------------------------------------
# 4. 源码
# ---------------------------------------------------------------------------
sources = [
    "src/voiceprint.cpp",
    "src/audio/resampler.cpp",
    "src/audio/frame_buffer.cpp",
    "src/audio/audio_pipeline.cpp",
    "src/audio/wav_loader.cpp",
    "src/speaker/speaker_embedder.cpp",
    "src/speaker/voice_store.cpp",
]

platform = env["platform"]
arch = env.get("arch", "x86_64")
godot_target = env["target"]

if godot_target == "template_debug":
    flavor = "debug"
elif godot_target == "template_release":
    flavor = "release"
else:
    flavor = "editor"

out_dir = os.path.join("addons", "voiceprint", "bin")
lib_name = "voiceprint"

if platform == "windows":
    final_name = "{}.windows.{}.{}.dll".format(lib_name, flavor, arch)
elif platform == "linux":
    final_name = "lib{}.linux.{}.{}.so".format(lib_name, flavor, arch)
elif platform == "macos":
    final_name = "lib{}.macos.{}.{}.dylib".format(lib_name, flavor, arch)
elif platform == "android":
    final_name = "lib{}.android.{}.{}.so".format(lib_name, flavor, arch)
else:
    final_name = "lib{}.{}.{}.{}".format(lib_name, platform, flavor, arch)

target_path = os.path.join(out_dir, final_name)

# ---------------------------------------------------------------------------
# 5. 构建
# ---------------------------------------------------------------------------
if platform == "ios":
    Exit("[voiceprint] iOS 产物需静态库 + Xcode 工程集成，当前阶段不产出，请改用桌面或 Android 平台。")

if platform == "web":
    Exit("[voiceprint] Web 产物需 emscripten 构建 wasm side module，当前阶段不产出。")

if platform == "macos":
    library = env.SharedLibrary(target=target_path, source=sources, SHLIBSUFFIX=".dylib")
else:
    library = env.SharedLibrary(target=target_path, source=sources)

Default(library)
