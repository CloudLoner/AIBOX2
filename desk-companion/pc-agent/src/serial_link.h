#pragma once
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <functional>
#include <string>
#include <vector>

struct PortCandidate {
    std::string com_name;   // e.g. "COM3"
    bool is_espressif = false;
};

class SerialLink {
public:
    SerialLink() = default;
    ~SerialLink();

    SerialLink(const SerialLink&) = delete;
    SerialLink& operator=(const SerialLink&) = delete;

    // 枚举系统当前可用 COM 口，Espressif (VID_303A) 排在最前
    static std::vector<PortCandidate> enumerate_ports();

    // 打开指定端口或自动探测（port_cfg == "auto"）
    bool connect(const std::string& port_cfg, DWORD baud);
    void disconnect();
    bool is_connected() const { return handle_ != INVALID_HANDLE_VALUE; }
    std::string connected_port() const { return current_port_; }

    // 发送一条协议帧（自动加 "@AIBOX:" 前缀和 "\n"）
    bool send_frame(const std::string& json_payload);

    // 阻塞读取（最多 timeout_ms），遇到完整 @AIBOX: 帧时回调 json 内容
    // 返回 false 表示串口发生错误/已断开
    bool poll_read(const std::function<void(const std::string&)>& on_frame);

private:
    bool open_port(const std::string& com_name, DWORD baud);
    bool handshake_ping(DWORD wait_ms);

    HANDLE handle_ = INVALID_HANDLE_VALUE;
    std::string current_port_;
    std::string last_good_;
    std::string rx_buf_;
};
