#include "http_server.h"
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>

#include <algorithm>
#include <cstring>
#include <sstream>

namespace {

std::string sanitize_field(const std::string& in, size_t max_len) {
    std::string out;
    out.reserve(std::min(in.size(), max_len));
    for (unsigned char c : in) {
        if (c == '"' || c == '\\' || c < 0x20) continue;
        out.push_back(static_cast<char>(c));
        if (out.size() >= max_len) break;
    }
    return out;
}

std::string json_get_string(const std::string& body, const std::string& key) {
    std::string pat = "\"" + key + "\"";
    size_t pos = body.find(pat);
    if (pos == std::string::npos) return "";
    pos = body.find(':', pos + pat.size());
    if (pos == std::string::npos) return "";
    pos = body.find('"', pos + 1);
    if (pos == std::string::npos) return "";
    ++pos;
    std::string val;
    while (pos < body.size()) {
        char c = body[pos++];
        if (c == '\\' && pos < body.size()) {
            char nxt = body[pos++];
            if (nxt == '"' || nxt == '\\' || nxt == '/') val.push_back(nxt);
            else if (nxt == 'n' || nxt == 'r' || nxt == 't') val.push_back(' ');
            continue;
        }
        if (c == '"') break;
        val.push_back(c);
    }
    return val;
}

std::string query_get(const std::string& target, const std::string& key) {
    size_t q = target.find('?');
    if (q == std::string::npos) return "";
    std::string qs = target.substr(q + 1);
    std::string prefix = key + "=";
    size_t pos = 0;
    while (pos < qs.size()) {
        size_t amp = qs.find('&', pos);
        std::string part = (amp == std::string::npos) ? qs.substr(pos) : qs.substr(pos, amp - pos);
        if (part.rfind(prefix, 0) == 0) {
            return part.substr(prefix.size());
        }
        if (amp == std::string::npos) break;
        pos = amp + 1;
    }
    return "";
}

AiEvent parse_event(const std::string& target, const std::string& body) {
    AiEvent ev;
    ev.app = query_get(target, "app");
    ev.state = query_get(target, "state");
    ev.title = query_get(target, "title");
    ev.sub = query_get(target, "sub");
    ev.style = query_get(target, "style");
    ev.color = query_get(target, "color");
    ev.anim = query_get(target, "anim");
    std::string q_dur = query_get(target, "dur");
    if (!q_dur.empty()) ev.dur = std::atoi(q_dur.c_str());
    std::string q_sticky = query_get(target, "sticky");
    if (q_sticky == "1" || q_sticky == "true" || q_sticky == "yes") ev.sticky = true;

    std::string j_app = json_get_string(body, "app");
    std::string j_state = json_get_string(body, "state");
    std::string j_title = json_get_string(body, "title");
    std::string j_sub = json_get_string(body, "sub");
    std::string j_style = json_get_string(body, "style");
    std::string j_color = json_get_string(body, "color");
    std::string j_anim = json_get_string(body, "anim");
    std::string j_dur = json_get_string(body, "dur");
    std::string j_hook = json_get_string(body, "hook_event_name");
    if (j_hook.empty()) j_hook = json_get_string(body, "hookEventName");
    std::string j_tool = json_get_string(body, "tool_name");
    if (j_tool.empty()) j_tool = json_get_string(body, "toolName");
    std::string j_msg  = json_get_string(body, "message");

    if (!j_app.empty())   ev.app = j_app;
    if (!j_state.empty()) ev.state = j_state;
    if (!j_title.empty()) ev.title = j_title;
    if (!j_sub.empty())   ev.sub = j_sub;
    if (!j_style.empty()) ev.style = j_style;
    if (!j_color.empty()) ev.color = j_color;
    if (!j_anim.empty())  ev.anim = j_anim;
    if (!j_dur.empty())   ev.dur = std::atoi(j_dur.c_str());
    else if (ev.dur == 0) {
        size_t dp = body.find("\"dur\"");
        if (dp != std::string::npos) {
            size_t cl = body.find(':', dp + 5);
            if (cl != std::string::npos) ev.dur = std::atoi(body.c_str() + cl + 1);
        }
    }

    /* 自动适配 Claude Code / GitHub Copilot 原生 stdin Hook JSON */
    if (ev.state.empty() && !j_hook.empty()) {
        if (j_hook == "PreToolUse" || j_hook == "preToolUse" || j_hook == "UserPromptSubmit") {
            ev.state = "working";
        } else if (j_hook == "Notification" || j_hook == "PermissionRequest") {
            ev.state = "need_ok";
        } else if (j_hook == "Stop" || j_hook == "stop" || j_hook == "agentStop" || j_hook == "sessionEnd") {
            ev.state = "done";
        }
    }
    if (ev.sub.empty() && !j_tool.empty()) {
        ev.sub = j_tool;
    }
    if (ev.sub.empty() && !j_msg.empty()) {
        ev.sub = j_msg;
    }

    if (ev.app.empty()) ev.app = "AI";
    if (ev.state.empty()) ev.state = "done";
    if (ev.style.empty()) ev.style = "card";

    ev.app = sanitize_field(ev.app, 14);
    ev.state = sanitize_field(ev.state, 10);
    ev.title = sanitize_field(ev.title, 32);
    ev.sub = sanitize_field(ev.sub, 40);
    ev.style = sanitize_field(ev.style, 8);
    ev.color = sanitize_field(ev.color, 10);
    ev.anim = sanitize_field(ev.anim, 14);
    if (ev.dur < 0) {
        ev.sticky = true;
        ev.dur = 0;
    }
    if (!ev.sticky) {
        size_t sp = body.find("\"sticky\"");
        if (sp != std::string::npos) {
            size_t cl = body.find(':', sp + 8);
            if (cl != std::string::npos) {
                while (cl + 1 < body.size() && (body[cl + 1] == ' ' || body[cl + 1] == '"')) cl++;
                if (body.compare(cl + 1, 4, "true") == 0 || body[cl + 1] == '1') {
                    ev.sticky = true;
                }
            }
        }
    }
    if (ev.dur > 120) ev.dur = 120;
    return ev;
}

DWORD WINAPI server_thread_proc(LPVOID arg) {
    auto* self = reinterpret_cast<LocalHttpServer*>(arg);
    (void)self;
    return 0;
}

} // namespace

LocalHttpServer::~LocalHttpServer() {
    stop();
}

bool LocalHttpServer::start(int port, AiEventCallback cb, PetActionCallback pet_cb) {
    stop();
    port_ = (port > 0 && port < 65535) ? port : 18080;
    cb_ = std::move(cb);
    pet_cb_ = std::move(pet_cb);

    WSADATA wsa{};
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return false;

    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET) {
        WSACleanup();
        return false;
    }

    int opt = 1;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&opt), sizeof(opt));

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(static_cast<u_short>(port_));
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK); /* 仅监听 127.0.0.1，安全且免防火墙弹窗 */

    if (bind(s, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == SOCKET_ERROR ||
        listen(s, 8) == SOCKET_ERROR) {
        closesocket(s);
        WSACleanup();
        return false;
    }

    listen_sock_ = static_cast<uintptr_t>(s);
    running_ = true;

    auto thunk = [](LPVOID p) -> DWORD {
        reinterpret_cast<LocalHttpServer*>(p)->serve_loop();
        return 0;
    };
    thread_handle_ = CreateThread(nullptr, 0, thunk, this, 0, nullptr);
    (void)server_thread_proc;
    return thread_handle_ != nullptr;
}

void LocalHttpServer::stop() {
    running_ = false;
    if (listen_sock_ != ~static_cast<uintptr_t>(0)) {
        closesocket(static_cast<SOCKET>(listen_sock_));
        listen_sock_ = ~static_cast<uintptr_t>(0);
    }
    if (thread_handle_) {
        WaitForSingleObject(static_cast<HANDLE>(thread_handle_), 1000);
        CloseHandle(static_cast<HANDLE>(thread_handle_));
        thread_handle_ = nullptr;
        WSACleanup();
    }
}

void LocalHttpServer::serve_loop() {
    while (running_) {
        SOCKET ls = static_cast<SOCKET>(listen_sock_);
        SOCKET cs = accept(ls, nullptr, nullptr);
        if (cs == INVALID_SOCKET) {
            if (!running_) break;
            Sleep(50);
            continue;
        }
        handle_client(static_cast<uintptr_t>(cs));
        closesocket(cs);
    }
}

void LocalHttpServer::handle_client(uintptr_t sock) {
    SOCKET cs = static_cast<SOCKET>(sock);
    DWORD timeout_ms = 800;
    setsockopt(cs, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&timeout_ms), sizeof(timeout_ms));

    char buf[4096];
    std::string req;
    int total = 0;
    while (total < 8192) {
        int n = recv(cs, buf, sizeof(buf), 0);
        if (n <= 0) break;
        req.append(buf, n);
        total += n;
        size_t hdr_end = req.find("\r\n\r\n");
        if (hdr_end != std::string::npos) {
            size_t cl_pos = req.find("Content-Length:");
            if (cl_pos == std::string::npos) cl_pos = req.find("content-length:");
            if (cl_pos != std::string::npos && cl_pos < hdr_end) {
                int cl = std::atoi(req.c_str() + cl_pos + 15);
                if (static_cast<int>(req.size() - (hdr_end + 4)) >= cl) break;
            } else {
                break;
            }
        }
    }

    std::string target;
    std::string body;
    size_t sp1 = req.find(' ');
    if (sp1 != std::string::npos) {
        size_t sp2 = req.find(' ', sp1 + 1);
        if (sp2 != std::string::npos) {
            target = req.substr(sp1 + 1, sp2 - sp1 - 1);
        }
    }
    size_t hdr_end = req.find("\r\n\r\n");
    if (hdr_end != std::string::npos) {
        body = req.substr(hdr_end + 4);
    }

    if (target.rfind("/ai", 0) == 0 || target.rfind("/notify", 0) == 0) {
        AiEvent ev = parse_event(target, body);
        if (cb_) cb_(ev);
        const char* resp =
            "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\n"
            "Content-Length: 11\r\nConnection: close\r\n\r\n{\"ok\":true}";
        send(cs, resp, static_cast<int>(std::strlen(resp)), 0);
    } else if (target.rfind("/vocab/", 0) == 0) {
        std::string sub = target.substr(7);
        auto q = sub.find('?');
        std::string act = (q == std::string::npos) ? sub : sub.substr(0, q);
        std::string arg = query_get(target, "n");
        std::string j = pet_cb_ ? pet_cb_("vocab_" + act, arg) : "{\"ok\":false}";
        std::ostringstream oss;
        oss << "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: "
            << j.size() << "\r\nConnection: close\r\n\r\n" << j;
        std::string resp = oss.str();
        send(cs, resp.c_str(), static_cast<int>(resp.size()), 0);
    } else if (target.rfind("/pet/packs", 0) == 0) {
        std::string j = pet_cb_ ? pet_cb_("list", "") : "{\"packs\":[]}";
        std::ostringstream oss;
        oss << "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: "
            << j.size() << "\r\nConnection: close\r\n\r\n" << j;
        std::string resp = oss.str();
        send(cs, resp.c_str(), static_cast<int>(resp.size()), 0);
    } else if (target.rfind("/pet/reload", 0) == 0 || target.rfind("/pet/switch", 0) == 0) {
        std::string arg = query_get(target, "pack");
        if (arg.empty()) arg = json_get_string(body, "pack");
        if (arg.empty()) {
            arg = query_get(target, "dir");
            if (arg.empty()) arg = json_get_string(body, "dir");
            if (!arg.empty()) arg = "dir:" + arg;
        }
        if (pet_cb_) pet_cb_("switch", arg);
        const char* resp =
            "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\n"
            "Content-Length: 27\r\nConnection: close\r\n\r\n{\"ok\":true,\"pet\":\"reloading\"}";
        send(cs, resp, static_cast<int>(std::strlen(resp)), 0);
    } else if (target.rfind("/pet/append", 0) == 0) {
        std::string arg = query_get(target, "pack");
        if (arg.empty()) arg = json_get_string(body, "pack");
        if (arg.empty()) {
            arg = query_get(target, "dir");
            if (arg.empty()) arg = json_get_string(body, "dir");
            if (!arg.empty()) arg = "dir:" + arg;
        }
        if (pet_cb_) pet_cb_("append", arg);
        const char* resp =
            "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\n"
            "Content-Length: 27\r\nConnection: close\r\n\r\n{\"ok\":true,\"pet\":\"appending\"}";
        send(cs, resp, static_cast<int>(std::strlen(resp)), 0);
    } else if (target.rfind("/pet/reset", 0) == 0) {
        if (pet_cb_) pet_cb_("reset", "");
        const char* resp =
            "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\n"
            "Content-Length: 23\r\nConnection: close\r\n\r\n{\"ok\":true,\"pet\":\"reset\"}";
        send(cs, resp, static_cast<int>(std::strlen(resp)), 0);
    } else {
        const char* resp =
            "HTTP/1.1 200 OK\r\nContent-Type: text/plain\r\n"
            "Content-Length: 23\r\nConnection: close\r\n\r\nAIBOX Agent Webhook OK\n";
        send(cs, resp, static_cast<int>(std::strlen(resp)), 0);
    }
}
