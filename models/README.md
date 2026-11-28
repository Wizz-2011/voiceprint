# models/ —— 声纹模型权重目录

本目录存放**随仓库分发**的声纹模型权重，全部通过 Git LFS 管理。

## 默认模型（里程碑 4 放入）

| 项 | 内容 |
| --- | --- |
| 文件名 | `3dspeaker_speech_campplus_sv_zh-cn_16k-common.onnx` |
| 模型 | 3D-Speaker CAM++（中文/英文，16 kHz） |
| embedding 维度 | 192 |
| 许可证 | **Apache-2.0**（允许商用与再分发，需保留版权与许可声明） |
| 上游仓库 | https://github.com/modelscope/3D-Speaker |
| 模型卡片 | https://modelscope.cn/models/iic/speech_campplus_sv_zh-cn_16k-common |
| ONNX 镜像来源 | https://github.com/k2-fsa/sherpa-onnx/releases/tag/speaker-recongition-models （该 tag 拼写少一个 i，为上游原文） |
| 预计体积 | 约 25–30 MB |

放入后必须同时补齐：

- `LICENSE-CAMPPHUS`：Apache-2.0 全文
- `NOTICE`：来源仓库、模型卡片 URL、上游版权人、下载日期、SHA256、是否修改（本仓库为原样镜像，标注“未修改”）
- `MANIFEST.json`：文件名、SHA256、来源、许可证、版本、大小（里程碑 6 提供生成脚本与校验脚本）

## 可选模型（默认不分发内容）

`models/optional/` 用于放置备选权重，例如 WeSpeaker ResNet34-LM（256 维）。
其权重许可证随数据集：VoxCeleb 版为 **CC-BY-4.0（需署名）**，与默认模型的 Apache-2.0 不同，
因此**不随默认分发**，需要时由使用者自行下载并按 CC-BY-4.0 保留归属声明。

## 注意

- 权重许可证必须允许再分发（含商用）。不允许再分发的模型不得入库，只能提供下载脚本。
- 不要用 `git add` 直接提交大文件而不走 LFS：`.gitattributes` 已配置，但仍建议提交后执行
  `git lfs status` 确认。
- 本插件默认从 `res://models/` 加载模型，导出时随 PCK 打包。
