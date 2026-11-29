# addons/voiceprint/lib —— 预编译库放置目录

本目录用于存放**需要入库**（随仓库分发）的预编译 GDExtension 库。
构建产物默认输出到 `addons/voiceprint/bin/`（被 `.gitignore` 忽略），验收后由
`tools/publish_libs.py`（里程碑 6 提供）或手工复制到本目录对应位置。

## 目录约定

| 路径 | 平台 | 文件名 |
| --- | --- | --- |
| `windows/x86_64/` | Windows x86_64 | `voiceprint.windows.debug.x86_64.dll` / `voiceprint.windows.release.x86_64.dll` |
| `linux/x86_64/` | Linux x86_64 | `libvoiceprint.linux.debug.x86_64.so` / `libvoiceprint.linux.release.x86_64.so` |
| `macos/arm64/` | macOS Apple Silicon | `libvoiceprint.macos.debug.arm64.dylib` / `libvoiceprint.macos.release.arm64.dylib` |
| `macos/x86_64/` | macOS Intel | `libvoiceprint.macos.debug.x86_64.dylib` / `libvoiceprint.macos.release.x86_64.dylib` |
| `android/arm64-v8a/` | Android 64 位 ARM | `libvoiceprint.android.debug.arm64-v8a.so` / `.release.` 同规则 |
| `android/armeabi-v7a/` | Android 32 位 ARM | `libvoiceprint.android.debug.armeabi-v7a.so` |
| `android/x86_64/` | Android 模拟器 | `libvoiceprint.android.debug.x86_64.so` |
| `ios/` | iOS（**本里程碑不产出**） | 静态库 / `.xcframework`，占位 |
| `web/` | Web（**本里程碑不产出**） | `.wasm` side module，占位 |

## 与 .gdextension 的对应关系

路径必须与 `addons/voiceprint/voiceprint.gdextension` 中 `[libraries]` 段完全一致，
否则 Godot 启动时会报 “Can't open dynamic library”。

## 体积与 LFS

本目录下的 `*.dll`、`*.so`、`*.dylib`、`*.wasm`、`*.xcframework/**` 均被 `.gitattributes`
标记为 Git LFS 对象。发布前请确认 `git lfs status` 显示这些文件为 LFS 指针。
