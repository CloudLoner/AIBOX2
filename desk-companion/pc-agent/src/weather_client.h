#pragma once
#include <string>

struct WeatherData {
    bool valid = false;
    int temp_c = 0;
    int feels_c = 0;
    int humid_pct = 0;
    int wind_kmh = 0;
    int high_c = 0;
    int low_c = 0;
    std::string cond = "--";   // Sunny / Cloudy / Fog / Rain / Snow / Storm
    std::string city = "SH";
};

// 通过 WinHTTP（自动继承 Windows/公司系统代理）拉取 Open-Meteo 实时+当日高低温天气
WeatherData fetch_open_meteo(const std::string& lat, const std::string& lon, const std::string& city);
