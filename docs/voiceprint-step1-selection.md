# Voiceprint Godot 插件 — 第一步：技术选型、许可证清单与平台矩阵

> 状态：待用户确认（已按反馈修订 v2）
> 引擎基准：Godot 4.7（当前工程实测 4.7.2-stable）
> 本文件对应里程碑 1，不包含任何代码改动。

---

## 0. 本步目标与产出

- 从 2~3 套完全开源免费的声纹方案中选出主路线。
- 逐个依赖列出：名称、版本、许可证、来源链接、是否需要保留 NOTICE。
- 单独核对**模型权重许可证**，确认允许随仓库再分发（含商用）。
- 给出**逐平台**支持程度矩阵（完整支持 / 需交叉编译 / 需降级）。
- 明确阈值策略、识别模式、线程方案、延迟目标、二进制产物的 LFS 管理范围。

---

## 1. 三套候选方案对比

### 方案 A（推荐）：sherpa-onnx C API + 3D-Speaker CAM++ 模型

| 项目 | 内容 |
| --- | --- |
| 引擎侧 | C++ GDExtension 静态链接 sherpa-onnx 的 C API（`sherpa-onnx/c-api/c-api.h`） |
| 推理后端 | 库内部已封装 ONNX Runtime 与 Kaldi 风格 fbank 前端 |
| 代码许可证 | sherpa-onnx = Apache-2.0；ONNX Runtime = MIT；godot-cpp = MIT |
| 模型 | 3D-Speaker CAM++（`iic/speech_campplus_sv_zh-cn_16k-common`），Apache-2.0 |
| 模型获取 | sherpa-onnx 官方模型 release 镜像（ONNX 格式） |
| embedding | 192 维（上游脚本实测输出 `torch.Size([192])`） |
| 输入 | 16 kHz 单声道 float32 波形；80 维 fbank、均值归一化由库内部完成 |
| 再分发 | Apache-2.0 明确允许商用与再分发，义务仅为保留许可证与版权声明、标注修改 |
| 集成难度 | 低：官方提供多平台预编译与交叉编译脚本，C API 头文件稳定 |
| 代价 | 库体量较大（含 ORT），单平台静态库数 MB 至十几 MB |
| 结论 | **采用** |

### 方案 B（备选）：sherpa-onnx C API + WeSpeaker ResNet34-LM ONNX

| 项目 | 内容 |
| --- | --- |
| 架构 | 与方案 A 完全相同，仅替换模型文件（换 `model` 路径即可） |
| 代码许可证 | WeSpeaker = Apache-2.0 |
| 权重许可证 | 官方文档写明“预训练模型遵循其对应数据集的许可证”；VoxCeleb 版权重在 HF 上标注为 **CC-BY-4.0**（允许商用与再分发，**需署名**）；CN-Celeb 版数据集条款需查证 |
| embedding | 256 维（与 CAM++ 不同，存储层需校验维度一致性） |
| 风险 | VoxCeleb 音频源自 YouTube 抓取，第三方权利存在法律模糊性；作为随仓库分发的生物识别权重不如 Apache-2.0 干净 |
| 集成难度 | 与方案 A 相同（低） |
| 结论 | **作为可选第二模型保留，不作默认** |

### 方案 C（不推荐）：直接调用 ONNX Runtime C API + 自研 fbank 前端

| 项目 | 内容 |
| --- | --- |
| 组成 | onnxruntime C/C++ API（MIT）+ 自实现 25 ms 窗 / 10 ms 移、80 维 mel fbank、CMVN |
| 优点 | 依赖最透明、可用 ORT minimal build 裁体积、可换任意开源权重 |
| 缺点 | 特征必须与训练配置逐位对齐（窗函数、mel 上下限、dither、归一化），一处不一致 embedding 即漂移 |
| 平台成本 | Android/iOS 需自行交叉编译 ORT；Web 需 ORT wasm 与 Godot wasm 共存（线程/内存模型冲突），基本不可行 |
| 结论 | 不推荐作为首版路径 |

> 附注：NeMo TitaNet 一类权重通常附带 NVIDIA 专用模型许可条款（非标准 Apache），商用虽允许但条款非通用，故不列入候选。

---

## 2. 依赖许可证清单

| 名称 | 版本 | 许可证 | 来源 | 需保留 NOTICE |
| --- | --- | --- | --- | --- |
| sherpa-onnx | 锁定 v1.13.x 系列（第 2 步写死 tag + commit hash） | Apache-2.0 | https://github.com/k2-fsa/sherpa-onnx | 是（含修改声明） |
| ONNX Runtime | 随 sherpa-onnx 内置（版本记入 MANIFEST） | MIT | https://github.com/microsoft/onnxruntime | 是 |
| godot-cpp | **无 4.6 / 4.7 tagged release，使用 master 分支（v10 版本线）**，构建时通过 SCons 显式传入 `api_version="4.7"` | MIT | https://github.com/godotengine/godot-cpp | 是 |
| SCons | 构建期依赖，不随产物分发 | MIT | https://scons.org | 否（仅构建期） |
| Emscripten | 仅 Web 构建期 | MIT / University of Illinois | https://emscripten.org | 否（仅构建期） |
| Git LFS | 仓库工具，不随产物分发 | MIT | https://git-lfs.com | 否 |
| CAM++ 权重（zh-cn 16k common） | 以 MANIFEST 记录版本 | Apache-2.0 | https://modelscope.cn/models/iic/speech_campplus_sv_zh-cn_16k-common | 是 |
| 3D-Speaker 代码仓库 | 参考上游 | Apache-2.0 | https://github.com/modelscope/3D-Speaker | 是 |

### godot-cpp 版本说明（重要，避免构建失败）

- godot-cpp 目前**没有** 4.6 / 4.7 的 tagged release，因此不能按“版本号对应标签”的方式去 checkout。
- 正确做法：拉取 **master（v10）**，并在构建入口 SConstruct 中显式声明目标引擎 API 版本：

```python
# SConstruct 关键片段
env = SConscript("thirdparty/godot-cpp/SConstruct", {"api_version": "4.7"})
```

- 也可在命令行临时覆盖（便于 CI 交叉验证）：`scons api_version=4.7`。
- 该值决定 godot-cpp 生成的绑定集与 ABI 假设，未对齐时典型表现为 `_bind_methods` 注册失败或符号解析错误。

---

## 3. 模型权重再分发结论

- 选定权重：3D-Speaker CAM++ 中文 16k（192 维），ONNX 版本取自
  https://github.com/k2-fsa/sherpa-onnx/releases/tag/speaker-recongition-models
  （该 tag 拼写少一个 i，为上游原文，非笔误）。
- **可再分发**：Apache-2.0 授予商用、修改、再分发权利；义务为随附许可证副本、保留版权与归属声明、标注是否修改。我们做原样镜像，标注“未修改”。
- `models/` 下随权重放置：
  - `LICENSE-CAMPPHUS`（Apache-2.0 全文）
  - `NOTICE`（来源 repo、模型卡片 URL、上游版权人、下载日期、SHA256）
- WeSpeaker / VoxCeleb 权重不进默认分发；若日后加入，放 `models/optional/` 并在 README 声明 CC-BY-4.0 署名要求。

---

## 4. 平台支持程度矩阵（基准 Godot 4.7）

| 平台 | 支持程度 | 产物 | 关键约束 |
| --- | --- | --- | --- |
| Windows x86_64 | **完整支持** | `.dll` | 静态链接 sherpa-onnx；麦克风走 AudioEffectCapture，实时识别可用 |
| Linux x86_64 | **完整支持** | `.so` | 同上 |
| macOS arm64 / x86_64 | **完整支持** | `.dylib`（或静态库） | 需自行 codesign 与公证；麦克风需 `NSMicrophoneUsageDescription` |
| Android arm64-v8a / armeabi-v7a / x86_64 | **完整支持（需 NDK 交叉编译）** | `libvoiceprint.so` | `RECORD_AUDIO` 运行时权限；性能视机型（当前设备 Mali-G76 级），实测数据第 4 步给出 |
| iOS | **支持（需 Xcode 交叉编译）** | `.xcframework` / 静态库 | GDExtension 在 iOS 必须静态链接；需 `NSMicrophoneUsageDescription`；AudioEffectCapture 实测可用性**需查证 / 待实测** |
| Web | **部分支持，必须降级** | `.wasm` side module | Web 导出通过 `variant/extensions_support` 在**技术上支持 GDExtension**，但“实时麦克风 + 原生推理”在 wasm **单线程**约束下线程/内存模型不可靠，故降级为**离线 WAV 分析**；实时麦克风接口返回 `PLATFORM_UNSUPPORTED` |
| Web（线程） | **默认不启用** | — | 启用 thread_support 需服务端下发 COOP/COEP 头，且为实验特性；设计上 Web 走单线程同步推理 |

一句话结论：桌面三平台与 Android = 完整支持；iOS = 需交叉编译的完整支持（首版定为“可编译 + 文档标注待实测”）；Web = 技术上可加载扩展，但实时麦克风路径降级为离线文件分析。

---

## 5. 关键默认参数与设计决策

- **总体路线**：方案 A。sherpa-onnx 负责“波形到 embedding”，我方 C++ 只负责音频缓冲、重采样、存储、余弦相似度、信号派发，不自研 fbank，避免特征漂移。
- **识别模式**：闭集注册；`identify()` 取最高分，低于阈值返回 `id = "unknown"` 与该最高分。
- **相似度**：余弦相似度；embedding 先 L2 归一化后点积；多次注册按说话人取平均后再归一化（与 sherpa-onnx 官方 SpeakerEmbeddingManager 做法一致）。
- **阈值策略：0.60 只是初始占位值，不是“官方推荐值”**：
  - CAM++ 的判定阈值在不同来源之间差异很大：模型卡标注约 **0.31**；公开实测报告给出 **0.2 至 0.3** 区间；部分部署脚本习惯用 **0.6**。三者针对的数据域、是否做分数归一化、麦克风条件均不同，**不存在普适的官方推荐阈值**。
  - 因此 0.60 仅作为“开箱可用”的初始占位值写入节点默认属性，真实取值以第 5 步校准脚本在**自有录音（目标麦克风 + 目标说话人集）**上重算 EER、取等错误率点或偏安全侧（降低误接受）后的结果为准。
  - 阈值以节点属性形式暴露，运行时可改；README 中说明“同一模型换设备后应重新校准”。
- **延迟目标**：按键说话后 1 秒内返回。CAM++ 约 7.18M 参数，1.5 s 音频单次前向在移动 CPU 上通常几十毫秒（需实测），加 VAD 收尾 0.3 s 与线程调度，预算充裕。
- **线程**：推理在 WorkerThreadPool 任务（或独立 `std::thread`）中执行，结果通过 `call_deferred` 回主线程发信号，绝不阻塞主线程。

---

## 6. 待用户确认

1. 是否接受方案 A（sherpa-onnx + CAM++ 中文 16k / 192 维）为默认，WeSpeaker 为可选第二模型？
2. 仓库体积：静态库 + 单个 CAM++ ONNX 进 Git LFS，是否接受？若需更小可换英文 VoxCeleb CAM++ 小模型（体积更小、中文效果下降，需实测）。
3. Web 降级方案（仅离线 WAV 分析，不支持实时麦克风，接口返回 `PLATFORM_UNSUPPORTED`）是否可接受？
4. iOS 首版按“**可编译 + 文档标注待实测**”推进（不在首版承诺 AudioEffectCapture 实测通过），是否确认？

---

## 7. 需查证清单（不编造，附查证方法）

| 条目 | 查证方法 |
| --- | --- |
| Godot 4.7 Web 导出中 `variant/extensions_support` 在导出面板的**具体选项名称与行为**（是否必须自编译导出模板、是否限制 wasm 侧单线程） | 查看 4.7 导出面板 Web 预设下的 `variant/` 分组；文档入口 https://docs.godotengine.org/en/latest/tutorials/export/exporting_for_web.html |
| godot-cpp 是否已有 4.6 / 4.7 tagged release，以及 master（v10）对 4.7 的 `api_version` 支持 | https://github.com/godotengine/godot-cpp/releases 、https://github.com/godotengine/godot-cpp/tags 、`godot-cpp/tools/godotcpp.py` 中的 api_version 校验逻辑 |
| iOS 上 AudioEffectCapture 的实测可用性（首版仅标注待实测） | https://docs.godotengine.org/en/latest/classes/class_audioeffectcapture.html 的平台说明 + 真机最小示例 |
| sherpa-onnx 最新 release tag 与 C API 中 speaker embedding 函数签名 | https://github.com/k2-fsa/sherpa-onnx/releases ；https://k2-fsa.github.io/sherpa/onnx/c-api/index.html |
| CAM++ 阈值的来源差异（模型卡 0.31 / 实测 0.2 至 0.3 / 脚本常用 0.6） | 3D-Speaker 仓库与模型卡片；各部署脚本中的默认值；最终以第 5 步校准结果为准 |
| WeSpeaker CN-Celeb 版权的数据集条款 | https://github.com/wenet-e2e/wespeaker/blob/master/docs/pretrained.md |

---

## 8. 本步验证方式

- 逐一核对上表依赖的许可证与来源链接无误，并确认“所选模型允许随仓库再分发（含商用）”。
- 认可平台矩阵中 Web 的降级结论（技术可加载不等于实时可用）与 iOS 的待实测标注。
- 确认阈值 0.60 是**初始占位值**、最终由第 5 步校准脚本决定。
- 回答第 6 节四个确认问题。

---

## 9. 二进制产物与 Git LFS 管理范围

仓库体积**主要由各平台 sherpa-onnx 静态库与 ONNX Runtime 产物构成**，其次才是模型权重。因此 LFS 跟踪规则需要覆盖全部预编译二进制，而不是只盯 `*.onnx` / `*.bin`。

### `.gitattributes` 示例

```gitattributes
# 模型权重
*.onnx  filter=lfs diff=lfs merge=lfs -text
*.bin   filter=lfs diff=lfs merge=lfs -text
*.ort   filter=lfs diff=lfs merge=lfs -text

# 预编译二进制产物（体积主要来源）
*.a     filter=lfs diff=lfs merge=lfs -text
*.lib   filter=lfs diff=lfs merge=lfs -text
*.so    filter=lfs diff=lfs merge=lfs -text
*.dylib filter=lfs diff=lfs merge=lfs -text
*.dll   filter=lfs diff=lfs merge=lfs -text
*.wasm  filter=lfs diff=lfs merge=lfs -text
*.xcframework/** filter=lfs diff=lfs merge=lfs -text
```

### 体积预估（README 中需写明，精确值第 4 步实测后回填）

| 内容 | 预估体积 | 说明 |
| --- | --- | --- |
| sherpa-onnx 静态库（含 ORT）单平台 | 约 10 至 40 MB（视是否裁剪、是否开 SIMD） | 每增加一个平台/架构就多一份，是体积主轴 |
| ONNX Runtime 独立产物（若方案 C 或单独链接） | 约 8 至 20 MB | 采用方案 A 时已并入上面的静态库 |
| CAM++ ONNX 权重（fp32） | 约 25 至 30 MB | 单一文件，各平台共用，无需按平台重复 |
| 示例音频、文档 | 小于 1 MB | 不必要 LFS |

README 需同时给出：`git lfs install` / `git lfs pull` 拉取方式、克隆后的预期磁盘占用、以及“模型版本与插件版本”对应表。

---

## 10. 里程碑总览（后续步骤）

1. 技术选型 + 许可证清单 + 全平台矩阵（本文件）。
2. 插件骨架：`plugin.cfg`、`.gdextension`、最小可编译 GDExtension 节点 `Voiceprint`、`.gitattributes` 与 LFS 配置。
3. 音频采集与重采样到 16 kHz 单声道（桌面端先跑通）。
4. 接入 sherpa-onnx，跑通 embedding 提取（离线 WAV 验证）。
5. 注册 / 验证 / 识别 API 与本地存储（含阈值校准脚本）。
6. 编辑器面板、示例场景、README、许可证文件、模型 MANIFEST 与校验脚本、各平台编译脚本。
