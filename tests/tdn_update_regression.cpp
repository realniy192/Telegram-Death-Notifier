#include "../src/RunTracking.hpp"
#include "../src/UploadPolicy.hpp"
#include <iostream>
#include <stdexcept>

static int checks = 0;
static void check(bool ok, char const* name) {
    ++checks;
    if (!ok) throw std::runtime_error(name);
}
int main() {
    using namespace tg;
    using namespace tg::upload::policy;
    RunResult run{1400, 6900, 2, false};
    RunFilters f;
    f.levelEnabled = true;
    for (auto mode : {RunMode::StartPositions, RunMode::MinimumProgress}) {
        f.mode = mode;
        f.startposEnabled = false;
        for (bool completed : {false, true})
            check(!shouldNotify(run, f, 0, false, completed), "Notify must gate both modes");
    }
    f.startposEnabled = true;
    f.mode = RunMode::StartPositions;
    f.minEndPercent = 69;
    check(shouldNotify(run, f, 0, false, false), "Exact end threshold");
    f.minEndPercent = 70;
    check(!shouldNotify(run, f, 0, false, false), "Below end threshold");
    f.mode = RunMode::MinimumProgress;
    f.minRunProgress = 55;
    check(shouldNotify(run, f, 0, false, false), "Exact length threshold");
    f.minRunProgress = 56;
    check(!shouldNotify(run, f, 0, false, false), "Below length threshold");
    for (int code : {0, -1, 408, 429, 500, 503}) {
        check(shouldRetry(code, 0, true), "Transient first failure retries");
        check(!shouldRetry(code, 1, true), "Only one automatic retry");
        check(!shouldRetry(code, 0, false), "Retries are opt-in");
    }
    for (int code : {400, 401, 403, 404})
        check(!shouldRetry(code, 0, true), "Permanent failures are retained without retry");
    std::string input;
    for (int i = 0; i < 2500; ++i) input += "\xD1\x8F";
    auto chunks = splitText(input);
    std::string joined;
    for (auto const& c : chunks) {
        check(c.size() <= 3500, "Chunk byte limit");
        check(c.size() % 2 == 0, "UTF-8 character boundary");
        joined += c;
    }
    check(joined == input, "No caption bytes lost");
    check(splitText("").empty(), "Empty text");
    std::cout << checks << " checks passed\n";
}
