#include "serial_link.h"
#include <setupapi.h>
#include <devguid.h>
#include <algorithm>
#include <cctype>
#include <cstring>

static constexpr const char* kFramePrefix = "@AIBOX:";
static constexpr size_t kFramePrefixLen = 7;

SerialLink::~SerialLink() {
    disconnect();
}

static std::string to_upper(std::string s) {
    for (char& c : s) {
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    return s;
}

std::vector<PortCandidate> SerialLink::enumerate_ports() {
    std::vector<PortCandidate> list;

    HDEVINFO dev_info = SetupDiGetClassDevsA(
        &GUID_DEVCLASS_PORTS, nullptr, nullptr, DIGCF_PRESENT);
    if (dev_info == INVALID_HANDLE_VALUE) {
        return list;
    }

    SP_DEVINFO_DATA dev_data{};
    dev_data.cbSize = sizeof(dev_data);

    for (DWORD idx = 0; SetupDiEnumDeviceInfo(dev_info, idx, &dev_data); ++idx) {
        char friendly[256] = {0};
        if (!SetupDiGetDeviceRegistryPropertyA(
                dev_info, &dev_data, SPDRP_FRIENDLYNAME, nullptr,
                reinterpret_cast<PBYTE>(friendly), sizeof(friendly) - 1, nullptr)) {
            continue;
        }

        std::string name_str(friendly);
        auto lpos = name_str.rfind("(COM");
        if (lpos == std::string::npos) continue;
        auto rpos = name_str.find(')', lpos);
        if (rpos == std::string::npos) continue;
        std::string com = name_str.substr(lpos + 1, rpos - lpos - 1);

        char hwid[512] = {0};
        bool is_esp = false;
        if (SetupDiGetDeviceRegistryPropertyA(
                dev_info, &dev_data, SPDRP_HARDWAREID, nullptr,
                reinterpret_cast<PBYTE>(hwid), sizeof(hwid) - 1, nullptr)) {
            std::string hwid_upper = to_upper(hwid);
            if (hwid_upper.find("VID_303A") != std::string::npos) {
                is_esp = true;
            }
        }

        list.push_back({com, is_esp});
    }

    SetupDiDestroyDeviceInfoList(dev_info);

    std::stable_sort(list.begin(), list.end(),
        [](const PortCandidate& a, const PortCandidate& b) {
            return a.is_espressif > b.is_espressif;
        });
    return list;
}

bool SerialLink::open_port(const std::string& com_name, DWORD baud) {
    disconnect();

    std::string dev_path = "\\\\.\\" + com_name;
    HANDLE h = CreateFileA(
        dev_path.c_str(),
        GENERIC_READ | GENERIC_WRITE,
        0,
        nullptr,
        OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL,
        nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        return false;
    }

    DCB dcb{};
    dcb.DCBlength = sizeof(dcb);
    if (!GetCommState(h, &dcb)) {
        CloseHandle(h);
        return false;
    }
    dcb.BaudRate = baud;
    dcb.ByteSize = 8;
    dcb.Parity = NOPARITY;
    dcb.StopBits = ONESTOPBIT;
    // 防止打开串口时误触发 ESP32 复位
    dcb.fDtrControl = DTR_CONTROL_DISABLE;
    dcb.fRtsControl = RTS_CONTROL_DISABLE;
    if (!SetCommState(h, &dcb)) {
        CloseHandle(h);
        return false;
    }

    COMMTIMEOUTS timeouts{};
    timeouts.ReadIntervalTimeout = 50;
    timeouts.ReadTotalTimeoutMultiplier = 0;
    timeouts.ReadTotalTimeoutConstant = 200;
    timeouts.WriteTotalTimeoutMultiplier = 0;
    timeouts.WriteTotalTimeoutConstant = 500;
    SetCommTimeouts(h, &timeouts);

    PurgeComm(h, PURGE_RXCLEAR | PURGE_TXCLEAR);

    handle_ = h;
    current_port_ = com_name;
    rx_buf_.clear();
    return true;
}

bool SerialLink::handshake_ping(DWORD wait_ms) {
    if (!send_frame("{\"t\":\"ping\"}")) {
        return false;
    }
    bool got_pong = false;
    DWORD start = GetTickCount();
    while (GetTickCount() - start < wait_ms) {
        bool ok = poll_read([&](const std::string& json) {
            if (json.find("\"t\":\"pong\"") != std::string::npos) {
                got_pong = true;
            }
        });
        if (!ok) return false;
        if (got_pong) return true;
    }
    return false;
}

bool SerialLink::connect(const std::string& port_cfg, DWORD baud) {
    if (to_upper(port_cfg) != "AUTO" && !port_cfg.empty()) {
        return open_port(port_cfg, baud);
    }

    auto ports = enumerate_ports();
    /* 优先尝试上次连通的串口，掉线后重连通常只需一次握手 */
    if (!last_good_.empty()) {
        std::stable_partition(ports.begin(), ports.end(),
                              [&](const PortCandidate& p) { return p.com_name == last_good_; });
    }
    for (const auto& p : ports) {
        if (!open_port(p.com_name, baud)) {
            continue;
        }
        if (handshake_ping(700)) {
            last_good_ = p.com_name;
            return true;
        }
        disconnect();
    }
    return false;
}

void SerialLink::disconnect() {
    if (handle_ != INVALID_HANDLE_VALUE) {
        CloseHandle(handle_);
        handle_ = INVALID_HANDLE_VALUE;
    }
    current_port_.clear();
    rx_buf_.clear();
}

bool SerialLink::send_frame(const std::string& json_payload) {
    if (handle_ == INVALID_HANDLE_VALUE) return false;
    std::string line = std::string(kFramePrefix) + json_payload + "\n";
    DWORD written = 0;
    if (!WriteFile(handle_, line.data(), static_cast<DWORD>(line.size()), &written, nullptr)) {
        disconnect();
        return false;
    }
    return written == line.size();
}

bool SerialLink::poll_read(const std::function<void(const std::string&)>& on_frame) {
    if (handle_ == INVALID_HANDLE_VALUE) return false;

    char tmp[512];
    DWORD bytes_read = 0;
    if (!ReadFile(handle_, tmp, sizeof(tmp), &bytes_read, nullptr)) {
        disconnect();
        return false;
    }
    if (bytes_read == 0) {
        return true; // 正常超时，继续等待
    }

    rx_buf_.append(tmp, bytes_read);
    if (rx_buf_.size() > 8192) {
        rx_buf_.erase(0, rx_buf_.size() - 4096);
    }

    size_t nl = 0;
    while ((nl = rx_buf_.find('\n')) != std::string::npos) {
        std::string line = rx_buf_.substr(0, nl);
        rx_buf_.erase(0, nl + 1);

        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        auto pos = line.find(kFramePrefix);
        if (pos != std::string::npos && on_frame) {
            on_frame(line.substr(pos + kFramePrefixLen));
        }
    }
    return true;
}
