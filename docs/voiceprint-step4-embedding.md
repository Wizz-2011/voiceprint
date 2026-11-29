# 里程碑 4：接入 sherpa-onnx，离线 WAV 跑通 192 维 embedding

> 状态：代码已落地，**需在本机编译并下载模型后才能实跑**
> 相关代码：`src/speaker/`、`src/audio/wav_loader.*`、`src/voiceprint.cpp`、`examples/embedding_check/`

---

## 1. 依赖固定方式

| 依赖 | 固定方式 | 说明 |
| --- | --- | --- |
| sherpa-onnx | 按 upstream release tag 固定（建议 v1.13.x；本文档写作时上游已有 v2.0.x 的 `c-api.h`） | 头文件取自 `<sherpa_root>/sherpa-onnx/c-api/c-api.h`，函数签名已按该头文件核对 |
| ONNX Runtime | 随 sherpa-onnx 预编译库一起提供 | 版本记录进 `models/MANIFEST.json` 的 notes 或 README |
| godot-cpp | master（v10）+ `api_version="4.7"` | 见里程碑 2 说明 |
| CAM++ 权重 | `models/MANIFEST.json` 中固定 download_url + SHA256 | 权重不入 git 前必须先登记 SHA256 |

**需查证**：具体使用的 sherpa-onnx tag 与其 `c-api.h` 是否包含
`SherpaOnnxSpeakerEmbeddingExtractor*` 系列函数。查证方法：打开
https://github.com/k2-fsa/sherpa-onnx/releases 选一个 tag，查看
` sherpa-onnx/c-api/c-api.h ` 中是否有 `SherpaOnnxCreateSpeakerEmbeddingExtractor`。

---

## 2. 模型获取与校验流程

```bash
# 1) 下载模型 + 自动回填 SHA256 + 拉取 Apache-2.0 全文
python tools/fetch_models.py

# 2) 校验（PASS 才可提交）
python tools/verify_models.py --strict

# 3) 确认 LFS 接管
git lfs status
git add models/
git commit -m "add CAM++ onnx weights + manifest"
```

脚本行为：

- `fetch_models.py` 读 `models/MANIFEST.json` 的 `download_url` 下载到 `models/`，
  计算 SHA256 与 `size_bytes` 写回 MANIFEST；若 `models/LICENSE-CAMPPHUS` 不是完整正文，
  会从 apache.org 拉取全文；
- `verify_models.py` 校验文件存在、大小、SHA256；`--strict` 时未登记哈希也算失败；
- 若 GitHub release 资产地址变动导致 404，脚本会打印可手动下载的 URL，
  手动放好后执行 `python tools/fetch_models.py --update-hash` 即可回填。

---

## 3. C API 调用流程（本插件实际使用的函数）

```
SherpaOnnxCreateSpeakerEmbeddingExtractor(&config)         // config: model / num_threads / debug / provider
        │
        ├─ SherpaOnnxSpeakerEmbeddingExtractorDim(ext)     // 期望 192（CAM++ zh-cn 16k）
        │
        └─ 每次推理：
             stream = SherpaOnnxSpeakerEmbeddingExtractorCreateStream(ext)
             SherpaOnnxOnlineStreamAcceptWaveform(stream, 16000, samples, n)   // 16 kHz 单声道 float
             if (!SherpaOnnxSpeakerEmbeddingExtractorIsReady(ext, stream)) { 补 1 秒静音再试 }
             emb = SherpaOnnxSpeakerEmbeddingExtractorComputeEmbedding(ext, stream)  // const float*
             SherpaOnnxSpeakerEmbeddingExtractorDestroyEmbedding(emb)
             SherpaOnnxDestroyOnlineStream(stream)
```

要点：

- **输入是原始波形，不是 fbank**：C API 内部完成 80 维 fbank 与均值归一化，
  因此我们只需保证「16 kHz、单声道、float32、范围约 [-1,1]」；
- 输出是未归一化的 192 维浮点向量，余弦相似度计算前需自行 L2 归一化；
- `provider` 固定 `"cpu"`（移动端/桌面一致，避免 GPU provider 的额外依赖）；
- `num_threads` 暴露为节点属性，默认 1（移动端单线程更稳，桌面可调到 2~4）。

**需查证**：`SherpaOnnxSpeakerEmbeddingExtractorIsReady` 对各模型「最短语音长度」的判定；
当前实现采取「不足则补 1 秒静音再试一次，仍不就绪返回 1108」的保守策略。

---

## 4. 预处理：两条路径共用一套代码

| 路径 | 处理 | 共享代码 |
| --- | --- | --- |
| 实时麦克风 | AudioEffectCapture → 下混 → 重采样 16 kHz | `Resampler`（32 相位 × 16 抽头 Kaiser sinc） |
| 离线 WAV | 自解析 RIFF/WAVE → 下混 → 重采样 16 kHz | 同一个 `Resampler` |

`WavLoader` 支持 PCM 8/16/24/32 bit、IEEE float32、`WAVE_FORMAT_EXTENSIBLE` 包装；
多声道按平均值下混；采样率不是 16 kHz 时走同一套重采样器，保证两条路径特征一致。

---

## 5. 线程与信号

```
主线程：request_embedding_from_wav(path)
          ├─ 读 WAV + 重采样（毫秒级）
          ├─ 填 EmbeddingJob（mutex 保护）
          └─ std::thread 启动 → 立即返回 0

工作线程：embedder->compute(...)   // 唯一耗时环节，通常是几十毫秒
          └─ job_running = false; call_deferred("_on_embedding_job_finished")

主线程（下一帧）：_on_embedding_job_finished()
          ├─ 成功 → emit_signal("embedding_finished", embedding, source)
          └─ 失败 → emit_signal("error_occurred", code, message)
```

- 同一时刻只允许一个任务，重复提交返回 `2105 ERR_JOB_BUSY`；
- 析构时 `join()` 工作线程，避免悬垂指针；工作线程内的 `call_deferred` 由 Godot 的
  MessageQueue 按 ObjectID 校验，对象已释放时会安全跳过；
- 没有使用 `WorkerThreadPool`：需要跨平台稳定且不依赖引擎线程池的配置，`std::thread` 更直接。
  若后续想统一到引擎调度，可换成 `WorkerThreadPool::add_task(callable_mp(this, ...))`（需查证 API）。

---

## 6. 模型路径与导出后的 PCK 问题

`sherpa-onnx` 是原生库，只能打开**文件系统路径**，而导出后 `res://` 位于 PCK 内部、没有对应文件。
因此 `load_model()` 的路径解析规则是：

| `model_path` 前缀 | 处理 |
| --- | --- |
| `res://` 且 globalize 后文件存在（编辑器/开发运行） | 直接转绝对路径 |
| `res://` 但文件不在磁盘（导出运行） | 从 PCK 读出字节 → 写入 `user://voiceprint_models/<文件名>` → 返回该绝对路径 |
| `user://` | globalize 后返回 |
| 其他 | 视为绝对/相对文件系统路径，原样传给 C 运行时 |

排查方法：调用 `Voiceprint.get_model_filesystem_path()` 查看最终路径。

---

## 7. 新增 API 与信号

| 成员 | 说明 |
| --- | --- |
| `load_model() -> int` | 加载 `model_path`，返回错误码 |
| `unload_model()` | 释放会话 |
| `is_model_loaded() -> bool` | 是否已加载 |
| `get_embedding_dim() -> int` | 期望 192 |
| `request_embedding_from_wav(path) -> int` | 异步，成功返回 0 |
| `request_embedding_from_capture() -> int` | 用当前累计的麦克风音频算 embedding |
| `is_embedding_job_running() -> bool` | 任务是否在跑 |
| `get_last_embedding_info() -> Dictionary` | `dim` / `source` / `duration_seconds` / `elapsed_ms` / `l2_norm` / `error` |
| `get_model_filesystem_path() -> String` | 解析后的真实路径 |
| `Voiceprint.is_backend_compiled() -> bool` | 本次构建是否链接 sherpa-onnx |
| 信号 `embedding_finished(embedding, source)` | 成功 |
| 信号 `error_occurred(code, message)` | 失败 |

---

## 8. 编译（关键：打开 sherpa_onnx 开关）

```bash
# 1) 准备 sherpa-onnx（二选一）
#    a. 官方预编译包（推荐先跑通）：解压到 thirdparty/sherpa-onnx/
#    b. 源码编译：cmake 构建出 libsherpa-onnx-c-api 与 libonnxruntime
# 2) 构建插件（库目录默认 <sherpa_root>/build/<platform>/<arch>）
scons platform=linux target=release arch=x86_64 sherpa_onnx=yes
# 若库在别处：
scons platform=linux target=release arch=x86_64 sherpa_onnx=yes \
      sherpa_root=thirdparty/sherpa-onnx sherpa_lib_dir=/abs/path/to/libs
```

不传 `sherpa_onnx=yes` 时也能编译，但 `load_model()` 返回 `2104`，
示例场景会明确提示"后端未编译"。

---

## 9. 验证步骤（离线 WAV）

1. 按第 2 节下载并校验模型：`python tools/fetch_models.py` → `python tools/verify_models.py`
2. 按第 8 节编译，产物复制到 `addons/voiceprint/lib/<平台>/<架构>/`
3. 打开 `examples/embedding_check/embedding_check.tscn`
4. 点「加载模型」，日志应出现：
   `[OK] 模型加载成功，embedding 维度 = 192`
5. 点「选择 WAV」挑一段**真人说话的 WAV**（≥1 秒），再点「计算 embedding」，日志应出现：
   `维度 = 192 | 音频时长 = x.xx s | 推理耗时 = xx ms | L2 = x.xxxx`
   以及前 8 个分量
6. 再点一次「计算 embedding」，自比对余弦相似度应 ≥ 0.999
7. 用两段**不同人**的 WAV 各算一次，把两个 embedding 的余弦相似度手算出来，
   应明显低于同一人的分数（这就是里程碑 5 判定阈值的依据）

---

## 10. 错误码（本里程碑相关）

| 码 | 含义 | 处理 |
| --- | --- | --- |
| 1108 | 音频过短 | 提供 ≥1 秒有效语音 |
| 1109 | WAV 解析失败 | 确认是 PCM/FLOAT 的 WAV，非 MP3/OGG |
| 2101 | 模型不存在 | 跑 `tools/fetch_models.py`，检查 `model_path` |
| 2102 | 模型加载失败 | 检查库/模型架构匹配、文件完整性 |
| 2104 | 后端未编译 | 用 `sherpa_onnx=yes` 重新构建 |
| 2105 | 任务占用 | 等上一个任务结束 |
| 2106 | 返回空 embedding | 换更长的音频再试 |

---

## 11. 已知限制与需查证项

- **模型未入库**：本次交付未下载权重（体积大且需在目标机校验 SHA256），
  `models/MANIFEST.json` 中 `sha256` / `size_bytes` 为 `null`，
  运行 `tools/fetch_models.py` 后自动回填；
- **`models/LICENSE-CAMPPHUS` 目前是说明文件**，跑 `fetch_models.py` 会替换为 Apache-2.0 全文，
  补齐前不要对外发布权重；
- **未在本机实测**：当前环境无 C++ 工具链与 sherpa-onnx，编译与推理需在你的机器上执行；
- **需查证**：`IsReady()` 的最短语音长度、`num_threads` 在 Android 上的实际收益、
  以及 `provider="cpu"` 在 iOS 上的表现。
