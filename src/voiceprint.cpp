// src/voiceprint.cpp
// Voiceprint 节点实现（里程碑 5：注册 / 验证 / 识别 + 本地声纹库）

#include "voiceprint.h"

#include <godot_cpp/classes/audio_stream_wav.hpp>
#include <godot_cpp/classes/dir_access.hpp>
#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/project_settings.hpp>
#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/core/binder_common.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/defs.hpp>
#include <godot_cpp/core/math.hpp>
#include <godot_cpp/godot.hpp>
#include <godot_cpp/variant/char_string.hpp>
#include <godot_cpp/variant/packed_byte_array.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <cmath>
#include <cstring>

#include "audio/audio_pipeline.h"
#include "audio/resampler.h"
#include "audio/wav_loader.h"
#include "error_codes.h"
#include "speaker/speaker_embedder.h"
#include "speaker/voice_store.h"

using namespace godot;

#define VOICEPRINT_PLUGIN_VERSION "0.5.0"

namespace {
// 最短有效语音样本数（16 kHz 下 0.25 秒）
constexpr int MIN_EMBEDDING_SAMPLES = 4000;
} // namespace

// ---------------------------------------------------------------------------
// 静态信息
// ---------------------------------------------------------------------------
const char *Voiceprint::get_plugin_version() {
	return VOICEPRINT_PLUGIN_VERSION;
}

String Voiceprint::get_error_message(int32_t p_code) {
	return String(voiceprint::error_code_to_string(static_cast<voiceprint::ErrorCode>(p_code)));
}

bool Voiceprint::is_backend_compiled() {
	return voiceprint::SpeakerEmbedder::is_backend_compiled();
}

// ---------------------------------------------------------------------------
// 构造 / 析构
// ---------------------------------------------------------------------------
Voiceprint::Voiceprint() {
	set_name("voiceprint");
	audio_pipeline = std::make_unique<voiceprint::AudioPipeline>();
	embedder = std::make_unique<voiceprint::SpeakerEmbedder>();
	store = std::make_unique<voiceprint::VoiceStore>();
	set_process(true);
}

Voiceprint::~Voiceprint() {
	if (worker_thread.joinable()) {
		worker_thread.join();
	}
	if (audio_pipeline) {
		audio_pipeline->stop();
	}
	if (embedder) {
		embedder->unload();
	}
}

// ---------------------------------------------------------------------------
// 方法绑定
// ---------------------------------------------------------------------------
void Voiceprint::_bind_methods() {
	// ---- 基础 ----
	ClassDB::bind_method(D_METHOD("get_ready_state"), &Voiceprint::get_ready_state);
	ClassDB::bind_method(D_METHOD("get_ready_state_report"), &Voiceprint::get_ready_state_report);
	ClassDB::bind_static_method("Voiceprint", D_METHOD("get_plugin_version"), &Voiceprint::get_plugin_version);
	ClassDB::bind_static_method("Voiceprint", D_METHOD("get_error_message", "code"), &Voiceprint::get_error_message);
	ClassDB::bind_static_method("Voiceprint", D_METHOD("is_backend_compiled"), &Voiceprint::is_backend_compiled);

	// ---- 采集 ----
	ClassDB::bind_method(D_METHOD("start_capture"), &Voiceprint::start_capture);
	ClassDB::bind_method(D_METHOD("stop_capture"), &Voiceprint::stop_capture);
	ClassDB::bind_method(D_METHOD("is_capturing"), &Voiceprint::is_capturing);
	ClassDB::bind_method(D_METHOD("get_capture_stats"), &Voiceprint::get_capture_stats);
	ClassDB::bind_method(D_METHOD("take_pcm_16k"), &Voiceprint::take_pcm_16k);
	ClassDB::bind_method(D_METHOD("clear_capture"), &Voiceprint::clear_capture);
	ClassDB::bind_method(D_METHOD("get_input_enabled"), &Voiceprint::get_input_enabled);
	ClassDB::bind_method(D_METHOD("get_last_error"), &Voiceprint::get_last_error);
	ClassDB::bind_method(D_METHOD("get_last_error_message"), &Voiceprint::get_last_error_message);

	// ---- 模型 ----
	ClassDB::bind_method(D_METHOD("load_model"), &Voiceprint::load_model);
	ClassDB::bind_method(D_METHOD("unload_model"), &Voiceprint::unload_model);
	ClassDB::bind_method(D_METHOD("is_model_loaded"), &Voiceprint::is_model_loaded);
	ClassDB::bind_method(D_METHOD("get_embedding_dim"), &Voiceprint::get_embedding_dim);
	ClassDB::bind_method(D_METHOD("request_embedding_from_wav", "wav_path"), &Voiceprint::request_embedding_from_wav);
	ClassDB::bind_method(D_METHOD("request_embedding_from_capture"), &Voiceprint::request_embedding_from_capture);
	ClassDB::bind_method(D_METHOD("is_embedding_job_running"), &Voiceprint::is_embedding_job_running);
	ClassDB::bind_method(D_METHOD("get_last_embedding_info"), &Voiceprint::get_last_embedding_info);
	ClassDB::bind_method(D_METHOD("get_model_filesystem_path"), &Voiceprint::get_model_filesystem_path);

	// ---- 注册 / 验证 / 识别 ----
	ClassDB::bind_method(D_METHOD("enroll", "speaker_id", "audio"), &Voiceprint::enroll, DEFVAL(Ref<AudioStream>()));
	ClassDB::bind_method(D_METHOD("enroll_from_wav", "speaker_id", "wav_path"), &Voiceprint::enroll_from_wav);
	ClassDB::bind_method(D_METHOD("verify", "speaker_id", "audio"), &Voiceprint::verify, DEFVAL(Ref<AudioStream>()));
	ClassDB::bind_method(D_METHOD("verify_from_wav", "speaker_id", "wav_path"), &Voiceprint::verify_from_wav);
	ClassDB::bind_method(D_METHOD("identify", "audio"), &Voiceprint::identify, DEFVAL(Ref<AudioStream>()));
	ClassDB::bind_method(D_METHOD("identify_from_wav", "wav_path"), &Voiceprint::identify_from_wav);
	ClassDB::bind_method(D_METHOD("remove_speaker", "speaker_id"), &Voiceprint::remove_speaker);
	ClassDB::bind_method(D_METHOD("list_speakers"), &Voiceprint::list_speakers);
	ClassDB::bind_method(D_METHOD("clear_all"), &Voiceprint::clear_all);
	ClassDB::bind_method(D_METHOD("get_speaker_count"), &Voiceprint::get_speaker_count);
	ClassDB::bind_method(D_METHOD("get_store_info"), &Voiceprint::get_store_info);
	ClassDB::bind_method(D_METHOD("get_last_enroll_result"), &Voiceprint::get_last_enroll_result);
	ClassDB::bind_method(D_METHOD("get_last_verify_result"), &Voiceprint::get_last_verify_result);
	ClassDB::bind_method(D_METHOD("get_last_identify_result"), &Voiceprint::get_last_identify_result);

	// 由工作线程 call_deferred 触发
	ClassDB::bind_method(D_METHOD("_on_embedding_job_finished"), &Voiceprint::_on_embedding_job_finished);

	// ---- 属性 ----
	ClassDB::bind_method(D_METHOD("set_model_path", "model_path"), &Voiceprint::set_model_path);
	ClassDB::bind_method(D_METHOD("get_model_path"), &Voiceprint::get_model_path);
	ClassDB::bind_method(D_METHOD("set_threshold", "threshold"), &Voiceprint::set_threshold);
	ClassDB::bind_method(D_METHOD("get_threshold"), &Voiceprint::get_threshold);
	ClassDB::bind_method(D_METHOD("set_sample_rate", "sample_rate"), &Voiceprint::set_sample_rate);
	ClassDB::bind_method(D_METHOD("get_sample_rate"), &Voiceprint::get_sample_rate);
	ClassDB::bind_method(D_METHOD("set_capture_bus_name", "capture_bus_name"), &Voiceprint::set_capture_bus_name);
	ClassDB::bind_method(D_METHOD("get_capture_bus_name"), &Voiceprint::get_capture_bus_name);
	ClassDB::bind_method(D_METHOD("set_store_path", "store_path"), &Voiceprint::set_store_path);
	ClassDB::bind_method(D_METHOD("get_store_path"), &Voiceprint::get_store_path);
	ClassDB::bind_method(D_METHOD("set_vad_enabled", "vad_enabled"), &Voiceprint::set_vad_enabled);
	ClassDB::bind_method(D_METHOD("get_vad_enabled"), &Voiceprint::get_vad_enabled);
	ClassDB::bind_method(D_METHOD("set_num_threads", "num_threads"), &Voiceprint::set_num_threads);
	ClassDB::bind_method(D_METHOD("get_num_threads"), &Voiceprint::get_num_threads);

	ADD_PROPERTY(PropertyInfo(Variant::STRING, "model_path", PROPERTY_HINT_FILE, "*.onnx"), "set_model_path", "get_model_path");
	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "threshold", PROPERTY_HINT_RANGE, "0.0,1.0,0.001"), "set_threshold", "get_threshold");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "sample_rate", PROPERTY_HINT_RANGE, "8000,48000,1"), "set_sample_rate", "get_sample_rate");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "capture_bus_name"), "set_capture_bus_name", "get_capture_bus_name");
	ADD_PROPERTY(PropertyInfo(Variant::STRING, "store_path", PROPERTY_HINT_FILE, "*.vpdb"), "set_store_path", "get_store_path");
	ADD_PROPERTY(PropertyInfo(Variant::BOOL, "vad_enabled"), "set_vad_enabled", "get_vad_enabled");
	ADD_PROPERTY(PropertyInfo(Variant::INT, "num_threads", PROPERTY_HINT_RANGE, "1,8,1"), "set_num_threads", "get_num_threads");

	// ---- 信号 ----
	ADD_SIGNAL(MethodInfo("embedding_finished",
			PropertyInfo(Variant::PACKED_FLOAT32_ARRAY, "embedding"),
			PropertyInfo(Variant::STRING, "source")));
	ADD_SIGNAL(MethodInfo("enrollment_finished",
			PropertyInfo(Variant::STRING, "speaker_id"),
			PropertyInfo(Variant::BOOL, "ok")));
	ADD_SIGNAL(MethodInfo("verification_finished",
			PropertyInfo(Variant::STRING, "speaker_id"),
			PropertyInfo(Variant::FLOAT, "score"),
			PropertyInfo(Variant::BOOL, "ok")));
	ADD_SIGNAL(MethodInfo("identification_finished",
			PropertyInfo(Variant::STRING, "speaker_id"),
			PropertyInfo(Variant::FLOAT, "score")));
	ADD_SIGNAL(MethodInfo("error_occurred",
			PropertyInfo(Variant::INT, "code"),
			PropertyInfo(Variant::STRING, "message")));
}

// ---------------------------------------------------------------------------
// 节点通知
// ---------------------------------------------------------------------------
void Voiceprint::_enter_tree() {
	const Dictionary version_info = Engine::get_singleton()->get_version_info();
	const String godot_version = String(version_info.get("string", Variant("unknown")));
	const bool in_editor = Engine::get_singleton()->is_editor_hint();
	const String os_name = OS::get_singleton()->get_name();

	const String message = String("[Voiceprint] v") + VOICEPRINT_PLUGIN_VERSION +
			" 节点进入场景树 | Godot " + godot_version +
			" | 平台 " + os_name +
			" | 编辑器模式 " + (in_editor ? String("true") : String("false")) +
			" | sherpa-onnx 后端: " + (is_backend_compiled() ? String("已编译") : String("未编译(sherpa_onnx=no)"));
	UtilityFunctions::print(message);
}

void Voiceprint::_process(double p_delta) {
	(void)p_delta;
	if (audio_pipeline && audio_pipeline->is_running()) {
		audio_pipeline->pump();
	}
}

// ---------------------------------------------------------------------------
// 基础状态
// ---------------------------------------------------------------------------
bool Voiceprint::get_ready_state() const {
	return is_model_loaded() && is_backend_compiled();
}

String Voiceprint::get_ready_state_report() const {
	const String os_name = OS::get_singleton()->get_name();
	const bool capturing = is_capturing();

	String report;
	report += String("Voiceprint v") + VOICEPRINT_PLUGIN_VERSION + "\n";
	report += String("运行平台: ") + os_name + "\n";
	report += String("sherpa-onnx 后端已编译: ") + (is_backend_compiled() ? String("true") : String("false")) + "\n";
	report += String("模型已加载: ") + (is_model_loaded() ? String("true") : String("false")) + "\n";
	report += String("embedding 维度: ") + String::num_int64(get_embedding_dim()) + "\n";
	report += String("采集状态: ") + (capturing ? String("运行中") : String("未运行")) + "\n";
	report += String("已注册说话人: ") + String::num_int64(get_speaker_count()) + "\n";
	report += String("声纹库路径: ") + store_path + "\n";
	report += String("threshold = ") + String::num(threshold, 3) + "（初始占位值，需按自有录音校准）\n";
	report += String("输入开关(audio/driver/enable_input): ") + (get_input_enabled() ? String("true") : String("false")) + "\n";
	report += String("ready_state = ") + (get_ready_state() ? String("true") : String("false"));
	return report;
}

// ---------------------------------------------------------------------------
// 音频采集
// ---------------------------------------------------------------------------
int32_t Voiceprint::start_capture() {
	if (!audio_pipeline) {
		last_error = voiceprint::ERR_AUDIO_PLAYER_CREATE_FAILED;
		return last_error;
	}

	const int32_t code = static_cast<int32_t>(audio_pipeline->start(this, sample_rate, capture_bus_name));
	last_error = code;

	if (code == voiceprint::ERR_OK) {
		UtilityFunctions::print(String("[Voiceprint] 麦克风采集已启动 | 源采样率 ") +
				String::num(audio_pipeline->get_source_rate(), 0) + " Hz → 目标 " +
				String::num_int64(sample_rate) + " Hz | 总线 " + capture_bus_name);
	} else {
		UtilityFunctions::push_warning(String("[Voiceprint] start_capture 失败（") + String::num_int64(code) +
				"）：" + get_error_message(code));
	}
	return code;
}

void Voiceprint::stop_capture() {
	if (audio_pipeline && audio_pipeline->is_running()) {
		audio_pipeline->stop();
		UtilityFunctions::print("[Voiceprint] 麦克风采集已停止");
	} else {
		last_error = voiceprint::ERR_AUDIO_NOT_RUNNING;
	}
}

bool Voiceprint::is_capturing() const {
	return audio_pipeline && audio_pipeline->is_running();
}

Dictionary Voiceprint::get_capture_stats() const {
	Dictionary stats;
	if (audio_pipeline) {
		stats = audio_pipeline->get_stats();
	}
	stats["plugin_version"] = VOICEPRINT_PLUGIN_VERSION;
	stats["last_error"] = last_error;
	stats["vad_enabled"] = vad_enabled;
	if (!vad_enabled) {
		stats["vad_total_frames"] = 0;
		stats["vad_speech_frames"] = 0;
		stats["vad_speech_ratio"] = 0.0;
	}
	return stats;
}

PackedFloat32Array Voiceprint::take_pcm_16k() {
	PackedFloat32Array result;
	if (!audio_pipeline) {
		return result;
	}
	result = audio_pipeline->get_recorded();
	audio_pipeline->clear_recorded();
	return result;
}

void Voiceprint::clear_capture() {
	if (audio_pipeline) {
		audio_pipeline->clear_recorded();
	}
}

bool Voiceprint::get_input_enabled() const {
	const ProjectSettings *settings = ProjectSettings::get_singleton();
	if (settings == nullptr) {
		return false;
	}
	return bool(settings->get_setting("audio/driver/enable_input", false));
}

int32_t Voiceprint::get_last_error() const {
	return last_error;
}

String Voiceprint::get_last_error_message() const {
	return get_error_message(last_error);
}

// ---------------------------------------------------------------------------
// 模型
// ---------------------------------------------------------------------------
String Voiceprint::_resolve_model_filesystem_path(const String &p_path, String &r_note) const {
	r_note = String();
	if (p_path.is_empty()) {
		return String();
	}

	ProjectSettings *settings = ProjectSettings::get_singleton();

	if (p_path.begins_with("res://")) {
		const String global = (settings != nullptr) ? settings->globalize_path(p_path) : String();
		if (!global.is_empty() && FileAccess::file_exists(global)) {
			return global;
		}

		// 导出运行：res:// 在 PCK 内，复制到 user:// 缓存后交给原生库
		const PackedByteArray bytes = FileAccess::get_file_as_bytes(p_path);
		if (bytes.is_empty()) {
			r_note = String("无法从 res:// 读取模型：") + p_path;
			return String();
		}
		const String cache_dir = "user://voiceprint_models";
		DirAccess::make_dir_recursive_absolute(cache_dir);
		const String cache_path = cache_dir.path_join(p_path.get_file());

		Ref<FileAccess> out = FileAccess::open(cache_path, FileAccess::WRITE);
		if (out.is_null()) {
			r_note = String("无法写入模型缓存：") + cache_path;
			return String();
		}
		out->store_buffer(bytes);
		out->close();

		r_note = String("模型已从 PCK 复制到 ") + cache_path;
		return (settings != nullptr) ? settings->globalize_path(cache_path) : cache_path;
	}

	if (p_path.begins_with("user://")) {
		return (settings != nullptr) ? settings->globalize_path(p_path) : p_path;
	}
	return p_path;
}

int32_t Voiceprint::load_model() {
	if (!embedder) {
		embedder = std::make_unique<voiceprint::SpeakerEmbedder>();
	}
	if (!voiceprint::SpeakerEmbedder::is_backend_compiled()) {
		last_error = voiceprint::ERR_BACKEND_DISABLED;
		UtilityFunctions::push_warning(String("[Voiceprint] load_model 失败（2104）：") +
				get_error_message(voiceprint::ERR_BACKEND_DISABLED));
		return last_error;
	}
	if (worker_thread.joinable()) {
		worker_thread.join();
	}
	job_running = false;

	String note;
	const String fs_path = _resolve_model_filesystem_path(model_path, note);
	if (!note.is_empty()) {
		UtilityFunctions::print(String("[Voiceprint] ") + note);
	}
	if (fs_path.is_empty()) {
		last_error = voiceprint::ERR_MODEL_MISSING;
		return last_error;
	}

	const CharString fs_path_utf8 = fs_path.utf8();
	const int32_t code = static_cast<int32_t>(embedder->load(fs_path_utf8.get_data(), num_threads));
	last_error = code;

	if (code == voiceprint::ERR_OK) {
		UtilityFunctions::print(String("[Voiceprint] 模型加载成功 | embedding 维度 ") +
				String::num_int64(embedder->get_dim()) + " | 文件 " + fs_path);
		// 模型变了，声纹库需要按新维度重新校验
		store_loaded = false;
	} else {
		UtilityFunctions::push_warning(String("[Voiceprint] load_model 失败（") + String::num_int64(code) +
				"）：" + get_error_message(code) + " | 文件 " + fs_path);
	}
	return code;
}

void Voiceprint::unload_model() {
	if (worker_thread.joinable()) {
		worker_thread.join();
	}
	job_running = false;
	if (embedder) {
		embedder->unload();
	}
	last_embedding_info.clear();
	store_loaded = false;
}

bool Voiceprint::is_model_loaded() const {
	return embedder && embedder->is_loaded();
}

int32_t Voiceprint::get_embedding_dim() const {
	return embedder ? embedder->get_dim() : 0;
}

String Voiceprint::get_model_filesystem_path() const {
	String note;
	return _resolve_model_filesystem_path(model_path, note);
}

// ---------------------------------------------------------------------------
// 声纹库
// ---------------------------------------------------------------------------
bool Voiceprint::_ensure_store_loaded(String &r_error) {
	if (store_loaded && store) {
		return true;
	}
	if (!store) {
		store = std::make_unique<voiceprint::VoiceStore>();
	}
	const int dim = get_embedding_dim();
	if (!store->load(store_path, dim, r_error)) {
		last_error = voiceprint::ERR_STORAGE_READ_FAILED;
		return false;
	}
	store_loaded = true;
	return true;
}

bool Voiceprint::_save_store(String &r_error) {
	if (!store) {
		r_error = "声纹库未初始化";
		return false;
	}
	if (!store->save(store_path, r_error)) {
		last_error = voiceprint::ERR_STORAGE_WRITE_FAILED;
		return false;
	}
	return true;
}

int32_t Voiceprint::get_speaker_count() const {
	return (store && store_loaded) ? store->get_speaker_count() : 0;
}

Array Voiceprint::list_speakers() const {
	Array result;
	// const 方法内需要惰性加载，这里直接在本地判断文件存在性并给出摘要
	voiceprint::VoiceStore probe;
	String error;
	if (!probe.load(store_path, get_embedding_dim(), error)) {
		return result;
	}
	return probe.list_speakers();
}

Dictionary Voiceprint::get_store_info() const {
	Dictionary info;
	info["path"] = store_path;
	info["loaded"] = store_loaded;
	info["speaker_count"] = get_speaker_count();
	info["dim"] = (store && store_loaded) ? store->get_dim() : get_embedding_dim();
	info["model_version"] = (store && store_loaded)
			? String::utf8(store->get_model_version().c_str(), static_cast<int>(store->get_model_version().size()))
			: String();
	info["max_templates_per_speaker"] = voiceprint::VoiceStore::MAX_TEMPLATES_PER_SPEAKER;
	info["file_exists"] = FileAccess::file_exists(store_path);
	return info;
}

bool Voiceprint::remove_speaker(const String &p_speaker_id) {
	String error;
	if (!_ensure_store_loaded(error)) {
		UtilityFunctions::push_warning(String("[Voiceprint] remove_speaker 失败：") + error);
		return false;
	}
	if (!store->remove(p_speaker_id)) {
		last_error = voiceprint::ERR_SPEAKER_NOT_FOUND;
		return false;
	}
	if (!_save_store(error)) {
		UtilityFunctions::push_warning(String("[Voiceprint] remove_speaker 保存失败：") + error);
		return false;
	}
	last_error = voiceprint::ERR_OK;
	UtilityFunctions::print(String("[Voiceprint] 已删除说话人：") + p_speaker_id);
	return true;
}

bool Voiceprint::clear_all() {
	if (!store) {
		store = std::make_unique<voiceprint::VoiceStore>();
	}
	store->clear();
	store_loaded = true;

	if (FileAccess::file_exists(store_path)) {
		DirAccess::remove_absolute(store_path);
	}
	last_enroll_result.clear();
	last_verify_result.clear();
	last_identify_result.clear();
	last_error = voiceprint::ERR_OK;
	UtilityFunctions::print(String("[Voiceprint] 声纹库已清空（含文件删除）：") + store_path);
	return true;
}

// ---------------------------------------------------------------------------
// 音频样本收集
// ---------------------------------------------------------------------------
int32_t Voiceprint::_collect_samples_from_wav(const String &p_wav_path, std::vector<float> &r_samples, String &r_error) {
	voiceprint::WavData wav;
	if (!voiceprint::WavLoader::load(p_wav_path, wav, r_error)) {
		return voiceprint::ERR_WAV_LOAD_FAILED;
	}
	if (!voiceprint::WavLoader::to_16k_mono(wav, sample_rate, r_samples, r_error)) {
		return voiceprint::ERR_WAV_LOAD_FAILED;
	}
	return voiceprint::ERR_OK;
}

int32_t Voiceprint::_collect_samples_from_capture(std::vector<float> &r_samples, String &r_error) {
	r_samples.clear();
	if (!audio_pipeline) {
		r_error = "音频管线未初始化";
		return voiceprint::ERR_AUDIO_NOT_RUNNING;
	}
	const PackedFloat32Array &recorded = audio_pipeline->get_recorded();
	if (recorded.is_empty()) {
		r_error = "没有可用的麦克风音频：请先 start_capture() 采集一段语音";
		return voiceprint::ERR_AUDIO_TOO_SHORT;
	}
	r_samples.resize(static_cast<size_t>(recorded.size()));
	for (int i = 0; i < recorded.size(); ++i) {
		r_samples[static_cast<size_t>(i)] = recorded[i];
	}
	return voiceprint::ERR_OK;
}

int32_t Voiceprint::_collect_samples_from_audio(const Ref<AudioStream> &p_audio, std::vector<float> &r_samples, String &r_error) {
	r_samples.clear();
	if (p_audio.is_null()) {
		return _collect_samples_from_capture(r_samples, r_error);
	}

	Ref<AudioStreamWAV> wav = p_audio;
	if (wav.is_null()) {
		r_error = "目前只支持 AudioStreamWAV 作为 audio 参数；其他类型请改用 *_from_wav(path) 或麦克风采集";
		return voiceprint::ERR_PLATFORM_UNSUPPORTED;
	}

	const PackedByteArray data = wav->get_data();
	const int format = wav->get_format();
	const int source_rate = wav->get_mix_rate();
	const int channels = wav->get_stereo() ? 2 : 1;
	if (data.is_empty()) {
		r_error = "AudioStreamWAV 没有 PCM 数据";
		return voiceprint::ERR_WAV_LOAD_FAILED;
	}

	const int64_t byte_size = data.size();
	const uint8_t *ptr = data.ptr();
	std::vector<float> mono;

	if (format == AudioStreamWAV::FORMAT_16_BITS) {
		const int64_t frames = byte_size / (2 * channels);
		mono.resize(static_cast<size_t>(frames));
		for (int64_t i = 0; i < frames; ++i) {
			float sum = 0.0f;
			for (int c = 0; c < channels; ++c) {
				int16_t value = 0;
				std::memcpy(&value, ptr + (i * channels + c) * 2, sizeof(int16_t));
				sum += static_cast<float>(value) / 32768.0f;
			}
			mono[static_cast<size_t>(i)] = sum / static_cast<float>(channels);
		}
	} else if (format == AudioStreamWAV::FORMAT_8_BITS) {
		const int64_t frames = byte_size / channels;
		mono.resize(static_cast<size_t>(frames));
		for (int64_t i = 0; i < frames; ++i) {
			float sum = 0.0f;
			for (int c = 0; c < channels; ++c) {
				sum += (static_cast<float>(ptr[i * channels + c]) - 128.0f) / 128.0f;
			}
			mono[static_cast<size_t>(i)] = sum / static_cast<float>(channels);
		}
	} else {
		r_error = "不支持的 AudioStreamWAV 格式（仅支持 8 / 16 bit PCM）";
		return voiceprint::ERR_WAV_LOAD_FAILED;
	}

	if (source_rate == sample_rate) {
		r_samples = std::move(mono);
	} else {
		voiceprint::Resampler resampler;
		resampler.configure(static_cast<double>(source_rate), static_cast<double>(sample_rate));
		resampler.process(mono.data(), static_cast<int>(mono.size()), r_samples);
	}
	return voiceprint::ERR_OK;
}

int32_t Voiceprint::_collect_samples(const Ref<AudioStream> &p_audio, const String &p_wav_path,
		std::vector<float> &r_samples, String &r_error) {
	if (!p_wav_path.is_empty()) {
		return _collect_samples_from_wav(p_wav_path, r_samples, r_error);
	}
	return _collect_samples_from_audio(p_audio, r_samples, r_error);
}

// ---------------------------------------------------------------------------
// 任务提交
// ---------------------------------------------------------------------------
int32_t Voiceprint::_submit_samples(int32_t p_kind, const String &p_speaker_id,
		const std::vector<float> &p_samples_16k, const String &p_source) {
	if (!embedder || !embedder->is_loaded()) {
		last_error = voiceprint::ERR_MODEL_LOAD_FAILED;
		UtilityFunctions::push_warning("[Voiceprint] 模型未加载，请先调用 load_model()");
		return last_error;
	}
	if (job_running.load()) {
		last_error = voiceprint::ERR_JOB_BUSY;
		UtilityFunctions::push_warning("[Voiceprint] 已有任务在运行，请等待完成");
		return last_error;
	}
	if (static_cast<int>(p_samples_16k.size()) < MIN_EMBEDDING_SAMPLES) {
		last_error = voiceprint::ERR_AUDIO_TOO_SHORT;
		UtilityFunctions::push_warning(String("[Voiceprint] 音频过短：") +
				String::num_int64(static_cast<int64_t>(p_samples_16k.size())) + " 样本");
		return last_error;
	}
	if (worker_thread.joinable()) {
		worker_thread.join(); // 上一轮已结束，回收线程
	}

	{
		std::lock_guard<std::mutex> lock(job_mutex);
		embedding_job.id = ++last_job_id;
		embedding_job.kind = p_kind;
		embedding_job.speaker_id = p_speaker_id;
		embedding_job.source = p_source;
		embedding_job.samples = p_samples_16k;
		embedding_job.embedding.clear();
		embedding_job.error = voiceprint::ERR_OK;
		embedding_job.message = String();
		embedding_job.duration_seconds = static_cast<double>(p_samples_16k.size()) / static_cast<double>(sample_rate);
		embedding_job.elapsed_ms = 0.0;
	}

	job_running = true;
	const double start_ms = static_cast<double>(Time::get_singleton()->get_ticks_usec()) / 1000.0;
	worker_thread = std::thread([this, start_ms]() { this->_run_embedding_job(start_ms); });

	last_error = voiceprint::ERR_OK;
	return voiceprint::ERR_OK;
}

int32_t Voiceprint::_submit_job(int32_t p_kind, const String &p_speaker_id, const Ref<AudioStream> &p_audio,
		const String &p_wav_path) {
	if (!embedder || !embedder->is_loaded()) {
		last_error = voiceprint::ERR_MODEL_LOAD_FAILED;
		UtilityFunctions::push_warning("[Voiceprint] 模型未加载，请先调用 load_model()");
		return last_error;
	}
	if (job_running.load()) {
		last_error = voiceprint::ERR_JOB_BUSY;
		return last_error;
	}

	std::vector<float> samples;
	String error_text;
	const int32_t code = _collect_samples(p_audio, p_wav_path, samples, error_text);
	if (code != voiceprint::ERR_OK) {
		last_error = code;
		UtilityFunctions::push_warning(String("[Voiceprint] 音频准备失败：") + error_text);
		return code;
	}

	const String source = p_wav_path.is_empty()
			? (p_audio.is_null() ? String("<capture>") : String("<audio_stream>"))
			: p_wav_path;
	return _submit_samples(p_kind, p_speaker_id, samples, source);
}

int32_t Voiceprint::request_embedding_from_wav(const String &p_wav_path) {
	return _submit_job(JOB_EMBEDDING, String(), Ref<AudioStream>(), p_wav_path);
}

int32_t Voiceprint::request_embedding_from_capture() {
	return _submit_job(JOB_EMBEDDING, String(), Ref<AudioStream>(), String());
}

int32_t Voiceprint::enroll(const String &p_speaker_id, const Ref<AudioStream> &p_audio) {
	if (p_speaker_id.strip_edges().is_empty()) {
		last_error = voiceprint::ERR_SPEAKER_ID_INVALID;
		UtilityFunctions::push_warning("[Voiceprint] enroll 失败：speaker_id 不能为空");
		return last_error;
	}
	String store_error;
	if (!_ensure_store_loaded(store_error)) {
		UtilityFunctions::push_warning(String("[Voiceprint] enroll 失败（声纹库）：") + store_error);
		return last_error;
	}
	return _submit_job(JOB_ENROLL, p_speaker_id, p_audio, String());
}

int32_t Voiceprint::enroll_from_wav(const String &p_speaker_id, const String &p_wav_path) {
	if (p_speaker_id.strip_edges().is_empty()) {
		last_error = voiceprint::ERR_SPEAKER_ID_INVALID;
		return last_error;
	}
	String store_error;
	if (!_ensure_store_loaded(store_error)) {
		UtilityFunctions::push_warning(String("[Voiceprint] enroll_from_wav 失败（声纹库）：") + store_error);
		return last_error;
	}
	return _submit_job(JOB_ENROLL, p_speaker_id, Ref<AudioStream>(), p_wav_path);
}

int32_t Voiceprint::verify(const String &p_speaker_id, const Ref<AudioStream> &p_audio) {
	if (p_speaker_id.strip_edges().is_empty()) {
		last_error = voiceprint::ERR_SPEAKER_ID_INVALID;
		return last_error;
	}
	String store_error;
	if (!_ensure_store_loaded(store_error)) {
		UtilityFunctions::push_warning(String("[Voiceprint] verify 失败（声纹库）：") + store_error);
		return last_error;
	}
	return _submit_job(JOB_VERIFY, p_speaker_id, p_audio, String());
}

int32_t Voiceprint::verify_from_wav(const String &p_speaker_id, const String &p_wav_path) {
	if (p_speaker_id.strip_edges().is_empty()) {
		last_error = voiceprint::ERR_SPEAKER_ID_INVALID;
		return last_error;
	}
	String store_error;
	if (!_ensure_store_loaded(store_error)) {
		UtilityFunctions::push_warning(String("[Voiceprint] verify_from_wav 失败（声纹库）：") + store_error);
		return last_error;
	}
	return _submit_job(JOB_VERIFY, p_speaker_id, Ref<AudioStream>(), p_wav_path);
}

int32_t Voiceprint::identify(const Ref<AudioStream> &p_audio) {
	String store_error;
	if (!_ensure_store_loaded(store_error)) {
		UtilityFunctions::push_warning(String("[Voiceprint] identify 失败（声纹库）：") + store_error);
		return last_error;
	}
	return _submit_job(JOB_IDENTIFY, String(), p_audio, String());
}

int32_t Voiceprint::identify_from_wav(const String &p_wav_path) {
	String store_error;
	if (!_ensure_store_loaded(store_error)) {
		UtilityFunctions::push_warning(String("[Voiceprint] identify_from_wav 失败（声纹库）：") + store_error);
		return last_error;
	}
	return _submit_job(JOB_IDENTIFY, String(), Ref<AudioStream>(), p_wav_path);
}

// ---------------------------------------------------------------------------
// 工作线程 + 主线程回调
// ---------------------------------------------------------------------------
void Voiceprint::_run_embedding_job(double p_start_ms) {
	std::vector<float> result;
	int code = voiceprint::ERR_OK;
	std::string error_text;

	{
		std::lock_guard<std::mutex> lock(job_mutex);
		if (embedder) {
			code = embedder->compute(embedding_job.samples.data(),
					static_cast<int>(embedding_job.samples.size()), result, error_text);
		} else {
			code = voiceprint::ERR_MODEL_LOAD_FAILED;
			error_text = "embedder 未初始化";
		}
		embedding_job.embedding = std::move(result);
		embedding_job.error = code;
		embedding_job.message = String(error_text.c_str());
		embedding_job.elapsed_ms = static_cast<double>(Time::get_singleton()->get_ticks_usec()) / 1000.0 - p_start_ms;
	}

	job_running = false;
	// 工作线程不碰场景树，统一回主线程处理
	call_deferred("_on_embedding_job_finished");
}

void Voiceprint::_on_embedding_job_finished() {
	if (worker_thread.joinable()) {
		worker_thread.join();
	}
	_dispatch_job_result();
}

void Voiceprint::_dispatch_job_result() {
	// 拷贝出结果，避免持锁做 emit_signal
	int32_t kind = JOB_EMBEDDING;
	String speaker_id;
	String source;
	String message;
	std::vector<float> embedding;
	int32_t error = voiceprint::ERR_OK;
	double elapsed_ms = 0.0;
	double duration = 0.0;

	{
		std::lock_guard<std::mutex> lock(job_mutex);
		kind = static_cast<int32_t>(embedding_job.kind);
		speaker_id = embedding_job.speaker_id;
		source = embedding_job.source;
		message = embedding_job.message;
		embedding = embedding_job.embedding;
		error = embedding_job.error;
		elapsed_ms = embedding_job.elapsed_ms;
		duration = embedding_job.duration_seconds;
	}

	// 推理失败：统一派发 error_occurred，并按任务类型补一个"失败"语义的信号
	if (error != voiceprint::ERR_OK) {
		last_error = error;
		emit_signal("error_occurred", error, message);
		if (kind == JOB_ENROLL) {
			last_enroll_result = Dictionary();
			last_enroll_result["speaker_id"] = speaker_id;
			last_enroll_result["ok"] = false;
			last_enroll_result["code"] = error;
			last_enroll_result["message"] = message;
			emit_signal("enrollment_finished", speaker_id, false);
		} else if (kind == JOB_VERIFY) {
			last_verify_result = Dictionary();
			last_verify_result["speaker_id"] = speaker_id;
			last_verify_result["score"] = 0.0;
			last_verify_result["ok"] = false;
			last_verify_result["code"] = error;
			last_verify_result["message"] = message;
			emit_signal("verification_finished", speaker_id, 0.0, false);
		} else if (kind == JOB_IDENTIFY) {
			last_identify_result = Dictionary();
			last_identify_result["speaker_id"] = String("unknown");
			last_identify_result["score"] = 0.0;
			last_identify_result["code"] = error;
			last_identify_result["message"] = message;
			emit_signal("identification_finished", String("unknown"), 0.0);
		}
		return;
	}

	// embedding 本身的通用信息
	PackedFloat32Array embedding_array;
	embedding_array.resize(static_cast<int64_t>(embedding.size()));
	double sum_squares = 0.0;
	for (size_t i = 0; i < embedding.size(); ++i) {
		embedding_array[static_cast<int64_t>(i)] = embedding[i];
		sum_squares += static_cast<double>(embedding[i]) * static_cast<double>(embedding[i]);
	}
	last_embedding_info["dim"] = static_cast<int>(embedding.size());
	last_embedding_info["source"] = source;
	last_embedding_info["duration_seconds"] = duration;
	last_embedding_info["elapsed_ms"] = elapsed_ms;
	last_embedding_info["l2_norm"] = std::sqrt(sum_squares);

	if (kind == JOB_EMBEDDING) {
		emit_signal("embedding_finished", embedding_array, source);
		return;
	}

	// 归一化查询向量（余弦相似度与归一化无关，这里统一处理便于后续扩展）
	std::vector<float> query = embedding;
	voiceprint::VoiceStore::normalize(query);

	if (kind == JOB_ENROLL) {
		String store_error;
		bool ok = _ensure_store_loaded(store_error);
		int32_t code = voiceprint::ERR_OK;
		if (!ok) {
			code = voiceprint::ERR_STORAGE_READ_FAILED;
			message = store_error;
		} else {
			String model_version = model_path.get_file() + ":" + String::num_int64(get_embedding_dim());
			const CharString model_version_utf8 = model_version.utf8();
			std::string version_std(model_version_utf8.get_data(), static_cast<size_t>(model_version_utf8.length()));
			code = store->enroll(speaker_id, embedding, version_std, store_error);
			if (code == voiceprint::ERR_OK && !_save_store(store_error)) {
				code = voiceprint::ERR_STORAGE_WRITE_FAILED;
			}
			message = store_error;
		}

		last_enroll_result = Dictionary();
		last_enroll_result["speaker_id"] = speaker_id;
		last_enroll_result["ok"] = (code == voiceprint::ERR_OK);
		last_enroll_result["code"] = code;
		last_enroll_result["message"] = message;
		last_enroll_result["dim"] = static_cast<int>(embedding.size());
		last_enroll_result["duration_seconds"] = duration;
		last_enroll_result["template_count"] = store ? store->get_speaker_count() : 0;

		if (code == voiceprint::ERR_OK) {
			last_error = voiceprint::ERR_OK;
			UtilityFunctions::print(String("[Voiceprint] 注册成功：") + speaker_id +
					" | 维度 " + String::num_int64(static_cast<int64_t>(embedding.size())) +
					" | 库内说话人 " + String::num_int64(get_speaker_count()));
		} else {
			last_error = code;
			emit_signal("error_occurred", code, message);
		}
		emit_signal("enrollment_finished", speaker_id, code == voiceprint::ERR_OK);
		return;
	}

	if (kind == JOB_VERIFY) {
		bool found = false;
		float score = 0.0f;
		if (store) {
			score = store->similarity_to_speaker(speaker_id, query, found);
		}
		const bool passed = found && (static_cast<double>(score) >= threshold);

		last_verify_result = Dictionary();
		last_verify_result["speaker_id"] = speaker_id;
		last_verify_result["score"] = static_cast<double>(score);
		last_verify_result["ok"] = passed;
		last_verify_result["found"] = found;
		last_verify_result["threshold"] = threshold;
		last_verify_result["code"] = found ? voiceprint::ERR_OK : voiceprint::ERR_SPEAKER_NOT_FOUND;

		if (!found) {
			last_error = voiceprint::ERR_SPEAKER_NOT_FOUND;
			UtilityFunctions::push_warning(String("[Voiceprint] verify：speaker_id 不存在 ") + speaker_id);
		}
		emit_signal("verification_finished", speaker_id, static_cast<double>(score), passed);
		return;
	}

	if (kind == JOB_IDENTIFY) {
		String best_id;
		float best_score = -1.0f;
		if (store) {
			best_score = store->find_best(query, best_id);
		}
		const bool has_candidate = best_score >= 0.0f;
		const bool accepted = has_candidate && (static_cast<double>(best_score) >= threshold);
		const String result_id = accepted ? best_id : String("unknown");
		const double result_score = has_candidate ? static_cast<double>(best_score) : 0.0;

		last_identify_result = Dictionary();
		last_identify_result["speaker_id"] = result_id;
		last_identify_result["score"] = result_score;
		last_identify_result["ok"] = accepted;
		last_identify_result["best_candidate"] = best_id;
		last_identify_result["threshold"] = threshold;
		last_identify_result["speaker_count"] = get_speaker_count();

		emit_signal("identification_finished", result_id, result_score);
		return;
	}
}

// ---------------------------------------------------------------------------
// 属性
// ---------------------------------------------------------------------------
void Voiceprint::set_model_path(const String &p_model_path) {
	model_path = p_model_path;
	store_loaded = false;
}

String Voiceprint::get_model_path() const {
	return model_path;
}

void Voiceprint::set_threshold(double p_threshold) {
	threshold = CLAMP(p_threshold, 0.0, 1.0);
}

double Voiceprint::get_threshold() const {
	return threshold;
}

void Voiceprint::set_sample_rate(int32_t p_sample_rate) {
	sample_rate = CLAMP(p_sample_rate, 8000, 48000);
}

int32_t Voiceprint::get_sample_rate() const {
	return sample_rate;
}

void Voiceprint::set_capture_bus_name(const String &p_bus_name) {
	capture_bus_name = p_bus_name.is_empty() ? String("VoiceprintCapture") : p_bus_name;
}

String Voiceprint::get_capture_bus_name() const {
	return capture_bus_name;
}

void Voiceprint::set_store_path(const String &p_path) {
	store_path = p_path.is_empty() ? String("user://voiceprint_store.vpdb") : p_path;
	store_loaded = false;
	if (store) {
		store->clear();
	}
}

String Voiceprint::get_store_path() const {
	return store_path;
}

void Voiceprint::set_vad_enabled(bool p_enabled) {
	vad_enabled = p_enabled;
}

bool Voiceprint::get_vad_enabled() const {
	return vad_enabled;
}

void Voiceprint::set_num_threads(int32_t p_num_threads) {
	num_threads = CLAMP(p_num_threads, 1, 8);
}

int32_t Voiceprint::get_num_threads() const {
	return num_threads;
}

// ---------------------------------------------------------------------------
// GDExtension 入口
// ---------------------------------------------------------------------------
void initialize_voiceprint_module(ModuleInitializationLevel p_level) {
	if (p_level != MODULE_INITIALIZATION_LEVEL_SCENE) {
		return;
	}
	GDREGISTER_CLASS(Voiceprint);
}

void uninitialize_voiceprint_module(ModuleInitializationLevel p_level) {
	if (p_level != MODULE_INITIALIZATION_LEVEL_SCENE) {
		return;
	}
}

extern "C" {

GDExtensionBool GDE_EXPORT voiceprint_library_init(
		GDExtensionInterfaceGetProcAddress p_get_proc_address,
		const GDExtensionClassLibraryPtr p_library,
		GDExtensionInitialization *r_initialization) {
	godot::GDExtensionBinding::InitObject init_obj(p_get_proc_address, p_library, r_initialization);

	init_obj.register_initializer(initialize_voiceprint_module);
	init_obj.register_terminator(uninitialize_voiceprint_module);
	init_obj.set_minimum_library_initialization_level(MODULE_INITIALIZATION_LEVEL_SCENE);

	return init_obj.init();
}

} // extern "C"
