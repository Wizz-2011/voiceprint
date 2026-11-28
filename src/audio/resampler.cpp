// src/audio/resampler.cpp
#include "resampler.h"

#include <algorithm>
#include <cmath>

namespace voiceprint {

namespace {
constexpr double kPi = 3.14159265358979323846;
constexpr double kKaiserBeta = 8.6;   // 约 60 dB 阻带衰减
constexpr double kPassBandKeep = 0.94; // 截止频率相对目标奈奎斯特的保守系数
} // namespace

double Resampler::sinc(double p_x) {
	if (std::fabs(p_x) < 1e-9) {
		return 1.0;
	}
	const double arg = kPi * p_x;
	return std::sin(arg) / arg;
}

// 0 阶第一类贝塞尔函数（级数展开，20 项足够 1e-12 精度）
double Resampler::bessel_i0(double p_x) {
	double sum = 1.0;
	double term = 1.0;
	const double half_x = p_x * 0.5;
	for (int k = 1; k <= 20; ++k) {
		term *= (half_x / static_cast<double>(k));
		sum += term * term;
	}
	return sum;
}

// p_normalized ∈ [-1, 1]，超出范围返回 0（窗函数支撑域外）
double Resampler::kaiser_window(double p_normalized, double p_beta) {
	if (std::fabs(p_normalized) > 1.0) {
		return 0.0;
	}
	const double inside = 1.0 - p_normalized * p_normalized;
	const double value = bessel_i0(p_beta * std::sqrt(std::max(0.0, inside)));
	const double norm = bessel_i0(p_beta);
	return norm > 0.0 ? value / norm : 0.0;
}

void Resampler::configure(double p_source_rate, double p_target_rate) {
	if (p_source_rate <= 0.0 || p_target_rate <= 0.0) {
		configured = false;
		source_rate = 0.0;
		target_rate = 0.0;
		step = 1.0;
		kernel.clear();
		history.clear();
		position = 0.0;
		return;
	}

	source_rate = p_source_rate;
	target_rate = p_target_rate;
	step = source_rate / target_rate;

	build_kernel();
	reset();
	configured = true;
}

void Resampler::reset() {
	// 历史区用 TAP_COUNT 个零填充，保证首样本的抽头窗口不越界
	history.assign(TAP_COUNT, 0.0f);
	position = static_cast<double>(TAP_COUNT / 2);
}

void Resampler::build_kernel() {
	kernel.assign(static_cast<size_t>(PHASE_COUNT) * TAP_COUNT, 0.0f);

	// 归一化截止频率（相对源采样率）：0.5 表示源奈奎斯特
	const double ratio = std::min(1.0, target_rate / source_rate);
	const double cutoff = 0.5 * ratio * kPassBandKeep;
	const double half_width = static_cast<double>(TAP_COUNT) / 2.0;
	const int center_index = TAP_COUNT / 2 - 1;

	for (int phase = 0; phase < PHASE_COUNT; ++phase) {
		const double frac = static_cast<double>(phase) / static_cast<double>(PHASE_COUNT);
		double sum = 0.0;

		for (int tap = 0; tap < TAP_COUNT; ++tap) {
			// t 为抽头位置与理想小数位置之间的距离（单位：源样本）
			const double t = static_cast<double>(tap - center_index) - frac;
			const double normalized = t / half_width;

			double h = 0.0;
			if (std::fabs(normalized) < 1.0) {
				h = cutoff * sinc(cutoff * t) * kaiser_window(normalized, kKaiserBeta);
			}
			kernel[static_cast<size_t>(phase) * TAP_COUNT + tap] = static_cast<float>(h);
			sum += h;
		}

		// 每个相位单独归一化，保证直流增益为 1，避免逐相位的音量起伏
		if (std::fabs(sum) > 1e-9) {
			for (int tap = 0; tap < TAP_COUNT; ++tap) {
				const size_t index = static_cast<size_t>(phase) * TAP_COUNT + tap;
				kernel[index] = static_cast<float>(kernel[index] / sum);
			}
		}
	}
}

void Resampler::process(const float *p_input, int p_count, std::vector<float> &r_output) {
	if (!configured || p_input == nullptr || p_count <= 0) {
		return;
	}

	// 拼接历史 + 新数据，形成连续信号
	std::vector<float> work;
	work.reserve(history.size() + static_cast<size_t>(p_count));
	work.insert(work.end(), history.begin(), history.end());
	work.insert(work.end(), p_input, p_input + p_count);

	const int center_index = TAP_COUNT / 2 - 1;

	while (true) {
		const int base = static_cast<int>(std::floor(position));
		const int start = base - center_index;
		const int end = start + TAP_COUNT;
		if (start < 0 || end > static_cast<int>(work.size())) {
			break; // 数据不足，等下一块
		}

		const double frac = position - static_cast<double>(base);
		int phase = static_cast<int>(frac * PHASE_COUNT + 0.5);
		if (phase < 0) {
			phase = 0;
		} else if (phase >= PHASE_COUNT) {
			phase = PHASE_COUNT - 1;
		}
		const float *coef = &kernel[static_cast<size_t>(phase) * TAP_COUNT];

		float acc = 0.0f;
		for (int tap = 0; tap < TAP_COUNT; ++tap) {
			acc += work[static_cast<size_t>(start + tap)] * coef[tap];
		}
		r_output.push_back(acc);

		position += step;
	}

	// 更新历史窗口与读位置
	const size_t keep = static_cast<size_t>(TAP_COUNT);
	if (work.size() >= keep) {
		history.assign(work.end() - static_cast<std::ptrdiff_t>(keep), work.end());
		position -= static_cast<double>(work.size() - keep);
	}
}

} // namespace voiceprint
