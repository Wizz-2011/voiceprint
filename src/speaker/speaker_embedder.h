// src/speaker/speaker_embedder.h
// 声纹 embedding 提取器：封装 sherpa-onnx 的 SpeakerEmbeddingExtractor C API。
//
// 设计要点：
// 1. 编译开关：默认（sherpa_onnx=no）整个实现是空壳，所有调用返回
//    ERR_BACKEND_DISABLED（2104），从而保证「不装推理库也能编译、也能跑音频链路」。
//    传入 sherpa_onnx=yes 时 SConstruct 会定义 VOICEPRINT_WITH_SHERPA_ONNX。
// 2. 只做「16 kHz 单声道 float → 192 维 embedding」，余弦相似度/存储留给上层。
// 3. 线程安全性：本类不做内部加锁，调用方需保证同一实例不被并发调用。
//
// sherpa-onnx C API 参考（函数签名已核对官方 c-api.h）：
//   const SherpaOnnxSpeakerEmbeddingExtractor *SherpaOnnxCreateSpeakerEmbeddingExtractor(
//       const SherpaOnnxSpeakerEmbeddingExtractorConfig *config);
//   void     SherpaOnnxDestroySpeakerEmbeddingExtractor(const SherpaOnnxSpeakerEmbeddingExtractor *p);
//   int32_t  SherpaOnnxSpeakerEmbeddingExtractorDim(const SherpaOnnxSpeakerEmbeddingExtractor *p);
//   const SherpaOnnxOnlineStream *SherpaOnnxSpeakerEmbeddingExtractorCreateStream(
//       const SherpaOnnxSpeakerEmbeddingExtractor *p);
//   int32_t  SherpaOnnxSpeakerEmbeddingExtractorIsReady(
//       const SherpaOnnxSpeakerEmbeddingExtractor *p, const SherpaOnnxOnlineStream *s);
//   const float *SherpaOnnxSpeakerEmbeddingExtractorComputeEmbedding(
//       const SherpaOnnxSpeakerEmbeddingExtractor *p, const SherpaOnnxOnlineStream *s);
//   void     SherpaOnnxSpeakerEmbeddingExtractorDestroyEmbedding(const float *v);
//   void     SherpaOnnxOnlineStreamAcceptWaveform(
//       SherpaOnnxOnlineStream *s, int32_t sample_rate, const float *samples, int32_t n);
//   void     SherpaOnnxDestroyOnlineStream(SherpaOnnxOnlineStream *s);
// 如需以官方文档再核对一次：https://k2-fsa.github.io/sherpa/onnx/c-api/html/speaker_embedding.html

#ifndef VOICEPRINT_SPEAKER_EMBEDDER_H
#define VOICEPRINT_SPEAKER_EMBEDDER_H

#include <string>
#include <vector>

namespace voiceprint {

class SpeakerEmbedder {
public:
	SpeakerEmbedder();
	~SpeakerEmbedder();

	// 编译期是否接入了 sherpa-onnx
	static bool is_backend_compiled();

	// 加载模型（路径需为可被 C 运行时打开的真实文件系统路径，见 Voiceprint 中的转换说明）
	// 返回 ErrorCode；0 表示成功
	int load(const std::string &p_model_path, int p_num_threads);

	void unload();

	bool is_loaded() const { return extractor != nullptr; }
	int get_dim() const { return embedding_dim; }

	// 计算 embedding：输入必须是 16 kHz 单声道 float（范围约 [-1, 1]）
	// 返回 ErrorCode；成功后 r_out 为未归一化的 embedding
	int compute(const float *p_samples, int p_count, std::vector<float> &r_out, std::string &r_error);

private:
	void *extractor = nullptr; // const SherpaOnnxSpeakerEmbeddingExtractor*
	int embedding_dim = 0;
};

} // namespace voiceprint

#endif // VOICEPRINT_SPEAKER_EMBEDDER_H
