// src/audio/audio_pipeline.cpp
#include "audio_pipeline.h"

#include <godot_cpp/classes/audio_effect.hpp>
#include <godot_cpp/classes/audio_server.hpp>
#include <godot_cpp/classes/audio_stream_microphone.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/project_settings.hpp>
#include <godot_cpp/core/memory.hpp>
#include <godot_cpp/variant/packed_vector2_array.hpp>
#include <godot_cpp/variant/vector2.hpp>

#include <algorithm>

#include "../error_codes.h"

using namespace godot;

namespace voiceprint {

AudioPipeline::AudioPipeline() {
	frame_buffer.configure(400, 160); // 16 kHz：25 ms 帧长、10 ms 帧移
}

int AudioPipeline::start(Node *p_parent, int p_target_sample_rate, const String &p_bus_name) {
	if (running) {
		return ERR_AUDIO_ALREADY_RUNNING;
	}
	if (p_parent == nullptr) {
		return ERR_AUDIO_PLAYER_CREATE_FAILED;
	}

	// Web 上实时麦克风不可靠（wasm 单线程 + 浏览器音频线程模型），按降级策略直接拒绝
	OS *os = OS::get_singleton();
	if (os != nullptr && os->has_feature("web")) {
		return ERR_PLATFORM_UNSUPPORTED;
	}

	// 1. 音频输入开关：必须在项目设置中开启，运行期无法热切换驱动
	ProjectSettings *settings = ProjectSettings::get_singleton();
	const bool input_enabled = settings != nullptr &&
			bool(settings->get_setting("audio/driver/enable_input", false));
	if (!input_enabled) {
		return ERR_AUDIO_INPUT_DISABLED;
	}

	// 2. 准备专用总线
	AudioServer *server = AudioServer::get_singleton();
	if (server == nullptr) {
		return ERR_AUDIO_BUS_CREATE_FAILED;
	}

	bus_name = p_bus_name.is_empty() ? String("VoiceprintCapture") : p_bus_name;
	int index = server->get_bus_index(bus_name);
	if (index == -1) {
		server->add_bus();
		index = server->get_bus_count() - 1;
		server->set_bus_name(index, bus_name);
	}
	if (index < 0) {
		return ERR_AUDIO_BUS_CREATE_FAILED;
	}
	bus_index = index;

	// 3. 复用或创建 AudioEffectCapture
	capture_effect = Ref<AudioEffectCapture>();
	for (int i = 0; i < server->get_bus_effect_count(bus_index); ++i) {
		Ref<AudioEffect> effect = server->get_bus_effect(bus_index, i);
		if (effect.is_valid() && effect->is_class("AudioEffectCapture")) {
			capture_effect = effect;
			break;
		}
	}
	if (capture_effect.is_null()) {
		Ref<AudioEffectCapture> new_effect;
		new_effect.instantiate();
		if (new_effect.is_null()) {
			return ERR_AUDIO_EFFECT_CREATE_FAILED;
		}
		new_effect->set_buffer_length(2.0); // 秒；留足余量，避免主线程卡顿导致环形缓冲溢出
		server->add_bus_effect(bus_index, new_effect);
		capture_effect = new_effect;
	}
	if (capture_effect.is_null()) {
		return ERR_AUDIO_EFFECT_CREATE_FAILED;
	}

	// 4. 创建播放麦克风的播放器
	player = memnew(AudioStreamPlayer);
	if (player == nullptr) {
		return ERR_AUDIO_PLAYER_CREATE_FAILED;
	}
	player->set_name("VoiceprintMicPlayer");

	Ref<AudioStreamMicrophone> microphone;
	microphone.instantiate();
	player->set_stream(microphone);
	player->set_bus(bus_name);

	p_parent->add_child(player);
	player->play();

	// 5. 配置重采样
	//    麦克风输入采样率通常等于 AudioServer 的 mix_rate；
	//    如需单独查询输入采样率，AudioServer.get_input_mix_rate() 的可用性需查证。
	//    任意源率 → 目标率都由同一个多相 sinc 核处理；当源率恰为 16 kHz 时 step=1、
	//    相位恒为 0，等效于一个 16 抽头低通（延迟 7 个样本），对声纹特征影响可忽略。
	const double source_rate = double(server->get_mix_rate());
	if (source_rate <= 0.0) {
		stop();
		return ERR_AUDIO_INPUT_DISABLED;
	}
	target_rate = (p_target_sample_rate > 0) ? p_target_sample_rate : 16000;
	resampler.configure(source_rate, double(target_rate));

	frame_buffer.clear();
	vad.reset();
	clear_recorded();

	running = true;
	return ERR_OK;
}

void AudioPipeline::stop() {
	if (player != nullptr) {
		player->stop();
		if (player->is_inside_tree()) {
			player->get_parent()->remove_child(player);
		}
		player->queue_free();
		player = nullptr;
	}
	capture_effect = Ref<AudioEffectCapture>();
	running = false;
}

void AudioPipeline::clear_recorded() {
	recorded.clear();
	frame_buffer.clear();
	vad.reset();
	total_source_samples = 0;
	total_target_samples = 0;
	pump_calls = 0;
}

void AudioPipeline::pump() {
	if (!running || capture_effect.is_null()) {
		return;
	}
	++pump_calls;

	const int available = capture_effect->get_frames_available();
	if (available <= 0) {
		return;
	}

	const int to_read = std::min(available, MAX_FRAMES_PER_PUMP);
	PackedVector2Array buffer = capture_effect->get_buffer(to_read);
	const int count = buffer.size();
	if (count <= 0) {
		return;
	}

	// 下混为单声道（左右取平均；纯单声道设备上左右相同，结果不变）
	mono_scratch.resize(static_cast<size_t>(count));
	const Vector2 *samples = buffer.ptr();
	for (int i = 0; i < count; ++i) {
		mono_scratch[static_cast<size_t>(i)] = (samples[i].x + samples[i].y) * 0.5f;
	}
	total_source_samples += static_cast<uint64_t>(count);

	// 重采样到目标采样率
	resampled_scratch.clear();
	resampler.process(mono_scratch.data(), count, resampled_scratch);
	if (resampled_scratch.empty()) {
		return;
	}
	total_target_samples += static_cast<uint64_t>(resampled_scratch.size());

	// 分帧 + VAD（VAD 只统计，不丢数据；里程碑 4 用它做尾静音收尾）
	frame_buffer.push(resampled_scratch.data(), static_cast<int>(resampled_scratch.size()));
	while (frame_buffer.pop(frame_scratch)) {
		vad.is_speech(frame_scratch.data(), static_cast<int>(frame_scratch.size()));
	}

	// 累计录音（供导出 WAV / 离线验证），限制总时长
	const size_t max_samples = static_cast<size_t>(MAX_RECORD_SECONDS * static_cast<double>(target_rate));
	const size_t room = (recorded.size() < max_samples) ? (max_samples - recorded.size()) : 0;
	const size_t append_count = std::min(room, resampled_scratch.size());
	for (size_t i = 0; i < append_count; ++i) {
		recorded.push_back(resampled_scratch[i]);
	}
}

Dictionary AudioPipeline::get_stats() const {
	Dictionary stats;
	stats["running"] = running;
	stats["bus_name"] = bus_name;
	stats["bus_index"] = bus_index;
	stats["source_sample_rate"] = resampler.is_configured() ? resampler.get_source_rate() : 0.0;
	stats["target_sample_rate"] = target_rate;
	stats["resample_step"] = resampler.get_step();
	stats["total_source_samples"] = static_cast<int64_t>(total_source_samples);
	stats["total_target_samples"] = static_cast<int64_t>(total_target_samples);
	stats["recorded_samples"] = static_cast<int64_t>(recorded.size());
	stats["recorded_seconds"] = target_rate > 0
			? static_cast<double>(recorded.size()) / static_cast<double>(target_rate)
			: 0.0;
	stats["frame_length"] = frame_buffer.get_frame_length();
	stats["hop_length"] = frame_buffer.get_hop_length();
	stats["pending_samples"] = frame_buffer.get_pending_samples();
	stats["vad_total_frames"] = vad.get_total_frames();
	stats["vad_speech_frames"] = vad.get_speech_frames();
	stats["vad_speech_ratio"] = vad.get_speech_ratio();
	stats["vad_threshold_db"] = vad.get_threshold_db();
	stats["pump_calls"] = pump_calls;

	AudioServer *server = AudioServer::get_singleton();
	stats["mix_rate"] = (server != nullptr) ? double(server->get_mix_rate()) : 0.0;
	stats["input_device"] = (server != nullptr) ? String(server->get_input_device()) : String("unknown");
	return stats;
}

} // namespace voiceprint
