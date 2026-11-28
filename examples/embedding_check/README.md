# examples/embedding_check —— 里程碑 4 验证场景

验证链路：离线 WAV → 自解析 RIFF/WAVE → 下混单声道 → 重采样 16 kHz →
sherpa-onnx SpeakerEmbeddingExtractor → 192 维 embedding。

## 场景结构

```
Node2D（挂 embedding_check.gd）
├── voiceprint              （类型 Voiceprint）
└── UI                      （Control）
    ├── ModelPathEdit       模型路径（默认 res://models/3dspeaker_...onnx）
    ├── LoadModelButton     加载模型
    ├── WavPathEdit         待测 WAV 路径
    ├── PickWavButton       打开文件对话框
    ├── ComputeButton       提交异步推理
    ├── StatusLabel         后端/模型/维度/任务状态
    ├── LogLabel            事件日志（含耗时、L2、前 8 个分量）
    └── FileDialog          选择 WAV
```

## 前置条件

1. 已用 `sherpa_onnx=yes` 编译，并把库复制到 `addons/voiceprint/lib/<平台>/<架构>/`；
2. 已运行 `python tools/fetch_models.py` 下载模型并回填 SHA256；
3. `python tools/verify_models.py --strict` 返回 0。

## 判据

| 操作 | 预期 |
| --- | --- |
| 打开场景 | 日志打印"后端已编译：true"与模型真实路径 |
| 点「加载模型」 | `[OK] 模型加载成功，embedding 维度 = 192` |
| 选一段 ≥1 秒真人语音 WAV，点「计算 embedding」 | 维度 192、耗时若干 ms、L2 非 0、前 8 个分量有正负 |
| 再点一次 | 日志给出与上一次的余弦相似度，应 ≥ 0.999 |
| 换另一个人的 WAV | 两次结果之间的相似度明显更低（阈值校准依据） |

## 常见错误

| 码 | 含义 | 处理 |
| --- | --- | --- |
| 2104 | 未链接 sherpa-onnx | 用 `scons ... sherpa_onnx=yes` 重新编译 |
| 2101 | 模型不存在 | 跑 `tools/fetch_models.py` |
| 2102 | 模型加载失败 | 检查模型完整性与架构匹配 |
| 1109 | WAV 解析失败 | 只用 PCM/float 的 WAV；MP3/OGG 需先转码 |
| 1108 | 音频过短 | 提供 ≥1 秒语音 |
| 2105 | 任务占用 | 等上一次推理结束 |
