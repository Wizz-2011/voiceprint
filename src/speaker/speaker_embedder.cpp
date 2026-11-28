// src/speaker/speaker_embedder.cpp
#include "speaker_embedder.h"

#include "../error_codes.h"

#ifdef VOICEPRINT_WITH_SHERPA_ONNX
// SConstruct 已把 <sherpa_root>/sherpa-onnx/c-api 加入 CPPPATH
#include "c-api.h"
#endif

#include <cstring>

namespace voiceprint {

SpeakerEmbedder::SpeakerEmbedder() {
}

SpeakerEmbedder::~SpeakerEmbedder() {
	unload();
}

bool SpeakerEmbedder::is_backend_compiled() {
#ifdef VOICEPRINT_WITH_SHERPA_ONNX
	return true;
#else
	return false;
#endif
}

int SpeakerEmbedder::load(const std::string &p_model_path, int p_num_threads) {
#ifndef VOICEPRINT_WITH_SHERPA_ONNX
	(void)p_model_path;
	(void)p_num_threads;
	return ERR_BACKEND_DISABLED;
#else
	unload();

	if (p_model_path.empty()) {
		return ERR_MODEL_MISSING;
	}

	SherpaOnnxSpeakerEmbeddingExtractorConfig config;
	std::memset(&config, 0, sizeof(config));
	config.model = p_model_path.c_str();
	config.num_threads = (p_num_threads > 0) ? p_num_threads : 1;
	config.debug = 0;
	config.provider = "cpu"; // 移动端/Web 一律 CPU；GPU provider 需另编 ONNX Runtime

	const SherpaOnnxSpeakerEmbeddingExtractor *created =
			SherpaOnnxCreateSpeakerEmbeddingExtractor(&config);
	if (created == nullptr) {
		return ERR_MODEL_LOAD_FAILED;
	}

	extractor = const_cast<SherpaOnnxSpeakerEmbeddingExtractor *>(created);
	embedding_dim = SherpaOnnxSpeakerEmbeddingExtractorDim(created);
	if (embedding_dim <= 0) {
		unload();
		return ERR_MODEL_LOAD_FAILED;
	}
	return ERR_OK;
#endif
}

void SpeakerEmbedder::unload() {
#ifdef VOICEPRINT_WITH_SHERPA_ONNX
	if (extractor != nullptr) {
		SherpaOnnxDestroySpeakerEmbeddingExtractor(
				static_cast<const SherpaOnnxSpeakerEmbeddingExtractor *>(extractor));
	}
#endif
	extractor = nullptr;
	embedding_dim = 0;
}

int SpeakerEmbedder::compute(const float *p_samples, int p_count, std::vector<float> &r_out, std::string &r_error) {
	r_out.clear();
	r_error.clear();

#ifndef VOICEPRINT_WITH_SHERPA_ONNX
	(void)p_samples;
	(void)p_count;
	r_error = "未编译 sherpa-onnx 后端（sherpa_onnx=no）";
	return ERR_BACKEND_DISABLED;
#else
	if (extractor == nullptr) {
		r_error = "模型尚未加载";
		return ERR_MODEL_LOAD_FAILED;
	}
	if (p_samples == nullptr || p_count <= 0) {
		r_error = "输入样本为空";
		return ERR_AUDIO_TOO_SHORT;
	}

	const SherpaOnnxSpeakerEmbeddingExtractor *ext =
			static_cast<const SherpaOnnxSpeakerEmbeddingExtractor *>(extractor);

	SherpaOnnxOnlineStream *stream = const_cast<SherpaOnnxOnlineStream *>(
			SherpaOnnxSpeakerEmbeddingExtractorCreateStream(ext));
	if (stream == nullptr) {
		r_error = "创建 stream 失败";
		return ERR_MODEL_LOAD_FAILED;
	}

	// 声纹模型内部按 16 kHz 处理；这里输入的波形已由上层统一到 16 kHz 单声道
	SherpaOnnxOnlineStreamAcceptWaveform(stream, 16000, p_samples, p_count);

	// 不同模型对最短语音长度要求不同（具体数值需查证各模型卡片）；
	// 不足时补 1 秒静音再判定一次，仍不就绪则视为音频过短。
	if (!SherpaOnnxSpeakerEmbeddingExtractorIsReady(ext, stream)) {
		const int kPadSamples = 16000;
		std::vector<float> padding(static_cast<size_t>(kPadSamples), 0.0f);
		SherpaOnnxOnlineStreamAcceptWaveform(stream, 16000, padding.data(), kPadSamples);

		if (!SherpaOnnxSpeakerEmbeddingExtractorIsReady(ext, stream)) {
			SherpaOnnxDestroyOnlineStream(stream);
			r_error = "有效语音过短，模型未就绪（建议 >= 1 秒语音）";
			return ERR_AUDIO_TOO_SHORT;
		}
	}

	const float *embedding = SherpaOnnxSpeakerEmbeddingExtractorComputeEmbedding(ext, stream);
	int code = ERR_OK;
	if (embedding == nullptr) {
		r_error = "推理返回空 embedding";
		code = ERR_EMBEDDING_EMPTY;
	} else {
		r_out.assign(embedding, embedding + static_cast<size_t>(embedding_dim));
		SherpaOnnxSpeakerEmbeddingExtractorDestroyEmbedding(embedding);
	}

	SherpaOnnxDestroyOnlineStream(stream);
	return code;
#endif
}

} // namespace voiceprint
