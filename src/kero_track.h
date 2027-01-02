// KERO Radio. These fields are published to the current native radio track.
#pragma once
#include "kerosene.h"
#include "radio_songs.h"
#include "kero_display_text.h"
#include <utility>

extern "C" int kr_song(const char*, const char*);
extern "C" int kr_pump();
namespace native_track {

struct State {
    double last = -1;
    double retry = 0;
    double refresh = 0;
    bool available = false;
    bool pending = false;
    uint32_t language = 0;
    double languageRefresh = 0;
    template<class Language>
    void tick(double now, Language getLanguage) {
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
            languageRefresh = 0;
        }
        if (path && available && now >= languageRefresh) {
            const uint32_t currentLanguage = getLanguage();
            if (currentLanguage && language != currentLanguage) {
                language = currentLanguage;
                pending = true;
                retry = 0;
            }
            languageRefresh = now + 2.0;
        }
        if (!pending || !available || now < retry) return;
        auto text = path ? kero_display::describe(*path) : kero_display::SongText{};
        if (path) {
            // Tags come from the worker snapshot for this exact live slot.
            // Use each available field independently; filenames fill missing tags.
            if (!tags.title.empty()) text.title = std::move(tags.title);
            if (!tags.artist.empty()) text.artist = std::move(tags.artist);
            if (kero_display::efigs(language)) {
                if (!tags.efigsTitle.empty()) text.title = std::move(tags.efigsTitle);
                if (!tags.efigsArtist.empty()) text.artist = std::move(tags.efigsArtist);
            }
        }
        const auto title = util::toUtf8(text.title);
        const auto artist = util::toUtf8(text.artist);
        if (kr_song(title.c_str(), artist.c_str())) {
            pending = false;
            util::log("kero radio: native title and artist %s", path ? "published" : "cleared");
        } else {
            if (!retry) util::log("kero radio: native title not ready");
            retry = now + 1;
        }
    }
};
} // namespace native_track
