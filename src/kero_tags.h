#pragma once
#include <string>
namespace kair {
// Values from file tags only. Empty fields fall back to the filename in the UI.
struct TrackTags { std::wstring title, artist; };
}
