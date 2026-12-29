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
    bool audible = false, decoding = false;
};
Status inspect();
} // namespace kair
extern "C" void kr_fill_pcm(unsigned stream, int16_t* output, size_t count) noexcept;
