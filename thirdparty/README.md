# thirdparty/ —— 第三方源码目录

本目录存放**源码级**第三方依赖。所有进入本目录的依赖必须满足：
完全开源、允许商用、许可证明确（详见 `docs/voiceprint-step1-selection.md`）。

## godot-cpp（必须，按子模块管理）

- 来源：https://github.com/godotengine/godot-cpp
- 许可证：MIT
- 版本要求：**master 分支（v10 版本线）**。godot-cpp 目前没有 4.6 / 4.7 的 tagged release，
  因此不能用 tag 检出；引擎版本通过 SCons 变量 `api_version` 声明：

```python
env = SConscript("thirdparty/godot-cpp/SConstruct", {"api_version": "4.7"})
```

初始化：

```bash
git submodule update --init --recursive
```

## sherpa-onnx（里程碑 4 加入，本里程碑不需要）

- 来源：https://github.com/k2-fsa/sherpa-onnx
- 许可证：Apache-2.0（内部集成 ONNX Runtime，MIT）
- 用法：解压源码或预编译包到 `thirdparty/sherpa-onnx/`，然后在构建时打开开关：

```bash
scons platform=linux target=release arch=x86_64 sherpa_onnx=yes
```

对应 `SConstruct` 中 `if sherpa_onnx == "yes":` 分支里的三行注释（CPPPATH / LIBPATH / LIBS）
需按实际目录结构取消注释。

> 本目录下的源码体积较大，若决定纳入版本控制，请把 `*.a`、`*.lib`、`*.so`、`*.dylib`
> 等二进制交给 Git LFS（已在根目录 `.gitattributes` 配置）。
