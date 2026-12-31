// Kerosene - which NPC a piece outside the lists was copied off (npc_kits.ini), for wardrobe.cpp and tests/npc_outfits_test.cpp.
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace npckits {

// Seconds one of the models not asked yet may take, so that the last one still gets its turn.
inline double kitShare(double most, double left, size_t models) { return models ? std::min(most, left / double(models)) : 0; }

// npc_kits.ini: pieces no list has, copied off an NPC, and the models of those NPCs (item=model key, the likeliest first). A file that can't be read is
// tried again and never written over; what couldn't be written stays due. Ini: util::Ini.
template <class Ini> class NpcKits {
    std::map<uint32_t, std::vector<uint64_t>> kits;  // the likeliest first
    static void add(std::vector<uint64_t>& to, uint64_t model) {
        if (to.size() < 4 && std::find(to.begin(), to.end(), model) == to.end()) to.push_back(model);
    }
    bool read = false, due = false;
    double again = 0;
    bool load(const std::wstring& path, double now, bool atOnce) {
        if (read) return true;
        if (!atOnce && now < again) return false;
        Ini ini;
        if (!ini.load(path) && ini.unread()) { again = now + 2; return false; }
        for (const auto& kv : ini.kv) {
            const uint32_t item = uint32_t(strtoul(kv.first.c_str(), nullptr, 16));
            const char* at = kv.second.c_str();
            for (char* end = nullptr; item; at = end + 1) {
                const uint64_t model = strtoull(at, &end, 16);
                if (model) add(kits[item], model);  // behind what was noted since
                if (end == at || *end != ',') break;
            }
        }
        return read = true;
    }
public:
    uint64_t find(uint32_t item, const std::wstring& path, double now) {
        load(path, now, false);
        const auto it = kits.find(item);
        return it == kits.end() || it->second.empty() ? 0 : it->second.front();
    }
    std::vector<uint64_t> all(uint32_t item, const std::wstring& path, double now) {
        load(path, now, false);
        const auto it = kits.find(item);
        return it == kits.end() ? std::vector<uint64_t>{} : it->second;
    }
    // Seen on this model, or its kit had it: first from now on. The others stay, an NPC can wear a piece of another's kit.
    void note(uint32_t item, uint64_t model) {
        if (!item || !model) return;
        std::vector<uint64_t>& v = kits[item];
        if (!v.empty() && v.front() == model) return;
        std::vector<uint64_t> to{model};
        for (uint64_t m : v) add(to, m);
        v = std::move(to), due = true;
    }
    bool unsaved() const { return due; }
    bool save(const std::wstring& path, double now) {  // true: nothing is due (any more)
        if (!due) return true;
        if (!load(path, now, true)) return false;
        Ini ini;
        for (const auto& [item, models] : kits) {
            char k[16], v[24];
            snprintf(k, sizeof k, "%08X", item);
            std::string list;
            for (uint64_t m : models) snprintf(v, sizeof v, "%s%016llX", list.empty() ? "" : ",", (unsigned long long)m), list += v;
            ini.set(k, list);
        }
        if (ini.save(path, "# Kerosene: pieces copied off NPCs and the ped models whose kit may have them (item=model key, the likeliest first)\n")) due = false;
        return !due;
    }
};

}  // namespace npckits
