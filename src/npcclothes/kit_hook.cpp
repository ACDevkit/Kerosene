#include "kit_hook.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cstring>
#include <iterator>
#include <safetyhook.hpp>

namespace kitHook {
namespace {
constexpr uintptr_t kFind = 0x65FB0;  // (u8 body, u32 item) -> its definition in the store of the kits in use, or null
SafetyHookInline g_hook;
std::atomic<const Entry*> g_entries{nullptr};
int g_count = 0;
std::atomic<uint32_t> g_answered{0};

// The game's unlock list: whether an item is on it, and its flags (1 new, 2 unlocked, 4 visible, 8 for sale). The shops and the
// transactions behind them ask it. The list itself is saved with the game, so the pieces are never put in it, only answered for.
constexpr uintptr_t kUnlocks = 0xA922F90, kListed = 0x15003E0, kFlags = 0x93E950;
SafetyHookInline g_listedHook, g_flagsHook;
uintptr_t g_unlocks = 0;
// every piece, sorted: some have their definition in the game's own kits, so they aren't among the entries
std::atomic<const uint32_t*> g_pieces{nullptr};
int g_pieceCount = 0;
bool ours(void* list, uint32_t item) {
    const uint32_t* p = g_pieces.load(std::memory_order_acquire);
    return p && item && list == *reinterpret_cast<void**>(g_unlocks) && std::binary_search(p, p + g_pieceCount, item);
}
uint8_t listedDetour(void* list, uint32_t item, uint8_t any) {
    const uint8_t own = g_listedHook.call<uint8_t>(list, item, any);
    return own ? own : uint8_t(ours(list, item));
}
uint8_t* flagsDetour(void* list, uint32_t item) {
    static thread_local uint8_t s_flags[8];
    uint8_t* own = g_flagsHook.call<uint8_t*>(list, item);
    if (!ours(list, item)) return own;
    s_flags[0] = uint8_t((own ? *own : 0) | 2 | 4 | 8);  // some are on the list, but hidden
    return s_flags;
}

// The game's text lookup: (file handle, key, the key is final, a reference to keep) -> its entry, or null. An entry is a vtable and the text.
constexpr uintptr_t kTextFind = 0x37580D0;
struct TextEntry { const void* vtable; const char* text; };
SafetyHookInline g_textHook;
std::atomic<const Text*> g_texts{nullptr};
int g_textCount = 0;
struct MenuTexts { const Text* from; const uint32_t* keys; int count; TextEntry* entries; };  // entries: English, German of each
MenuTexts g_menu[4];
std::atomic<int> g_menuSets{0};
TextEntry* g_textEntries = nullptr;  // two for each text, English then German; for good, the screen may still hold one after a reload
uint64_t textDetour(uint64_t* file, uint32_t key, uint8_t final_, void* ref) {
    const uint64_t asked = file ? *file : 0;
    const uint64_t own = g_textHook.call<uint64_t>(file, key, final_, ref);
    const Text* t = g_texts.load(std::memory_order_acquire);
    if (own || !t) return own;
    TextEntry* e = nullptr;
    const Text* end = t + g_textCount;
    const Text* at = std::lower_bound(t, end, key, [](const Text& a, uint32_t b) { return a.key < b; });
    if (at != end && at->key == key) e = g_textEntries + 2 * (at - t);
    else
        for (int s = g_menuSets.load(std::memory_order_acquire); s-- > 0 && !e;)
            for (int i = 0; i < g_menu[s].count && !e; ++i) if (g_menu[s].keys[i] == key) e = g_menu[s].entries + 2 * i;
    if (!e) return own;
    // "Hair & Tattoos" in the language the game speaks; its entry lends the vtable, and its file is the one kept in use for ours: without
    // that a page's title stays empty
    constexpr uint32_t kSample = 0x71FCF300;
    uint64_t any = 0xFFFFFFFF00000000ull;
    const auto* sample = reinterpret_cast<const TextEntry*>(g_textHook.call<uint64_t>(&any, kSample, uint8_t(1), ref));
    if (!sample || !sample->text) {
        if (file) *file = asked;
        return own;
    }
    e += strncmp(sample->text, "Frisuren", 8) == 0 ? 1 : 0;
    e->vtable = sample->vtable;
    if (file) *file = any;  // the file it was found in: a text the game only remembers by file and key counts as missing without
    return reinterpret_cast<uint64_t>(e);
}

uint64_t detour(uint64_t body, uint64_t item) {
    const uint64_t own = g_hook.call<uint64_t>(body, item);
    const Entry* e = g_entries.load(std::memory_order_acquire);
    if (own || !e || uint8_t(body) > 1) return own;
    const uint32_t id = uint32_t(item);
    const Entry* end = e + g_count;
    const Entry* at = std::lower_bound(e, end, id, [](const Entry& a, uint32_t b) { return a.item < b; });
    if (at == end || at->item != id || !(at->sides & (1u << uint8_t(body)))) return 0;
    g_answered.fetch_add(1, std::memory_order_relaxed);
    return reinterpret_cast<uint64_t>(at->definition);
}
}  // namespace

bool install(uintptr_t gameBase, const Entry* entries, int count, const uint32_t* pieces, int pieceCount) {
    if (g_hook) return true;
    auto h = safetyhook::create_inline(reinterpret_cast<void*>(gameBase + kFind), reinterpret_cast<void*>(&detour), safetyhook::InlineHook::StartDisabled);
    if (!h) return false;
    g_hook = std::move(h);
    g_count = count;
    g_entries.store(entries, std::memory_order_release);
    g_unlocks = gameBase + kUnlocks;
    g_pieceCount = pieceCount;
    g_pieces.store(pieces, std::memory_order_release);
    // each in its place before it goes on: the game may call it at once
    g_listedHook = safetyhook::create_inline(reinterpret_cast<void*>(gameBase + kListed), reinterpret_cast<void*>(&listedDetour), safetyhook::InlineHook::StartDisabled);
    if (g_listedHook && !g_listedHook.enable()) g_listedHook = {};
    g_flagsHook = safetyhook::create_inline(reinterpret_cast<void*>(gameBase + kFlags), reinterpret_cast<void*>(&flagsDetour), safetyhook::InlineHook::StartDisabled);
    if (g_flagsHook && !g_flagsHook.enable()) g_flagsHook = {};
    return bool(g_hook.enable());
}
bool addTexts(uintptr_t gameBase, const Text* texts, int count) {
    if (g_textHook || count <= 0) return bool(g_textHook);
    g_textEntries = static_cast<TextEntry*>(VirtualAlloc(nullptr, sizeof(TextEntry) * 2 * size_t(count), MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
    if (!g_textEntries) return false;
    for (int i = 0; i < count; ++i) {
        g_textEntries[2 * i] = {nullptr, texts[i].en};
        g_textEntries[2 * i + 1] = {nullptr, texts[i].de};
    }
    auto h = safetyhook::create_inline(reinterpret_cast<void*>(gameBase + kTextFind), reinterpret_cast<void*>(&textDetour), safetyhook::InlineHook::StartDisabled);
    if (!h) return false;
    g_textHook = std::move(h);
    g_textCount = count;
    g_texts.store(texts, std::memory_order_release);
    return bool(g_textHook.enable());
}
bool addMenuTexts(const Text* texts, int count) {
    if (!g_textHook) return false;
    const int sets = g_menuSets;
    for (int s = 0; s < sets; ++s) if (g_menu[s].from == texts) return true;
    if (sets == int(std::size(g_menu))) return false;
    size_t size = size_t(count) * (sizeof(TextEntry) * 2 + 4);
    for (int i = 0; i < count; ++i) size += strlen(texts[i].en) + strlen(texts[i].de) + 2;
    auto* e = static_cast<TextEntry*>(VirtualAlloc(nullptr, size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));  // for good, as above
    if (!e) return false;
    auto* keys = reinterpret_cast<uint32_t*>(e + 2 * count);
    char* s = reinterpret_cast<char*>(keys + count);
    const auto put = [&s](const char* t) { char* at = s; const size_t n = strlen(t) + 1; memcpy(at, t, n); s += n; return at; };
    for (int i = 0; i < count; ++i) {
        keys[i] = texts[i].key;
        e[2 * i] = {nullptr, put(texts[i].en)};
        e[2 * i + 1] = {nullptr, put(texts[i].de)};
    }
    g_menu[sets] = {texts, keys, count, e};
    g_menuSets.store(sets + 1, std::memory_order_release);
    return true;
}
void remove() {
    g_menuSets = 0;
    g_texts = nullptr;
    g_textHook = {};
    g_entries = nullptr;
    g_pieces = nullptr;
    g_listedHook = {};
    g_flagsHook = {};
    g_hook = {};
}
bool forSale() { return g_listedHook && g_flagsHook; }
uint32_t answered() { return g_answered.load(); }
}  // namespace kitHook
