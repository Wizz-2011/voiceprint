@tool
extends VBoxContainer
## Voiceprint 编辑器停靠面板（里程碑 6）
##
## 职责：
## 1. 展示 GDExtension / sherpa-onnx 后端 / 模型 / 声纹库的当前状态；
## 2. 提供一键打开示例场景、打开 user:// 目录、刷新状态的按钮。
##
## 实现注意：
## 本脚本刻意不写 `Voiceprint.xxx()` 这类静态调用——未编译库时 GDScript 解析期会报
## “找不到类”。统一通过 ClassDB.class_exists / ClassDB.instantiate 走动态路径。

const EXAMPLE_SCENES := [
	["注册 / 验证 / 识别", "res://examples/enroll_verify/enroll_verify.tscn"],
	["离线 WAV → embedding", "res://examples/embedding_check/embedding_check.tscn"],
	["麦克风采集 / 导出 WAV", "res://examples/mic_capture/mic_capture.tscn"],
	["最小验证", "res://examples/minimal/minimal.tscn"],
]

var _status_label: RichTextLabel
var _scene_option: OptionButton
var _probe: Node = null


func _ready() -> void:
	name = "Voiceprint"
	size_flags_horizontal = Control.SIZE_EXPAND_FILL
	size_flags_vertical = Control.SIZE_EXPAND_FILL

	var title := Label.new()
	title.text = "Voiceprint（离线声纹）"
	title.add_theme_font_size_override("font_size", 16)
	add_child(title)

	var button_row := HBoxContainer.new()
	add_child(button_row)

	var refresh_button := Button.new()
	refresh_button.text = "刷新"
	refresh_button.pressed.connect(_refresh)
	button_row.add_child(refresh_button)

	var open_user_button := Button.new()
	open_user_button.text = "打开 user:// 目录"
	open_user_button.pressed.connect(_on_open_user_dir)
	button_row.add_child(open_user_button)

	var check_models_button := Button.new()
	check_models_button.text = "检查模型文件"
	check_models_button.pressed.connect(_on_check_models)
	button_row.add_child(check_models_button)

	var scene_row := HBoxContainer.new()
	add_child(scene_row)

	_scene_option = OptionButton.new()
	for entry in EXAMPLE_SCENES:
		_scene_option.add_item(str(entry[0]))
	_scene_option.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	scene_row.add_child(_scene_option)

	var open_scene_button := Button.new()
	open_scene_button.text = "打开场景"
	open_scene_button.pressed.connect(_on_open_scene)
	scene_row.add_child(open_scene_button)

	_status_label = RichTextLabel.new()
	_status_label.bbcode_enabled = true
	_status_label.fit_content = true
	_status_label.scroll_active = false
	_status_label.custom_minimum_size = Vector2(0, 260)
	_status_label.size_flags_vertical = Control.SIZE_EXPAND_FILL
	add_child(_status_label)

	_refresh()


func _exit_tree() -> void:
	if _probe != null and is_instance_valid(_probe):
		_probe.free()
		_probe = null


## 创建一个游离的 Voiceprint 实例用于查询信息（不加入场景树，不触发采集）
func _get_probe() -> Node:
	if _probe != null and is_instance_valid(_probe):
		return _probe
	if not ClassDB.class_exists("Voiceprint"):
		return null
	var created: Variant = ClassDB.instantiate("Voiceprint")
	_probe = created as Node
	return _probe


func _refresh() -> void:
	if _status_label == null:
		return

	var lines: PackedStringArray = PackedStringArray()

	if not ClassDB.class_exists("Voiceprint"):
		lines.append("[color=#ff7085][b]GDExtension 未加载[/b][/color]")
		lines.append("请先编译库，并放到 [code]res://addons/voiceprint/lib/<平台>/<架构>/[/code]" )
		lines.append("命令示例：[code]scons platform=linux target=release arch=x86_64 sherpa_onnx=yes[/code]")
		_status_label.text = "\n".join(lines)
		return

	var probe := _get_probe()
	if probe == null:
		lines.append("[color=#ffb373]Voiceprint 实例化失败[/color]")
		_status_label.text = "\n".join(lines)
		return

	lines.append("[color=#42ffc2][b]GDExtension 已加载[/b][/color]")

	var backend_compiled: bool = bool(probe.call("is_backend_compiled"))
	lines.append("sherpa-onnx 后端：%s" % ("已编译" if backend_compiled else "[color=#ffb373]未编译（sherpa_onnx=no）[/color]"))

	var model_loaded: bool = bool(probe.call("is_model_loaded"))
	var dim: int = int(probe.call("get_embedding_dim"))
	lines.append("模型：%s（维度 %d）" % ["已加载" if model_loaded else "未加载", dim])

	var model_path: String = str(probe.get("model_path"))
	lines.append("model_path：[code]%s[/code]" % model_path)
	lines.append("模型真实路径：[code]%s[/code]" % str(probe.call("get_model_filesystem_path")))
	lines.append("模型文件存在：%s" % str(FileAccess.file_exists(model_path)))

	var store_info: Dictionary = probe.call("get_store_info")
	lines.append("声纹库：[code]%s[/code]" % str(store_info.get("path", "")))
	lines.append("已注册人数：%d | 库维度：%d | 文件存在：%s" % [
		int(store_info.get("speaker_count", 0)),
		int(store_info.get("dim", 0)),
		str(store_info.get("file_exists", false)),
	])

	var speakers: Array = probe.call("list_speakers")
	if speakers.size() > 0:
		lines.append("已注册列表：")
		for item in speakers:
			var entry: Dictionary = item
			lines.append("　· %s（模板 %d 条）" % [
				str(entry.get("speaker_id", "")),
				int(entry.get("template_count", 0)),
			])

	lines.append("阈值：%.3f（初始占位值，请用 tools/calibrate_threshold.py 校准）" % float(probe.get("threshold")))
	lines.append("[color=#abc9ff]提示：声纹只保存在本机 user://，不会上传。[/color]")

	_status_label.text = "\n".join(lines)


func _on_open_scene() -> void:
	var index := _scene_option.selected
	if index < 0 or index >= EXAMPLE_SCENES.size():
		return
	var scene_path := str(EXAMPLE_SCENES[index][1])
	if not ResourceLoader.exists(scene_path):
		push_warning("[Voiceprint] 场景不存在：%s" % scene_path)
		return
	EditorInterface.open_scene_from_path(scene_path)


func _on_open_user_dir() -> void:
	var dir_path := ProjectSettings.globalize_path("user://")
	OS.shell_open(dir_path)


func _on_check_models() -> void:
	var model_path := "res://models/3dspeaker_speech_campplus_sv_zh-cn_16k-common.onnx"
	var manifest_path := "res://models/MANIFEST.json"
	var lines: PackedStringArray = PackedStringArray()
	lines.append("[b]模型文件检查[/b]")
	lines.append("模型：%s → %s" % [model_path, "存在" if FileAccess.file_exists(model_path) else "[color=#ff7085]缺失[/color]"])
	lines.append("MANIFEST：%s → %s" % [manifest_path, "存在" if FileAccess.file_exists(manifest_path) else "[color=#ff7085]缺失[/color]"])
	lines.append("LICENSE-CAMPPHUS：%s" % ("存在" if FileAccess.file_exists("res://models/LICENSE-CAMPPHUS") else "[color=#ff7085]缺失[/color]"))
	lines.append("NOTICE：%s" % ("存在" if FileAccess.file_exists("res://models/NOTICE") else "[color=#ff7085]缺失[/color]"))
	lines.append("[color=#abc9ff]缺失时执行：python tools/fetch_models.py，然后 python tools/verify_models.py[/color]")
	_status_label.text = "\n".join(lines)
