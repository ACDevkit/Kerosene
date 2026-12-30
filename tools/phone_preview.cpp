// Draws the phone app's screens to PNGs, with no game. From the repository's folder, in a Visual Studio x64 prompt:
//   cl /nologo /std:c++17 /O2 /EHsc /MT /utf-8 /D_CRT_SECURE_NO_WARNINGS tools\phone_preview.cpp src\phoneapp_ui.cpp /Fe:build\phone_preview.exe /Fobuild\
//   build\phone_preview.exe <folder for the pictures> data\banner.png
#define NOMINMAX
#include "../src/phoneapp_ui.h"
#include <windows.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <cstdio>
using namespace phoneapp;
using Microsoft::WRL::ComPtr;
static std::wstring g_dir;
static void save(const wchar_t* name, const uint32_t* px) {
    if (!px) { wprintf(L"%s: nothing drawn\n", name); return; }
    ComPtr<IWICImagingFactory> f; ComPtr<IWICStream> s; ComPtr<IWICBitmapEncoder> e; ComPtr<IWICBitmapFrameEncode> b; ComPtr<IWICBitmap> src;
    CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f));
    f->CreateStream(&s); s->InitializeFromFilename((g_dir + L"\\" + name + L".png").c_str(), GENERIC_WRITE);
    f->CreateEncoder(GUID_ContainerFormatPng, nullptr, &e); e->Initialize(s.Get(), WICBitmapEncoderNoCache); e->CreateNewFrame(&b, nullptr); b->Initialize(nullptr);
    f->CreateBitmapFromMemory(kWidth, kHeight, GUID_WICPixelFormat32bppPBGRA, kWidth * 4, kWidth * kHeight * 4, reinterpret_cast<BYTE*>(const_cast<uint32_t*>(px)), &src);
    b->WriteSource(src.Get(), nullptr); b->Commit(); e->Commit();
}
static Row row(RowKind k, const wchar_t* l, const wchar_t* v = L"", Icon i = Icon::None, bool on = false, float part = 0, RowTag t = RowTag::None) {
    Row r; r.kind = k; r.label = l; r.value = v; r.icon = i; r.on = on; r.part = part; r.tag = t;
    r.steps = k == RowKind::Switch || k == RowKind::Value || k == RowKind::Slider; return r;
}
int wmain(int argc, wchar_t** argv) {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    g_dir = argc > 1 ? argv[1] : L".";
    Screen s(argc > 2 ? argv[2] : L"", L"");
    double t = 1;
    const auto shot = [&](const wchar_t* n, const Model& m) { const uint32_t* p = nullptr; for (int i = 0; i < 40; ++i) p = s.draw(m, t += .033); save(n, p); };
    Model h; h.activeText = L"v0.14.5";
    const wchar_t* q[] = {L"God Mode", L"Never Wanted", L"Infinite Ammo", L"Indestructible", L"Heal", L"Lose cops", L"Fix car", L"Waypoint"};
    const Icon qi[] = {Icon::Shield, Icon::Wanted, Icon::Infinity, Icon::Vehicle, Icon::Heal, Icon::Clear, Icon::Fix, Icon::Waypoint};
    for (int i = 0; i < 8; ++i) h.quick[i].label = q[i], h.quick[i].icon = qi[i];
    h.quick[0].on = h.quick[2].on = true;
    const struct { const wchar_t* n; Icon i; } pages[] = {{L"Favorites", Icon::Favorites}, {L"Search All", Icon::Search}, {L"Player", Icon::Player}, {L"Weapons", Icon::Weapons}, {L"Vehicle", Icon::Vehicle},
        {L"Teleport", Icon::Teleport}, {L"Spawner", Icon::Spawner}, {L"World", Icon::World}, {L"NPC Inspector", Icon::NPC}, {L"Visuals", Icon::Visuals}, {L"Creator & Freecam", Icon::Creator}, {L"Spooner", Icon::Spooner},
        {L"Sandbox", Icon::Sandbox}, {L"Mission", Icon::Mission}, {L"Workshop", Icon::Workshop}, {L"Addons", Icon::Addons}, {L"Settings", Icon::Settings}};
    for (const auto& p : pages) h.rows.push_back(row(RowKind::Link, p.n, p.i == Icon::Favorites ? L"6" : L"", p.i));
    h.total = int(h.rows.size()); h.quickAt = 0;
    shot(L"1-home", h);
    h.quickAt = 4; h.quick[4].pressed = true; shot(L"2-home-button", h);
    h.quick[4].pressed = false; h.quickAt = -1; h.at = 9; shot(L"3-home-rows", h);
    Model p; p.home = false; p.page = 7; p.title = L"Player"; p.up = L"Kerosene";
    p.rows = {row(RowKind::Switch, L"God Mode", L"", Icon::None, true), row(RowKind::Action, L"Heal & Restore Vitals"), row(RowKind::Slider, L"Run Speed", L"1.8x", Icon::None, false, .35f), row(RowKind::Value, L"Outfit", L"Beach Day"),
        row(RowKind::Switch, L"No Ragdoll"), row(RowKind::Link, L"Wardrobe"), row(RowKind::Link, L"Model Changer", L"1,204"), row(RowKind::Switch, L"Fast Health Regeneration", L"", Icon::None, false, 0, RowTag::Experimental),
        row(RowKind::Info, L"Focus", L"13 / 13"), row(RowKind::Action, L"Give Every Unique Weapon Variant In The Game", L"130"), row(RowKind::Action, L"Swim Faster", L"", Icon::None, false, 0, RowTag::Missing), row(RowKind::Switch, L"Super Jump"), row(RowKind::Switch, L"Freeze Player")};
    p.total = 13; p.at = 2;
    p.about = L"How fast you run and sprint, on foot. Above 2x you can outrun most cars, but you may trip on steps and kerbs.";
    shot(L"4-page", p);
    p.at = 7; p.about = L"Your health refills fast on its own: from empty to full in about four seconds once you haven't been hurt for a moment. It wins over the game's own regeneration, and it stops when you die."; shot(L"5-page-exp", p);
    p.at = 3; p.typing = L"Name for this outfit"; p.typed = L"Beach day two"; p.typedAt = 9; shot(L"6-typing", p); p.typing.clear();
    Model big = h; big.colours.accent = 0xFF3B4EFF; big.colours.top = 0x7A1426FF; big.quickAt = 1; big.at = 0; shot(L"7-christmas", big);
    big.colours.accent = 0x3CF5BEFF; big.colours.top = 0x2A1450FF; shot(L"8-mint", big);
    save(L"9-name", s.drawName(h));
    if (!s.error().empty()) printf("%s\n", s.error().c_str());
    return 0;
}
