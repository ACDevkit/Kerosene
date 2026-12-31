// KERO Radio. Only the script thread changes the programme and volume.
// The worker owns its live clock and decoder. The native audio callback never waits.
#pragma once
#include <string>
#include "kero_tags.h"
#include <vector>
#include <cstdint>
#include <cstddef>
namespace kair {
void program(std::vector<std::wstring> sorted, bool shuffle);
// Fast (default) maintains a bounded live buffer whenever the station is enabled.
// Economy only runs its decoder while listening at nonzero volume.
void fast(bool on);
void listen(bool hear, float level);
void stop();
// Terminal unload notification: no lock, wait or decoder destruction on the script thread.
void shutdown() noexcept;
bool shutdownComplete() noexcept;
// Script-thread snapshot. The serial changes only when the on-air song changes.
const std::wstring* current(double& serial, TrackTags* tags = nullptr);
struct Status {
    std::wstring path;
    TrackTags tags;
    uint64_t serial = 0, opens = 0, decoded = 0, served = 0, missing = 0;
    double position = 0;
    bool audible = false, decoding = false, fast = true;
};
Status inspect();
} // namespace kair
// count is interleaved stereo samples; returns contiguous valid stereo frames,
// rounded down to quantum. No unavailable/zero-padded tail is consumed.
extern "C" size_t kr_fill_pcm(unsigned stream, int16_t* output, size_t count, size_t quantum = 1) noexcept;
extern "C" uint64_t kr_pcm_epoch() noexcept;
