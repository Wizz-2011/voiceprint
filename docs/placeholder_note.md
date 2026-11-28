# Git LFS 与仓库体积说明（里程碑 2 补充）

本文件补充说明根目录 `.gitattributes` 的规则来源与仓库体积构成。

## 为什么 LFS 规则要覆盖二进制产物

仓库体积主要来自两处：

1. 各平台的预编译 GDExtension 库（静态链接 sherpa-onnx 与 ONNX Runtime）
2. 声纹模型权重（CAM++ ONNX）

只跟踪 `*.onnx` / `*.bin` 是不够的——桌面三平台与 Android 的库文件才是体积主轴，
每增加一个平台 / 架构就多一份。

## 当前跟踪规则

```
*.onnx  *.bin  *.ort  *.pt  *.safetensors
*.a  *.lib  *.so  *.dylib  *.dll  *.wasm  *.xcframework/**
*.wav
```

## 体积预估（精确值在里程碑 4 实测后回填）

| 内容 | 预估 | 说明 |
| --- | --- | --- |
| sherpa-onnx 静态库（含 ORT）单平台 | 10–40 MB | 视是否裁剪、是否开 SIMD |
| CAM++ ONNX 权重 fp32 | 25–30 MB | 单文件，各平台共用 |
| 示例音频与文档 | < 1 MB | 不必进 LFS（当前规则仍包含 `*.wav`，可按需移除） |

## 拉取方式

```bash
git lfs install
git lfs pull
```

## 为什么构建产物先落在 addons/voiceprint/bin/

`addons/voiceprint/bin/` 被 `.gitignore` 忽略，避免把本机调试二进制提交进仓库；
只有经过验收的 release 产物才复制到 `addons/voiceprint/lib/<平台>/<架构>/` 入库，
并因此进入 LFS。这样既保证仓库可分发，也避免主历史被反复构建的二进制污染。
