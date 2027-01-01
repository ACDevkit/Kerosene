// Kerosene - Reveal Places data and stored-list helpers (src/place_reveal.h): ids, parsing, formatting and pruning.
#include "../src/place_reveal.h"

#include <cstdio>
#include <set>
#include <sstream>
#include <string>
#include <vector>

static int g_pass = 0, g_fail = 0;
static void check(bool ok, const char* what) {
    if (ok) ++g_pass;
    else ++g_fail, std::printf("FAIL  %s\n", what);
}

int main() {
    using namespace place_reveal_data;
    check(kPlaceCount == 992, "992 place ids");
    const std::set<uint32_t> uniq(kPlaceIds, kPlaceIds + kPlaceCount);
    check(uniq.size() == kPlaceCount, "all place ids are unique");
    bool nonzero = true;
    for (const uint32_t id : kPlaceIds) nonzero = nonzero && id != 0;
    check(nonzero, "no zero place ids");
    check(uniq.count(0x7FC09FACu) && uniq.count(0xAE66D898u), "gang hideout ids are present");
    check(uniq.count(0x03AA7058u) && uniq.count(0x0179139Du) && uniq.count(0x02AC6134u) && uniq.count(0x0F8EECB0u),
          "bank, jewelry, convenience and loan robbery ids are present");

    const std::vector<std::string> raw = {
        "# a comment line",
        "7fc09fac deadbeef",
        "  DEADBEEF  0  zzz 123456789 7FC09FAC 00000001 # trailing comment",
    };
    const std::vector<uint32_t> ids = parseStored(raw);
    check(ids.size() == 3 && ids[0] == 0x7FC09FACu && ids[1] == 0xDEADBEEFu && ids[2] == 1u,
          "parseStored reads hex ids, skips comments, zero, invalid and out-of-range tokens, and drops duplicates");

    const std::string formatted = formatStored(ids);
    std::vector<std::string> lines;
    std::istringstream in(formatted);
    for (std::string line; std::getline(in, line);) lines.push_back(line);
    const std::vector<uint32_t> again = parseStored(lines);
    check(again == ids, "formatStored round-trips through parseStored");
    check(formatted.find("# Kerosene revealed places") == 0 && formatted.find("7fc09fac\n") != std::string::npos,
          "formatStored writes a comment header and lower-case hex ids");

    std::vector<uint32_t> stored = {1u, 2u};
    addStored(stored, {2u, 3u, 4u});
    check(stored == std::vector<uint32_t>({1u, 2u, 3u, 4u}), "addStored appends only new ids");

    check(pruneStored({1u, 2u, 3u}, {2u, 4u}, true) == std::vector<uint32_t>({1u, 3u}),
          "pruneStored after show drops the ones that did not take");
    check(pruneStored({1u, 2u, 3u}, {2u, 4u}, false) == std::vector<uint32_t>({2u}),
          "pruneStored after undo keeps the ones still shown");

    std::printf("%d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
