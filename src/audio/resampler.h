// src/audio/resampler.h
// 单声道浮点重采样器：任意源采样率 → 目标采样率（默认 16 kHz）
//
// 方案：多相（polyphase）+ Kaiser 窗 sinc 低通插值。
//   - 降采样时把截止频率压到目标奈奎斯特的 94%，抑制混叠；
//   - 32 相位 + 16 抽头，适用于 44.1k/48k → 16k 这类非整数比；
//   - 跨块连续：内部保留 TAPS 个历史样本，逐块流式处理，不产生块间咔哒声。
//
// 为什么不用线性插值：44.1k→16k 的线性插值会在 8 kHz 以上产生明显混叠，
// 声纹模型的高频 fbank 特征会被污染，直接影响 embedding 稳定性。

#ifndef VOICEPRINT_RESAMPLER_H
#define VOICEPRINT_RESAMPLER_H

#include <cstddef>
#include <vector>

namespace voiceprint {

class Resampler {
public:
	static constexpr int PHASE_COUNT = 32; // 相位数量
	static constexpr int TAP_COUNT = 16;   // 每相抽头数

	// 配置源/目标采样率并重建系数表。任意一端 <= 0 时进入未配置状态。
	void configure(double p_source_rate, double p_target_rate);

	// 清空历史与相位状态（重新开始一段录音时调用）
	void reset();

	bool is_configured() const { return configured; }
	double get_source_rate() const { return source_rate; }
	double get_target_rate() const { return target_rate; }
	double get_step() const { return step; }

	// 输入 p_count 个单声道源样本，把重采样结果追加到 r_output
	void process(const float *p_input, int p_count, std::vector<float> &r_output);

private:
	void build_kernel();
	static double sinc(double p_x);
	static double kaiser_window(double p_normalized, double p_beta);
	static double bessel_i0(double p_x);

	bool configured = false;
	double source_rate = 0.0;
	double target_rate = 0.0;
	double step = 1.0;             // 每个输出样本前进多少个源样本
	std::vector<float> kernel;     // PHASE_COUNT * TAP_COUNT
	std::vector<float> history;    // 上一块尾部样本，用于跨块连续
	double position = 0.0;         // 相对 history 起点的读位置
};

} // namespace voiceprint

#endif // VOICEPRINT_RESAMPLER_H
