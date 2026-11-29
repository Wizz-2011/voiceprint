// src/audio/frame_buffer.h
// 分帧缓冲 + 轻量能量 VAD
//
// 分帧参数（16 kHz 下）：
//   帧长 400 样本 = 25 ms，帧移 160 样本 = 10 ms。
// 这与 Kaldi 风格 fbank 的常见配置一致，里程碑 4 把帧送进 sherpa-onnx 时无需再切。
//
// VAD 说明：
//   本里程碑给的是“能量 + 自适应噪声底”的轻量 VAD，只用于
//   （a）统计语音占比，（b）按键说话模式下判断尾静音以提前收尾。
//   它不参与特征提取；里程碑 4 可替换为 Silero-VAD（ONNX，MIT）以提升嘈杂环境表现。

#ifndef VOICEPRINT_FRAME_BUFFER_H
#define VOICEPRINT_FRAME_BUFFER_H

#include <cstddef>
#include <vector>

namespace voiceprint {

class FrameBuffer {
public:
	void configure(int p_frame_length, int p_hop_length);
	void clear();

	// 追加单声道样本
	void push(const float *p_samples, int p_count);

	// 若已攒够一帧则取出并返回 true
	bool pop(std::vector<float> &r_frame);

	int get_pending_samples() const;
	int get_frame_length() const { return frame_length; }
	int get_hop_length() const { return hop_length; }

private:
	void compact();

	std::vector<float> buffer;
	size_t read_index = 0;
	int frame_length = 400;
	int hop_length = 160;
};

// 轻量能量 VAD：相对噪声底的能量门限
class EnergyVad {
public:
	void reset();

	// 判定一帧是否为语音，同时更新噪声底估计
	bool is_speech(const float *p_frame, int p_count);

	// 相对噪声底的门限（dB），默认 9 dB
	void set_threshold_db(double p_threshold_db) { threshold_db = p_threshold_db; }
	double get_threshold_db() const { return threshold_db; }

	int get_speech_frames() const { return speech_frames; }
	int get_total_frames() const { return total_frames; }
	double get_speech_ratio() const;

private:
	double threshold_db = 9.0;
	double noise_floor = 1e-4; // 初始噪声底（RMS）
	int speech_frames = 0;
	int total_frames = 0;
};

} // namespace voiceprint

#endif // VOICEPRINT_FRAME_BUFFER_H
