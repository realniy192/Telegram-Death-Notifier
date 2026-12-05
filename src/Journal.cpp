#include "Journal.hpp"
#include "FeatureFlags.hpp"
#include "StorageIO.hpp"
#include <Geode/modify/AppDelegate.hpp>
#include <matjson/stl_serialize.hpp>
#include <chrono>
#include <cmath>
#include <ctime>
#include <set>

using namespace geode::prelude;
using tg::journal::LevelStats;

template<> struct matjson::Serialize<LevelStats> {
    static geode::Result<LevelStats> fromJson(matjson::Value const& v) {
        LevelStats s;
        if (v.contains("name")) s.name = v["name"].asString().unwrapOrDefault();
        if (v.contains("attempts"))
            s.attempts = (int)std::clamp<int64_t>(v["attempts"].asInt().unwrapOr(0), 0, 2147483647);
        if (v.contains("deaths"))
            s.deaths = v["deaths"].as<std::map<std::string, int>>().unwrapOrDefault();
        if (v.contains("runs"))
            s.runs = v["runs"].as<std::map<std::string, int>>().unwrapOrDefault();
        if (v.contains("playtime"))
            s.playtime = std::max(0., v["playtime"].asDouble().unwrapOr(0.));
        return geode::Ok(s);
    }
    static matjson::Value toJson(LevelStats const& s) {
        return matjson::makeObject({
            {"name", s.name}, {"attempts", s.attempts},
            {"deaths", s.deaths}, {"runs", s.runs}, {"playtime", s.playtime}
        });
    }
};

namespace {
using Day = std::map<std::string, LevelStats>;
using Clock = std::chrono::steady_clock;
struct State {
    std::string key, name;
    bool visiting = false;
    LevelStats visit;
    Day launch;
    std::map<std::string, Day> days;
    std::set<std::string> dirty;
    Clock::time_point lastFlush = Clock::now();
};
State& state() { static State s; return s; }
std::filesystem::path pathFor(std::string const& day) {
    return Mod::get()->getSaveDir() / "journal" / (day + ".json");
}
Day readDay(std::string const& day) {
    auto json = tg::storage::readJson(pathFor(day));
    return json ? json.unwrap().as<Day>().unwrapOrDefault() : Day{};
}
Day& dayFor(std::string const& day) {
    auto& days = state().days;
    if (!days.contains(day)) days[day] = readDay(day);
    return days.at(day);
}
void save() {
    auto& s = state();
    for (auto it = s.dirty.begin(); it != s.dirty.end();) {
        if (tg::storage::writeAtomic(pathFor(*it),
            matjson::Value(s.days.at(*it)).dump(matjson::NO_INDENTATION))) {
            it = s.dirty.erase(it);
        } else {
            log::warn("Could not save journal day {}; keeping unsaved data", *it);
            ++it;
        }
    }
    s.lastFlush = Clock::now();
}
template<class F> void record(F apply) {
    auto& s = state();
    if (!s.visiting || !tg::featureEnabled("journal-enabled")) return;
    apply(s.visit);
    auto& launch = s.launch[s.key];
    launch.name = s.name;
    apply(launch);
    auto date = tg::journal::today();
    auto& day = dayFor(date)[s.key];
    day.name = s.name;
    apply(day);
    s.dirty.insert(date);
    if (Clock::now() - s.lastFlush >= std::chrono::seconds(10)) save();
}
template<class T> void counts(T& target, T const& source) {
    for (auto const& [key, n] : source) target[key] += n;
}
}

LevelStats& LevelStats::operator+=(LevelStats const& s) {
    if (name.empty()) name = s.name;
    attempts += s.attempts;
    counts(deaths, s.deaths);
    counts(runs, s.runs);
    playtime += s.playtime;
    return *this;
}

std::string tg::journal::today() {
    std::time_t now = std::time(nullptr);
    std::tm local{};
#ifdef GEODE_IS_WINDOWS
    localtime_s(&local, &now);
#else
    localtime_r(&now, &local);
#endif
    char b[16]{};
    std::strftime(b, sizeof(b), "%Y-%m-%d", &local);
    return b;
}
void tg::journal::beginVisit(LevelRef const& level) {
    if (!featureEnabled("journal-enabled")) return;
    auto& s = state();
    if (s.visiting) endVisit();
    s.key = level.key;
    s.name = level.name;
    s.visit = {};
    s.visit.name = level.name;
    s.visiting = true;
}
void tg::journal::endVisit() {
    state().visiting = false;
    save();
}
void tg::journal::addAttempts(int n) {
    if (n > 0) record([=](LevelStats& s) { s.attempts += n; });
}
void tg::journal::addDeath(int p) {
    record([=](LevelStats& s) { ++s.deaths[std::to_string(std::clamp(p, 0, 100))]; });
}
void tg::journal::addRun(int a, int b) {
    record([=](LevelStats& s) {
        ++s.runs[fmt::format("{}-{}", std::clamp(a, 0, 100), std::clamp(b, 0, 100))];
    });
}
void tg::journal::addPlaytime(double t) {
    if (std::isfinite(t) && t > 0)
        record([=](LevelStats& s) { s.playtime += std::min(t, 86400.); });
}
LevelStats tg::journal::stats(Scope scope, std::string const& key) {
    auto& s = state();
    if (scope == Scope::LevelVisit) return s.visit;
    auto const& rows = scope == Scope::GameLaunch ? s.launch : dayFor(today());
    if (!key.empty()) {
        auto it = rows.find(key);
        return it == rows.end() ? LevelStats{} : it->second;
    }
    LevelStats total;
    for (auto const& [k, row] : rows) total += row;
    return total;
}
void tg::journal::flush() { save(); }
std::map<std::string, LevelStats> tg::journal::perLevel(Scope scope) {
    auto& s = state();
    if (scope == Scope::LevelVisit)
        return s.visiting ? Day{{s.key, s.visit}} : Day{};
    return scope == Scope::GameLaunch ? s.launch : dayFor(today());
}
LevelStats tg::journal::allTime(std::string const& key) {
    save();
    LevelStats total;
    std::set<std::string> days;
    auto root = Mod::get()->getSaveDir() / "journal";
    std::error_code ec;
    for (auto const& e : std::filesystem::directory_iterator(root, ec)) {
        if (e.path().extension() == ".json") days.insert(e.path().stem().string());
    }
    for (auto const& [date, data] : state().days) days.insert(date);
    for (auto const& date : days) {
        auto data = state().days.contains(date) ? state().days.at(date) : readDay(date);
        auto it = data.find(key);
        if (it != data.end()) total += it->second;
    }
    return total;
}
std::string tg::journal::currentKey() {
    return state().visiting ? state().key : "";
}
class $modify(TGJournalSave, AppDelegate) {
    void trySaveGame(bool force) {
        tg::journal::flush();
        AppDelegate::trySaveGame(force);
    }
};
