extends Node2D
## examples/enroll_verify/enroll_verify.gd
## 里程碑 5 验证脚本：注册 / 验证 / 识别 / 删除 / 清空（含知情同意提示）
##
## 隐私提示：
##   声纹属于生物识别信息。本示例在“注册”前要求勾选知情同意，
##   所有 embedding 仅写入本机 user://voiceprint_store.vpdb，不联网、不上传。

@onready var _speaker_id_edit: LineEdit = $UI/SpeakerIdEdit
@onready var _wav_path_edit: LineEdit = $UI/WavPathEdit
@onready var _consent_check: CheckBox = $UI/ConsentCheck
@onready var _load_model_button: Button = $UI/LoadModelButton
@onready var _start_button: Button = $UI/StartCaptureButton
@onready var _stop_button: Button = $UI/StopCaptureButton
@onready var _enroll_button: Button = $UI/EnrollButton
@onready var _verify_button: Button = $UI/VerifyButton
@onready var _identify_button: Button = $UI/IdentifyButton
@onready var _enroll_wav_button: Button = $UI/EnrollFromWavButton
@onready var _verify_wav_button: Button = $UI/VerifyFromWavButton
@onready var _identify_wav_button: Button = $UI/IdentifyFromWavButton
@onready var _remove_button: Button = $UI/RemoveButton
@onready var _list_button: Button = $UI/ListButton
@onready var _clear_button: Button = $UI/ClearAllButton
@onready var _status_label: Label = $UI/StatusLabel
@onready var _log_label: Label = $UI/LogLabel

var _voiceprint: Node = null


func _ready() -> void:
	_load_model_button.pressed.connect(_on_load_model_pressed)
	_start_button.pressed.connect(_on_start_capture)
	_stop_button.pressed.connect(_on_stop_capture)
	_enroll_button.pressed.connect(_on_enroll)
	_verify_button.pressed.connect(_on_verify)
	_identify_button.pressed.connect(_on_identify)
	_enroll_wav_button.pressed.connect(_on_enroll_from_wav)
	_verify_wav_button.pressed.connect(_on_verify_from_wav)
	_identify_wav_button.pressed.connect(_on_identify_from_wav)
	_remove_button.pressed.connect(_on_remove)
	_list_button.pressed.connect(_on_list)
	_clear_button.pressed.connect(_on_clear_all)

	_voiceprint = _resolve_voiceprint()
	if _voiceprint == null:
		_status_label.text = "状态：GDExtension 未加载（先编译并放入 addons/voiceprint/lib/）"
		return

	_voiceprint.connect("enrollment_finished", _on_enrollment_finished)
	_voiceprint.connect("verification_finished", _on_verification_finished)
	_voiceprint.connect("identification_finished", _on_identification_finished)
	_voiceprint.connect("error_occurred", _on_error_occurred)

	_append_log("[INFO] sherpa-onnx 后端已编译：%s" % str(bool(_voiceprint.call("is_backend_compiled"))))
	_append_log("[INFO] 声纹库：%s" % str(_voiceprint.call("get_store_path")))
	_append_log("[提醒] 声纹是生物识别数据：本示例只在本机保存 embedding，不上传。注册前请勾选知情同意。")
	_update_status()


func _resolve_voiceprint() -> Node:
	var existing: Node = get_node_or_null("voiceprint")
	if existing != null and existing.has_method("enroll"):
		return existing
	if ClassDB.class_exists("Voiceprint"):
		var created: Variant = ClassDB.instantiate("Voiceprint")
		var created_node: Node = created as Node
		if created_node != null:
			created_node.name = "voiceprint"
			add_child(created_node)
			return created_node
	return existing


# ---------------------------------------------------------------------------
# 基础操作
# ---------------------------------------------------------------------------
func _on_load_model_pressed() -> void:
	if _voiceprint == null:
		return
	var code: int = int(_voiceprint.call("load_model"))
	if code == 0:
		_append_log("[OK] 模型加载成功，维度 = %d" % int(_voiceprint.call("get_embedding_dim")))
	else:
		_append_log("[ERROR] 加载模型失败 %d：%s" % [code, str(_voiceprint.call("get_last_error_message"))])
	_update_status()


func _on_start_capture() -> void:
	if _voiceprint == null:
		return
	_voiceprint.call("clear_capture")
	var code: int = int(_voiceprint.call("start_capture"))
	_append_log("[INFO] start_capture 返回 %d%s" % [code, "" if code == 0 else "：" + str(_voiceprint.call("get_last_error_message"))])
	_update_status()


func _on_stop_capture() -> void:
	if _voiceprint == null:
		return
	_voiceprint.call("stop_capture")
	var stats: Dictionary = _voiceprint.call("get_capture_stats")
	_append_log("[INFO] 已停止采集，累计 %.2f 秒" % float(stats.get("recorded_seconds", 0.0)))
	_update_status()


# ---------------------------------------------------------------------------
# 注册 / 验证 / 识别（麦克风）
# ---------------------------------------------------------------------------
func _on_enroll() -> void:
	if not _check_consent():
		return
	var speaker_id: String = _speaker_id_edit.text.strip_edges()
	if speaker_id.is_empty():
		_append_log("[WARN] 请先填写 speaker_id")
		return
	var code: int = int(_voiceprint.call("enroll", speaker_id, null))
	_append_log("[INFO] enroll 提交返回 %d%s" % [code, "" if code == 0 else "：" + str(_voiceprint.call("get_last_error_message"))])


func _on_verify() -> void:
	var speaker_id: String = _speaker_id_edit.text.strip_edges()
	if speaker_id.is_empty():
		_append_log("[WARN] 请先填写 speaker_id")
		return
	var code: int = int(_voiceprint.call("verify", speaker_id, null))
	_append_log("[INFO] verify 提交返回 %d%s" % [code, "" if code == 0 else "：" + str(_voiceprint.call("get_last_error_message"))])


func _on_identify() -> void:
	var code: int = int(_voiceprint.call("identify", null))
	_append_log("[INFO] identify 提交返回 %d%s" % [code, "" if code == 0 else "：" + str(_voiceprint.call("get_last_error_message"))])


# ---------------------------------------------------------------------------
# 注册 / 验证 / 识别（WAV 文件，便于无麦克风环境验证）
# ---------------------------------------------------------------------------
func _on_enroll_from_wav() -> void:
	if not _check_consent():
		return
	var speaker_id: String = _speaker_id_edit.text.strip_edges()
	var wav_path: String = _wav_path_edit.text.strip_edges()
	if speaker_id.is_empty() or wav_path.is_empty():
		_append_log("[WARN] 需要 speaker_id 与 WAV 路径")
		return
	var code: int = int(_voiceprint.call("enroll_from_wav", speaker_id, wav_path))
	_append_log("[INFO] enroll_from_wav 提交返回 %d%s" % [code, "" if code == 0 else "：" + str(_voiceprint.call("get_last_error_message"))])


func _on_verify_from_wav() -> void:
	var speaker_id: String = _speaker_id_edit.text.strip_edges()
	var wav_path: String = _wav_path_edit.text.strip_edges()
	if speaker_id.is_empty() or wav_path.is_empty():
		_append_log("[WARN] 需要 speaker_id 与 WAV 路径")
		return
	var code: int = int(_voiceprint.call("verify_from_wav", speaker_id, wav_path))
	_append_log("[INFO] verify_from_wav 提交返回 %d%s" % [code, "" if code == 0 else "：" + str(_voiceprint.call("get_last_error_message"))])


func _on_identify_from_wav() -> void:
	var wav_path: String = _wav_path_edit.text.strip_edges()
	if wav_path.is_empty():
		_append_log("[WARN] 需要 WAV 路径")
		return
	var code: int = int(_voiceprint.call("identify_from_wav", wav_path))
	_append_log("[INFO] identify_from_wav 提交返回 %d%s" % [code, "" if code == 0 else "：" + str(_voiceprint.call("get_last_error_message"))])


# ---------------------------------------------------------------------------
# 管理
# ---------------------------------------------------------------------------
func _on_remove() -> void:
	var speaker_id: String = _speaker_id_edit.text.strip_edges()
	if speaker_id.is_empty():
		_append_log("[WARN] 请先填写要删除的 speaker_id")
		return
	var ok: bool = bool(_voiceprint.call("remove_speaker", speaker_id))
	_append_log("%s 删除 %s" % ["[OK]" if ok else "[ERROR]", speaker_id])
	_update_status()


func _on_list() -> void:
	var speakers: Array = _voiceprint.call("list_speakers")
	_append_log("[INFO] 已注册 %d 人：" % speakers.size())
	for item in speakers:
		var entry: Dictionary = item
		_append_log("  - %s（模板 %d 条，创建于 %d）" % [
			str(entry.get("speaker_id", "")),
			int(entry.get("template_count", 0)),
			int(entry.get("created_at_ms", 0)),
		])
	_update_status()


func _on_clear_all() -> void:
	var ok: bool = bool(_voiceprint.call("clear_all"))
	_append_log("%s 已清空全部声纹（含本地文件删除）" % ("[OK]" if ok else "[ERROR]"))
	_update_status()


# ---------------------------------------------------------------------------
# 信号回调
# ---------------------------------------------------------------------------
func _on_enrollment_finished(speaker_id: String, ok: bool) -> void:
	var result: Dictionary = _voiceprint.call("get_last_enroll_result")
	_append_log("%s enrollment_finished：%s | 维度 %d | 耗时 %.1f ms" % [
		"[OK]" if ok else "[FAIL]",
		speaker_id,
		int(result.get("dim", 0)),
		float(_voiceprint.call("get_last_embedding_info").get("elapsed_ms", 0.0)),
	])
	_update_status()


func _on_verification_finished(speaker_id: String, score: float, ok: bool) -> void:
	var result: Dictionary = _voiceprint.call("get_last_verify_result")
	_append_log("%s verification_finished：%s | score=%.4f | 阈值=%.3f | found=%s" % [
		"[PASS]" if ok else "[FAIL]",
		speaker_id,
		score,
		float(result.get("threshold", 0.0)),
		str(result.get("found", false)),
	])
	_update_status()


func _on_identification_finished(speaker_id: String, score: float) -> void:
	var result: Dictionary = _voiceprint.call("get_last_identify_result")
	_append_log("[INFO] identification_finished：%s | score=%.4f | 最高候选=%s | 库内人数=%d" % [
		speaker_id,
		score,
		str(result.get("best_candidate", "")),
		int(result.get("speaker_count", 0)),
	])
	_update_status()


func _on_error_occurred(code: int, message: String) -> void:
	_append_log("[ERROR] %d：%s" % [code, message])


# ---------------------------------------------------------------------------
# 辅助
# ---------------------------------------------------------------------------
func _check_consent() -> bool:
	if _consent_check.button_pressed:
		return true
	_append_log("[WARN] 注册前必须勾选知情同意：声纹是生物识别数据，请确保已获得该说话人许可。")
	return false


func _update_status() -> void:
	if _voiceprint == null:
		_status_label.text = "状态：GDExtension 未加载"
		return
	var info: Dictionary = _voiceprint.call("get_store_info")
	_status_label.text = "\n".join([
		"模型：%s（维度 %d）" % [
			"已加载" if bool(_voiceprint.call("is_model_loaded")) else "未加载",
			int(_voiceprint.call("get_embedding_dim")),
		],
		"采集：%s" % ("运行中" if bool(_voiceprint.call("is_capturing")) else "未运行"),
		"声纹库：%s" % str(info.get("path", "")),
		"已注册人数：%d | 库维度：%d | 文件存在：%s" % [
			int(info.get("speaker_count", 0)),
			int(info.get("dim", 0)),
			str(info.get("file_exists", false)),
		],
		"阈值：%.3f（初始占位值，需按自有录音校准）" % float(_voiceprint.get("threshold")),
	])


func _append_log(line: String) -> void:
	if _log_label.text.is_empty():
		_log_label.text = line
	else:
		_log_label.text += "\n" + line
