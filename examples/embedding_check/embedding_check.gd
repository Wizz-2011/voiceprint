extends Node2D
## examples/embedding_check/embedding_check.gd
## 里程碑 4 验证脚本：离线 WAV → 16 kHz 单声道 → sherpa-onnx → 192 维 embedding
##
## 判定“成功”的标准：
##   1. sherpa-onnx 后端已编译（Voiceprint.is_backend_compiled() == true）；
##   2. load_model() 返回 0，get_embedding_dim() 返回 192（CAM++ 中文 16k）；
##   3. 点“计算 embedding”后，状态区给出维度、耗时、L2 范数与部分分量；
##   4. 同一段音频重复计算，余弦相似度应接近 1.0（自比对 sanity check）。

const SELF_SIM_THRESHOLD := 0.999

@onready var _model_path_edit: LineEdit = $UI/ModelPathEdit
@onready var _wav_path_edit: LineEdit = $UI/WavPathEdit
@onready var _load_button: Button = $UI/LoadModelButton
@onready var _pick_button: Button = $UI/PickWavButton
@onready var _compute_button: Button = $UI/ComputeButton
@onready var _status_label: Label = $UI/StatusLabel
@onready var _log_label: Label = $UI/LogLabel
@onready var _file_dialog: FileDialog = $UI/FileDialog

var _voiceprint: Node = null
var _last_embedding: PackedFloat32Array = PackedFloat32Array()


func _ready() -> void:
	_load_button.pressed.connect(_on_load_model_pressed)
	_pick_button.pressed.connect(_on_pick_wav_pressed)
	_compute_button.pressed.connect(_on_compute_pressed)
	_file_dialog.file_selected.connect(_on_file_selected)

	_voiceprint = _resolve_voiceprint()
	if _voiceprint == null:
		_status_label.text = "状态：GDExtension 未加载（请先编译并放入 addons/voiceprint/lib/）"
		return

	_voiceprint.connect("embedding_finished", _on_embedding_finished)
	_voiceprint.connect("error_occurred", _on_error_occurred)

	var backend_compiled: bool = bool(_voiceprint.call("is_backend_compiled"))
	_append_log("[INFO] sherpa-onnx 后端已编译：%s" % str(backend_compiled))
	if not backend_compiled:
		_append_log("[WARN] 当前构建未链接 sherpa-onnx：请用 scons ... sherpa_onnx=yes 重新编译。")

	_model_path_edit.text = str(_voiceprint.get("model_path"))
	_append_log("[INFO] 模型真实路径解析结果：%s" % str(_voiceprint.call("get_model_filesystem_path")))
	_update_status()


func _resolve_voiceprint() -> Node:
	var existing: Node = get_node_or_null("voiceprint")
	if existing != null and existing.has_method("load_model"):
		return existing
	if ClassDB.class_exists("Voiceprint"):
		var created: Variant = ClassDB.instantiate("Voiceprint")
		var created_node: Node = created as Node
		if created_node != null:
			created_node.name = "voiceprint"
			add_child(created_node)
			return created_node
	return existing


func _on_load_model_pressed() -> void:
	if _voiceprint == null:
		return

	# 允许在检查器里改不了时，用 LineEdit 里的值覆盖
	var typed_path: String = _model_path_edit.text.strip_edges()
	if not typed_path.is_empty():
		_voiceprint.set("model_path", typed_path)

	var code: int = int(_voiceprint.call("load_model"))
	if code == 0:
		_append_log("[OK] 模型加载成功，embedding 维度 = %d" % int(_voiceprint.call("get_embedding_dim")))
	else:
		_append_log("[ERROR] load_model 失败，错误码 %d：%s" % [code, str(_voiceprint.call("get_last_error_message"))])
	_update_status()


func _on_pick_wav_pressed() -> void:
	_file_dialog.popup_centered_ratio(0.6)


func _on_file_selected(path: String) -> void:
	_wav_path_edit.text = path
	_append_log("[INFO] 已选择 WAV：%s" % path)


func _on_compute_pressed() -> void:
	if _voiceprint == null:
		return
	if not bool(_voiceprint.call("is_model_loaded")):
		_append_log("[ERROR] 模型未加载，先点“加载模型”。")
		return

	var wav_path: String = _wav_path_edit.text.strip_edges()
	if wav_path.is_empty():
		_append_log("[WARN] 请先选择或填写一个 16 kHz/44.1 kHz 的 WAV 文件路径。")
		return

	var code: int = int(_voiceprint.call("request_embedding_from_wav", wav_path))
	if code == 0:
		_append_log("[INFO] 已提交推理任务，等待 embedding_finished 信号……")
	else:
		_append_log("[ERROR] 提交失败，错误码 %d：%s" % [code, str(_voiceprint.call("get_last_error_message"))])


func _on_embedding_finished(embedding: PackedFloat32Array, source: String) -> void:
	var info: Dictionary = _voiceprint.call("get_last_embedding_info")
	var dim: int = int(info.get("dim", embedding.size()))
	var elapsed: float = float(info.get("elapsed_ms", 0.0))
	var l2: float = float(info.get("l2_norm", 0.0))
	var duration: float = float(info.get("duration_seconds", 0.0))

	_append_log("[OK] embedding 完成 | 来源 %s" % source)
	_append_log("  维度 = %d | 音频时长 = %.2f s | 推理耗时 = %.1f ms | L2 = %.4f" % [dim, duration, elapsed, l2])
	_append_log("  前 8 个分量：%s" % _format_head(embedding, 8))

	# 自比对 sanity check：同一段音频两次推理的余弦相似度应接近 1
	if not _last_embedding.is_empty() and _last_embedding.size() == embedding.size():
		var sim: float = _cosine_similarity(_last_embedding, embedding)
		_append_log("  与上一次结果的余弦相似度 = %.6f（应 >= %.3f）" % [sim, SELF_SIM_THRESHOLD])
	_last_embedding = embedding

	if dim != 192:
		_append_log("  [WARN] CAM++ 中文 16k 期望 192 维，实际 %d 维，请核对模型文件。" % dim)
	_update_status()


func _on_error_occurred(code: int, message: String) -> void:
	_append_log("[ERROR] %d：%s" % [code, message])
	_update_status()


func _update_status() -> void:
	if _voiceprint == null:
		_status_label.text = "状态：GDExtension 未加载"
		return

	var loaded: bool = bool(_voiceprint.call("is_model_loaded"))
	var dim: int = int(_voiceprint.call("get_embedding_dim"))
	var backend: bool = bool(_voiceprint.call("is_backend_compiled"))
	_status_label.text = "\n".join([
		"sherpa-onnx 后端：%s" % ("已编译" if backend else "未编译（sherpa_onnx=no）"),
		"模型已加载：%s" % ("是" if loaded else "否"),
		"embedding 维度：%d" % dim,
		"任务运行中：%s" % str(bool(_voiceprint.call("is_embedding_job_running"))),
	])


func _format_head(values: PackedFloat32Array, count: int) -> String:
	var parts: PackedStringArray = PackedStringArray()
	var limit: int = mini(count, values.size())
	for i in limit:
		parts.append("%.4f" % values[i])
	return ", ".join(parts)


func _cosine_similarity(a: PackedFloat32Array, b: PackedFloat32Array) -> float:
	if a.size() != b.size() or a.is_empty():
		return 0.0
	var dot: float = 0.0
	var norm_a: float = 0.0
	var norm_b: float = 0.0
	for i in a.size():
		dot += a[i] * b[i]
		norm_a += a[i] * a[i]
		norm_b += b[i] * b[i]
	if norm_a <= 0.0 or norm_b <= 0.0:
		return 0.0
	return dot / (sqrt(norm_a) * sqrt(norm_b))


func _append_log(line: String) -> void:
	if _log_label.text.is_empty():
		_log_label.text = line
	else:
		_log_label.text += "\n" + line
