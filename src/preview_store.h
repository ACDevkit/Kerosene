#pragma once
#include <algorithm>
#include <cwctype>
#include <string>

namespace vpreview {
// A directory found through an open file can point into pack\<layer> rather than the
// game root (#308). Try the main UI dictionary first, then check other candidates.
template<class Accept>
std::wstring storeUnder(std::wstring dir, const Accept& accept) {
    std::replace(dir.begin(), dir.end(), L'/', L'\\');
    while (!dir.empty() && (dir.back() == L'\\' || dir.back() == L'"')) dir.pop_back();
    const auto at = [&](size_t n) {
        return dir.substr(0, n) + L"\\data\\ttdb\\ui\\ttdb_ui.ttpf";
    };
    std::wstring lower = dir;
    for (auto& c : lower) c = std::towlower(c);
    const size_t root = lower.rfind(L"\\pack\\");
    if (root != std::wstring::npos) {
        const auto main = at(root);
        if (accept(main)) return main;
    }
    for (int up = 0; up < 5 && !dir.empty(); ++up) {
        if (dir.size() != root) {
            const auto file = at(dir.size());
            if (accept(file)) return file;
        }
        const size_t cut = dir.rfind(L'\\');
        if (cut == std::wstring::npos) break;
        dir.resize(cut);
    }
    return {};
}
}  // namespace vpreview
