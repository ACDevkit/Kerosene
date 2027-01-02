#pragma once
// KERO native radio metadata uses the game's own font library. Its EFIGS
// faces contain Latin/Cyrillic, but not Han, Kana, Hangul or Bopomofo.
// This is a display-only, per-field fallback; do not touch the files/tags.
#include <windows.h>
#include "kero_tags.h"
#include <cstdint>
#include <algorithm>
#include <cwchar>
#include <string>
#include <string_view>
#include <vector>
#include <utility>

namespace kero_display {
constexpr uint32_t languageHash(std::string_view words) {
    uint32_t hash = 0;
    for (unsigned char c : words) {
        hash += c;
        hash += hash << 10;
        hash ^= hash >> 6;
    }
    hash += hash << 3;
    hash ^= hash >> 11;
    hash += hash << 15;
    return hash;
}
static_assert(languageHash("ru") == 0xCF079985u, "observed Russian game language hash");
inline bool efigs(uint32_t language) {
    // GET_CURRENT_LANGUAGE returns joaat of the active game locale, not
    // Kerosene's menu language or Windows locale. Unknown IDs fail soft.
    for (auto name : {"en", "en-us", "en-gb", "fr", "fr-fr", "de", "de-de", "it", "it-it",
        "es", "es-es", "es-mx", "es-la", "pt", "pt-pt", "pt-br", "pl", "pl-pl", "ru", "ru-ru", "tr", "tr-tr"})
        if (language == languageHash(name)) return true;
    return false;
}
inline bool in(uint32_t c, uint32_t first, uint32_t last) { return c >= first && c <= last; }
inline bool cjk(uint32_t c) {
    return in(c, 0x1100, 0x11ff) || in(c, 0x2e80, 0x2fff) || in(c, 0x3000, 0x303f) ||
        in(c, 0x3040, 0x312f) || in(c, 0x3130, 0x318f) || in(c, 0x31a0, 0x31ff) ||
        in(c, 0x3400, 0x9fff) || in(c, 0xa960, 0xa97f) || in(c, 0xac00, 0xd7ff) ||
        in(c, 0xf900, 0xfaff) || in(c, 0xff01, 0xff9f) || in(c, 0x1aff0, 0x1b2ff) ||
        in(c, 0x20000, 0x323af);
}
inline uint32_t next(std::wstring_view s, size_t& pos) {
    const uint32_t first = static_cast<uint16_t>(s[pos++]);
    if (in(first, 0xd800, 0xdbff) && pos < s.size() && in(static_cast<uint16_t>(s[pos]), 0xdc00, 0xdfff))
        return 0x10000 + ((first - 0xd800) << 10) + (static_cast<uint16_t>(s[pos++]) - 0xdc00);
    return first;
}
inline std::wstring escaped(uint32_t c) {
    wchar_t text[16]{};
    // Not all characters have a reading in an installed ICU version.
    // Explicit codepoints are less misleading than guessing or a blank label.
    std::swprintf(text, sizeof(text) / sizeof(*text), L"U+%04X", static_cast<unsigned>(c));
    return text;
}
inline wchar_t punctuation(uint32_t c) {
    if (in(c, 0xff01, 0xff5e)) return static_cast<wchar_t>(c - 0xfee0);
    switch (c) {
    case 0x3000: return L' ';
    case 0x3001: return L',';
    case 0x3002: return L'.';
    case 0x3008: case 0x300a: return L'<';
    case 0x3009: case 0x300b: return L'>';
    case 0x300c: case 0x300d: case 0x300e: case 0x300f: return L'"';
    case 0x3010: case 0x3014: return L'[';
    case 0x3011: case 0x3015: return L']';
    case 0x30fb: case 0xff65: return L' ';
    default: return 0;
    }
}
// Windows 10/11 include ICU. Resolve its stable, unsuffixed API only from
// System32, not the current directory and not a mod's DLL search path. No
// distribution dependency, no file writes, bounded buffers, owned handle.
class Romanizer {
    using Open = void* (__cdecl*)(const wchar_t*, int32_t, int32_t, const wchar_t*, int32_t, void*, int32_t*);
    using Transform = void (__cdecl*)(const void*, wchar_t*, int32_t*, int32_t, int32_t, int32_t*, int32_t*);
    using Close = void (__cdecl*)(void*);
    HMODULE module_ = nullptr;
    void* instance_ = nullptr;
    Transform transform_ = nullptr;
    Close close_ = nullptr;
    bool attempted_ = false;
    void start() {
        attempted_ = true;
        module_ = LoadLibraryExW(L"icu.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!module_) return;
        // Casting via void* avoids MSVC's function-pointer conversion warning.
        const auto open = reinterpret_cast<Open>(reinterpret_cast<void*>(GetProcAddress(module_, "utrans_openU")));
        transform_ = reinterpret_cast<Transform>(reinterpret_cast<void*>(GetProcAddress(module_, "utrans_transUChars")));
        close_ = reinterpret_cast<Close>(reinterpret_cast<void*>(GetProcAddress(module_, "utrans_close")));
        if (!open || !transform_ || !close_) return;
        int32_t status = 0;
        instance_ = open(L"Any-Latin; Latin-ASCII", -1, 0, nullptr, 0, nullptr, &status);
        if (status > 0 && instance_) { close_(instance_); instance_ = nullptr; }
    }
public:
    Romanizer() = default;
    Romanizer(const Romanizer&) = delete;
    Romanizer& operator=(const Romanizer&) = delete;
    ~Romanizer() { if (instance_) close_(instance_); if (module_) FreeLibrary(module_); }
    std::wstring operator()(std::wstring_view source) {
        if (source.empty() || source.size() > 1024) return {};
        if (!attempted_) start();
        if (!instance_) return {};
        std::vector<wchar_t> text(8192, L'\0');
        std::copy(source.begin(), source.end(), text.begin());
        int32_t length = static_cast<int32_t>(source.size()), limit = length, status = 0;
        transform_(instance_, text.data(), &length, static_cast<int32_t>(text.size()), 0, &limit, &status);
        if (status > 0 || length <= 0 || length >= static_cast<int32_t>(text.size()) || limit != length) return {};
        return std::wstring(text.data(), static_cast<size_t>(length));
    }
};
// Only unsupported CJK spans go through Any-Latin. Passing a whole mixed
// field through it would also transliterate perfectly renderable Cyrillic.
// Injecting a failure here lets tests prove the no-ICU path without changing
// the workstation's system libraries.
template<class Convert>
std::wstring fallback(std::wstring_view input, uint32_t language, Convert&& convert) {
    if (!efigs(language)) return std::wstring(input);
    std::wstring out;
    for (size_t pos = 0; pos < input.size();) {
        const size_t start = pos;
        uint32_t c = next(input, pos);
        if (!cjk(c)) { out.append(input.substr(start, pos - start)); continue; }
        if (const auto p = punctuation(c)) { out.push_back(p); continue; }
        // Preserve the longest same-script span for contextual romanization.
        while (pos < input.size()) {
            size_t end = pos;
            c = next(input, end);
            if (!cjk(c) || punctuation(c)) break;
            pos = end;
        }
        const auto original = input.substr(start, pos - start);
        auto converted = convert(original);
        if (converted.empty() || converted.find_first_not_of(L" \t\r\n") == std::wstring::npos)
            converted.assign(original);
        for (size_t i = 0; i < converted.size();) {
            const uint32_t scalar = next(converted, i);
            if (scalar >= 0x20 && scalar <= 0x7e) out.push_back(static_cast<wchar_t>(scalar));
            else if (const auto p = punctuation(scalar)) out.push_back(p);
            else { if (!out.empty() && out.back() != L' ') out.push_back(L' '); out += escaped(scalar); if (i < converted.size()) out.push_back(L' '); }
        }
    }
    return out;
}
inline std::wstring display(std::wstring_view input, uint32_t language) {
    if (!efigs(language)) return std::wstring(input);
    Romanizer converter;
    return fallback(input, language, converter);
}
struct SongText {
    std::wstring title, artist;
};
inline SongText describe(const std::wstring& path) {
    std::wstring file = path.substr(path.find_last_of(L"/\\") + 1);
    const size_t ext = file.find_last_of(L'.');
    if (ext != std::wstring::npos && ext) file.resize(ext);
    for (wchar_t& c : file)
        if (c < 32 || c == 127) c = L' ';
    const size_t at = file.find(L" - ");
    if (at == std::wstring::npos || !at || at + 3 >= file.size()) return {file, {}};
    std::wstring title = file.substr(at + 3);
    const size_t number = title.find_first_not_of(L"0123456789");
    if (number >= 1 && number <= 3 && title.compare(number, 2, L". ") == 0 && title.size() > number + 2) title.erase(0, number + 2);
    // Drop technical suffixes only. Preserve e.g. "(Live)" and "(Radio Edit)".
    for (const wchar_t* tech : {L" (300kbit.ru)", L" (СBR ", L" (CBR ", L" (VBR "}) {
        size_t pos = title.find(tech);
        if (pos == std::wstring::npos || !pos) continue;
        const size_t genre = title.rfind(L" ( ", pos);
        if (genre != std::wstring::npos && genre && title[pos - 1] == L')') pos = genre;
        title.resize(pos);
    }
    return {std::move(title), file.substr(0, at)};
}

// On the audio programme worker, outside its shared mutex. Keep this data
// tied to the same slot as the raw tags so a transition never reuses names
// from the preceding song. The UC library is opened lazily once per worker,
// never by the gameplay/UI thread or a decoder callback.
inline void prepare(kair::TrackTags& tags, const std::wstring& path, Romanizer& romanizer) {
    auto words = describe(path);
    if (!tags.title.empty()) words.title = tags.title;
    if (!tags.artist.empty()) words.artist = tags.artist;
    constexpr auto latinFont = languageHash("en");
    const auto t = fallback(words.title, latinFont, romanizer);
    const auto a = fallback(words.artist, latinFont, romanizer);
    tags.efigsTitle = t != words.title ? t : std::wstring{};
    tags.efigsArtist = a != words.artist ? a : std::wstring{};
}
} // namespace kero_display
