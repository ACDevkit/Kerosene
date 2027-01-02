// KERO Radio. The station owns a real-time programme, independent of reception.
// Tuning changes the decoder gate only. No rebuilding of the schedule on return.
#ifdef KERO_NATIVE_RADIO
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include "kero_air.h"
#include "kero_codec.h"
#include "kero_display_text.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstring>
#include <mutex>
#include <random>
#include <utility>
namespace kair {
namespace {
using Clock = std::chrono::steady_clock;
using Samples = std::chrono::duration<Frame, std::ratio<1, rate>>;
Frame clockNow() {
    return std::chrono::duration_cast<Samples>(Clock::now().time_since_epoch()).count();
}
struct Slot {
    std::wstring path;
    Frame begin = 0, end = 0;
    TrackTags tags;
    explicit operator bool() const { return end > begin; }
};
struct Programme {
    std::vector<std::wstring> order;
    size_t index = 0;
    bool randomize = false;
    std::mt19937 gen{std::random_device{}()};
    kero_display::Romanizer romanizer;
    void replace(std::vector<std::wstring> files, bool shuffle, Slot& current) {
        order = std::move(files);
        randomize = shuffle;
        if (shuffle) std::shuffle(order.begin(), order.end(), gen);
        auto at = std::find(order.begin(), order.end(), current.path);
        if (at == order.end()) {
            current = {};
            index = 0;
            return;
        }
        if (shuffle) {
            std::iter_swap(order.begin(), at);
            index = 1;
        } else
            index = 1 + size_t(at - order.begin());
    }
    Slot pick(Frame when, const std::atomic<bool>& quit) {
        while (!order.empty() && !quit.load()) {
            if (index >= order.size()) {
                index = 0;
                if (randomize && order.size() > 1) {
                    auto last = order.back();
                    std::shuffle(order.begin(), order.end(), gen);
                    if (last == order.front()) std::swap(order.front(), order.back());
                }
            }
            const auto& file = order[index];
            Frame n = headerLength(file);
            if (n >= rate / 20 && n < 86400LL * rate) {
                ++index;
                auto tags = readTags(file);
                kero_display::prepare(tags, file, romanizer);
                if (!when) when = clockNow();
                return {file, when, when + n, std::move(tags)};
            }
            order.erase(order.begin() + index);
        }
        return {};
    }
};
constexpr Frame cap = 2 * rate;
constexpr int block = 2400;
// One bounded buffer of time-stamped PCM. The callback never opens files or waits for I/O.
struct Buffer {
    std::array<int16_t, cap * 2> data{};
    Frame first = 0, last = 0, readAt = 0;
    unsigned stream = 0;
    void reset(Frame pos = 0) {
        first = last = pos;
        resetRead();
    }
    void resetRead() { readAt = 0; stream = 0; }
    void push(const int16_t* src, int n) {
        auto slot = size_t(last % cap);
        auto a = std::min(size_t(n), size_t(cap) - slot);
        memcpy(data.data() + slot * 2, src, a * 4);
        if (a < size_t(n)) memcpy(data.data(), src + a * 2, (size_t(n) - a) * 4);
        last += n;
        first = std::max(first, last - cap);
    }
    size_t pull(unsigned id, Frame now, float scale, int16_t* dst, size_t count, size_t quantum) {
        if (!quantum || quantum > count / 2) return 0;
        Frame start = readAt;
        if (!start || stream != id || start < now - rate / 8 || start > now + rate * 3 / 4) start = now;
        start = std::max(start, first);
        if (start > now + rate * 3 / 4 || last <= start) return 0;
        const auto available = size_t(std::min<Frame>(Frame(count / 2), last - start));
        const auto n = available / quantum * quantum;
        if (!n) return 0;
        // Only consume contiguous frames that the native ring can commit. A
        // short/blocked decoder never moves the receiver into padded silence.
        for (size_t j = 0; j < n; ++j) {
            size_t i = size_t((start + Frame(j)) % cap) * 2;
            dst[j * 2] = int16_t(data[i] * scale);
            dst[j * 2 + 1] = int16_t(data[i + 1] * scale);
        }
        stream = id;
        readAt = start + Frame(n);
        return n;
    }
};
struct Radio {
    std::mutex lock;
    HANDLE changed = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    HMODULE module = nullptr;
    bool workerStarted = false;
    std::atomic<bool> workerComplete{true};
    std::atomic<bool> shutdownSignaled{false};
    std::atomic<bool> quit{false}, open{false}, decodingWanted{false};
    std::atomic<uint64_t> outputEpoch{1};
    std::atomic<uint64_t> revision{0};
    std::vector<std::wstring> pending;
    bool dirty = false, reconciling = false, shuffle = false, resetProgramme = false, enabled = false, fast = true;
    uint64_t gate = 0;
    float level = 0;
    Buffer fifo;
    Status status;
    Frame start = 0;
    // Under the script mutex: a receiver transition invalidates only what has
    // been queued for output. Fast mode keeps the decoder and rolling PCM.
    void newOutput() { fifo.resetRead(); ++outputEpoch; }
    void updateDecoder() {
        bool want = enabled && (fast || open.load());
        if (decodingWanted.exchange(want) != want) {
            ++gate;
            fifo.reset();
            wake();
        }
    }
    void publish(const Slot& slot) {
        start = slot.begin;
        status.path = slot.path;
        status.tags = slot.tags;
        status.serial = ++revision;
    }
    void publishIfNew(const Slot& slot) {
        if (start != slot.begin || status.path != slot.path) publish(slot);
    }
    void wake() { if (changed) SetEvent(changed); }
    static DWORD WINAPI threadMain(void* param) {
        auto& r = *static_cast<Radio*>(param);
        const HMODULE self = r.module;
        try { r.run(); }
        catch (...) {
            {
                std::lock_guard<std::mutex> g(r.lock);
                r.open = false;
                r.decodingWanted = false;
                r.newOutput();
                r.status.decoding = false;
                r.fifo.reset();
                r.publish({});
            }
            // Fail closed until plugin reload rather than launch a second
            // worker that might race this thread's module/event cleanup.
            while (!r.quit.load()) WaitForSingleObject(r.changed, INFINITE);
        }
        // The script's unload callback never waits for this thread. Release
        // our module reference only after decoder/MF/COM destruction is done.
        if (r.quit.load()) {
            while (!r.shutdownSignaled.load()) Sleep(0);
            CloseHandle(r.changed);
            r.changed = nullptr;
        }
        r.workerComplete = true;
        if (self != GetModuleHandleW(nullptr)) FreeLibraryAndExitThread(self, 0);
        return 0; // the standalone test executable cannot be unloaded
    }
    bool startWorker() {
        if (workerStarted) return true;
        if (!changed || quit.load() || !GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
                reinterpret_cast<LPCWSTR>(&threadMain), &module)) return false;
        workerStarted = true;
        workerComplete = false;
        if (HANDLE t = CreateThread(nullptr, 0, threadMain, this, 0, nullptr)) {
            CloseHandle(t);
            return true;
        }
        workerStarted = false;
        workerComplete = true;
        FreeLibrary(module);
        return false;
    }
    void run() {
        MediaSystem media;
        Programme sequence;
        Slot live, future;
        std::unique_ptr<Decoder> decoder;
        std::array<int16_t, block * 2> pcm{};
        Frame decodeSlot = -1;
        Frame unavailableSlot = -1;
        uint64_t observed = 0;
        std::unique_lock<std::mutex> g(lock);
        auto abandon = [&] {
            decodeSlot = -1;
            unavailableSlot = -1;
            if (decoder) {
                g.unlock();
                decoder.reset();
                g.lock();
            }
            status.decoding = false;
        };
        auto announce = [&](Frame at) {
            g.unlock();
            auto upcoming = sequence.pick(at, quit);
            g.lock();
            return upcoming;
        };
        auto sleepTo = [&](Frame to) {
            const auto delta = std::max<Frame>(0, to - clockNow());
            const DWORD ms = DWORD(std::min<Frame>((delta * 1000 + rate - 1) / rate, INFINITE - 1));
            g.unlock();
            WaitForSingleObject(changed, ms);
            g.lock();
        };
        auto sleepUntilWork = [&] {
            g.unlock();
            WaitForSingleObject(changed, INFINITE);
            g.lock();
        };
        while (!quit.load()) {
            if (dirty) {
                reconciling = true;
                auto fresh = std::move(pending);
                bool mix = shuffle;
                dirty = false;
                if (resetProgramme) {
                    resetProgramme = false;
                    live = future = {};
                    abandon();
                    fifo.reset();
                }
                g.unlock();
                sequence.replace(std::move(fresh), mix, live);
                g.lock();
                future = {};
                if (!live) {
                    abandon();
                    fifo.reset();
                    live = announce(0);
                } else if (fifo.last >= live.end) {
                    // The discarded future may have opened its decoder at this
                    // exact boundary, before writing even one sample. Its start
                    // timestamp can equal the new future's, but its file cannot.
                    fifo.last = live.end;
                    abandon();
                }
                // A concurrent edit can defer the announcement after picking a
                // slot. Reconcile it now, but do not change a published serial.
                if (!dirty && !quit.load()) publishIfNew(live);
                reconciling = false;
                continue;
            }
            if (!live) {
                sleepUntilWork();
                continue;
            }
            // This deadline runs even when the car is off or another station is selected.
            // Neither tuning handler can choose or advance a song.
            Frame now = clockNow();
            if (now >= live.end) {
                auto at = live.end;
                live = future ? std::move(future) : announce(at);
                future = {};
                if (!live) {
                    abandon();
                    fifo.reset();
                } else if (unavailableSlot >= 0 && fifo.last < live.begin) {
                    // A missing/failed decoder must not hold up the next slot.
                    abandon();
                    fifo.reset(std::max(clockNow(), live.begin));
                }
                if (!dirty && !quit.load()) publishIfNew(live);
                continue;
            }
            if (observed != gate) {
                observed = gate;
                abandon();
                fifo.reset(clockNow());
                continue;
            }
            if (!decodingWanted.load()) {
                sleepTo(live.end);
                continue;
            }
            if (unavailableSlot >= 0 && (unavailableSlot == live.begin || (future && unavailableSlot == future.begin))) {
                sleepTo(live.end);
                continue;
            }
            if (!fifo.last || fifo.last < now - rate / 4) {
                abandon();
                fifo.reset(clockNow());
                continue;
            }
            if (fifo.last >= now + rate) {
                sleepTo(std::min(live.end, fifo.last - 3 * rate / 4));
                continue;
            }
            if (fifo.last >= live.end && !future) {
                future = announce(live.end);
                if (!future && !quit.load()) sleepTo(live.end);
                continue;
            }
            const Slot& src = fifo.last < live.end ? live : future;
            if (fifo.last >= src.end) {
                sleepTo(live.end);
                continue;
            }
            if (decodeSlot != src.begin) {
                abandon();
                if (gate != observed || !decodingWanted.load() || dirty || quit.load()) continue;
                decodeSlot = src.begin;
                Frame offset = std::max<Frame>(0, fifo.last - src.begin);
                ++status.opens;
                status.decoding = true;
                g.unlock();
                decoder = Decoder::open(src.path, offset);
                g.lock();
                if (!decoder) {
                    status.decoding = false;
                    unavailableSlot = src.begin;
                }
                continue;
            }
            int requested = int(std::min<Frame>(block, src.end - fifo.last));
            g.unlock();
            int got = decoder && decodingWanted.load() ? decoder->read(pcm.data(), requested) : 0;
            got = std::clamp(got, 0, requested);
            g.lock();
            status.decoded += got;
            if (gate != observed || dirty || quit.load() || !decodingWanted.load()) {
                // read() consumed samples which never reached fifo. A retained
                // slot must reopen at fifo.last, not skip the discarded block.
                abandon();
                continue;
            }
            if (got) fifo.push(pcm.data(), got);
            if (!got) {
                // A failed/ended decoder does not fabricate a full FIFO of
                // valid silence. Keep any already buffered real samples and
                // let the clock advance to the next slot without repeated I/O.
                const Frame failedSlot = src.begin;
                abandon();
                if (gate != observed || dirty || quit.load()) continue;
                unavailableSlot = failedSlot;
            }
        }
        abandon();
    }
};
// Shut down explicitly in ViceHook's unload callback, never join during DLL detach.
std::atomic<Radio*> ready{nullptr};
Radio& radio() {
    static auto* r = [] { auto* made = new Radio; ready.store(made, std::memory_order_release); return made; }();
    return *r;
}
} // namespace
void program(std::vector<std::wstring> sorted, bool shuffle) {
    if (sorted.empty()) {
        stop();
        return;
    }
    auto& r = radio();
    std::lock_guard<std::mutex> g(r.lock);
    if (r.quit.load()) return;
    r.dirty = true;
    r.pending = std::move(sorted);
    r.shuffle = shuffle;
    r.enabled = true;
    r.newOutput();
    r.updateDecoder();
    if (r.startWorker()) r.wake();
}
void fast(bool on) {
    auto& r = radio();
    if (r.quit.load()) return;
    std::lock_guard<std::mutex> g(r.lock);
    if (r.quit.load() || r.fast == on) return;
    r.fast = on;
    r.updateDecoder();
}
void listen(bool hear, float level) {
    auto& r = radio();
    if (r.quit.load()) return;
    std::lock_guard<std::mutex> g(r.lock);
    if (r.quit.load()) return;
    const bool audible = r.enabled && hear && level > 0;
    const float gain = audible ? std::min(level, 1.0f) : 0.0f;
    const bool wasAudible = r.open.exchange(audible);
    if (r.level != gain || wasAudible != audible) {
        r.level = gain;
        r.newOutput();
    }
    r.updateDecoder();
}
void stop() {
    auto& r = radio();
    if (r.quit.load()) return;
    std::lock_guard<std::mutex> g(r.lock);
    r.enabled = false;
    r.open = false;
    r.decodingWanted = false;
    r.newOutput();
    r.pending.clear();
    r.dirty = r.resetProgramme = true;
    const bool decoding = r.status.decoding;
    r.status = {};
    r.status.decoding = decoding; // remains true until the in-flight decoder actually closes
    r.publish({});
    r.fifo.reset();
    ++r.gate;
    r.level = 0;
    r.wake();
}
void shutdown() noexcept {
    auto& r = radio();
    if (r.quit.exchange(true)) return;
    r.open = false;
    r.decodingWanted = false;
    ++r.outputEpoch;
    r.wake();
    r.shutdownSignaled = true;
    if (!r.workerStarted && r.changed) {
        CloseHandle(r.changed);
        r.changed = nullptr;
    }
}
bool shutdownComplete() noexcept {
    const auto& r = radio();
    return r.quit.load() && r.workerComplete.load();
}
Status inspect() {
    auto& r = radio();
    std::lock_guard<std::mutex> g(r.lock);
    auto s = r.status;
    s.audible = r.open.load();
    s.fast = r.fast;
    s.position = r.start ? double(clockNow() - r.start) / rate : 0;
    return s;
}
const std::wstring* current(double& serial, TrackTags* tags) {
    static std::wstring file;
    static TrackTags snapshot;
    static uint64_t seen = 0;
    auto& r = radio();
    if (r.revision.load() != seen) {
        std::lock_guard<std::mutex> g(r.lock);
        seen = r.status.serial;
        file = r.status.path;
        snapshot = r.status.tags;
    }
    serial = double(seen);
    if (tags) *tags = snapshot;
    return file.empty() ? nullptr : &file;
}
size_t supply(unsigned stream, int16_t* dst, size_t count, size_t quantum) noexcept {
    if (!count) return 0;
    memset(dst, 0, count * sizeof(int16_t));
    auto* current = ready.load(std::memory_order_acquire);
    if (!current) return 0; // source callback never initializes the station
    auto& r = *current;
    if (!r.open.load()) return 0;
    std::unique_lock<std::mutex> g(r.lock, std::try_to_lock);
    if (!g || !r.open.load() || r.dirty || r.reconciling || r.quit.load()) return 0;
    auto n = r.fifo.pull(stream, clockNow(), r.level, dst, count, quantum);
    r.status.served += n;
    r.status.missing += count / 2 - n;
    return n;
}
uint64_t outputEpoch() noexcept {
    const auto* r = ready.load(std::memory_order_acquire);
    return r ? r->outputEpoch.load() : 0;
}
} // namespace kair
extern "C" size_t kr_fill_pcm(unsigned stream, int16_t* output, size_t count, size_t quantum) noexcept {
    return output ? kair::supply(stream, output, count, quantum) : 0;
}
extern "C" uint64_t kr_pcm_epoch() noexcept { return kair::outputEpoch(); }
#endif
