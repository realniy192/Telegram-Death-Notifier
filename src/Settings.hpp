#pragma once

#include "Level.hpp"
#include "FeatureFlags.hpp"
#include "RunTracking.hpp"
#include <cocos2d.h>
#include <limits>
#include <map>
#include <string>
#include <vector>

class PlayLayer;

namespace tg {

// "Post from this many in a row": 2 or more, no upper limit.
constexpr int kStreakMinFloor = 2;
constexpr int kStreakMinCeiling = std::numeric_limits<int>::max();

struct RunCfg {
    bool enabled = false;
    int minPercent = 0;
    bool operator==(RunCfg const&) const = default;
};

struct LevelCfg {
    bool enabled = false;
    RunMode mode = RunMode::StartPositions;
    int minRunProgress = 0;
    std::map<std::string, RunCfg> runs;
    bool operator==(LevelCfg const&) const = default;
};

// Theme of the mod's popups. Classic/Ocean/Dark/Telegram are fixed presets;
// Custom uses the three colors below. Picked in the Themes tab; the colors
// are plain Geode "rgb" settings underneath, same as any other setting here.
struct ThemeCfg {
    std::string preset = "Classic";
    cocos2d::ccColor3B buttonColor = {52, 100, 155};
    cocos2d::ccColor3B backgroundColor = {27, 32, 42};
    cocos2d::ccColor3B textColor = {240, 243, 248};
    cocos2d::ccColor3B frameColor = {132, 159, 192};
    cocos2d::ccColor3B panelColor = {40, 49, 65};
    cocos2d::ccColor3B mutedColor = {189, 200, 215};
    cocos2d::ccColor3B buttonTextColor = {255, 255, 255};
    cocos2d::ccColor3B selectedColor = {106, 173, 235};
    cocos2d::ccColor3B selectedTextColor = {12, 26, 42};
    cocos2d::ccColor3B accentColor = {113, 191, 245};
    bool operator==(ThemeCfg const& other) const {
        return preset == other.preset
            && buttonColor.r == other.buttonColor.r && buttonColor.g == other.buttonColor.g && buttonColor.b == other.buttonColor.b
            && backgroundColor.r == other.backgroundColor.r && backgroundColor.g == other.backgroundColor.g && backgroundColor.b == other.backgroundColor.b
            && textColor.r == other.textColor.r && textColor.g == other.textColor.g && textColor.b == other.textColor.b
            && frameColor.r == other.frameColor.r && frameColor.g == other.frameColor.g && frameColor.b == other.frameColor.b
            && panelColor.r == other.panelColor.r && panelColor.g == other.panelColor.g && panelColor.b == other.panelColor.b
            && mutedColor.r == other.mutedColor.r && mutedColor.g == other.mutedColor.g && mutedColor.b == other.mutedColor.b
            && buttonTextColor.r == other.buttonTextColor.r && buttonTextColor.g == other.buttonTextColor.g && buttonTextColor.b == other.buttonTextColor.b
            && selectedColor.r == other.selectedColor.r && selectedColor.g == other.selectedColor.g && selectedColor.b == other.selectedColor.b
            && selectedTextColor.r == other.selectedTextColor.r && selectedTextColor.g == other.selectedTextColor.g && selectedTextColor.b == other.selectedTextColor.b
            && accentColor.r == other.accentColor.r && accentColor.g == other.accentColor.g && accentColor.b == other.accentColor.b;
    }
};

struct GlobalCfg {
    FeatureFlags features;
    std::string token;
    std::string chat;
    std::string deathMessage;
    std::string runMessage;
    std::string beatMessage;
    std::string bestMessage;
    bool customNickname = false;
    std::string nickname;
    bool showDecimals = false;
    int decimalPlaces = 2;
    bool onlyBest = false;
    bool noCaption = false;
    bool skewShot = false;
    int skewStrength = 60;
    int completeDelayMs = 1200;
    int deathDelayMs = 0;
    int uploadTimeout = 45;
    bool streakEnabled = false;
    int streakMin = 2;
    int streakMode = 2; // 0 Separate, 1 Replace, 2 Combine
    std::string streakSameMessage;
    std::string streakMixedMessage;
    ThemeCfg theme;
    bool operator==(GlobalCfg const&) const = default;
};

struct RunEntry {
    std::string key;
    std::string label;
    int percent = 0; // where the start position sits, whole percent
};

// Every level with posting switched on: level key -> level name, so the
// Levels tab stays readable after the level is gone. Posting is strictly
// opt-in: a level that is not in this list never posts.
using EnabledLevels = std::map<std::string, std::string>;

std::string spKey(float x);
bool levelEnabled(LevelRef const& level);
EnabledLevels loadEnabledLevels();
// An empty name keeps the stored one.
void setLevelEnabled(std::string const& key, std::string const& name, bool enabled);
RunCfg loadRunCfg(LevelRef const& level, std::string const& run);
void saveRunCfg(LevelRef const& level, std::string const& run, RunCfg cfg);
LevelCfg loadLevelCfg(LevelRef const& level);
void saveLevelCfg(LevelRef const& level, LevelCfg const& cfg);
GlobalCfg loadGlobalCfg();
void saveGlobalCfg(GlobalCfg const& cfg);
int currentDecimalPlaces();
// 0 Separate, 1 Replace, 2 Combine (see StreakMode)
int currentStreakMode();
// Custom nickname when enabled, otherwise the GD username.
std::string playerName();
std::vector<RunEntry> collectRunEntries(PlayLayer* layer);
std::string formatTemplate(std::string text, std::string const& fallback,
    std::vector<std::pair<std::string, std::string>> const& variables);

}
