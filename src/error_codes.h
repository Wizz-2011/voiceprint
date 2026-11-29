// src/error_codes.h
// Voiceprint 插件统一错误码
//
// 约定：
// 1. 0 表示成功；1xxx 音频/采集；2xxx 模型/推理；3xxx 存储；9xxx 平台能力。
// 2. 通过 Voiceprint.get_last_error() / get_last_error_message() 读取，
//    并通过 error_occurred(code, message) 信号派发。

#ifndef VOICEPRINT_ERROR_CODES_H
#define VOICEPRINT_ERROR_CODES_H

namespace voiceprint {

enum ErrorCode {
	ERR_OK = 0,

	// ---- 音频采集 / 音频文件（1xxx）----
	ERR_AUDIO_ALREADY_RUNNING = 1101,
	ERR_AUDIO_INPUT_DISABLED = 1102,
	ERR_AUDIO_BUS_CREATE_FAILED = 1103,
	ERR_AUDIO_EFFECT_CREATE_FAILED = 1104,
	ERR_AUDIO_PLAYER_CREATE_FAILED = 1105,
	ERR_AUDIO_NOT_RUNNING = 1106,
	ERR_AUDIO_MIC_PERMISSION_DENIED = 1107,
	ERR_AUDIO_TOO_SHORT = 1108,
	ERR_WAV_LOAD_FAILED = 1109,

	// ---- 模型/推理（2xxx）----
	ERR_MODEL_MISSING = 2101,
	ERR_MODEL_LOAD_FAILED = 2102,
	ERR_EMBEDDING_DIM_MISMATCH = 2103,
	ERR_BACKEND_DISABLED = 2104,
	ERR_JOB_BUSY = 2105,
	ERR_EMBEDDING_EMPTY = 2106,

	// ---- 存储 / 声纹库（3xxx）----
	ERR_STORAGE_READ_FAILED = 3101,
	ERR_STORAGE_WRITE_FAILED = 3102,
	ERR_SPEAKER_ID_DUPLICATE = 3103,
	ERR_SPEAKER_NOT_FOUND = 3104,
	ERR_SPEAKER_ID_INVALID = 3105,

	// ---- 平台能力（9xxx）----
	ERR_PLATFORM_UNSUPPORTED = 9101,
	ERR_NOT_IMPLEMENTED = 9102
};

inline const char *error_code_to_string(ErrorCode p_code) {
	switch (p_code) {
		case ERR_OK:
			return "OK";
		case ERR_AUDIO_ALREADY_RUNNING:
			return "音频采集已在运行";
		case ERR_AUDIO_INPUT_DISABLED:
			return "未启用音频输入：请在项目设置 audio/driver/enable_input 中开启，并确认系统麦克风权限";
		case ERR_AUDIO_BUS_CREATE_FAILED:
			return "创建音频总线失败";
		case ERR_AUDIO_EFFECT_CREATE_FAILED:
			return "创建 AudioEffectCapture 失败";
		case ERR_AUDIO_PLAYER_CREATE_FAILED:
			return "创建 AudioStreamPlayer 失败";
		case ERR_AUDIO_NOT_RUNNING:
			return "音频采集尚未启动";
		case ERR_AUDIO_MIC_PERMISSION_DENIED:
			return "麦克风权限被拒绝";
		case ERR_AUDIO_TOO_SHORT:
			return "有效语音过短，无法提取 embedding（建议 >= 1 秒语音）";
		case ERR_WAV_LOAD_FAILED:
			return "WAV 文件读取或解析失败";
		case ERR_MODEL_MISSING:
			return "模型文件不存在";
		case ERR_MODEL_LOAD_FAILED:
			return "模型加载失败（或模型尚未加载）";
		case ERR_EMBEDDING_DIM_MISMATCH:
			return "embedding 维度与已注册数据不一致";
		case ERR_BACKEND_DISABLED:
			return "编译时未启用 sherpa-onnx：请用 scons sherpa_onnx=yes 重新构建";
		case ERR_JOB_BUSY:
			return "已有任务在运行，请稍后重试";
		case ERR_EMBEDDING_EMPTY:
			return "推理返回空 embedding";
		case ERR_STORAGE_READ_FAILED:
			return "声纹库读取失败";
		case ERR_STORAGE_WRITE_FAILED:
			return "声纹库写入失败";
		case ERR_SPEAKER_ID_DUPLICATE:
			return "speaker_id 已存在";
		case ERR_SPEAKER_NOT_FOUND:
			return "speaker_id 不存在";
		case ERR_SPEAKER_ID_INVALID:
			return "speaker_id 非法（不能为空）";
		case ERR_PLATFORM_UNSUPPORTED:
			return "当前平台不支持该能力（Web 请使用离线音频文件分析）";
		case ERR_NOT_IMPLEMENTED:
			return "该功能尚未实现";
		default:
			return "未知错误";
	}
}

} // namespace voiceprint

#endif // VOICEPRINT_ERROR_CODES_H
