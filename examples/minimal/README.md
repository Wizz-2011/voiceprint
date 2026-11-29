# examples/minimal —— 里程碑 2 验证场景

用途：证明 C++ 节点 `Voiceprint` 已被 Godot 正确注册，并且 GDScript 可以实例化它、
读取属性、调用占位方法。

## 场景结构

```
Node2D（挂 minimal.gd）
├── voiceprint      （类型 Voiceprint，默认节点名 voiceprint）
└── UI              （Control，铺满视口）
    ├── ProbeButton （Button：调用占位方法）
    ├── ClearButton （Button：清空日志）
    └── LogLabel    （Label：显示调用结果）
```

## 运行前必须完成的准备

1. 编译对应平台的 GDExtension 库（见根目录 `README.md`）。
2. 把产物复制到 `addons/voiceprint/lib/<平台>/<架构>/`。
3. 用 Godot 4.7 打开项目并启用 `addons/voiceprint` 插件。

未编译时打开本场景，`voiceprint` 节点会显示为失效节点，`minimal.gd` 会在 Label 上提示
“ClassDB 中是否存在 Voiceprint 类：false”，这是预期行为。

## 验证判据

- 点击「调用占位方法」后，Label 出现以下内容（顺序不限）：
  - `get_ready_state() = false`
  - `Voiceprint v0.1.0`
  - `model_path = res://models/3dspeaker_speech_campplus_sv_zh-cn_16k-common.onnx`
  - `threshold = 0.600（初始占位值，最终以校准脚本结果为准）`
  - `sample_rate = 16000`
- 「输出」面板出现 `[Voiceprint] v0.1.0 节点进入场景树 | Godot 4.7.x-stable | ...`
- 选中 `voiceprint` 节点，检查器显示 `model_path` / `threshold` / `sample_rate` 三个属性。
