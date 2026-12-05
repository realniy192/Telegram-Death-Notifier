#pragma once
#include "Screenshot.hpp"
#include "RetryPolicy.hpp"
#include <filesystem>
#include <vector>

namespace tg::upload {
ShotDestination destination(); // Main thread: pin channel and bot identity.
void enqueuePhoto(std::vector<uint8_t> bytes, std::vector<ShotText> captions, bool noCaption);
void expectCaption(uint64_t ticket);
void forgetTicket(uint64_t ticket);
void resolve(uint64_t ticket, ShotText text);
void sendText(std::string text);
void notifyError(std::string message);

struct FailedPost {
    std::string id, chat, text, reason;
    std::filesystem::path photo;
    bool busy = false;
};
std::vector<FailedPost> failedPosts();
// Inspection never writes, sends or changes the recipient.
RetryPlan prepareRetry(std::string const& id);
// Empty string means accepted by the queue, not delivered by Telegram.
std::string retryFailed(std::string const& id, RetryPlan const& approved);
bool deleteFailed(std::string const& id);
}
