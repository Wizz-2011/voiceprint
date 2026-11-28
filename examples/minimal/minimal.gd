extends Node2D
## examples/minimal/minimal.gd
## 里程碑 2 验证脚本：证明 GDScript 能实例化 Voiceprint 节点并调用其占位方法。
##
## 说明：
## 1. 统一用 call() 调用 C++ 方法，避免 GDExtension 未加载时出现解析期错误；
## 2. 若 voiceprint 节点因类型未注册而从场景中丢失，_resolve_voiceprint_node() 会尝试动态补建，
##    编译好库之后无需改场景即可自愈。

@onready var _log_label: Label = $UI/LogLabel
@onready var _probe_button: Button = $UI/ProbeButton
@onready var _clear_button: Button = $UI/ClearButton

var _voiceprint_node: Node = null


func _ready() -> void:
	_probe_button.pressed.connect(_on_probe_pressed)
	_clear_button.pressed.connect(_on_clear_pressed)

	_voiceprint_node = _resolve_voiceprint_node()
	var class_exists: bool = ClassDB.class_exists("Voiceprint")
	_append_log("[INFO] ClassDB 中是否存在 Voiceprint 类：%s" % str(class_exists))

	if _voiceprint_node == null:
		_append_log("[ERROR] 未找到 voiceprint 节点：请先编译 GDExtension 并放入 addons/voiceprint/lib/。")
		return

	_append_log("[INFO] 节点实际类型：%s" % _voiceprint_node.get_class())
	_append_log("提示：点击“调用占位方法”按钮，日志会打印到本 Label。")


## 解析 voiceprint 节点；类型未注册时场景里的节点会丢失，这里尝试动态补建
func _resolve_voiceprint_node() -> Node:
	var existing: Node = get_node_or_null("voiceprint")
	if existing != null and existing.has_method("get_ready_state_report"):
		return existing

	if ClassDB.class_exists("Voiceprint"):
		var created: Variant = ClassDB.instantiate("Voiceprint")
		var created_node: Node = created as Node
		if created_node != null:
			created_node.name = "voiceprint"
			add_child(created_node)
			return created_node

	return existing


## 调用 C++ 侧占位方法并写入 Label
func _on_probe_pressed() -> void:
	if _voiceprint_node == null:
		_append_log("[ERROR] voiceprint 节点缺失，无法调用。")
		return

	if not _voiceprint_node.has_method("get_ready_state_report"):
		_append_log("[ERROR] 节点没有 get_ready_state_report 方法：GDExtension 未加载。")
		return

	var ready_state: Variant = _voiceprint_node.call("get_ready_state")
	var report: Variant = _voiceprint_node.call("get_ready_state_report")
	_append_log("---- 调用结果 ----")
	_append_log("get_ready_state() = %s" % str(ready_state))
	_append_log(str(report))
	print("[minimal_example] %s" % str(report))


func _on_clear_pressed() -> void:
	_log_label.text = "日志已清空。"


func _append_log(line: String) -> void:
	if _log_label.text.is_empty() or _log_label.text == "日志已清空。" or _log_label.text == "等待调用……":
		_log_label.text = line
	else:
		_log_label.text += "\n" + line
