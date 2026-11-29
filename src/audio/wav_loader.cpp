// src/audio/wav_loader.cpp
#include "wav_loader.h"

#include "resampler.h"

#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/variant/packed_byte_array.hpp>

#include <cstdint>
#include <cstring>

using namespace godot;

namespace voiceprint {

namespace {

constexpr int WAVE_FORMAT_PCM = 1;
constexpr int WAVE_FORMAT_IEEE_FLOAT = 3;
constexpr int WAVE_FORMAT_EXTENSIBLE = 0xFFFE;

uint16_t read_u16(const uint8_t *p) {
	return static_cast<uint16_t>(static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8));
}

uint32_t read_u32(const uint8_t *p) {
	return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
			(static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

bool chunk_is(const uint8_t *p, const char *p_fourcc) {
	return std::memcmp(p, p_fourcc, 4) == 0;
}

} // namespace

float WavLoader::read_pcm_sample(const unsigned char *p_data, int p_bits, bool p_is_float) {
	switch (p_bits) {
		case 8: {
			// 8 bit WAV 是无符号、以 128 为零点
			return (static_cast<float>(p_data[0]) - 128.0f) / 128.0f;
		}
		case 16: {
			int16_t value = 0;
			std::memcpy(&value, p_data, sizeof(int16_t));
			return static_cast<float>(value) / 32768.0f;
		}
		case 24: {
			// 小端 3 字节，左移 8 位后用 int32 承载并做符号扩展
			const int32_t raw = (static_cast<int32_t>(p_data[0]) << 8) |
					(static_cast<int32_t>(p_data[1]) << 16) |
					(static_cast<int32_t>(p_data[2]) << 24);
			return static_cast<float>(raw >> 8) / 8388608.0f;
		}
		case 32: {
			if (p_is_float) {
				float value = 0.0f;
				std::memcpy(&value, p_data, sizeof(float));
				return value;
			}
			int32_t value = 0;
			std::memcpy(&value, p_data, sizeof(int32_t));
			return static_cast<float>(static_cast<double>(value) / 2147483648.0);
		}
		default:
			return 0.0f;
	}
}

bool WavLoader::load(const String &p_path, WavData &r_data, String &r_error) {
	r_data = WavData();

	Error error = OK;
	const PackedByteArray bytes = FileAccess::get_file_as_bytes(p_path, &error);
	if (error != OK || bytes.is_empty()) {
		r_error = String("无法读取文件（错误码 ") + String::num_int64(static_cast<int64_t>(error)) + "）：" + p_path;
		return false;
	}

	const uint8_t *data = bytes.ptr();
	const int64_t total_size = bytes.size();
	if (total_size < 44 || !chunk_is(data, "RIFF") || !chunk_is(data + 8, "WAVE")) {
		r_error = "不是合法的 RIFF/WAVE 文件：" + p_path;
		return false;
	}

	int format = 0;
	int channels = 0;
	int bits_per_sample = 0;
	int64_t sample_rate = 0;
	const uint8_t *sample_data = nullptr;
	int64_t sample_bytes = 0;

	int64_t offset = 12;
	while (offset + 8 <= total_size) {
		const uint8_t *chunk_id = data + offset;
		const uint32_t chunk_size = read_u32(data + offset + 4);
		const int64_t chunk_data = offset + 8;

		if (chunk_data + static_cast<int64_t>(chunk_size) > total_size) {
			break; // 文件被截断，按已读到的内容处理
		}

		if (chunk_is(chunk_id, "fmt ") && chunk_size >= 16) {
			format = read_u16(data + chunk_data);
			channels = read_u16(data + chunk_data + 2);
			sample_rate = read_u32(data + chunk_data + 4);
			bits_per_sample = read_u16(data + chunk_data + 14);

			// WAVE_FORMAT_EXTENSIBLE：真正的编码格式在 SubFormat GUID 的前两字节
			if (format == WAVE_FORMAT_EXTENSIBLE && chunk_size >= 40) {
				format = read_u16(data + chunk_data + 24);
			}
		} else if (chunk_is(chunk_id, "data")) {
			sample_data = data + chunk_data;
			sample_bytes = chunk_size;
			break;
		}

		// chunk 需要按 2 字节对齐
		offset = chunk_data + static_cast<int64_t>(chunk_size) + (chunk_size & 1u);
	}

	if (sample_data == nullptr) {
		r_error = "WAV 中缺少 data 块：" + p_path;
		return false;
	}
	if (format != WAVE_FORMAT_PCM && format != WAVE_FORMAT_IEEE_FLOAT) {
		r_error = String("不支持的 WAV 编码格式 ") + String::num_int64(format) + "（仅支持 PCM / IEEE float）";
		return false;
	}
	if (!(bits_per_sample == 8 || bits_per_sample == 16 || bits_per_sample == 24 || bits_per_sample == 32)) {
		r_error = String("不支持的位深 ") + String::num_int64(bits_per_sample) + " bit";
		return false;
	}
	if (channels <= 0 || sample_rate <= 0) {
		r_error = "WAV 的声道数或采样率非法";
		return false;
	}

	const bool is_float = (format == WAVE_FORMAT_IEEE_FLOAT);
	const int bytes_per_sample = bits_per_sample / 8;
	const int frame_bytes = bytes_per_sample * channels;
	const int64_t frame_count = sample_bytes / frame_bytes;
	if (frame_count <= 0) {
		r_error = "WAV 中没有采样数据";
		return false;
	}

	r_data.channels = channels;
	r_data.sample_rate = static_cast<int>(sample_rate);
	r_data.bits_per_sample = bits_per_sample;
	r_data.samples.resize(static_cast<size_t>(frame_count));

	for (int64_t frame = 0; frame < frame_count; ++frame) {
		float sum = 0.0f;
		for (int channel = 0; channel < channels; ++channel) {
			const unsigned char *src = sample_data + frame * frame_bytes + channel * bytes_per_sample;
			sum += read_pcm_sample(src, bits_per_sample, is_float);
		}
		r_data.samples[static_cast<size_t>(frame)] = sum / static_cast<float>(channels);
	}

	return true;
}

bool WavLoader::to_16k_mono(const WavData &p_data, int p_target_rate, std::vector<float> &r_out, String &r_error) {
	r_out.clear();
	if (p_data.samples.empty()) {
		r_error = "WAV 中没有采样数据";
		return false;
	}
	if (p_data.sample_rate <= 0) {
		r_error = "WAV 采样率非法";
		return false;
	}
	if (p_target_rate <= 0) {
		r_error = "目标采样率非法";
		return false;
	}

	if (p_data.sample_rate == p_target_rate) {
		r_out = p_data.samples;
		return true;
	}

	// 与实时麦克风路径共用同一套多相 sinc 重采样器
	Resampler resampler;
	resampler.configure(static_cast<double>(p_data.sample_rate), static_cast<double>(p_target_rate));
	resampler.process(p_data.samples.data(), static_cast<int>(p_data.samples.size()), r_out);

	if (r_out.empty()) {
		r_error = "重采样后没有有效数据";
		return false;
	}
	return true;
}

} // namespace voiceprint
