#pragma once
#include <Geode/Geode.hpp>
#include <cstdint>

namespace tg {
struct FeatureFlags {
    bool master = false;
    bool photos = false;
    bool journal = false;
    bool retry = false;
    bool outbox = false;
    bool daily = false;
    bool updates = false;
    bool links = false;
    bool operator==(FeatureFlags const&) const = default;
};
inline bool masterEnabled() {
    return geode::Mod::get()->getSettingValue<bool>("master-enabled");
}
inline bool featureEnabled(char const* key) {
    return masterEnabled() && geode::Mod::get()->getSettingValue<bool>(key);
}
// Main-thread setting changes invalidate delayed automatic posts.
inline uint64_t& settingsEpoch() {
    static uint64_t epoch = 0;
    return epoch;
}
}
