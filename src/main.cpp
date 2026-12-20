// Ses Masası - arayüz. Bütün pencere GDI+ ile çizilir; seviye göstergeleri ayrı katmanda yenilenir.
#define _WIN32_WINNT 0x0A00
#define INITGUID
#include "app.h"
#include <windowsx.h>
#include <gdiplus.h>
#include <dwmapi.h>
#include <shellapi.h>
using namespace Gdiplus;

static const wchar_t *APP = L"Ses Masası", *VERSION = L"1.1.0", *CLS = L"SesMasasiPencere";
enum { WM_DEVICES = WM_APP + 1, WM_TRAY, T_METER = 1, T_DEVICES, HK_MIC = 1 };
enum { ID_SHOW = 1, ID_POWER, ID_MIC, ID_REC, ID_EXIT, ID_AUTORUN, ID_TRAY, ID_HOTKEY, ID_FOLDER, ID_SOUND, ID_RESET, ID_CABLE,
       ID_FULL, ID_SCENE, ID_SYNC, ID_SYNC_NEXT, ID_SYNC_CANCEL, ID_SYNC_STEP, ID_DEV = 1000, ID_SCENES = 2000, ID_SCENES_DEL = 3000, ID_SCENE_SAVE = 4000, ID_SCENE_NEW }; // ID_SYNC_STEP: adım Control::def içinde

// ---- Ölçüler ve renkler
const float W0 = 1128, H0 = 716, TOP = 58, PY = 100, PH = 566, SW = 196, BW = 110, SX = 18, BX = 646, FY = 300, FH = 244;
static float stripX(int i) { return SX + i * (SW + 10); }
static float busX(int b) { return BX + b * (BW + 8); }
static const Color cBg(255, 12, 12, 12), cPanel(255, 25, 25, 24), cWell(255, 10, 10, 10), cEdge(255, 52, 51, 47), cText(255, 244, 242, 234), cDim(255, 158, 155, 144), cOff(255, 92, 90, 84), cYel(255, 255, 200, 0), cInk(255, 18, 16, 8), cRed(255, 240, 62, 44);

enum Kind { Knob, Fader, Toggle, Pick, Button, Slider };
struct Control {
    Kind kind; int panel; RectF r; const wchar_t *label, *help; std::atomic<float>* v; float lo, hi, def; const wchar_t* unit; std::atomic<bool>* b; int id; // id: yol numarası ya da düğme komutu
};
enum { PANEL_TOP = STRIPS + BUSES, PANEL_HELP, PANEL_SYNC, PANELS };
static App* A; static HWND W; static std::vector<Control> C; static unsigned dirty = ~0u;
static int hover = -1, drag = -1, focus = -1; static bool keys = false; static float dragPos, dragY, dragX; static S notice; static DWORD noticeUntil = 0;
static float sc = 1, ox = 0, oy = 0; static HDC layer[2]; static HBITMAP bmp[2]; static int lw = 0, lh = 0;
static struct Meter { float l = -60, r = -60, hold = -60; int wait = 0; } meter[STRIPS + BUSES];
static bool isBus(const Control& c) { return c.panel >= STRIPS && c.panel < PANEL_TOP; }
static int busOf(const Control& c) { return c.panel - STRIPS; }
static void touch(int panel) { dirty |= 1u << panel; }
static void say(const S& s, int ms = 6000) { notice = s; noticeUntil = GetTickCount() + ms; touch(PANEL_HELP); }

// Eşitleme: iki çıkışa aynı anda "tık" gider, kaydırıcı hangisi erkense onu bekletir
static struct Sync { bool on = false; int ref = 0, b = 1; float rel[BUSES] = {}, old[BUSES] = {}; bool live[BUSES] = {}; std::atomic<float> ms{0}; DWORD startAt = 0; } sync_;
static int nextBus(int after) { for (int b = after + 1; b < BUSES; b++) if (sync_.live[b]) return b; return -1; }
static bool visible(const Control& c) { return c.panel == PANEL_SYNC ? sync_.on : c.panel >= STRIPS || !sync_.on; }
static void command(int id);

static float taper(float db) { return db <= -60 ? 0.f : std::pow((std::min(db, 12.f) + 60) / 72, 1.5f); }
static float untaper(float p) { return p <= 0.002f ? -60.f : 72 * std::pow(p, 1 / 1.5f) - 60; }

// ---- Denetimler
static void build() {
    auto add = [](Kind k, int p, float x, float y, float w, float h, const wchar_t* l, const wchar_t* help) -> Control& { C.push_back({k, p, RectF(x, y, w, h), l, help, nullptr, 0, 0, 0, L"", nullptr, 0}); return C.back(); };
    auto val = [](Control& c, std::atomic<float>& v, float lo, float hi, const wchar_t* unit) { c.v = &v; c.lo = lo; c.hi = hi; c.unit = unit; };
    const wchar_t* eq[3] = {L"Kalın sesleri artırır ya da azaltır (140 Hz). Çift tık sıfırlar.", L"Orta sesleri, yani konuşmanın gövdesini ayarlar (1,2 kHz). Çift tık sıfırlar.", L"İnce sesleri artırır ya da azaltır (7 kHz). Çift tık sıfırlar."};
    for (int i = 0; i < STRIPS; i++) {
        StripParams& p = A->P.strip[i]; float x = stripX(i);
        add(Pick, i, x + 12, PY + 40, SW - 24, 30, L"", i == PC ? L"Hangi cihazın sesi alınsın? Otomatik seçiliyken Windows'un ana çıkışını izler." : L"Bu kanala bağlanacak mikrofonu ya da girişi seç.");
        const wchar_t* kl[3] = {L"Bas", L"Orta", L"Tiz"}; std::atomic<float>* kv[3] = {&p.bass, &p.mid, &p.treble};
        for (int k = 0; k < 3; k++) val(add(Knob, i, x + 12 + k * 57.3f, PY + 94, 57, 66, kl[k], eq[k]), *kv[k], -12, 12, L"dB");
        if (i == PC) val(add(Knob, i, x + 12, PY + 164, 57, 66, L"Kıs", L"Mikrofonda konuşurken bilgisayar sesini bu kadar kısar, susunca geri açar."), p.duck, 0, 30, L"dB");
        else val(add(Knob, i, x + 12, PY + 164, 57, 66, L"Kapı", L"Gürültü kapısı: konuşmadığında fan ve klavye sesini keser. Sesin kesiliyorsa azalt."), p.gate, 0, 10, L"");
        val(add(Knob, i, x + 69.3f, PY + 164, 57, 66, L"Sıkıştır", L"Kompresör: kısık sesi yükseltir, bağırmayı yumuşatır. Konuşma için 3 ile 5 arası iyidir."), p.comp, 0, 10, L"");
        val(add(Knob, i, x + 126.6f, PY + 164, 57, 66, L"Denge", L"Sesi sol ya da sağ kulağa kaydırır. Çift tık ortalar."), p.pan, -1, 1, L"");
        val(add(Fader, i, x + 62, FY + PY - 56, 44, FH, L"Ses", L"Kanalın ses düzeyi. Çift tık 0 dB yapar, Shift ile ince ayar."), p.gain, -60, 12, L"dB");
        const wchar_t* rl[ROUTES] = {L"A1", L"A2", L"A3", L"A4", L"Kayıt"};
        for (int r = 0; r < ROUTES; r++) { Control& c = add(Toggle, i, x + 124, FY + PY - 56 + r * 38.f, 60, 30, rl[r], r == REC ? L"Açıkken bu kanal kayıt dosyasına girer." : L"Açıkken bu kanal o çıkışa gider."); c.b = &p.route[r]; c.id = r + 1; }
        float by = PY + PH - 42; add(Toggle, i, x + 12, by, 54, 30, L"Mono", L"Sol ve sağı birleştirir. Tek kulaktan gelen mikrofonu iki kulağa verir.").b = &p.mono;
        add(Toggle, i, x + 71, by, 54, 30, L"Solo", L"Yalnızca solo kanalları duyulur. A1 sesi Windows'tan doğrudan alıyorsa etkilenmez.").b = &p.solo; Control& m = add(Toggle, i, x + 130, by, 54, 30, L"Sustur", L"Kanalı bütün çıkışlarda ve kayıtta susturur."); m.b = &p.mute; m.id = -1;
    }
    for (int b = 0; b < BUSES; b++) {
        BusParams& p = A->P.bus[b]; float x = busX(b); int n = STRIPS + b;
        add(Pick, n, x + 8, PY + 40, BW - 16, 30, L"", L"Bu çıkışa bağlanacak kulaklığı, hoparlörü ya da sanal kabloyu seç.");
        val(add(Knob, n, x + 6, PY + 94, 49, 66, L"Bas", L"Yalnızca bu kulaklığın kalın sesleri."), p.bass, -12, 12, L"dB"); val(add(Knob, n, x + 55, PY + 94, 49, 66, L"Tiz", L"Yalnızca bu kulaklığın ince sesleri."), p.treble, -12, 12, L"dB");
        val(add(Knob, n, x + 27, PY + 164, 56, 66, L"Geciktir", L"Bu çıkışı geciktirir. Geç çalan Bluetooth kulaklığa diğerlerini eşitlemek için."), p.delay, 0, 500, L"ms");
        val(add(Fader, n, x + 56, FY + PY - 56, 44, FH, L"Ses", L"Çıkışın ses düzeyi. Çift tık 0 dB yapar, Shift ile ince ayar."), p.gain, -60, 12, L"dB");
        float by = PY + PH - 42; add(Toggle, n, x + 8, by, 45, 30, L"Mono", L"Bu çıkışta sol ve sağı birleştirir.").b = &p.mono; Control& m = add(Toggle, n, x + 57, by, 45, 30, L"Sustur", L"Bu çıkışı susturur."); m.b = &p.mute; m.id = -1;
    }
    add(Button, PANEL_TOP, W0 - 810, 12, 180, 34, L"Sahne", L"Bütün düğme, fader ve yolları tek tıkla değiştirir. Kendi düzenini de kaydedebilirsin.").id = ID_SCENE;
    add(Button, PANEL_TOP, W0 - 622, 12, 150, 34, L"Tam denetim", L"Açıkken A1 dahil bütün çıkışlar mikserden geçer. Kapatınca Windows'un ana çıkışı eski haline döner.").id = ID_FULL;
    add(Button, PANEL_TOP, W0 - 464, 12, 84, 34, L"Eşitle", L"Kulaklıkların aynı anda çalmasını kulağınla ayarlarsın.").id = ID_SYNC;
    add(Button, PANEL_TOP, W0 - 372, 12, 124, 34, L"Kayıt", L"Kayıt yolu açık kanalları Müzik > Ses Masası klasörüne WAV olarak kaydeder.").id = ID_REC;
    add(Button, PANEL_TOP, W0 - 240, 12, 116, 34, L"Motor", L"Mikserin tamamını açar ya da kapatır. Kapalıyken yalnızca Windows'un ana çıkışı çalar.").id = ID_POWER;
    add(Button, PANEL_TOP, W0 - 116, 12, 98, 34, L"Ayarlar", L"Windows ile başlatma, tepsi, kısayol, kayıt klasörü.").id = 0;
    val(add(Slider, PANEL_SYNC, SX + 34, PY + 282, 540, 44, L"", L"Çift tık duyuyorsan kaydır. Shift ince ayar yapar, fare tekeri 1 ms oynatır."), sync_.ms, -400, 400, L"ms");
    const wchar_t* sl[4] = {L"-10", L"-1", L"+1", L"+10"}; for (int k = 0; k < 4; k++) { Control& c = add(Button, PANEL_SYNC, SX + 154 + k * 76.f, PY + 364, 68, 34, sl[k], L"Kaydırıcıyı bu kadar milisaniye oynatır."); c.id = ID_SYNC_STEP; c.def = (float)_wtoi(sl[k]); }
    add(Button, PANEL_SYNC, SX + 34, PY + PH - 62, 120, 36, L"Vazgeç", L"Gecikmeleri eşitlemeden önceki haline döndürür.").id = ID_SYNC_CANCEL;
    add(Button, PANEL_SYNC, SX + 414, PY + PH - 62, 160, 36, L"Bitti", L"Bu ayarı saklar. Kulaklık yeniden takılınca kendiliğinden gelir.").id = ID_SYNC_NEXT;
}
static bool onDirect(const Control& c) { return c.panel < STRIPS && c.kind == Toggle && c.id >= 1 && c.id <= BUSES && A->direct[c.id - 1]; } // Windows'un zaten çaldığı çıkışa giden yol
static bool enabled(const Control& c) {
    if (sync_.on && isBus(c) && c.kind != Fader) return false;
    if (onDirect(c)) return false;
    if (isBus(c) && A->direct[busOf(c)]) return c.kind == Pick || c.kind == Fader || c.id == -1;
    return true;
}
static float getPos(const Control& c) { // 0..1
    if (c.kind == Fader && isBus(c) && A->direct[busOf(c)]) { float v = 0; auto* e = A->vol[busOf(c)].p; if (e) e->GetMasterVolumeLevelScalar(&v); return v; }
    return c.kind == Fader ? taper(*c.v) : (*c.v - c.lo) / (c.hi - c.lo);
}
static void setPos(const Control& c, float p) {
    p = std::max(0.f, std::min(1.f, p));
    if (c.kind == Fader && isBus(c) && A->direct[busOf(c)]) { if (auto* e = A->vol[busOf(c)].p) e->SetMasterVolumeLevelScalar(p, nullptr); }
    else if (c.kind == Fader) { float d = untaper(p); *c.v = std::fabs(d) < .4f ? 0.f : d; }
    else { float v = c.lo + p * (c.hi - c.lo); if (c.kind == Slider) v = std::round(v); else if (c.lo < 0 && std::fabs(v) < (c.hi - c.lo) * .012f) v = 0; *c.v = v; }
    touch(c.panel);
}
static bool isOn(const Control& c) {
    if (onDirect(c)) return c.panel == PC;
    if (c.id == -1 && isBus(c) && A->direct[busOf(c)]) { BOOL m = FALSE; if (auto* e = A->vol[busOf(c)].p) e->GetMute(&m); return m; }
    return c.b && *c.b;
}
static S number(float v, int dec) { wchar_t b[32]; swprintf(b, 32, L"%.*f", dec, v); for (auto* q = b; *q; q++) if (*q == '.') *q = ','; return b; }
static S valueText(const Control& c) {
    if (c.kind == Fader && isBus(c) && A->direct[busOf(c)]) return L"%" + std::to_wstring((int)lrintf(getPos(c) * 100));
    float v = *c.v; if (c.kind == Fader) return v <= -60 ? L"kapalı" : (v > 0.05f ? L"+" : L"") + number(std::fabs(v) < .05f ? 0.f : v, 1) + L" dB";
    if (c.v == &A->P.strip[std::min<int>(c.panel, PC)].pan && c.panel < STRIPS) return std::fabs(v) < .01f ? L"orta" : (v < 0 ? L"sol " : L"sağ ") + std::to_wstring((int)lrintf(std::fabs(v) * 100));
    S u = *c.unit ? S(L" ") + c.unit : S(); if (c.lo == 0 && v < .05f) return L"kapalı";
    return (c.lo < 0 && v > .05f ? L"+" : L"") + number(std::fabs(v) < .05f ? 0.f : v, c.hi > 100 || c.lo < 0 || c.hi == 30 ? 0 : 1) + u;
}

// ---- Çizim
static S deviceText(int panel) {
    if (panel == PC && A->inId[PC].empty()) return L"Otomatik (ana çıkış)";
    const S& id = panel < STRIPS ? A->inId[panel] : A->busId[panel - STRIPS]; if (id.empty()) return panel < STRIPS ? L"Giriş seç" : L"Seç";
    auto* d = App::find(panel < STRIPS && panel != PC ? A->ins : A->outs, id); return d ? d->name : L"Bağlı değil";
}
static const FontFamily* family() { static FontFamily a(L"Bahnschrift"), b(L"Segoe UI"), d(L"Arial"); return a.IsAvailable() ? &a : b.IsAvailable() ? &b : &d; }
static void text(Graphics& g, const S& s, RectF r, float px, Color c, int align = 1, bool bold = false) {
    Font f(family(), px, bold ? FontStyleBold : FontStyleRegular, UnitPixel); SolidBrush br(c); StringFormat sf(StringFormat::GenericTypographic());
    sf.SetAlignment((StringAlignment)align); sf.SetLineAlignment(StringAlignmentCenter); sf.SetTrimming(StringTrimmingEllipsisCharacter); sf.SetFormatFlags(StringFormatFlagsNoWrap); g.DrawString(s.c_str(), -1, &f, r, &sf, &br);
}
static void box(Graphics& g, RectF r, float rad, const Brush* b, const Pen* p = nullptr) {
    GraphicsPath q; float d = rad * 2; q.AddArc(r.X, r.Y, d, d, 180, 90); q.AddArc(r.GetRight() - d, r.Y, d, d, 270, 90); q.AddArc(r.GetRight() - d, r.GetBottom() - d, d, d, 0, 90); q.AddArc(r.X, r.GetBottom() - d, d, d, 90, 90); q.CloseFigure();
    if (b) g.FillPath(b, &q); if (p) g.DrawPath(p, &q);
}
static void drawKnob(Graphics& g, const Control& c, bool hot, bool en) {
    float cx = c.r.X + c.r.Width / 2, cy = c.r.Y + 24, p = getPos(c), from = c.lo < 0 ? .5f : 0.f; Pen track(cEdge, 3.5f), arc(en ? cYel : cOff, 3.5f); RectF a(cx - 21, cy - 21, 42, 42);
    g.DrawArc(&track, a, 135, 270); if (std::fabs(p - from) > .004f) g.DrawArc(&arc, a, 135 + 270 * std::min(p, from), 270 * std::fabs(p - from));
    LinearGradientBrush body(PointF(0, cy - 16), PointF(0, cy + 16), en ? Color(255, 74, 73, 69) : Color(255, 44, 43, 41), Color(255, 30, 30, 28)); Pen rim(cWell, 1.5f); g.FillEllipse(&body, cx - 15, cy - 15, 30.f, 30.f); g.DrawEllipse(&rim, cx - 15, cy - 15, 30.f, 30.f);
    float w = (135 + 270 * p) * 0.0174533f; Pen tip(en ? cText : cOff, 2.6f); tip.SetStartCap(LineCapRound); tip.SetEndCap(LineCapRound); g.DrawLine(&tip, cx + cosf(w) * 6, cy + sinf(w) * 6, cx + cosf(w) * 12.5f, cy + sinf(w) * 12.5f);
    text(g, hot && en ? valueText(c) : S(c.label), RectF(c.r.X - 2, c.r.Y + 47, c.r.Width + 4, 17), 12.5f, !en ? cOff : hot ? cYel : cDim);
}
static void drawSlider(Graphics& g, const Control& c, bool hot) {
    float x = c.r.X + 12, w = c.r.Width - 24, y = c.r.Y + c.r.Height / 2, p = getPos(c); SolidBrush well(cWell), yel(cYel); Pen edge(cEdge, 1), zero(cYel, 1.5f);
    for (int k = 0; k <= 8; k++) g.DrawLine(k == 4 ? &zero : &edge, x + w * k / 8, y - (k == 4 ? 19 : 11), x + w * k / 8, y + (k == 4 ? 19 : 11));
    box(g, RectF(x - 4, y - 3, w + 8, 6), 3, &well, &edge); RectF k(x + w * p - 12, y - 19, 24, 38);
    LinearGradientBrush b(PointF(0, k.Y), PointF(0, k.GetBottom()), hot ? Color(255, 255, 214, 60) : Color(255, 255, 204, 20), Color(255, 214, 160, 0)); box(g, k, 4, &b); Pen mid(cInk, 2.5f); g.DrawLine(&mid, k.X + 12, k.Y + 6, k.X + 12, k.GetBottom() - 6);
}
static S busName(int b) { return L"A" + std::to_wstring(b + 1); }
static RectF capRect(const Control& c) { float h = 24, y = c.r.Y + (c.r.Height - h) * (1 - getPos(c)); return RectF(c.r.X + 3, y, c.r.Width - 6, h); }
static void drawFader(Graphics& g, const Control& c, bool hot) {
    float x = c.r.X + c.r.Width / 2, t = c.r.Y + 12, h = c.r.Height - 24; SolidBrush well(cWell); Pen edge(cEdge, 1), tick(cEdge, 1), zero(cYel, 1.5f);
    bool pct = isBus(c) && A->direct[busOf(c)];
    if (pct) for (int k = 0; k <= 10; k++) g.DrawLine(&tick, x - (k % 5 ? 9 : 15), t + h * k / 10, x + (k % 5 ? 9 : 15), t + h * k / 10);
    else for (float d : {12.f, 6.f, 0.f, -6.f, -12.f, -18.f, -24.f, -36.f, -48.f}) { float y = t + h * (1 - taper(d)); float q = d == 0 ? 17.f : 11.f; g.DrawLine(d == 0 ? &zero : &tick, x - q, y, x + q, y);
        if (d == 12 || d == 0 || d == -12 || d == -24 || d == -48) text(g, (d > 0 ? L"+" : L"") + std::to_wstring((int)d), RectF(x - 42, y - 7, 22, 14), 9.5f, d == 0 ? cYel : cDim, 2); }
    box(g, RectF(x - 3, t - 4, 6, h + 8), 3, &well, &edge);
    RectF k = capRect(c); SolidBrush sh(Color(120, 0, 0, 0)); box(g, RectF(k.X + 1, k.Y + 3, k.Width, k.Height), 4, &sh);
    LinearGradientBrush b(PointF(0, k.Y), PointF(0, k.GetBottom()), hot ? Color(255, 255, 214, 60) : Color(255, 255, 204, 20), Color(255, 214, 160, 0)); box(g, k, 4, &b); Pen mid(cInk, 2.5f); g.DrawLine(&mid, k.X + 5, k.Y + k.Height / 2, k.GetRight() - 5, k.Y + k.Height / 2);
}
static void drawToggle(Graphics& g, const Control& c, bool hot, bool en) {
    bool on = isOn(c); SolidBrush y(c.id == -1 ? cRed : cYel), n(hot ? Color(255, 52, 51, 48) : Color(255, 38, 38, 36)), lock(Color(255, 96, 78, 12)); Pen e(cEdge, 1);
    if (!en) { if (on) box(g, c.r, 5, &lock); else box(g, c.r, 5, nullptr, &e); } else box(g, c.r, 5, on ? &y : &n, on ? nullptr : &e);
    text(g, c.label, c.r, 13, !en ? (on ? cYel : cOff) : on ? (c.id == -1 ? Color(255, 255, 255, 255) : cInk) : cText, 1, on && en);
}
static S errorText(HRESULT h) {
    switch (h) {
    case AUDCLNT_E_DEVICE_IN_USE: case AUDCLNT_E_EXCLUSIVE_MODE_NOT_ALLOWED: return L"Başka program kullanıyor";
    case AUDCLNT_E_DEVICE_INVALIDATED: return L"Bağlantı koptu"; case AUDCLNT_E_UNSUPPORTED_FORMAT: return L"Ses biçimi uymuyor"; case E_ACCESSDENIED: return L"Mikrofon izni kapalı";
    } wchar_t b[40]; swprintf(b, 40, L"Hata 0x%08lX", (unsigned long)h); return b;
}
static S statusText(int panel, Color& c) {
    c = cDim; if (!A->power) return L"Motor kapalı"; bool bus = panel >= STRIPS; Node& n = bus ? (Node&)A->out[panel - STRIPS] : A->in[panel];
    if (bus && A->direct[panel - STRIPS]) { c = cYel; return L"Windows çalıyor"; }
    switch (n.state.load()) { case State::Live: c = cYel; if (panel == PC && A->guard.active() && A->systemPercent < 100) return A->systemPercent ? L"Windows sesi %" + std::to_wstring(A->systemPercent) : L"Windows'ta sessiz"; return bus ? L"Çalıyor" : L"Açık"; case State::Opening: return L"Bağlanıyor"; case State::Failed: c = cRed; return errorText(n.error); default: return L""; }
}
static void drawPanel(Graphics& g, int p) {
    if (p < STRIPS && sync_.on) return;
    SolidBrush bg(cBg), panel(cPanel), yel(cYel), well(cWell), top(Color(255, 38, 37, 35)); Pen edge(cEdge, 1);
    if (p == PANEL_TOP) {
        g.FillRectangle(&yel, 0.f, 0.f, W0, TOP); g.FillRectangle(&bg, 0.f, TOP, W0, PY - TOP);
        text(g, L"SES MASASI", RectF(SX + 2, 0, 320, TOP), 25, cInk, 0, true); text(g, L"Girişler", RectF(SX + 2, TOP + 8, 300, PY - TOP - 10), 15, cDim, 0); text(g, L"Çıkışlar", RectF(BX + 2, TOP + 8, 300, PY - TOP - 10), 15, cDim, 0);
    } else if (p == PANEL_SYNC) {
        g.FillRectangle(&bg, SX - 4, PY - 2, 616.f, PH + 4); if (!sync_.on) return; float x = SX + 34, w = 540; box(g, RectF(SX, PY, 608, PH), 8, &panel, &edge); S r = busName(sync_.ref), o = busName(sync_.b);
        text(g, L"Eşitle: " + r + L" ile " + o, RectF(x, PY + 20, w, 34), 24, cYel, 0, true); text(g, r + L"  " + deviceText(STRIPS + sync_.ref) + L"     " + o + L"  " + deviceText(STRIPS + sync_.b), RectF(x, PY + 54, w, 22), 14, cDim, 0);
        text(g, L"1.  Müziği duraklat.", RectF(x, PY + 92, w, 24), 16, cText, 0); text(g, L"2.  " + r + L" kulaklığını bir kulağına, " + o + L" kulaklığını diğerine tut.", RectF(x, PY + 118, w, 24), 16, cText, 0); text(g, L"3.  Çift tık duyuyorsan, tek tık olana kadar kaydır.", RectF(x, PY + 144, w, 24), 16, cText, 0);
        int ms = (int)lrintf(sync_.ms); text(g, ms ? (ms > 0 ? o : r) + L"  " + std::to_wstring(std::abs(ms)) + L" ms bekletiliyor" : S(L"İkisi de beklemiyor"), RectF(x, PY + 204, w, 40), 27, cText, 1, true);
        text(g, r + L" beklesin", RectF(x, PY + 258, 200, 20), 13, cDim, 0); text(g, o + L" beklesin", RectF(x + w - 200, PY + 258, 200, 20), 13, cDim, 2);
    } else if (p == PANEL_HELP) {
        float y = PY + PH; g.FillRectangle(&bg, 0.f, y, W0, H0 - y); S s; Color c = cDim; int h = drag >= 0 ? drag : hover >= 0 ? hover : keys ? focus : -1;
        if (!notice.empty()) { s = notice; c = cYel; }
        else if (h >= 0) { const Control& k = C[h];
            if (onDirect(k)) s = k.panel == PC ? L"Bu çıkış Windows'un ana çıkışı: bilgisayar sesini zaten doğrudan çalıyor." : L"Bu çıkışı Windows doğrudan çalıyor. Mikrofonu da buraya vermek için Tam denetim'i aç.";
            else if (!enabled(k)) s = L"Bu çıkışı Windows doğrudan çalıyor, bu ayar ona işlemez. Üstteki Tam denetim'i açarsan işler."; else if (isBus(k) && k.kind == Fader && A->direct[busOf(k)]) s = L"Bu çıkışın Windows ses düzeyi."; else s = k.help;
            if (k.kind == Pick) { S d = deviceText(k.panel); if (d != L"Seç" && d != L"Giriş seç") s = d + L".  " + s; } }
        else s = L"Bir düğmenin üstüne gel, ne işe yaradığı burada yazar.";
        text(g, s, RectF(SX + 2, y + 6, W0 - 2 * SX - 4, H0 - y - 10), 14, c, 0);
    } else {
        bool bus = p >= STRIPS; float x = bus ? busX(p - STRIPS) : stripX(p), w = bus ? BW : SW; RectF r(x, PY, w, PH); g.FillRectangle(&bg, RectF(x - 4, PY - 2, w + 8, PH + 4)); box(g, r, 8, &panel, &edge);
        const wchar_t* names[] = {L"Mikrofon", L"Ek giriş", L"Bilgisayar", L"A1", L"A2", L"A3", L"A4"}; text(g, names[p], RectF(x + 12, PY + 8, w - 24, 28), bus ? 20 : 18, cYel, bus ? 1 : 0, true);
        Color c; S s = statusText(p, c); text(g, s, RectF(x + 6, PY + 72, w - 12, 17), 11.5f, c); g.DrawLine(&edge, x + 12, PY + 234, x + w - 12, PY + 234);
        for (auto& k : C) if (k.panel == p && k.kind == Fader) text(g, valueText(k), RectF(x + 6, k.r.GetBottom() + 5, bus ? w - 12 : 112.f, 18), 13, cText);
    }
    for (int i = 0; i < (int)C.size(); i++) { const Control& c = C[i]; if (c.panel != p || !visible(c)) continue; bool hot = i == hover || i == drag || (keys && i == focus), en = enabled(c);
        if (c.kind == Knob) drawKnob(g, c, hot, en); else if (c.kind == Slider) drawSlider(g, c, hot); else if (c.kind == Fader) drawFader(g, c, hot); else if (c.kind == Toggle) drawToggle(g, c, hot, en);
        else if (c.kind == Pick) { box(g, c.r, 5, hot ? &top : &well, &edge); bool none = (p < STRIPS ? A->inId[p] : A->busId[p - STRIPS]).empty() && p != PC; text(g, deviceText(p), RectF(c.r.X + 8, c.r.Y, c.r.Width - 24, c.r.Height), 12.5f, none ? cYel : cText, 0); PointF t[3] = {{c.r.GetRight() - 14, c.r.Y + 13}, {c.r.GetRight() - 6, c.r.Y + 13}, {c.r.GetRight() - 10, c.r.Y + 18}}; SolidBrush a(cDim); g.FillPolygon(&a, t, 3); }
        else { bool rec = c.id == ID_REC && A->rec.on, pow = c.id == ID_POWER && A->power; SolidBrush ink(hot ? Color(255, 56, 50, 24) : cInk), red(cRed); box(g, c.r, 6, rec ? &red : &ink, p == PANEL_SYNC ? &edge : nullptr); S l = c.label;
            bool full = c.id == ID_FULL && A->guard.active(); if (c.id == ID_SCENE) l = A->scene.empty() ? S(L"Sahne seç") : L"Sahne: " + A->scene; if (c.id == ID_SYNC_NEXT && nextBus(sync_.b) >= 0) l = L"Sonraki: " + busName(nextBus(sync_.b));
            if (c.id == ID_POWER) l = A->power ? L"Motor açık" : L"Motor kapalı"; if (rec) { uint64_t t = A->rec.frames / 48000; wchar_t b[32]; swprintf(b, 32, L"Durdur %02d:%02d", (int)(t / 60), (int)(t % 60)); l = b; }
            bool led = c.id == ID_REC || c.id == ID_POWER || c.id == ID_FULL; if (led && !rec) { SolidBrush d(c.id == ID_REC ? cRed : pow || full ? cYel : cOff); g.FillEllipse(&d, c.r.X + 12, c.r.Y + 12, 10.f, 10.f); }
            text(g, l, led && !rec ? RectF(c.r.X + 20, c.r.Y, c.r.Width - 22, c.r.Height) : RectF(c.r.X + 8, c.r.Y, c.r.Width - 16, c.r.Height), 14.5f, rec ? Color(255, 255, 255, 255) : cYel, 1, true); }
        if (keys && i == focus) { Pen f(p == PANEL_TOP ? cText : cText, 1.5f); box(g, RectF(c.r.X - 2, c.r.Y - 2, c.r.Width + 4, c.r.Height + 4), 6, nullptr, &f); }
    }
}
struct MeterView { int l = -1, r = -1, hold = -1; bool operator!=(const MeterView& o) const { return l != o.l || r != o.r || hold != o.hold; } };
static const int SEG = 44; static MeterView shown[STRIPS + BUSES];
static MeterView view(int p) { const Meter& m = meter[p]; return {(int)lrintf(taper(m.l) * SEG), (int)lrintf(taper(m.r) * SEG), (int)(taper(m.hold) * SEG)}; }
static RECT meterRect(int p) { bool bus = p >= STRIPS; float x = bus ? busX(p - STRIPS) + 12 : stripX(p) + 14, y = FY + PY - 56 + 12; return {(LONG)(ox + x * sc), (LONG)(oy + y * sc), (LONG)(ox + (x + 25) * sc) + 1, (LONG)(oy + (y + FH - 24) * sc) + 1}; }
static void drawMeter(HDC dc, int p) { // saniyede 30 kez çalışır: düz GDI, GDI+'tan çok daha hafif
    static HBRUSH br[4] = {CreateSolidBrush(RGB(34, 33, 30)), CreateSolidBrush(RGB(186, 146, 0)), CreateSolidBrush(RGB(255, 200, 0)), CreateSolidBrush(RGB(240, 62, 44))};
    static int color[SEG]; if (!color[0]) for (int k = 0; k < SEG; k++) { float db = untaper((k + 1.f) / SEG); color[k] = db > -1 ? 3 : db > -14 ? 2 : 1; }
    RECT m = meterRect(p); MeterView v = view(p); shown[p] = v; float h = (float)(m.bottom - m.top) / SEG; int w = (int)(11 * sc), gap = std::max(1, (int)(1.4f * sc));
    for (int c = 0; c < 2; c++) for (int k = 0; k < SEG; k++) { int x = m.left + (int)(c * 14 * sc); RECT r = {x, m.top + (int)((SEG - 1 - k) * h), x + w, m.top + (int)((SEG - k) * h) - gap}; FillRect(dc, &r, br[k < (c ? v.r : v.l) || (v.hold && k == v.hold) ? color[k] : 0]); }
}
static void xform(Graphics& g) { g.SetSmoothingMode(SmoothingModeAntiAlias); g.SetPixelOffsetMode(PixelOffsetModeHalf); g.SetTextRenderingHint(TextRenderingHintAntiAlias); g.TranslateTransform(ox, oy); g.ScaleTransform(sc, sc); }
static void paint(HDC dc) {
    RECT r; GetClientRect(W, &r); if (r.right < 1 || r.bottom < 1) return;
    if (r.right != lw || r.bottom != lh || !layer[0]) {
        lw = r.right; lh = r.bottom; for (int i = 0; i < 2; i++) { if (!layer[i]) layer[i] = CreateCompatibleDC(dc); HBITMAP b = CreateCompatibleBitmap(dc, lw, lh); SelectObject(layer[i], b); if (bmp[i]) DeleteObject(bmp[i]); bmp[i] = b; }
        sc = std::min(lw / W0, lh / H0); ox = (lw - W0 * sc) / 2; oy = (lh - H0 * sc) / 2; Graphics g(layer[0]); g.Clear(cBg); SolidBrush y(cYel); if (ox > 0) g.FillRectangle(&y, 0.f, oy, (REAL)lw, TOP * sc); dirty = ~0u;
    }
    if (dirty) { Graphics g(layer[0]); xform(g); unsigned d = dirty; dirty = 0; if (d >> PANEL_TOP & 1) drawPanel(g, PANEL_TOP); if (d >> PANEL_SYNC & 1) drawPanel(g, PANEL_SYNC); for (int p = 0; p < PANEL_SYNC; p++) if (p != PANEL_TOP && d >> p & 1) drawPanel(g, p); }
    BitBlt(layer[1], 0, 0, lw, lh, layer[0], 0, 0, SRCCOPY); for (int p = sync_.on ? STRIPS : 0; p < STRIPS + BUSES; p++) drawMeter(layer[1], p); BitBlt(dc, 0, 0, lw, lh, layer[1], 0, 0, SRCCOPY);
}
static void paintMeters(HDC dc) { for (int p = sync_.on ? STRIPS : 0; p < STRIPS + BUSES; p++) if (view(p) != shown[p]) { RECT r = meterRect(p); drawMeter(layer[1], p); BitBlt(dc, r.left, r.top, r.right - r.left, r.bottom - r.top, layer[1], r.left, r.top, SRCCOPY); } }

// ---- Komutlar
static void refresh() { A->apply(); dirty = ~0u; }
static S runKey(bool* set = nullptr) { // Windows ile başlatma kaydı (yalnızca bu kullanıcı)
    HKEY k; wchar_t b[600] = L""; DWORD n = sizeof b; if (RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0, nullptr, 0, KEY_READ | KEY_WRITE, nullptr, &k, nullptr)) return L"";
    if (set) { if (*set) { wchar_t p[500]; GetModuleFileNameW(nullptr, p, 500); S v = L"\"" + S(p) + L"\" /tepsi"; RegSetValueExW(k, L"SesMasasi", 0, REG_SZ, (const BYTE*)v.c_str(), (DWORD)(v.size() + 1) * 2); } else RegDeleteValueW(k, L"SesMasasi"); }
    RegQueryValueExW(k, L"SesMasasi", nullptr, nullptr, (BYTE*)b, &n); RegCloseKey(k); return b;
}
static void tray(DWORD what, const wchar_t* info = nullptr) {
    NOTIFYICONDATAW n{}; n.cbSize = sizeof n; n.hWnd = W; n.uID = 1; n.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP; n.uCallbackMessage = WM_TRAY; n.hIcon = (HICON)LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_SHARED); lstrcpynW(n.szTip, APP, 128);
    if (info) { n.uFlags |= NIF_INFO; lstrcpynW(n.szInfoTitle, APP, 64); lstrcpynW(n.szInfo, info, 256); } Shell_NotifyIconW(what, &n);
}
static void show() { ShowWindow(W, IsIconic(W) ? SW_RESTORE : SW_SHOW); SetForegroundWindow(W); }
static void setHotkey() { UnregisterHotKey(W, HK_MIC); if (A->hotkey && !RegisterHotKey(W, HK_MIC, MOD_CONTROL | MOD_ALT | MOD_NOREPEAT, 'M')) { A->hotkey = false; say(L"Ctrl+Alt+M başka bir program tarafından kullanılıyor."); } }
// ---- Eşitleme
static void syncEnd(bool keep) {
    sync_.startAt = 0; if (!sync_.on) return; sync_.on = false; A->P.syncMask = -1; A->in[PC].click = false;
    if (!keep) for (int b = 0; b < BUSES; b++) A->P.bus[b].delay = sync_.old[b];
    A->save(); dirty = ~0u; hover = focus = -1; keys = false;
}
static void syncApply() { // kaydırıcıyı gecikmelere çevirir
    sync_.rel[sync_.b] = sync_.ms; float d[BUSES]; for (int b = 0; b < BUSES; b++) d[b] = A->P.bus[b].delay; alignDelays(sync_.rel, sync_.live, d); for (int b = 0; b < BUSES; b++) A->P.bus[b].delay = d[b];
}
static void syncPair(int b) { sync_.b = b; sync_.ms = std::max(-400.f, std::min(400.f, std::round(sync_.rel[b]))); A->P.syncMask = 1 << sync_.ref | 1 << b; dirty = ~0u; }
static void syncStart() {
    int n = 0, first = -1; for (int b = 0; b < BUSES; b++) { sync_.live[b] = A->out[b].state == State::Live; if (sync_.live[b]) { n++; if (first < 0) first = b; } }
    sync_.startAt = 0; if (n < 2 || A->in[PC].state != State::Live) { say(L"Eşitlemek için en az iki çıkış çalıyor olmalı."); return; }
    sync_.ref = first; for (int b = 0; b < BUSES; b++) { sync_.old[b] = A->P.bus[b].delay; sync_.rel[b] = sync_.old[b] - A->P.bus[first].delay; }
    sync_.on = true; A->in[PC].click = true; hover = -1; syncPair(nextBus(first));
}
static void fullOff(const wchar_t* why = nullptr) { A->full = false; bool ok = A->leaveFull(); A->save(); say(!ok ? L"Eski çıkış bulunamadı. Kulaklığını takınca kendiliğinden geri gelecek." : why ? why : L"Tam denetim kapandı, Windows'un ana çıkışı eski haline döndü.", 9000); dirty = ~0u; }
static bool fullOn() {
    switch (A->enterFull()) {
    case App::Done: A->full = true; A->save(); dirty = ~0u; say(L"Tam denetim açık: bütün çıkışlar mikserden geçiyor."); return true;
    case App::NoVirtual: command(ID_CABLE); break;
    case App::VoicemeeterOpen: say(L"Voicemeeter açıkken ses iki kez çalar. Önce Voicemeeter'ı kapat, sonra yeniden dene.", 10000); break;
    case App::Refused: say(L"Windows ana çıkışı değiştirmeye izin vermedi. Hiçbir ayarın değişmedi.", 10000); break;
    } return false;
}

// ---- Sahneler
static INT_PTR CALLBACK nameProc(HWND d, UINT m, WPARAM a, LPARAM l) {
    static S* out; static HBRUSH back = CreateSolidBrush(RGB(25, 25, 24)), field = CreateSolidBrush(RGB(10, 10, 10));
    switch (m) {
    case WM_INITDIALOG: { out = (S*)l; BOOL dk = TRUE; DwmSetWindowAttribute(d, 20, &dk, sizeof dk); SendDlgItemMessageW(d, 100, EM_SETLIMITTEXT, 24, 0); return TRUE; }
    case WM_CTLCOLORDLG: return (INT_PTR)back;
    case WM_CTLCOLORSTATIC: SetTextColor((HDC)a, RGB(244, 242, 234)); SetBkColor((HDC)a, RGB(25, 25, 24)); return (INT_PTR)back;
    case WM_CTLCOLOREDIT: SetTextColor((HDC)a, RGB(255, 200, 0)); SetBkColor((HDC)a, RGB(10, 10, 10)); return (INT_PTR)field;
    case WM_COMMAND:
        if (LOWORD(a) == IDOK) { wchar_t b[64] = L""; GetDlgItemTextW(d, 100, b, 64); *out = cleanName(b); if (out->empty()) { MessageBeep(MB_ICONWARNING); SetFocus(GetDlgItem(d, 100)); return TRUE; } EndDialog(d, 1); return TRUE; }
        if (LOWORD(a) == IDCANCEL) { EndDialog(d, 0); return TRUE; }
    } return FALSE;
}
static S menuText(S s) { for (size_t i = 0; (i = s.find(L'&', i)) != S::npos; i += 2) s.insert(i, 1, L'&'); return s; }
static void sceneMenu(const Control& c);

static void command(int id) {
    if (sync_.on && (id == ID_POWER || id == ID_REC || id == ID_FULL || id == ID_SCENE || id == ID_RESET)) syncEnd(true);
    switch (id) {
    case ID_FULL:
        if (A->guard.active()) fullOff(); else if (!A->power) say(L"Önce motoru aç."); else fullOn(); return;
    case ID_SYNC: {
        if (sync_.on) { syncEnd(true); return; } if (!A->power) { say(L"Önce motoru aç."); return; } if (A->rec.on) { say(L"Kayıt sürerken eşitleme yapılamaz."); return; }
        bool direct = false; for (bool d : A->direct) direct |= d; if (!direct) { syncStart(); return; }
        if (MessageBoxW(W, L"Windows'un kendi çaldığı çıkış geciktirilemediği için eşitleme Tam denetim ister.\n\nTam denetim açılsın mı?", L"Eşitle", MB_YESNO | MB_ICONQUESTION) == IDYES && fullOn()) sync_.startAt = GetTickCount() + 2500; // çıkışların açılmasını bekle
        return; }
    case ID_SYNC_NEXT: { int b = nextBus(sync_.b); if (b >= 0) syncPair(b); else { syncEnd(true); say(L"Eşitlendi. Bu kulaklıklar yeniden takılınca ayarları kendiliğinden gelir."); } return; }
    case ID_SYNC_CANCEL: syncEnd(false); return;

    case ID_SHOW: show(); break;
    case ID_POWER: A->power = !A->power; if (!A->power && A->rec.on) command(ID_REC); if (!A->power) A->leaveFull(); else if (A->full) A->enterFull(); refresh(); break;
    case ID_MIC: A->P.strip[MIC].mute = !A->P.strip[MIC].mute; touch(MIC); break;
    case ID_REC:
        if (A->rec.on) { A->rec.stop(); say(L"Kaydedildi: " + A->rec.path, 10000); } else if (!A->power) say(L"Kayıt için önce motoru aç."); else if (A->record()) say(L"Kayıt başladı.", 2500); else say(L"Kayıt dosyası oluşturulamadı: " + A->rec.path, 10000);
        touch(PANEL_TOP); break;
    case ID_EXIT: DestroyWindow(W); return;
    case ID_AUTORUN: { bool on = runKey().empty(); runKey(&on); break; }
    case ID_TRAY: A->trayOnClose = !A->trayOnClose; break;
    case ID_HOTKEY: A->hotkey = !A->hotkey; setHotkey(); break;
    case ID_FOLDER: ShellExecuteW(W, L"open", A->recFolder().c_str(), nullptr, nullptr, SW_SHOWNORMAL); break;
    case ID_SOUND: ShellExecuteW(W, L"open", L"ms-settings:sound", nullptr, nullptr, SW_SHOWNORMAL); break;
    case ID_RESET:
        if (MessageBoxW(W, L"Bütün düğme ve fader ayarları sıfırlansın mı? Seçtiğin cihazlar ve yollar kalır.", APP, MB_YESNO | MB_ICONQUESTION) == IDYES) { for (auto& c : C) { if (c.v) *c.v = c.def; if (c.b && c.panel < PANEL_TOP && c.id <= 0) *c.b = false; } dirty = ~0u; } break;
    case ID_CABLE:
        if (MessageBoxW(W, L"Tam denetim için bilgisayarda bir sanal ses kablosu gerekiyor, bulunamadı.\n\n1. Ücretsiz VB-CABLE programını kur (vb-audio.com).\n2. Bilgisayarı yeniden başlat.\n3. Tam denetim düğmesine yeniden bas, gerisini program yapar.\n\nVB-CABLE sayfası açılsın mı?", L"Tam denetim", MB_YESNO | MB_ICONINFORMATION) == IDYES) ShellExecuteW(W, L"open", L"https://vb-audio.com/Cable/", nullptr, nullptr, SW_SHOWNORMAL); break;
    }
    if (id != ID_SHOW && id != ID_SOUND && id != ID_FOLDER) A->save();
}
static POINT below(const Control& c) { POINT p = {(LONG)(ox + c.r.X * sc), (LONG)(oy + (c.r.GetBottom() + 3) * sc)}; ClientToScreen(W, &p); return p; }
static void settingsMenu(const Control& c) {
    HMENU m = CreatePopupMenu(); auto item = [&](int id, const wchar_t* t, bool on = false) { AppendMenuW(m, MF_STRING | (on ? MF_CHECKED : 0), id, t); }; auto line = [&] { AppendMenuW(m, MF_SEPARATOR, 0, nullptr); };
    item(ID_AUTORUN, L"Windows ile başlat", !runKey().empty()); item(ID_TRAY, L"Kapatınca tepside çalışmaya devam et", A->trayOnClose); item(ID_HOTKEY, L"Ctrl+Alt+M mikrofonu sustursun", A->hotkey); line();
    item(ID_FOLDER, L"Kayıt klasörünü aç"); item(ID_SOUND, L"Windows ses ayarları"); line(); item(ID_RESET, L"Düğmeleri sıfırla..."); item(ID_EXIT, L"Çıkış"); S v = S(APP) + L" " + VERSION; line(); AppendMenuW(m, MF_STRING | MF_GRAYED, 0, v.c_str());
    POINT p = below(c); int id = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTALIGN, p.x + (int)(c.r.Width * sc), p.y, 0, W, nullptr); DestroyMenu(m); if (id) command(id);
}
static void sceneMenu(const Control& c) {
    HMENU m = CreatePopupMenu(), del = CreatePopupMenu(); auto list = App::scenes();
    for (size_t i = 0; i < list.size() && i < 900; i++) { AppendMenuW(m, MF_STRING | (list[i] == A->scene ? MF_CHECKED : 0), ID_SCENES + i, menuText(list[i]).c_str()); AppendMenuW(del, MF_STRING, ID_SCENES_DEL + i, menuText(list[i]).c_str()); }
    if (list.empty()) AppendMenuW(m, MF_STRING | MF_GRAYED, 0, L"Kayıtlı sahne yok"); AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    if (!A->scene.empty()) AppendMenuW(m, MF_STRING, ID_SCENE_SAVE, (L"Şu anki ayarları \"" + menuText(A->scene) + L"\" sahnesine yaz").c_str());
    AppendMenuW(m, MF_STRING, ID_SCENE_NEW, L"Yeni sahne olarak kaydet..."); if (!list.empty()) AppendMenuW(m, MF_POPUP, (UINT_PTR)del, L"Sahne sil");
    POINT p = below(c); int id = TrackPopupMenu(m, TPM_RETURNCMD, p.x, p.y, 0, W, nullptr); DestroyMenu(m); if (list.empty()) DestroyMenu(del);
    auto ask = [](const S& q) { return MessageBoxW(W, q.c_str(), L"Sahne", MB_YESNO | MB_ICONQUESTION) == IDYES; };
    if (id == ID_SCENE_SAVE) { A->saveScene(A->scene); say(L"Sahne güncellendi: " + A->scene); }
    else if (id == ID_SCENE_NEW) { S n; if (DialogBoxParamW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(2), W, nameProc, (LPARAM)&n) == 1 && (std::find_if(list.begin(), list.end(), [&](const S& o) { return !lstrcmpiW(o.c_str(), n.c_str()); }) == list.end() || ask(L"\"" + n + L"\" adında bir sahne var. Üzerine yazılsın mı?"))) { A->saveScene(n); say(L"Sahne kaydedildi: " + n); } }
    else if (id >= ID_SCENES_DEL && id < ID_SCENE_SAVE) { S n = list[id - ID_SCENES_DEL]; if (ask(L"\"" + n + L"\" sahnesi silinsin mi?")) A->deleteScene(n); }
    else if (id >= ID_SCENES && id < ID_SCENES_DEL) A->loadScene(list[id - ID_SCENES]);
    dirty = ~0u;
}
static void deviceMenu(const Control& c) {
    if (c.panel == PC && A->guard.active()) { say(L"Tam denetim açıkken bilgisayar sesi kendiliğinden alınır. Başka cihaz seçmek için onu kapat."); return; }
    bool bus = isBus(c); S& cur = bus ? A->busId[busOf(c)] : A->inId[c.panel]; auto& list = bus || c.panel == PC ? A->outs : A->ins; HMENU m = CreatePopupMenu();
    AppendMenuW(m, MF_STRING | (cur.empty() ? MF_CHECKED : 0), ID_DEV, c.panel == PC ? L"Otomatik (Windows ana çıkışı)" : L"Yok"); AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    for (size_t i = 0; i < list.size(); i++) { bool used = false; if (bus) for (int b = 0; b < BUSES; b++) used |= b != busOf(c) && A->busId[b] == list[i].id; S t = list[i].full(); if (bus && A->guard.active() && list[i].id == A->guard.record().virt) { used = true; t += L"  - Tam denetim kullanıyor"; } else if (list[i].id == A->defOut) t += L"  - Windows ana çıkışı"; AppendMenuW(m, MF_STRING | (list[i].id == cur ? MF_CHECKED : 0) | (used ? MF_GRAYED : 0), ID_DEV + 1 + i, t.c_str()); }
    if (list.empty()) AppendMenuW(m, MF_STRING | MF_GRAYED, 0, L"Bağlı cihaz bulunamadı");
    POINT p = below(c); int id = TrackPopupMenu(m, TPM_RETURNCMD, p.x, p.y, 0, W, nullptr); DestroyMenu(m);
    if (id >= ID_DEV) { size_t k = id - ID_DEV; S to = k && k <= list.size() ? list[k - 1].id : S(); if (bus) A->pickBus(busOf(c), to); else cur = to; refresh(); A->save(); }
}
static void press(int i) {
    const Control c = C[i]; if (!visible(c)) return; if (sync_.on && isBus(c)) { say(L"Önce eşitlemeyi bitir."); return; }
    if (c.kind == Pick) { deviceMenu(c); return; } if (c.kind == Button) { if (c.id == ID_SYNC_STEP) { sync_.ms = std::max(-400.f, std::min(400.f, sync_.ms + c.def)); touch(PANEL_SYNC); return; } if (c.id == ID_SCENE) { command(ID_SCENE); sceneMenu(c); return; }
        if (c.id) command(c.id); else settingsMenu(c); return; }
    if (!enabled(c) || c.kind != Toggle) return;
    if (c.id == -1 && isBus(c) && A->direct[busOf(c)]) { if (auto* e = A->vol[busOf(c)].p) e->SetMute(!isOn(c), nullptr); } else *c.b = !*c.b;
    touch(c.panel); A->save();
}
static int hit(LPARAM l) { float x = (GET_X_LPARAM(l) - ox) / sc, y = (GET_Y_LPARAM(l) - oy) / sc; for (int i = 0; i < (int)C.size(); i++) if (visible(C[i]) && C[i].r.Contains(x, y)) return i; return -1; }
static void setHover(int h) { if (h == hover) return; if (hover >= 0) touch(C[hover].panel); if (h >= 0) touch(C[h].panel); hover = h; touch(PANEL_HELP); }
static void nudge(int i, float steps) { const Control& c = C[i]; if (c.kind == Slider && visible(c)) { *c.v = std::max(c.lo, std::min(c.hi, *c.v + (steps > 0 ? 1.f : -1.f))); touch(c.panel); return; } if ((c.kind == Knob || c.kind == Fader) && enabled(c)) { setPos(c, getPos(c) + steps * .02f); A->save(); } }
static void tick() {
    static int n = 0; n++;
    if (n % 3 == 0) { int old = A->systemPercent; if (A->poll()) { A->save(); syncEnd(true); say(L"Sanal aygıt sesi geçirmedi, Tam denetim kapatıldı. Çıkışın eski haline döndü.", 12000); dirty = ~0u; } if (old != A->systemPercent) touch(PC); }
    if (sync_.on) { syncApply(); if (A->out[sync_.ref].state != State::Live || A->out[sync_.b].state != State::Live) { syncEnd(true); say(L"Kulaklıklardan biri ayrıldı, eşitleme durdu."); } }
    else if (sync_.startAt && (int)(GetTickCount() - sync_.startAt) > 0) syncStart();
    for (int p = 0; p < STRIPS + BUSES; p++) { // göstergeler: anında yükselir, yavaşça düşer
        Meter& m = meter[p]; float l = 0, r = 0; bool bus = p >= STRIPS;
        if (bus && A->direct[p - STRIPS]) { l = meter[PC].l; r = meter[PC].r; if (!A->power) l = r = -60; m.l = l; m.r = r; m.hold = A->power ? meter[PC].hold : -60; continue; }
        auto& pk = bus ? A->out[p - STRIPS].peak : A->src[p].peak; auto db = [](float v) { return v < .001f ? -60.f : 20 * log10f(v); }; l = db(pk[0].exchange(0)); r = db(pk[1].exchange(0));
        m.l = std::max(l, m.l - 1.1f); m.r = std::max(r, m.r - 1.1f); float q = std::max(l, r); if (q >= m.hold) { m.hold = q; m.wait = 40; } else if (--m.wait < 0) m.hold = std::max(-60.f, m.hold - 1.f);
    }
    static State last[STRIPS + BUSES]; for (int p = 0; p < STRIPS + BUSES; p++) { State s = p < STRIPS ? A->in[p].state : A->out[p - STRIPS].state; if (s != last[p]) { last[p] = s; touch(p); } }
    if (A->rec.on && n % 15 == 0) touch(PANEL_TOP); if (A->rec.failed && A->rec.on) { A->rec.stop(); say(L"Kayıt durdu: diske yazılamadı.", 15000); touch(PANEL_TOP); }
    if (n % 15 == 0 && drag < 0) for (int b = 0; b < BUSES; b++) if (A->direct[b]) { static float v0[BUSES]; static BOOL m0[BUSES]; float v = 0; BOOL m = FALSE; if (auto* e = A->vol[b].p) { e->GetMasterVolumeLevelScalar(&v); e->GetMute(&m); if (v != v0[b] || m != m0[b]) { v0[b] = v; m0[b] = m; touch(STRIPS + b); } } }
    if (!notice.empty() && (int)(GetTickCount() - noticeUntil) > 0) { notice.clear(); touch(PANEL_HELP); }
    if (IsWindowVisible(W) && !IsIconic(W)) { HDC dc = GetDC(W); if (dirty || !layer[0]) paint(dc); else paintMeters(dc); ReleaseDC(W, dc); }
}

struct Notify : IMMNotificationClient { // cihaz takıldı, çıkarıldı ya da ana çıkış değişti
    ULONG STDMETHODCALLTYPE AddRef() override { return 1; }
    ULONG STDMETHODCALLTYPE Release() override { return 1; }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID r, void** p) override { if (r == __uuidof(IUnknown) || r == __uuidof(IMMNotificationClient)) { *p = this; return S_OK; } *p = nullptr; return E_NOINTERFACE; }
    HRESULT ping() { PostMessageW(W, WM_DEVICES, 0, 0); return S_OK; }
    HRESULT STDMETHODCALLTYPE OnDeviceStateChanged(LPCWSTR, DWORD) override { return ping(); }
    HRESULT STDMETHODCALLTYPE OnDeviceAdded(LPCWSTR) override { return ping(); }
    HRESULT STDMETHODCALLTYPE OnDeviceRemoved(LPCWSTR) override { return ping(); }
    HRESULT STDMETHODCALLTYPE OnDefaultDeviceChanged(EDataFlow, ERole r, LPCWSTR) override { return r == eConsole ? ping() : S_OK; }
    HRESULT STDMETHODCALLTYPE OnPropertyValueChanged(LPCWSTR, const PROPERTYKEY) override { return S_OK; }
} notify;

static LRESULT CALLBACK proc(HWND w, UINT m, WPARAM a, LPARAM l) {
    static UINT taskbar = RegisterWindowMessageW(L"TaskbarCreated"); static bool tracking = false;
    switch (m) {
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: { PAINTSTRUCT ps; paint(BeginPaint(w, &ps)); EndPaint(w, &ps); return 0; }
    case WM_TIMER: if (a == T_METER) tick(); else { KillTimer(w, T_DEVICES); if (A->devicesChanged()) { syncEnd(true); A->save(); say(L"Windows ana çıkışını değiştirdin, Tam denetim kapandı.", 9000); } refresh(); A->retry(); } return 0;
    case WM_DEVICES: SetTimer(w, T_DEVICES, 600, nullptr); return 0;
    case WM_GETMINMAXINFO: ((MINMAXINFO*)l)->ptMinTrackSize = {760, 520}; return 0;
    case WM_SIZE: if (a == SIZE_RESTORED && IsWindowVisible(w) && A) { RECT r; GetWindowRect(w, &r); A->winW = r.right - r.left; A->winH = r.bottom - r.top; } InvalidateRect(w, nullptr, FALSE); return 0;
    case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK: {
        if (keys) { keys = false; dirty = ~0u; } int i = hit(l); if (i < 0) return 0; const Control& c = C[i]; if (c.kind != Knob && c.kind != Fader && c.kind != Slider) { press(i); return 0; } if (!enabled(c)) return 0;
        if (m == WM_LBUTTONDBLCLK) { if (!(c.kind == Fader && isBus(c) && A->direct[busOf(c)])) *c.v = c.def; touch(c.panel); A->save(); return 0; }
        dragY = (float)GET_Y_LPARAM(l); dragX = (float)GET_X_LPARAM(l); dragPos = getPos(c); if (c.kind == Slider) { float at = ((dragX - ox) / sc - c.r.X - 12) / (c.r.Width - 24); if (std::fabs(at - dragPos) * (c.r.Width - 24) > 12) { dragPos = at; setPos(c, at); } } if (c.kind == Fader) { float y = (dragY - oy) / sc; RectF k = capRect(c); if (y < k.Y || y > k.GetBottom()) { dragPos = 1 - (y - c.r.Y - 12) / (c.r.Height - 24); setPos(c, dragPos); } }
        drag = i; SetCapture(w); touch(c.panel); return 0; }
    case WM_MOUSEMOVE:
        if (drag >= 0) { const Control& c = C[drag]; float y = (float)GET_Y_LPARAM(l), k = (a & MK_SHIFT) ? .2f : 1.f, x = (float)GET_X_LPARAM(l); if (c.kind == Slider) dragPos += (x - dragX) / sc / (c.r.Width - 24) * k; dragX = x; if (c.kind != Slider) dragPos += (dragY - y) / sc / (c.kind == Fader ? c.r.Height - 24 : 160) * k; dragY = y; setPos(c, dragPos); touch(PANEL_HELP); }
        else setHover(hit(l)); if (!tracking) { TRACKMOUSEEVENT t{sizeof t, TME_LEAVE, w, 0}; TrackMouseEvent(&t); tracking = true; } return 0;
    case WM_MOUSELEAVE: tracking = false; setHover(-1); return 0;
    case WM_LBUTTONUP: case WM_CAPTURECHANGED: if (drag >= 0) { touch(C[drag].panel); touch(PANEL_HELP); drag = -1; if (m == WM_LBUTTONUP) ReleaseCapture(); A->save(); } return 0;
    case WM_MOUSEWHEEL: { POINT p = {GET_X_LPARAM(l), GET_Y_LPARAM(l)}; ScreenToClient(w, &p); int i = hit(MAKELPARAM(p.x, p.y)); if (i >= 0) nudge(i, GET_WHEEL_DELTA_WPARAM(a) / 120.f * (GetKeyState(VK_SHIFT) < 0 ? .25f : 1)); return 0; }
    case WM_SETCURSOR: if (LOWORD(l) == HTCLIENT) { SetCursor(LoadCursor(nullptr, hover >= 0 && enabled(C[hover]) ? IDC_HAND : IDC_ARROW)); return TRUE; } break;
    case WM_KEYDOWN: { int n = (int)C.size();
        if (a == VK_TAB) { keys = true; do focus = focus < 0 ? 0 : (focus + (GetKeyState(VK_SHIFT) < 0 ? n - 1 : 1)) % n; while (!visible(C[focus])); dirty = ~0u; }
        else if (keys && focus >= 0) { if (a == VK_UP || a == VK_RIGHT) nudge(focus, 1); else if (a == VK_DOWN || a == VK_LEFT) nudge(focus, -1); else if (a == VK_SPACE || a == VK_RETURN) press(focus); } return 0; }
    case WM_HOTKEY: command(ID_MIC); return 0;
    case WM_DPICHANGED: { RECT* r = (RECT*)l; SetWindowPos(w, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE); return 0; }
    case WM_TRAY:
        if (l == WM_LBUTTONUP) show();
        if (l == WM_RBUTTONUP) { HMENU k = CreatePopupMenu(); AppendMenuW(k, MF_STRING, ID_SHOW, L"Mikseri göster"); AppendMenuW(k, MF_STRING | (A->P.strip[MIC].mute ? MF_CHECKED : 0), ID_MIC, L"Mikrofonu sustur"); AppendMenuW(k, MF_STRING, ID_REC, A->rec.on ? L"Kaydı durdur" : L"Kaydı başlat"); AppendMenuW(k, MF_STRING | (A->power ? MF_CHECKED : 0), ID_POWER, L"Motor açık"); AppendMenuW(k, MF_SEPARATOR, 0, nullptr); AppendMenuW(k, MF_STRING, ID_EXIT, L"Çıkış"); POINT p; GetCursorPos(&p); SetForegroundWindow(w); int id = TrackPopupMenu(k, TPM_RETURNCMD, p.x, p.y, 0, w, nullptr); DestroyMenu(k); if (id) command(id); }
        return 0;
    case WM_CLOSE: syncEnd(true); if (A->trayOnClose) { ShowWindow(w, SW_HIDE); if (!A->traySeen) { A->traySeen = true; tray(NIM_MODIFY, L"Mikser arka planda çalışıyor. Açmak için bu simgeye tıkla, kapatmak için sağ tıklayıp Çıkış de."); A->save(); } } else DestroyWindow(w); return 0;
    case WM_ENDSESSION: if (a) { syncEnd(true); A->rec.stop(); A->leaveFull(); A->save(); } return 0;
    case WM_DESTROY: syncEnd(true); A->leaveFull(); KillTimer(w, T_METER); tray(NIM_DELETE); PostQuitMessage(0); return 0;
    }
    if (m == taskbar && A) tray(NIM_ADD);
    return DefWindowProcW(w, m, a, l);
}
int WINAPI wWinMain(HINSTANCE hi, HINSTANCE, LPWSTR args, int) {
    CreateMutexW(nullptr, FALSE, L"SesMasasiTek"); if (GetLastError() == ERROR_ALREADY_EXISTS) { if (HWND o = FindWindowW(CLS, nullptr)) { ShowWindow(o, SW_SHOW); if (IsIconic(o)) ShowWindow(o, SW_RESTORE); SetForegroundWindow(o); } return 0; }
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED); GdiplusStartupInput gi; ULONG_PTR gt; GdiplusStartup(&gt, &gi, nullptr);
    PROCESS_POWER_THROTTLING_STATE pt{1, PROCESS_POWER_THROTTLING_EXECUTION_SPEED, 0}; SetProcessInformation(GetCurrentProcess(), ProcessPowerThrottling, &pt, sizeof pt); // arka planda yavaşlatılma
    if (HMODULE ux = LoadLibraryW(L"uxtheme.dll")) { typedef int(WINAPI * Fn)(int); if (Fn f = (Fn)(void*)GetProcAddress(ux, MAKEINTRESOURCEA(135))) f(2); } // menüler koyu olsun
    static App app; A = &app; if (!app.init()) { MessageBoxW(nullptr, L"Windows ses sistemine ulaşılamadı.", APP, MB_ICONERROR); return 1; } build();
    WNDCLASSEXW c{}; c.cbSize = sizeof c; c.style = CS_DBLCLKS; c.lpfnWndProc = proc; c.hInstance = hi; c.lpszClassName = CLS; c.hIcon = (HICON)LoadImageW(hi, MAKEINTRESOURCEW(1), IMAGE_ICON, 0, 0, LR_DEFAULTSIZE); c.hIconSm = (HICON)LoadImageW(hi, MAKEINTRESOURCEW(1), IMAGE_ICON, 16, 16, 0); RegisterClassExW(&c);
    W = CreateWindowExW(0, CLS, APP, WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, 800, 600, nullptr, nullptr, hi, nullptr);
    BOOL dk = TRUE; DwmSetWindowAttribute(W, 20, &dk, sizeof dk); COLORREF cap = RGB(12, 12, 12); DwmSetWindowAttribute(W, 35, &cap, sizeof cap);
    { // ekrana sığan, oranı koruyan ilk boyut; sonraki açılışlarda son boyut
        MONITORINFO mi{}; mi.cbSize = sizeof mi; GetMonitorInfoW(MonitorFromWindow(W, MONITOR_DEFAULTTONEAREST), &mi); RECT wa = mi.rcWork, e{0, 0, 0, 0}; UINT dpi = GetDpiForWindow(W); AdjustWindowRectExForDpi(&e, WS_OVERLAPPEDWINDOW, FALSE, 0, dpi); int fx = e.right - e.left, fy = e.bottom - e.top, aw = wa.right - wa.left, ah = wa.bottom - wa.top;
        float k = std::min(dpi / 96.f, std::min((aw * .96f - fx) / W0, (ah * .96f - fy) / H0)); int ww = (int)(W0 * k) + fx, hh = (int)(H0 * k) + fy; if (app.winW >= 760 && app.winH >= 520 && app.winW <= aw && app.winH <= ah) { ww = app.winW; hh = app.winH; }
        SetWindowPos(W, nullptr, wa.left + (aw - ww) / 2, wa.top + (ah - hh) / 2, ww, hh, SWP_NOZORDER | SWP_NOACTIVATE); }
    tray(NIM_ADD); setHotkey(); app.en->RegisterEndpointNotificationCallback(&notify); SetTimer(W, T_METER, 33, nullptr); if (!wcsstr(args, L"/tepsi")) ShowWindow(W, SW_SHOW);
    MSG m; while (GetMessageW(&m, nullptr, 0, 0) > 0) { TranslateMessage(&m); DispatchMessageW(&m); }
    app.en->UnregisterEndpointNotificationCallback(&notify); app.shutdown(); ExitProcess(0);
}
