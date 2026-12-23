// Kerosene - the phone app's screens, drawn with Direct2D. See phoneapp_ui.h.
#ifdef _MSC_VER  // the simulator (tests/sim/phone_test.cpp) has a stand-in
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "phoneapp_ui.h"

#include <windows.h>
#include <d2d1.h>
#include <d2d1helper.h>
#include <dwrite.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

#pragma comment(lib, "d2d1.lib")
#pragma comment(lib, "dwrite.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "windowscodecs.lib")

namespace phoneapp {
namespace {
using Microsoft::WRL::ComPtr;
using D2D1::ColorF;
using D2D1::Point2F;
using D2D1::RectF;

constexpr float kW = kWidth, kH = kHeight, kEdge = 28;
constexpr float kRow = 68;                         // a row, everywhere
constexpr float kTile = 112, kGap = 12;            // the home page's switches
constexpr float kPageTop = 148, kAboutTop = 836;   // a page's rows go from one to the other

D2D1_COLOR_F rgb(uint32_t c, float alpha = 1) {
    return ColorF((c >> 24) / 255.f, (c >> 16 & 255) / 255.f, (c >> 8 & 255) / 255.f, (c & 255) / 255.f * alpha);
}
uint32_t mix(uint32_t a, uint32_t b, float t) {
    uint32_t out = 0xFF;
    for (int s = 8; s < 32; s += 8) out |= uint32_t(float(a >> s & 255) + (float(b >> s & 255) - float(a >> s & 255)) * t + .5f) << s;
    return out;
}
float light(uint32_t c) {  // relative luminance
    const auto part = [](uint32_t v) { const float f = float(v) / 255; return f <= .04045f ? f / 12.92f : std::pow((f + .055f) / 1.055f, 2.4f); };
    return .2126f * part(c >> 24) + .7152f * part(c >> 16 & 255) + .0722f * part(c >> 8 & 255);
}
float contrast(uint32_t a, uint32_t b) {
    const float x = light(a), y = light(b);
    return (std::max(x, y) + .05f) / (std::min(x, y) + .05f);
}
}  // namespace

struct Screen::Painter {
    std::wstring logoFile, markFile;
    std::string error;
    bool tried = false, ready = false, moving = false;
    ComPtr<ID2D1Factory> factory;
    ComPtr<IDWriteFactory> write;
    ComPtr<IWICImagingFactory> wic;
    ComPtr<IWICBitmap> canvas;
    ComPtr<ID2D1RenderTarget> target;
    ComPtr<ID2D1SolidColorBrush> ink;
    ComPtr<ID2D1StrokeStyle> round;
    ComPtr<IDWriteTextFormat> title, strong, body, fine, para;
    ComPtr<ID2D1Bitmap> logo, mark;
    ComPtr<ID2D1PathGeometry> icons[size_t(std::size(kIconPaths))];
    std::vector<uint32_t> pixels = std::vector<uint32_t>(size_t(kWidth) * kHeight);
    Colours c;
    uint32_t raised = 0, focus = 0, line = 0, onAccent = 0;
    double last = 0;
    float scroll = 0;
    unsigned page = ~0u;
    float knobs[kSwitches] = {-1, -1, -1, -1};

    // ---- set-up ----
    bool fail(const char* what, HRESULT hr) {
        char text[120];
        snprintf(text, sizeof text, "%s (0x%08lX)", what, static_cast<unsigned long>(hr));
        error = text;
        return false;
    }
    bool start() {
        if (tried) return ready;
        tried = true;
        HRESULT hr = D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, factory.GetAddressOf());
        if (FAILED(hr)) return fail("Direct2D", hr);
        hr = DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(write.GetAddressOf()));
        if (FAILED(hr)) return fail("DirectWrite", hr);
        hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic));
        if (FAILED(hr)) return fail("the imaging component", hr);
        hr = wic->CreateBitmap(kWidth, kHeight, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, &canvas);
        if (FAILED(hr)) return fail("the canvas", hr);
        hr = factory->CreateWicBitmapRenderTarget(canvas.Get(), D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96), &target);
        if (FAILED(hr)) return fail("the render target", hr);
        target->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
        target->CreateSolidColorBrush(ColorF(0), &ink);
        factory->CreateStrokeStyle(D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_LINE_JOIN_ROUND), nullptr, 0, &round);
        title = font(34, DWRITE_FONT_WEIGHT_SEMI_BOLD);
        strong = font(25, DWRITE_FONT_WEIGHT_SEMI_BOLD);
        body = font(26, DWRITE_FONT_WEIGHT_NORMAL);
        fine = font(20, DWRITE_FONT_WEIGHT_NORMAL);
        para = font(21, DWRITE_FONT_WEIGHT_NORMAL);
        if (!ink || !round || !title || !strong || !body || !fine || !para) return fail("the fonts", E_FAIL);
        para->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
        para->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
        para->SetLineSpacing(DWRITE_LINE_SPACING_METHOD_UNIFORM, 28, 21);
        logo = picture(logoFile, 600);
        mark = picture(markFile, 200);
        return ready = true;
    }
    ComPtr<IDWriteTextFormat> font(float size, DWRITE_FONT_WEIGHT weight) {
        ComPtr<IDWriteTextFormat> f;
        write->CreateTextFormat(L"Segoe UI", nullptr, weight, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size, L"en-us", &f);
        if (!f) return f;
        f->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        f->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        ComPtr<IDWriteInlineObject> dots;
        const DWRITE_TRIMMING trim{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
        if (SUCCEEDED(write->CreateEllipsisTrimmingSign(f.Get(), &dots))) f->SetTrimming(&trim, dots.Get());
        return f;
    }
    ComPtr<ID2D1Bitmap> picture(const std::wstring& file, UINT wide) {
        ComPtr<IWICBitmapDecoder> decoder;
        ComPtr<IWICBitmapFrameDecode> frame;
        ComPtr<IWICFormatConverter> as;
        ComPtr<IWICBitmapScaler> scaled;
        ComPtr<ID2D1Bitmap> out;
        UINT w = 0, h = 0;
        if (file.empty() || FAILED(wic->CreateDecoderFromFilename(file.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &decoder)) ||
            FAILED(decoder->GetFrame(0, &frame)) || FAILED(frame->GetSize(&w, &h)) || !w || !h || w > 8192 || h > 8192 || FAILED(wic->CreateFormatConverter(&as)) ||
            FAILED(as->Initialize(frame.Get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom)))
            return out;
        IWICBitmapSource* from = as.Get();
        if (w > wide && SUCCEEDED(wic->CreateBitmapScaler(&scaled)) &&
            SUCCEEDED(scaled->Initialize(as.Get(), wide, std::max(1u, h * wide / w), WICBitmapInterpolationModeFant)))
            from = scaled.Get();
        target->CreateBitmapFromWicBitmap(from, nullptr, &out);
        return out;
    }
    const uint32_t* finish() {
        if (FAILED(target->EndDraw())) return nullptr;
        return SUCCEEDED(canvas->CopyPixels(nullptr, kWidth * 4, UINT(pixels.size() * 4), reinterpret_cast<BYTE*>(pixels.data()))) ? pixels.data() : nullptr;
    }

    // ---- shapes and text ----
    void box(float x, float y, float w, float h, float r, D2D1_COLOR_F k) {
        ink->SetColor(k);
        target->FillRoundedRectangle(D2D1::RoundedRect(RectF(x, y, x + w, y + h), r, r), ink.Get());
    }
    void ring(float x, float y, float w, float h, float r, float t, D2D1_COLOR_F k) {
        ink->SetColor(k);
        target->DrawRoundedRectangle(D2D1::RoundedRect(RectF(x + t / 2, y + t / 2, x + w - t / 2, y + h - t / 2), r - t / 2, r - t / 2), ink.Get(), t);
    }
    void text(const std::wstring& s, const ComPtr<IDWriteTextFormat>& f, float x, float y, float w, float h, D2D1_COLOR_F k,
              DWRITE_TEXT_ALIGNMENT align = DWRITE_TEXT_ALIGNMENT_LEADING) {
        if (s.empty() || w <= 0) return;
        f->SetTextAlignment(align);
        ink->SetColor(k);
        target->DrawText(s.c_str(), UINT32(s.size()), f.Get(), RectF(x, y, x + w, y + h), ink.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
    }
    float width(const std::wstring& s, const ComPtr<IDWriteTextFormat>& f) {
        ComPtr<IDWriteTextLayout> l;
        DWRITE_TEXT_METRICS m{};
        if (s.empty() || FAILED(write->CreateTextLayout(s.c_str(), UINT32(s.size()), f.Get(), 4096, 100, &l)) || FAILED(l->GetMetrics(&m))) return 0;
        return std::ceil(m.widthIncludingTrailingWhitespace);
    }
    ID2D1PathGeometry* shape(Icon icon) {
        auto& g = icons[size_t(icon)];
        if (g || FAILED(factory->CreatePathGeometry(&g))) return g.Get();
        ComPtr<ID2D1GeometrySink> to;
        if (FAILED(g->Open(&to))) return nullptr;
        bool open = false;
        float v[6];
        for (const char* at = kIconPaths[size_t(icon)]; *at;) {
            const char op = *at++;
            if (op == 'Z') { if (open) to->EndFigure(D2D1_FIGURE_END_CLOSED); open = false; continue; }
            const int n = op == 'C' ? 6 : 2;
            for (int i = 0; i < n; ++i) { char* e; v[i] = strtof(at, &e); if (e == at) { at = ""; break; } at = e; }
            if (op == 'M') {
                if (open) to->EndFigure(D2D1_FIGURE_END_OPEN);
                to->BeginFigure(Point2F(v[0], v[1]), D2D1_FIGURE_BEGIN_HOLLOW);
                open = true;
            } else if (!open) continue;
            else if (op == 'L') to->AddLine(Point2F(v[0], v[1]));
            else if (op == 'C') to->AddBezier(D2D1::BezierSegment(Point2F(v[0], v[1]), Point2F(v[2], v[3]), Point2F(v[4], v[5])));
        }
        if (open) to->EndFigure(D2D1_FIGURE_END_OPEN);
        to->Close();
        return g.Get();
    }
    void icon(Icon which, float x, float y, float size, D2D1_COLOR_F k, float stroke = 1.9f) {
        if (which == Icon::None) return;
        D2D1_MATRIX_3X2_F was;
        target->GetTransform(&was);
        target->SetTransform(D2D1::Matrix3x2F::Scale(size / 24, size / 24) * D2D1::Matrix3x2F::Translation(x, y) * *D2D1::Matrix3x2F::ReinterpretBaseType(&was));
        ink->SetColor(k);
        if (ID2D1PathGeometry* g = shape(which)) target->DrawGeometry(g, ink.Get(), stroke, round.Get());
        target->SetTransform(was);
    }
    float ease(float now, float to, double dt, float rate, float near_) {
        now += (to - now) * float(1 - std::exp(-dt * rate));
        if (std::fabs(to - now) < near_) return to;
        moving = true;
        return now;
    }

    // ---- parts ----
    void palette(const Colours& k) {
        c = k;
        c.top |= 0xFF, c.base |= 0xFF, c.text |= 0xFF, c.dim |= 0xFF, c.accent |= 0xFF;
        raised = mix(c.base, c.text, .075f);
        focus = mix(c.base, c.text, .16f);
        line = mix(c.base, c.text, .12f);
        // What is read stays readable whatever the theme: quiet text on the page, text and icons on the accent.
        for (int i = 0; i < 12 && contrast(c.dim, c.base) < 5.5f; ++i) c.dim = mix(c.dim, c.text, .15f);
        const uint32_t dark = mix(c.base, 0x000000FF, .5f);
        onAccent = contrast(0xFFFFFFFF, c.accent) >= 3.6f ? 0xFFFFFFFF : dark;
    }
    void backdrop() {
        target->Clear(rgb(c.base));
        ComPtr<ID2D1GradientStopCollection> stops;
        ComPtr<ID2D1LinearGradientBrush> fade;
        const D2D1_GRADIENT_STOP s[] = {{0, rgb(c.top, .85f)}, {1, rgb(c.top, 0)}};
        if (SUCCEEDED(target->CreateGradientStopCollection(s, 2, &stops)) &&
            SUCCEEDED(target->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(Point2F(0, 0), Point2F(0, 420)), stops.Get(), &fade)))
            target->FillRectangle(RectF(0, 0, kW, 420), fade.Get());
    }
    void toggle(float right, float mid, float at) {
        constexpr float w = 52, h = 30;
        const float x = right - w, y = mid - h / 2;
        const uint32_t off = mix(c.base, c.text, .24f);
        box(x, y, w, h, h / 2, rgb(mix(off, c.accent, at)));
        ink->SetColor(rgb(mix(c.text, onAccent, at)));
        target->FillEllipse(D2D1::Ellipse(Point2F(x + h / 2 + (w - h) * at, mid), 11, 11), ink.Get());
    }
    void quickTile(const Quick& q, const Words& say, int i, float x, float y, float w, float h, bool here, double dt) {
        knobs[i] = knobs[i] < 0 ? float(q.on) : ease(knobs[i], float(q.on), dt, 16, .01f);
        const float on = knobs[i];
        box(x, y, w, h, 18, rgb(mix(raised, c.accent, on)));
        const uint32_t words = mix(c.text, onAccent, on), quiet = mix(c.dim, onAccent, on);
        icon(q.icon, x + 18, y + 16, 34, rgb(words, q.there ? 1.f : .4f));
        text(q.there ? (q.on ? say.on : say.off) : say.missing, fine, x + 60, y + 16, w - 78, 34, rgb(quiet), DWRITE_TEXT_ALIGNMENT_TRAILING);
        text(q.label, strong, x + 18, y + h - 50, w - 32, 40, rgb(words, q.there ? 1.f : .4f));
        if (here) ring(x - 5, y - 5, w + 10, h + 10, 23, 3, rgb(c.text));
    }
    void quickButton(const Quick& q, float x, float y, float w, float h, bool here) {
        box(x, y, w, h, 18, rgb(q.pressed ? c.accent : raised));
        const uint32_t words = q.pressed ? onAccent : c.text;
        icon(q.icon, x + w / 2 - 15, y + 16, 30, rgb(words, q.there ? 1.f : .4f));
        text(q.label, fine, x + 4, y + h - 42, w - 8, 34, rgb(words, q.there ? 1.f : .4f), DWRITE_TEXT_ALIGNMENT_CENTER);
        if (here) ring(x - 5, y - 5, w + 10, h + 10, 23, 3, rgb(c.text));
    }
    void row(const Row& r, float y, bool here) {
        const float x = kEdge - 12, w = kW - 2 * x, mid = y + kRow / 2;
        if (here) box(x, y + 2, w, kRow - 4, 16, rgb(focus));
        float left = kEdge + 4, right = kW - kEdge - 6;
        const bool off = r.tag == RowTag::Missing, info = r.kind == RowKind::Info;
        const float alpha = off ? .45f : 1.f;
        if (r.icon != Icon::None) {
            icon(r.icon, left, mid - 14, 28, rgb(here ? c.text : c.dim, alpha));
            left += 46;
        }
        switch (r.kind) {
        case RowKind::Switch: toggle(right, mid, r.on ? 1.f : 0.f); right -= 66; break;
        case RowKind::Link:
            icon(Icon::Page, right - 20, mid - 12, 24, rgb(here ? c.text : c.muted));
            right -= 28;
            break;
        default: break;
        }
        if (r.swatch) {
            box(right - 30, mid - 13, 26, 26, 8, rgb(r.swatch | 0xFF));
            ring(right - 30, mid - 13, 26, 26, 8, 1.5f, rgb(c.text, .25f));
            right -= 40;
        }
        if (r.tag != RowTag::None && !here) {  // the focused row says it in words below
            ink->SetColor(rgb(off ? c.muted : c.warn));
            target->FillEllipse(D2D1::Ellipse(Point2F(right - 6, mid), 4, 4), ink.Get());
            right -= 22;
        }
        if (!r.value.empty()) {
            const bool arrows = here && r.steps && r.kind != RowKind::Switch;
            const float room = arrows ? 56.f : 0.f, want = width(r.value, body), most = (right - left) * (info ? .62f : .52f) - room;
            const float vw = std::min(want + 2, most);
            if (arrows) {
                icon(Icon::Page, right - 20, mid - 12, 24, rgb(c.accent), 2.4f);
                icon(Icon::Left, right - vw - 56, mid - 12, 24, rgb(c.accent), 2.4f);
                text(r.value, body, right - vw - 28, y, vw, kRow - 2, rgb(c.text), DWRITE_TEXT_ALIGNMENT_CENTER);
            } else text(r.value, body, right - vw, y, vw, kRow - 2, rgb(here ? c.text : c.dim, alpha), DWRITE_TEXT_ALIGNMENT_TRAILING);
            right -= vw + room + 14;
        }
        text(r.label, body, left, y, right - left, kRow - 2, rgb(info && !here ? c.dim : c.text, alpha));
        if (r.kind == RowKind::Slider) {
            const float a = kEdge + 4, b = kW - kEdge - 6, by = y + kRow - 11;
            box(a, by, b - a, 4, 2, rgb(mix(c.base, c.text, here ? .3f : .16f)));
            if (r.part > 0) box(a, by, std::max(4.f, (b - a) * std::min(1.f, r.part)), 4, 2, rgb(c.accent, here ? 1.f : .7f));
        }
    }
    // The rows from TOP to BOTTOM; HEAD: how much of the page is above the first row and scrolls with it
    void rows(const Model& m, float top, float bottom, float head, double dt) {
        const float room = bottom - top, all = head + float(m.total) * kRow;
        const float y0 = m.quickAt >= 0 ? 0 : head + float(m.at) * kRow;
        float want = scroll;
        if (page != m.page) want = scroll = 0;
        if (m.quickAt >= 0) want = 0;
        else {
            const float margin = m.total > 3 ? kRow * .9f : 0;  // the next row shows, so the list reads as one that goes on
            if (y0 - margin < want) want = y0 - margin;
            if (y0 + kRow + margin > want + room) want = y0 + kRow + margin - room;
        }
        want = std::clamp(want, 0.f, std::max(0.f, all - room));
        if (page != m.page) scroll = want;
        if (std::fabs(want - scroll) > room) scroll = want > scroll ? want - room * .5f : want + room * .5f;  // a far jump: only its end slides
        scroll = ease(scroll, want, dt, 18, .4f);
        page = m.page;
        for (int i = 0; i < int(m.rows.size()); ++i) {
            const float y = top + head + float(m.first + i) * kRow - scroll;
            if (y + kRow <= top || y >= bottom) continue;
            row(m.rows[size_t(i)], y, m.quickAt < 0 && m.first + i == m.at);
        }
        if (all > room + 1) {
            const float h = std::max(48.f, (room - 16) * room / all), y = top + 8 + (room - 16 - h) * scroll / (all - room);
            box(kW - 9, y, 4, h, 2, rgb(c.text, .28f));
        }
    }
    void home(const Model& m, double dt) {
        constexpr float top = 126, bottom = kH - 26;
        if (logo) {
            const auto s = logo->GetSize();
            constexpr float h = 62;
            target->DrawBitmap(logo.Get(), RectF(kEdge - 2, 42, kEdge - 2 + h * s.width / s.height, 42 + h), 1, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
        } else text(L"Kerosene", title, kEdge, 42, 300, 62, rgb(c.text));
        text(m.activeText, fine, 280, 58, kW - 280 - kEdge, 40, rgb(c.dim), DWRITE_TEXT_ALIGNMENT_TRAILING);
        target->PushAxisAlignedClip(RectF(0, top - 8, kW, kH), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        const float head = 2 * kTile + 3 * kGap + 100 + 20, tw = (kW - 2 * kEdge - kGap) / 2, bw = (kW - 2 * kEdge - 3 * kGap) / 4;
        rows(m, top, bottom, head, dt);
        const float y = top - scroll;
        if (y + head > top) {
            for (int i = 0; i < kSwitches; ++i)
                quickTile(m.quick[i], m.words, i, kEdge + float(i % 2) * (tw + kGap), y + float(i / 2) * (kTile + kGap), tw, kTile, m.quickAt == i, dt);
            for (int i = 0; i < kButtons; ++i)
                quickButton(m.quick[kSwitches + i], kEdge + float(i) * (bw + kGap), y + 2 * (kTile + kGap), bw, 100, m.quickAt == kSwitches + i);
        }
        target->PopAxisAlignedClip();
    }
    void list(const Model& m, double dt) {
        icon(Icon::Left, kEdge - 8, 62, 32, rgb(c.dim), 2.1f);
        text(m.up, fine, kEdge + 32, 34, kW - 2 * kEdge - 32, 30, rgb(c.dim));
        const std::wstring count = m.total > 1 ? std::to_wstring(m.at + 1) + L" / " + std::to_wstring(m.total) : std::wstring();
        const float cw = width(count, fine);
        text(count, fine, kW - kEdge - cw, 62, cw, 44, rgb(c.dim), DWRITE_TEXT_ALIGNMENT_TRAILING);
        text(m.title, title, kEdge + 32, 58, kW - 2 * kEdge - 32 - cw - 16, 50, rgb(c.text));
        const bool about = !m.about.empty();
        const float bottom = about ? kAboutTop - 12 : kH - 26;
        target->PushAxisAlignedClip(RectF(0, kPageTop - 14, kW, bottom), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        if (m.total > 0) rows(m, kPageTop - 14, bottom, 0, dt);
        else text(m.words.empty, body, kEdge, kPageTop, kW - 2 * kEdge, kRow, rgb(c.dim));
        target->PopAxisAlignedClip();
        if (!about) return;
        ink->SetColor(rgb(line));
        target->FillRectangle(RectF(kEdge, kAboutTop, kW - kEdge, kAboutTop + 1.5f), ink.Get());
        float y = kAboutTop + 14;
        for (const Row& r : m.rows)
            if (&r - m.rows.data() == m.at - m.first && r.tag != RowTag::None) {
                const bool off = r.tag == RowTag::Missing;
                text(off ? m.words.notHere : m.words.experimental, fine, kEdge, y - 4, kW - 2 * kEdge, 30, rgb(off ? c.dim : c.warn));
                y += 32;
            }
        // As many whole lines as fit, the last one cut with dots
        ComPtr<IDWriteTextLayout> l;
        const float w = kW - 2 * kEdge, h = std::floor((kH - 22 - y) / 28) * 28;
        if (FAILED(write->CreateTextLayout(m.about.c_str(), UINT32(m.about.size()), para.Get(), w, h, &l))) return;
        ComPtr<IDWriteInlineObject> dots;
        const DWRITE_TRIMMING trim{DWRITE_TRIMMING_GRANULARITY_WORD, 0, 0};
        if (SUCCEEDED(write->CreateEllipsisTrimmingSign(para.Get(), &dots))) l->SetTrimming(&trim, dots.Get());
        ink->SetColor(rgb(c.dim));
        target->DrawTextLayout(Point2F(kEdge, y), l.Get(), ink.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
    }
    void typing(const Model& m) {
        ink->SetColor(rgb(c.base, .82f));
        target->FillRectangle(RectF(0, 0, kW, kH), ink.Get());
        constexpr float h = 268, y = 250, x = kEdge, w = kW - 2 * kEdge;
        box(x, y, w, h, 22, rgb(raised));
        icon(Icon::Keyboard, x + 22, y + 24, 36, rgb(c.dim));
        text(m.typing, strong, x + 72, y + 20, w - 92, 44, rgb(c.text));
        box(x + 20, y + 86, w - 40, 66, 14, rgb(c.base));
        ring(x + 20, y + 86, w - 40, 66, 14, 2, rgb(c.accent));
        // The caret stays in view in a long text
        const float tw = width(m.typed, body), room = w - 80;
        const float at = width(m.typed.substr(0, size_t(std::max(0, m.typedAt))), body);
        target->PushAxisAlignedClip(RectF(x + 36, y + 86, x + 44 + room, y + 152), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        const float left = x + 38 - std::max(0.f, std::min(at, tw) - room);
        if (m.typedAll && tw > 0) box(left - 2, y + 101, tw + 4, 36, 4, rgb(c.accent, .4f));
        text(m.typed, body, left, y + 86, tw + 4, 62, rgb(c.text));
        box(left + at + 1, y + 103, 3, 32, 1.5f, rgb(c.accent));
        target->PopAxisAlignedClip();
        text(m.words.type, fine, x + 22, y + 170, w - 44, 32, rgb(c.dim));
        text(m.words.finish, fine, x + 22, y + 204, w - 44, 32, rgb(c.dim));
    }
    const uint32_t* draw(const Model& m, double now) {
        if (!start()) return nullptr;
        const double dt = last > 0 ? std::clamp(now - last, 0.0, .1) : 0;
        last = now;
        moving = false;
        palette(m.colours);
        target->BeginDraw();
        target->SetTransform(D2D1::Matrix3x2F::Identity());
        backdrop();
        if (m.home) home(m, dt);
        else list(m, dt);
        if (!m.typing.empty()) typing(m);
        return finish();
    }
    const uint32_t* drawName(const Model& m) {
        if (!start()) return nullptr;
        palette(m.colours);
        last = 0;
        target->BeginDraw();
        target->SetTransform(D2D1::Matrix3x2F::Identity());
        target->Clear(ColorF(0, 0.f));
        constexpr float w = 176, h = 54, y = 868;
        const float x = (kW - w) / 2;
        box(x, y, w, h, 12, rgb(raised, .96f));
        text(L"Kerosene", strong, x, y - 2, w, h, rgb(c.text), DWRITE_TEXT_ALIGNMENT_CENTER);
        return finish();
    }
};

Screen::Screen(std::wstring logo, std::wstring mark) : p(new Painter) { p->logoFile = std::move(logo), p->markFile = std::move(mark); }
Screen::~Screen() = default;
const uint32_t* Screen::draw(const Model& m, double seconds) { return p->draw(m, seconds); }
const uint32_t* Screen::drawName(const Model& m) { return p->drawName(m); }
bool Screen::moving() const { return p->moving; }
std::string Screen::error() const { return p->error; }

}  // namespace phoneapp
#endif  // _MSC_VER
