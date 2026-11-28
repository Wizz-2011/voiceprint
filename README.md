# Voiceprint —— Godot 4.7 离线声纹节点插件

> 一个用于Godot4.7.2的声纹注册及识别节点插件。将服务于harptwzx的wizard-chess项目

用 C++（GDExtension）实现的本地声纹注册与识别节点。所有推理在设备本地完成，
**声纹只写本机、默认不上传**，全部模型与依赖均为允许商用的开源许可。

- 引擎：Godot **4.7**（`compatibility_minimum = "4.7"`）
- 技术路线：sherpa-onnx C API（Apache-2.0）+ ONNX Runtime（MIT，随库内置）
- 默认模型：3D-Speaker **CAM++ 中文 16k**（192 维 embedding，Apache-2.0）
- 备选模型：WeSpeaker ResNet34-LM（仅 `models/optional/`，默认不分发）
- 识别模式：闭集注册 + 阈值外返回 `unknown`
- 版本：**0.5.0**（三处版本号一致，`tools/preflight.py` 会校验）

---

## 一、里程碑状态

| 里程碑 | 内容 | 状态 | 文档 |
| --- | --- | --- | --- |
| 1 | 技术选型、许可证清单、平台矩阵 | 完成 | `docs/voiceprint-step1-selection.md` |
| 2 | 插件骨架、`.gdextension`、最小可编译节点 | 完成 | — |
| 3 | 音频采集与重采样到 16 kHz | 完成 | `docs/voiceprint-step3-audio.md` |
| 4 | 接入 sherpa-onnx，离线 WAV → 192 维 embedding | 完成 | `docs/voiceprint-step4-embedding.md` |
| 5 | enroll / verify / identify + 本地声纹库 | 完成 | `docs/voiceprint-step5-enroll-verify.md` |
| 6 | 编辑器面板、工具链脚本、许可证与导出说明 | **本次交付** | `docs/voiceprint-step6-release.md` |

---

## 二、节点 API

| 类别 | 成员 |
| --- | --- |
| 基础 | `get_ready_state()`、`get_ready_state_report()`、`Voiceprint.get_plugin_version()`、`Voiceprint.get_error_message(code)`、`Voiceprint.is_backend_compiled()` |
| 采集 | `start_capture()`、`stop_capture()`、`is_capturing()`、`get_capture_stats()`、`take_pcm_16k()`、`clear_capture()`、`get_input_enabled()` |
| 模型 | `load_model()`、`unload_model()`、`is_model_loaded()`、`get_embedding_dim()`、`get_model_filesystem_path()` |
| 推理 | `request_embedding_from_wav(path)`、`request_embedding_from_capture()`、`is_embedding_job_running()`、`get_last_embedding_info()` |
| 声纹 | `enroll(speaker_id, audio=null)`、`verify(speaker_id, audio=null)`、`identify(audio=null)` + 对应 `*_from_wav(path)` |
| 管理 | `remove_speaker(id)`、`list_speakers()`、`clear_all()`、`get_speaker_count()`、`get_store_info()`、`get_last_*_result()` |
| 信号 | `enrollment_finished(id, ok)`、`verification_finished(id, score, ok)`、`identification_finished(id, score)`、`embedding_finished(embedding, source)`、`error_occurred(code, message)` |
| 属性 | `model_path`、`threshold`（0.60 占位值）、`sample_rate`、`store_path`、`capture_bus_name`、`vad_enabled`、`num_threads` |

全部推理接口都是**异步**：调用立即返回错误码，结果通过信号 + `get_last_*_result()` 获取。

```gdscript
@onready var vp: Voiceprint = $voiceprint

func _ready() -> void:
    vp.enrollment_finished.connect(func(id, ok): print("注册 ", id, " ", ok))
    vp.verification_finished.connect(func(id, score, ok): print("验证 ", id, " ", score, " ", ok))
    vp.identification_finished.connect(func(id, score): print("识别 ", id, " ", score))
    vp.error_occurred.connect(func(code, msg): print("错误 ", code, " ", msg))
    vp.load_model()

func enroll_alice() -> void:
    vp.start_capture()   # 用户说话
    vp.stop_capture()
    vp.enroll("alice")   # audio 省略 = 用麦克风已采集数据
```

---

## 三、目录结构

```
.
├── addons/voiceprint/           插件本体（入库）
│   ├── plugin.cfg / plugin.gd   EditorPlugin 入口（注册停靠面板）
│   ├── editor/voiceprint_panel.gd  编辑器停靠面板
│   ├── voiceprint.gdextension   entry_symbol + 各平台库路径
│   └── lib/                     预编译库（入库，走 LFS）
├── src/
│   ├── voiceprint.h / .cpp      节点本体（采集 + 模型 + 异步任务 + 声纹业务）
│   ├── error_codes.h            统一错误码表
│   ├── audio/{resampler,frame_buffer,audio_pipeline,wav_loader}.*
│   └── speaker/{speaker_embedder,voice_store}.*
├── thirdparty/                  godot-cpp 子模块；sherpa-onnx 按需解压
├── models/                      权重（LFS）+ MANIFEST.json + NOTICE + LICENSE-CAMPPHUS
├── examples/                    minimal / mic_capture / embedding_check / enroll_verify
├── tools/                       check_env / build_all / publish_libs / preflight /
│                                fetch_models / verify_models / calibrate_threshold
├── docs/                        六个里程碑的设计文档
├── LICENSE（MIT） NOTICE        许可证与第三方声明
├── SConstruct                   SCons 构建入口
└── .gitattributes / .gitignore
```

---

## 四、快速开始

```bash
git lfs install && git lfs pull
git submodule update --init --recursive          # godot-cpp（master + api_version=4.7）

python tools/check_env.py --verbose              # 环境自检
python tools/fetch_models.py                     # 下载模型 + 回填 SHA256 + 拉取 Apache-2.0 全文
python tools/verify_models.py --strict

python tools/build_all.py --platforms linux --targets release --sherpa
python tools/publish_libs.py                     # 产物入库到 addons/voiceprint/lib/
```

其他前置：`scons ≥ 4.0`、C++ 工具链、sherpa-onnx 预编译包放 `thirdparty/sherpa-onnx/`、
`项目设置 → 音频 → 驱动 → 启用输入`（改完重启）。

手工编译等价命令：

```bash
scons platform=linux   target=release arch=x86_64     sherpa_onnx=yes
scons platform=windows target=release arch=x86_64     sherpa_onnx=yes
scons platform=macos   target=release arch=arm64      sherpa_onnx=yes
scons platform=android target=release arch=arm64-v8a  sherpa_onnx=yes
```

---

## 五、编辑器面板

启用插件后编辑器右侧出现 **Voiceprint** 停靠面板，显示：

- GDExtension 是否加载 / sherpa-onnx 是否编译 / 模型是否加载（维度）
- `model_path`、模型真实文件系统路径、模型文件是否存在
- 声纹库路径、已注册人数、库维度、文件是否存在、已注册 id 列表
- 当前阈值（提示需校准）
- 按钮：刷新、打开 `user://` 目录、检查模型文件、一键打开四个示例场景

库未编译时面板不崩，只显示修复提示（内部用 `ClassDB.instantiate` 创建探测实例）。

---

## 六、阈值校准（必须做）

```bash
# scores.json = {"positive": [...同人分数...], "negative": [...不同人分数...]}
python tools/calibrate_threshold.py scores.json --max-far 0.01
```

输出 EER 工作点与"偏安全侧"阈值，写进 `Voiceprint.threshold`。
CAM++ 阈值不同来源差异极大（模型卡约 0.31、实测 0.2–0.3、脚本常用 0.6），
0.60 只是占位值。

---

## 七、验证流程

| 示例 | 操作 | 预期 |
| --- | --- | --- |
| `minimal` | 点「调用占位方法」 | 显示 ready_state 与报告 |
| `mic_capture` | 开始采集 → 导出 WAV | 16 kHz 单声道、音调正常 |
| `embedding_check` | 加载模型 → 选 WAV → 计算 | 维度 192、耗时、L2、前 8 个分量；自比对 ≥ 0.999 |
| `enroll_verify` | 勾选同意 → 采集 → 注册 alice | `enrollment_finished：alice`，人数 +1 |
| `enroll_verify` | 验证 / 识别 | 给出 score 与 PASS/FAIL；识别可返回 `unknown` |
| `enroll_verify` | 删除 / 列出 / 清空 | 列表更新；清空后本地文件被删除 |

---

## 八、发布与导出

完整说明见 `docs/voiceprint-step6-release.md`。要点：

```bash
python tools/preflight.py --strict     # 库条目 / 版本一致 / 模型 SHA256 / 许可证材料 / 示例
```

- 平台产物：Windows `.dll`、Linux `.so`、macOS `.dylib`、Android `.so`（按 ABI 三份）；
- **iOS / Web 当前不产出**：iOS 需静态库 + Xcode 工程集成（待真机实测），
  Web 需自编译带 `extensions_support` 的导出模板且只支持离线 WAV 分析；
- 模型在导出后位于 PCK 内，`load_model()` 会自动复制到 `user://voiceprint_models/`
  再用真实路径加载；
- 移动端需在导出设置里勾选音频权限（Android `RECORD_AUDIO`、iOS `NSMicrophoneUsageDescription`）。

---

## 九、隐私与数据删除

- 声纹只写入本机 `user://voiceprint_store.vpdb`，代码中无任何网络请求；
- `remove_speaker(id)` 删除该人全部模板并立即落盘；
- `clear_all()` 清空内存并删除存储文件；
- 示例在注册前强制勾选知情同意；集成到产品时请提供同等提示并遵守当地法规。

---

## 十、已知限制

- **必须先编译**：未产出对应平台库时，Godot 启动会报 “Can't open dynamic library …”。
- **模型需自行获取**：仓库不含权重；`models/LICENSE-CAMPPHUS` 需经 `fetch_models.py`
  替换为 Apache-2.0 全文后才可对外分发权重（`preflight.py --strict` 会拦截）。
- **audio 参数**只支持 `AudioStreamWAV` 与 `null`（麦克风），其他类型返回 9101。
- **闭集识别**：库为空时返回 `unknown`；换模型需 `clear_all()` 重建。
- **iOS / Web**：受限状态（见第八节）。
- **Android**：`RECORD_AUDIO` 权限示例未申请，需在导出设置与运行流程中补。
- **体积**：各平台 sherpa-onnx 静态库（含 ORT）10–40 MB + CAM++ ONNX 25–30 MB。

---

## 十一、许可证

- 插件自有代码：**MIT**（`LICENSE`）。
- 第三方与模型：见 `NOTICE`、`models/NOTICE`、`models/LICENSE-CAMPPHUS`、`models/MANIFEST.json`。
- sherpa-onnx Apache-2.0；ONNX Runtime MIT；godot-cpp MIT；CAM++ 权重 Apache-2.0。
- WeSpeaker / VoxCeleb 权重（CC-BY-4.0，需署名）默认不分发。
