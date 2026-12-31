// Reproduce playlist edits while a retained slot is announced or decoded.
#include "kero_air.h"
#include "kero_codec.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <iostream>
#include <mutex>
#include <thread>
using namespace std::chrono_literals;
namespace {
std::mutex barrier;
std::condition_variable changed;
bool publication = false, entered = false, released = false;
int reads = 0;
kair::Frame first = -1, second = -1;
void stall(std::unique_lock<std::mutex>& lock) {
    entered = true;
    changed.notify_all();
    changed.wait(lock, [] { return released; });
}
struct FixtureDecoder : kair::Decoder {
    kair::Frame next;
    explicit FixtureDecoder(kair::Frame offset) : next(offset) {}
    int read(int16_t* dst, int frames) override {
        std::unique_lock<std::mutex> lock(barrier);
        if (++reads == 1) { first = next; stall(lock); }
        else if (reads == 2) { second = next; changed.notify_all(); }
        std::fill_n(dst, 2 * frames, int16_t(1000));
        next += frames;
        return frames;
    }
};
}
namespace kair {
MediaSystem::MediaSystem() = default;
MediaSystem::~MediaSystem() = default;
Frame headerLength(const std::wstring&) {
    std::unique_lock<std::mutex> lock(barrier);
    if (publication && !entered) stall(lock);
    return 30 * rate;
}
TrackTags readTags(const std::wstring&) { return {}; }
std::unique_ptr<Decoder> Decoder::open(const std::wstring&, Frame offset) {
    return std::make_unique<FixtureDecoder>(offset);
}
}
int main(int argc, char** argv) {
    using namespace kair;
    if (argc != 2) return 2;
    publication = std::strcmp(argv[1], "announce") == 0;
    program({L"a"}, false);
    if (!publication) listen(true, 1);
    bool reached;
    {
        std::unique_lock<std::mutex> lock(barrier);
        reached = changed.wait_for(lock, 3s, [] { return entered; });
    }
    program({L"a", L"b"}, false);
    std::array<int16_t,512> pcm;
    pcm.fill(42);
    const bool noOldPcm = kr_fill_pcm(1, pcm.data(), pcm.size(), 256) == 0 &&
        std::all_of(pcm.begin(), pcm.end(), [](auto n) { return n == 0; });
    { std::lock_guard<std::mutex> lock(barrier); released = true; }
    changed.notify_all();
    bool ok = false;
    if (publication) {
        for (int i = 0; i < 100; ++i) {
            auto s = inspect();
            if (s.path == L"a" && s.serial != 0) { ok = true; break; }
            std::this_thread::sleep_for(5ms);
        }
        auto before = inspect().serial;
        program({L"a", L"b"}, true);
        std::this_thread::sleep_for(100ms);
        ok &= inspect().serial == before;
    } else {
        std::unique_lock<std::mutex> lock(barrier);
        ok = changed.wait_for(lock, 3s, [] { return reads >= 2; }) && first == second;
        if (!ok) std::cerr << "discarded block offsets: " << first << " -> " << second << '\n';
    }
    stop(); shutdown();
    for (int i = 0; i < 100 && !shutdownComplete(); ++i) std::this_thread::sleep_for(10ms);
    if (!reached || !noOldPcm || !ok || !shutdownComplete()) {
        std::cerr << "FAIL playlist edit during " << argv[1] << '\n'; return 1;
    }
    std::cout << "1 playlist edit during " << argv[1] << " passed\n";
}
