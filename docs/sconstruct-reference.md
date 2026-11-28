> 说明：本文件位于仓库根目录，文件名应为 `SConstruct`（无扩展名）。
> 由于文档工具限制，此处展示完整内容，落地时保存为 `res://SConstruct`。

```python
#!/usr/bin/env python
# -*- coding: utf-8 -*-
"""
Voiceprint GDExtension 构建入口（里程碑 2）

用法示例：
    scons platform=linux   target=debug   arch=x86_64
    scons platform=windows target=release arch=x86_64
    scons platform=macos   target=debug   arch=arm64
    scons platform=android target=release arch=arm64-v8a

关键说明：
1. godot-cpp 目前没有 4.6 / 4.7 的 tagged release，必须使用 master（v10）分支，
   并通过 SCons 变量 api_version 显式声明目标引擎版本，否则绑定集与 ABI 会不匹配。
2. target 兼容 debug / release 两种写法，内部映射为 godot-cpp 认识的
   template_debug / template_release；编辑其构建用 target=editor。
3. 本里程碑不链接 sherpa-onnx：sherpa_onnx 开关默认 no，仅预留，
   第 4 步接入模型时才改为 yes，并补充 CPPPATH / LIBS / LIBPATH。
4. 产物输出到 addons/voiceprint/bin/（被 .gitignore 忽略）；
   验收后再复制到 addons/voiceprint/lib/<平台>/<架构>/ 入库。
"""

import os

# ---------------------------------------------------------------------------
# 1. 解析命令行的 target 别名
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
# 2. 载入 godot-cpp，显式声明 api_version = 4.7
#    （入口固定为 thirdparty/godot-cpp，见 README 的子模块初始化命令）
# ---------------------------------------------------------------------------
env = SConscript(
    "thirdparty/godot-cpp/SConstruct",
    {"api_version": "4.7", "target": resolved_target},
)

# ---------------------------------------------------------------------------
# 3. 可选：sherpa-onnx（里程碑 4 才启用）
# ---------------------------------------------------------------------------
sherpa_onnx = ARGUMENTS.get("sherpa_onnx", "no")

env.Append(CPPPATH=["src/"])

if sherpa_onnx == "yes":
    # 里程碑 4 打开这里：
    # env.Append(CPPPATH=["thirdparty/sherpa-onnx/sherpa-onnx/c-api"])
    # env.Append(LIBPATH=["thirdparty/sherpa-onnx/build/" + env["platform"] + "/" + env["arch"]])
    # env.Append(LIBS=["sherpa-onnx-c-api", "onnxruntime"])
    pass

# ---------------------------------------------------------------------------
# 4. 源码与产物命名
# ---------------------------------------------------------------------------
sources = Glob("src/*.cpp")

platform = env["platform"]          # windows / linux / macos / android
arch = env.get("arch", "x86_64")    # x86_64 / arm64 / arm64-v8a / armeabi-v7a ...
godot_target = env["target"]        # template_debug / template_release / editor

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
    # web / ios 本里程碑不产出，走到这里说明用错了平台
    final_name = "lib{}.{}.{}.{}".format(lib_name, platform, flavor, arch)

target_path = os.path.join(out_dir, final_name)

# ---------------------------------------------------------------------------
# 5. 构建
# ---------------------------------------------------------------------------
if platform == "macos":
    # macOS 上 Godot 可加载 .dylib；导出到 .app 时需随包分发并签名
    library = env.SharedLibrary(target=target_path, source=sources, SHLIBSUFFIX=".dylib")
elif platform == "ios":
    # iOS 必须静态链接，里程碑 3 之后单独处理，这里显式报错避免误产出动态库
    print("[voiceprint] iOS 产物需静态库 + Xcode 工程集成，本里程碑不产出，请改用 --platform=ios 之外的平台。")
    library = []
else:
    library = env.SharedLibrary(target=target_path, source=sources)

Default(library)
```

需要查证：`api_version` 变量在 godot-cpp master 中的确切名称与取值范围，见
`thirdparty/godot-cpp/tools/godotcpp.py` 中的参数定义，或
https://github.com/godotengine/godot-cpp 的 README「Using godot-cpp as a submodule」一节。
