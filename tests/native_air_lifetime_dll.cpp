// Test DLL with a deliberately stalled decoder; no game or personal files.
#include <windows.h>
#include "kero_air.h"
#include "kero_codec.h"
namespace {
volatile LONG *entered, *released, *destroyed;
struct Dummy : kair::Decoder {
    ~Dummy() override { InterlockedExchange(destroyed, 1); }
    int read(int16_t*, int) override { return 0; }
};
}
namespace kair {
MediaSystem::MediaSystem() = default;
MediaSystem::~MediaSystem() = default;
Frame headerLength(const std::wstring&) { return 30 * rate; }
TrackTags readTags(const std::wstring&) { return {}; }
std::unique_ptr<Decoder> Decoder::open(const std::wstring&, Frame) {
    InterlockedExchange(entered, 1);
    while (!InterlockedCompareExchange(released, 0, 0)) Sleep(1);
    return std::make_unique<Dummy>();
}
}
extern "C" __declspec(dllexport) void test_start(volatile LONG* e, volatile LONG* r, volatile LONG* d) {
    entered = e; released = r; destroyed = d;
    kair::program({L"test"}, false); kair::listen(true, 1);
}
extern "C" __declspec(dllexport) void test_stop() { kair::shutdown(); }
