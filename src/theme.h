// Renkler, yazı tipi ve küçük çizim yardımcıları
#pragma once
#include "app.h"
#include <gdiplus.h>
using namespace Gdiplus;

struct Theme { Color bg, surf, ink, mut, line, cell, well, level, edge, thumb, curve, bar, barMut, barWell, hot; };
static Color rgb(unsigned v) { return Color(255, v >> 16 & 255, v >> 8 & 255, v & 255); }
static const Theme LIGHT = {rgb(0xEDF0F3), rgb(0xFFFFFF), rgb(0x16212C), rgb(0x55636F), rgb(0xD3DAE1), rgb(0xA9B4BE), rgb(0xD9E0E6), rgb(0x34495B), rgb(0xC79A00), rgb(0x16212C), rgb(0x16212C), rgb(0x16212C), rgb(0xA9B5C0), rgb(0x26343F), rgb(0xE2E7EC)};
static const Theme DARK = {rgb(0x1B262E), rgb(0x23313A), rgb(0xEEF3F6), rgb(0xA3B2BD), rgb(0x34454F), rgb(0x4A5C68), rgb(0x141D23), rgb(0x7FA0B5), rgb(0xFFC800), rgb(0xEEF3F6), rgb(0xFFC800), rgb(0x131C22), rgb(0xA3B2BD), rgb(0x23313A), rgb(0x2D3D48)};
static const Color YEL = rgb(0xFFC800), YELHOT = rgb(0xFFD74A), INK = rgb(0x16212C), WHITE = rgb(0xFFFFFF), RECRED = rgb(0xE04B42);
static const Theme* T = &DARK; static bool darkNow = true;
static Color danger() { return darkNow ? rgb(0xFF8A80) : rgb(0xB42323); }

static bool windowsDark() { DWORD v = 1, n = sizeof v; RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &v, &n); return v == 0; }
static void pickTheme(int mode) { // 0: Windows'a uy, 1: açık, 2: koyu
    darkNow = mode == 2 || (mode == 0 && windowsDark()); T = darkNow ? &DARK : &LIGHT;
    if (HMODULE ux = LoadLibraryW(L"uxtheme.dll")) { // menüler de aynı temada açılsın
        typedef int(WINAPI * Mode)(int); typedef void(WINAPI * Flush)();
        if (Mode f = (Mode)(void*)GetProcAddress(ux, MAKEINTRESOURCEA(135))) f(darkNow ? 2 : 3); if (Flush f = (Flush)(void*)GetProcAddress(ux, MAKEINTRESOURCEA(136))) f();
    }
}

// Public Sans (OFL, yalnızca Latin harfleri) programın içinde gelir; yüklenemezse Segoe UI kullanılır
static const FontFamily* family(bool semi) {
    static PrivateFontCollection set; static int state[2] = {0, 0}; static FontFamily alt[2] = {FontFamily(L"Segoe UI"), FontFamily(L"Segoe UI Semibold")}, last(L"Arial"); static bool loaded = false;
    if (!loaded) {
        loaded = true; HMODULE me = GetModuleHandleW(nullptr);
        for (int id : {10, 11}) if (HRSRC r = FindResourceW(me, MAKEINTRESOURCEW(id), RT_RCDATA)) set.AddMemoryFont(LockResource(LoadResource(me, r)), (INT)SizeofResource(me, r));
        const wchar_t* names[2] = {L"Ses Masasi Metin", L"Ses Masasi Baslik"}; for (int i = 0; i < 2; i++) { FontFamily t(names[i], &set); if (t.IsAvailable()) { state[i] = 1; } }
    }
    static FontFamily own[2] = {FontFamily(L"Ses Masasi Metin", &set), FontFamily(L"Ses Masasi Baslik", &set)};
    return state[semi] ? &own[semi] : alt[semi].IsAvailable() ? &alt[semi] : &last;
}
enum { LEFT, CENTER, RIGHT };
static void text(Graphics& g, const S& s, RectF r, float px, Color c, int align = LEFT, bool semi = false, bool wrap = false) {
    Font f(family(semi), px, FontStyleRegular, UnitPixel); SolidBrush br(c); StringFormat sf(StringFormat::GenericTypographic());
    sf.SetAlignment((StringAlignment)align); sf.SetLineAlignment(wrap ? StringAlignmentNear : StringAlignmentCenter); sf.SetTrimming(StringTrimmingEllipsisCharacter); sf.SetFormatFlags(wrap ? 0 : StringFormatFlagsNoWrap); g.DrawString(s.c_str(), -1, &f, r, &sf, &br);
}
static float textWidth(const S& s, float px, bool semi) { HDC dc = GetDC(nullptr); float w; { Graphics g(dc); g.SetPageUnit(UnitPixel); Font f(family(semi), px, FontStyleRegular, UnitPixel); RectF b; g.MeasureString(s.c_str(), -1, &f, PointF(0, 0), StringFormat::GenericTypographic(), &b); w = b.Width; } ReleaseDC(nullptr, dc); return w; }
static void box(Graphics& g, RectF r, float rad, const Color* fill, const Color* line = nullptr, float lw = 1, bool dash = false) {
    if (line) { float k = lw / 2; r = RectF(r.X + k, r.Y + k, r.Width - lw, r.Height - lw); }
    GraphicsPath q; float d = rad * 2; q.AddArc(r.X, r.Y, d, d, 180, 90); q.AddArc(r.GetRight() - d, r.Y, d, d, 270, 90); q.AddArc(r.GetRight() - d, r.GetBottom() - d, d, d, 0, 90); q.AddArc(r.X, r.GetBottom() - d, d, d, 90, 90); q.CloseFigure();
    if (fill) { SolidBrush b(*fill); g.FillPath(&b, &q); } if (line) { Pen p(*line, lw); if (dash) p.SetDashStyle(DashStyleDash); g.DrawPath(&p, &q); }
}

enum Icon { IcoSpeaker, IcoMuted, IcoCheck, IcoDown, IcoPlus, IcoMore, IcoSettings };
static void icon(Graphics& g, Icon i, float cx, float cy, float size, Color c, float w = 1.8f) { // 24 birimlik ızgarada çizilir
    float k = size / 24; Pen p(c, w * size / 20); p.SetStartCap(LineCapRound); p.SetEndCap(LineCapRound); p.SetLineJoin(LineJoinRound); SolidBrush b(c);
    auto X = [&](float x) { return cx + (x - 12) * k; }; auto Y = [&](float y) { return cy + (y - 12) * k; };
    auto line = [&](std::initializer_list<float> v, bool close = false) { std::vector<PointF> q; for (auto it = v.begin(); it != v.end(); it += 2) q.push_back(PointF(X(it[0]), Y(it[1]))); if (close) g.DrawPolygon(&p, q.data(), (INT)q.size()); else g.DrawLines(&p, q.data(), (INT)q.size()); };
    switch (i) {
    case IcoSpeaker: case IcoMuted: line({4, 9.5f, 4, 14.5f, 7.5f, 14.5f, 12, 18.5f, 12, 5.5f, 7.5f, 9.5f}, true);
        if (i == IcoMuted) { line({16, 9.5f, 21, 14.5f}); line({21, 9.5f, 16, 14.5f}); } else { g.DrawArc(&p, X(10), Y(8), 8 * k, 8 * k, -45.f, 90.f); g.DrawArc(&p, X(5.5f), Y(4), 16 * k, 16 * k, -45.f, 90.f); } break;
    case IcoCheck: line({5, 12.5f, 9.5f, 17, 19, 7.5f}); break;
    case IcoDown: line({7, 10, 12, 15, 17, 10}); break;
    case IcoPlus: line({12, 6, 12, 18}); line({6, 12, 18, 12}); break;
    case IcoMore: for (float x : {6.f, 12.f, 18.f}) g.FillEllipse(&b, X(x) - 1.7f, Y(12) - 1.7f, 3.4f, 3.4f); break;
    case IcoSettings: line({4, 7, 13, 7}); line({17, 7, 20, 7}); line({4, 17, 7, 17}); line({11, 17, 20, 17}); g.DrawEllipse(&p, X(13), Y(5), 4 * k, 4 * k); g.DrawEllipse(&p, X(7), Y(15), 4 * k, 4 * k); break;
    }
}
