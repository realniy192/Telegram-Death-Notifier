#include "Upload.hpp"
#include "UploadPolicy.hpp"
#include "FeatureFlags.hpp"
#include "SecureTokenSetting.hpp"
#include "StorageIO.hpp"
#include <Geode/ui/Notification.hpp>
#include <Geode/utils/async.hpp>
#include <Geode/utils/web.hpp>
#include <matjson/stl_serialize.hpp>
#include <algorithm>
#include <chrono>
#include <deque>
#include <map>
#include <memory>
#include <optional>
#include <set>

using namespace geode::prelude;

namespace {
using Clock = std::chrono::steady_clock;
constexpr size_t kMaxJobs = 12;
constexpr size_t kMaxBytes = 24 * 1024 * 1024;
constexpr size_t kMaxDiskBytes = 512 * 1024 * 1024;
constexpr size_t kMaxDiskPosts = 1000;

struct Job {
    std::string id, chat, botId, caption, followUp, reason;
    std::shared_ptr<std::vector<uint8_t> const> png;
    bool hasPhoto = false;
    bool stored = false;
    bool manual = false;
    size_t stage = 0;
    int retries = 0;
    uint64_t epoch = 0;
};

std::deque<std::shared_ptr<Job>> jobs;
std::map<std::string, std::shared_ptr<Job>> memoryFailures;
std::set<std::string> busyIds;
bool active = false;
bool timerArmed = false;
Clock::time_point nextSend{};

std::filesystem::path root() {
    return Mod::get()->getSaveDir() / "failed-posts-v2";
}
bool validId(std::string const& id) {
    return !id.empty() && id.find_first_not_of("0123456789-") == std::string::npos;
}
std::filesystem::path folder(std::string const& id) { return root() / id; }
std::string makeId() {
    static uint64_t sequence = 0;
    return fmt::format("{}-{}",
        std::chrono::system_clock::now().time_since_epoch().count(), ++sequence);
}
std::string botId(std::string token) {
    return tg::upload::retryPolicy::tokenBotId(std::move(token));
}

size_t queuedBytes() {
    std::set<void const*> seen;
    size_t n = 0;
    for (auto const& j : jobs)
        if (j->png && seen.insert(j->png.get()).second) n += j->png->size();
    return n;
}

struct Stage { bool photo = false; std::string text; };

std::vector<Stage> stages(Job const& j) {
    std::vector<Stage> out;
    if (j.hasPhoto) out.push_back({true, j.caption.size() <= 1024 ? j.caption : ""});
    if (!j.hasPhoto || j.caption.size() > 1024)
        for (auto& t : tg::upload::policy::splitText(j.caption))
            out.push_back({false, std::move(t)});
    for (auto& t : tg::upload::policy::splitText(j.followUp))
        out.push_back({false, std::move(t)});
    return out;
}

matjson::Value metadata(Job const& j) {
    return matjson::makeObject({
        {"version", 2}, {"chat", j.chat}, {"botId", j.botId},
        {"caption", j.caption}, {"followUp", j.followUp},
        {"reason", j.reason}, {"hasPhoto", j.hasPhoto},
        {"stage", static_cast<int64_t>(j.stage)}
    });
}

std::pair<size_t, size_t> diskUsage() {
    size_t bytes = 0, posts = 0;
    std::error_code ec;
    for (auto const& e : std::filesystem::recursive_directory_iterator(root(), ec)) {
        if (e.is_regular_file(ec)) {
            auto n = e.file_size(ec);
            if (!ec) bytes += n;
            if (e.path().filename() == "post.json") ++posts;
        }
        if (ec) break;
    }
    return {bytes, posts};
}

bool persist(Job& j) {
    std::error_code ec;
    if (!j.stored) {
        auto [bytes, count] = diskUsage();
        if (count >= kMaxDiskPosts ||
            bytes + (j.png ? j.png->size() : 0) + j.caption.size() + j.followUp.size() > kMaxDiskBytes)
            return false;
    }
    auto dir = folder(j.id);
    std::filesystem::create_directories(dir, ec);
    if (ec) return false;
    if (j.hasPhoto && !std::filesystem::exists(dir / "shot.png", ec)) {
        if (!j.png) return false;
        auto tmp = dir / "shot.tmp";
        if (!file::writeBinary(tmp, *j.png)) return false;
        std::filesystem::rename(tmp, dir / "shot.png", ec);
        if (ec) return false;
    }
    if (!tg::storage::writeAtomic(
        dir / "post.json", metadata(j).dump(matjson::NO_INDENTATION))) return false;
    j.stored = true;
    return true;
}

std::shared_ptr<Job> readJob(std::string const& id) {
    if (!validId(id)) return nullptr;
    auto json = tg::storage::readJson(folder(id) / "post.json");
    if (!json) return nullptr;
    auto const& v = json.unwrap();
    if (!v.contains("version") || v["version"].asInt().unwrapOr(0) != 2) return nullptr;
    auto j = std::make_shared<Job>();
    j->id = id;
    j->stored = true;
    auto str = [&](char const* key) {
        return v.contains(key) ? v[key].asString().unwrapOrDefault() : std::string{};
    };
    j->chat = str("chat");
    j->botId = str("botId");
    j->caption = str("caption");
    j->followUp = str("followUp");
    j->reason = str("reason");
    j->hasPhoto = v["hasPhoto"].asBool().unwrapOr(false);
    auto stage = v["stage"].asInt().unwrapOr(0);
    if (stage < 0 || static_cast<size_t>(stage) > stages(*j).size()) return nullptr;
    j->stage = static_cast<size_t>(stage);
    if (j->reason.empty())
        j->reason = "Interrupted or not acknowledged. May already exist in Telegram.";
    return j;
}

void eraseStorage(Job const& j) {
    if (!j.stored) return;
    std::error_code ec;
    std::filesystem::remove_all(folder(j.id), ec);
    if (ec) tg::upload::notifyError(
        "Post sent, but local copy could not be removed. Do not resend it.");
}

void fail(std::shared_ptr<Job> const& j, std::string reason) {
    j->reason = std::move(reason);
    bool wanted = j->stored || tg::featureEnabled("save-failed");
    bool saved = wanted && persist(*j);
    if (saved) {
        j->png.reset();
        memoryFailures.erase(j->id);
    } else if (wanted) {
        size_t held = 0;
        for (auto const& [id, x] : memoryFailures)
            if (x->png && id != j->id) held += x->png->size();
        if (memoryFailures.size() < 12 &&
            held + (j->png ? j->png->size() : 0) <= kMaxBytes) {
            j->reason += " [NOT saved to disk: keep game open]";
            memoryFailures[j->id] = j;
        }
        tg::upload::notifyError(
            "Cannot save failed post: disk full, storage limit or write error.");
    }
    busyIds.erase(j->id);
    tg::upload::notifyError(saved
        ? "Post retained in Telegram > Failed posts"
        : "Post failed: " + j->reason);
}

void pump();

class Timer : public CCObject {
public:
    static Timer* get() { static auto p = new Timer(); return p; }
    void fire(float) {
        geode::queueInMainThread([] { timerArmed = false; pump(); });
    }
};

void schedule(Clock::duration wait) {
    if (timerArmed) return;
    timerArmed = true;
    float seconds = std::max(.05f, std::chrono::duration<float>(wait).count());
    CCDirector::get()->getScheduler()->scheduleSelector(
        schedule_selector(Timer::fire), Timer::get(), 0.f, 0, seconds, false);
}
void finish() {
    active = false;
    geode::queueInMainThread([] { pump(); });
}
std::string reasonFor(int code) {
    if (code <= 0) return "Connection lost or timeout; delivery is uncertain";
    if (code == 401 || code == 404) return "Invalid bot token";
    if (code == 403) return "Bot has no permission to post";
    if (code == 429) return "Telegram rate limit";
    if (code == 400) return "Telegram rejected the recipient or message";
    return fmt::format("Telegram error {}", code);
}
void onFailure(std::shared_ptr<Job> const& j, int code,
               int64_t wait, std::string reason) {
    if (tg::masterEnabled() &&
        tg::upload::policy::shouldRetry(code, j->retries, tg::featureEnabled("retry-failed"))) {
        ++j->retries;
        nextSend = std::max(nextSend,
            Clock::now() + std::chrono::seconds(std::max<int64_t>(1, wait)));
        jobs.push_front(j);
        tg::upload::notifyError("Post failed; one automatic retry is scheduled");
    } else {
        fail(j, std::move(reason));
    }
    finish();
}

void pump() {
    if (active || jobs.empty()) return;
    if (Clock::now() < nextSend) { schedule(nextSend - Clock::now()); return; }
    auto j = jobs.front();
    jobs.pop_front();
    if (!tg::masterEnabled() || (!j->manual && j->epoch != tg::settingsEpoch())) {
        fail(j, "Cancelled: mod disabled or settings changed");
        geode::queueInMainThread([] { pump(); });
        return;
    }
    auto all = stages(*j);
    if (j->stage >= all.size()) {
        eraseStorage(*j);
        memoryFailures.erase(j->id);
        busyIds.erase(j->id);
        geode::queueInMainThread([] { pump(); });
        return;
    }
    auto token = std::string(utils::string::trim(tg::botToken()));
    if (token.starts_with("bot")) token.erase(0, 3);
    auto binding = tg::upload::retryPolicy::inspect(j->chat, j->botId, token, j->stage);
    if (binding.state != tg::upload::RetryState::Ready) {
        fail(j, binding.message);
        geode::queueInMainThread([] { pump(); });
        return;
    }
    active = true;
    nextSend = Clock::now() + std::chrono::milliseconds(3100);
    try {
        auto stage = all[j->stage];
        web::MultipartForm form;
        form.param("chat_id", j->chat);
        if (stage.photo) {
            if (!j->png) {
                auto bytes = file::readBinary(folder(j->id) / "shot.png");
                if (!bytes) {
                    fail(j, "Saved PNG cannot be read");
                    finish();
                    return;
                }
                j->png = std::make_shared<std::vector<uint8_t> const>(std::move(bytes).unwrap());
            }
            if (!stage.text.empty()) form.param("caption", stage.text);
            form.file("photo", *j->png, "shot.png", "image/png");
        } else {
            form.param("text", stage.text);
        }
        auto req = web::WebRequest();
        req.bodyMultipart(form);
        req.timeout(std::chrono::seconds(std::clamp<int64_t>(
            Mod::get()->getSettingValue<int64_t>("upload-timeout"), 5, 120)));
        async::spawn(req.post(fmt::format(
            "https://api.telegram.org/bot{}/{}",
            token, stage.photo ? "sendPhoto" : "sendMessage")),
            [j](web::WebResponse res) {
                try {
                    auto json = res.json();
                    bool ok = res.ok() && json &&
                        json.unwrap()["ok"].asBool().unwrapOr(false);
                    if (ok) {
                        ++j->stage;
                        j->retries = 0;
                        if (j->stored && !persist(*j)) {
                            fail(j, "Delivery acknowledged but checkpoint was not saved. Check channel before retrying.");
                            finish();
                            return;
                        }
                        if (j->stage >= stages(*j).size()) {
                            eraseStorage(*j);
                            memoryFailures.erase(j->id);
                            busyIds.erase(j->id);
                        } else {
                            if (j->stored) j->png.reset();
                            jobs.push_front(j);
                        }
                        finish();
                        return;
                    }
                    int code = res.code();
                    int64_t delay = 3;
                    if (json) {
                        auto const& v = json.unwrap();
                        if (v.contains("error_code"))
                            code = (int)v["error_code"].asInt().unwrapOr(code);
                        if (v.contains("parameters") && v["parameters"].contains("retry_after"))
                            delay = std::max<int64_t>(1,
                                v["parameters"]["retry_after"].asInt().unwrapOr(3));
                    }
                    if (delay > 86400) {
                        fail(j, "Telegram asks to wait more than a day. Retry manually later.");
                        finish();
                        return;
                    }
                    onFailure(j, code, delay, reasonFor(code));
                } catch (std::exception const&) {
                    onFailure(j, 0, 3, "Response could not be read; delivery is uncertain");
                }
            });
    } catch (std::exception const&) {
        onFailure(j, 0, 3, "Upload could not be started");
    }
}

void enqueue(std::shared_ptr<Job> j) {
    if (!tg::masterEnabled()) { fail(j, "Mod disabled before enqueue"); return; }
    if (tg::featureEnabled("save-failed") && !j->stored && !persist(*j)) {
        fail(j, "Cannot persist new post: storage limit or write error");
        return;
    }
    if (jobs.size() >= kMaxJobs ||
        queuedBytes() + (j->png ? j->png->size() : 0) > kMaxBytes) {
        fail(j, "Upload queue full; use Failed posts to retry");
        return;
    }
    busyIds.insert(j->id);
    jobs.push_back(std::move(j));
    pump();
}

void submit(std::shared_ptr<std::vector<uint8_t> const> png, tg::ShotText text) {
    auto j = std::make_shared<Job>();
    j->id = makeId();
    j->png = std::move(png);
    j->hasPhoto = bool(j->png);
    j->chat = text.destination.chat;
    j->botId = text.destination.botId;
    j->epoch = text.destination.epoch;
    j->caption = std::move(text.caption);
    j->followUp = std::move(text.followUp);
    enqueue(std::move(j));
}

struct Deferred {
    std::shared_ptr<std::vector<uint8_t> const> png;
    tg::ShotText base;
    std::optional<tg::ShotText> resolved;
};
std::map<uint64_t, Deferred> deferred;

void resolveReady(uint64_t id) {
    auto it = deferred.find(id);
    if (it == deferred.end() || !it->second.png || !it->second.resolved) return;
    auto text = std::move(*it->second.resolved);
    text.destination = it->second.base.destination;
    auto png = std::move(it->second.png);
    deferred.erase(it);
    submit(std::move(png), std::move(text));
}
}

tg::ShotDestination tg::upload::destination() {
    return {
        std::string(utils::string::trim(Mod::get()->getSettingValue<std::string>("chat-id"))),
        botId(tg::botToken()), settingsEpoch()
    };
}
void tg::upload::notifyError(std::string message) {
    geode::queueInMainThread([message = std::move(message)] {
        static std::string last;
        static Clock::time_point time{};
        if (message == last && Clock::now() - time < std::chrono::seconds(5)) return;
        last = message;
        time = Clock::now();
        Notification::create(message, NotificationIcon::Error)->show();
    });
}
void tg::upload::expectCaption(uint64_t ticket) { deferred.try_emplace(ticket); }
void tg::upload::forgetTicket(uint64_t ticket) {
    geode::queueInMainThread([ticket] { deferred.erase(ticket); });
}
void tg::upload::enqueuePhoto(
    std::vector<uint8_t> bytes, std::vector<ShotText> captions, bool noCaption
) {
    auto png = std::make_shared<std::vector<uint8_t> const>(std::move(bytes));
    geode::queueInMainThread([png, captions = std::move(captions), noCaption]() mutable {
        for (auto& text : captions) {
            if (noCaption) {
                if (text.ticket) deferred.erase(text.ticket);
                text.ticket = 0;
                text.caption.clear();
                text.followUp.clear();
            }
            if (!text.ticket) { submit(png, std::move(text)); continue; }
            auto it = deferred.find(text.ticket);
            if (it == deferred.end()) {
                notifyError("Rating caption no longer exists; photo not sent");
                continue;
            }
            size_t parkedBytes = 0;
            for (auto const& [id, d] : deferred)
                if (d.png) parkedBytes += d.png->size();
            if (parkedBytes + png->size() > kMaxBytes) {
                auto job = std::make_shared<Job>();
                job->id = makeId();
                job->hasPhoto = true;
                job->png = png;
                job->chat = text.destination.chat;
                job->botId = text.destination.botId;
                job->epoch = text.destination.epoch;
                job->caption = text.caption;
                job->followUp = text.followUp;
                deferred.erase(it);
                fail(job, "Too many ratings are waiting; retained without ratings");
                continue;
            }
            it->second.png = png;
            it->second.base = text;
            resolveReady(text.ticket);
        }
    });
}
void tg::upload::resolve(uint64_t ticket, ShotText text) {
    geode::queueInMainThread([ticket, text = std::move(text)]() mutable {
        auto it = deferred.find(ticket);
        if (it == deferred.end()) return;
        it->second.resolved = std::move(text);
        resolveReady(ticket);
    });
}
void tg::upload::sendText(std::string text) {
    if (text.empty() || !masterEnabled()) return;
    ShotText t;
    t.caption = std::move(text);
    t.destination = destination();
    submit(nullptr, std::move(t));
}
std::vector<tg::upload::FailedPost> tg::upload::failedPosts() {
    std::map<std::string, std::shared_ptr<Job>> found = memoryFailures;
    std::error_code ec;
    for (auto const& e : std::filesystem::directory_iterator(root(), ec)) {
        if (!e.is_directory(ec)) continue;
        auto id = e.path().filename().string();
        if (!found.contains(id))
            if (auto j = readJob(id)) found[id] = std::move(j);
    }
    std::vector<FailedPost> out;
    for (auto const& [id, j] : found) {
        std::string reason = j->stage >= stages(*j).size()
            ? "Already acknowledged; delete this local copy" : j->reason;
        out.push_back({
            id, j->chat,
            j->caption + (j->followUp.empty() ? "" : "\n\n" + j->followUp),
            reason,
            j->hasPhoto ? folder(id) / "shot.png" : std::filesystem::path{},
            busyIds.contains(id)
        });
    }
    return out;
}
tg::upload::RetryPlan tg::upload::prepareRetry(std::string const& id) {
    if (!masterEnabled()) return retryPolicy::error("Enable the mod and press Apply first.");
    if (busyIds.contains(id)) return retryPolicy::error("This post is already queued or sending.");
    auto j = memoryFailures.contains(id) ? memoryFailures.at(id) : readJob(id);
    if (!j) return retryPolicy::error("The saved record cannot be read. No post was deleted.");
    if (j->stage >= stages(*j).size())
        return retryPolicy::error("Telegram already acknowledged all stages. Do not resend this copy.");
    if (jobs.size() >= kMaxJobs || queuedBytes() + (j->png ? j->png->size() : 0) > kMaxBytes)
        return retryPolicy::error("Upload queue is full. Wait for pending posts, then retry.");
    if (j->stage == 0 && j->hasPhoto && (!j->png || j->png->empty())) {
        std::error_code ec;
        auto size = std::filesystem::file_size(folder(id) / "shot.png", ec);
        if (ec || size == 0)
            return retryPolicy::error("The saved PNG is missing or inaccessible. The record was not deleted.");
    }
    return retryPolicy::inspect(j->chat, j->botId, tg::botToken(), j->stage);
}
std::string tg::upload::retryFailed(std::string const& id, RetryPlan const& approved) {
    // Recheck everything after the user confirms the dialog.
    auto now = prepareRetry(id);
    if (now.state == RetryState::Error) return now.message;
    if (!retryPolicy::matchesConsent(approved, now))
        return "Settings or saved post changed while the dialog was open. Press Send again to review.";
    auto original = memoryFailures.contains(id) ? memoryFailures.at(id) : readJob(id);
    if (!original) return "The saved record cannot be read. No post was deleted.";
    auto j = std::make_shared<Job>(*original);
    if (now.state == RetryState::ConfirmBot) {
        // Explicitly approved bot only; never replace the original channel.
        j->botId = now.currentBotId;
        j->reason.clear();
        if (!persist(*j))
            return "Could not save the approved bot binding. Nothing was sent; check free disk space.";
    }
    j->manual = true;
    j->epoch = settingsEpoch();
    j->retries = 0;
    j->reason.clear();
    if (memoryFailures.contains(id)) memoryFailures[id] = j;
    enqueue(j);
    if (busyIds.contains(id)) return {};
    return j->reason.empty() ? "Queue did not accept this post. Press Refresh for its status." : j->reason;
}
bool tg::upload::deleteFailed(std::string const& id) {
    if (!validId(id) || busyIds.contains(id)) return false;
    std::error_code ec;
    std::filesystem::remove_all(folder(id), ec);
    if (ec) return false;
    memoryFailures.erase(id);
    return true;
}
