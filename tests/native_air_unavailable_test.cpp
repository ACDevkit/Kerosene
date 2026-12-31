// Missing decoder data must not be treated as valid mixer silence or block
// the following live slot. The fake bad decoder cannot open; good is constant.
#include "kero_air.h"
#include "kero_codec.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <iostream>
#include <thread>
using namespace std::chrono_literals;
namespace {
std::atomic<int> badOpens{0};
struct Good : kair::Decoder {
    int read(int16_t* dst, int n) override { std::fill_n(dst, 2*n, int16_t(3210)); return n; }
};
}
namespace kair {
MediaSystem::MediaSystem() = default;
MediaSystem::~MediaSystem() = default;
Frame headerLength(const std::wstring&) { return rate; }
TrackTags readTags(const std::wstring&) { return {}; }
std::unique_ptr<Decoder> Decoder::open(const std::wstring& path, Frame) {
    if (path == L"bad") { ++badOpens; return {}; }
    return std::make_unique<Good>();
}
}
int main() {
    using namespace kair;
    auto wait=[](auto pred,int ms=1800){for(int i=0;i<ms;i+=5){if(pred())return true;std::this_thread::sleep_for(5ms);}return false;};
    std::array<int16_t,512> pcm{};
    program({L"bad", L"good"}, false);
    listen(true,1);
    bool ok=wait([]{return badOpens.load()==1;},500);
    pcm.fill(42);
    ok &= kr_fill_pcm(1,pcm.data(),pcm.size(),256)==0 && pcm.front()==0;
    std::this_thread::sleep_for(100ms);
    ok &= badOpens.load()==1 && inspect().decoded==0;
    ok &= wait([]{return inspect().path==L"good";});
    ok &= wait([&]{return kr_fill_pcm(2,pcm.data(),pcm.size(),256)==256 && pcm.front()==3210;},800);
    stop(); shutdown();
    ok &= wait([]{return shutdownComplete();});
    if(!ok){std::cerr<<"FAIL missing decoder recovery, bad opens="<<badOpens<<"\n";return 1;}
    std::cout<<"1 unavailable decoder recovery check passed\n";
}
