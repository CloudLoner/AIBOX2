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
    std::string sit_style   = "anim";
    std::string sit_anim    = "rest";
    int         sit_dur_sec = 30;
    bool        meeting_enable = true;
    std::string meeting_invite_style = "flash";
    std::string meeting_invite_anim  = "call";
    int         meeting_invite_dur   = 30;
    bool        meeting_invite_sticky = true;
    std::string meeting_start_style  = "anim";
    std::string meeting_start_anim   = "call";
    int         meeting_start_dur    = 30;
    std::string pet_pack = "01_pudding-cat-gif";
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
    GetPrivateProfileStringA("health", "sit_style", "anim", buf, sizeof(buf), ini_path.c_str());
    cfg.sit_style = buf;
    GetPrivateProfileStringA("health", "sit_anim", "rest", buf, sizeof(buf), ini_path.c_str());
    cfg.sit_anim = buf;
    cfg.sit_dur_sec = static_cast<int>(GetPrivateProfileIntA("health", "sit_dur_sec", 30, ini_path.c_str()));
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
    return cfg;
}

inline void save_config(const std::string& ini_path, const AgentConfig& cfg) {
    WritePrivateProfileStringA("general", "off_work", cfg.off_work.c_str(), ini_path.c_str());
    WritePrivateProfileStringA("general", "offline_mode", cfg.offline_mode ? "1" : "0", ini_path.c_str());
    WritePrivateProfileStringA("weather", "city", cfg.city.c_str(), ini_path.c_str());
    WritePrivateProfileStringA("health", "water_remind_min", std::to_string(cfg.water_remind_min).c_str(), ini_path.c_str());
    WritePrivateProfileStringA("health", "sit_remind_min", std::to_string(cfg.sit_remind_min).c_str(), ini_path.c_str());
    WritePrivateProfileStringA("health", "off_work_warn_min", std::to_string(cfg.off_work_warn_min).c_str(), ini_path.c_str());
    WritePrivateProfileStringA("health", "water_style", cfg.water_style.c_str(), ini_path.c_str());
    WritePrivateProfileStringA("health", "water_anim", cfg.water_anim.c_str(), ini_path.c_str());
    WritePrivateProfileStringA("health", "water_dur_sec", std::to_string(cfg.water_dur_sec).c_str(), ini_path.c_str());
    WritePrivateProfileStringA("health", "sit_style", cfg.sit_style.c_str(), ini_path.c_str());
    WritePrivateProfileStringA("health", "sit_anim", cfg.sit_anim.c_str(), ini_path.c_str());
    WritePrivateProfileStringA("health", "sit_dur_sec", std::to_string(cfg.sit_dur_sec).c_str(), ini_path.c_str());
    WritePrivateProfileStringA("meeting", "enable", cfg.meeting_enable ? "1" : "0", ini_path.c_str());
    WritePrivateProfileStringA("meeting", "invite_style", cfg.meeting_invite_style.c_str(), ini_path.c_str());
    WritePrivateProfileStringA("meeting", "invite_anim", cfg.meeting_invite_anim.c_str(), ini_path.c_str());
    WritePrivateProfileStringA("meeting", "invite_dur", std::to_string(cfg.meeting_invite_dur).c_str(), ini_path.c_str());
    WritePrivateProfileStringA("meeting", "invite_sticky", cfg.meeting_invite_sticky ? "1" : "0", ini_path.c_str());
    WritePrivateProfileStringA("meeting", "start_style", cfg.meeting_start_style.c_str(), ini_path.c_str());
    WritePrivateProfileStringA("meeting", "start_anim", cfg.meeting_start_anim.c_str(), ini_path.c_str());
    WritePrivateProfileStringA("meeting", "start_dur", std::to_string(cfg.meeting_start_dur).c_str(), ini_path.c_str());
    WritePrivateProfileStringA("pet", "active_pack", cfg.pet_pack.c_str(), ini_path.c_str());
}
