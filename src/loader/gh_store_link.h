// A product handoff carries only the Steam app ID. The browser owns checkout.
#pragma once
#include <atomic>
#include <cstdint>
#include <memory>
#include <string>

namespace ghstorelink {
enum class Status { Idle, Opening, Opened, Unavailable };
enum class Ownership { Idle, Checking, WaitingForSteam, Owned, NotFound, SignInRequired, Unavailable, AccountChanged };

inline std::string ProductUrl(uint32_t app) {
    return app ? "https://store.steampowered.com/app/" + std::to_string(app) + "/" : std::string{};
}

class BrowserRequest {
public:
    using ResultState = std::shared_ptr<std::atomic<Status>>;

    Status Result() const { return state ? state->load() : Status::Idle; }

    template<class Launch>
    void Open(uint32_t app, Launch launch) {
        if (Result() == Status::Opening) return;
        const auto url = ProductUrl(app);
        state = std::make_shared<std::atomic<Status>>(url.empty() ? Status::Unavailable : Status::Opening);
        if (!url.empty()) launch(url, state);
    }
private:
    ResultState state;
};
}
