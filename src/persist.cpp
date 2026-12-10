// Kerosene - remembered options.
//
// A menu option calls persist::bind() once, while its menu is built: the value saved last time (settings.ini in
// <mods>\Kerosene\) is put into the variable right then, and the variable is watched from then on. Once a second,
// if any watched value changed, they are all written back to settings.ini (other keys in that file are kept).
// Everything bound here is re-applied by its module's tick, so a value read at startup takes effect by itself.
#include "kerosene.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace persist {
namespace {

struct Item {
    std::string key;
    bool* b = nullptr;
    int* i = nullptr;
    float* f = nullptr;
    std::string last;
};
std::vector<Item> g_items;
util::Ini g_saved;  // the file as it was at startup
bool g_read = false;
double g_next = 0;

std::wstring path() { return util::dataDir() + L"settings.ini"; }

std::string text(const Item& it) {
    if (it.b) return *it.b ? "1" : "0";
    if (it.i) return util::fmt("%d", *it.i);
    return util::fmt("%.3f", *it.f);
}

const util::Ini& saved() {
    if (!g_read) { g_saved.load(path()); g_read = true; }
    return g_saved;
}

bool has(const std::string& key) { return saved().get(key, "\x01") != "\x01"; }

void watch(Item it) {
    it.last = text(it);
    for (Item& o : g_items)
        if (o.key == it.key) { o = it; return; }  // a menu built twice keeps one entry
    g_items.push_back(it);
}

}  // namespace

void bind(const char* key, bool& v) {
    if (has(key)) v = saved().geti(key, v ? 1 : 0) != 0;
    Item it; it.key = key; it.b = &v; watch(it);
}

void bind(const char* key, int& v, int lo, int hi) {
    if (has(key)) v = std::max(lo, std::min(hi, saved().geti(key, v)));
    Item it; it.key = key; it.i = &v; watch(it);
}

void bind(const char* key, float& v, float lo, float hi) {
    if (has(key)) {
        const float x = saved().getf(key, v);
        if (std::isfinite(x)) v = std::max(lo, std::min(hi, x));
    }
    Item it; it.key = key; it.f = &v; watch(it);
}

void tick(double now) {
    if (now < g_next) return;
    g_next = now + 1.0;
    bool dirty = false;
    for (Item& it : g_items) {
        const std::string t = text(it);
        if (t != it.last) { it.last = t; dirty = true; }
    }
    if (!dirty) return;
    util::Ini ini;
    ini.load(path());  // keep the keys other modules store here
    for (const Item& it : g_items) ini.set(it.key, it.last);
    ini.save(path(), settingsm::header());  // the same comment block the menu settings write
}

}  // namespace persist
