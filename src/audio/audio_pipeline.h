// src/audio/audio_pipeline.h
// 麦克风采集管线：AudioStreamMicrophone → AudioEffectCapture → 下混 → 重采样 16k → 分帧 → VAD
//
// 采集链路（Godot 4 官方推荐做法）：
//   1. ProjectSettings 中 audio/driver/enable_input = true（必须，否则无法采集）；
//   2. 建一条专用总线（默认名 "VoiceprintCapture"），在总线上挂 AudioEffectCapture；
//   3. 用一个 AudioStreamPlayer 播放 AudioStreamMicrophone，并把它的 bus 指向该总线；
//   4. 主线程每帧调用 get_buffer() 取走环形缓冲里的立体声帧。
//
// 线程说明（本里程碑）：
//   取帧 + 下混 + 重采样在调用方线程（主线程 _process）完成，单次数据量为一两个音频缓冲
//   （通常 256~1024 帧），重采样耗时在微秒级。里程碑 4 起，模型推理会移到
//   WorkerThreadPool/独立线程，结果通过 call_deferred 回主线程发信号。

#ifndef VOICEPRINT_AUDIO_PIPELINE_H
#define VOICEPRINT_AUDIO_PIPELINE_H

#include <godot_cpp/classes/audio_effect_capture.hpp>
#include <godot_cpp/classes/audio_stream_player.hpp>
#include <godot_cpp/classes/node.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/packed_float32_array.hpp>
#include <godot_cpp/variant/string.hpp>

#include <cstdint>
#include <vector>

#include "frame_buffer.h"
#include "resampler.h"

namespace godot {
class AudioStreamPlayer;
}

namespace voiceprint {

class AudioPipeline {
public:
	// 单次泵最多消费的源帧数，避免一帧内处理过多数据造成卡顿
	static constexpr int MAX_FRAMES_PER_PUMP = 8192;
	// 累计录音上限（秒），防止长时间运行时内存无限增长
	static constexpr double MAX_RECORD_SECONDS = 60.0;

	AudioPipeline();

	// 启动采集。返回 voiceprint::ErrorCode；0 表示成功。
	int start(godot::Node *p_parent, int p_target_sample_rate, const godot::String &p_bus_name);
	void stop();
	bool is_running() const { return running; }

	// 拉取并处理新数据（应在主线程每帧调用一次）
	void pump();

	// 已累计的 16 kHz 单声道样本（不做拷贝，调用方需自行复制）
	const godot::PackedFloat32Array &get_recorded() const { return recorded; }
	void clear_recorded();

	godot::Dictionary get_stats() const;

	double get_source_rate() const { return resampler.get_source_rate(); }
	int get_target_rate() const { return target_rate; }

private:
	godot::AudioStreamPlayer *player = nullptr;
	godot::Ref<godot::AudioEffectCapture> capture_effect;
	int bus_index = -1;
	int target_rate = 16000;
	godot::String bus_name = "VoiceprintCapture";
	bool running = false;

	Resampler resampler;
	FrameBuffer frame_buffer;
	EnergyVad vad;

	std::vector<float> mono_scratch;      // 下混后的源采样率样本
	std::vector<float> resampled_scratch; // 重采样后的 16 kHz 样本
	std::vector<float> frame_scratch;     // 单帧临时缓冲

	godot::PackedFloat32Array recorded;

	uint64_t total_source_samples = 0;
	uint64_t total_target_samples = 0;
	int64_t pump_calls = 0;
};

} // namespace voiceprint

#endif // VOICEPRINT_AUDIO_PIPELINE_H
