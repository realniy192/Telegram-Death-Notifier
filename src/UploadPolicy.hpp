#pragma once
#include <algorithm>
#include <string>
#include <vector>

namespace tg::upload::policy {
inline bool retryable(int code) {
    return code <= 0 || code == 408 || code == 429 || code >= 500;
}
inline bool shouldRetry(int code, int tries, bool enabled) {
    return enabled && tries == 0 && retryable(code);
}
inline std::vector<std::string> splitText(std::string const& text, size_t limit = 3500) {
    limit = std::max<size_t>(4, limit);
    std::vector<std::string> chunks;
    size_t pos = 0;
    while (pos < text.size()) {
        size_t stop = std::min(pos + limit, text.size());
        if (stop < text.size()) {
            while (stop > pos &&
                (static_cast<unsigned char>(text[stop]) & 0xC0) == 0x80) --stop;
        }
        if (stop == pos) stop = std::min(pos + 4, text.size());
        chunks.push_back(text.substr(pos, stop - pos));
        pos = stop;
    }
    return chunks;
}
}
