// KERO Radio. These fields are published to the current native radio track.
#pragma once
#include "kerosene.h"
#include "radio_songs.h"
#include <utility>

extern "C" int kr_song(const char*, const char*);
extern "C" int kr_pump();
namespace native_track {
struct SongText {
    std::string title, artist;
};
inline SongText describe(const std::wstring& path) {
    std::wstring file = path.substr(path.find_last_of(L"/\\") + 1);
    const size_t ext = file.find_last_of(L'.');
    if (ext != std::wstring::npos && ext) file.resize(ext);
    for (wchar_t& c : file)
        if (c < 32 || c == 127) c = L' ';
    const size_t at = file.find(L" - ");
    if (at == std::wstring::npos || !at || at + 3 >= file.size()) return {util::toUtf8(file), {}};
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
    return {util::toUtf8(title), util::toUtf8(file.substr(0, at))};
}

struct State {
    double last = -1;
    double retry = 0;
    double refresh = 0;
    bool available = false;
    bool pending = false;
    void tick(double now) {
        if (now >= refresh) {
            available = kr_pump() != 0;
            refresh = now + (available ? 0.25 : 1.0);
            if (!available) pending = true;
        }
        double since = -1;
        kair::TrackTags tags;
        const auto* path = songs::playingKero(since, &tags);
        if (!path) since = -1;
        if (since != last) {
            last = since;
            pending = true;
            retry = 0;
        }
        if (!pending || !available || now < retry) return;
        SongText text = path ? describe(*path) : SongText{};
        if (path) {
            // Tags come from the worker snapshot for this exact live slot.
            // Use each available field independently; filenames fill missing tags.
            auto title = util::toUtf8(tags.title), artist = util::toUtf8(tags.artist);
            if (!title.empty()) text.title = std::move(title);
            if (!artist.empty()) text.artist = std::move(artist);
        }
        if (kr_song(text.title.c_str(), text.artist.c_str())) {
            pending = false;
            util::log("kero radio: native title and artist %s", path ? "published" : "cleared");
        } else {
            if (!retry) util::log("kero radio: native title not ready");
            retry = now + 1;
        }
    }
};
} // namespace native_track
