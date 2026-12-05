#pragma once
#include <cstddef>
#include <string>
#include <utility>

namespace tg::upload {
enum class RetryState { Ready, ConfirmBot, Error };
struct RetryPlan {
    RetryState state = RetryState::Error;
    std::string message;
    std::string chat;
    std::string savedBotId;
    std::string currentBotId;
    std::size_t stage = 0;
};
namespace retryPolicy {
inline std::string tokenBotId(std::string token) {
    auto first = token.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return {};
    token = token.substr(first, token.find_last_not_of(" \t\r\n") - first + 1);
    if (token.starts_with("bot")) token.erase(0, 3);
    auto colon = token.find(':');
    if (colon == std::string::npos || colon == 0 || colon + 1 == token.size()) return {};
    auto id = token.substr(0, colon);
    if (id.find_first_not_of("0123456789") != std::string::npos) return {};
    if (token.substr(colon + 1).find_first_not_of(
        "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-") != std::string::npos)
        return {};
    return id;
}
inline RetryPlan error(std::string message) {
    RetryPlan p;
    p.message = std::move(message);
    return p;
}
inline RetryPlan inspect(std::string chat, std::string savedBot,
                         std::string const& token, std::size_t stage) {
    RetryPlan p;
    p.chat = std::move(chat);
    p.savedBotId = std::move(savedBot);
    p.currentBotId = tokenBotId(token);
    p.stage = stage;
    if (p.chat.empty()) {
        p.message = "This post has no saved channel. Nothing was sent; current channel was NOT substituted.";
    } else if (p.currentBotId.empty()) {
        p.message = "Current saved token is empty or malformed. Open Telegram settings, restore it and press Apply.";
    } else if (p.savedBotId.empty()) {
        p.state = RetryState::ConfirmBot;
        p.message = "This post has no saved bot ID. Restoring settings cannot repair that old record.";
    } else if (p.savedBotId != p.currentBotId) {
        p.state = RetryState::ConfirmBot;
        p.message = "The saved bot ID differs from the current bot ID.";
    } else {
        p.state = RetryState::Ready;
        p.message = "Saved and current bot IDs match. This does not verify Telegram permissions.";
    }
    return p;
}
inline bool matchesConsent(RetryPlan const& approved, RetryPlan const& now) {
    return now.state != RetryState::Error && approved.state == now.state &&
        approved.chat == now.chat && approved.savedBotId == now.savedBotId &&
        approved.currentBotId == now.currentBotId && approved.stage == now.stage;
}
}
}
