#pragma once
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <string>

struct AgentConfig {
    std::string port = "auto";
    DWORD baud = 115200;
    std::string off_work = "18:30";
    bool offline_mode = false;
    std::string city = "SH";
    std::string lat = "31.23";
    std::string lon = "121.47";
    int webhook_port = 18080;
    int water_remind_min = 30;
    int sit_remind_min = 45;
    int off_work_warn_min = 10;
    std::string water_style = "anim";
    std::string water_anim  = "water";
    int         water_dur_sec = 30;
    bool        water_sticky = true;
    std::string sit_style   = "anim";
    std::string sit_anim    = "rest";
    int         sit_dur_sec = 30;
    bool        sit_sticky = true;
    bool        meeting_enable = true;
    std::string meeting_invite_style = "flash";
    std::string meeting_invite_anim  = "call";
    int         meeting_invite_dur   = 30;
    bool        meeting_invite_sticky = true;
    std::string meeting_start_style  = "anim";
    std::string meeting_start_anim   = "call";
    int         meeting_start_dur    = 30;
    std::string pet_pack = "01_pudding-cat-gif";
    bool        carousel_enable = false;
    int         carousel_sec = 15;
    std::string carousel_pages = "overview,clock,monitor";
    bool        busy_enable = false;
    int         busy_kps = 3;          /* 键盘键速阈值：键/秒 */
    int         busy_window_sec = 5;   /* 键速统计窗口 */
    int         busy_cpu = 85;         /* CPU 阈值 %，0 = 不使用 */
    int         busy_min_show_sec = 2; /* 宠物最短显示时间 */
    int         busy_exit_sec = 3;     /* 回落后延迟收起 */
    std::string busy_anim = "coding";
    bool        cal_enable = false;    /* 订阅 ICS 日历，到点提醒会议 */
    std::string cal_url;
    int         cal_lead_min = 0;      /* 提前提醒分钟数，0 = 仅到点 */
    bool        vocab_enable = true;   /* 英语学习自动轮询推送 */
    std::string vocab_csv;             /* 词表 CSV 路径（空则自动找 dist\vocab\生词本_学习版.csv） */
    int         vocab_group_size = 30; /* 每组单词数 */
    int         vocab_group = 1;       /* 当前组号 (1-based) */
    int         vocab_word_sec = 6;    /* 单词+释义显示时长(秒) */
    int         vocab_example_sec = 6; /* 例句显示时长(秒)，0=不显例句 */
    bool        vocab_shuffle = false; /* 组内随机顺序 */
    std::string vocab_accent = "us";   /* us=美式(默认) | uk=英式 | both=英美双显 */
};

inline std::string get_exe_dir() {
    char buf[MAX_PATH] = {0};
    DWORD len = GetModuleFileNameA(nullptr, buf, MAX_PATH);
    std::string path(buf, len);
    auto pos = path.find_last_of("\\/");
    return (pos == std::string::npos) ? "." : path.substr(0, pos);
}

inline AgentConfig load_config(const std::string& ini_path) {
    AgentConfig cfg;
    char buf[128] = {0};

    GetPrivateProfileStringA("serial", "port", "auto", buf, sizeof(buf), ini_path.c_str());
    cfg.port = buf;

    cfg.baud = static_cast<DWORD>(GetPrivateProfileIntA("serial", "baud", 115200, ini_path.c_str()));

    GetPrivateProfileStringA("general", "off_work", "18:30", buf, sizeof(buf), ini_path.c_str());
    cfg.off_work = buf;

    cfg.offline_mode = GetPrivateProfileIntA("general", "offline_mode", 0, ini_path.c_str()) != 0;

    GetPrivateProfileStringA("weather", "city", "SH", buf, sizeof(buf), ini_path.c_str());
    cfg.city = buf;
    GetPrivateProfileStringA("weather", "lat", "31.23", buf, sizeof(buf), ini_path.c_str());
    cfg.lat = buf;
    GetPrivateProfileStringA("weather", "lon", "121.47", buf, sizeof(buf), ini_path.c_str());
    cfg.lon = buf;

    cfg.webhook_port = static_cast<int>(GetPrivateProfileIntA("webhook", "port", 18080, ini_path.c_str()));
    cfg.water_remind_min = static_cast<int>(GetPrivateProfileIntA("health", "water_remind_min", 30, ini_path.c_str()));
    cfg.sit_remind_min = static_cast<int>(GetPrivateProfileIntA("health", "sit_remind_min", 45, ini_path.c_str()));
    cfg.off_work_warn_min = static_cast<int>(GetPrivateProfileIntA("health", "off_work_warn_min", 10, ini_path.c_str()));
    GetPrivateProfileStringA("health", "water_style", "anim", buf, sizeof(buf), ini_path.c_str());
    cfg.water_style = buf;
    GetPrivateProfileStringA("health", "water_anim", "water", buf, sizeof(buf), ini_path.c_str());
    cfg.water_anim = buf;
    cfg.water_dur_sec = static_cast<int>(GetPrivateProfileIntA("health", "water_dur_sec", 30, ini_path.c_str()));
    cfg.water_sticky = GetPrivateProfileIntA("health", "water_sticky", 1, ini_path.c_str()) != 0;
    GetPrivateProfileStringA("health", "sit_style", "anim", buf, sizeof(buf), ini_path.c_str());
    cfg.sit_style = buf;
    GetPrivateProfileStringA("health", "sit_anim", "rest", buf, sizeof(buf), ini_path.c_str());
    cfg.sit_anim = buf;
    cfg.sit_dur_sec = static_cast<int>(GetPrivateProfileIntA("health", "sit_dur_sec", 30, ini_path.c_str()));
    cfg.sit_sticky = GetPrivateProfileIntA("health", "sit_sticky", 1, ini_path.c_str()) != 0;
    cfg.meeting_enable = GetPrivateProfileIntA("meeting", "enable", 1, ini_path.c_str()) != 0;
    GetPrivateProfileStringA("meeting", "invite_style", "flash", buf, sizeof(buf), ini_path.c_str());
    cfg.meeting_invite_style = buf;
    GetPrivateProfileStringA("meeting", "invite_anim", "call", buf, sizeof(buf), ini_path.c_str());
    cfg.meeting_invite_anim = buf;
    cfg.meeting_invite_dur = static_cast<int>(GetPrivateProfileIntA("meeting", "invite_dur", 30, ini_path.c_str()));
    cfg.meeting_invite_sticky = GetPrivateProfileIntA("meeting", "invite_sticky", 1, ini_path.c_str()) != 0;
    GetPrivateProfileStringA("meeting", "start_style", "anim", buf, sizeof(buf), ini_path.c_str());
    cfg.meeting_start_style = buf;
    GetPrivateProfileStringA("meeting", "start_anim", "call", buf, sizeof(buf), ini_path.c_str());
    cfg.meeting_start_anim = buf;
    cfg.meeting_start_dur = static_cast<int>(GetPrivateProfileIntA("meeting", "start_dur", 30, ini_path.c_str()));
    GetPrivateProfileStringA("pet", "active_pack", "01_pudding-cat-gif", buf, sizeof(buf), ini_path.c_str());
    cfg.pet_pack = buf;
    cfg.carousel_enable = GetPrivateProfileIntA("carousel", "enable", 0, ini_path.c_str()) != 0;
    cfg.carousel_sec = static_cast<int>(GetPrivateProfileIntA("carousel", "interval_sec", 15, ini_path.c_str()));
    if (cfg.carousel_sec < 3) cfg.carousel_sec = 3;
    GetPrivateProfileStringA("carousel", "pages", "overview,clock,monitor", buf, sizeof(buf), ini_path.c_str());
    cfg.carousel_pages = buf;
    cfg.busy_enable = GetPrivateProfileIntA("busy", "enable", 0, ini_path.c_str()) != 0;
    cfg.busy_kps = static_cast<int>(GetPrivateProfileIntA("busy", "keys_per_sec", 3, ini_path.c_str()));
    if (cfg.busy_kps < 1) cfg.busy_kps = 1;
    cfg.busy_window_sec = static_cast<int>(GetPrivateProfileIntA("busy", "window_sec", 5, ini_path.c_str()));
    if (cfg.busy_window_sec < 2) cfg.busy_window_sec = 2;
    if (cfg.busy_window_sec > 30) cfg.busy_window_sec = 30;
    cfg.busy_cpu = static_cast<int>(GetPrivateProfileIntA("busy", "cpu_pct", 85, ini_path.c_str()));
    cfg.busy_min_show_sec = static_cast<int>(GetPrivateProfileIntA("busy", "min_show_sec", 2, ini_path.c_str()));
    if (cfg.busy_min_show_sec < 1) cfg.busy_min_show_sec = 1;
    cfg.busy_exit_sec = static_cast<int>(GetPrivateProfileIntA("busy", "exit_sec", 3, ini_path.c_str()));
    if (cfg.busy_exit_sec < 1) cfg.busy_exit_sec = 1;
    GetPrivateProfileStringA("busy", "anim", "coding", buf, sizeof(buf), ini_path.c_str());
    cfg.busy_anim = buf;
    cfg.cal_enable = GetPrivateProfileIntA("calendar", "enable", 0, ini_path.c_str()) != 0;
    {
        char ubuf[2048] = {0};
        GetPrivateProfileStringA("calendar", "ics_url", "", ubuf, sizeof(ubuf), ini_path.c_str());
        cfg.cal_url = ubuf;
    }
    cfg.cal_lead_min = static_cast<int>(GetPrivateProfileIntA("calendar", "lead_min", 0, ini_path.c_str()));
    if (cfg.cal_lead_min < 0) cfg.cal_lead_min = 0;
    cfg.vocab_enable = GetPrivateProfileIntA("vocab", "enable", 1, ini_path.c_str()) != 0;
    {
        char vbuf[1024] = {0};
        GetPrivateProfileStringA("vocab", "csv_path", "", vbuf, sizeof(vbuf), ini_path.c_str());
        cfg.vocab_csv = vbuf;
    }
    cfg.vocab_group_size = static_cast<int>(GetPrivateProfileIntA("vocab", "group_size", 30, ini_path.c_str()));
    if (cfg.vocab_group_size < 5) cfg.vocab_group_size = 5;
    if (cfg.vocab_group_size > 200) cfg.vocab_group_size = 200;
    cfg.vocab_group = static_cast<int>(GetPrivateProfileIntA("vocab", "group", 1, ini_path.c_str()));
    if (cfg.vocab_group < 1) cfg.vocab_group = 1;
    cfg.vocab_word_sec = static_cast<int>(GetPrivateProfileIntA("vocab", "word_sec", 6, ini_path.c_str()));
    if (cfg.vocab_word_sec < 2) cfg.vocab_word_sec = 2;
    if (cfg.vocab_word_sec > 120) cfg.vocab_word_sec = 120;
    cfg.vocab_example_sec = static_cast<int>(GetPrivateProfileIntA("vocab", "example_sec", 6, ini_path.c_str()));
    if (cfg.vocab_example_sec < 0) cfg.vocab_example_sec = 0;
    if (cfg.vocab_example_sec > 120) cfg.vocab_example_sec = 120;
    cfg.vocab_shuffle = GetPrivateProfileIntA("vocab", "shuffle", 0, ini_path.c_str()) != 0;
    GetPrivateProfileStringA("vocab", "accent", "us", buf, sizeof(buf), ini_path.c_str());
    cfg.vocab_accent = buf;
    if (cfg.vocab_accent != "us" && cfg.vocab_accent != "uk" && cfg.vocab_accent != "both") {
        cfg.vocab_accent = "us";
    }
    return cfg;
}

inline void save_config(const std::string& ini_path, const AgentConfig& cfg) {
    WritePrivateProfileStringA("serial", "port", cfg.port.c_str(), ini_path.c_str());
    WritePrivateProfileStringA("general", "off_work", cfg.off_work.c_str(), ini_path.c_str());
    WritePrivateProfileStringA("general", "offline_mode", cfg.offline_mode ? "1" : "0", ini_path.c_str());
    WritePrivateProfileStringA("weather", "city", cfg.city.c_str(), ini_path.c_str());
    WritePrivateProfileStringA("health", "water_remind_min", std::to_string(cfg.water_remind_min).c_str(), ini_path.c_str());
    WritePrivateProfileStringA("health", "sit_remind_min", std::to_string(cfg.sit_remind_min).c_str(), ini_path.c_str());
    WritePrivateProfileStringA("health", "off_work_warn_min", std::to_string(cfg.off_work_warn_min).c_str(), ini_path.c_str());
    WritePrivateProfileStringA("health", "water_style", cfg.water_style.c_str(), ini_path.c_str());
    WritePrivateProfileStringA("health", "water_anim", cfg.water_anim.c_str(), ini_path.c_str());
    WritePrivateProfileStringA("health", "water_dur_sec", std::to_string(cfg.water_dur_sec).c_str(), ini_path.c_str());
    WritePrivateProfileStringA("health", "water_sticky", cfg.water_sticky ? "1" : "0", ini_path.c_str());
    WritePrivateProfileStringA("health", "sit_style", cfg.sit_style.c_str(), ini_path.c_str());
    WritePrivateProfileStringA("health", "sit_anim", cfg.sit_anim.c_str(), ini_path.c_str());
    WritePrivateProfileStringA("health", "sit_dur_sec", std::to_string(cfg.sit_dur_sec).c_str(), ini_path.c_str());
    WritePrivateProfileStringA("health", "sit_sticky", cfg.sit_sticky ? "1" : "0", ini_path.c_str());
    WritePrivateProfileStringA("meeting", "enable", cfg.meeting_enable ? "1" : "0", ini_path.c_str());
    WritePrivateProfileStringA("meeting", "invite_style", cfg.meeting_invite_style.c_str(), ini_path.c_str());
    WritePrivateProfileStringA("meeting", "invite_anim", cfg.meeting_invite_anim.c_str(), ini_path.c_str());
    WritePrivateProfileStringA("meeting", "invite_dur", std::to_string(cfg.meeting_invite_dur).c_str(), ini_path.c_str());
    WritePrivateProfileStringA("meeting", "invite_sticky", cfg.meeting_invite_sticky ? "1" : "0", ini_path.c_str());
    WritePrivateProfileStringA("meeting", "start_style", cfg.meeting_start_style.c_str(), ini_path.c_str());
    WritePrivateProfileStringA("meeting", "start_anim", cfg.meeting_start_anim.c_str(), ini_path.c_str());
    WritePrivateProfileStringA("meeting", "start_dur", std::to_string(cfg.meeting_start_dur).c_str(), ini_path.c_str());
    WritePrivateProfileStringA("pet", "active_pack", cfg.pet_pack.c_str(), ini_path.c_str());
    WritePrivateProfileStringA("carousel", "enable", cfg.carousel_enable ? "1" : "0", ini_path.c_str());
    WritePrivateProfileStringA("carousel", "interval_sec", std::to_string(cfg.carousel_sec).c_str(), ini_path.c_str());
    WritePrivateProfileStringA("carousel", "pages", cfg.carousel_pages.c_str(), ini_path.c_str());
    WritePrivateProfileStringA("busy", "enable", cfg.busy_enable ? "1" : "0", ini_path.c_str());
    WritePrivateProfileStringA("busy", "keys_per_sec", std::to_string(cfg.busy_kps).c_str(), ini_path.c_str());
    WritePrivateProfileStringA("busy", "window_sec", std::to_string(cfg.busy_window_sec).c_str(), ini_path.c_str());
    WritePrivateProfileStringA("busy", "cpu_pct", std::to_string(cfg.busy_cpu).c_str(), ini_path.c_str());
    WritePrivateProfileStringA("busy", "min_show_sec", std::to_string(cfg.busy_min_show_sec).c_str(), ini_path.c_str());
    WritePrivateProfileStringA("busy", "exit_sec", std::to_string(cfg.busy_exit_sec).c_str(), ini_path.c_str());
    WritePrivateProfileStringA("busy", "anim", cfg.busy_anim.c_str(), ini_path.c_str());
    WritePrivateProfileStringA("calendar", "enable", cfg.cal_enable ? "1" : "0", ini_path.c_str());
    WritePrivateProfileStringA("calendar", "ics_url", cfg.cal_url.c_str(), ini_path.c_str());
    WritePrivateProfileStringA("calendar", "lead_min", std::to_string(cfg.cal_lead_min).c_str(), ini_path.c_str());
    WritePrivateProfileStringA("vocab", "enable", cfg.vocab_enable ? "1" : "0", ini_path.c_str());
    WritePrivateProfileStringA("vocab", "csv_path", cfg.vocab_csv.c_str(), ini_path.c_str());
    WritePrivateProfileStringA("vocab", "group_size", std::to_string(cfg.vocab_group_size).c_str(), ini_path.c_str());
    WritePrivateProfileStringA("vocab", "group", std::to_string(cfg.vocab_group).c_str(), ini_path.c_str());
    WritePrivateProfileStringA("vocab", "word_sec", std::to_string(cfg.vocab_word_sec).c_str(), ini_path.c_str());
    WritePrivateProfileStringA("vocab", "example_sec", std::to_string(cfg.vocab_example_sec).c_str(), ini_path.c_str());
    WritePrivateProfileStringA("vocab", "shuffle", cfg.vocab_shuffle ? "1" : "0", ini_path.c_str());
    WritePrivateProfileStringA("vocab", "accent", cfg.vocab_accent.c_str(), ini_path.c_str());
}
