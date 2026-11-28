// src/voiceprint.h
// Voiceprint 节点（里程碑 5：包络完整的注册 / 验证 / 识别 API 与本地存储）
//
// 本里程碑新增：
//   enroll(speaker_id, audio=null)   ← audio 为空时用麦克风已采集的数据
//   verify(speaker_id, audio=null)   ← 返回相似度与是否通过（通过信号 / get_last_verify_result）
//   identify(audio=null)             ← 闭集识别，阈值外返回 "unknown"
//   remove_speaker / list_speakers / clear_all
// 信号：enrollment_finished(id, ok) / verification_finished(id, score, ok) / identification_finished(id, score)
//
// 设计要点：
// 1. 所有推理都异步：调用立即返回错误码，结果通过信号 + get_last_*_result() 获取；
// 2. 推理在工作线程（std::thread），相似度计算与存储写入在主线程（store 非线程安全）；
// 3. 存储是二进制 user://voiceprint_store.vpdb（见 voice_store.h），只在本机、不上传。

#ifndef VOICEPRINT_H
#define VOICEPRINT_H

#include <godot_cpp/classes/audio_stream.hpp>
#include <godot_cpp/classes/node.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/packed_float32_array.hpp>
#include <godot_cpp/variant/string.hpp>

#include <atomic>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

namespace voiceprint {
class AudioPipeline;
class SpeakerEmbedder;
class VoiceStore;
} // namespace voiceprint

namespace godot {

class Voiceprint : public Node {
	GDCLASS(Voiceprint, Node)

public:
	// 任务类型
	enum JobKind {
		JOB_EMBEDDING = 0,
		JOB_ENROLL = 1,
		JOB_VERIFY = 2,
		JOB_IDENTIFY = 3
	};

	static const char *get_plugin_version();
	static String get_error_message(int32_t p_code);
	static bool is_backend_compiled();

private:
	// ---- 配置 ----
	String model_path = "res://models/3dspeaker_speech_campplus_sv_zh-cn_16k-common.onnx";
	double threshold = 0.60; // 初始占位值，需按自有录音校准（tools/calibrate_threshold.py）
	int32_t sample_rate = 16000;
	String capture_bus_name = "VoiceprintCapture";
	String store_path = "user://voiceprint_store.vpdb";
	bool vad_enabled = true;
	int32_t num_threads = 1;
	int32_t last_error = 0;

	// ---- 组件 ----
	std::unique_ptr<voiceprint::AudioPipeline> audio_pipeline;
	std::unique_ptr<voiceprint::SpeakerEmbedder> embedder;
	std::unique_ptr<voiceprint::VoiceStore> store;
	bool store_loaded = false;

	// ---- 异步任务 ----
	struct EmbeddingJob {
		int32_t id = 0;
		int32_t kind = JOB_EMBEDDING;
		String source;
		String speaker_id;
		std::vector<float> samples;
		std::vector<float> embedding;
		int32_t error = 0;
		String message;
		double duration_seconds = 0.0;
		double elapsed_ms = 0.0;
	};

	EmbeddingJob embedding_job;
	std::mutex job_mutex;
	std::thread worker_thread;
	std::atomic<bool> job_running{false};
	int32_t last_job_id = 0;

	// 最近一次结果（主线程写，GDScript 读）
	Dictionary last_embedding_info;
	Dictionary last_enroll_result;
	Dictionary last_verify_result;
	Dictionary last_identify_result;

protected:
	static void _bind_methods();

public:
	Voiceprint();
	~Voiceprint();

	void _enter_tree() override;
	void _process(double p_delta) override;

	// ---- 里程碑 2/3 ----
	bool get_ready_state() const;
	String get_ready_state_report() const;

	int32_t start_capture();
	void stop_capture();
	bool is_capturing() const;
	Dictionary get_capture_stats() const;
	PackedFloat32Array take_pcm_16k();
	void clear_capture();
	bool get_input_enabled() const;

	int32_t get_last_error() const;
	String get_last_error_message() const;

	// ---- 里程碑 4 ----
	int32_t load_model();
	void unload_model();
	bool is_model_loaded() const;
	int32_t get_embedding_dim() const;
	int32_t request_embedding_from_wav(const String &p_wav_path);
	int32_t request_embedding_from_capture();
	bool is_embedding_job_running() const { return job_running.load(); }
	Dictionary get_last_embedding_info() const { return last_embedding_info; }
	String get_model_filesystem_path() const;

	// ---- 里程碑 5：注册 / 验证 / 识别 ----
	// audio 为空时使用麦克风当前累计的 16 kHz 音频；否则仅支持 AudioStreamWAV
	int32_t enroll(const String &p_speaker_id, const Ref<AudioStream> &p_audio = Ref<AudioStream>());
	int32_t enroll_from_wav(const String &p_speaker_id, const String &p_wav_path);

	int32_t verify(const String &p_speaker_id, const Ref<AudioStream> &p_audio = Ref<AudioStream>());
	int32_t verify_from_wav(const String &p_speaker_id, const String &p_wav_path);

	int32_t identify(const Ref<AudioStream> &p_audio = Ref<AudioStream>());
	int32_t identify_from_wav(const String &p_wav_path);

	bool remove_speaker(const String &p_speaker_id);
	Array list_speakers() const;
	bool clear_all();
	int32_t get_speaker_count() const;
	Dictionary get_store_info() const;

	Dictionary get_last_enroll_result() const { return last_enroll_result; }
	Dictionary get_last_verify_result() const { return last_verify_result; }
	Dictionary get_last_identify_result() const { return last_identify_result; }

	// ---- 属性 ----
	void set_model_path(const String &p_model_path);
	String get_model_path() const;
	void set_threshold(double p_threshold);
	double get_threshold() const;
	void set_sample_rate(int32_t p_sample_rate);
	int32_t get_sample_rate() const;
	void set_capture_bus_name(const String &p_bus_name);
	String get_capture_bus_name() const;
	void set_store_path(const String &p_path);
	String get_store_path() const;
	void set_vad_enabled(bool p_enabled);
	bool get_vad_enabled() const;
	void set_num_threads(int32_t p_num_threads);
	int32_t get_num_threads() const;

private:
	// 路径解析（res:// 在导出后位于 PCK 内，原生库无法直接打开）
	String _resolve_model_filesystem_path(const String &p_path, String &r_note) const;

	// 声纹库
	bool _ensure_store_loaded(String &r_error);
	bool _save_store(String &r_error);

	// 取音频样本：audio 为空则用麦克风缓存；AudioStreamWAV 直接解码
	int32_t _collect_samples(const Ref<AudioStream> &p_audio, const String &p_wav_path,
			std::vector<float> &r_samples, String &r_error);
	int32_t _collect_samples_from_wav(const String &p_wav_path, std::vector<float> &r_samples, String &r_error);
	int32_t _collect_samples_from_audio(const Ref<AudioStream> &p_audio, std::vector<float> &r_samples, String &r_error);
	int32_t _collect_samples_from_capture(std::vector<float> &r_samples, String &r_error);

	// 任务提交（p_wav_path 非空时优先读文件，否则用 p_audio / 麦克风）
	int32_t _submit_job(int32_t p_kind, const String &p_speaker_id, const Ref<AudioStream> &p_audio,
			const String &p_wav_path);
	int32_t _submit_samples(int32_t p_kind, const String &p_speaker_id,
			const std::vector<float> &p_samples_16k, const String &p_source);

	void _run_embedding_job(double p_start_ms);
	void _on_embedding_job_finished();
	void _dispatch_job_result();
};

} // namespace godot

#endif // VOICEPRINT_H
