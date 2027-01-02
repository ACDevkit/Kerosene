// Capability-based selection for the optional native station. Never guess a layout.
#pragma once
#include <cstdint>
namespace kero_backend {
enum class Path { Standard, Native };
template<class Probe>
Path choose(bool expanded, bool buildMatches, bool radio, bool playerAudio,
            bool text, bool powerNative, Probe probe) {
    if (!expanded || !buildMatches || !radio || !playerAudio || !text || !powerNative)
        return Path::Standard;
    return probe() ? Path::Native : Path::Standard;
}
// Certain bridges report 0 for an unknown selected station. Do not overwrite
// a valid SDK station hash; consult our own registration only as a fallback.
template<class NativeCurrent>
uint32_t current(uint32_t reported, bool started, bool radioOn, NativeCurrent read) {
    return reported || !started || !radioOn ? reported : read();
}
} // namespace kero_backend
