#include "kero_air.h"
#include "kero_codec.h"
#include "kero_gain.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <iostream>
#include <thread>
using namespace std::chrono_literals;
namespace {
std::atomic<int> liveDecoders{0}, peakDecoders{0};
struct Fixture : kair::Decoder {
    kair::Frame offset;
    int base;
    explicit Fixture(kair::Frame pos, wchar_t file) : offset(pos), base(file == L'b' ? 10000 : file == L'c' ? 20000 : 1000) {
        const int n = ++liveDecoders;
        peakDecoders.store(std::max(peakDecoders.load(), n));
    }
    ~Fixture() override { --liveDecoders; }
    int read(int16_t* dst, int n) override {
        for (int i = 0; i < n; ++i) {
            dst[2*i] = int16_t(base + (offset+i)/480);
            dst[2*i+1] = -dst[2*i];
        }
        offset += n;
        return n;
    }
};
}
namespace kair {
MediaSystem::MediaSystem() = default;
MediaSystem::~MediaSystem() = default;
Frame headerLength(const std::wstring& file) { return (file == L"a" ? 30 : 2) * rate; }
TrackTags readTags(const std::wstring& file) { return {file + L" title", file + L" artist"}; }
std::unique_ptr<Decoder> Decoder::open(const std::wstring& file, Frame offset) {
    return std::make_unique<Fixture>(offset, file.front());
}
}
int main() {
    using namespace kair;
    int passed=0, failed=0;
    auto check=[&](bool ok,const char* why){if(ok) ++passed; else {++failed; std::cerr<<"FAIL "<<why<<'\n';}};
    auto wait=[](auto pred,int ms=1000){for(int i=0;i<ms;i+=5){if(pred())return true;std::this_thread::sleep_for(5ms);}return false;};
    std::array<int16_t,512> pcm{};
    pcm.fill(42);
    check(kr_fill_pcm(0,pcm.data(),pcm.size(),256)==0 && pcm.front()==0, "source before programme returns no valid data");
    program({L"a"}, false);
    check(wait([]{return inspect().decoded>=rate;}),"default fast mode primes PCM while untuned");
    auto before=inspect();
    auto epoch=kr_pcm_epoch();
    pcm.fill(42); check(kr_fill_pcm(1,pcm.data(),pcm.size(),256)==0,"untuned return count is zero");
    check(std::all_of(pcm.begin(),pcm.end(),[](auto n){return n==0;}),"prewarming has no audible samples");
    listen(true,1);
    auto served=inspect().served;
    check(kr_fill_pcm(2,pcm.data(),pcm.size()-2,256)==0 && inspect().served==served,
          "partial mixer block consumes no programme frames");
    check(kr_fill_pcm(2,pcm.data(),pcm.size(),256)==256 && pcm.front()>=1000 && pcm[1]==-pcm[0],
          "first callback after tuning carries a complete live PCM block");
    check(kr_pcm_epoch()!=epoch,"tune changes receiver epoch");
    listen(false,1);
    std::this_thread::sleep_for(80ms);
    check(inspect().opens==before.opens && inspect().decoding,"retune does not close or reopen primed decoder");
    listen(true,1);
    check(kr_fill_pcm(3,pcm.data(),pcm.size(),256)==256 && pcm.front()>=1000 && pcm[1]==-pcm[0],
          "first callback on return carries already-running programme");
    const auto firstReturn = pcm.front();
    for (unsigned stream=4;stream<44;++stream) {
        listen(false,1);
        check(kr_fill_pcm(stream,pcm.data(),pcm.size(),256)==0 && pcm.front()==0,"rapid away is silent");
        listen(true,1);
        check(kr_fill_pcm(stream,pcm.data(),pcm.size(),256)==256 && pcm[0]>=firstReturn && pcm[1]==-pcm[0],
              "rapid return starts at current live clock, not prior stream cursor");
    }
    listen(false,1);
    std::this_thread::sleep_for(1250ms);
    check(inspect().opens==before.opens && inspect().serial==before.serial, "long away keeps one decoder and programme");
    listen(true,1);
    check(kr_fill_pcm(45,pcm.data(),pcm.size(),256)==256 && pcm[0]>firstReturn+100,
          "long return is later in same live slot");
    listen(true,0);
    const auto mute=inspect();
    check(kr_fill_pcm(45,pcm.data(),pcm.size(),256)==0 && pcm.front()==0,"muted fast receiver outputs no samples");
    check(wait([&]{return inspect().decoded>mute.decoded;},600) && inspect().opens==before.opens,
          "muted fast mode still prebuffers without reopening");
    listen(true,1);
    check(kr_fill_pcm(46,pcm.data(),pcm.size(),256)==256,"unmute is primed");
    // Same live PCM played at the user-facing calibrated slider positions.
    const int raw = pcm.front();
    const auto volumeBefore = inspect();
    listen(true,kero_gain::native(1.0f).pcm);
    auto gotNominal = wait([&]{return kr_fill_pcm(46,pcm.data(),pcm.size(),256)==256;},80);
    const int nominal = pcm.front();
    listen(true,kero_gain::native(2.0f).pcm);
    auto gotBoost = wait([&]{return kr_fill_pcm(46,pcm.data(),pcm.size(),256)==256;},80);
    const int boost = pcm.front();
    check(gotNominal && std::abs(nominal - raw*0.425f)<12, "100% has calibrated PCM amplitude");
    check(gotBoost && std::abs(boost - raw)<12 && pcm[1]==-pcm[0] && std::abs(boost*std::pow(10.f,kero_gain::native(2.0f).mixerDb/20.f)-2*raw)<24, "200% keeps PCM at unity and supplies a separate +6 dB mixer boost");
    check(inspect().opens==volumeBefore.opens && inspect().serial==volumeBefore.serial, "volume change does not reopen decoder or restart programme");
    listen(false,1);
    fast(false);
    check(wait([]{return !inspect().decoding;}),"economy closes decoder while untuned");
    auto economy=inspect();
    std::this_thread::sleep_for(150ms);
    check(inspect().decoded==economy.decoded && !inspect().fast,"economy is dormant");
    fast(true);
    check(wait([&]{return inspect().decoded>=economy.decoded+rate;}),"returning to fast primes again");
    listen(true,1);
    check(kr_fill_pcm(47,pcm.data(),pcm.size(),256)==256 && inspect().fast,"fast/economy transition preserves first callback");
    program({}, false);
    check(kr_fill_pcm(47,pcm.data(),pcm.size(),256)==0 && inspect().path.empty(),"empty/disabled station invalidates output");
    check(wait([]{return !inspect().decoding;}),"disabled station closes decoder even in fast mode");
    program({L"b", L"c"}, false);
    check(wait([]{return inspect().path==L"b" && inspect().decoded>=rate;}),"new fast programme primes next file");
    listen(true,1);
    check(kr_fill_pcm(48,pcm.data(),pcm.size(),256)==256 && pcm.front()>=10000 && pcm.front()<20000,
          "first new programme block matches b");
    listen(false,1);
    check(wait([]{return inspect().path==L"c";},2800),"fast silent programme advances to c");
    double serial=0;
    TrackTags tags;
    auto* path=current(serial,&tags);
    check(path && *path==L"c" && tags.title==L"c title" && tags.artist==L"c artist","fast metadata follows new live slot");
    listen(true,1);
    // At the exact metadata/track boundary the worker may briefly hold its
    // mutex. A nonblocking callback is allowed to return zero valid frames,
    // but no callback may return b's old audio and c must be ready promptly.
    bool noStale = true;
    auto newTrack = [&] {
        const auto n = kr_fill_pcm(49,pcm.data(),pcm.size(),256);
        noStale &= n == 0 ? pcm.front() == 0 : n == 256 && pcm.front() >= 20000;
        return n == 256 && pcm.front() >= 20000;
    };
    const bool readyAfterBoundary = wait(newTrack, 80);
    check(noStale && readyAfterBoundary, "silent boundary returns current c promptly, never stale b");
    stop();
    shutdown();
    check(wait([]{return shutdownComplete();}),"worker shutdown completes");
    check(peakDecoders.load()<=1 && liveDecoders.load()==0,"bounded single decoder");
    std::cout<<passed<<" fast tuning checks, "<<failed<<" failed\n";
    return failed?1:0;
}
