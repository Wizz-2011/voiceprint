// src/speaker/voice_store.cpp
#include "voice_store.h"

#include "../error_codes.h"

#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/packed_byte_array.hpp>

#include <chrono>
#include <cmath>
#include <cstring>

using namespace godot;

namespace voiceprint {

namespace {

constexpr char kMagic[4] = { 'V', 'P', 'D', 'B' };
constexpr uint32_t kFormatVersion = 1;

int64_t now_ms() {
	using namespace std::chrono;
	return duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
}

void write_string(Ref<FileAccess> &p_file, const std::string &p_value) {
	p_file->store_32(static_cast<int32_t>(p_value.size()));
	if (!p_value.empty()) {
		p_file->store_buffer(reinterpret_cast<const uint8_t *>(p_value.data()),
				static_cast<int64_t>(p_value.size()));
	}
}

bool read_string(Ref<FileAccess> &p_file, std::string &r_value) {
	const int64_t length = p_file->get_32();
	if (length < 0 || length > (1 << 20)) { // 1 MB 上限，防御损坏文件
		return false;
	}
	r_value.clear();
	if (length == 0) {
		return true;
	}
	const PackedByteArray bytes = p_file->get_buffer(length);
	if (bytes.size() != length) {
		return false;
	}
	r_value.assign(reinterpret_cast<const char *>(bytes.ptr()), static_cast<size_t>(length));
	return true;
}

} // namespace

// ---------------------------------------------------------------------------
// 数学工具
// ---------------------------------------------------------------------------
void VoiceStore::normalize(std::vector<float> &r_vector) {
	double sum_squares = 0.0;
	for (const float value : r_vector) {
		sum_squares += static_cast<double>(value) * static_cast<double>(value);
	}
	const double norm = std::sqrt(sum_squares);
	if (norm < 1e-12) {
		return;
	}
	const float inverse = static_cast<float>(1.0 / norm);
	for (float &value : r_vector) {
		value *= inverse;
	}
}

float VoiceStore::cosine_similarity(const std::vector<float> &p_a, const std::vector<float> &p_b) {
	if (p_a.empty() || p_a.size() != p_b.size()) {
		return 0.0f;
	}
	double dot = 0.0;
	double norm_a = 0.0;
	double norm_b = 0.0;
	for (size_t i = 0; i < p_a.size(); ++i) {
		const double a = static_cast<double>(p_a[i]);
		const double b = static_cast<double>(p_b[i]);
		dot += a * b;
		norm_a += a * a;
		norm_b += b * b;
	}
	if (norm_a < 1e-12 || norm_b < 1e-12) {
		return 0.0f;
	}
	return static_cast<float>(dot / (std::sqrt(norm_a) * std::sqrt(norm_b)));
}

// ---------------------------------------------------------------------------
// 载入 / 保存
// ---------------------------------------------------------------------------
bool VoiceStore::load(const String &p_path, int p_expected_dim, String &r_error) {
	speakers.clear();
	embedding_dim = (p_expected_dim > 0) ? p_expected_dim : 0;
	model_version.clear();
	r_error = String();

	if (!FileAccess::file_exists(p_path)) {
		return true; // 空库
	}

	Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::READ);
	if (file.is_null()) {
		r_error = String("无法打开声纹库：") + p_path;
		return false;
	}

	const PackedByteArray magic = file->get_buffer(4);
	if (magic.size() != 4 || std::memcmp(magic.ptr(), kMagic, 4) != 0) {
		r_error = String("声纹库文件头不匹配（旧格式或已损坏）：") + p_path;
		return false;
	}

	const int64_t version = file->get_32();
	if (version != static_cast<int64_t>(kFormatVersion)) {
		r_error = String("声纹库格式版本不支持：") + String::num_int64(version);
		return false;
	}

	const int file_dim = static_cast<int>(file->get_32());
	if (p_expected_dim > 0 && file_dim != p_expected_dim) {
		r_error = String("声纹库维度 ") + String::num_int64(file_dim) + " 与当前模型维度 " +
				String::num_int64(p_expected_dim) + " 不一致，请换用匹配的模型或执行 clear_all() 重建";
		return false;
	}
	embedding_dim = file_dim;

	std::string stored_model_version;
	if (!read_string(file, stored_model_version)) {
		r_error = "读取模型版本失败（文件可能损坏）";
		return false;
	}
	model_version = stored_model_version;

	const int64_t speaker_count = file->get_32();
	if (speaker_count < 0 || speaker_count > 100000) {
		r_error = "声纹库中的说话人数量异常";
		return false;
	}

	for (int64_t index = 0; index < speaker_count; ++index) {
		SpeakerRecord record;
		if (!read_string(file, record.id)) {
			r_error = "读取 speaker_id 失败";
			return false;
		}

		const int64_t template_count = file->get_32();
		if (template_count <= 0 || template_count > MAX_TEMPLATES_PER_SPEAKER) {
			r_error = "模板数量异常";
			return false;
		}

		record.created_at_ms = file->get_64();
		record.updated_at_ms = file->get_64();

		for (int64_t t = 0; t < template_count; ++t) {
			std::vector<float> embedding(static_cast<size_t>(embedding_dim), 0.0f);
			for (int d = 0; d < embedding_dim; ++d) {
				embedding[static_cast<size_t>(d)] = file->get_float();
			}
			record.templates.push_back(std::move(embedding));
		}

		rebuild_center(record);
		speakers.push_back(std::move(record));
	}

	file->close();
	return true;
}

bool VoiceStore::save(const String &p_path, String &r_error) const {
	r_error = String();

	Ref<FileAccess> file = FileAccess::open(p_path, FileAccess::WRITE);
	if (file.is_null()) {
		r_error = String("无法写入声纹库：") + p_path;
		return false;
	}

	file->store_buffer(reinterpret_cast<const uint8_t *>(kMagic), 4);
	file->store_32(static_cast<int32_t>(kFormatVersion));
	file->store_32(static_cast<int32_t>(embedding_dim));
	write_string(file, model_version);
	file->store_32(static_cast<int32_t>(speakers.size()));

	for (const SpeakerRecord &record : speakers) {
		write_string(file, record.id);
		file->store_32(static_cast<int32_t>(record.templates.size()));
		file->store_64(record.created_at_ms);
		file->store_64(record.updated_at_ms);
		for (const std::vector<float> &templ : record.templates) {
			for (int d = 0; d < embedding_dim; ++d) {
				file->store_float(templ[static_cast<size_t>(d)]);
			}
		}
	}

	file->close();
	return true;
}

// ---------------------------------------------------------------------------
// 注册 / 删除 / 清空
// ---------------------------------------------------------------------------
int VoiceStore::enroll(const String &p_speaker_id, const std::vector<float> &p_embedding,
		const std::string &p_model_version, String &r_error) {
	r_error = String();

	if (p_speaker_id.strip_edges().is_empty()) {
		r_error = "speaker_id 不能为空";
		return ERR_SPEAKER_ID_INVALID;
	}
	if (p_embedding.empty()) {
		r_error = "embedding 为空";
		return ERR_EMBEDDING_EMPTY;
	}
	if (embedding_dim <= 0) {
		embedding_dim = static_cast<int>(p_embedding.size());
	}
	if (static_cast<int>(p_embedding.size()) != embedding_dim) {
		r_error = String("embedding 维度 ") + String::num_int64(static_cast<int64_t>(p_embedding.size())) +
				" 与声纹库维度 " + String::num_int64(embedding_dim) + " 不一致";
		return ERR_EMBEDDING_DIM_MISMATCH;
	}

	model_version = p_model_version;
	const int64_t timestamp = now_ms();

	const int index = find_speaker_index(p_speaker_id);
	if (index >= 0) {
		SpeakerRecord &record = speakers[static_cast<size_t>(index)];
		record.templates.push_back(p_embedding);
		while (static_cast<int>(record.templates.size()) > MAX_TEMPLATES_PER_SPEAKER) {
			record.templates.erase(record.templates.begin());
		}
		record.updated_at_ms = timestamp;
		rebuild_center(record);
		return ERR_OK;
	}

	SpeakerRecord record;
	const CharString id_utf8 = p_speaker_id.utf8();
	record.id.assign(id_utf8.get_data(), static_cast<size_t>(id_utf8.length()));
	record.templates.push_back(p_embedding);
	record.created_at_ms = timestamp;
	record.updated_at_ms = timestamp;
	rebuild_center(record);
	speakers.push_back(std::move(record));
	return ERR_OK;
}

bool VoiceStore::remove(const String &p_speaker_id) {
	const int index = find_speaker_index(p_speaker_id);
	if (index < 0) {
		return false;
	}
	speakers.erase(speakers.begin() + index);
	return true;
}

bool VoiceStore::clear() {
	const bool had_content = !speakers.empty();
	speakers.clear();
	return had_content;
}

// ---------------------------------------------------------------------------
// 查询
// ---------------------------------------------------------------------------
Array VoiceStore::list_speakers() const {
	Array result;
	for (const SpeakerRecord &record : speakers) {
		Dictionary item;
		item["speaker_id"] = String::utf8(record.id.c_str(), static_cast<int>(record.id.size()));
		item["template_count"] = static_cast<int>(record.templates.size());
		item["created_at_ms"] = record.created_at_ms;
		item["updated_at_ms"] = record.updated_at_ms;
		item["dim"] = embedding_dim;
		result.push_back(item);
	}
	return result;
}

float VoiceStore::similarity_to_speaker(const String &p_speaker_id,
		const std::vector<float> &p_normalized_embedding, bool &r_found) const {
	r_found = false;
	const int index = find_speaker_index(p_speaker_id);
	if (index < 0) {
		return 0.0f;
	}
	const SpeakerRecord &record = speakers[static_cast<size_t>(index)];
	if (record.center.empty()) {
		return 0.0f;
	}
	r_found = true;
	return cosine_similarity(record.center, p_normalized_embedding);
}

float VoiceStore::find_best(const std::vector<float> &p_normalized_embedding, String &r_best_id) const {
	r_best_id = String();
	float best_score = -1.0f;
	for (const SpeakerRecord &record : speakers) {
		if (record.center.empty()) {
			continue;
		}
		const float score = cosine_similarity(record.center, p_normalized_embedding);
		if (score > best_score) {
			best_score = score;
			r_best_id = String::utf8(record.id.c_str(), static_cast<int>(record.id.size()));
		}
	}
	return best_score;
}

// ---------------------------------------------------------------------------
// 内部
// ---------------------------------------------------------------------------
int VoiceStore::find_speaker_index(const String &p_speaker_id) const {
	const CharString id_utf8 = p_speaker_id.utf8();
	const std::string target(id_utf8.get_data(), static_cast<size_t>(id_utf8.length()));
	for (size_t i = 0; i < speakers.size(); ++i) {
		if (speakers[i].id == target) {
			return static_cast<int>(i);
		}
	}
	return -1;
}

void VoiceStore::rebuild_center(SpeakerRecord &r_record) const {
	r_record.center.clear();
	if (r_record.templates.empty() || embedding_dim <= 0) {
		return;
	}

	std::vector<float> center(static_cast<size_t>(embedding_dim), 0.0f);
	int used = 0;
	for (const std::vector<float> &templ : r_record.templates) {
		if (static_cast<int>(templ.size()) != embedding_dim) {
			continue;
		}
		for (int d = 0; d < embedding_dim; ++d) {
			center[static_cast<size_t>(d)] += templ[static_cast<size_t>(d)];
		}
		++used;
	}
	if (used == 0) {
		return;
	}

	const float scale = 1.0f / static_cast<float>(used);
	for (float &value : center) {
		value *= scale;
	}
	normalize(center);
	r_record.center = std::move(center);
}

} // namespace voiceprint
