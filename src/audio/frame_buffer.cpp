// src/audio/frame_buffer.cpp
#include "frame_buffer.h"

#include <algorithm>
#include <cmath>

namespace voiceprint {

namespace {
constexpr size_t kCompactThreshold = 8192; // 累积到该长度后压缩一次，避免频繁 erase
} // namespace

// ---------------------------------------------------------------------------
// FrameBuffer
// ---------------------------------------------------------------------------
void FrameBuffer::configure(int p_frame_length, int p_hop_length) {
	frame_length = std::max(1, p_frame_length);
	hop_length = std::max(1, p_hop_length);
	clear();
}

void FrameBuffer::clear() {
	buffer.clear();
	read_index = 0;
}

void FrameBuffer::push(const float *p_samples, int p_count) {
	if (p_samples == nullptr || p_count <= 0) {
		return;
	}
	buffer.insert(buffer.end(), p_samples, p_samples + p_count);
}

bool FrameBuffer::pop(std::vector<float> &r_frame) {
	const size_t available = buffer.size() - read_index;
	if (available < static_cast<size_t>(frame_length)) {
		return false;
	}

	r_frame.assign(buffer.begin() + static_cast<std::ptrdiff_t>(read_index),
			buffer.begin() + static_cast<std::ptrdiff_t>(read_index + static_cast<size_t>(frame_length)));
	read_index += static_cast<size_t>(hop_length);
	compact();
	return true;
}

int FrameBuffer::get_pending_samples() const {
	return static_cast<int>(buffer.size() - read_index);
}

void FrameBuffer::compact() {
	if (read_index >= kCompactThreshold) {
		buffer.erase(buffer.begin(), buffer.begin() + static_cast<std::ptrdiff_t>(read_index));
		read_index = 0;
	}
}

// ---------------------------------------------------------------------------
// EnergyVad
// ---------------------------------------------------------------------------
void EnergyVad::reset() {
	noise_floor = 1e-4;
	speech_frames = 0;
	total_frames = 0;
}

double EnergyVad::get_speech_ratio() const {
	if (total_frames <= 0) {
		return 0.0;
	}
	return static_cast<double>(speech_frames) / static_cast<double>(total_frames);
}

bool EnergyVad::is_speech(const float *p_frame, int p_count) {
	if (p_frame == nullptr || p_count <= 0) {
		return false;
	}

	double energy = 0.0;
	for (int i = 0; i < p_count; ++i) {
		const double sample = static_cast<double>(p_frame[i]);
		energy += sample * sample;
	}
	const double rms = std::sqrt(energy / static_cast<double>(p_count));

	// 噪声底自适应：只在“明显低于门限”时缓慢下降，保证安静环境能收敛；
	// 语音帧也会轻微抬高噪声底，避免长期静音后一开口被判成噪声。
	if (rms < noise_floor * 2.0) {
		noise_floor = noise_floor * 0.98 + rms * 0.02;
	} else {
		noise_floor = noise_floor * 0.999 + rms * 0.001;
	}
	noise_floor = std::max(noise_floor, 1e-6);

	const double ratio_db = 20.0 * std::log10(std::max(rms, 1e-9) / noise_floor);
	const bool speech = ratio_db >= threshold_db;

	++total_frames;
	if (speech) {
		++speech_frames;
	}
	return speech;
}

} // namespace voiceprint
