// Deterministic decoder double, so a playlist edit hits the exact prefetch boundary.
#include "kero_air.h"
#include "kero_codec.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <iostream>
#include <mutex>
#include <thread>
using namespace std::chrono_literals;
namespace {
std::mutex barrier;
std::condition_variable changed;
bool opened = false, release = false;
std::atomic<int> wrongReads{0};
struct FixtureDecoder : kair::Decoder {
    wchar_t file;
    explicit FixtureDecoder(wchar_t f) : file(f) {}
    int read(int16_t* dst, int frames) override {
        if (file == L'b') ++wrongReads;
        std::fill_n(dst, 2 * frames, int16_t(file == L'b' ? -1000 : 1000));
        return frames;
    }
};
}
namespace kair {
MediaSystem::MediaSystem() = default;
MediaSystem::~MediaSystem() = default;
Frame headerLength(const std::wstring&) { return 2 * rate; }
TrackTags readTags(const std::wstring&) { return {}; }
std::unique_ptr<Decoder> Decoder::open(const std::wstring& file, Frame) {
    if (file == L"b") {
        std::unique_lock<std::mutex> g(barrier);
        opened = true;
        changed.notify_one();
        changed.wait(g, [] { return release; });
    }
    return std::make_unique<FixtureDecoder>(file.front());
}
}
int main() {
    using namespace kair;
    program({L"a", L"b", L"c"}, false);
    listen(true, 1.0f);
    bool reached = false;
    {
        std::unique_lock<std::mutex> g(barrier);
        reached = changed.wait_for(g, 4s, [] { return opened; });
    }
    // Future decoder b has opened, but cannot yet read; fifo.last is live.end.
    // Removing b chooses c at the exact same start timestamp.
    program({L"a", L"c"}, false);
    {
        std::lock_guard<std::mutex> g(barrier);
        release = true;
    }
    changed.notify_one();
    bool next = false;
    for (int i = 0; i < 400; ++i) {
        if (inspect().path == L"c") { next = true; break; }
        std::this_thread::sleep_for(5ms);
    }
    std::this_thread::sleep_for(30ms);
    stop();
    shutdown();
    for (int i = 0; i < 100 && !shutdownComplete(); ++i) std::this_thread::sleep_for(10ms);
    if (!shutdownComplete()) return 1;
    if (!reached || !next || wrongReads != 0) {
        std::cerr << "FAIL prefetch invalidation: reached=" << reached << " next=" << next << " stale reads=" << wrongReads << '\n';
        return 1;
    }
    std::cout << "1 prefetch boundary check passed\n";
}
