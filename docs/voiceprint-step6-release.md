# 里程碑 6：编辑器面板、工具链脚本与各平台导出说明

> 状态：本阶段交付文档与脚本；二进制仍需在目标机编译（当前环境无 C++ 工具链）
> 相关文件：`addons/voiceprint/editor/voiceprint_panel.gd`、`addons/voiceprint/plugin.gd`、
> `tools/build_all.py`、`tools/publish_libs.py`、`tools/preflight.py`、`LICENSE`、`NOTICE`

---

## 1. 编辑器停靠面板

启用插件后，编辑器右侧（`DOCK_SLOT_RIGHT_UL`）会出现 **Voiceprint** 停靠面板，内容：

- 状态行：GDExtension 是否加载、sherpa-onnx 是否编译、模型是否加载（维度）
- 路径：`model_path`、模型真实文件系统路径、模型文件是否存在
- 声纹库：`store_path`、已注册人数、库维度、文件是否存在、已注册 id 列表（含模板数）
- 阈值：当前 `threshold` 值（提示需校准）
- 按钮：刷新 / 打开 `user://` 目录 / 检查模型文件（模型、MANIFEST、LICENSE、NOTICE 是否存在）/ 打开示例场景

实现要点：面板不直接写 `Voiceprint.xxx()`，而是通过 `ClassDB.instantiate("Voiceprint")`
创建一个**不加入场景树**的探测实例来查询信息，因此库未编译时面板本身不会崩，只会显示提示。

---

## 2. 工具链脚本

| 脚本 | 用途 | 典型用法 |
| --- | --- | --- |
| `tools/check_env.py` | 构建环境自检（scons / 编译器 / godot-cpp / api_version / LFS 规则） | `python tools/check_env.py --verbose` |
| `tools/build_all.py` | 批量调 scons 编译并检查产物 | `python tools/build_all.py --platforms linux,windows --targets release --sherpa` |
| `tools/publish_libs.py` | 把 `bin/` 产物按 `<平台>/<架构>/` 复制到 `lib/`，并校验 `.gdextension` 条目 | `python tools/publish_libs.py --dry-run` → 去掉 `--dry-run` |
| `tools/preflight.py` | 发布前自检（库条目、版本一致性、模型 SHA256、许可证材料、示例、SConstruct 源码清单） | `python tools/preflight.py --strict` |
| `tools/fetch_models.py` | 下载模型 + 回填 SHA256 + 拉取 Apache-2.0 全文 | `python tools/fetch_models.py` |
| `tools/verify_models.py` | 按 MANIFEST 校验模型完整性 | `python tools/verify_models.py --strict` |
| `tools/calibrate_threshold.py` | 由 positive/negative 分数算 FAR/FRR/EER | `python tools/calibrate_threshold.py scores.json --max-far 0.01` |

推荐的完整发布顺序：

```bash
python tools/check_env.py --verbose
python tools/fetch_models.py
python tools/verify_models.py --strict
python tools/build_all.py --platforms linux,windows,macos,android --targets release --sherpa
python tools/publish_libs.py --dry-run && python tools/publish_libs.py
git lfs status
python tools/preflight.py --strict
```

---

## 3. 各平台产物与导出打包

| 平台 | 产物 | 放在哪 | 导出时 |
| --- | --- | --- | --- |
| Windows x86_64 | `.dll` | `addons/voiceprint/lib/windows/x86_64/` | `.dll` 会作为共享库随导出包分发，需与可执行文件保持 PCK 相对路径（**需查证** Godot 4.7 是否自动复制到导出目录） |
| Linux x86_64 | `.so` | `addons/voiceprint/lib/linux/x86_64/` | 同上；注意 `rpath`/`LD_LIBRARY_PATH` 与 libstdc++ 版本 |
| macOS arm64/x86_64 | `.dylib` | `addons/voiceprint/lib/macos/<arch>/` | 需 `codesign`，导出 .app 后要对 dylib 一并签名；公证需在 Xcode 侧完成 |
| Android | `libvoiceprint.android.<target>.<abi>.so` | `addons/voiceprint/lib/android/<abi>/` | 导出时由 Godot 打进 APK（arm64-v8a / armeabi-v7a / x86_64 三份）；需 `RECORD_AUDIO` 权限 |
| iOS | 静态库 / `.xcframework`（**当前未产出**） | `addons/voiceprint/lib/ios/` | 导出后需在 Xcode 工程里链接静态库，并在 `.gdextension` 的 `ios.*` 段登记（**需查证**具体键名与格式） |
| Web | `.wasm` side module（**当前未产出**） | `addons/voiceprint/lib/web/` | 需要自编译带 `variant/extensions_support` 的导出模板；实时麦克风不可用，定位为离线 WAV 分析 |

### 关于 `res://` 与模型文件

- 模型的默认路径是 `res://models/3dspeaker_speech_campplus_sv_zh-cn_16k-common.onnx`；
- 原生库（sherpa-onnx）只能打开**文件系统路径**，导出后 `res://` 位于 PCK 内；
- `load_model()` 已处理该问题：检测到 `res://` 文件不在磁盘时，会把模型复制到
  `user://voiceprint_models/` 再用其绝对路径加载（日志会打印这条提示）；
- 若希望避免首次启动的复制开销，可在导出前把 `model_path` 指向一个随包分发的
  外部路径（例如可执行文件同级的 `models/`），具体做法随平台而异。

### 导出前必须确认

1. 目标平台的库已编译并复制到 `lib/<平台>/<架构>/`；
2. `.gdextension` 中存在该平台+架构的条目（`tools/preflight.py` 会检查）；
3. 模型随包（`models/*.onnx` 走 LFS）或通过外部路径提供；
4. 移动端音频权限在导出设置里勾选（Android `RECORD_AUDIO`；iOS `NSMicrophoneUsageDescription`）；
5. Web 若要尝试加载扩展，导出模板需 `variant/extensions_support=true`（**需查证**行为与限制）。

---

## 4. 许可证材料定稿

| 文件 | 内容 |
| --- | --- |
| `LICENSE` | 插件自有代码的 MIT 全文 + 明确"哪些不属于本许可" |
| `NOTICE` | 第三方组件与模型权重的来源、许可证、版权、修改说明 |
| `models/NOTICE` | 模型层声明（含 ONNX 镜像地址与"原样镜像"说明） |
| `models/LICENSE-CAMPPHUS` | Apache-2.0 全文（由 `tools/fetch_models.py` 拉取；当前为说明占位） |
| `models/MANIFEST.json` | 文件名、SHA256、大小、许可证、来源、版本、embedding 维度 |

`tools/preflight.py` 会检查 `LICENSE-CAMPPHUS` 是否已补齐全文（>5KB 视为已补），
未补齐时给出 WARN，`--strict` 下视为失败——这就是"不要提前对外发布权重"的机械保障。

---

## 5. 版本号统一

当前三处版本号**都是 `0.5.0`**：

- `addons/voiceprint/plugin.cfg` → `version="0.5.0"`
- `addons/voiceprint/plugin.gd` → `PLUGIN_VERSION := "0.5.0"`
- `src/voiceprint.cpp` → `#define VOICEPRINT_PLUGIN_VERSION "0.5.0"`

发布 0.6.0 时需同步改这三处（`tools/preflight.py` 会校验一致性），
并更新 `models/MANIFEST.json` 的 `plugin_version` 字段与"模型版本 ↔ 插件版本"对应表。

---

## 6. 发布清单（Checklist）

- [ ] `python tools/preflight.py --strict` 通过
- [ ] 各目标平台库已入库（`addons/voiceprint/lib/...`），`git lfs status` 显示为 LFS 对象
- [ ] 模型 SHA256 已在 MANIFEST 中登记，`verify_models.py --strict` 通过
- [ ] `LICENSE-CAMPPHUS` 已替换为 Apache-2.0 全文
- [ ] README 的"已知限制"与"平台支持矩阵"与实际一致（iOS/Web 仍为受限状态）
- [ ] 示例场景全部可打开（未编译库时给出提示而不是崩溃）
- [ ] 阈值已用 `calibrate_threshold.py` 校准，并记录样本来源与数量

---

## 7. 已知限制（与里程碑 1 的矩阵一致）

- **iOS**：仅"可编译 + 文档标注待实测"，`AudioEffectCapture` 未在真机验证；GDExtension 需静态链接。
- **Web**：实时麦克风返回 `9101`，只支持离线 WAV 分析；需要自编译导出模板。
- **Android**：`RECORD_AUDIO` 运行时权限需在导出设置与首次运行流程中申请。
- **阈值**：0.60 为占位值，必须校准。
- **模型未随本次交付入库**：需运行 `tools/fetch_models.py`。
