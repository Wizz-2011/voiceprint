# 里程碑 5：注册 / 验证 / 识别 API 与本地声纹库

> 状态：代码已落地，需本机编译 + 模型就绪后实跑
> 相关代码：`src/speaker/voice_store.*`、`src/voiceprint.cpp`、`examples/enroll_verify/`、`tools/calibrate_threshold.py`

---

## 1. API 一览

所有推理接口都是**异步**的：调用立即返回错误码（0 = 任务已提交），
真正的结果通过信号 + `get_last_*_result()` 获取。

| 方法 | 说明 | 返回 |
| --- | --- | --- |
| `enroll(speaker_id, audio = null)` | 注册/追加模板；`audio` 为空时用麦克风已采集的音频 | 错误码 |
| `enroll_from_wav(speaker_id, wav_path)` | 从 WAV 文件注册（无麦克风时用） | 错误码 |
| `verify(speaker_id, audio = null)` | 验证是否是该说话人 | 错误码 |
| `verify_from_wav(speaker_id, wav_path)` | 同上，输入为 WAV | 错误码 |
| `identify(audio = null)` | 闭集识别，阈值外返回 `"unknown"` | 错误码 |
| `identify_from_wav(wav_path)` | 同上，输入为 WAV | 错误码 |
| `remove_speaker(speaker_id)` | 删除某人的所有模板并落盘 | bool |
| `list_speakers()` | 返回 `Array[Dictionary]`（id / 模板数 / 时间戳 / 维度） | Array |
| `clear_all()` | 清空内存 + **删除本地文件** | bool |
| `get_speaker_count()` | 已注册人数 | int |
| `get_store_info()` | 库路径、是否加载、维度、模型版本、文件是否存在 | Dictionary |
| `get_last_enroll_result()` | 最近一次注册结果 | Dictionary |
| `get_last_verify_result()` | 最近一次验证结果 | Dictionary |
| `get_last_identify_result()` | 最近一次识别结果 | Dictionary |

信号：

| 信号 | 参数 |
| --- | --- |
| `enrollment_finished` | `speaker_id: String, ok: bool` |
| `verification_finished` | `speaker_id: String, score: float, ok: bool` |
| `identification_finished` | `speaker_id: String, score: float` |
| `embedding_finished` | `embedding: PackedFloat32Array, source: String`（里程碑 4 保留） |
| `error_occurred` | `code: int, message: String` |

`get_last_verify_result()` 字段：`speaker_id`、`score`、`ok`、`found`、`threshold`、`code`。
`get_last_identify_result()` 字段：`speaker_id`（阈值外为 `"unknown"`）、`score`、
`ok`、`best_candidate`、`threshold`、`speaker_count`。

### 关于 `audio` 参数

- `null` → 使用麦克风当前累计的 16 kHz 音频（需先 `start_capture()` 录一段）；
- `AudioStreamWAV` → 直接解码 8/16 bit PCM，非 16 kHz 会自动重采样；
- 其他 `AudioStream` 类型 → 返回 `9101`，请改用 `*_from_wav(path)`。

这样设计的原因：Godot 的通用 `AudioStream` 取 PCM 需要临时播放并抓总线，
在无音频设备的服务器/CI 上不可用；WAV 直读更稳，也更适合离线验证。

---

## 2. 本地存储

默认路径：`user://voiceprint_store.vpdb`（属性 `store_path` 可改）。

二进制格式（`voice_store.h` 有完整字段说明）：

```
magic "VPDB" | version u32 | embedding_dim u32 | model_version(str)
speaker_count u32
  每个 speaker: id(str) | template_count u32 | created_at_ms i64 | updated_at_ms i64
                每个模板: dim × float32（原始 embedding，未归一化）
```

要点：

- **字段齐全**：`speaker_id`、`embedding`、模型版本、创建/更新时间；
- **维度一致性**：文件头记录 `embedding_dim`，加载时与当前模型维度比对，不一致返回
  `3101` 并提示换模型或 `clear_all()` 重建；`enroll` 时维度不符返回 `2103`；
- **中心向量**：每次注册把新模板追加进该说话人（最多 5 条，超出丢最旧），
  `center = 模板平均后 L2 归一化`，匹配时用 center 与查询向量算余弦；
- **为什么用二进制**：不依赖 C++ 侧 JSON 解析器、体积小、不易被随手编辑；
  人工查看用 `list_speakers()`。

---

## 3. 相似度与阈值

- 相似度：余弦相似度（内部做归一化，维度不同返回 0）；
- `verify`：`score = cos(center, query)`，`ok = found && score >= threshold`；
- `identify`：取所有人 center 中最高分；`score >= threshold` 才返回该 id，否则返回 `"unknown"`
  （`best_candidate` 字段仍给出最高候选，便于调试）；
- `threshold` 默认 `0.60` —— **初始占位值**。CAM++ 阈值在不同来源差异极大
  （模型卡约 0.31、公开实测 0.2~0.3、部分脚本用 0.6），必须用你自己的录音校准：

```bash
# 1. 用 examples/enroll_verify 收集 positive / negative 分数，写入 scores.json
#    格式：{"positive": [...], "negative": [...]}
python tools/calibrate_threshold.py scores.json --max-far 0.01
# 输出 EER 工作点与"偏安全侧"阈值，把选定值写进节点 threshold 属性
```

样本量建议：positive / negative 各 ≥ 30 条，覆盖不同麦克风与环境。

---

## 4. 线程模型

```
主线程  enroll()/verify()/identify()
          ├─ 参数校验（id 空、模型未加载、任务占用）
          ├─ 取音频：WAV 解析 / AudioStreamWAV 解码 / 麦克风缓存（毫秒级）
          └─ 提交任务 → 立即返回 0

工作线程  仅做 embedder->compute(...)（唯一耗时环节）
          └─ call_deferred("_on_embedding_job_finished")

主线程    join 线程 → 分派结果
          ├─ JOB_ENROLL：归一化 → store.enroll（保存原始向量）→ save → enrollment_finished
          ├─ JOB_VERIFY：store.similarity_to_speaker → 与 threshold 比较 → verification_finished
          └─ JOB_IDENTIFY：store.find_best → 阈值判定 unknown → identification_finished
```

- 相似度计算与文件写入都在主线程（`VoiceStore` 非线程安全），耗时是微秒级；
- 同一时刻只允许一个任务，重复提交返回 `2105`；
- 目标延迟：**按键说话 → 停止采集 → 提交 → 信号返回**，整体在 1 秒内
  （推理通常几十毫秒，其余是音频采集收尾与一帧调度）。

---

## 5. 隐私与删除

- 声纹只写入本机 `user://`，代码里没有任何网络请求；
- `remove_speaker(id)`：删除该说话人全部模板并立即落盘；
- `clear_all()`：清空内存并**删除 `store_path` 指向的文件**；
- 示例场景 `examples/enroll_verify` 在注册前强制勾选"知情同意"，未勾选直接中止；
- 集成建议：产品内提供"删除我的声纹"入口，并在采集前展示用途与存储位置。

---

## 6. 错误码（本里程碑相关）

| 码 | 含义 | 触发 |
| --- | --- | --- |
| 3101 | 声纹库读取失败 | 文件损坏、维度与当前模型不一致 |
| 3102 | 声纹库写入失败 | user:// 不可写 |
| 3105 | speaker_id 非法 | 传入空字符串/空格 |
| 3104 | speaker_id 不存在 | verify 未注册的 id |
| 2103 | embedding 维度不一致 | 换模型后仍需用旧库 |
| 2105 | 任务占用 | 上一个任务未结束 |
| 2102 | 模型未加载 | 未调用 load_model() |
| 1108 | 音频过短 | < 0.25 秒（MIN_EMBEDDING_SAMPLES=4000） |
| 9101 | audio 参数类型不支持 | 传了非 AudioStreamWAV |

---

## 7. 验证步骤

前置：模型已加载（`load_model()` 返回 0），`sherpa_onnx=yes` 构建。

1. 打开 `examples/enroll_verify/enroll_verify.tscn`；
2. 点「加载模型」→ 日志 `[OK] 模型加载成功，维度 = 192`；
3. 勾选知情同意，填 `alice`，点「开始采集」，说 2~3 秒，点「停止采集」；
4. 点「注册（麦克风）」→ 日志 `[OK] enrollment_finished：alice | 维度 192`；
   状态区"已注册人数"变 1；
5. 再说一句话，点「验证（麦克风）」→ 日志给出 `score=0.xx`、
   `[PASS]/[FAIL]`（同人应 PASS，若 FAIL 说明阈值需校准）；
6. 点「识别（麦克风）」→ 返回 `alice` 或 `unknown`（后者说明分数低于阈值）；
7. 注册第二个人 `bob`，再识别，观察是否分得开；
8. 点「列出已注册」→ 打印出 id / 模板数 / 时间戳；
9. 点「删除该说话人」后重新「列出」→ 该 id 消失；
10. 点「清空全部」→ `user://voiceprint_store.vpdb` 被删除（`get_store_info().file_exists == false`）。

无麦克风环境：把 WAV 路径填进输入框，用「注册（WAV）」「验证（WAV）」「识别（WAV）」走同样流程。

---

## 8. 已知限制

- **闭集识别**：只在已注册集合中找最相似者，库为空时 `identify` 返回 `unknown`、score 0；
- **每库单���型**：声纹库绑定一个模型的维度；换模型必须 `clear_all()` 重建（维度不同直接拒绝加载）；
- **模板上限**：每人最多 5 条模板，超出丢最旧；
- **audio 参数**只支持 `AudioStreamWAV`，其它流类型需先落盘成 WAV 或走麦克风；
- **未在本机实测**：当前环境无 C++ 工具链与模型，编译与推理需在你的机器上跑；
- **阈值**：默认 0.60 仅为占位值，务必用 `tools/calibrate_threshold.py` 校准后再用于生产。
