extends Node2D
## examples/mic_capture/mic_capture.gd
## 里程碑 3 验证脚本：麦克风采集 → 降混单声道 → 重采样 16 kHz → 分帧 + VAD 统计。
##
## 验证方式：
##   1. 开始采集，对着麦克风说话，观察状态标签里的源采样率、累计秒数、VAD 语音占比；
##   2. 停止采集后点“导出 WAV”，得到 16 kHz 单声道 PCM16 文件，用播放器听是否正常
##      （若重采样有问题，会听到明显金属声或变调）。

const TARGET_RATE := 16000
const STATUS_REFRESH_INTERVAL := 0.2

@onready var _start_button: Button = $UI/StartButton
@onready var _stop_button: Button = $UI/StopButton
@onready var _export_button: Button = $UI/ExportButton
@onready var _status_label: Label = $UI/StatusLabel
@onready var _log_label: Label = $UI/LogLabel

var _voiceprint: Node = null
var _refresh_timer: float = 0.0


func _ready() -> void:
	_start_button.pressed.connect(_on_start_pressed)
	_stop_button.pressed.connect(_on_stop_pressed)
	_export_button.pressed.connect(_on_export_pressed)

	_voiceprint = _resolve_voiceprint()
	if _voiceprint == null:
		_append_log("[ERROR] 找不到 voiceprint 节点：请先编译 GDExtension 并放入 addons/voiceprint/lib/。")
		_status_label.text = "状态：GDExtension 未加载"
		return

	_append_log("[INFO] voiceprint 节点已就绪，类型：%s" % _voiceprint.get_class())
	_append_log("[INFO] 输入开关 audio/driver/enable_input = %s" % str(_voiceprint.call("get_input_enabled")))
	if not bool(_voiceprint.call("get_input_enabled")):
		_append_log("[WARN] 未开启音频输入：项目设置 → 音频 → 启用输入（audio/driver/enable_input），改完需重启项目。")

	_update_status()


func _resolve_voiceprint() -> Node:
	var existing: Node = get_node_or_null("voiceprint")
	if existing != null and existing.has_method("start_capture"):
		return existing
	if ClassDB.class_exists("Voiceprint"):
		var created: Variant = ClassDB.instantiate("Voiceprint")
		var created_node: Node = created as Node
		if created_node != null:
			created_node.name = "voiceprint"
			add_child(created_node)
			return created_node
	return existing


func _process(delta: float) -> void:
	_refresh_timer += delta
	if _refresh_timer >= STATUS_REFRESH_INTERVAL:
		_refresh_timer = 0.0
		_update_status()


func _on_start_pressed() -> void:
	if _voiceprint == null:
		_append_log("[ERROR] voiceprint 节点缺失。")
		return

	# 每次录音从零开始，避免与上一段拼接
	_voiceprint.call("clear_capture")
	var code: Variant = _voiceprint.call("start_capture")
	var code_int: int = int(code)
	if code_int == 0:
		_append_log("[INFO] start_capture 成功（错误码 0）")
	else:
		_append_log("[ERROR] start_capture 失败，错误码 %d：%s" % [code_int, str(_voiceprint.call("get_last_error_message"))])
	_update_status()


func _on_stop_pressed() -> void:
	if _voiceprint == null:
		return
	_voiceprint.call("stop_capture")
	_append_log("[INFO] stop_capture 已调用")
	_update_status()


func _on_export_pressed() -> void:
	if _voiceprint == null:
		return

	var samples: PackedFloat32Array = _voiceprint.call("take_pcm_16k")
	if samples.is_empty():
		_append_log("[WARN] 没有可导出的样本：请先录音，或录音时间太短。")
		return

	var wav := AudioStreamWAV.new()
	wav.format = AudioStreamWAV.FORMAT_16_BITS
	wav.mix_rate = TARGET_RATE
	wav.stereo = false
	wav.data = _float32_to_pcm16(samples)

	var timestamp := Time.get_datetime_string_from_system().replace(":", "-")
	var path := "user://voiceprint_capture_%s.wav" % timestamp
	var err := wav.save_to_wav(path)
	if err == OK:
		_append_log("[OK] 已导出 %d 个样本（%.2f 秒）到 %s" % [
			samples.size(),
			float(samples.size()) / float(TARGET_RATE),
			ProjectSettings.globalize_path(path),
		])
	else:
		_append_log("[ERROR] 导出 WAV 失败，错误码 %d" % err)


## float32 [-1,1] → 16 bit 小端 PCM
func _float32_to_pcm16(samples: PackedFloat32Array) -> PackedByteArray:
	var data := PackedByteArray()
	data.resize(samples.size() * 2)
	for i in samples.size():
		var clamped: float = clampf(samples[i], -1.0, 1.0)
		data.encode_s16(i * 2, int(clamped * 32767.0))
	return data


func _update_status() -> void:
	if _voiceprint == null:
		_status_label.text = "状态：GDExtension 未加载"
		return

	var stats: Dictionary = _voiceprint.call("get_capture_stats")
	if stats.is_empty():
		_status_label.text = "状态：无统计数据"
		return

	var running: bool = bool(stats.get("running", false))
	var source_rate: float = float(stats.get("source_sample_rate", 0.0))
	var target_rate: int = int(stats.get("target_sample_rate", TARGET_RATE))
	var recorded_seconds: float = float(stats.get("recorded_seconds", 0.0))
	var vad_ratio: float = float(stats.get("vad_speech_ratio", 0.0))
	var vad_frames: int = int(stats.get("vad_speech_frames", 0))
	var total_frames: int = int(stats.get("vad_total_frames", 0))
	var frame_length: int = int(stats.get("frame_length", 0))
	var hop_length: int = int(stats.get("hop_length", 0))

	_status_label.text = "\n".join([
		"采集状态：%s" % ("运行中" if running else "已停止"),
		"采样率：源 %.0f Hz → 目标 %d Hz" % [source_rate, target_rate],
		"已录时长：%.2f 秒（%d 个 16 kHz 样本）" % [recorded_seconds, int(stats.get("recorded_samples", 0))],
		"分帧：窗 %d 样本 / 移 %d 样本（25 ms / 10 ms @16k）" % [frame_length, hop_length],
		"VAD：语音帧 %d / %d，占比 %.1f%%" % [vad_frames, total_frames, vad_ratio * 100.0],
	])


func _append_log(line: String) -> void:
	if _log_label.text.is_empty():
		_log_label.text = line
	else:
		_log_label.text += "\n" + line
