// src/speaker/voice_store.h
// 本地声纹库：注册模板的存储、中心向量维护、余弦相似度匹配。
//
// 存储格式（二进制，文件名默认 user://voiceprint_store.vpdb）：
//   magic        "VPDB"                    4 bytes
//   version      u32 = 1
//   embedding_dim u32                      // 维度一致性校验的依据
//   model_ver_len u32 + utf8               // 写库时的模型版本
//   speaker_count u32
//   每个 speaker：
//     id_len u32 + utf8
//     template_count u32
//     created_at_ms i64
//     updated_at_ms i64
//     每个模板：dim × float32（未归一化原始 embedding）
//
// 为什么不用 JSON：
//   1. 二进制读写只依赖 FileAccess 的 get_32/store_32/get_float/store_float，
//      C++ 侧无需 JSON 解析器；
//   2. 声纹是生物识别数据，二进制不易被随手编辑或误传；
//   3. 体积更小（192 维 float × N）。
//   需要人工查看时用 Voiceprint.list_speakers() 取结构化摘要。
//
// 隐私：只保存在本机 user:// 下，不联网、不上传；clear_all() 会删除该文件。

#ifndef VOICEPRINT_VOICE_STORE_H
#define VOICEPRINT_VOICE_STORE_H

#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/string.hpp>

#include <string>
#include <vector>

namespace voiceprint {

struct SpeakerRecord {
	std::string id;
	std::vector<std::vector<float>> templates; // 每条为 dim 维原始 embedding
	std::vector<float> center;                 // 模板平均后 L2 归一化的中心向量
	int64_t created_at_ms = 0;
	int64_t updated_at_ms = 0;
};

class VoiceStore {
public:
	// 每个说话人最多保留的模板数；超出后丢弃最旧的，避免库无限增长
	static constexpr int MAX_TEMPLATES_PER_SPEAKER = 5;

	// 原地 L2 归一化（全零向量不做处理）
	static void normalize(std::vector<float> &r_vector);
	// 余弦相似度（内部自带归一化，维度不同返回 0）
	static float cosine_similarity(const std::vector<float> &p_a, const std::vector<float> &p_b);

	// 加载：文件不存在视为空库（返回 true）
	bool load(const godot::String &p_path, int p_expected_dim, godot::String &r_error);
	bool save(const godot::String &p_path, godot::String &r_error) const;

	// 注册/追加模板；维度不一致返回 ERR_EMBEDDING_DIM_MISMATCH（2103）
	int enroll(const godot::String &p_speaker_id, const std::vector<float> &p_embedding,
			const std::string &p_model_version, godot::String &r_error);

	bool remove(const godot::String &p_speaker_id);
	bool clear();

	// 结构化摘要，供 GDScript 展示（不含 embedding 本体）
	godot::Array list_speakers() const;

	// 与指定说话人的相似度；未注册时 r_found = false
	float similarity_to_speaker(const godot::String &p_speaker_id,
			const std::vector<float> &p_normalized_embedding, bool &r_found) const;

	// 闭集识别：返回最高分，r_best_id 输出对应 id（空库返回 -1.0）
	float find_best(const std::vector<float> &p_normalized_embedding, godot::String &r_best_id) const;

	int get_dim() const { return embedding_dim; }
	int get_speaker_count() const { return static_cast<int>(speakers.size()); }
	const std::string &get_model_version() const { return model_version; }
	void set_model_version(const std::string &p_version) { model_version = p_version; }

private:
	int find_speaker_index(const godot::String &p_speaker_id) const;
	void rebuild_center(SpeakerRecord &r_record) const;

	std::vector<SpeakerRecord> speakers;
	int embedding_dim = 0;
	std::string model_version;
};

} // namespace voiceprint

#endif // VOICEPRINT_VOICE_STORE_H
