#include "Settings.hpp"
#include "SecureTokenSetting.hpp"

#include <Geode/Geode.hpp>
#include <matjson/stl_serialize.hpp>
#include <set>

using namespace geode::prelude;

namespace {
// The only source of truth for "is posting on for this level". Older saves
// also have lvl-<key>-on flags and a global default; both are ignored now,
// so nothing is ever switched on without the user doing it.
constexpr char kEnabledKey[] = "enabled-levels";
constexpr char const* kStreakModes[] = {"Separate", "Replace", "Combine"};

int streakModeIndex(std::string const& name) {
    for (int i = 0; i < 3; ++i) if (name == kStreakModes[i]) return i;
    return 2;
}

std::string savedName(std::string const& level, std::string const& suffix) {
    return fmt::format("lvl-{}-{}", level, suffix);
}

// New saves use the current key. Pre-1.2 saves are read as a fallback until
// the level is saved again; nothing is written under the old key.
template <class T>
T readLevel(tg::LevelRef const& ref, std::string const& suffix, T fallback) {
    auto mod = Mod::get();
    auto name = savedName(ref.key, suffix);
    if (mod->hasSavedValue(name)) return mod->getSavedValue<T>(name);
    if (!ref.legacy.empty()) {
        auto old = savedName(ref.legacy, suffix);
        if (mod->hasSavedValue(old)) return mod->getSavedValue<T>(old);
    }
    return fallback;
}

// Clamped as int64 first, so a huge value can't overflow the int cast.
int intSetting(char const* key, int min, int max) {
    return (int)std::clamp<int64_t>(Mod::get()->getSettingValue<int64_t>(key), min, max);
}
}

std::string tg::spKey(float x) {
    return fmt::format("sp-{}", (int)std::round(x));
}

tg::EnabledLevels tg::loadEnabledLevels() {
    auto mod = Mod::get();
    if (!mod->hasSavedValue(kEnabledKey)) return {};
    return mod->getSavedValue<EnabledLevels>(kEnabledKey);
}

bool tg::levelEnabled(LevelRef const& level) {
    return !level.key.empty() && loadEnabledLevels().contains(level.key);
}

void tg::setLevelEnabled(std::string const& key, std::string const& name, bool enabled) {
    if (key.empty()) return;
    ++settingsEpoch();
    auto list = loadEnabledLevels();
    if (enabled) {
        auto& stored = list[key];
        if (!name.empty()) stored = name;
    }
    else if (!list.erase(key)) return;
    Mod::get()->setSavedValue(kEnabledKey, list);
}

tg::RunCfg tg::loadRunCfg(LevelRef const& level, std::string const& run) {
    RunCfg cfg;
    cfg.enabled = readLevel<bool>(level, run + "-on", false);
    cfg.minPercent = std::clamp((int)readLevel<int64_t>(level, run + "-min", 0), 0, 100);
    return cfg;
}

void tg::saveRunCfg(LevelRef const& level, std::string const& run, RunCfg cfg) {
    auto mod = Mod::get();
    mod->setSavedValue(savedName(level.key, run + "-on"), cfg.enabled);
    mod->setSavedValue<int64_t>(savedName(level.key, run + "-min"), cfg.minPercent);
}

tg::LevelCfg tg::loadLevelCfg(LevelRef const& level) {
    LevelCfg cfg;
    cfg.enabled = levelEnabled(level);
    bool step = readLevel<bool>(level, "step-mode", false);
    cfg.mode = step ? RunMode::MinimumProgress : RunMode::StartPositions;
    cfg.minRunProgress = std::clamp((int)readLevel<int64_t>(level, "step-min", 0), 0, 100);
    return cfg;
}

void tg::saveLevelCfg(LevelRef const& level, LevelCfg const& cfg) {
    auto mod = Mod::get();
    ++settingsEpoch();
    setLevelEnabled(level.key, level.name, cfg.enabled);
    mod->setSavedValue(savedName(level.key, "step-mode"), cfg.mode == RunMode::MinimumProgress);
    mod->setSavedValue<int64_t>(savedName(level.key, "step-min"), cfg.minRunProgress);
    for (auto const& [key, run] : cfg.runs) saveRunCfg(level, key, run);
}

tg::GlobalCfg tg::loadGlobalCfg() {
    auto mod = Mod::get();
    GlobalCfg cfg;
    cfg.features.master = mod->getSettingValue<bool>("master-enabled");
    cfg.features.photos = mod->getSettingValue<bool>("screenshots-enabled");
    cfg.features.journal = mod->getSettingValue<bool>("journal-enabled");
    cfg.features.retry = mod->getSettingValue<bool>("retry-failed");
    cfg.features.outbox = mod->getSettingValue<bool>("save-failed");
    cfg.features.daily = mod->getSettingValue<bool>("daily-enabled");
    cfg.features.updates = mod->getSettingValue<bool>("updates-enabled");
    cfg.features.links = mod->getSettingValue<bool>("attempt-links-enabled");
    cfg.token = botToken();
    cfg.chat = mod->getSettingValue<std::string>("chat-id");
    cfg.deathMessage = mod->getSettingValue<std::string>("msg-death");
    cfg.runMessage = mod->getSettingValue<std::string>("msg-run");
    cfg.beatMessage = mod->getSettingValue<std::string>("msg-beat");
    cfg.bestMessage = mod->getSettingValue<std::string>("msg-best");
    cfg.customNickname = mod->getSettingValue<bool>("custom-nickname");
    cfg.nickname = mod->getSettingValue<std::string>("nickname");
    cfg.showDecimals = mod->getSettingValue<bool>("show-decimals");
    cfg.decimalPlaces = intSetting("decimal-places", 1, 4);
    cfg.onlyBest = mod->getSettingValue<bool>("only-best");
    cfg.noCaption = mod->getSettingValue<bool>("no-caption");
    cfg.skewShot = mod->getSettingValue<bool>("skewed-screenshot");
    cfg.skewStrength = intSetting("skew-strength", 10, 400);
    cfg.completeDelayMs = intSetting("complete-delay-ms", 0, 5000);
    cfg.deathDelayMs = intSetting("death-delay-ms", 0, 1000);
    cfg.uploadTimeout = intSetting("upload-timeout", 5, 120);
    cfg.streakEnabled = mod->getSettingValue<bool>("streak-enabled");
    cfg.streakMin = intSetting("streak-min", kStreakMinFloor, kStreakMinCeiling);
    cfg.streakMode = streakModeIndex(mod->getSettingValue<std::string>("streak-mode"));
    cfg.streakSameMessage = mod->getSettingValue<std::string>("msg-streak-same");
    cfg.streakMixedMessage = mod->getSettingValue<std::string>("msg-streak-mixed");
    cfg.theme.preset = mod->getSettingValue<std::string>("theme-preset");
    cfg.theme.buttonColor = mod->getSettingValue<ccColor3B>("theme-button-color");
    cfg.theme.backgroundColor = mod->getSettingValue<ccColor3B>("theme-background-color");
    cfg.theme.textColor = mod->getSettingValue<ccColor3B>("theme-text-color");
    cfg.theme.frameColor = mod->getSettingValue<ccColor3B>("theme-frame-color");
    cfg.theme.panelColor = mod->getSettingValue<ccColor3B>("theme-panel-color");
    cfg.theme.mutedColor = mod->getSettingValue<ccColor3B>("theme-muted-color");
    cfg.theme.buttonTextColor = mod->getSettingValue<ccColor3B>("theme-button-text-color");
    cfg.theme.selectedColor = mod->getSettingValue<ccColor3B>("theme-selected-color");
    cfg.theme.selectedTextColor = mod->getSettingValue<ccColor3B>("theme-selected-text-color");
    cfg.theme.accentColor = mod->getSettingValue<ccColor3B>("theme-accent-color");
    return cfg;
}

void tg::saveGlobalCfg(GlobalCfg const& cfg) {
    auto mod = Mod::get();
    ++settingsEpoch();
    mod->setSettingValue<bool>("master-enabled", cfg.features.master);
    mod->setSettingValue<bool>("screenshots-enabled", cfg.features.photos);
    mod->setSettingValue<bool>("journal-enabled", cfg.features.journal);
    mod->setSettingValue<bool>("retry-failed", cfg.features.retry);
    mod->setSettingValue<bool>("save-failed", cfg.features.outbox);
    mod->setSettingValue<bool>("daily-enabled", cfg.features.daily);
    mod->setSettingValue<bool>("updates-enabled", cfg.features.updates);
    mod->setSettingValue<bool>("attempt-links-enabled", cfg.features.links);
    setBotToken(cfg.token);
    mod->setSettingValue<std::string>("chat-id", cfg.chat);
    mod->setSettingValue<std::string>("msg-death", cfg.deathMessage);
    mod->setSettingValue<std::string>("msg-run", cfg.runMessage);
    mod->setSettingValue<std::string>("msg-beat", cfg.beatMessage);
    mod->setSettingValue<std::string>("msg-best", cfg.bestMessage);
    mod->setSettingValue<bool>("custom-nickname", cfg.customNickname);
    mod->setSettingValue<std::string>("nickname", cfg.nickname);
    mod->setSettingValue<bool>("show-decimals", cfg.showDecimals);
    mod->setSettingValue<int64_t>("decimal-places", cfg.decimalPlaces);
    mod->setSettingValue<bool>("only-best", cfg.onlyBest);
    mod->setSettingValue<bool>("no-caption", cfg.noCaption);
    mod->setSettingValue<bool>("skewed-screenshot", cfg.skewShot);
    mod->setSettingValue<int64_t>("skew-strength", cfg.skewStrength);
    mod->setSettingValue<int64_t>("complete-delay-ms", cfg.completeDelayMs);
    mod->setSettingValue<int64_t>("death-delay-ms", cfg.deathDelayMs);
    mod->setSettingValue<int64_t>("upload-timeout", cfg.uploadTimeout);
    mod->setSettingValue<bool>("streak-enabled", cfg.streakEnabled);
    mod->setSettingValue<int64_t>("streak-min", cfg.streakMin);
    mod->setSettingValue<std::string>("streak-mode", kStreakModes[std::clamp(cfg.streakMode, 0, 2)]);
    mod->setSettingValue<std::string>("msg-streak-same", cfg.streakSameMessage);
    mod->setSettingValue<std::string>("msg-streak-mixed", cfg.streakMixedMessage);
    mod->setSettingValue<std::string>("theme-preset", cfg.theme.preset);
    mod->setSettingValue<ccColor3B>("theme-button-color", cfg.theme.buttonColor);
    mod->setSettingValue<ccColor3B>("theme-background-color", cfg.theme.backgroundColor);
    mod->setSettingValue<ccColor3B>("theme-text-color", cfg.theme.textColor);
    mod->setSettingValue<ccColor3B>("theme-frame-color", cfg.theme.frameColor);
    mod->setSettingValue<ccColor3B>("theme-panel-color", cfg.theme.panelColor);
    mod->setSettingValue<ccColor3B>("theme-muted-color", cfg.theme.mutedColor);
    mod->setSettingValue<ccColor3B>("theme-button-text-color", cfg.theme.buttonTextColor);
    mod->setSettingValue<ccColor3B>("theme-selected-color", cfg.theme.selectedColor);
    mod->setSettingValue<ccColor3B>("theme-selected-text-color", cfg.theme.selectedTextColor);
    mod->setSettingValue<ccColor3B>("theme-accent-color", cfg.theme.accentColor);
}

int tg::currentDecimalPlaces() {
    auto mod = Mod::get();
    return mod->getSettingValue<bool>("show-decimals") ? intSetting("decimal-places", 1, 4) : 0;
}

std::string tg::playerName() {
    auto mod = Mod::get();
    if (mod->getSettingValue<bool>("custom-nickname")) {
        auto custom = std::string(utils::string::trim(mod->getSettingValue<std::string>("nickname")));
        if (!custom.empty()) return custom;
    }
    std::string name = GJAccountManager::get()->m_username;
    return name.empty() ? "Player" : name;
}

int tg::currentStreakMode() {
    return streakModeIndex(Mod::get()->getSettingValue<std::string>("streak-mode"));
}

std::vector<tg::RunEntry> tg::collectRunEntries(PlayLayer* layer) {
    std::set<int> xs;
    for (auto obj : CCArrayExt<GameObject*>(layer->m_objects)) {
        if (obj && obj->m_objectID == 31) xs.insert((int)std::round(obj->getPositionX()));
    }
    std::vector<RunEntry> entries { { "zero", "From 0%", 0 } };
    for (int x : xs) {
        int percent = layer->m_levelLength > 0
            ? std::clamp((int)(x / layer->m_levelLength * 100.f), 0, 100) : 0;
        entries.push_back({ spKey((float)x), fmt::format("SP {}%", percent), percent });
    }
    return entries;
}

std::string tg::formatTemplate(std::string text, std::string const& fallback,
    std::vector<std::pair<std::string, std::string>> const& variables) {
    if (utils::string::trim(text).empty()) text = fallback;
    for (auto const& [name, value] : variables) {
        std::string token = "{" + name + "}";
        size_t pos = 0;
        while ((pos = text.find(token, pos)) != std::string::npos) {
            text.replace(pos, token.size(), value);
            pos += value.size();
        }
    }
    return text;
}
