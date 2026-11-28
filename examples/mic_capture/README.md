# examples/mic_capture —— 里程碑 3 验证场景

验证链路：麦克风 → AudioStreamMicrophone → AudioEffectCapture → 下混单声道 →
重采样 16 kHz → 分帧（400/160）→ 能量 VAD 统计 → 导出 16 kHz WAV。

## 场景结构

```
Node2D（挂 mic_capture.gd）
├── voiceprint     （类型 Voiceprint）
└── UI             （Control，铺满视口）
    ├── StartButton  开始采集
    ├── StopButton   停止采集
    ├── ExportButton 导出 WAV（16 kHz）
    ├── StatusLabel  实时状态（采样率、时长、分帧、VAD）
    └── LogLabel     事件日志（含错误码与导出路径）
```

## 前置条件

1. 已编译对应平台的 GDExtension 库，并复制到 `addons/voiceprint/lib/<平台>/<架构>/`；
2. 项目设置 → 音频 → 驱动 → **启用输入**（`audio/driver/enable_input`），改完重启项目；
3. 移动端还需系统麦克风权限（Android `RECORD_AUDIO`，里程碑 6 补齐）。

## 操作与判据

| 操作 | 预期结果 |
| --- | --- |
| 打开场景 | 日志显示 `voiceprint 节点已就绪`，并打印 `get_input_enabled` 的值 |
| 点「开始采集」 | 日志 `start_capture 成功（错误码 0）`；控制台打印源采样率与目标 16 kHz |
| 对着麦克风说话 | `已录时长` 持续增长；`VAD 语音帧 / 总帧数` 随说话起伏；`16 kHz 样本` 约为源样本的 0.363 倍（44100→16000） |
| 点「停止采集」 | 状态变为 `已停止` |
| 点「导出 WAV」 | 日志给出 `user://voiceprint_capture_<时间戳>.wav` 的绝对路径 |
| 播放导出的 WAV | 16 kHz 单声道；音调正常、无金属声/变调、无块间断裂 |

## 常见错误

| 错误码 | 含义 | 处理方式 |
| --- | --- | --- |
| 1102 | 未启用音频输入 | 打开 `audio/driver/enable_input` 并重启项目 |
| 1101 | 重复启动采集 | 先 `stop_capture()` |
| 9101 | 平台不支持 | 运行在 Web 导出上；改用桌面或离线 WAV 分析 |
| 1105 | 创建播放器失败 | 确认节点已在场景树中再调用 `start_capture()` |

## 关于导出的 WAV

- 格式：PCM16、单声道、16000 Hz，由脚本用 `AudioStreamWAV.save_to_wav()` 写出；
- 路径 `user://` 在 Windows 下通常是 `%APPDATA%\Godot\app_userdata\<项目名>\`，
  macOS 为 `~/Library/Application Support/Godot/app_userdata/<项目名>/`；
- 累计上限 60 秒（C++ 侧 `MAX_RECORD_SECONDS`），超出部分丢弃。
