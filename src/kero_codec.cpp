// KERO Radio. File metadata and decode operations run only on the station worker.
#if defined(KERO_NATIVE_RADIO)
// Compile the decoder in release mode without the debug assertion dialog and source paths.
#ifndef NDEBUG
#define NDEBUG
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN
#include "kero_codec.h"
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <wrl/client.h>
#include <shobjidl.h>
#include <propkey.h>
#include <propvarutil.h>
#include <vector>
#include <algorithm>
#include <cstring>
#include <cstdio>
#define MA_NO_DEVICE_IO
#define MA_NO_RESOURCE_MANAGER
#define MA_NO_ENGINE
#define MA_NO_GENERATION
#define MA_NO_NODE_GRAPH
#define MA_NO_ENCODING
#define MINIAUDIO_IMPLEMENTATION
#pragma warning(push, 0)
#include "deps/miniaudio.h"
#pragma warning(pop)
#pragma comment(lib, "mfreadwrite.lib")
#pragma comment(lib, "mfplat.lib")
#pragma comment(lib, "mfuuid.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "propsys.lib")

namespace kair {
using Microsoft::WRL::ComPtr;
MediaSystem::MediaSystem() {
    com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
    if (com) mf = SUCCEEDED(MFStartup(MF_VERSION, MFSTARTUP_LITE));
}
MediaSystem::~MediaSystem() {
    if (mf) MFShutdown();
    if (com) CoUninitialize();
}
namespace {
using Byte = unsigned char;
uint32_t be(const Byte* b) {
    return uint32_t(b[0]) << 24 | uint32_t(b[1]) << 16 | uint32_t(b[2]) << 8 | b[3];
}
Frame frames(Frame n, unsigned hz) {
    return hz > 0 && n > 0 && n < (1LL << 40) ? (n * rate + hz - 1) / hz : 0;
}
bool ext(const std::wstring& f, const wchar_t* type) {
    auto dot = wcsrchr(f.c_str(), L'.');
    return dot && !_wcsicmp(dot, type);
}
// Metering, including silent song changes, uses only compressed frame headers.
// No call to a decoder, resampler or sound device in this path.
Frame musicHeader(FILE* in) {
    Byte lead[10] = {};
    if (fread(lead, 1, 10, in) != 10) return 0;
    int64_t start = 0;
    if (!memcmp(lead, "ID3", 3)) {
        for (int i = 6; i < 10; i++)
            start = start * 128 + (lead[i] & 127);
        start += 10 + (lead[3] == 4 && (lead[5] & 16) ? 10 : 0);
    }
    if (_fseeki64(in, start, SEEK_SET)) return 0;
    Byte head[42];
    if (fread(head, 1, sizeof head, in) != sizeof head) return 0;
    if (!memcmp(head, "fLaC", 4) && !(head[4] & 127)) {
        return frames((Frame(head[21] & 15) << 32) | be(head + 22), be(head + 18) >> 12);
    }
    if (_fseeki64(in, start, SEEK_SET)) return 0;
    std::vector<Byte> buf(64 * 1024);
    size_t have = fread(buf.data(), 1, buf.size(), in);
    int freeBytes = 0, firstSize = 0;
    const int first = ma_dr_mp3d_find_frame(buf.data(), static_cast<int>(have), &freeBytes, &firstSize);
    if (first < 0 || firstSize < 4 || size_t(first) + firstSize > have) return 0;
    const Byte* hdr = buf.data() + first;
    const unsigned hz = ma_dr_mp3_hdr_sample_rate_hz(hdr), per = ma_dr_mp3_hdr_frame_samples(hdr);
    if (!hz || !per) return 0;
    // Xing and Info store the number of frames. Honour gapless encoder delay/padding.
    int i = 4 + ((hdr[1] & 1) ? 0 : 2) + ((hdr[3] >> 6) == 3 ? ((hdr[1] & 8) ? 17 : 9) : ((hdr[1] & 8) ? 32 : 17));
    if (i + 12 <= firstSize && (!memcmp(hdr + i, "Xing", 4) || !memcmp(hdr + i, "Info", 4))) {
        unsigned bits = be(hdr + i + 4);
        if (bits & 1) {
            auto count = be(hdr + i + 8);
            i += 12 + ((bits & 2) ? 4 : 0) + ((bits & 4) ? 100 : 0) + ((bits & 8) ? 4 : 0);
            Frame cut = 0;
            if (i + 36 <= firstSize && hdr[i]) {
                const auto* p = hdr + i + 21;
                cut = ((p[0] << 4) | (p[1] >> 4)) + 529 + std::max(0, (((p[1] & 15) << 8) | p[2]) - 529);
            }
            if (count > 0) return frames(Frame(count) * per - cut, hz);
        }
    }
    // Untagged MP3: count MPEG frame headers, never expand the samples.
    Frame total = 0;
    size_t pos = size_t(first);
    for (;;) {
        if (have - pos < 4096 && !feof(in)) {
            have -= pos;
            memmove(buf.data(), buf.data() + pos, have);
            pos = 0;
            size_t got = fread(buf.data() + have, 1, buf.size() - have, in);
            have += got;
            if (!got && ferror(in)) return 0;
        }
        if (pos + 4 > have) break;
        const Byte* h = buf.data() + pos;
        if (!ma_dr_mp3_hdr_valid(h) || ma_dr_mp3_hdr_sample_rate_hz(h) != hz) break;
        int n = ma_dr_mp3_hdr_frame_bytes(h, freeBytes) + ma_dr_mp3_hdr_padding(h);
        if (n < 4 || pos + size_t(n) > have) break;
        total += ma_dr_mp3_hdr_frame_samples(h);
        pos += n;
    }
    return frames(total, hz);
}
struct Mini final : Decoder {
    ma_decoder dec{};
    bool up = false;
    ~Mini() override {
        if (up) ma_decoder_uninit(&dec);
    }
    bool start(const std::wstring& path, Frame offset) {
        auto cfg = ma_decoder_config_init(ma_format_s16, 2, rate);
        up = ma_decoder_init_file_w(path.c_str(), &cfg, &dec) == MA_SUCCESS;
        // Align the resampler on a whole centisecond. Decode at most 479 extra
        // frames to preserve the same phase as uninterrupted 44.1/48 kHz playback.
        if (!up || !offset) return up;
        const Frame aligned = offset - offset % 480;
        if (aligned && ma_decoder_seek_to_pcm_frame(&dec, aligned) != MA_SUCCESS) return false;
        int16_t scratch[480 * 2];
        const int skip = static_cast<int>(offset - aligned);
        return !skip || read(scratch, skip) == skip;
    }
    int read(int16_t* dst, int n) override {
        ma_uint64 got = 0;
        ma_decoder_read_pcm_frames(&dec, dst, n, &got);
        return (int)got;
    }
};
constexpr DWORD audio = MF_SOURCE_READER_FIRST_AUDIO_STREAM;
// Keep the Windows codecs for other formats supported by Kerosene (WMA/AAC/M4A).
struct Windows final : Decoder {
    ComPtr<IMFSourceReader> source;
    std::vector<int16_t> pcm;
    size_t next = 0;
    bool done = false;
    Frame begin = 0;
    bool start(const std::wstring& path, Frame offset) {
        ComPtr<IMFMediaType> out;
        if (FAILED(MFCreateSourceReaderFromURL(path.c_str(), nullptr, &source)) ||
            FAILED(source->SetStreamSelection(MF_SOURCE_READER_ALL_STREAMS, FALSE)) ||
            FAILED(source->SetStreamSelection(audio, TRUE)) || FAILED(MFCreateMediaType(&out)) ||
            FAILED(out->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio)) || FAILED(out->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM)) ||
            FAILED(out->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16)) || FAILED(out->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, 2)) ||
            FAILED(out->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, rate)) ||
            FAILED(source->SetCurrentMediaType(audio, nullptr, out.Get())))
            return false;
        begin = offset;
        PROPVARIANT pos = {};
        pos.vt = VT_I8;
        pos.hVal.QuadPart = offset * 10000000 / rate;
        return !offset || SUCCEEDED(source->SetCurrentPosition(GUID_NULL, pos));
    }
    int read(int16_t* dst, int n) override {
        int got = 0;
        for (int loop = 0; got < n && loop < 256; ++loop) {
            if (next < pcm.size()) {
                int copy = std::min(n - got, int((pcm.size() - next) / 2));
                memcpy(dst + got * 2, pcm.data() + next, copy * 4);
                next += copy * 2;
                got += copy;
                continue;
            }
            if (done) break;
            DWORD flags = 0;
            LONGLONG stamp = 0;
            ComPtr<IMFSample> s;
            if (FAILED(source->ReadSample(audio, 0, nullptr, &flags, &stamp, &s))) break;
            done = (flags & MF_SOURCE_READERF_ENDOFSTREAM) != 0;
            if (!s) continue;
            ComPtr<IMFMediaBuffer> b;
            if (FAILED(s->ConvertToContiguousBuffer(&b))) break;
            DWORD len = 0;
            BYTE* data = nullptr;
            if (FAILED(b->GetCurrentLength(&len)) || len > 16 * 1024 * 1024) break;
            pcm.resize((len / 4) * 2);
            if (FAILED(b->Lock(&data, nullptr, nullptr))) break;
            if (!pcm.empty()) memcpy(pcm.data(), data, pcm.size() * 2);
            b->Unlock();
            next = size_t(std::clamp<Frame>(begin - stamp * rate / 10000000, 0, pcm.size() / 2)) * 2;
            if (next < pcm.size()) begin = 0;
        }
        return got;
    }
};
} // namespace
TrackTags readTags(const std::wstring& path) {
    // Use the property's native file handler, not display-name fallbacks.
    // This executes on the programme worker with COM already initialized.
    ComPtr<IPropertyStore> store;
    if (FAILED(SHGetPropertyStoreFromParsingName(path.c_str(), nullptr,
            GPS_HANDLERPROPERTIESONLY, IID_PPV_ARGS(&store)))) return {};
    auto read = [&](REFPROPERTYKEY key) {
        PROPVARIANT value = {};
        std::wstring result;
        if (SUCCEEDED(store->GetValue(key, &value))) {
            PWSTR text = nullptr;
            if (SUCCEEDED(PropVariantToStringAlloc(value, &text)) && text) {
                result = text;
                CoTaskMemFree(text);
            }
        }
        PropVariantClear(&value);
        auto first = result.find_first_not_of(L" \t\r\n");
        if (first == std::wstring::npos) return std::wstring{};
        auto last = result.find_last_not_of(L" \t\r\n");
        return result.substr(first, std::min<size_t>(last - first + 1, 1024));
    };
    return {read(PKEY_Title), read(PKEY_Music_Artist)};
}
Frame headerLength(const std::wstring& path) {
    if (ext(path, L".flac") || ext(path, L".mp3")) {
        auto* fp = _wfsopen(path.c_str(), L"rb", _SH_DENYNO);
        if (!fp) return 0;
        std::unique_ptr<FILE, decltype(&fclose)> holder(fp, &fclose);
        return musicHeader(fp);
    }
    ComPtr<IMFSourceReader> r;
    PROPVARIANT dur = {};
    if (FAILED(MFCreateSourceReaderFromURL(path.c_str(), nullptr, &r))) return 0;
    if (FAILED(r->GetPresentationAttribute(MF_SOURCE_READER_MEDIASOURCE, MF_PD_DURATION, &dur))) return 0;
    Frame n = dur.vt == VT_UI8 ? static_cast<Frame>(dur.uhVal.QuadPart) : 0;
    PropVariantClear(&dur);
    return n > 0 && n < 86400LL * 10000000 ? n * rate / 10000000 : 0;
}
std::unique_ptr<Decoder> Decoder::open(const std::wstring& path, Frame offset) {
    if (ext(path, L".flac") || ext(path, L".mp3") || ext(path, L".wav")) {
        auto m = std::make_unique<Mini>();
        if (m->start(path, std::max<Frame>(offset, 0))) return m;
        return {};
    }
    auto win = std::make_unique<Windows>();
    if (win->start(path, offset)) return win;
    return {};
}
} // namespace kair
#endif
