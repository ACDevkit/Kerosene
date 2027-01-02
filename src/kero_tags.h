#pragma once
#include <string>
namespace kair {
// Values from file tags only. Empty fields fall back to the filename in the UI.
struct TrackTags {
    std::wstring title, artist;
    // Worker-prepared display-only alternative for the EFIGS stock font.
    // Empty means the original (or filename fallback) is renderable.
    std::wstring efigsTitle{}, efigsArtist{};
};
}
