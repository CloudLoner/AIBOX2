#pragma once
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <mutex>
#include <string>
#include <vector>

struct VocabWord {
    std::string word;
    int         star = 1;
    std::string phonetic;
    std::string meaning;
    std::string example_en;
    std::string example_cn;
};

struct VocabSnapshot {
    bool        loaded = false;
    bool        paused = false;
    int         total_words = 0;
    int         group_size = 30;
    int         group_count = 0;
    int         cur_group = 1;    /* 1-based */
    int         cur_in_group = 1; /* 1-based */
    int         cur_group_len = 0;
    int         phase = 0;        /* 0=word+meaning, 1=example */
    int         dur_sec = 6;
    VocabWord   current;
};

class VocabManager {
public:
    /* 加载 CSV（自动识别学习版 6 列或原始生词本 5 列，支持中文路径与 UTF-8 BOM） */
    bool load_csv(const std::string& utf8_path);

    /* 解析默认词表路径（优先 dist\vocab\生词本_学习版.csv） */
    static std::string default_csv_path(const std::string& exe_dir);

    /* 应用设置（组大小、当前组号、单词秒数、例句秒数、随机开关、音标口音 us/uk/both） */
    void apply_settings(int group_size, int group_1based, int word_sec, int example_sec, bool shuffle,
                        const std::string& accent, ULONGLONG now_ms);

    /* 定时推进状态机；返回 true 表示需要下发新的 vocab 帧 */
    bool tick(ULONGLONG now_ms, bool enabled);

    /* 强制要求下一次 tick 下发当前词（例如刚连上串口或打开单词页时） */
    void mark_dirty();

    /* 手动切词 / 暂停 / 切组 */
    void step(int delta, ULONGLONG now_ms);
    void toggle_pause(ULONGLONG now_ms);
    void set_group(int group_1based, ULONGLONG now_ms);

    /* 生成当前词的 JSON 协议帧（不含 @AIBOX: 前缀） */
    std::string build_json_frame();

    /* 获取 UI 展示用快照与分组下拉列表 */
    VocabSnapshot snapshot();
    std::vector<std::string> group_labels();
    std::string loaded_path();

private:
    void rebuild_group_order_locked();
    const VocabWord* current_word_locked() const;
    int current_phase_dur_locked() const;
    static std::string json_escape(const std::string& s, size_t max_bytes);

    std::mutex mtx_;
    std::string path_;
    std::vector<VocabWord> words_;
    std::vector<int> order_;      /* 当前组内的词索引（相对 words_） */

    int group_size_ = 30;
    int group_1based_ = 1;
    int word_sec_ = 6;
    int example_sec_ = 6;
    bool shuffle_ = false;
    std::string accent_ = "us";

    int pos_in_group_ = 0;        /* 0-based index into order_ */
    int phase_ = 0;               /* 0=word, 1=example */
    bool paused_ = false;
    bool dirty_ = false;
    ULONGLONG stage_start_ms_ = 0;
};
