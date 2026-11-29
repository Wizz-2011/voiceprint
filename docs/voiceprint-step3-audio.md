# 里程碑 3：音频采集与重采样到 16 kHz 单声道

> 状态：已交付（桌面端路径）
> 相关代码：`src/audio/`、`src/voiceprint.cpp`、`examples/mic_capture/`

---

## 1. 采集链路

```
麦克风设备
  └─ AudioStreamMicrophone（AudioStream 资源）
       └─ AudioStreamPlayer（bus = "VoiceprintCapture"）
            └─ AudioEffectCapture（挂在该总线上，环形缓冲 2 s）
                 └─ 主线程每帧 Voiceprint::_process → AudioPipeline::pump()
                      ├─ 下混单声道 (L+R)/2
                      ├─ 重采样 源率 → 16 kHz（多相 Kaiser sinc）
                      ├─ 分帧 400 / 160（25 ms 窗 / 10 ms 移）
                      └─ 能量 VAD 统计（不丢数据）
```

必须满足的前置条件：

- `ProjectSettings` 中 `audio/driver/enable_input = true`（项目设置 → 音频 → 启用输入）。
  该开关在音频驱动初始化时读取，**运行期修改无效，需要重启项目**。
- 移动端还需系统的麦克风权限（Android 的 `RECORD_AUDIO`、iOS 的 `NSMicrophoneUsageDescription`），
  权限申请在里程碑 6 的导出配置里补齐；桌面上通常无需显式申请。

---

## 2. 为什么用「AudioStreamPlayer + AudioStreamMicrophone」而不是直接读设备

Godot 4 没有暴露「直接读取输入 PCM」的 API。官方推荐做法就是
`AudioStreamMicrophone` 播放 + `AudioEffectCapture` 抓总线数据：

- `AudioEffectCapture.get_buffer(frames)` 返回 `PackedVector2Array`（每帧 L/R 两路）；
- `get_frames_available()` 告诉你当前环形缓冲里有多少帧可读；
- 缓冲长度用 `set_buffer_length(2.0)` 设为 2 秒，容忍主线程偶发卡顿而不丢数据。

代价是采集数据会经过一次音频混音回调，延迟约一个音频缓冲（几十毫秒），
对「按键说话后 1 秒内出结果」的目标完全够用。

---

## 3. 采样率不一致时怎么处理

`AudioEffectCapture` 拿到的采样率是 **AudioServer 的 mix_rate**（默认 44100，可在项目设置
`audio/driver/mix_rate` 修改），而不是设备的物理采样率，也不一定是 16 kHz。

处理方式：

1. 启动采集时读取 `AudioServer.get_mix_rate()` 作为源采样率；
2. 用 `Resampler` 做一次 源率 → 16 kHz 的转换，再做分帧；
3. 若源率恰好是 16000，`step = 1.0`、相位恒为 0，等效于一个 16 抽头低通（延迟 7 个样本），
   对声纹特征影响可忽略。若实测发现这层多余滤波有影响，可后续加直通快路径。
4. 若需要单独查询「输入设备」的采样率，`AudioServer.get_input_mix_rate()` 的可用性**需查证**：
   查证方法 = 在 Godot 4.7 编辑器脚本里执行 `print(AudioServer.get_input_mix_rate())`，
   或在 docs 页面搜索该成员。当前实现只用 `get_mix_rate()` 兜底。

### 重采样器实现要点

- 多相结构：32 相位 × 16 抽头，Kaiser 窗（β=8.6，约 60 dB 阻带衰减）；
- 降采样时截止频率压到目标奈奎斯特的 94%，避免 8 kHz 以上混叠污染 fbank 特征；
- 每个相位单独归一化，保证直流增益为 1，避免逐相位音量起伏；
- 跨块连续：内部保留 16 个历史样本，流式处理不产生块间咔哒声。

为什么不用线性插值：44.1 kHz → 16 kHz 的线性插值在 8 kHz 以上产生明显混叠，
声纹模型的高频 fbank 会被污染，直接影响 embedding 稳定性。

---

## 4. 分帧参数

| 参数 | 值 | 说明 |
| --- | --- | --- |
| 采样率 | 16000 Hz | CAM++ 模型要求 |
| 帧长 | 400 样本（25 ms） | 与 Kaldi 风格 fbank 常用配置一致 |
| 帧移 | 160 样本（10 ms） | 同上 |
| VAD | 能量门限 9 dB（相对自适应噪声底） | 仅统计语音占比，本里程碑不裁剪 |

里程碑 4 把帧送进 sherpa-onnx 时不需要重新切帧；也可以直接把整段 16 kHz 波形交给
`SpeakerEmbeddingExtractor`（其内部会做 fbank），届时帧缓冲只用于 VAD 与分段。

---

## 5. 线程模型

- 本里程碑：取帧、下混、重采样、分帧、VAD 全部在**主线程** `_process` 中完成，
  单次处理量 = 一个音频缓冲（通常 256~1024 帧），耗时在微秒到亚毫秒级。
- 里程碑 4：模型推理移到 `WorkerThreadPool` 或独立 `std::thread`，
  结果通过 `call_deferred` 回主线程再 `emit_signal`，**绝不在音频/工作线程里碰场景树**。
- 单帧内最多消费 `MAX_FRAMES_PER_PUMP = 8192` 个源帧，避免一次卡顿后 backlog 造成更大卡顿。

---

## 6. 错误码（本里程碑相关）

| 码 | 含义 | 常见原因 |
| --- | --- | --- |
| 0 | OK | — |
| 1101 | 采集已在运行 | 重复调用 `start_capture()` |
| 1102 | 未启用音频输入 | `audio/driver/enable_input` 为 false |
| 1103 | 创建音频总线失败 | AudioServer 不可用 |
| 1104 | 创建 AudioEffectCapture 失败 | 总线效果添加失败 |
| 1105 | 创建 AudioStreamPlayer 失败 | 节点不在场景树中调用 |
| 1106 | 采集未运行 | 未启动就 `stop_capture()` |
| 9101 | 平台不支持 | Web 上调用实时麦克风 |
| 9102 | 功能未实现 | 里程碑 4/5 才有的能力 |

GDScript 侧：

```gdscript
var code: int = voiceprint.start_capture()
if code != 0:
    print("失败：", code, " ", voiceprint.get_last_error_message())
```

---

## 7. `get_capture_stats()` 返回字段

| 字段 | 类型 | 说明 |
| --- | --- | --- |
| `running` | bool | 是否正在采集 |
| `bus_name` / `bus_index` | String / int | 采集总线 |
| `source_sample_rate` | float | 源采样率（mix_rate） |
| `target_sample_rate` | int | 目标采样率（默认 16000） |
| `resample_step` | float | 源/目标比值 |
| `total_source_samples` | int | 累计处理的源样本数 |
| `total_target_samples` | int | 累计产出的 16 kHz 样本数 |
| `recorded_samples` / `recorded_seconds` | int / float | 当前可导出的样本与时长（上限 60 s） |
| `frame_length` / `hop_length` | int | 分帧参数 |
| `pending_samples` | int | 未凑满一帧的残余样本 |
| `vad_total_frames` / `vad_speech_frames` | int | VAD 统计 |
| `vad_speech_ratio` | float | 语音帧占比（0~1） |
| `vad_threshold_db` | float | VAD 相对门限 |
| `mix_rate` / `input_device` | float / String | 音频服务器信息 |
| `plugin_version` / `last_error` / `vad_enabled` | String / int / bool | 插件状态 |

---

## 8. 验证方法（桌面端）

1. 项目设置 → 音频 → 启用输入（`audio/driver/enable_input`），重启项目；
2. 打开 `examples/mic_capture/mic_capture.tscn`；
3. 点「开始采集」，对麦克风说话：
   - 状态标签显示 `采样率：源 44100 Hz → 目标 16000 Hz`；
   - `已录时长` 与 `16 kHz 样本` 持续增长，比例应为 16000/44100 ≈ 0.363；
   - `VAD 语音帧 / 总帧数` 随说话起伏；
4. 点「停止采集」→「导出 WAV」，得到 `user://voiceprint_capture_*.wav`；
5. 用播放器打开该 WAV：应为 16 kHz 单声道、音调正常、无金属声/变调；
   若听起来发闷但正常，属于 sinc 低通的正常表现。

> 若日志出现错误码 1102，说明 `enable_input` 没开；若为 9101，说明运行在 Web 导出上。

---

## 9. 已知限制

- **Web**：实时麦克风路径直接返回 `PLATFORM_UNSUPPORTED`，按里程碑 1 的降级方案走离线 WAV 分析。
- **iOS**：`AudioEffectCapture` 在本里程碑未在真机验证，标注「待实测」；文档只保证可编译。
- **Android**：需要 `RECORD_AUDIO` 运行时权限，尚未在示例中申请（里程碑 6 补齐）。
- **采样率**：若系统 mix_rate 不是常见值（如 22050、96000），重采样仍正确工作，
  但 `source_sample_rate` 会如实反映，用于排查。
- **累计上限**：`MAX_RECORD_SECONDS = 60` 秒，超出部分丢弃（仅影响导出，不影响 VAD 统计）。
