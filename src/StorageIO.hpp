#pragma once
#include <Geode/Geode.hpp>
#include <filesystem>
#include <system_error>

namespace tg::storage {
inline bool writeAtomic(std::filesystem::path const& path, std::string const& text) {
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);
    if (ec) return false;
    auto tmp = path; tmp += ".tmp";
    auto backup = path; backup += ".bak";
    if (!geode::utils::file::writeString(tmp, text)) return false;
    bool existed = std::filesystem::exists(path, ec);
    if (ec) return false;
    if (existed) {
        std::filesystem::remove(backup, ec);
        if (ec) return false;
        std::filesystem::rename(path, backup, ec);
        if (ec) return false;
    }
    std::filesystem::rename(tmp, path, ec);
    if (ec) {
        if (existed) {
            std::error_code ignored;
            std::filesystem::rename(backup, path, ignored);
        }
        return false;
    }
    return true;
}

inline geode::Result<matjson::Value> readJson(std::filesystem::path const& path) {
    auto json = geode::utils::file::readJson(path);
    if (json) return json;
    auto backup = path; backup += ".bak";
    return geode::utils::file::readJson(backup);
}
}
