#include "vocab_manager.h"

#include <algorithm>
#include <cstdio>
#include <random>
#include <sstream>

namespace {

std::wstring u8_to_w(const std::string& s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
    if (n <= 1) return L"";
    std::wstring out(static_cast<size_t>(n - 1), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, out.data(), n);
    return out;
}

std::string trim_str(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r' || s[a] == '\n')) ++a;
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r' || s[b - 1] == '\n')) --b;
    return s.substr(a, b - a);
}

int count_stars(const std::string& s) {
    std::string t = trim_str(s);
    if (t.empty()) return 1;
    if (t[0] >= '1' && t[0] <= '5') return t[0] - '0';
    /* 统计 UTF-8 星标 ★ (E2 98 85) 出现次数 */
    int cnt = 0;
    for (size_t i = 0; i + 2 < t.size(); ++i) {
        if (static_cast<unsigned char>(t[i]) == 0xE2 &&
            static_cast<unsigned char>(t[i + 1]) == 0x98 &&
            static_cast<unsigned char>(t[i + 2]) == 0x85) {
            ++cnt;
            i += 2;
        }
    }
    if (cnt <= 0) cnt = 1;
    if (cnt > 5) cnt = 5;
    return cnt;
}

/* RFC-4180 CSV 解析：支持引号包裹逗号/换行、双引号转义 */
std::vector<std::vector<std::string>> parse_csv_content(const std::string& text) {
    std::vector<std::vector<std::string>> rows;
    std::vector<std::string> row;
    std::string field;
    bool in_quotes = false;

    size_t start = 0;
    if (text.size() >= 3 &&
        static_cast<unsigned char>(text[0]) == 0xEF &&
        static_cast<unsigned char>(text[1]) == 0xBB &&
        static_cast<unsigned char>(text[2]) == 0xBF) {
        start = 3;
    }

    for (size_t i = start; i < text.size(); ++i) {
        char c = text[i];
        if (in_quotes) {
            if (c == '"') {
                if (i + 1 < text.size() && text[i + 1] == '"') {
                    field.push_back('"');
                    ++i;
                } else {
                    in_quotes = false;
                }
            } else {
                field.push_back(c);
            }
        } else {
            if (c == '"') {
                in_quotes = true;
            } else if (c == ',') {
                row.push_back(std::move(field));
                field.clear();
            } else if (c == '\r') {
                continue;
            } else if (c == '\n') {
                row.push_back(std::move(field));
                field.clear();
                if (!row.empty() && !(row.size() == 1 && row[0].empty())) {
                    rows.push_back(std::move(row));
                }
                row.clear();
            } else {
                field.push_back(c);
            }
        }
    }
    if (!field.empty() || !row.empty()) {
        row.push_back(std::move(field));
        if (!(row.size() == 1 && row[0].empty())) rows.push_back(std::move(row));
    }
    return rows;
}

/* 按口音偏好格式化音标：us=美式(默认) | uk=英式 | both=英美双显 */
std::string format_phonetic(const std::string& raw, const std::string& accent) {
    std::string s = trim_str(raw);
    if (s.empty()) return "";
    size_t uk_p = s.find("英:");
    size_t us_p = s.find("美:");
    if (uk_p != std::string::npos && us_p != std::string::npos && us_p > uk_p) {
        std::string uk = trim_str(s.substr(uk_p + 4, us_p - (uk_p + 4)));
        std::string us = trim_str(s.substr(us_p + 4));
        if (accent == "uk") {
            return !uk.empty() ? uk : us;
        }
        if (accent == "both") {
            if (uk == us && !us.empty()) return us;
            if (!uk.empty() && !us.empty()) {
                std::string both = "英" + uk + " 美" + us;
                return (both.size() <= 54) ? both : us;
            }
            return !us.empty() ? us : uk;
        }
        /* 默认 us 美式 */
        return !us.empty() ? us : uk;
    }
    if (uk_p != std::string::npos) return trim_str(s.substr(uk_p + 4));
    if (us_p != std::string::npos) return trim_str(s.substr(us_p + 4));
    return s;
}

bool file_exists_u8(const std::string& path) {
    std::wstring wp = u8_to_w(path);
    if (wp.empty()) return false;
    DWORD attr = GetFileAttributesW(wp.c_str());
    return attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY);
}

} // namespace

std::string VocabManager::default_csv_path(const std::string& exe_dir) {
    const std::string cands[] = {
        exe_dir + "\\vocab\\生词本_学习版.csv",
        exe_dir + "\\..\\dist\\vocab\\生词本_学习版.csv",
        exe_dir + "\\..\\..\\..\\dist\\vocab\\生词本_学习版.csv",
        exe_dir + "\\生词本_2026-12-15.csv",
        exe_dir + "\\..\\..\\..\\..\\生词本_2026-12-15.csv",
    };
    for (const auto& p : cands) {
        if (file_exists_u8(p)) return p;
    }
    return cands[0];
}

bool VocabManager::load_csv(const std::string& utf8_path) {
    std::wstring wp = u8_to_w(utf8_path);
    if (wp.empty()) return false;

    FILE* fp = _wfopen(wp.c_str(), L"rb");
    if (!fp) return false;
    fseek(fp, 0, SEEK_END);
    long sz = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    if (sz <= 0 || sz > 32 * 1024 * 1024) {
        fclose(fp);
        return false;
    }
    std::string content(static_cast<size_t>(sz), '\0');
    size_t rd = fread(content.data(), 1, static_cast<size_t>(sz), fp);
    fclose(fp);
    content.resize(rd);

    auto rows = parse_csv_content(content);
    if (rows.size() < 2) return false;

    /* 识别表头列索引 */
    int c_word = 0, c_star = -1, c_phon = -1, c_mean = -1, c_ex_en = -1, c_ex_cn = -1, c_note = -1;
    const auto& hdr = rows[0];
    for (int i = 0; i < static_cast<int>(hdr.size()); ++i) {
        std::string h = trim_str(hdr[i]);
        if (h == "word" || h == "单词") c_word = i;
        else if (h == "star" || h == "星标") c_star = i;
        else if (h == "phonetic" || h == "音标") c_phon = i;
        else if (h == "meaning" || h == "释义") c_mean = i;
        else if (h == "example_en" || h == "例句") c_ex_en = i;
        else if (h == "example_cn" || h == "例句翻译") c_ex_cn = i;
        else if (h == "note" || h == "笔记") c_note = i;
    }

    auto col = [](const std::vector<std::string>& r, int idx) -> std::string {
        if (idx < 0 || idx >= static_cast<int>(r.size())) return "";
        return trim_str(r[idx]);
    };

    std::vector<VocabWord> parsed;
    parsed.reserve(rows.size() - 1);
    for (size_t r = 1; r < rows.size(); ++r) {
        std::string w = col(rows[r], c_word);
        if (w.empty()) continue;
        VocabWord item;
        item.word = std::move(w);
        item.star = (c_star >= 0) ? count_stars(col(rows[r], c_star)) : 1;
        item.phonetic = col(rows[r], c_phon);
        item.meaning = col(rows[r], c_mean);
        item.example_en = col(rows[r], c_ex_en);
        item.example_cn = col(rows[r], c_ex_cn);
        if (item.example_en.empty() && c_note >= 0) {
            std::string note = col(rows[r], c_note);
            if (note.rfind("生词来源:", 0) == 0) note = trim_str(note.substr(13));
            if (!note.empty()) item.example_en = note;
        }
        parsed.push_back(std::move(item));
    }

    if (parsed.empty()) return false;

    std::lock_guard<std::mutex> lk(mtx_);
    path_ = utf8_path;
    words_ = std::move(parsed);
    rebuild_group_order_locked();
    pos_in_group_ = 0;
    phase_ = 0;
    stage_start_ms_ = GetTickCount64();
    dirty_ = true;
    return true;
}

void VocabManager::rebuild_group_order_locked() {
    order_.clear();
    if (words_.empty()) return;
    if (group_size_ < 5) group_size_ = 5;
    if (group_size_ > 200) group_size_ = 200;

    int total = static_cast<int>(words_.size());
    int gcnt = (total + group_size_ - 1) / group_size_;
    if (group_1based_ < 1) group_1based_ = 1;
    if (group_1based_ > gcnt) group_1based_ = gcnt;

    int lo = (group_1based_ - 1) * group_size_;
    int hi = std::min(lo + group_size_, total);
    order_.reserve(static_cast<size_t>(hi - lo));
    for (int i = lo; i < hi; ++i) order_.push_back(i);

    if (shuffle_ && order_.size() > 1) {
        std::mt19937 rng(static_cast<unsigned>(GetTickCount64() ^ (group_1based_ * 2654435761u)));
        std::shuffle(order_.begin(), order_.end(), rng);
    }
    if (pos_in_group_ >= static_cast<int>(order_.size())) pos_in_group_ = 0;
}

void VocabManager::apply_settings(int group_size, int group_1based, int word_sec, int example_sec, bool shuffle,
                                  const std::string& accent, ULONGLONG now_ms) {
    std::lock_guard<std::mutex> lk(mtx_);
    group_size = std::clamp(group_size, 5, 200);
    word_sec = std::clamp(word_sec, 2, 120);
    example_sec = std::clamp(example_sec, 0, 120);
    std::string acc = (accent == "uk" || accent == "both") ? accent : "us";

    bool group_changed = (group_size != group_size_) || (group_1based != group_1based_) || (shuffle != shuffle_);
    bool dur_changed = (word_sec != word_sec_) || (example_sec != example_sec_);
    bool acc_changed = (acc != accent_);

    group_size_ = group_size;
    group_1based_ = std::max(1, group_1based);
    word_sec_ = word_sec;
    example_sec_ = example_sec;
    shuffle_ = shuffle;
    accent_ = acc;

    if (group_changed) {
        pos_in_group_ = 0;
        phase_ = 0;
        rebuild_group_order_locked();
        stage_start_ms_ = now_ms;
        dirty_ = true;
    } else if (dur_changed || acc_changed) {
        if (phase_ == 1 && example_sec_ == 0) phase_ = 0;
        if (dur_changed) stage_start_ms_ = now_ms;
        dirty_ = true;
    }
}

const VocabWord* VocabManager::current_word_locked() const {
    if (words_.empty() || order_.empty()) return nullptr;
    int idx = order_[pos_in_group_ % static_cast<int>(order_.size())];
    if (idx < 0 || idx >= static_cast<int>(words_.size())) return nullptr;
    return &words_[idx];
}

int VocabManager::current_phase_dur_locked() const {
    return (phase_ == 1 && example_sec_ > 0) ? example_sec_ : word_sec_;
}

bool VocabManager::tick(ULONGLONG now_ms, bool enabled) {
    std::lock_guard<std::mutex> lk(mtx_);
    if (words_.empty() || order_.empty()) return false;

    if (stage_start_ms_ == 0) stage_start_ms_ = now_ms;

    if (enabled && !paused_) {
        const VocabWord* w = current_word_locked();
        ULONGLONG dur_ms = static_cast<ULONGLONG>(current_phase_dur_locked()) * 1000ULL;
        if (now_ms >= stage_start_ms_ && (now_ms - stage_start_ms_) >= dur_ms) {
            if (phase_ == 0 && example_sec_ > 0 && w && !w->example_en.empty()) {
                phase_ = 1;
            } else {
                phase_ = 0;
                pos_in_group_ = (pos_in_group_ + 1) % static_cast<int>(order_.size());
                if (pos_in_group_ == 0 && shuffle_) {
                    rebuild_group_order_locked();
                }
            }
            stage_start_ms_ = now_ms;
            dirty_ = true;
        }
    }

    if (dirty_) {
        dirty_ = false;
        return true;
    }
    return false;
}

void VocabManager::mark_dirty() {
    std::lock_guard<std::mutex> lk(mtx_);
    if (!order_.empty()) dirty_ = true;
}

void VocabManager::step(int delta, ULONGLONG now_ms) {
    std::lock_guard<std::mutex> lk(mtx_);
    if (order_.empty()) return;
    int n = static_cast<int>(order_.size());
    pos_in_group_ = ((pos_in_group_ + delta) % n + n) % n;
    phase_ = 0;
    stage_start_ms_ = now_ms;
    dirty_ = true;
}

void VocabManager::toggle_pause(ULONGLONG now_ms) {
    std::lock_guard<std::mutex> lk(mtx_);
    paused_ = !paused_;
    stage_start_ms_ = now_ms;
    dirty_ = true;
}

void VocabManager::set_group(int group_1based, ULONGLONG now_ms) {
    std::lock_guard<std::mutex> lk(mtx_);
    group_1based_ = std::max(1, group_1based);
    pos_in_group_ = 0;
    phase_ = 0;
    rebuild_group_order_locked();
    stage_start_ms_ = now_ms;
    dirty_ = true;
}

/* UTF-8 安全截断并转义 JSON 字符串 */
std::string VocabManager::json_escape(const std::string& s, size_t max_bytes) {
    std::string out;
    out.reserve(std::min(s.size(), max_bytes) + 8);
    size_t i = 0;
    while (i < s.size()) {
        unsigned char ch = static_cast<unsigned char>(s[i]);
        size_t char_len = 1;
        if ((ch & 0xE0) == 0xC0) char_len = 2;
        else if ((ch & 0xF0) == 0xE0) char_len = 3;
        else if ((ch & 0xF8) == 0xF0) char_len = 4;
        if (i + char_len > s.size()) break;
        if (out.size() + char_len + 2 > max_bytes) break;

        if (char_len == 1) {
            if (ch == '"' || ch == '\\') {
                out.push_back('\\');
                out.push_back(static_cast<char>(ch));
            } else if (ch < 0x20) {
                out.push_back(' ');
            } else {
                out.push_back(static_cast<char>(ch));
            }
        } else {
            out.append(s, i, char_len);
        }
        i += char_len;
    }
    return out;
}

std::string VocabManager::build_json_frame() {
    std::lock_guard<std::mutex> lk(mtx_);
    const VocabWord* w = current_word_locked();
    if (!w) return "";

    int total = static_cast<int>(words_.size());
    int gcnt = (total + group_size_ - 1) / group_size_;
    int dur = current_phase_dur_locked();

    std::ostringstream oss;
    oss << "{\"t\":\"vocab\""
        << ",\"w\":\"" << json_escape(w->word, 60) << "\""
        << ",\"phn\":\"" << json_escape(format_phonetic(w->phonetic, accent_), 60) << "\""
        << ",\"s\":" << w->star
        << ",\"m\":\"" << json_escape(w->meaning, 136) << "\""
        << ",\"e\":\"" << json_escape(w->example_en, 152) << "\""
        << ",\"ec\":\"" << json_escape(w->example_cn, 136) << "\""
        << ",\"i\":" << (pos_in_group_ + 1)
        << ",\"n\":" << order_.size()
        << ",\"g\":" << group_1based_
        << ",\"gt\":" << gcnt
        << ",\"ph\":" << phase_
        << ",\"d\":" << dur
        << ",\"p\":" << (paused_ ? 1 : 0)
        << "}";
    return oss.str();
}

VocabSnapshot VocabManager::snapshot() {
    std::lock_guard<std::mutex> lk(mtx_);
    VocabSnapshot snap;
    snap.loaded = !words_.empty();
    snap.paused = paused_;
    snap.total_words = static_cast<int>(words_.size());
    snap.group_size = group_size_;
    snap.group_count = words_.empty() ? 0 : (snap.total_words + group_size_ - 1) / group_size_;
    snap.cur_group = group_1based_;
    snap.cur_in_group = order_.empty() ? 0 : (pos_in_group_ + 1);
    snap.cur_group_len = static_cast<int>(order_.size());
    snap.phase = phase_;
    snap.dur_sec = current_phase_dur_locked();
    if (const VocabWord* w = current_word_locked()) {
        snap.current = *w;
        snap.current.phonetic = format_phonetic(w->phonetic, accent_);
    }
    return snap;
}

std::vector<std::string> VocabManager::group_labels() {
    std::lock_guard<std::mutex> lk(mtx_);
    std::vector<std::string> labels;
    if (words_.empty()) return labels;
    int total = static_cast<int>(words_.size());
    int gcnt = (total + group_size_ - 1) / group_size_;
    labels.reserve(static_cast<size_t>(gcnt));
    for (int g = 1; g <= gcnt; ++g) {
        int lo = (g - 1) * group_size_;
        int hi = std::min(lo + group_size_, total);
        std::ostringstream oss;
        oss << "第 " << g << " 组 (" << (lo + 1) << "-" << hi << " · " << words_[lo].word << "...)";
        labels.push_back(oss.str());
    }
    return labels;
}

std::string VocabManager::loaded_path() {
    std::lock_guard<std::mutex> lk(mtx_);
    return path_;
}
