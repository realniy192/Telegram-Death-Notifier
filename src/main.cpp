#include <Geode/Geode.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <Geode/modify/EndLevelLayer.hpp>
#include "Attempts.hpp"
#include "Journal.hpp"
#include "RatingPanel.hpp"
#include "Settings.hpp"
#include "SettingsPopup.hpp"
#include "Screenshot.hpp"
#include "Stats.hpp"
#include "Streak.hpp"
#include "FeatureFlags.hpp"

using namespace geode::prelude;

// Clamped as int64 first, so a huge value can't overflow the int cast.
static int intSetting(char const* key, int min, int max) {
    return (int)std::clamp<int64_t>(Mod::get()->getSettingValue<int64_t>(key), min, max);
}

// Level complete post, taken on the end screen.
struct PendingWin {
    tg::ShotRequest request;
    bool rate = false;
    bool enjoyment = false;
    bool experience = false;
};

static std::optional<PendingWin> g_pendingWin;

// ======================= gameplay =======================
class $modify(TGPlayLayer, PlayLayer) {
    struct Fields {
        tg::RunTracking run;
        tg::StreakTracker streak;
        tg::LevelRef ref;
        tg::stats::Snapshot snapshot;
        bool hasSnapshot = false;
        bool resetting = false;
        bool restoredCheckpoint = false;
        bool handlingCollision = false;
        bool journaling = false;   // this visit is being recorded
        double accountedTime = 0.;
        bool runtimeMaster = false;
        bool runtimeJournal = false;
        uint64_t runtimeEpoch = 0;
        int seenAttempts = 0;      // PlayLayer::m_attempts already recorded
    };

    enum class Kind { Death, Best, Run, Beat };

    static void onModify(auto& self) {
        // run before other mods (noclip hacks) so we see every death
        if (!self.setHookPriorityPre("PlayLayer::destroyPlayer", Priority::First)) {
            log::warn("Failed to set destroyPlayer hook priority");
        }
    }

    // Read on every event, so switching the level on or off mid-level applies at once.
    // Posting is opt-in: levelEnabled is false unless the user turned this level on.
    tg::RunFilters currentFilters() {
        auto const& ref = m_fields->ref;
        auto level = tg::loadLevelCfg(ref);
        std::string key = m_startPosObject ? tg::spKey(m_startPosObject->getPositionX()) : "zero";
        auto cfg = tg::loadRunCfg(ref, key);
        return { tg::featureEnabled("screenshots-enabled") && level.enabled,
                 level.mode, cfg.enabled, cfg.minPercent, level.minRunProgress,
                 Mod::get()->getSettingValue<bool>("only-best") };
    }

    bool fromZero(tg::RunResult const& run) {
        return run.start == 0 && !run.fromCheckpoint && !m_isPracticeMode;
    }

    Kind captionKind(tg::RunResult const& run, bool completed, int previousBest) {
        if (!fromZero(run)) return Kind::Run;
        if (completed) return Kind::Beat;
        // GD stores bests as whole percents: 54.32% does not beat a 54% best.
        if (run.end / run.scale() > previousBest) return Kind::Best;
        return Kind::Death;
    }

    std::vector<std::pair<std::string, std::string>> baseVars() {
        return {
            { "player", tg::playerName() }, { "level", std::string(m_level->m_levelName) },
            { "attempts", std::to_string(tg::gdAttempts(m_level)) },
            { "total_attempts", std::to_string(tg::attemptTotals(m_fields->ref, m_level).total()) }
        };
    }

    std::string runCaption(tg::RunResult const& run, Kind kind) {
        auto vars = baseVars();
        vars.push_back({ "start", tg::formatPercent(run.start, run.decimalPlaces) });
        vars.push_back({ "end", tg::formatPercent(run.end, run.decimalPlaces) });
        vars.push_back({ "percent", tg::formatPercent(run.end, run.decimalPlaces) });
        char const* setting;
        char const* fallback;
        switch (kind) {
            case Kind::Run:
                setting = "msg-run";
                fallback = "{player} got a {start}-{end}% run on {level}.";
                break;
            case Kind::Beat:
                setting = "msg-beat";
                fallback = "{player} beat {level}!";
                break;
            case Kind::Best:
                setting = "msg-best";
                fallback = "{player} got a new best of {percent}% on {level}!";
                break;
            default:
                setting = "msg-death";
                fallback = "{player} died at {percent}% on {level}.";
                break;
        }
        return tg::formatTemplate(Mod::get()->getSettingValue<std::string>(setting), fallback, vars);
    }

    // ---------- stats ----------

    tg::stats::LevelData levelData() {
        if (!m_fields->hasSnapshot) return {};
        return tg::stats::currentData(m_fields->snapshot, m_fields->ref);
    }

    std::string withStats(std::string caption, Kind kind, tg::stats::Config const& cfg) {
        bool attach = (kind == Kind::Beat && cfg.onComplete) || (kind == Kind::Run && cfg.onRuns);
        if (!attach || !m_fields->hasSnapshot) return caption;
        auto data = levelData();
        int attempts = cfg.attemptsFromDT && data.dtAttempts >= 0
            ? data.dtAttempts : tg::attemptTotals(m_fields->ref, m_level).total();
        auto block = tg::stats::block(cfg, data, attempts);
        if (block.empty()) return caption;
        return caption.empty() ? block : caption + "\n\n" + block;
    }

    std::optional<std::string> nRunsMessage(tg::stats::Config const& cfg) {
        if (!cfg.nRuns || !m_fields->hasSnapshot) return std::nullopt;
        auto chain = tg::stats::minRuns(levelData());
        auto count = tg::stats::improvedChain(m_fields->ref, chain);
        if (!count) return std::nullopt;
        auto vars = baseVars();
        vars.push_back({ "n", std::to_string(*count) });
        vars.push_back({ "chain", tg::stats::chainLabel(chain) });
        return tg::formatTemplate(cfg.nRunsMessage, "{player} can now beat {level} in {n} runs: {chain}", vars);
    }

    // Rides along with this attempt's post, or goes out alone as text.
    void attachNRuns(std::optional<tg::ShotRequest>& shot, std::optional<std::string> message) {
        if (!message) return;
        if (shot) shot->followUp = shot->followUp.empty() ? *message : shot->followUp + "\n\n" + *message;
        else tg::sendTelegramText(std::move(*message));
    }

    // ---------- streaks ----------

    // Adds a qualifying progress; returns the streak text once it is long enough.
    std::optional<std::string> extendStreak(tg::RunResult const& run) {
        auto mod = Mod::get();
        if (!mod->getSettingValue<bool>("streak-enabled")) return std::nullopt;
        auto& streak = m_fields->streak;
        auto count = streak.push({ run.start, run.end, run.decimalPlaces, fromZero(run) });
        // No upper limit: any length from 2 up.
        if (count < (size_t)intSetting("streak-min", tg::kStreakMinFloor, tg::kStreakMinCeiling)) return std::nullopt;
        auto vars = baseVars();
        vars.push_back({ "count", std::to_string(count) });
        vars.push_back({ "run", tg::StreakTracker::label(streak.entries.back(), false) });
        vars.push_back({ "runs", streak.list() });
        bool same = streak.allSame();
        return tg::formatTemplate(
            mod->getSettingValue<std::string>(same ? "msg-streak-same" : "msg-streak-mixed"),
            same ? "{player} did {run}% on {level} {count}x in a row"
                 : "{player} got {runs} on {level} back to back",
            vars);
    }

    tg::ShotRequest compose(std::string caption, std::optional<std::string> streak, int delayMs) {
        tg::ShotRequest request;
        request.delayMs = delayMs;
        if (!streak) {
            request.caption = std::move(caption);
            return request;
        }
        switch (static_cast<tg::StreakMode>(tg::currentStreakMode())) {
            case tg::StreakMode::Separate:
                request.caption = std::move(caption);
                request.followUp = std::move(*streak);
                break;
            case tg::StreakMode::Replace:
                request.caption = std::move(*streak);
                break;
            default:
                request.caption = caption + "\n" + *streak;
                break;
        }
        return request;
    }

    // ---------- journal ----------

    void syncAttempts() {
        if (!m_fields->journaling) return;
        int now = m_attempts;
        if (now > m_fields->seenAttempts) tg::journal::addAttempts(now - m_fields->seenAttempts);
        m_fields->seenAttempts = now;
    }

    void countAttemptTime() {
        double now = std::max(0.0, static_cast<double>(m_gameState.m_levelTime));
        if (m_fields->journaling && tg::featureEnabled("journal-enabled") &&
            now > m_fields->accountedTime)
            tg::journal::addPlaytime(now - m_fields->accountedTime);
        m_fields->accountedTime = now;
    }

    void syncRuntime() {
        if (m_fields->ref.key.empty()) return;
        bool master = tg::masterEnabled();
        bool journal = tg::featureEnabled("journal-enabled");
        bool masterChanged = master != m_fields->runtimeMaster;
        if (masterChanged || journal != m_fields->runtimeJournal ||
            m_fields->runtimeEpoch != tg::settingsEpoch()) {
            m_fields->streak.reset();
            g_pendingWin.reset();
            m_fields->runtimeEpoch = tg::settingsEpoch();
        }
        if (masterChanged) {
            m_fields->run.restart(this->getCurrentPercent(), m_isPracticeMode);
        }
        if (journal != m_fields->journaling) {
            if (m_fields->journaling) tg::journal::endVisit();
            m_fields->hasSnapshot = false;
            if (journal) {
                tg::journal::beginVisit(m_fields->ref);
                m_fields->snapshot = tg::stats::takeSnapshot(m_fields->ref);
                m_fields->hasSnapshot = true;
                if (tg::stats::load().nRuns)
                    tg::stats::initChain(m_fields->ref, levelData());
                tg::journal::addAttempts(1);
            }
            m_fields->journaling = journal;
            m_fields->seenAttempts = m_attempts;
            m_fields->accountedTime = static_cast<double>(m_gameState.m_levelTime);
        }
        m_fields->runtimeMaster = master;
        m_fields->runtimeJournal = journal;
    }

    void journalResult(tg::RunResult const& run, bool completed = false) {
        if (!m_fields->journaling || !tg::featureEnabled("journal-enabled")) return;
        int start = run.start / run.scale();
        int end = completed ? 100 : std::min(99, run.end / run.scale());
        if (fromZero(run)) tg::journal::addDeath(end);
        else tg::journal::addRun(start, end);
    }

    void postUpdate(float dt) {
        PlayLayer::postUpdate(dt);
        syncRuntime();
        if (m_fields->journaling) {
            syncAttempts();
            if (!m_isPaused && !m_hasCompletedLevel &&
                m_player1 && !m_player1->m_isDead)
                countAttemptTime();
            else
                m_fields->accountedTime = static_cast<double>(m_gameState.m_levelTime);
        }
    }

    // ---------- hooks ----------

    bool init(GJGameLevel* level, bool useReplay, bool dontCreateObjects) {
        if (!PlayLayer::init(level, useReplay, dontCreateObjects)) return false;
        m_fields->ref = tg::LevelRef::from(level);
        m_fields->run.restart(this->getCurrentPercent(), m_fields->run.fromCheckpoint);
        // No background statistics or snapshots until explicitly enabled.
        syncRuntime();
        return true;
    }

    void resetLevel() {
        // A delayed death shot must show the death, not the next attempt.
        tg::flushDelayedScreenshots();
        countAttemptTime();
        m_fields->resetting = true;
        m_fields->restoredCheckpoint = false;
        g_pendingWin.reset();
        PlayLayer::resetLevel();
        // Keep the exact percent recorded inside loadFromCheckpoint.
        if (!m_fields->restoredCheckpoint) m_fields->run.restart(this->getCurrentPercent());
        m_fields->resetting = false;
        m_fields->accountedTime = static_cast<double>(m_gameState.m_levelTime);
        syncRuntime();
        syncAttempts();
    }

    void onQuit() {
        tg::flushDelayedScreenshots();
        countAttemptTime();
        syncAttempts();
        if (m_fields->journaling) tg::journal::endVisit();
        m_fields->journaling = false;
        PlayLayer::onQuit();
    }

    void loadFromCheckpoint(CheckpointObject* checkpoint) {
        PlayLayer::loadFromCheckpoint(checkpoint);
        if (!checkpoint) return;
        m_fields->accountedTime = static_cast<double>(m_gameState.m_levelTime);
        m_fields->run.restart(this->getCurrentPercent(), true);
        if (m_fields->resetting) m_fields->restoredCheckpoint = true;
        g_pendingWin.reset();
    }

    void destroyPlayer(PlayerObject* player, GameObject* obj) {
        syncRuntime();
        if (!tg::masterEnabled()) { PlayLayer::destroyPlayer(player, obj); return; }
        if (obj == m_anticheatSpike || m_fields->resetting || m_fields->handlingCollision) {
            PlayLayer::destroyPlayer(player, obj);
            return;
        }
        m_fields->handlingCollision = true;
        auto filters = currentFilters();
        double percent = this->getCurrentPercent();
        // Read before the original call: GD updates the best inside it.
        int previousBest = m_level->m_normalPercent.value();
        auto result = m_fields->run.collide(percent, tg::currentDecimalPlaces(), m_gameState.m_levelTime);
        bool qualifies = result && tg::shouldNotify(*result, filters, previousBest, m_isPracticeMode, false);
        PlayLayer::destroyPlayer(player, obj);
        bool actuallyDead = (player && player->m_isDead) || (m_player1 && m_player1->m_isDead) ||
            (m_gameState.m_isDualMode && m_player2 && m_player2->m_isDead);
        if (result && actuallyDead) { countAttemptTime(); journalResult(*result); }
        if (result && !actuallyDead && filters.mode == tg::RunMode::MinimumProgress) {
            m_fields->run.continueAfterCollision(percent);
        }
        m_fields->handlingCollision = false;
        if (!result) return;

        // The caption is built after the journal update, so stats include this death.
        auto cfg = tg::stats::load();
        std::optional<tg::ShotRequest> shot;
        if (qualifies) {
            auto kind = captionKind(*result, false, previousBest);
            auto caption = withStats(runCaption(*result, kind), kind, cfg);
            auto streak = extendStreak(*result);
            shot = compose(std::move(caption), std::move(streak), intSetting("death-delay-ms", 0, 1000));
        }
        // Any collision that is not a progress (noclip included) breaks the streak.
        else m_fields->streak.reset();
        if (actuallyDead && qualifies) attachNRuns(shot, nRunsMessage(cfg));
        if (shot) tg::queueScreenshot(std::move(*shot));
    }

    void levelComplete() {
        syncRuntime();
        if (!tg::masterEnabled()) { PlayLayer::levelComplete(); return; }
        int previousBest = m_level->m_normalPercent.value();
        auto run = m_fields->run.finish(100.0, tg::currentDecimalPlaces());
        if (run) {
            g_pendingWin.reset();
            journalResult(*run, true);
            countAttemptTime();
            auto filters = currentFilters();
            auto cfg = tg::stats::load();
            auto kind = captionKind(*run, true, previousBest);
            std::optional<tg::ShotRequest> shot;
            bool qualifies = tg::shouldNotify(*run, filters, previousBest, m_isPracticeMode, true);
            if (qualifies) {
                auto caption = withStats(runCaption(*run, kind), kind, cfg);
                auto streak = extendStreak(*run);
                shot = compose(std::move(caption), std::move(streak), 0);
            }
            else m_fields->streak.reset();
            if (qualifies) attachNRuns(shot, nRunsMessage(cfg));
            if (shot) {
                PendingWin win;
                win.request = std::move(*shot);
                win.enjoyment = kind == Kind::Beat && cfg.askEnjoyment;
                win.experience = kind == Kind::Beat && cfg.askExperience;
                win.rate = win.enjoyment || win.experience;
                g_pendingWin = std::move(win);
            }
        }
        PlayLayer::levelComplete();
    }
};

// ======================= end screen shot =======================
class $modify(TGEndLayer, EndLevelLayer) {
    void customSetup() {
        EndLevelLayer::customSetup();
        if (!g_pendingWin) return;
        // Lets the end screen animation finish before the capture.
        float delay = intSetting("complete-delay-ms", 0, 5000) / 1000.f;
        this->scheduleOnce(schedule_selector(TGEndLayer::onTGShot), delay);
    }

    void onTGShot(float) {
        if (!tg::featureEnabled("screenshots-enabled")) { g_pendingWin.reset(); return; }
        if (!g_pendingWin) return;
        auto win = std::move(*g_pendingWin);
        g_pendingWin.reset();
        if (!win.rate) {
            tg::queueScreenshot(std::move(win.request));
            return;
        }
        // Capture first, then show the rating panel, so it is never in the shot.
        auto request = std::move(win.request);
        auto caption = request.caption;
        auto followUp = request.followUp;
        auto ticket = std::make_shared<uint64_t>(0);
        request.deferred = true;
        this->retain();
        request.onCaptured = [this, ticket, caption, followUp, enjoyment = win.enjoyment,
                              experience = win.experience]() {
            auto resolve = [ticket, caption, followUp](tg::RatingResult result) {
                auto text = caption;
                auto lines = tg::stats::ratingLines({result.enjoyment, result.experience});
                if (!lines.empty()) text += (text.empty() ? "" : "\n") + lines;
                tg::resolveDeferredScreenshot(*ticket, {text, followUp});
            };
            if (this->isRunning() && m_mainLayer) tg::showRatingPanel(m_mainLayer, enjoyment, experience, resolve);
            else resolve({});
            this->release();
        };
        *ticket = tg::queueScreenshot(std::move(request));
        // Dropped: the capture callback will never run.
        if (!*ticket) this->release();
    }
};

// ======================= pause button =======================
class $modify(TGPause, PauseLayer) {
    void customSetup() {
        PauseLayer::customSetup();
        auto menu = this->getChildByID("right-button-menu");
        if (!menu) return;
        CCSprite* spr = CCSprite::create("TG_notifier.png"_spr);
        if (spr) spr->setScale(0.62f);
        if (!spr) spr = ButtonSprite::create("TG");
        auto btn = CCMenuItemSpriteExtra::create(spr, this, menu_selector(TGPause::onTG));
        btn->setID("tg-button"_spr);
        menu->addChild(btn);
        menu->updateLayout();
    }

    void onTG(CCObject*) {
        if (auto layer = PlayLayer::get()) tg::openLevelSettings(layer);
    }
};
