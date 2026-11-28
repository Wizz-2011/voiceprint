// src/audio/wav_loader.h
// WAV 文件解析 + 统一转成「16 kHz 单声道 float」供声纹模型使用。
//
// 为什么自己解析而不依赖 AudioStreamWAV：
//   1. AudioStreamWAV 的从文件加载接口（load_from_file / load_from_buffer）在不同 4.x
//      小版本间的可用性需查证，自己解析可避免版本差异；
//   2. 离线验证需要拿到原始采样率，以便用同一套 Resampler 做 任意率 → 16 kHz，
//      保证「麦克风实时路径」和「离线 WAV 路径」走完全相同的重采样代码。
//
// 支持的 WAV 编码：PCM 8/16/24/32 bit、IEEE float32、WAVE_FORMAT_EXTENSIBLE 包装的上述格式。

#ifndef VOICEPRINT_WAV_LOADER_H
#define VOICEPRINT_WAV_LOADER_H

#include <godot_cpp/variant/string.hpp>

#include <vector>

namespace voiceprint {

struct WavData {
	std::vector<float> samples; // 单声道，范围约 [-1, 1]
	int sample_rate = 0;        // 原始采样率
	int channels = 0;           // 原始声道数
	int bits_per_sample = 0;    // 原始位深
};

class WavLoader {
public:
	// 读取并解析 WAV（支持 res://、user://、绝对路径）
	// 成功返回 true；失败时 r_error 写入可读原因
	static bool load(const godot::String &p_path, WavData &r_data, godot::String &r_error);

	// 把 WavData 统一成 16 kHz 单声道 float（必要时做多相 sinc 重采样）
	static bool to_16k_mono(const WavData &p_data, int p_target_rate, std::vector<float> &r_out, godot::String &r_error);

private:
	static float read_pcm_sample(const unsigned char *p_data, int p_bits, bool p_is_float);
};

} // namespace voiceprint

#endif // VOICEPRINT_WAV_LOADER_H
