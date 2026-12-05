// Kerosene - developer lab: a command file for testing features in a running game without a menu.
//
// Write commands to mods\Kerosene\lab.run (one per line); they run in order on the worker fiber each time
// the file changes. Results go to ViceHook.log, prefixed "lab:". Nothing here runs unless that file exists.
//
//   shot NAME            save the game window as Kerosene\lab\NAME.bmp (960 px wide)
//   key VK MS            hold a key (hex or decimal virtual-key code) for MS milliseconds
//   wait MS              wait
//   state                log the player ped, its model, position, camera position, visibility
//   create MODEL         create a ped 3 m in front (name or 0x key); logs its reference as $ped
//   become MODEL         the menu's model changer (game::setPlayerModel)
//   restore              the menu's restore (game::restoreOriginal)
//   setmodel MODEL [b]   SET_PLAYER_MODEL with the full 64-bit key, then watch the player's model
//   switch A:B [b3 b4 b5]  the change-player-ped native on an entity reference (or $ped)
//   wallet               log the story wallet (item 7C407083) as the inventory natives report it (the Player > Cash row)
//   (The memory-scan commands walletfind/walletfind2/walletset/walletset2 and statscan froze or crashed the game and are
//   gone; their code is kept in research\cash\lab_memscan_archive.cpp.txt.)
//   money [N]            cash research: log GET_PED_MONEY for you and your base ped; with N, SET_PED_MONEY then read back
//   tree ITEM [SLOT] [OUT]  write the whole inventory tree to lab\OUT (default tree.txt), so two snapshots can be diffed
//   fow HASH [R] [STEP]  Reveal Map research (N/A, research\map\NOTES.md): SET_MINIMAP_FOW_REVEAL_COORDINATE over a square
//                        of half-size R m (default 300) around you, STEP m apart (default 25), on fog map HASH (0x..., decimal
//                        or a name). 0, world, leonida and MAP_WORLD cleared nothing.
//   fowreset HASH        RESET_MINIMAP_FOW on HASH (fogs that map again, including what you explored)
#include "kerosene.h"

#ifndef _WIN32
namespace lab { void tick(double) {} }  // the simulator has no window, input or files to watch
#else
namespace lab {
namespace {
FILETIME g_stamp{};
double g_nextCheck = 0;
Ped g_lastPed;
alignas(16) uint64_t g_last[8] = {};  // the last inventory GUID found

uint64_t g_bufs[4][64];
uint64_t g_lastResult = 0;  // first result cell of the last `native` call, usable as $r in the next one

uint64_t parseU64(const std::string& s) {
    if (s.empty()) return 0;
    return strtoull(s.c_str(), nullptr, (s.size() > 2 && s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) ? 16 : 10);
}
uint64_t modelArg(const std::string& s) {
    if (s.size() > 2 && s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) return parseU64(s);
    return util::modelKey(s);
}
Entity entityArg(const std::string& s) {
    if (s == "$ped") return g_lastPed;
    if (s == "me") return game::me();
    auto c = s.find(':');
    if (c == std::string::npos) return Entity{};
    Entity e;
    e.a = strtoull(s.substr(0, c).c_str(), nullptr, 16);
    e.b = strtoull(s.substr(c + 1).c_str(), nullptr, 16);
    return e;
}

HWND g_wnd = nullptr;
BOOL CALLBACK findWnd(HWND h, LPARAM) {
    DWORD pid = 0;
    GetWindowThreadProcessId(h, &pid);
    if (pid != GetCurrentProcessId() || !IsWindowVisible(h) || GetWindow(h, GW_OWNER)) return TRUE;
    RECT r;
    GetClientRect(h, &r);
    if (r.right - r.left < 640) return TRUE;
    g_wnd = h;
    return FALSE;
}

bool saveBmp(const std::wstring& path, HDC dc, HBITMAP bmp, int w, int h) {
    BITMAPINFOHEADER bi{};
    bi.biSize = sizeof(bi);
    bi.biWidth = w;
    bi.biHeight = h;  // bottom-up
    bi.biPlanes = 1;
    bi.biBitCount = 24;
    bi.biCompression = BI_RGB;
    const int stride = ((w * 3 + 3) & ~3);
    std::vector<uint8_t> px(size_t(stride) * h);
    if (!GetDIBits(dc, bmp, 0, h, px.data(), reinterpret_cast<BITMAPINFO*>(&bi), DIB_RGB_COLORS)) return false;
    BITMAPFILEHEADER fh{};
    fh.bfType = 0x4D42;
    fh.bfOffBits = sizeof(fh) + sizeof(bi);
    fh.bfSize = DWORD(fh.bfOffBits + px.size());
    FILE* f = _wfopen(path.c_str(), L"wb");
    if (!f) return false;
    fwrite(&fh, sizeof(fh), 1, f);
    fwrite(&bi, sizeof(bi), 1, f);
    fwrite(px.data(), 1, px.size(), f);
    fclose(f);
    return true;
}

void shot(const std::string& name) {
    g_wnd = nullptr;
    EnumWindows(findWnd, 0);
    if (!g_wnd) return util::log("lab: no game window");
    RECT rc;
    GetClientRect(g_wnd, &rc);
    POINT tl{0, 0};
    ClientToScreen(g_wnd, &tl);
    const int sw = rc.right, sh = rc.bottom, dw = 960, dh = std::max(1, sh * 960 / std::max(1, sw));
    HDC screen = GetDC(nullptr);
    HDC mem = CreateCompatibleDC(screen);
    HBITMAP bmp = CreateCompatibleBitmap(screen, dw, dh);
    HGDIOBJ old = SelectObject(mem, bmp);
    SetStretchBltMode(mem, HALFTONE);
    if (GetForegroundWindow() == g_wnd) {
        StretchBlt(mem, 0, 0, dw, dh, screen, tl.x, tl.y, sw, sh, SRCCOPY | CAPTUREBLT);
    } else {
        // Covered by another window: ask DWM for the game's own surface instead of the screen.
        HDC full = CreateCompatibleDC(screen);
        HBITMAP fb = CreateCompatibleBitmap(screen, sw, sh);
        HGDIOBJ fo = SelectObject(full, fb);
        PrintWindow(g_wnd, full, PW_CLIENTONLY | 0x2 /* PW_RENDERFULLCONTENT */);
        StretchBlt(mem, 0, 0, dw, dh, full, 0, 0, sw, sh, SRCCOPY);
        SelectObject(full, fo);
        DeleteObject(fb);
        DeleteDC(full);
    }
    SelectObject(mem, old);
    CreateDirectoryW((util::dataDir() + L"lab").c_str(), nullptr);
    std::wstring path = util::dataDir() + L"lab\\" + util::toWide(name) + L".bmp";
    bool ok = saveBmp(path, mem, bmp, dw, dh);
    DeleteObject(bmp);
    DeleteDC(mem);
    ReleaseDC(nullptr, screen);
    util::log("lab: shot %s %s (%dx%d, foreground %s)", name.c_str(), ok ? "saved" : "FAILED", sw, sh,
              GetForegroundWindow() == g_wnd ? "yes" : "no");
}

bool gameForeground() {
    g_wnd = nullptr;
    EnumWindows(findWnd, 0);
    return g_wnd && GetForegroundWindow() == g_wnd;
}

void sendKey(int vk, bool up) {
    INPUT in{};
    in.type = INPUT_KEYBOARD;
    in.ki.wScan = WORD(MapVirtualKeyW(vk, MAPVK_VK_TO_VSC));
    in.ki.dwFlags = KEYEVENTF_SCANCODE | (up ? KEYEVENTF_KEYUP : 0);
    SendInput(1, &in, sizeof(INPUT));
}

void key(int vk, int ms) {
    if (!gameForeground()) return util::log("lab: key skipped (the game isn't the foreground window)");
    INPUT in[1]{};
    in[0].type = INPUT_KEYBOARD;
    in[0].ki.wScan = WORD(MapVirtualKeyW(vk, MAPVK_VK_TO_VSC));
    in[0].ki.dwFlags = KEYEVENTF_SCANCODE;
    SendInput(1, in, sizeof(INPUT));
    const double end = util::now() + ms / 1000.0;
    while (util::now() < end) WAIT(0);
    in[0].ki.dwFlags = KEYEVENTF_SCANCODE | KEYEVENTF_KEYUP;
    SendInput(1, in, sizeof(INPUT));
}

void logState(const char* tag) {
    Ped p = game::me();
    Vector3 c = game::coords(p);
    Vector3 cam = CAM::GET_GAMEPLAY_CAM_COORD();
    util::log("lab: %s player %llX:%llX model %016llX heading %.2f at (%.2f, %.2f, %.2f) cam (%.2f, %.2f, %.2f) visible %d alive %d "
              "speed %.2f",
              tag, (unsigned long long)p.a, (unsigned long long)p.b, (unsigned long long)game::modelOf(p), game::heading(p), c.x, c.y, c.z,
              cam.x, cam.y, cam.z, ENTITY::IS_ENTITY_VISIBLE(p) ? 1 : 0, ENTITY::IS_ENTITY_DEAD(p) ? 0 : 1,
              ENTITY::GET_ENTITY_SPEED(p));
}


void run(const std::vector<std::string>& lines) {
    for (const std::string& raw : lines) {
        std::string line = util::trim(raw);
        if (line.empty() || line[0] == '#') continue;
        std::vector<std::string> t;
        for (const std::string& s : util::split(line, ' '))
            if (!s.empty()) t.push_back(s);
        const std::string cmd = util::lower(t[0]);
        auto arg = [&](size_t i) { return i < t.size() ? t[i] : std::string(); };
        util::log("lab: > %s", line.c_str());
        if (cmd == "shot") shot(arg(1).empty() ? "shot" : arg(1));
        else if (cmd == "key") key(int(parseU64(arg(1))), std::max(1, int(parseU64(arg(2)))));
        else if (cmd == "wait") {
            const double end = util::now() + parseU64(arg(1)) / 1000.0;
            while (util::now() < end) WAIT(0);
        } else if (cmd == "state") logState(arg(1).empty() ? "state" : arg(1).c_str());
        else if (cmd == "pspawn") peds::spawnNamed(arg(1));  // Ped Spawner: model name or 0x key
        else if (cmd == "create") {
            uint64_t k = modelArg(arg(1));
            game::loadModel(k, 6000);
            Ped p;
            Ped m = game::me();
            bool ok = game::createPed(k, game::offset(m, 0, 3, 0), game::heading(m), &p);
            if (ok) g_lastPed = p;
            util::log("lab: create %016llX %s %llX:%llX", (unsigned long long)k, ok ? "ok" : "FAILED",
                      (unsigned long long)p.a, (unsigned long long)p.b);
        } else if (cmd == "become") {
            bool ok = game::setPlayerModel(modelArg(arg(1)));
            util::log("lab: become %s", ok ? "ok" : "FAILED");
        } else if (cmd == "restore") {
            util::log("lab: restore %s", game::restoreOriginal() ? "ok" : "FAILED");
        } else if (cmd == "setmodel") {
            uint64_t k = modelArg(arg(1));
            bool ld = game::loadModel(k, 6000);
            vh::invoke<void>(0x895CEAF912BFC7FFull, game::player(), k, arg(2) == "1" ? TRUE : FALSE);
            util::log("lab: setmodel %016llX (loaded %d) queued", (unsigned long long)k, ld ? 1 : 0);
            for (int i = 0; i < 40; ++i) {
                if (game::modelOf(game::me()) == k) {
                    util::log("lab: setmodel took effect after %d frames", i);
                    break;
                }
                WAIT(0);
            }
            logState("after setmodel");
        } else if (cmd == "switch") {
            Entity e = entityArg(arg(1));
            BOOL b3 = arg(2).empty() ? TRUE : BOOL(parseU64(arg(2)));
            BOOL b4 = BOOL(parseU64(arg(3))), b5 = BOOL(parseU64(arg(4)));
            uint64_t r = vh::invoke<uint64_t>(0x0AB768C90340657Cull, game::player(), e, b3, b4, b5);
            util::log("lab: switch to %llX:%llX -> %llu", (unsigned long long)e.a, (unsigned long long)e.b,
                      (unsigned long long)(r & 0xFF));
        } else if (cmd == "item" || cmd == "jitem") {
            std::string why;
            Ped target = game::me();
            if (cmd == "jitem") target = PERSCHAR::_GET_PERSCHAR_PED_INDEX(PERSCHAR::VI_GET_PERSISTENT_CHARACTER(0x072B3FF4u));
            bool ok = vspawn::giveItem(target, uint32_t(parseU64(arg(1))), arg(2).empty() ? 1 : int(parseU64(arg(2))), &why);
            util::log("lab: item %s %s", ok ? "ok" : "FAILED", why.c_str());
        } else if (cmd == "jgive") {
            // jgive ITEM SLOT: give Jason an item with the target slot in the block's +0x20
            std::string why;
            Ped target = PERSCHAR::_GET_PERSCHAR_PED_INDEX(PERSCHAR::VI_GET_PERSISTENT_CHARACTER(0x072B3FF4u));
            bool ok = vspawn::giveItemRaw(target, uint32_t(parseU64(arg(1))), 1ull | (0xFFFFFFFFull << 32),
                                          (0xE4DF46D5ull << 32) | uint32_t(parseU64(arg(2))), 1, &why);
            util::log("lab: jgive %s %s", ok ? "ok" : "FAILED", why.c_str());
        } else if (cmd == "impact") {
            weapons::testImpact(int(parseU64(arg(1))));
            util::log("lab: impact %s done", arg(1).c_str());
        } else if (cmd == "wgive") {
            util::log("lab: wgive -> %s", vspawn::giveItem(game::me(), uint32_t(parseU64(arg(1))), 1, nullptr) ? "ok" : "FAILED");
        } else if (cmd == "inv") {
            util::log("lab: inventory %s", weapons::inventory(arg(1).empty() ? game::me() : entityArg(arg(1))).c_str());
        } else if (cmd == "coll") {
            uint32_t c = arg(1)[0] == '0' ? uint32_t(parseU64(arg(1))) : util::joaat(arg(1).c_str());
            uint32_t r = arg(2).empty() ? util::joaat("loadout") : (arg(2)[0] == '0' ? uint32_t(parseU64(arg(2))) : util::joaat(arg(2).c_str()));
            WEAPON::_GIVE_WEAPON_COLLECTION_TO_PED(game::me(), c, r);
            util::log("lab: collection %08X reason %08X given", c, r);
        } else if (cmd == "fg") {
            const double end = util::now() + std::max<uint64_t>(1, parseU64(arg(1))) ;
            while (!gameForeground() && util::now() < end) WAIT(100);
            util::log("lab: fg %s", gameForeground() ? "yes" : "timed out");
        } else if (cmd == "scen" || cmd == "nscen") {
            Ped p = cmd == "nscen" ? g_lastPed : game::me();
            uint32_t h = arg(1)[0] == '0' ? uint32_t(parseU64(arg(1))) : util::joaat(arg(1).c_str());
            int t = arg(2).empty() ? 0 : int(strtol(arg(2).c_str(), nullptr, 10));
            TASK::TASK_START_SCENARIO_IN_PLACE_HASH(p, h, t, TRUE, 0, -1.0f, FALSE);
            for (int i = 0; i < 30; ++i) WAIT(50);
            util::log("lab: scen %08X using %d active %d task %d", h, PED::IS_PED_USING_ANY_SCENARIO(p, FALSE) ? 1 : 0,
                      TASK::IS_PED_ACTIVE_IN_SCENARIO(p, FALSE) ? 1 : 0, TASK::PED_HAS_USE_SCENARIO_TASK(p) ? 1 : 0);
        } else if (cmd == "owned") {
            // owned FILE: lines "ITEM CAT SLOT" (hex); logs every item the story character's inventory holds
            Ped p = game::basePed();
            int inv = vh::invoke<int>(0x5C09919CEC2DCB5Dull, p);
            int n = 0, k = 0;
            std::string acc;
            for (const std::string& l : util::readLines(util::dataDir() + L"lab\\" + util::toWide(arg(1)))) {
                std::vector<std::string> f = util::split(util::trim(l), ' ');
                if (f.empty() || f[0].empty()) continue;
                uint32_t it = uint32_t(strtoul(f[0].c_str(), nullptr, 16));
                int c = vh::invoke<int>(0x0368842118780FA2ull, inv, it, FALSE);
                if (c > 0) {
                    acc += util::fmt("%s:%s:%s:%d ", f[0].c_str(), f.size() > 1 ? f[1].c_str() : "", f.size() > 2 ? f[2].c_str() : "", c);
                    if (++n % 8 == 0) { util::log("lab: owned %s", acc.c_str()); acc.clear(); }
                }
                if (++k % 500 == 0) WAIT(0);
            }
            if (!acc.empty()) util::log("lab: owned %s", acc.c_str());
            util::log("lab: owned inv %d: %d of %d items", inv, n, k);
        } else if (cmd == "tree") {
            // tree ITEM [SLOT] [OUT]: find ITEM (in SLOT) anywhere, climb to the root, then write the whole inventory tree to lab\OUT (default tree.txt)
            Ped p = game::basePed();
            int inv = vh::invoke<int>(0x5C09919CEC2DCB5Dull, p);
            alignas(16) uint64_t zero[8] = {}, g[8] = {}, d[16] = {};
            if (!vh::invoke<BOOL>(0xE7A37576779202C1ull, inv, zero, uint32_t(parseU64(arg(1))), uint32_t(parseU64(arg(2).empty() ? "0" : arg(2))), g)) {
                util::log("lab: tree: item not found");
                continue;
            }
            for (int up = 0; up < 16; ++up) {
                memset(d, 0, sizeof(d));
                if (!vh::invoke<BOOL>(0x3B546F7668FF1710ull, inv, g, d, FALSE)) break;
                uint32_t par[4];
                memcpy(par, reinterpret_cast<uint8_t*>(d) + 0x14, 16);
                if (!(par[0] | par[1] | par[2] | par[3])) break;
                memset(g, 0, sizeof(g));
                memcpy(g, par, 16);
            }
            FILE* f = _wfopen((util::dataDir() + L"lab\\" + util::toWide(arg(3).empty() ? "tree.txt" : arg(3))).c_str(), L"w");
            int nodes = 0;
            std::function<void(const uint64_t*, int)> walk = [&](const uint64_t* guid, int depth) {
                alignas(16) uint64_t dd[16] = {};
                if (!vh::invoke<BOOL>(0x3B546F7668FF1710ull, inv, guid, dd, FALSE)) return;
                const uint8_t* b = reinterpret_cast<const uint8_t*>(dd);
                uint32_t item, slot, kids;
                memcpy(&item, b + 0x10, 4);
                memcpy(&slot, b + 0x24, 4);
                memcpy(&kids, b + 0x38, 4);
                if (f) fprintf(f, "%*s%08X slot %08X kids %u flags %02X %02X q %016llX guid %016llX%016llX\n", depth * 2, "", item, slot, kids, b[0x28], b[0x3c],
                                (unsigned long long)dd[6], (unsigned long long)guid[0], (unsigned long long)guid[1]);
                ++nodes;
                if (depth > 12) return;
                for (uint32_t i = 0; i < kids && i < 4096; ++i) {
                    alignas(16) uint64_t cd[16] = {};
                    if (!vh::invoke<BOOL>(0xD4C7C4BB3265B7A0ull, inv, guid, int(i), cd)) continue;
                    alignas(16) uint64_t cg[8] = {};
                    memcpy(cg, cd, 16);
                    walk(cg, depth + 1);
                }
                if (nodes % 64 == 0) WAIT(0);
            };
            walk(g, 0);
            if (f) fclose(f);
            util::log("lab: tree: %d nodes written", nodes);
        } else if (cmd == "wear") {
            // wear ITEM [0|1] [CHARSLOT] [REASON]: (un)equip a wardrobe item of the story character
            Ped p = game::basePed();
            int inv = vh::invoke<int>(0x5C09919CEC2DCB5Dull, p);
            uint32_t cslot = arg(3).empty() ? 0xD07C7F8Du : uint32_t(parseU64(arg(3)));
            alignas(16) uint64_t zero[8] = {}, chr[8] = {}, wr[8] = {}, it[8] = {};
            BOOL a = arg(3) == "root" ? TRUE : vh::invoke<BOOL>(0xE7A37576779202C1ull, inv, zero, 0x4F31C2D3u, cslot, chr);
            BOOL b = a && vh::invoke<BOOL>(0xE7A37576779202C1ull, inv, chr, 0x350BCC77u, 0x3DABBFA7u, wr);
            uint32_t item = uint32_t(parseU64(arg(1)));
            BOOL c = FALSE;
            if (b) {
                alignas(16) uint64_t wd[16] = {};
                vh::invoke<BOOL>(0x3B546F7668FF1710ull, inv, wr, wd, FALSE);
                uint32_t kids;
                memcpy(&kids, reinterpret_cast<uint8_t*>(wd) + 0x38, 4);
                for (uint32_t i = 0; i < kids && i < 4096 && !c; ++i) {
                    alignas(16) uint64_t cd[16] = {};
                    if (!vh::invoke<BOOL>(0xD4C7C4BB3265B7A0ull, inv, wr, int(i), cd)) continue;
                    uint32_t id;
                    memcpy(&id, reinterpret_cast<uint8_t*>(cd) + 0x10, 4);
                    if (id == item) { memcpy(it, cd, 16); c = TRUE; }
                }
            }
            int r = -999;
            if (c) r = vh::invoke<int>(0x7AD89F2F8CBCEE1Dull, inv, it, arg(2) == "0" ? FALSE : TRUE, uint32_t(parseU64(arg(4))));
            util::log("lab: wear %08X char %d wardrobe %d item %d -> %d", item, a ? 1 : 0, b ? 1 : 0, c ? 1 : 0, r);
        } else if (cmd == "wardrobe" || cmd == "put") {
            // wardrobe: log what the story character owns/wears.  put ITEM [0|1] [MALE] [REASON]: (un)equip an owned item
            wardrobe::Contents c;
            std::string why;
            if (!wardrobe::load(game::basePed(), &c, &why, cmd == "put" ? int(parseU64(arg(3).empty() ? "1" : arg(3))) : (arg(1).empty() ? 1 : int(parseU64(arg(1)))))) { util::log("lab: wardrobe: %s", why.c_str()); continue; }
            if (cmd == "wardrobe") {
                std::string acc;
                for (auto& o : c.items) if (o.worn) acc += util::fmt("%08X@%08X ", o.item, o.slot);
                util::log("lab: wardrobe char %08X male %d items %zu worn: %s", c.characterSlot, c.male, c.items.size(), acc.c_str());
            } else {
                uint32_t item = uint32_t(parseU64(arg(1)));
                bool done = false;
                for (auto& o : c.items)
                    if (o.item == item) {
                        int r = wardrobe::equip(c.inv, o.guid, arg(2) != "0", uint32_t(parseU64(arg(4).empty() ? "0" : arg(4))));
                        util::log("lab: put %08X slot %08X was %d -> %d", item, o.slot, o.worn ? 1 : 0, r);
                        done = true;
                        break;
                    }
                if (!done) util::log("lab: put %08X: not owned", item);
            }
        } else if (cmd == "rec") {
            // rec ITEM: raw inventory record of an item in Jason's wardrobe
            wardrobe::Contents c;
            std::string why;
            if (!wardrobe::load(game::basePed(), &c, &why, 1)) { util::log("lab: rec: %s", why.c_str()); continue; }
            for (auto& o : c.items) {
                if (o.item != uint32_t(parseU64(arg(1)))) continue;
                alignas(16) uint64_t d[16] = {};
                vh::invoke<BOOL>(0x3B546F7668FF1710ull, c.inv, o.guid, d, FALSE);
                for (int i = 0; i < 16; i += 4)
                    util::log("lab: rec +%02X %016llX %016llX %016llX %016llX", i * 8, (unsigned long long)d[i], (unsigned long long)d[i + 1],
                              (unsigned long long)d[i + 2], (unsigned long long)d[i + 3]);
            }
        } else if (cmd == "idef") {
            // idef ITEM: the item database definition's (item, variant) pairs, via the engine's lookup at rva 0x3E479A0
            using Lookup = const uint8_t* (*)(uint32_t, uint32_t);
            const auto base = reinterpret_cast<uintptr_t>(getGameBase());
            const uint8_t* d = reinterpret_cast<Lookup>(base + 0x3E479A0)(0, uint32_t(parseU64(arg(1))));
            if (!d) { util::log("lab: idef: none"); continue; }
            uint32_t n;
            memcpy(&n, d + 0x3c, 4);
            const uint32_t* e = *reinterpret_cast<const uint32_t* const*>(d + 0x40);
            std::string acc;
            for (uint32_t i = 0; i < n && i < 64; ++i) acc += util::fmt("%08X:%08X ", e[i * 2], e[i * 2 + 1]);
            util::log("lab: idef %u: %s", n, acc.c_str());
        } else if (cmd == "pmap") {
            // pmap CHAR: the persistent character record's key -> value map (record table at rva 0x78ABA10, 0x948-byte records)
            const auto base = reinterpret_cast<uintptr_t>(getGameBase());
            const uint8_t* tab = *reinterpret_cast<const uint8_t* const*>(base + 0x78ABA10);
            const uint16_t n = *reinterpret_cast<const uint16_t*>(base + 0x78ABA18);
            const uint32_t want = uint32_t(parseU64(arg(1)));
            for (uint16_t i = 0; tab && i < n; ++i) {
                const uint8_t* r = tab + size_t(i) * 0x948;
                if (*reinterpret_cast<const uint32_t*>(r) != want) continue;
                const uint32_t* e = *reinterpret_cast<const uint32_t* const*>(r + 0x10);
                const uint16_t cnt = *reinterpret_cast<const uint16_t*>(r + 0x18);
                std::string acc;
                for (uint16_t j = 0; e && j < cnt; ++j) {
                    acc += util::fmt("%08X=%08X,%08X,%08X ", e[j * 4], e[j * 4 + 1], e[j * 4 + 2], e[j * 4 + 3]);
                    if (j % 6 == 5) { util::log("lab: pmap %s", acc.c_str()); acc.clear(); }
                }
                util::log("lab: pmap %s (%u entries)", acc.c_str(), cnt);
            }
        } else if (cmd == "pool") {
            // pool FROM TO: entries of the item-set pool at rva 0x78A34D0 (count +4, 0x80-byte entries from +8; list at +0x48, generation at +0x78)
            const auto base = reinterpret_cast<uintptr_t>(getGameBase());
            const uint32_t cap = *reinterpret_cast<const uint32_t*>(base + 0x78A34D4);
            for (uint32_t i = uint32_t(parseU64(arg(1))); i <= uint32_t(parseU64(arg(2))) && i < cap; ++i) {
                const uint8_t* e = reinterpret_cast<const uint8_t*>(base + 0x78A34D8 + size_t(i) * 0x80);
                const uint32_t cnt = *reinterpret_cast<const uint32_t*>(e + 0x4C);
                const uint32_t* l = *reinterpret_cast<const uint32_t* const*>(e + 0x50);
                std::string acc;
                for (uint32_t j = 0; l && j < cnt && j < 12; ++j) acc += util::fmt("%08X:%08X ", l[j * 2], l[j * 2 + 1]);
                util::log("lab: pool %02X gen %u head %08X %08X n %u: %s", i, *reinterpret_cast<const uint16_t*>(e + 0x78),
                          *reinterpret_cast<const uint32_t*>(e), *reinterpret_cast<const uint32_t*>(e + 4), cnt, acc.c_str());
            }
        } else if (cmd == "pset") {
            // pset IDX POS ITEM: overwrite one item of an item-set pool entry's list in place
            const auto base = reinterpret_cast<uintptr_t>(getGameBase());
            uint8_t* e = reinterpret_cast<uint8_t*>(base + 0x78A34D8 + size_t(parseU64(arg(1))) * 0x80);
            const uint32_t cnt = *reinterpret_cast<const uint32_t*>(e + 0x4C), pos = uint32_t(parseU64(arg(2)));
            uint32_t* l = *reinterpret_cast<uint32_t**>(e + 0x50);
            if (l && pos < cnt) l[pos * 2] = uint32_t(parseU64(arg(3)));
            util::log("lab: pset %s[%u] = %s (n %u)", arg(1).c_str(), pos, arg(3).c_str(), cnt);
        } else if (cmd == "wlist") {
            // wlist [1|0]: every item in Jason's (1) or Lucia's (0) wardrobe, worn ones marked *
            wardrobe::Contents c;
            std::string why;
            if (!wardrobe::load(game::basePed(), &c, &why, arg(1).empty() ? -1 : int(parseU64(arg(1))))) { util::log("lab: wlist: %s", why.c_str()); continue; }
            std::string acc;
            int n = 0;
            for (auto& o : c.items) {
                acc += util::fmt("%s%08X@%08X ", o.worn ? "*" : "", o.item, o.slot);
                if (++n % 10 == 0) { util::log("lab: wlist %s", acc.c_str()); acc.clear(); }
            }
            if (!acc.empty()) util::log("lab: wlist %s", acc.c_str());
            util::log("lab: wlist char %08X male %d: %zu items", c.characterSlot, c.male, c.items.size());
        } else if (cmd == "native") {
            // native 0xID args...: raw native call. me = player ped, veh = your vehicle (2 cells each), $r = the last result, &N = zeroed 256-byte buffer N, -N / 0xN / N = one cell
            nativeInit(parseU64(arg(1)));
            std::string desc;
            for (int i = 2; !arg(i).empty(); ++i) {
                const std::string a = arg(i);
                if (a == "me" || a == "veh") {  // veh: the vehicle you're in (two cells, like me)
                    Entity p = a == "me" ? Entity(game::me()) : Entity(game::vehicle());
                    nativePush64(p.a);
                    nativePush64(p.b);
                } else if (a == "$r") {  // the previous native's first result cell
                    nativePush64(g_lastResult);
                } else if (a[0] == '&' || a[0] == '@') {  // &N zeroed, @N as filled by bset
                    int n = (a[1] - '0') & 3;
                    if (a[0] == '&') memset(g_bufs[n], 0, sizeof g_bufs[n]);
                    nativePush64(reinterpret_cast<uint64_t>(g_bufs[n]));
                } else if (a[0] == '-') {
                    nativePush64(uint64_t(int64_t(-int64_t(parseU64(a.substr(1))))) & 0xFFFFFFFFull);
                } else {
                    nativePush64(parseU64(a));
                }
                desc += a + " ";
            }
            uint64_t* r = nativeCall();
            g_lastResult = r[0];
            util::log("lab: native %s %s-> %016llX %016llX", arg(1).c_str(), desc.c_str(), (unsigned long long)r[0], (unsigned long long)r[1]);
            for (int n = 0; n < 4; ++n)
                if (g_bufs[n][0] || g_bufs[n][1] || g_bufs[n][2])
                    util::log("lab: native buf%d %016llX %016llX %016llX %016llX %016llX %016llX", n, (unsigned long long)g_bufs[n][0], (unsigned long long)g_bufs[n][1],
                              (unsigned long long)g_bufs[n][2], (unsigned long long)g_bufs[n][3], (unsigned long long)g_bufs[n][4], (unsigned long long)g_bufs[n][5]);
        } else if (cmd == "fow" || cmd == "fowreset") {
            const std::string n = arg(1);
            const bool num = !n.empty() && n.find_first_not_of("0123456789") == std::string::npos;
            const uint32_t h = (n.size() > 2 && n[0] == '0' && (n[1] == 'x' || n[1] == 'X')) || num ? uint32_t(parseU64(n)) : util::joaat(n.c_str());
            if (cmd == "fowreset") {
                MAP::RESET_MINIMAP_FOW(h);
                util::log("lab: fowreset %08X (%s)", h, n.c_str());
                continue;
            }
            const float r = arg(2).empty() ? 300.f : float(atof(arg(2).c_str()));
            const float step = std::max(5.f, arg(3).empty() ? 25.f : float(atof(arg(3).c_str())));
            const Vector3 c = game::coords(game::me());
            int sent = 0;
            for (float y = c.y - r; y <= c.y + r; y += step)
                for (float x = c.x - r; x <= c.x + r; x += step) {
                    HUD::SET_MINIMAP_FOW_REVEAL_COORDINATE(game::vec(x, y, 0.f), h);
                    if (++sent % 250 == 0) WAIT(0);
                }
            MAP::_SET_MINIMAP_FOW_SHOULD_UPDATE(TRUE, h);
            util::log("lab: fow %08X (%s): %d reveals over a %.0f m square; open the pause map to look", h, n.c_str(), sent, 2 * r);
        } else if (cmd == "money") {
            // money [SET]: log the ped-cash natives for you and your base ped; with SET, write it to both and read it back.
            // (Cash research: the story wallet is an inventory item, see `wallet` and research\cash\NOTES.md.)
            Ped me = game::me();
            Ped base = game::basePed();
            util::log("lab: money before: me %d base %d", int(PED::GET_PED_MONEY(me)), int(PED::GET_PED_MONEY(base)));
            if (!arg(1).empty()) {
                const int v = int(parseU64(arg(1)));
                PED::SET_PED_MONEY(me, v);
                if (base.a != me.a || base.b != me.b) PED::SET_PED_MONEY(base, v);
                WAIT(0);
                util::log("lab: money after SET %d: me %d base %d", v, int(PED::GET_PED_MONEY(me)), int(PED::GET_PED_MONEY(base)));
            }
        } else if (cmd == "wallet") {
            // wallet: log the story wallet as the inventory natives report it (item 7C407083), to compare with your on-screen cash
            uint64_t g[2] = {};
            uint32_t q = 0;
            if (player::walletRecord(g, &q)) util::log("lab: wallet guid %016llX%016llX quantity %u", (unsigned long long)g[0], (unsigned long long)g[1], q);
            else util::log("lab: wallet: not found in this character's inventory");
        } else if (cmd == "bset") {
            // bset N clear | bset N OFF VAL...: write 32-bit values into scratch buffer N from byte offset OFF
            int n = int(parseU64(arg(1))) & 3;
            if (arg(2) == "clear") memset(g_bufs[n], 0, sizeof g_bufs[n]);
            else {
                size_t off = size_t(parseU64(arg(2)));
                for (int i = 3; !arg(i).empty() && off + 4 <= sizeof g_bufs[n]; ++i, off += 4) {
                    uint32_t v = uint32_t(parseU64(arg(i)));
                    memcpy(reinterpret_cast<uint8_t*>(g_bufs[n]) + off, &v, 4);
                }
            }
        } else if (cmd == "rebuild") {
            util::log("lab: rebuild %s", game::rebuildStoryCharacter(uint32_t(parseU64(arg(1)))) ? "ok" : "FAILED");
        } else if (cmd == "pout") {
            // pout CHAR [OUTFIT]: log (and set) a story character's outfit override
            const uint32_t ch = uint32_t(parseU64(arg(1)));
            if (!arg(2).empty()) vh::invoke<void>(0x12E2F421D207632Dull, ch, uint32_t(parseU64(arg(2))));
            util::log("lab: pout %08X = %08X", ch, uint32_t(vh::invoke<int>(0x8213FCAC2369AA2Bull, ch)));
        } else if (cmd == "story") {
            // story HASH [here]: log the story character's ped; "here" puts it 2 m in front of you, "back" returns it
            static Vector3 saved{};
            uint32_t h = uint32_t(parseU64(arg(1)));
            Entity pc = PERSCHAR::VI_GET_PERSISTENT_CHARACTER(h);
            Ped sp = PERSCHAR::_GET_PERSCHAR_PED_INDEX(pc);
            Vector3 c = game::coords(sp);
            util::log("lab: story %08X ped %llX:%llX exists %d at %.1f %.1f %.1f visible %d", h, (unsigned long long)sp.a, (unsigned long long)sp.b,
                      game::exists(sp) ? 1 : 0, c.x, c.y, c.z, ENTITY::IS_ENTITY_VISIBLE(sp) ? 1 : 0);
            if (arg(2) == "spawn") {
                Ped np = PERSCHAR::_FORCE_SPAWN_PERSCHAR(pc);
                for (int i = 0; i < 40 && !game::exists(np); ++i) { WAIT(50); np = PERSCHAR::_GET_PERSCHAR_PED_INDEX(pc); }
                sp = np;
                saved = game::coords(sp);
                Vector3 t = game::offset(game::me(), 0.8f, 2.2f, 0);
                ENTITY::SET_ENTITY_COORDS_NO_OFFSET(sp, t, FALSE, FALSE, FALSE, -1.0f);
                ENTITY::SET_ENTITY_HEADING(sp, game::heading(game::me()) + 180.0f);
                ENTITY::SET_ENTITY_VISIBLE(sp, TRUE);
                ENTITY::FREEZE_ENTITY_POSITION(sp, TRUE);
                util::log("lab: story spawned %llX:%llX exists %d visible %d", (unsigned long long)sp.a, (unsigned long long)sp.b, game::exists(sp) ? 1 : 0,
                          ENTITY::IS_ENTITY_VISIBLE(sp) ? 1 : 0);
            } else if (arg(2) == "despawn") {
                ENTITY::FREEZE_ENTITY_POSITION(sp, FALSE);
                ENTITY::SET_ENTITY_COORDS_NO_OFFSET(sp, saved, FALSE, FALSE, FALSE, -1.0f);
                ENTITY::SET_ENTITY_VISIBLE(sp, FALSE);
            } else if (arg(2) == "here" && game::exists(sp)) {
                saved = c;
                Vector3 t = game::offset(game::me(), 0, 2.5f, 0);
                ENTITY::SET_ENTITY_COORDS_NO_OFFSET(sp, t, FALSE, FALSE, FALSE, -1.0f);
                ENTITY::SET_ENTITY_VISIBLE(sp, TRUE);
            } else if (arg(2) == "back" && game::exists(sp)) {
                ENTITY::SET_ENTITY_COORDS_NO_OFFSET(sp, saved, FALSE, FALSE, FALSE, -1.0f);
            }
        } else if (cmd == "jraw" || cmd == "mraw") {
            // jraw ITEM C3 C4 C5: VI_GIVE_ITEM_TO_PED_ASYNC to Jason's ped (mraw: to you) with raw block cells
            std::string why;
            Ped target = cmd == "mraw" ? game::me() : PERSCHAR::_GET_PERSCHAR_PED_INDEX(PERSCHAR::VI_GET_PERSISTENT_CHARACTER(0x072B3FF4u));
            bool ok = vspawn::giveItemRaw(target, uint32_t(parseU64(arg(1))), parseU64(arg(2)), parseU64(arg(3)), parseU64(arg(4)), &why);
            int inv = vh::invoke<int>(0x5C09919CEC2DCB5Dull, target);
            for (int i = 0; i < 20; ++i) WAIT(0);
            util::log("lab: %s %s %s count now %d", cmd.c_str(), ok ? "ok" : "FAILED", why.c_str(),
                      vh::invoke<int>(0x0368842118780FA2ull, inv, uint32_t(parseU64(arg(1))), FALSE));
        } else if (cmd == "dress") {
            wardrobe::testWear(uint32_t(parseU64(arg(1))));
            util::log("lab: dress %s queued", arg(1).c_str());
        } else if (cmd == "guidscan") {
            // guidscan ITEM FILE [last]: try every slot in lab\FILE for ITEM under the root (or the last GUID)
            Ped p = game::basePed();
            int inv = vh::invoke<int>(0x5C09919CEC2DCB5Dull, p);
            alignas(16) uint64_t parent[8] = {}, out[8] = {};
            if (arg(3) == "last") memcpy(parent, g_last, sizeof(parent));
            uint32_t item = uint32_t(parseU64(arg(1)));
            int k = 0, hits = 0;
            for (const std::string& l : util::readLines(util::dataDir() + L"lab\\" + util::toWide(arg(2)))) {
                uint32_t slot = uint32_t(strtoul(util::trim(l).c_str(), nullptr, 16));
                memset(out, 0, sizeof(out));
                if (vh::invoke<BOOL>(0xE7A37576779202C1ull, inv, parent, item, slot, out)) {
                    util::log("lab: guidscan %08X in slot %08X -> %016llX %016llX", item, slot, (unsigned long long)out[0], (unsigned long long)out[1]);
                    if (!hits++) memcpy(g_last, out, sizeof(g_last));
                }
                if (++k % 1000 == 0) WAIT(0);
            }
            util::log("lab: guidscan %08X: %d hits of %d", item, hits, k);
        } else if (cmd == "guid") {
            // guid ITEM SLOT [from]   find an item's GUID under the last GUID found (or none), log it
            uint64_t* last = g_last;
            Ped p = game::basePed();
            int inv = vh::invoke<int>(0x5C09919CEC2DCB5Dull, p);
            alignas(16) uint64_t parent[8] = {}, out[8] = {};
            if (arg(3) == "last") memcpy(parent, last, sizeof(parent));
            uint32_t item = uint32_t(parseU64(arg(1))), slot = uint32_t(parseU64(arg(2)));
            BOOL ok = vh::invoke<BOOL>(0xE7A37576779202C1ull, inv, parent, item, slot, out);
            util::log("lab: guid %08X in %08X -> %d  %016llX %016llX %016llX %016llX", item, slot, ok ? 1 : 0, (unsigned long long)out[0],
                      (unsigned long long)out[1], (unsigned long long)out[2], (unsigned long long)out[3]);
            if (ok) memcpy(last, out, sizeof(g_last));
            if (arg(4) == "kids") {
                for (const std::string& s : util::split(arg(5), ',')) {
                    uint32_t sl = uint32_t(strtoul(s.c_str(), nullptr, 16));
                    int c = vh::invoke<int>(0x60C53ABAFCC11B47ull, inv, last, sl);
                    alignas(16) uint64_t eq[8] = {}, data[32] = {};
                    BOOL e = vh::invoke<BOOL>(0x4DA0A53541FEDA8Eull, inv, last, sl, 0, eq);
                    BOOL g = e ? vh::invoke<BOOL>(0x3B546F7668FF1710ull, inv, eq, data, FALSE) : FALSE;
                    util::log("lab:   slot %08X kids %d equipped %d %016llX %016llX item? %d %016llX %016llX %016llX %016llX", sl, c, e ? 1 : 0,
                              (unsigned long long)eq[0], (unsigned long long)eq[1], g ? 1 : 0, (unsigned long long)data[0],
                              (unsigned long long)data[1], (unsigned long long)data[2], (unsigned long long)data[3]);
                }
            }
        } else if (cmd == "visible") {
            Entity e = entityArg(arg(1));
            ENTITY::SET_ENTITY_VISIBLE(e, arg(2) != "0");
            util::log("lab: visible -> %d", ENTITY::IS_ENTITY_VISIBLE(e) ? 1 : 0);
        } else if (cmd == "run") {
            // run MS SPRINT MODE VAL [TYPE]: hold W (and Shift) on the player, applying MODE each frame
            // (none | moverate | force | nudge), and measure how far the player gets.
            if (arg(5) != "npc" && arg(6) != "npc") {
                const double until = util::now() + 120.0;  // wait for the player to be in the game window
                while ((!gameForeground() || ui::isOpen()) && util::now() < until) WAIT(250);
            }
            const bool keys = gameForeground() && !ui::isOpen();
            const double ms = double(parseU64(arg(1)));
            const bool sprint = arg(2) == "1";
            const std::string mode = arg(3);
            const float val = float(atof(arg(4).c_str()));
            Ped e = arg(5) == "npc" || arg(6) == "npc" ? Ped(g_lastPed) : game::me();
            const bool useKeys = keys && e == game::me();
            const std::string held = (arg(6).empty() || arg(6) == "npc") ? std::string("W") : util::upper(arg(6));
            if (useKeys) {
                for (char c : held) sendKey(c, false);
                if (sprint) sendKey(VK_SHIFT, false);
            } else {
                Vector3 to = game::offset(e, 0, 200.f, 0);
                TASK::TASK_GO_STRAIGHT_TO_COORD(e, to.x, to.y, to.z, sprint ? 3.0f : 2.0f, Any(20000), 0, Any(0), 0.5f, 0.f, 0);
            }
            double tw = util::now();
            while (util::now() - tw < 0.8) WAIT(0);  // get going first
            Vector3 p0 = game::coords(e);
            const double t0 = util::now();
            double prevT = t0;
            int n = 0;
            while (util::now() - t0 < ms / 1000.0) {
                const double tnow = util::now();
                const float dts = float(std::min(0.1, std::max(0.0, tnow - prevT)));
                if (mode == "moverate") PED::SET_PED_MOVE_RATE_OVERRIDE(e, val);
                else if (mode == "speed") player::runBoost(e, val);
                else if (mode == "force" && !ENTITY::IS_ENTITY_IN_AIR(e) && ENTITY::GET_ENTITY_SPEED(e) < 12.f)
                    ENTITY::APPLY_FORCE_TO_ENTITY(e, arg(5).empty() ? 4 : int(parseU64(arg(5))), game::vec(0, val, 0), game::vec(0, 0, 0), 0, TRUE, TRUE, TRUE, FALSE, TRUE);
                else if (mode == "nudge") {
                    Vector3 v = vh::invoke<Vector3>(0x95BE623A0D24F67Eull, e, FALSE);
                    Vector3 p = game::coords(e);
                    p.x += v.x * dts * (val - 1.f);
                    p.y += v.y * dts * (val - 1.f);
                    ENTITY::SET_ENTITY_COORDS_NO_OFFSET(e, p, TRUE, TRUE, FALSE, -1.0f);
                }
                if (n % 8 == 0) {
                    Vector3 v = vh::invoke<Vector3>(0x95BE623A0D24F67Eull, e, FALSE);
                    util::log("lab:   t=%.2f hs=%.2f walk=%d run=%d sprint=%d foot=%d air=%d mbr=%.2f", tnow - t0,
                              std::sqrt(v.x * v.x + v.y * v.y), TASK::IS_PED_WALKING(e) ? 1 : 0, TASK::IS_PED_RUNNING(e) ? 1 : 0,
                              TASK::IS_PED_SPRINTING(e) ? 1 : 0, PED::IS_PED_ON_FOOT(e) ? 1 : 0, ENTITY::IS_ENTITY_IN_AIR(e) ? 1 : 0,
                              TASK::GET_PED_DESIRED_MOVE_BLEND_RATIO(e));
                }
                ++n;
                prevT = util::now();
                WAIT(0);
            }
            Vector3 p1 = game::coords(e);
            const double dt = std::max(0.001, util::now() - t0);
            if (useKeys) {
                for (char c : held) sendKey(c, true);
                if (sprint) sendKey(VK_SHIFT, true);
            } else {
                TASK::CLEAR_PED_TASKS(e, FALSE, FALSE);
            }
            util::log("lab: run(%s) sprint=%d %s %.2f: %.2f m in %.2f s = %.2f m/s (%d frames, ragdoll %d)", useKeys ? "keys" : "task", sprint ? 1 : 0,
                      mode.c_str(), val, game::dist(p0, p1), dt, game::dist(p0, p1) / dt, n, PED::IS_PED_RAGDOLL(e) ? 1 : 0);
        } else if (cmd == "undo") {  // Undo Last Teleport, as the menu does it
            const Vector3 p = game::coords(game::mover());
            util::log("lab: undo from %.1f %.1f %.1f", p.x, p.y, p.z);
            bookmarks::undo();
        } else if (cmd == "where") {
            const Vector3 p = game::coords(game::mover());
            util::log("lab: at %.1f %.1f %.1f heading %.1f", p.x, p.y, p.z, game::heading(game::mover()));
        } else if (cmd == "bg") {
            // bg spawn N | bg state | bg dismiss | bg enemy (an unarmed ped 12 m ahead attacks you) | bg jump M (you move M m ahead)
            const std::string sub = arg(1);
            if (sub == "spawn") bodyguards::spawnSquad(std::max(1, int(parseU64(arg(2)))));
            else if (sub == "state") bodyguards::logState();
            else if (sub == "dismiss") bodyguards::dismissAll();
            else if (sub == "enemy") {
                // bg enemy [N] [armed]: N attackers in an arc 12-30 m ahead; "armed" gives them the Gunslinger set
                const int n = std::max(1, std::min(8, int(parseU64(arg(2)))));
                const bool armed = arg(3) == "armed";
                const uint64_t k = util::modelKey("a_m_y_aa_touristglam_casual_heavy_mid_00");
                game::loadModel(k, 6000);
                Ped m = game::me();
                for (int i = 0; i < n; ++i) {
                    Ped p;
                    const float x = (float(i) - float(n - 1) / 2.f) * 4.f, y = n == 1 ? 12.f : 25.f;
                    if (!game::createPed(k, game::offset(m, x, y, 0), game::heading(m) + 3.14159f, &p)) continue;
                    g_lastPed = p;
                    ENTITY::SET_ENTITY_AS_MISSION_ENTITY(p, TRUE, TRUE);
                    if (armed) game::giveWeaponSet(p, 1);
                    TASK::TASK_COMBAT_PED(p, m, 0, 0, 0, 0);
                    util::log("lab: enemy %llX:%llX attacking", (unsigned long long)p.a, (unsigned long long)p.b);
                }
                game::releaseModel(k);
            } else if (sub == "jump") {
                Entity e = game::mover();
                game::teleport(e, game::offset(e, 0, float(atof(arg(2).c_str())), 0.5f));
            }
        } else if (cmd == "tp") {
            // tp X Y Z [HEADING_RAD]: move the player
            Ped e = game::me();
            bookmarks::rememberSpot();
            game::teleport(e, game::vec(float(atof(arg(1).c_str())), float(atof(arg(2).c_str())), float(atof(arg(3).c_str()))));
            if (!arg(4).empty()) ENTITY::SET_ENTITY_HEADING(e, float(atof(arg(4).c_str())));  // radians
        } else if (cmd == "goto") {
            // goto E DIST SPEED: run straight ahead
            Entity e = entityArg(arg(1));
            Vector3 to = game::offset(e, 0, float(atof(arg(2).c_str())), 0);
            TASK::TASK_GO_TO_COORD_ANY_MEANS(e, to, float(atof(arg(3).c_str())), Entity{}, FALSE, 0, -1.0f);
        } else if (cmd == "wander") {
            TASK::TASK_WANDER_STANDARD(entityArg(arg(1)), 10.f, 10);
        } else if (cmd == "measure" || cmd == "boost" || cmd == "nudge" || cmd == "force" || cmd == "moverate") {
            // measure E MS | boost E MULT MS | force E F MS | moverate E RATE MS: average speed over the time
            Entity e = entityArg(arg(1));
            const bool hasVal = cmd != "measure";
            const float val = hasVal ? float(atof(arg(2).c_str())) : 0.f;
            const double ms = double(parseU64(arg(hasVal ? 3 : 2)));
            Vector3 p0 = game::coords(e);
            const double t0 = util::now();
            double sum = 0;
            int n = 0;
            double prevT = t0;
            while (util::now() - t0 < ms / 1000.0) {
                if (cmd == "boost") {
                    Vector3 v = vh::invoke<Vector3>(0x95BE623A0D24F67Eull, e, FALSE);
                    float hs = std::sqrt(v.x * v.x + v.y * v.y);
                    if (hs > 0.5f && !ENTITY::IS_ENTITY_IN_AIR(e)) ENTITY::SET_ENTITY_VELOCITY(e, game::vec(v.x * val, v.y * val, v.z));
                } else if (cmd == "nudge") {
                    const double tnow = util::now();
                    const float dts = float(std::min(0.1, std::max(0.0, tnow - prevT)));
                    Vector3 v = vh::invoke<Vector3>(0x95BE623A0D24F67Eull, e, FALSE);
                    float hs = std::sqrt(v.x * v.x + v.y * v.y);
                    if (hs > 0.5f && !ENTITY::IS_ENTITY_IN_AIR(e)) {
                        Vector3 p = game::coords(e);
                        p.x += v.x * dts * (val - 1.f);
                        p.y += v.y * dts * (val - 1.f);
                        ENTITY::SET_ENTITY_COORDS_NO_OFFSET(e, p, BOOL(parseU64(arg(4))), BOOL(parseU64(arg(5))), BOOL(parseU64(arg(6))), -1.0f);
                    }
                } else if (cmd == "force") {
                    ENTITY::APPLY_FORCE_TO_ENTITY(e, arg(4).empty() ? 1 : int(parseU64(arg(4))), game::vec(0, val, 0), game::vec(0, 0, 0), 0, TRUE, TRUE, TRUE, FALSE, TRUE);
                } else if (cmd == "moverate") {
                    PED::SET_PED_MOVE_RATE_OVERRIDE(e, val);
                }
                sum += ENTITY::GET_ENTITY_SPEED(e);
                ++n;
                prevT = util::now();
                WAIT(0);
            }
            Vector3 p1 = game::coords(e);
            const double dt = std::max(0.001, util::now() - t0);
            util::log("lab: ragdoll %d", PED::IS_PED_RAGDOLL(e) ? 1 : 0);
            util::log("lab: %s %.2f: avg speed %.2f m/s over %d frames, moved %.2f m in %.2f s (%.2f m/s)", cmd.c_str(), val,
                      n ? sum / n : 0.0, n, game::dist(p0, p1), dt, game::dist(p0, p1) / dt);
        } else {
            util::log("lab: unknown command %s", cmd.c_str());
        }
    }
    util::log("lab: done");
}
}  // namespace

void tick(double now) {
    if (now < g_nextCheck) return;
    g_nextCheck = now + 0.5;
    static bool init = false;
    WIN32_FILE_ATTRIBUTE_DATA fa;
    std::wstring path = util::dataDir() + L"lab.run";
    const bool there = GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &fa) != 0;
    const bool first = !init;
    init = true;
    if (!there) return;
    if (CompareFileTime(&fa.ftLastWriteTime, &g_stamp) == 0) return;
    g_stamp = fa.ftLastWriteTime;
    if (first) return;  // don't replay an old file on load
    std::vector<std::string> lines = util::readLines(path);
    static std::vector<std::string> last;
    if (lines == last) return;  // the same file seen twice (its time changed again while it was written)
    last = lines;
    jobs::post("Lab", [lines] { run(lines); });
}
}  // namespace lab
#endif  // _WIN32
