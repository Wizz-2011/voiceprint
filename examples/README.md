# examples/ —— 示例场景索引

四个示例定位不同，按里程碑顺序排列，越往后越接近真实使用：

| 目录 | 里程碑 | 用途 | 依赖 |
| --- | --- | --- | --- |
| `minimal/` | 2 | 验证 GDExtension 已加载、GDScript 能调用 C++ 节点 | 仅需编译库 |
| `mic_capture/` | 3 | 麦克风采集 → 下混 → 重采样 16 kHz → 导出 WAV 试听 | 库 + `audio/driver/enable_input` |
| `embedding_check/` | 4 | 离线 WAV → 192 维 embedding，含耗时/L2/自比对 | 库 + 模型 + `sherpa_onnx=yes` |
| `enroll_verify/` | 5 | 注册 / 验证 / 识别 / 删除 / 清空，含知情同意校验 | 同上 |

## 建议的验证顺序

1. `minimal`：确认库加载成功（未编译时节点会显示为 MissingNode，脚本会给出提示）；
2. `mic_capture`：确认采集链路与重采样正确（导出 WAV 试听）；
3. `embedding_check`：确认模型与推理跑通（维度 192、自比对余弦 ≥ 0.999）；
4. `enroll_verify`：完整业务流（注册 alice → 验证 → 识别 → 删除 / 清空）。

## 通用前置

```bash
python tools/fetch_models.py            # 下载模型 + 回填 SHA256
python tools/verify_models.py --strict
scons platform=<平台> target=release arch=<架构> sherpa_onnx=yes
python tools/publish_libs.py            # 产物入库到 addons/voiceprint/lib/
```

## 快速入口

编辑器右侧停靠面板（Voiceprint）可以直接切换到这四个场景，并显示
库加载状态、后端是否编译、模型路径、已注册人数。
