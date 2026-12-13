// The current Spawner has no object list. Browse local images only, with no game calls.
#include "core.h"

namespace ui {
namespace {
const std::vector<std::string>& propNames() {
    static const auto names = [] {
        std::vector<std::string> files;
        const std::wstring root = util::moduleDir() + L"VicePreviews\\props\\";
        WIN32_FIND_DATAW fd{};
        HANDLE h = FindFirstFileW((root + L"*").c_str(), &fd);
        if (h == INVALID_HANDLE_VALUE) return files;
        do {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
            std::string name = util::lower(util::toUtf8(fd.cFileName));
            const auto dot = name.rfind('.');
            if (dot == std::string::npos || (name.substr(dot) != ".webp" && name.substr(dot) != ".png")) continue;
            name.resize(dot);
            if (!previews::key(previews::Kind::Prop, name).empty()) files.push_back(std::move(name));
        } while (FindNextFileW(h, &fd));
        FindClose(h);
        std::sort(files.begin(), files.end());
        files.erase(std::unique(files.begin(), files.end()), files.end());
        return files;
    }();
    return names;
}

void buildPropPage(Menu& m) {
    static int page = 1;
    constexpr int perPage = 80;
    const auto& names = propNames();
    std::vector<size_t> hits;
    const std::string query = util::lower(m.filter);
    for (size_t i = 0; i < names.size(); ++i)
        if (names[i].find(query) != std::string::npos) hits.push_back(i);
    m.action("Search...", "Filter the preview files by model name.", [] {
        const int id = currentMenu();
        textInput("Search props", get(id).filter, [id](const std::string& s) {
            get(id).filter = util::trim(s);
            page = 1;
            refresh();
        });
    });
    if (!query.empty()) m.action("Clear Search", "Show all preview files.", [] {
        get(currentMenu()).filter.clear();
        page = 1;
        refresh();
    });
    if (hits.empty()) { m.info("No matches", "Try a different model name."); return; }
    const int pages = (int(hits.size()) + perPage - 1) / perPage;
    page = std::min(page, pages);
    if (pages > 1) m.integer("Page", &page, 1, pages, 1, "%d", util::fmt("%d pages", pages), refresh).noSave();
    const int start = (page - 1) * perPage;
    for (int i = start; i < std::min(start + perPage, int(hits.size())); ++i) {
        const auto& name = names[hits[i]];
        m.info(name, "Local preview only.").preview(previews::Kind::Prop, name);
    }
}
}  // namespace

void addPropPreviews(int spawner) {
    const auto path = util::moduleDir() + L"VicePreviews\\props";
    DWORD attr = GetFileAttributesW(path.c_str());
    if (attr == INVALID_FILE_ATTRIBUTES || !(attr & FILE_ATTRIBUTE_DIRECTORY)) return;
    const int id = create("Prop Previews");
    get(id).remember = false;
    get(id).rebuild = buildPropPage;
    get(spawner).link("Prop Previews", id, "Browse local prop images without spawning objects.");
}
}  // namespace ui
