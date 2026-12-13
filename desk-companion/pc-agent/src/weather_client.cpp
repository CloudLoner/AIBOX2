#include "weather_client.h"
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winhttp.h>
#include <cmath>
#include <cstdlib>

static std::string wmo_to_cond(int code) {
    if (code == 0) return "Sunny";
    if (code <= 3) return "Cloudy";
    if (code == 45 || code == 48) return "Fog";
    if ((code >= 51 && code <= 67) || (code >= 80 && code <= 82)) return "Rain";
    if ((code >= 71 && code <= 77) || (code >= 85 && code <= 86)) return "Snow";
    if (code >= 95) return "Storm";
    return "Cloudy";
}

static bool extract_number_after(const std::string& body, const std::string& section,
                                 const std::string& key, double& out) {
    size_t sec_pos = body.find("\"" + section + "\"");
    if (sec_pos == std::string::npos) sec_pos = 0;
    size_t kpos = body.find("\"" + key + "\"", sec_pos);
    if (kpos == std::string::npos) return false;
    size_t colon = body.find(':', kpos);
    if (colon == std::string::npos) return false;
    const char* p = body.c_str() + colon + 1;
    while (*p == ' ' || *p == '\t' || *p == '[') ++p;
    char* end = nullptr;
    double val = std::strtod(p, &end);
    if (end == p) return false;
    out = val;
    return true;
}

WeatherData fetch_open_meteo(const std::string& lat, const std::string& lon, const std::string& city) {
    WeatherData wd;
    wd.city = city;

    HINTERNET hSession = WinHttpOpen(
        L"AIBOX-Agent/2.1",
        WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
        WINHTTP_NO_PROXY_NAME,
        WINHTTP_NO_PROXY_BYPASS,
        0);
    if (!hSession) return wd;

    WinHttpSetTimeouts(hSession, 4000, 4000, 4000, 4000);

    HINTERNET hConnect = WinHttpConnect(hSession, L"api.open-meteo.com", INTERNET_DEFAULT_HTTPS_PORT, 0);
    if (!hConnect) {
        WinHttpCloseHandle(hSession);
        return wd;
    }

    std::string path_a =
        "/v1/forecast?latitude=" + lat + "&longitude=" + lon +
        "&current=temperature_2m,apparent_temperature,relative_humidity_2m,wind_speed_10m,weather_code"
        "&daily=temperature_2m_max,temperature_2m_min&forecast_days=1&timezone=auto";
    std::wstring path_w(path_a.begin(), path_a.end());

    HINTERNET hRequest = WinHttpOpenRequest(
        hConnect, L"GET", path_w.c_str(), nullptr,
        WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
    if (!hRequest) {
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        return wd;
    }

    std::string body;
    if (WinHttpSendRequest(hRequest, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
        WinHttpReceiveResponse(hRequest, nullptr)) {
        DWORD avail = 0;
        while (WinHttpQueryDataAvailable(hRequest, &avail) && avail > 0) {
            size_t old_sz = body.size();
            body.resize(old_sz + avail);
            DWORD read_bytes = 0;
            if (WinHttpReadData(hRequest, body.data() + old_sz, avail, &read_bytes)) {
                body.resize(old_sz + read_bytes);
            } else {
                body.resize(old_sz);
                break;
            }
            if (body.size() > 16384) break;
        }
    }

    WinHttpCloseHandle(hRequest);
    WinHttpCloseHandle(hConnect);
    WinHttpCloseHandle(hSession);

    double temp_d = 0, feels_d = 0, humid_d = 0, wind_d = 0, code_d = 0, hi_d = 0, lo_d = 0;
    if (extract_number_after(body, "current", "temperature_2m", temp_d) &&
        extract_number_after(body, "current", "weather_code", code_d)) {
        wd.valid = true;
        wd.temp_c = static_cast<int>(std::lround(temp_d));
        wd.cond = wmo_to_cond(static_cast<int>(code_d));
        wd.feels_c = extract_number_after(body, "current", "apparent_temperature", feels_d)
                         ? static_cast<int>(std::lround(feels_d)) : wd.temp_c;
        wd.humid_pct = extract_number_after(body, "current", "relative_humidity_2m", humid_d)
                           ? static_cast<int>(std::lround(humid_d)) : 0;
        wd.wind_kmh = extract_number_after(body, "current", "wind_speed_10m", wind_d)
                          ? static_cast<int>(std::lround(wind_d)) : 0;
        wd.high_c = extract_number_after(body, "daily", "temperature_2m_max", hi_d)
                        ? static_cast<int>(std::lround(hi_d)) : wd.temp_c;
        wd.low_c = extract_number_after(body, "daily", "temperature_2m_min", lo_d)
                       ? static_cast<int>(std::lround(lo_d)) : wd.temp_c;
    }
    return wd;
}
