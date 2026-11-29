@tool
extends EditorPlugin
## Voiceprint 编辑器插件入口（里程碑 6：带停靠面板）
##
## 职责：
## 1. 检查 GDExtension 是否加载成功（ClassDB 中是否存在 "Voiceprint" 类）；
## 2. 向编辑器注册右侧停靠面板（addons/voiceprint/editor/voiceprint_panel.gd）。
##
## 注意：这里刻意不直接写 Voiceprint.xxx()，避免「库未编译时 GDScript 解析期找不到类」的报错。

const PANEL_SCRIPT := preload("res://addons/voiceprint/editor/voiceprint_panel.gd")
const PLUGIN_VERSION := "0.5.0"

var _panel: Control = null


func _enter_tree() -> void:
	if not ClassDB.class_exists("Voiceprint"):
		push_warning(
			"[Voiceprint] v%s 未检测到 Voiceprint 类，请先编译 GDExtension，"
			% PLUGIN_VERSION
			+ "并确认 res://addons/voiceprint/lib/<平台>/<架构>/ 下存在对应库文件。"
			+ "编译步骤见 README.md 的“各平台编译命令”一节。"
		)
	else:
		print("[Voiceprint] 编辑器插件已启用 v%s，GDExtension 已加载。" % PLUGIN_VERSION)

	# 无论库是否加载都挂面板：未加载时面板内会给出可执行的修复提示
	_panel = PANEL_SCRIPT.new()
	add_control_to_dock(DOCK_SLOT_RIGHT_UL, _panel)


func _exit_tree() -> void:
	if _panel != null:
		remove_control_from_docks(_panel)
		_panel.queue_free()
		_panel = null
