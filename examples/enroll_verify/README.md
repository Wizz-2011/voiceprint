# examples/enroll_verify —— 里程碑 5 验证场景

覆盖：注册（麦克风 / WAV）、验证、识别、删除、列出、清空，以及**知情同意**前置校验。

## 场景结构

```
Node2D（挂 enroll_verify.gd）
├── voiceprint                 （类型 Voiceprint）
└── UI                         （Control）
    ├── SpeakerIdEdit          speaker_id 输入
    ├── ConsentCheck           知情同意勾选（注册前必须勾选）
    ├── WavPathEdit            可选：WAV 路径（留空则用麦克风已采集数据）
    ├── LoadModelButton        加载模型
    ├── Start/StopCaptureButton 采集控制
    ├── Enroll/Verify/IdentifyButton        麦克风路径
    ├── Enroll/Verify/IdentifyFromWavButton WAV 路径
    ├── RemoveButton / ListButton / ClearAllButton
    ├── StatusLabel            模型/采集/库/阈值状态
    └── LogLabel               事件日志
```

## 判据

| 操作 | 预期 |
| --- | --- |
| 加载模型 | `[OK] 模型加载成功，维度 = 192` |
| 未勾选同意就点「注册」 | 日志提示必须先勾选同意，**不会**发出注册任务 |
| 采集 2~3 秒后注册 alice | `[OK] enrollment_finished：alice`，已注册人数 +1 |
| 再说一句后验证 alice | 日志给出 `score`、`[PASS]/[FAIL]`、`found=true` |
| 识别 | 返回 `alice`（分数 ≥ 阈值）或 `unknown`（低于阈值，仍显示 best_candidate） |
| 注册 bob 后再识别 | 两人分数可区分 |
| 列出已注册 | 打印 id / 模板数 / 创建时间 |
| 删除 alice | 返回 true，列表里消失 |
| 清空全部 | 文件被删除，`get_store_info().file_exists == false` |

## 注意

- 声纹是生物识别数据：本示例只写入本机 `user://voiceprint_store.vpdb`，不联网；
- 阈值默认 0.60 是占位值，请用 `tools/calibrate_threshold.py` 在自有录音上校准；
- 换模型（维度变化）后必须「清空全部」再重建库，否则加载会返回 3101。
