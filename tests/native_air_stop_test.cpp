// An I/O stall must not make an unload/disable block the game's script thread.
#include "kero_air.h"
#include "kero_codec.h"
#include <atomic>
#include <array>
#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <iostream>
#include <mutex>
#include <thread>
using namespace std::chrono_literals;
namespace {
std::mutex lock;
std::condition_variable event;
bool opened = false, release = false;
std::atomic<bool> destroyed{false};
struct FixtureDecoder : kair::Decoder {
    ~FixtureDecoder() override { destroyed = true; }
    int read(int16_t*, int) override { return 0; }
};
}
namespace kair {
MediaSystem::MediaSystem() = default;
MediaSystem::~MediaSystem() = default;
Frame headerLength(const std::wstring&) { return 30 * rate; }
TrackTags readTags(const std::wstring&) { return {}; }
std::unique_ptr<Decoder> Decoder::open(const std::wstring&, Frame) {
    std::unique_lock<std::mutex> g(lock);
    opened = true;
    event.notify_one();
    event.wait(g, [] { return release; });
    return std::make_unique<FixtureDecoder>();
}
}
int main() {
    using namespace kair;
    program({L"test"}, false);
    listen(true, 1);
    bool reached;
    {
        std::unique_lock<std::mutex> g(lock);
        reached = event.wait_for(g, 3s, [] { return opened; });
    }
    std::array<int16_t, 512> pcm;
    pcm.fill(42);
    const bool noFabricatedPcm = kr_fill_pcm(1, pcm.data(), pcm.size(), 256) == 0 &&
        std::all_of(pcm.begin(), pcm.end(), [](auto n) { return n == 0; });
    // Release even if stop blocks, so a regression reports failure rather than hanging.
    std::thread releaseIo([] {
        std::this_thread::sleep_for(300ms);
        { std::lock_guard<std::mutex> g(lock); release = true; }
        event.notify_one();
    });
    auto start = std::chrono::steady_clock::now();
    stop();
    auto elapsed = std::chrono::steady_clock::now() - start;
    bool silent = !inspect().audible && inspect().path.empty();
    bool pendingClose = inspect().decoding && !destroyed;
    releaseIo.join();
    for (int i = 0; i < 100 && !destroyed; ++i) std::this_thread::sleep_for(10ms);
    shutdown();
    for (int i = 0; i < 100 && !shutdownComplete(); ++i) std::this_thread::sleep_for(10ms);
    if (!shutdownComplete()) return 1;
    if (!reached || !noFabricatedPcm || elapsed >= 150ms || !silent || !pendingClose || !destroyed) {
        std::cerr << "FAIL nonblocking stop, reached=" << reached << " ms=" << std::chrono::duration_cast<std::chrono::milliseconds>(elapsed).count() << " silent=" << silent << " decoder destroyed=" << destroyed << '\n';
        return 1;
    }
    std::cout << "1 nonblocking stop check passed\n";
}
