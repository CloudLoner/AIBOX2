#pragma once
#include <functional>
#include <string>

struct AiEvent {
    std::string state; /* working | need_ok | done | error | idle */
    std::string app;   /* Copilot | Claude | Cursor | Build | AI */
    std::string title;
    std::string sub;
    std::string style; /* card | flash | anim */
    std::string color; /* blue | green | orange | red | purple | pink */
    std::string anim;  /* happy | ai | offwork | hot | dizzy | coding | idle | notify_1..8 */
    int         dur = 0;
    bool        sticky = false; /* true = 必须手动按键取消 */
};

using AiEventCallback = std::function<void(const AiEvent&)>;
using PetActionCallback = std::function<std::string(const std::string& action, const std::string& arg)>;

class LocalHttpServer {
public:
    LocalHttpServer() = default;
    ~LocalHttpServer();

    bool start(int port, AiEventCallback cb, PetActionCallback pet_cb = nullptr);
    void stop();

private:
    void serve_loop();
    void handle_client(uintptr_t sock);

    int port_ = 18080;
    AiEventCallback cb_;
    PetActionCallback pet_cb_;
    uintptr_t listen_sock_ = ~static_cast<uintptr_t>(0);
    bool running_ = false;
    void* thread_handle_ = nullptr;
};
