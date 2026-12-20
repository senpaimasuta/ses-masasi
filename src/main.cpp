// Ses Masası - arayüz. Solda kaynaklar ve hangi kulaklığa gittikleri, altta kulaklıklar, sağda seçili kanalın ayarları.
// Pencere GDI+ ile bölge bölge çizilir; seviye göstergeleri ve fader başlıkları ayrı katmanda saniyede 30 kez yenilenir.
#define _WIN32_WINNT 0x0A00
#define INITGUID
#include "theme.h"
#include <windowsx.h>
#include <dwmapi.h>
#include <shellapi.h>

static const wchar_t *TITLE = L"Ses Masası", *VERSION = L"1.3.0", *CLS = L"SesMasasiPencere";
enum { WM_DEVICES = WM_APP + 1, WM_TRAY, T_METER = 1, T_DEVICES, HK_MIC = 1 };
enum { ID_SHOW = 1, ID_POWER, ID_MIC, ID_REC, ID_EXIT, ID_AUTORUN, ID_TRAY, ID_HOTKEY, ID_FOLDER, ID_SOUND, ID_RESET, ID_CABLE,
       ID_FULL, ID_SCENE, ID_SYNC, ID_SYNC_NEXT, ID_SYNC_CANCEL, ID_SYNC_STEP, ID_SETTINGS, ID_ADDAPP, ID_THEME, ID_TAB = 40, ID_DEV = 1000, ID_SCENES = 2000, ID_SCENES_DEL = 3000, ID_SCENE_SAVE = 4000, ID_SCENE_NEW, ID_APP_REMOVE = 5000, ID_APPS }; // ID_SYNC_STEP: adım Control::def içinde; ID_THEME + 0..2: görünüm

// ---- Denetimler ve yerleşim. Ölçüler 1280 x 800'lük düzene göredir, pencere büyüdükçe alan genişler.
const float MINW = 1280, MINH = 800, TOP = 64, SIDE = 336, SRCW = 392, CX = 432, HEAD = 150;
static float VW = MINW, VH = MINH, MW, COLW, ROWH, SY; // MW: sağ panelin başladığı yer, COLW: çıkış sütunu, SY: kulaklık bölümünün üstü
enum Kind { HFader, VFader, Slider, EqDot, Cell, Toggle, Mute, Pick, Button, Select };
enum Region { R_TOP, R_ROW, R_HEAD = R_ROW + STRIPS, R_STRIP, R_LEFT = R_STRIP + BUSES, R_SIDE, REGIONS };
const int N = STRIPS + BUSES, OWN_SYNC = 100; // own: önce girişler ve uygulamalar, sonra çıkışlar
struct Control {
    Kind kind; int region, own; RectF r; const wchar_t *label, *help; std::atomic<float>* v; float lo, hi, def; const wchar_t* unit; std::atomic<bool>* b; int id; // id: yol numarası ya da düğme komutu, -1: sustur
};
static App* A; static HWND W; static std::vector<Control> C; static unsigned dirty = ~0u; static std::vector<S> tabs; static std::vector<int> rows; // rows: görünen kaynaklar, yukarıdan aşağıya
 static int sel = MIC;
static int hover = -1, drag = -1, focus = -1; static bool keys = false; static float dragPos, dragY, dragX; static S notice; static DWORD noticeUntil = 0;
static float sc = 1; static HDC layer[2]; static HBITMAP bmp[2]; static int lw = 0, lh = 0;
static struct Meter { float l = -60, r = -60, hold = -60; int wait = 0; } meter[N];
static bool isBus(const Control& c) { return c.own >= STRIPS && c.own < N; }
static int busOf(const Control& c) { return c.own - STRIPS; }
static bool horizontal(const Control& c) { return c.kind == HFader || c.kind == Slider; }
static bool draggable(const Control& c) { return c.kind <= EqDot; }
static void touch(int region) { dirty |= 1u << region; }
static void touchOwn(int p) { if (p >= 0 && p < N) { touch(p < STRIPS ? R_ROW + p : R_STRIP + p - STRIPS); if (p >= STRIPS) touch(R_HEAD); if (p == sel) touch(R_SIDE); } }
static void say(const S& s, int ms = 6000) { notice = s; noticeUntil = GetTickCount() + ms; touch(R_LEFT); }

// Eşitleme: iki çıkışa aynı anda "tık" gider, kaydırıcı hangisi erkense onu bekletir
static struct Sync { bool on = false; int ref = 0, b = 1; float rel[BUSES] = {}, old[BUSES] = {}; bool live[BUSES] = {}; std::atomic<float> ms{0}; DWORD startAt = 0; } sync_;
static int nextBus(int after) { for (int b = after + 1; b < BUSES; b++) if (sync_.live[b]) return b; return -1; }
static bool visible(const Control& c) {
    if (c.region == R_SIDE) return sync_.on ? c.own == OWN_SYNC : c.own == sel;
    if (c.region >= R_STRIP && c.region < R_STRIP + BUSES) return A->busId[busOf(c)].empty() == (c.kind == Pick); // boş çıkışta yalnızca "Kulaklık ekle"
    return true;
}
static void command(int id);

static float taper(float db) { return db <= -60 ? 0.f : std::pow((std::min(db, 12.f) + 60) / 72, 1.5f); }
static float untaper(float p) { return p <= 0.002f ? -60.f : 72 * std::pow(p, 1 / 1.5f) - 60; }
static float colX(int b) { return CX + b * (COLW + 8); }
static S nameOf(int p) { static const wchar_t *in[] = {L"Mikrofon", L"Ek giriş", L"Bilgisayar"}, *out[] = {L"A1", L"A2", L"A3", L"A4"}; return p < APP ? in[p] : p < STRIPS ? A->appName[p - APP] : out[p - STRIPS]; }
static float rowY(int strip) { auto i = std::find(rows.begin(), rows.end(), strip); return i == rows.end() ? -1 : HEAD + (i - rows.begin()) * ROWH; }
static float rowBox() { return std::min(82.f, ROWH - 8); }

static void loadTabs() { // en çok dört sahne sekme olur, seçili olan hep görünür; kalanı menüde
    tabs = App::scenes(); auto at = std::find(tabs.begin(), tabs.end(), A->scene); if (at != tabs.end() && at - tabs.begin() > 3) std::iter_swap(tabs.begin() + 3, at); if (tabs.size() > 4) tabs.resize(4);
}
static void build() {
    C.clear(); MW = VW - SIDE; COLW = (MW - 24 - CX - 24) / 4; rows.clear(); for (int i = 0; i < STRIPS; i++) if (A->shown(i)) rows.push_back(i); if (sel >= APP && sel < STRIPS && !A->shown(sel)) sel = PC;
    static const float base[] = {102, 84, 72, 64}; ROWH = base[rows.size() - APP] + std::min(24.f, (VH - MINH) * .36f / rows.size()); SY = HEAD + rows.size() * ROWH + 16;
    auto add = [](Kind k, int region, int own, float x, float y, float w, float h, const wchar_t* l, const wchar_t* help) -> Control& { C.push_back({k, region, own, RectF(x, y, w, h), l, help, nullptr, 0, 0, 0, L"", nullptr, 0}); return C.back(); };
    auto val = [](Control& c, std::atomic<float>& v, float lo, float hi, const wchar_t* unit) { c.v = &v; c.lo = lo; c.hi = hi; c.unit = unit; };
    // Üst çubuk
    float x = 184; for (size_t k = 0; k < tabs.size(); k++) { float w = std::min(150.f, textWidth(tabs[k], 14, true) + 36); add(Button, R_TOP, -1, x, 14, w, 36, L"", L"Bu sahneyi yükler: bütün düğmeler, faderler ve yollar değişir. Cihazların aynı kalır.").id = ID_TAB + (int)k; x += w + 4; }
    add(Button, R_TOP, -1, x, 14, 36, 36, L"", L"Sahne kaydet, güncelle ya da sil.").id = ID_SCENE;
    add(Button, R_TOP, -1, VW - 24 - 34, 10, 44, 44, L"", L"Görünüm, Windows ile başlatma, tepsi, kısayol, kayıt klasörü.").id = ID_SETTINGS;
    add(Button, R_TOP, -1, VW - 24 - 34 - 12 - 152, 12, 152, 40, L"Kaydı başlat", L"\"Kayda ekle\" açık olan kaynakları Müzik > Ses Masası klasörüne WAV olarak kaydeder.").id = ID_REC;
    add(Button, R_TOP, -1, VW - 24 - 34 - 12 - 152 - 24 - 142, 10, 142, 44, L"Tam denetim", L"Açıkken bütün kulaklıklar mikserden geçer. Kapatınca Windows'un ana çıkışı eski haline döner.").id = ID_FULL;
    // Kaynaklar ve yollar
    if (A->freeRow() >= 0) add(Button, R_HEAD, -1, 284, 104, 132, 34, L"Uygulama ekle", L"Oyun, Discord ya da müzik için ayrı bir satır açar. Her birinin sesi ve kulaklıkları ayrı olur.").id = ID_ADDAPP;
    for (int i : rows) {
        StripParams& p = A->P.strip[i]; float y = rowY(i), cy = y + ROWH / 2;
        for (int b = 0; b < BUSES; b++) { Control& c = add(Cell, R_ROW + i, i, colX(b), cy - ROWH * .32f, COLW, ROWH * .64f, L"", L"İşaretliyse bu ses o kulaklığa gider."); c.b = &p.route[b]; c.id = b + 1; }
        val(add(HFader, R_ROW + i, i, 180, cy - 24, 178, 36, L"Ses", L"Ses düzeyi. Çift tık 0 dB yapar, Shift ile ince ayar."), p.gain, -60, 12, L"dB");
        Control& m = add(Mute, R_ROW + i, i, 366, cy - 22, 42, 44, L"", L"Bu sesi bütün kulaklıklarda ve kayıtta susturur."); m.b = &p.mute; m.id = -1;
        add(Select, R_ROW + i, i, 24, cy - rowBox() / 2, SRCW, rowBox(), L"", L"Ayarlarını sağda açar.");
    }
    // Kulaklıklar
    float fh = VH - 30 - SY - 118;
    for (int b = 0; b < BUSES; b++) {
        BusParams& p = A->P.bus[b]; float bx = colX(b); int n = STRIPS + b;
        add(Pick, R_HEAD, n, bx - 4, 92, COLW + 4, 50, L"", L"Bu çıkışa bağlanacak kulaklığı, hoparlörü ya da sanal kabloyu seç.");
        add(Pick, R_STRIP + b, n, bx, SY, COLW, VH - 30 - SY, L"Kulaklık ekle", L"Bu çıkışa bir kulaklık ya da hoparlör bağla.");
        val(add(VFader, R_STRIP + b, n, bx + COLW / 2 - 24, SY + 8, 48, fh + 12, L"Ses", L"Kulaklığın ses düzeyi. Çift tık 0 dB yapar, Shift ile ince ayar."), p.gain, -60, 12, L"dB");
        Control& m = add(Mute, R_STRIP + b, n, bx + COLW / 2 - 22, VH - 30 - 46, 44, 40, L"", L"Bu kulaklığı susturur."); m.b = &p.mute; m.id = -1;
        add(Select, R_STRIP + b, n, bx, SY, COLW, VH - 30 - SY, L"", L"Ton ve gecikme ayarlarını sağda açar.");
    }
    add(Button, R_LEFT, -1, 38, SY + 100, 178, 44, L"", L"").id = ID_SYNC;
    // Sağ panel: her kanalın kendi takımı var, yalnızca seçili olanınki görünür
    float sx = MW + 24, sw = SIDE - 48, by = VH - 24 - 44;
    const wchar_t* eq[3] = {L"Kalın sesler (140 Hz). Yukarı çekince artar, çift tık sıfırlar.", L"Orta sesler, yani konuşmanın gövdesi (1,2 kHz). Çift tık sıfırlar.", L"İnce sesler (7 kHz). Yukarı çekince artar, çift tık sıfırlar."}; const wchar_t* el[3] = {L"Bas", L"Orta", L"Tiz"};
    for (int n = 0; n < N; n++) {
        if (n < STRIPS && !A->shown(n)) continue; bool bus = n >= STRIPS; StripParams* s = bus ? nullptr : &A->P.strip[n]; BusParams* o = bus ? &A->P.bus[n - STRIPS] : nullptr;
        add(Pick, R_SIDE, n, sx, TOP + 60, sw, 44, L"", n == PC ? L"Hangi cihazın sesi alınsın? Otomatik seçiliyken Windows'un ana çıkışını izler." : n >= APP && !bus ? L"Bu satıra başka bir uygulama seç ya da satırı kaldır." : bus ? L"Bu çıkışa bağlanacak cihazı seç." : L"Bu kanala bağlanacak mikrofonu ya da girişi seç.");
        std::atomic<float>* e[3] = {bus ? &o->bass : &s->bass, bus ? nullptr : &s->mid, bus ? &o->treble : &s->treble};
        for (int k = 0; k < 3; k++) if (e[k]) val(add(EqDot, R_SIDE, n, sx + k * sw / 3, TOP + 124, sw / 3, 212, el[k], eq[k]), *e[k], -12, 12, L"dB");
        float y = TOP + 360; auto slider = [&](const wchar_t* l, const wchar_t* h, std::atomic<float>& v, float lo, float hi, const wchar_t* u) { val(add(Slider, R_SIDE, n, sx, y, sw, 54, l, h), v, lo, hi, u); y += 66; };
        if (bus) { slider(L"Gecikme", L"Bu kulaklığı bekletir. Kulaklıkları eşitle düğmesi bunu senin yerine ayarlar.", o->delay, 0, 500, L"ms"); add(Toggle, R_SIDE, n, sx, by, sw, 44, L"Mono", L"Sol ve sağı birleştirir.").b = &o->mono; continue; }
        if (n >= PC) slider(L"Konuşurken kıs", L"Mikrofonda konuşurken bu sesi bu kadar kısar, susunca geri açar.", s->duck, 0, 30, L"dB");
        else slider(L"Gürültü kapısı", L"Konuşmadığında fan ve klavye sesini keser. Sesin kesiliyorsa azalt.", s->gate, 0, 10, L"");
        slider(L"Sıkıştırma", L"Kısık sesi yükseltir, bağırmayı yumuşatır. Konuşma için 3 ile 5 arası iyidir.", s->comp, 0, 10, L""); slider(L"Denge", L"Sesi sol ya da sağ kulağa kaydırır. Çift tık ortalar.", s->pan, -1, 1, L"");
        add(Toggle, R_SIDE, n, sx, by, 78, 44, L"Mono", L"Sol ve sağı birleştirir. Tek kulaktan gelen mikrofonu iki kulağa verir.").b = &s->mono; add(Toggle, R_SIDE, n, sx + 86, by, 78, 44, L"Solo", L"Yalnızca solo kaynaklar duyulur.").b = &s->solo;
        Control& rec = add(Toggle, R_SIDE, n, sx + 172, by, sw - 172, 44, L"Kayda ekle", L"Açıkken bu ses kayıt dosyasına girer."); rec.b = &s->route[REC]; rec.id = REC + 1;
    }
    val(add(Slider, R_SIDE, OWN_SYNC, sx, TOP + 330, sw, 54, L"", L"Çift tık duyuyorsan kaydır. Shift ince ayar yapar, fare tekeri 1 ms oynatır."), sync_.ms, -400, 400, L"ms");
    const wchar_t* sl[4] = {L"-10", L"-1", L"+1", L"+10"}; for (int k = 0; k < 4; k++) { Control& c = add(Button, R_SIDE, OWN_SYNC, sx + k * (sw + 8) / 4, TOP + 404, (sw - 24) / 4, 44, sl[k], L"Kaydırıcıyı bu kadar milisaniye oynatır."); c.id = ID_SYNC_STEP; c.def = (float)_wtoi(sl[k]); }
    add(Button, R_SIDE, OWN_SYNC, sx, by, 110, 44, L"Vazgeç", L"Gecikmeleri eşitlemeden önceki haline döndürür.").id = ID_SYNC_CANCEL; add(Button, R_SIDE, OWN_SYNC, sx + 118, by, sw - 118, 44, L"Bitti", L"Bu ayarı saklar. Kulaklık yeniden takılınca kendiliğinden gelir.").id = ID_SYNC_NEXT;
    hover = drag = -1; if (focus >= (int)C.size()) focus = -1; dirty = ~0u;
}
static bool onDirect(const Control& c) { return c.kind == Cell && A->direct[c.id - 1]; } // Windows'un zaten çaldığı çıkışa giden yol
static bool directFader(const Control& c) { return c.kind == VFader && A->direct[busOf(c)]; }
static bool enabled(const Control& c) {
    if (onDirect(c)) return false;
    if (isBus(c) && A->direct[busOf(c)]) return c.kind == Pick || c.kind == VFader || c.kind == Mute || c.kind == Select;
    return true;
}
static float getPos(const Control& c) { // 0..1
    if (directFader(c)) { float v = 0; auto* e = A->vol[busOf(c)].p; if (e) e->GetMasterVolumeLevelScalar(&v); return v; }
    return c.kind == HFader || c.kind == VFader ? taper(*c.v) : (*c.v - c.lo) / (c.hi - c.lo);
}
static void setPos(const Control& c, float p) {
    p = std::max(0.f, std::min(1.f, p));
    if (directFader(c)) { if (auto* e = A->vol[busOf(c)].p) e->SetMasterVolumeLevelScalar(p, nullptr); }
    else if (c.kind == HFader || c.kind == VFader) { float d = untaper(p); *c.v = std::fabs(d) < .4f ? 0.f : d; }
    else { float v = c.lo + p * (c.hi - c.lo); if (c.unit[0] == L'm') v = std::round(v); else if (c.lo < 0 && std::fabs(v) < (c.hi - c.lo) * .012f) v = 0; *c.v = v; }
    touch(c.region); touchOwn(c.own); if (c.unit[0] == L'm') touch(R_LEFT);
}
static bool isOn(const Control& c) {
    if (onDirect(c)) return c.own >= PC;
    if (c.kind == Mute && isBus(c) && A->direct[busOf(c)]) { BOOL m = FALSE; if (auto* e = A->vol[busOf(c)].p) e->GetMute(&m); return m; }
    return c.b && *c.b;
}
static S number(float v, int dec) { wchar_t b[32]; swprintf(b, 32, L"%.*f", dec, v); for (auto* q = b; *q; q++) if (*q == '.') *q = ','; return b; }
static S valueText(const Control& c) {
    if (directFader(c)) return L"%" + std::to_wstring((int)lrintf(getPos(c) * 100));
    float v = *c.v; if (c.kind == HFader || c.kind == VFader) return v <= -60 ? L"Kapalı" : (v > 0.05f ? L"+" : L"") + number(std::fabs(v) < .05f ? 0.f : v, 1) + L" dB";
    if (c.own < STRIPS && c.v == &A->P.strip[c.own].pan) return std::fabs(v) < .01f ? L"Orta" : (v < 0 ? L"Sol " : L"Sağ ") + std::to_wstring((int)lrintf(std::fabs(v) * 100));
    if (c.lo == 0 && v < .05f) return c.unit[0] == L'm' ? L"Yok" : L"Kapalı";
    return (c.lo < 0 && v > .05f ? L"+" : L"") + number(std::fabs(v) < .05f ? 0.f : v, c.hi > 100 || c.hi == 30 ? 0 : 1) + (*c.unit ? S(L" ") + c.unit : S());
}

// ---- Çizim
static S busName(int b) { return nameOf(STRIPS + b); }
static S deviceText(int p) {
    if (p >= APP && p < STRIPS) return L"Ayrı kanal"; if (p == PC && A->P.apps) return L"Kalan bütün sesler"; if (p == PC && A->inId[PC].empty()) return L"Bütün Windows sesi";
    const S& id = p < STRIPS ? A->inId[p] : A->busId[p - STRIPS]; if (id.empty()) return p < STRIPS ? L"Giriş seçilmedi" : L"Boş";
    auto* d = App::find(p < STRIPS && p != PC ? A->ins : A->outs, id); return d ? d->name : L"Bağlı değil";
}
static S errorText(HRESULT h) {
    switch (h) {
    case AUDCLNT_E_DEVICE_IN_USE: case AUDCLNT_E_EXCLUSIVE_MODE_NOT_ALLOWED: return L"Başka program kullanıyor";
    case AUDCLNT_E_DEVICE_INVALIDATED: return L"Bağlantı koptu"; case AUDCLNT_E_UNSUPPORTED_FORMAT: return L"Ses biçimi uymuyor"; case E_ACCESSDENIED: return L"Mikrofon izni kapalı";
    } wchar_t b[40]; swprintf(b, 40, L"Hata 0x%08lX", (unsigned long)h); return b;
}
static S statusText(int p, Color& c) { // kaynakta boş dönerse cihaz adı yazılır
    c = T->mut; bool bus = p >= STRIPS; if (bus && A->direct[p - STRIPS]) return L"Windows çalıyor"; if (!A->power) return bus ? L"Mikser kapalı" : L""; Node& n = A->node(p);
    if (p >= APP && !bus) { if (!A->guard.active()) return L"Tam denetim kapalı"; if (A->split == App::Broken) { c = danger(); return L"Ayrılamadı"; } if (A->split == App::Trapped) { c = danger(); return L"Yeniden aç"; } if (!A->appOpen[p - APP]) return L"Açık değil"; if (A->split == App::Opening) return L"Bağlanıyor"; }
    if (n.state == State::Live && (bus ? A->P.bus[p - STRIPS].mute : A->P.strip[p].mute)) { c = danger(); return L"Susturuldu"; }
    switch (n.state.load()) {
    case State::Live: if (p == PC && A->guard.active() && A->systemPercent < 100) return A->systemPercent ? L"Windows sesi %" + std::to_wstring(A->systemPercent) : L"Windows'ta sessiz"; if (!bus) return L""; { int ms = (int)lrintf(A->P.bus[p - STRIPS].delay); return ms ? std::to_wstring(ms) + L" ms bekliyor" : S(L"Çalıyor"); }
    case State::Opening: return L"Bağlanıyor"; case State::Failed: c = danger(); return errorText(n.error); default: return bus && !A->busId[p - STRIPS].empty() ? L"Bağlı değil" : L"";
    }
}
static RectF regionRect(int r) {
    float y = HEAD + rows.size() * ROWH; if (r == R_TOP) return RectF(0, 0, VW, TOP); if (r == R_HEAD) return RectF(0, TOP, MW, HEAD - TOP); if (r == R_SIDE) return RectF(MW, TOP, SIDE, VH - TOP); if (r == R_LEFT) return RectF(0, y, CX - 4, VH - y);
    if (r < R_HEAD) return rowY(r - R_ROW) < 0 ? RectF() : RectF(0, rowY(r - R_ROW), MW, ROWH); int b = r - R_STRIP; float x = colX(b) - 4; return RectF(x, y, b == BUSES - 1 ? MW - x : COLW + 8, VH - y);
}
static void drawButton(Graphics& g, const Control& c, bool hot) {
    bool top = c.region == R_TOP, on = false; float cx = c.r.X + c.r.Width / 2, cy = c.r.Y + c.r.Height / 2; Color barHot = rgb(0x33444F);
    if (c.id >= ID_TAB && c.id < ID_TAB + 4) { const S& n = tabs[c.id - ID_TAB]; on = n == A->scene; Color f = on ? YEL : barHot; if (on || hot) box(g, c.r, 4, &f); text(g, n, RectF(c.r.X + 10, c.r.Y, c.r.Width - 20, c.r.Height), 14, on ? INK : WHITE, CENTER, on); return; }
    if (c.id == ID_SCENE || c.id == ID_SETTINGS) { if (hot) box(g, c.r, 4, &barHot); icon(g, c.id == ID_SCENE ? IcoMore : IcoSettings, cx, cy, c.id == ID_SCENE ? 18.f : 22.f, WHITE); return; }
    if (c.id == ID_FULL) { on = A->guard.active(); text(g, c.label, RectF(c.r.X, c.r.Y, 96, c.r.Height), 14, WHITE); RectF s(c.r.GetRight() - 40, cy - 11, 38, 22); Color f = on ? (hot ? YELHOT : YEL) : hot ? rgb(0x5A6B77) : rgb(0x475762), k = on ? INK : WHITE; box(g, s, 11, &f); box(g, RectF(on ? s.GetRight() - 19 : s.X + 3, s.Y + 3, 16, 16), 8, &k); return; }
    if (c.id == ID_REC) {
        S l = c.label; on = A->rec.on; if (on) { uint64_t t = A->rec.frames / 48000; wchar_t b[32]; swprintf(b, 32, L"Durdur  %02d:%02d", (int)(t / 60), (int)(t % 60)); l = b; }
        if (on) { Color f = hot ? rgb(0xD23B33) : rgb(0xC62F2F); box(g, c.r, 5, &f); text(g, l, c.r, 14, WHITE, CENTER, true); return; }
        Color line = T->barMut, dot = rgb(0xE8554C); box(g, c.r, 5, hot ? &barHot : nullptr, &line); box(g, RectF(c.r.X + 18, cy - 5, 10, 10), 5, &dot); text(g, l, RectF(c.r.X + 38, c.r.Y, c.r.Width - 44, c.r.Height), 14, WHITE, LEFT, true); return;
    }
    S l = c.label; bool main = c.id == ID_SYNC || c.id == ID_SYNC_NEXT; if (c.id == ID_SYNC) l = !A->power ? L"Mikseri aç" : sync_.on ? L"Eşitlemeyi bitir" : L"Kulaklıkları eşitle"; if (c.id == ID_SYNC_NEXT && nextBus(sync_.b) >= 0) l = L"Sonraki: " + busName(nextBus(sync_.b));
    if (main) { Color f = T->ink; if (hot) f = darkNow ? rgb(0xFFFFFF) : rgb(0x2B3B49); box(g, c.r, 5, &f); text(g, l, c.r, 14, T->bg, CENTER, true); } else { box(g, c.r, 5, hot ? &T->hot : nullptr, &T->cell); if (c.id == ID_ADDAPP) { icon(g, IcoPlus, c.r.X + 17, cy, 13, T->ink); text(g, l, RectF(c.r.X + 24, c.r.Y, c.r.Width - 28, c.r.Height), 13.5f, T->ink, CENTER); } else text(g, l, c.r, 14, T->ink, CENTER); } (void)top;
}
static float eqY(const Control& c, float db) { return c.r.Y + 86 - db / 12 * 74; }
static void drawEq(Graphics& g, int own, float x, float w) { // düz çizgi: değişiklik yok. Uçlar raf, orta tepe filtresi.
    const Control* k[3] = {}; bool en = true; float y0 = 0; for (auto& c : C) if (c.kind == EqDot && c.own == own) { k[c.label[0] == L'B' ? 0 : c.label[0] == L'O' ? 1 : 2] = &c; en = enabled(c); y0 = eqY(c, 0); }
    float b = *k[0]->v, m = k[1] ? k[1]->v->load() : 0.f, t = *k[2]->v; Pen grid(T->line, 1); for (float d : {12.f, 0.f, -12.f}) g.DrawLine(&grid, x, y0 - d / 12 * 74, x + w, y0 - d / 12 * 74);
    PointF q[73]; for (int i = 0; i < 73; i++) { float u = i / 72.f, d = b / (1 + std::exp((u - .31f) * 26)) + m * std::exp(-(u - .5f) * (u - .5f) / .0144f) + t / (1 + std::exp((.69f - u) * 26)); q[i] = PointF(x + u * w, y0 - std::max(-13.f, std::min(13.f, d)) / 12 * 74); }
    Pen p(en ? T->curve : T->cell, 2.5f); p.SetLineJoin(LineJoinRound); g.DrawLines(&p, q, 73);
}
static void drawControl(Graphics& g, const Control& c, bool hot, bool en) {
    float cx = c.r.X + c.r.Width / 2, cy = c.r.Y + c.r.Height / 2; bool on = isOn(c);
    switch (c.kind) {
    case Button: drawButton(g, c, hot); break;
    case Cell: {
        if (!en && !on) { box(g, c.r, 5, &T->well); break; } Color f = on ? (hot ? YELHOT : YEL) : T->hot, l = on ? T->edge : T->cell; if (!en) f = darkNow ? rgb(0x8A7320) : rgb(0xF6E3A1);
        box(g, c.r, 5, on || hot ? &f : nullptr, &l); if (!en) text(g, L"Windows", c.r, 13, darkNow ? WHITE : INK, CENTER); else if (on) icon(g, IcoCheck, cx, cy, 24, INK, 2.2f); break; }
    case Mute: if (hot) box(g, c.r, 5, &T->hot); icon(g, on ? IcoMuted : IcoSpeaker, cx, cy, 20, on ? danger() : T->ink); break;
    case Toggle: { Color f = on ? (hot ? YELHOT : YEL) : T->hot, l = on ? T->edge : T->cell; box(g, c.r, 5, (on && en) || (hot && en) ? &f : nullptr, &l); text(g, c.label, c.r, 14, !en ? T->mut : on ? INK : T->ink, CENTER, on && en); break; }
    case Slider: {
        bool sync = c.own == OWN_SYNC; float x = c.r.X + 5, w = c.r.Width - 10, p = getPos(c), from = c.lo < 0 ? .5f : 0.f, y = c.r.Y + 36; SolidBrush well(T->well), fill(en ? T->edge : T->cell);
        if (!sync) { text(g, c.label, RectF(c.r.X, c.r.Y, c.r.Width, 20), 14, en ? T->ink : T->mut); text(g, valueText(c), RectF(c.r.X, c.r.Y, c.r.Width, 20), 14, hot && en ? T->ink : T->mut, RIGHT, hot && en); }
        g.FillRectangle(&well, c.r.X, y - 2, c.r.Width, 4.f); if (from > 0) { SolidBrush mid(T->cell); g.FillRectangle(&mid, x + w / 2 - 1, y - 8, 2.f, 16.f); } g.FillRectangle(&fill, x + w * std::min(p, from), y - 2, w * std::fabs(p - from), 4.f);
        Color th = !en ? T->cell : hot ? T->edge : T->thumb; box(g, RectF(x + w * p - 5, y - 10, 10, 20), 2, &th); break; }
    case EqDot: { float u = c.label[0] == L'B' ? .12f : c.label[0] == L'O' ? .5f : .88f, sx = MW + 24, sw = SIDE - 48, r = hot && en ? 9.f : 8.f, y = eqY(c, *c.v); Color f = en ? YEL : T->cell; SolidBrush b(f); Pen ring(T->surf, 3); g.FillEllipse(&b, sx + u * sw - r, y - r, r * 2, r * 2); g.DrawEllipse(&ring, sx + u * sw - r, y - r, r * 2, r * 2);
        text(g, c.label, RectF(c.r.X, c.r.Y + 174, c.r.Width, 18), 13.5f, en ? T->ink : T->mut, CENTER); text(g, valueText(c), RectF(c.r.X, c.r.Y + 192, c.r.Width, 18), 13.5f, hot && en ? T->ink : T->mut, CENTER, hot && en); break; }
    case Pick:
        if (c.region == R_HEAD) { int b = busOf(c); bool none = A->busId[b].empty(); if (hot) box(g, c.r, 5, &T->hot); text(g, busName(b), RectF(c.r.X + 4, c.r.Y + 6, 40, 20), 16, none ? T->mut : T->ink, LEFT, true); icon(g, IcoDown, c.r.X + 36, c.r.Y + 16, 15, T->mut); text(g, deviceText(c.own), RectF(c.r.X + 4, c.r.Y + 27, c.r.Width - 8, 18), 12.5f, T->mut); }
        else if (c.region == R_SIDE) { box(g, c.r, 5, hot ? &T->hot : nullptr, &T->cell); S d = c.own >= APP && c.own < STRIPS ? A->appName[c.own - APP] : c.own == PC && A->inId[PC].empty() ? S(L"Otomatik (Windows ana çıkışı)") : deviceText(c.own); if (d == L"Boş") d = L"Kulaklık seç"; if (d == L"Giriş seçilmedi") d = L"Giriş seç"; text(g, d, RectF(c.r.X + 12, c.r.Y, c.r.Width - 44, c.r.Height), 14, T->ink); icon(g, IcoDown, c.r.GetRight() - 18, cy, 18, T->mut); }
        else { box(g, c.r, 6, hot ? &T->hot : nullptr, &T->mut, 1, true); icon(g, IcoPlus, cx, cy - 14, 22, T->ink); text(g, c.label, RectF(c.r.X, cy + 4, c.r.Width, 22), 13.5f, T->ink, CENTER); }
        break;
    default: break;
    }
}
static bool isHot(int i) { return i == hover || i == drag || (keys && i == focus); }
static void drawRegion(Graphics& g, int r) {
    RectF q = regionRect(r); if (q.Width <= 0) return; g.SetClip(q); Pen line(T->line, 1); SolidBrush bg(r == R_TOP ? T->bar : r == R_SIDE ? T->surf : T->bg); g.FillRectangle(&bg, q); Color c;
    if (r == R_TOP) {
        box(g, RectF(24, 18, 28, 28), 5, &YEL); Pen thin(INK, 1.6f), thick(INK, 4); for (float x : {32.f, 38.f, 44.f}) g.DrawLine(&thin, x, 24.f, x, 40.f); g.DrawLine(&thick, 29.5f, 28.5f, 34.5f, 28.5f); g.DrawLine(&thick, 35.5f, 35.f, 40.5f, 35.f); g.DrawLine(&thick, 41.5f, 27.f, 46.5f, 27.f);
        text(g, TITLE, RectF(64, 0, 112, TOP), 18, WHITE, LEFT, true); float end = 0; for (auto& k : C) if (k.id == ID_SCENE) end = k.r.GetRight(); box(g, RectF(180, 10, end - 176, 44), 7, &T->barWell);
    } else if (r == R_HEAD) { text(g, L"Hangi ses nereye gidiyor", RectF(38, 106, 390, 30), 20, T->ink, LEFT, true);
    } else if (r < R_HEAD) {
        int p = r - R_ROW; float cy = q.Y + ROWH / 2; g.DrawLine(&line, 24.f, q.Y + .5f, MW - 24, q.Y + .5f); int h = hover >= 0 && C[hover].kind == Select && C[hover].own == p; if ((p == sel && !sync_.on) || h) box(g, RectF(24, cy - rowBox() / 2, SRCW, rowBox()), 6, p == sel && !sync_.on ? &T->surf : &T->hot);
        S s = statusText(p, c); text(g, nameOf(p), RectF(38, cy - 24, 138, 24), 16, T->ink, LEFT, true); text(g, s.empty() ? deviceText(p) : s, RectF(38, cy + 1, 138, 18), 12.5f, c);
        for (auto& k : C) if (k.kind == HFader && k.own == p) text(g, valueText(k), RectF(188, cy + std::min(11.f, ROWH / 2 - 25), 160, 18), 12.5f, T->mut);
    } else if (r == R_LEFT) {
        g.DrawLine(&line, 24.f, q.Y + .5f, q.GetRight(), q.Y + .5f); int live = 0, dly = 0; bool dir = false; for (int b = 0; b < BUSES; b++) { if (A->direct[b]) { dir = true; live++; } else if (A->out[b].state == State::Live) { live++; dly += A->P.bus[b].delay > .5f; } }
        static const wchar_t* count[] = {L"", L"Bir kulaklık", L"İki kulaklık", L"Üç kulaklık", L"Dört kulaklık"}; S s;
        if (!A->power) s = L"Mikser kapalı. Ses yalnızca Windows'un ana çıkışından geliyor."; else if (!live) s = L"Çalan kulaklık yok. Yandan bir kulaklık ekle."; else { s = S(count[live]) + L" çalıyor."; if (dir && live > 1) s += L" Hepsini aynı ana getirmek için Tam denetim'i aç."; else if (dly) s += L" Erken çalanlar geç kalanı bekliyor."; }
        text(g, L"Kulaklıklar", RectF(38, SY + 4, 340, 28), 20, T->ink, LEFT, true); text(g, s, RectF(38, SY + 42, 330, 46), 14, T->mut, LEFT, false, true);
        S t; bool strong = false; int h = drag >= 0 ? drag : hover >= 0 ? hover : keys ? focus : -1;
        if (!notice.empty()) { t = notice; strong = true; } else if (h >= 0 && h < (int)C.size()) { const Control& k = C[h];
            if (onDirect(k)) t = k.own >= PC ? L"Bu çıkış Windows'un ana çıkışı: bilgisayar sesini zaten doğrudan çalıyor." : L"Bu çıkışı Windows doğrudan çalıyor. Bu sesi de vermek için Tam denetim'i aç.";
            else if (!enabled(k)) t = L"Bu çıkışı Windows doğrudan çalıyor, bu ayar ona işlemez. Tam denetim'i açarsan işler."; else if (directFader(k)) t = L"Bu çıkışın Windows ses düzeyi."; else if (k.id == ID_SYNC) t = A->power ? L"Kulaklıkların aynı anda çalmasını kulağınla ayarlarsın." : L"Mikseri yeniden çalıştırır."; else t = k.help;
            if (k.kind == Pick && App::find(A->outs, k.own >= STRIPS ? A->busId[busOf(k)] : S())) t = deviceText(k.own) + L". " + t; }
        text(g, t, RectF(38, SY + 164, 350, VH - SY - 176), strong ? 14.5f : 13.5f, strong ? T->ink : T->mut, LEFT, strong, true);
    } else if (r == R_SIDE) {
        g.DrawLine(&line, q.X + .5f, q.Y, q.X + .5f, q.GetBottom()); float x = MW + 24, w = SIDE - 48;
        if (sync_.on) {
            S a = busName(sync_.ref), o = busName(sync_.b); int ms = (int)lrintf(sync_.ms); text(g, a + L" ile " + o + L" eşitleniyor", RectF(x, TOP + 24, w, 26), 20, T->ink, LEFT, true);
            text(g, a + L": " + deviceText(STRIPS + sync_.ref), RectF(x, TOP + 58, w, 20), 13.5f, T->mut); text(g, o + L": " + deviceText(STRIPS + sync_.b), RectF(x, TOP + 78, w, 20), 13.5f, T->mut);
            const S step[3] = {L"Müziği duraklat.", a + L" kulaklığını bir kulağına, " + o + L" kulaklığını diğerine tut.", L"Çift tık duyuyorsan, tek tık olana kadar kaydır."}; float y = TOP + 118; for (int k = 0; k < 3; k++) { text(g, std::to_wstring(k + 1) + L".", RectF(x, y, 20, 20), 14.5f, T->ink, LEFT, false, true); text(g, step[k], RectF(x + 22, y, w - 22, 42), 14.5f, T->ink, LEFT, false, true); y += k ? 46 : 28; }
            text(g, ms ? std::to_wstring(std::abs(ms)) + L" ms" : S(L"Fark yok"), RectF(x, TOP + 252, w, 34), 26, T->ink, CENTER, true); text(g, ms ? (ms > 0 ? o : a) + L" bekletiliyor" : S(), RectF(x, TOP + 284, w, 20), 13.5f, T->mut, CENTER);
            text(g, a + L" beklesin", RectF(x, TOP + 318, 140, 20), 13, T->mut); text(g, o + L" beklesin", RectF(x + w - 140, TOP + 318, 140, 20), 13, T->mut, RIGHT);
        } else {
            S s = statusText(sel, c); text(g, nameOf(sel), RectF(x, TOP + 22, sel >= APP && sel < STRIPS ? 160 : w, 28), 20, T->ink, LEFT, true); text(g, s, RectF(x + 110, TOP + 24, w - 110, 26), 13, c, RIGHT); drawEq(g, sel, x, w);
            if (sel >= STRIPS && A->direct[sel - STRIPS]) text(g, L"Bu çıkışı Windows doğrudan çalıyor. Ton ve gecikme ayarları için Tam denetim'i aç.", RectF(x, TOP + 438, w, 66), 13.5f, T->mut, LEFT, false, true);
        }
    } else {
        int b = r - R_STRIP, p = STRIPS + b; float x = colX(b), y = SY; g.DrawLine(&line, q.X, q.Y + .5f, b == BUSES - 1 ? MW - 24 : q.GetRight(), q.Y + .5f);
        if (!A->busId[b].empty()) {
            bool h = hover >= 0 && C[hover].kind == Select && C[hover].own == p; RectF k(x, y, COLW, VH - 30 - y); bool on = p == sel && !sync_.on; box(g, k, 6, &T->surf, on ? &T->ink : h ? &T->cell : nullptr, 1.5f);
            S s = statusText(p, c); text(g, s, RectF(x + 4, VH - 30 - 72, COLW - 8, 18), 12.5f, c, CENTER); for (auto& f : C) if (f.kind == VFader && f.own == p) text(g, valueText(f), RectF(x, VH - 30 - 94, COLW, 20), 14, T->ink, CENTER, true);
        }
    }
    for (int i = 0; i < (int)C.size(); i++) { const Control& k = C[i]; if (k.region != r || !visible(k)) continue; drawControl(g, k, isHot(i) && drag < 0 ? true : i == drag, enabled(k));
        if (keys && i == focus) { Color f = r == R_TOP ? WHITE : T->ink; box(g, RectF(k.r.X - 3, k.r.Y - 3, k.r.Width + 6, k.r.Height + 6), 7, nullptr, &f, 2); } }
    g.ResetClip();
}
// Göstergeler ve fader başlıkları: düz GDI, GDI+'tan çok daha hafif
struct MeterView { int l, r, hold, pos; bool operator!=(const MeterView& o) const { return l != o.l || r != o.r || hold != o.hold || pos != o.pos; } };
static MeterView shown[N];
static int px(float v) { return (int)lrintf(v * sc); }
static void fill(HDC dc, float x, float y, float w, float h, Color c) { RECT r = {px(x), px(y), px(x + w), px(y + h)}; SetDCBrushColor(dc, c.ToCOLORREF()); FillRect(dc, &r, (HBRUSH)GetStockObject(DC_BRUSH)); }
static const Control* faderOf(int p) { for (auto& c : C) if (c.own == p && (c.kind == HFader || c.kind == VFader)) return &c; return nullptr; }
static RectF track(const Control& c) { return c.kind == HFader ? RectF(c.r.X + 8, c.r.Y + 8, c.r.Width - 16, 8) : RectF(c.r.X + 8, c.r.Y + 6, 32, c.r.Height - 12); }
static bool hasMeter(int p) { return p < STRIPS ? A->shown(p) : !A->busId[p - STRIPS].empty(); }
static MeterView view(int p) { const Control* c = faderOf(p); if (!c) return {0, 0, 0, 0}; RectF t = track(*c); float len = (c->kind == HFader ? t.Width : t.Height) * sc; const Meter& m = meter[p]; return {(int)(taper(m.l) * len), (int)(taper(m.r) * len), (int)(taper(m.hold) * len), (int)(getPos(*c) * len)}; }
static RECT meterRect(int p) { RectF t = track(*faderOf(p)); return p < STRIPS ? RECT{px(t.X - 8), px(t.Y - 9), px(t.GetRight() + 8), px(t.Y + 17)} : RECT{px(t.X - 6), px(t.Y - 8), px(t.GetRight() + 6), px(t.GetBottom() + 8)}; }
static void drawMeter(HDC dc, int p) {
    const Control& c = *faderOf(p); RectF t = track(c); MeterView v = view(p); shown[p] = v; bool h = hover >= 0 && C[hover].kind == Select && C[hover].own == p, s = p == sel && !sync_.on, hot = (hover >= 0 && &C[hover] == &c) || (drag >= 0 && &C[drag] == &c) || (keys && focus >= 0 && &C[focus] == &c); const Meter& m = meter[p];
    Color back = p < STRIPS ? (s ? T->surf : h ? T->hot : T->bg) : T->surf, th = hot ? T->edge : T->thumb, muted = isOn(c) ? T->cell : T->level; for (auto& k : C) if (k.kind == Mute && k.own == p && isOn(k)) muted = T->cell;
    RECT a = meterRect(p); SetDCBrushColor(dc, back.ToCOLORREF()); FillRect(dc, &a, (HBRUSH)GetStockObject(DC_BRUSH)); float pos = getPos(c);
    if (c.kind == HFader) {
        fill(dc, t.X, t.Y, t.Width, t.Height, T->well); float l = std::max(taper(m.l), taper(m.r)), q = taper(m.hold); fill(dc, t.X, t.Y, t.Width * l, t.Height, muted); if (q > .01f) fill(dc, t.X + t.Width * q - 2, t.Y, 2, t.Height, m.hold > -1 ? RECRED : muted);
        float x = t.X + t.Width * pos; fill(dc, x - 6, t.Y - 9, 12, 26, back); fill(dc, x - 4, t.Y - 7, 8, 22, th); fill(dc, x - 3, t.Y - 8, 6, 24, th);
    } else {
        for (int k = 0; k < 2; k++) { float x = t.X + 8 + k * 9, l = taper(k ? m.r : m.l), q = taper(m.hold); fill(dc, x, t.Y, 7, t.Height, T->well); fill(dc, x, t.Y + t.Height * (1 - l), 7, t.Height * l, muted); if (q > .01f) fill(dc, x, t.Y + t.Height * (1 - q), 7, 2, m.hold > -1 ? RECRED : muted); }
        float y = t.Y + t.Height * (1 - pos); fill(dc, t.X - 4, y - 7, 40, 14, back); fill(dc, t.X - 2, y - 4, 36, 8, th); fill(dc, t.X - 1, y - 5, 34, 10, th);
    }
}
static void paint(HDC dc) {
    RECT r; GetClientRect(W, &r); if (r.right < 1 || r.bottom < 1) return;
    if (r.right != lw || r.bottom != lh || !layer[0]) {
        lw = r.right; lh = r.bottom; for (int i = 0; i < 2; i++) { if (!layer[i]) layer[i] = CreateCompatibleDC(dc); HBITMAP b = CreateCompatibleBitmap(dc, lw, lh); SelectObject(layer[i], b); if (bmp[i]) DeleteObject(bmp[i]); bmp[i] = b; }
        sc = std::min(lw / MINW, lh / MINH); VW = lw / sc; VH = lh / sc; build();
    }
    if (dirty) { Graphics g(layer[0]); g.SetSmoothingMode(SmoothingModeAntiAlias); g.SetPixelOffsetMode(PixelOffsetModeHalf); g.SetTextRenderingHint(TextRenderingHintAntiAlias); g.ScaleTransform(sc, sc); unsigned d = dirty; dirty = 0; for (int k = 0; k < REGIONS; k++) if (d >> k & 1) drawRegion(g, k); }
    BitBlt(layer[1], 0, 0, lw, lh, layer[0], 0, 0, SRCCOPY); for (int p = 0; p < N; p++) if (hasMeter(p)) drawMeter(layer[1], p); BitBlt(dc, 0, 0, lw, lh, layer[1], 0, 0, SRCCOPY);
}
static void paintMeters(HDC dc) { for (int p = 0; p < N; p++) if (hasMeter(p) && view(p) != shown[p]) { RECT r = meterRect(p); drawMeter(layer[1], p); BitBlt(dc, r.left, r.top, r.right - r.left, r.bottom - r.top, layer[1], r.left, r.top, SRCCOPY); } }

// ---- Komutlar
static void refresh() { A->apply(); dirty = ~0u; }
static S runKey(bool* set = nullptr) { // Windows ile başlatma kaydı (yalnızca bu kullanıcı)
    HKEY k; wchar_t b[600] = L""; DWORD n = sizeof b; if (RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0, nullptr, 0, KEY_READ | KEY_WRITE, nullptr, &k, nullptr)) return L"";
    if (set) { if (*set) { wchar_t p[500]; GetModuleFileNameW(nullptr, p, 500); S v = L"\"" + S(p) + L"\" /tepsi"; RegSetValueExW(k, L"SesMasasi", 0, REG_SZ, (const BYTE*)v.c_str(), (DWORD)(v.size() + 1) * 2); } else RegDeleteValueW(k, L"SesMasasi"); }
    RegQueryValueExW(k, L"SesMasasi", nullptr, nullptr, (BYTE*)b, &n); RegCloseKey(k); return b;
}
static void tray(DWORD what, const wchar_t* info = nullptr) {
    NOTIFYICONDATAW n{}; n.cbSize = sizeof n; n.hWnd = W; n.uID = 1; n.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP; n.uCallbackMessage = WM_TRAY; n.hIcon = (HICON)LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_SHARED); lstrcpynW(n.szTip, TITLE, 128);
    if (info) { n.uFlags |= NIF_INFO; lstrcpynW(n.szInfoTitle, TITLE, 64); lstrcpynW(n.szInfo, info, 256); } Shell_NotifyIconW(what, &n);
}
static void show() { ShowWindow(W, IsIconic(W) ? SW_RESTORE : SW_SHOW); SetForegroundWindow(W); }
static void applyTheme() { // başlık çubuğu her iki temada da üst çubukla aynı renkte
    pickTheme(A->theme); BOOL dk = TRUE; COLORREF cap = T->bar.ToCOLORREF(), tx = RGB(255, 255, 255); DwmSetWindowAttribute(W, 20, &dk, sizeof dk); DwmSetWindowAttribute(W, 35, &cap, sizeof cap); DwmSetWindowAttribute(W, 36, &tx, sizeof tx); dirty = ~0u; InvalidateRect(W, nullptr, FALSE);
}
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
    static S* out; static HBRUSH back, field;
    switch (m) {
    case WM_INITDIALOG: { out = (S*)l; back = CreateSolidBrush(T->surf.ToCOLORREF()); field = CreateSolidBrush(T->bg.ToCOLORREF()); BOOL dk = darkNow; DwmSetWindowAttribute(d, 20, &dk, sizeof dk); SendDlgItemMessageW(d, 100, EM_SETLIMITTEXT, 24, 0); return TRUE; }
    case WM_DESTROY: DeleteObject(back); DeleteObject(field); break;
    case WM_CTLCOLORDLG: return (INT_PTR)back;
    case WM_CTLCOLORSTATIC: case WM_CTLCOLOREDIT: SetTextColor((HDC)a, T->ink.ToCOLORREF()); SetBkColor((HDC)a, (m == WM_CTLCOLOREDIT ? T->bg : T->surf).ToCOLORREF()); return (INT_PTR)(m == WM_CTLCOLOREDIT ? field : back);
    case WM_COMMAND:
        if (LOWORD(a) == IDOK) { wchar_t b[64] = L""; GetDlgItemTextW(d, 100, b, 64); *out = cleanName(b); if (out->empty()) { MessageBeep(MB_ICONWARNING); SetFocus(GetDlgItem(d, 100)); return TRUE; } EndDialog(d, 1); return TRUE; }
        if (LOWORD(a) == IDCANCEL) { EndDialog(d, 0); return TRUE; }
    } return FALSE;
}
static S menuText(S s) { for (size_t i = 0; (i = s.find(L'&', i)) != S::npos; i += 2) s.insert(i, 1, L'&'); return s; }
static void sceneMenu(const Control& c);

static void command(int id) {
    if (id >= ID_TAB && id < ID_TAB + 4) { if (sync_.on) syncEnd(true); A->loadScene(tabs[id - ID_TAB]); dirty = ~0u; return; }
    if (id >= ID_THEME && id < ID_THEME + 3) { A->theme = id - ID_THEME; applyTheme(); A->save(); return; }
    if (sync_.on && (id == ID_ADDAPP || id == ID_POWER || id == ID_REC || id == ID_FULL || id == ID_SCENE || id == ID_RESET)) syncEnd(true);
    switch (id) {
    case ID_FULL:
        if (A->guard.active()) fullOff(); else if (!A->power) say(L"Önce mikseri aç."); else fullOn(); return;
    case ID_SYNC: {
        if (sync_.on) { syncEnd(true); return; } if (!A->power) { command(ID_POWER); return; } if (A->rec.on) { say(L"Kayıt sürerken eşitleme yapılamaz."); return; }
        bool direct = false; for (bool d : A->direct) direct |= d; if (!direct) { syncStart(); return; }
        if (MessageBoxW(W, L"Windows'un kendi çaldığı çıkış geciktirilemediği için eşitleme Tam denetim ister.\n\nTam denetim açılsın mı?", L"Eşitle", MB_YESNO | MB_ICONQUESTION) == IDYES && fullOn()) sync_.startAt = GetTickCount() + 2500; // çıkışların açılmasını bekle
        return; }
    case ID_SYNC_NEXT: { int b = nextBus(sync_.b); if (b >= 0) syncPair(b); else { syncEnd(true); say(L"Eşitlendi. Bu kulaklıklar yeniden takılınca ayarları kendiliğinden gelir."); } return; }
    case ID_SYNC_CANCEL: syncEnd(false); return;

    case ID_SHOW: show(); break;
    case ID_POWER: A->power = !A->power; if (!A->power && A->rec.on) command(ID_REC); if (!A->power) A->leaveFull(); else if (A->full) A->enterFull(); refresh(); break;
    case ID_MIC: A->P.strip[MIC].mute = !A->P.strip[MIC].mute; touchOwn(MIC); break;
    case ID_REC:
        if (A->rec.on) { A->rec.stop(); say(L"Kaydedildi: " + A->rec.path, 10000); } else if (!A->power) say(L"Kayıt için önce mikseri aç."); else if (A->record()) say(L"Kayıt başladı.", 2500); else say(L"Kayıt dosyası oluşturulamadı: " + A->rec.path, 10000);
        touch(R_TOP); break;
    case ID_EXIT: DestroyWindow(W); return;
    case ID_AUTORUN: { bool on = runKey().empty(); runKey(&on); break; }
    case ID_TRAY: A->trayOnClose = !A->trayOnClose; break;
    case ID_HOTKEY: A->hotkey = !A->hotkey; setHotkey(); break;
    case ID_FOLDER: ShellExecuteW(W, L"open", A->recFolder().c_str(), nullptr, nullptr, SW_SHOWNORMAL); break;
    case ID_SOUND: ShellExecuteW(W, L"open", L"ms-settings:sound", nullptr, nullptr, SW_SHOWNORMAL); break;
    case ID_RESET:
        if (MessageBoxW(W, L"Bütün ses, ton ve gecikme ayarları sıfırlansın mı? Seçtiğin cihazlar ve yollar kalır.", TITLE, MB_YESNO | MB_ICONQUESTION) == IDYES) { for (auto& c : C) { if (c.v) *c.v = c.def; if (c.b && c.id <= 0) *c.b = false; } dirty = ~0u; } break;
    case ID_CABLE:
        if (MessageBoxW(W, L"Tam denetim için bilgisayarda bir sanal ses kablosu gerekiyor, bulunamadı.\n\n1. Ücretsiz VB-CABLE programını kur (vb-audio.com).\n2. Bilgisayarı yeniden başlat.\n3. Tam denetim düğmesine yeniden bas, gerisini program yapar.\n\nVB-CABLE sayfası açılsın mı?", L"Tam denetim", MB_YESNO | MB_ICONINFORMATION) == IDYES) ShellExecuteW(W, L"open", L"https://vb-audio.com/Cable/", nullptr, nullptr, SW_SHOWNORMAL); break;
    }
    if (id != ID_SHOW && id != ID_SOUND && id != ID_FOLDER) A->save();
}
static POINT below(const Control& c) { POINT p = {px(c.r.X), px(c.r.GetBottom() + 3)}; ClientToScreen(W, &p); return p; }
static void settingsMenu(const Control& c) {
    HMENU m = CreatePopupMenu(); auto item = [&](int id, const wchar_t* t, bool on = false) { AppendMenuW(m, MF_STRING | (on ? MF_CHECKED : 0), id, t); }; auto line = [&] { AppendMenuW(m, MF_SEPARATOR, 0, nullptr); };
    HMENU th = CreatePopupMenu(); const wchar_t* tn[3] = {L"Windows ile aynı", L"Açık", L"Koyu"}; for (int k = 0; k < 3; k++) AppendMenuW(th, MF_STRING | (A->theme == k ? MF_CHECKED : 0), ID_THEME + k, tn[k]);
    item(ID_POWER, L"Mikser açık", A->power); AppendMenuW(m, MF_POPUP, (UINT_PTR)th, L"Görünüm"); line(); item(ID_AUTORUN, L"Windows ile başlat", !runKey().empty()); item(ID_TRAY, L"Kapatınca tepside çalışmaya devam et", A->trayOnClose); item(ID_HOTKEY, L"Ctrl+Alt+M mikrofonu sustursun", A->hotkey); line();
    item(ID_FOLDER, L"Kayıt klasörünü aç"); item(ID_SOUND, L"Windows ses ayarları"); line(); item(ID_RESET, L"Bütün ayarları sıfırla..."); item(ID_EXIT, L"Çıkış"); S v = S(TITLE) + L" " + VERSION; line(); AppendMenuW(m, MF_STRING | MF_GRAYED, 0, v.c_str());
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
    loadTabs(); build();
}
static void appMenu(const Control& c, int row) { // row -1: yeni satır
    if (!Programs::supported()) { say(L"Uygulamaları ayırmak için Windows 10 sürüm 2004 ya da daha yenisi gerekiyor.", 9000); return; }
    auto list = A->playing(); HMENU m = CreatePopupMenu(); size_t free = 0; S cur = row < 0 ? S() : A->appExe[row];
    for (size_t i = 0; i < list.size() && i < 100; i++) { bool used = false; for (int k = 0; k < APPS; k++) used |= k != row && A->appExe[k] == list[i].exe; if (used) continue; free++; AppendMenuW(m, MF_STRING | (list[i].exe == cur ? MF_CHECKED : 0), ID_APPS + i, (menuText(list[i].name) + L"  (" + menuText(list[i].exe) + L")").c_str()); }
    if (!free) AppendMenuW(m, MF_STRING | MF_GRAYED, 0, L"Ses çalan başka uygulama yok. Önce uygulamada bir ses çal.");
    if (row >= 0) { AppendMenuW(m, MF_SEPARATOR, 0, nullptr); AppendMenuW(m, MF_STRING, ID_APP_REMOVE, L"Satırı kaldır"); }
    POINT p = below(c); int id = TrackPopupMenu(m, TPM_RETURNCMD, p.x, p.y, 0, W, nullptr); DestroyMenu(m); if (!id) return;
    if (id == ID_APP_REMOVE) { S n = A->appName[row]; A->setApp(row, {}); sel = PC; say(n + L" yeniden Bilgisayar satırından çalıyor."); }
    else {
        if (!A->guard.active()) { if (!A->power) { say(L"Önce mikseri aç."); return; } if (MessageBoxW(W, L"Uygulamaları ayırmak Tam denetim ister.\n\nTam denetim açılsın mı?", L"Uygulama ekle", MB_YESNO | MB_ICONQUESTION) != IDYES || !fullOn()) return; }
        if (row < 0) row = A->freeRow(); if (row < 0) return; A->setApp(row, list[id - ID_APPS]); sel = APP + row; say(A->appName[row] + L" artık ayrı bir satırda. Sesini ve kulaklıklarını oradan ayarla.");
    }
    build();
}
static void deviceMenu(const Control& c) {
    if (c.own >= APP && c.own < STRIPS) { appMenu(c, c.own - APP); return; }
    if (c.own == PC && A->guard.active()) { say(L"Tam denetim açıkken bilgisayar sesi kendiliğinden alınır. Başka cihaz seçmek için onu kapat."); return; }
    bool bus = isBus(c); S& cur = bus ? A->busId[busOf(c)] : A->inId[c.own]; auto& list = bus || c.own == PC ? A->outs : A->ins; HMENU m = CreatePopupMenu();
    AppendMenuW(m, MF_STRING | (cur.empty() ? MF_CHECKED : 0), ID_DEV, c.own == PC ? L"Otomatik (Windows ana çıkışı)" : L"Yok"); AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    for (size_t i = 0; i < list.size(); i++) { bool used = false; if (bus) for (int b = 0; b < BUSES; b++) used |= b != busOf(c) && A->busId[b] == list[i].id; S t = list[i].full(); if (bus && A->guard.active() && list[i].id == A->guard.record().virt) { used = true; t += L"  - Tam denetim kullanıyor"; } else if (list[i].id == A->defOut) t += L"  - Windows ana çıkışı"; AppendMenuW(m, MF_STRING | (list[i].id == cur ? MF_CHECKED : 0) | (used ? MF_GRAYED : 0), ID_DEV + 1 + i, t.c_str()); }
    if (list.empty()) AppendMenuW(m, MF_STRING | MF_GRAYED, 0, L"Bağlı cihaz bulunamadı");
    POINT p = below(c); int id = TrackPopupMenu(m, TPM_RETURNCMD, p.x, p.y, 0, W, nullptr); DestroyMenu(m);
    if (id >= ID_DEV) { size_t k = id - ID_DEV; S to = k && k <= list.size() ? list[k - 1].id : S(); if (bus) A->pickBus(busOf(c), to); else cur = to; if (bus && !to.empty()) sel = c.own; refresh(); A->save(); }
}
static void press(int i) {
    const Control c = C[i]; if (!visible(c)) return; if (c.kind == Select) { if (!sync_.on) { sel = c.own; dirty = ~0u; } return; } if (sync_.on && isBus(c)) { say(L"Önce eşitlemeyi bitir."); return; }
    if (c.kind == Pick) { deviceMenu(c); return; } if (c.kind == Button) { if (c.id == ID_SYNC_STEP) { sync_.ms = std::max(-400.f, std::min(400.f, sync_.ms + c.def)); touch(R_SIDE); return; } if (c.id == ID_SCENE) { command(ID_SCENE); sceneMenu(c); return; } if (c.id == ID_ADDAPP) { if (sync_.on) syncEnd(true); appMenu(c, -1); return; }
        if (c.id == ID_SETTINGS) settingsMenu(c); else command(c.id); return; }
    if (!enabled(c)) return;
    if (c.kind == Mute && isBus(c) && A->direct[busOf(c)]) { if (auto* e = A->vol[busOf(c)].p) e->SetMute(!isOn(c), nullptr); } else *c.b = !*c.b;
    touchOwn(c.own); A->save();
}
static int hit(LPARAM l) { float x = GET_X_LPARAM(l) / sc, y = GET_Y_LPARAM(l) / sc; for (int i = 0; i < (int)C.size(); i++) if (visible(C[i]) && C[i].r.Contains(x, y)) return i; return -1; }
static void setHover(int h) { if (h == hover) return; if (hover >= 0) touch(C[hover].region); if (h >= 0) touch(C[h].region); hover = h; touch(R_LEFT); }
static void nudge(int i, float steps) { // fare tekeri ve ok tuşları; milisaniyelerde adım 1
    const Control& c = C[i]; if (!visible(c) || !draggable(c) || !enabled(c) || (sync_.on && c.own != OWN_SYNC && c.unit[0] == L'm')) return;
    if (c.unit[0] == L'm') { *c.v = std::max(c.lo, std::min(c.hi, *c.v + (steps > 0 ? 1.f : -1.f))); touch(R_SIDE); touch(R_LEFT); touchOwn(c.own); } else setPos(c, getPos(c) + steps * .02f); A->save();
}
static void tick() {
    static int n = 0; n++;
    if (n % 3 == 0) { int old = A->systemPercent; if (A->poll()) { A->save(); syncEnd(true); say(L"Sanal aygıt sesi geçirmedi, Tam denetim kapatıldı. Çıkışın eski haline döndü.", 12000); dirty = ~0u; } if (old != A->systemPercent) touchOwn(PC); }
    if (n % 9 == 0) { // uygulama kanalları: durum değişince satırlar yenilenir
        static int was = 0; A->pollApps(); int now = A->split | (A->P.apps ? 8 : 0); for (int k = 0; k < APPS; k++) now |= A->appOpen[k] ? 16 << k : 0;
        if (now != was) { int old = was & 7; was = now; for (int i : rows) touchOwn(i); if (old != A->split) { if (A->split == App::Broken) say(L"Windows uygulama seslerini ayıramadı. Ses eskisi gibi Bilgisayar satırından çalıyor. Yeniden denemek için Tam denetim'i kapatıp aç.", 15000); if (A->split == App::Trapped) say(L"Ses Masası'nı " + A->trappedBy + L" başlatmış, bu yüzden sesler ayrılamıyor. Programı kapatıp masaüstünden aç.", 15000); } }
    }
    if (sync_.on) { float was[BUSES]; for (int b = 0; b < BUSES; b++) was[b] = A->P.bus[b].delay; syncApply(); for (int b = 0; b < BUSES; b++) if (was[b] != A->P.bus[b].delay) touchOwn(STRIPS + b); if (A->out[sync_.ref].state != State::Live || A->out[sync_.b].state != State::Live) { syncEnd(true); say(L"Kulaklıklardan biri ayrıldı, eşitleme durdu."); } }
    else if (sync_.startAt && (int)(GetTickCount() - sync_.startAt) > 0) syncStart();
    for (int p = 0; p < STRIPS + BUSES; p++) { // göstergeler: anında yükselir, yavaşça düşer
        Meter& m = meter[p]; float l = 0, r = 0; bool bus = p >= STRIPS;
        if (bus && A->direct[p - STRIPS]) { l = meter[PC].l; r = meter[PC].r; if (!A->power) l = r = -60; m.l = l; m.r = r; m.hold = A->power ? meter[PC].hold : -60; continue; }
        auto& pk = bus ? A->out[p - STRIPS].peak : A->src[p == PC && A->P.apps ? (int)REST : p].peak; auto db = [](float v) { return v < .001f ? -60.f : 20 * log10f(v); }; l = db(pk[0].exchange(0)); r = db(pk[1].exchange(0)); if (p >= APP && !bus && !A->P.apps) l = r = -60;
        m.l = std::max(l, m.l - 1.1f); m.r = std::max(r, m.r - 1.1f); float q = std::max(l, r); if (q >= m.hold) { m.hold = q; m.wait = 40; } else if (--m.wait < 0) m.hold = std::max(-60.f, m.hold - 1.f);
    }
    static State last[STRIPS + BUSES]; for (int p = 0; p < STRIPS + BUSES; p++) { State s = A->node(p).state; if (s != last[p]) { last[p] = s; touchOwn(p); touch(R_LEFT); } }
    if (A->rec.on && n % 15 == 0) touch(R_TOP); if (A->rec.failed && A->rec.on) { A->rec.stop(); say(L"Kayıt durdu: diske yazılamadı.", 15000); touch(R_TOP); }
    if (n % 15 == 0 && drag < 0) for (int b = 0; b < BUSES; b++) if (A->direct[b]) { static float v0[BUSES]; static BOOL m0[BUSES]; float v = 0; BOOL m = FALSE; if (auto* e = A->vol[b].p) { e->GetMasterVolumeLevelScalar(&v); e->GetMute(&m); if (v != v0[b] || m != m0[b]) { v0[b] = v; m0[b] = m; touchOwn(STRIPS + b); } } }
    if (!notice.empty() && (int)(GetTickCount() - noticeUntil) > 0) { notice.clear(); touch(R_LEFT); }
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
    case WM_GETMINMAXINFO: ((MINMAXINFO*)l)->ptMinTrackSize = {860, 580}; return 0;
    case WM_SIZE: if (a == SIZE_RESTORED && IsWindowVisible(w) && A) { RECT r; GetWindowRect(w, &r); A->winW = r.right - r.left; A->winH = r.bottom - r.top; } InvalidateRect(w, nullptr, FALSE); return 0;
    case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK: {
        if (keys) { keys = false; dirty = ~0u; } int i = hit(l); if (i < 0) return 0; const Control& c = C[i]; if (!draggable(c)) { press(i); return 0; } if (isBus(c) || (c.own >= 0 && c.own < STRIPS)) if (sel != c.own && !sync_.on) { sel = c.own; dirty = ~0u; } if (!enabled(c)) return 0;
        if (m == WM_LBUTTONDBLCLK) { if (!directFader(c)) *c.v = c.def; touch(c.region); touchOwn(c.own); A->save(); return 0; }
        dragY = (float)GET_Y_LPARAM(l); dragX = (float)GET_X_LPARAM(l); dragPos = getPos(c); 
        { RectF k = c.kind == HFader || c.kind == VFader ? track(c) : c.kind == Slider ? RectF(c.r.X + 5, 0, c.r.Width - 10, 0) : RectF(); float at = horizontal(c) ? (dragX / sc - k.X) / k.Width : 1 - (dragY / sc - k.Y) / k.Height, len = horizontal(c) ? k.Width : k.Height;
          if (c.kind != EqDot && std::fabs(at - dragPos) * len > 8) { dragPos = at; setPos(c, at); } dragPos = std::max(0.f, std::min(1.f, dragPos)); }
        drag = i; SetCapture(w); touch(c.region); return 0; }
    case WM_MOUSEMOVE:
        if (drag >= 0) { const Control& c = C[drag]; float y = (float)GET_Y_LPARAM(l), k = (a & MK_SHIFT) ? .2f : 1.f, x = (float)GET_X_LPARAM(l), len = c.kind == EqDot ? 148 : c.kind == VFader ? track(c).Height : c.kind == HFader ? track(c).Width : c.r.Width - 10; dragPos += (horizontal(c) ? x - dragX : dragY - y) / sc / len * k; dragX = x; dragY = y; setPos(c, dragPos); touch(R_LEFT); }
        else setHover(hit(l)); if (!tracking) { TRACKMOUSEEVENT t{sizeof t, TME_LEAVE, w, 0}; TrackMouseEvent(&t); tracking = true; } return 0;
    case WM_MOUSELEAVE: tracking = false; setHover(-1); return 0;
    case WM_LBUTTONUP: case WM_CAPTURECHANGED: if (drag >= 0) { touch(C[drag].region); touch(R_LEFT); drag = -1; if (m == WM_LBUTTONUP) ReleaseCapture(); A->save(); } return 0;
    case WM_MOUSEWHEEL: { POINT p = {GET_X_LPARAM(l), GET_Y_LPARAM(l)}; ScreenToClient(w, &p); int i = hit(MAKELPARAM(p.x, p.y)); if (i >= 0) nudge(i, GET_WHEEL_DELTA_WPARAM(a) / 120.f * (GetKeyState(VK_SHIFT) < 0 ? .25f : 1)); return 0; }
    case WM_SETCURSOR: if (LOWORD(l) == HTCLIENT) { SetCursor(LoadCursor(nullptr, hover >= 0 && enabled(C[hover]) ? IDC_HAND : IDC_ARROW)); return TRUE; } break;
    case WM_KEYDOWN: { int n = (int)C.size();
        if (a == VK_TAB) { keys = true; do focus = focus < 0 ? 0 : (focus + (GetKeyState(VK_SHIFT) < 0 ? n - 1 : 1)) % n; while (!visible(C[focus]) || !enabled(C[focus])); dirty = ~0u; }
        else if (keys && focus >= 0) { if (a == VK_UP || a == VK_RIGHT) nudge(focus, 1); else if (a == VK_DOWN || a == VK_LEFT) nudge(focus, -1); else if (a == VK_SPACE || a == VK_RETURN) press(focus); } return 0; }
    case WM_SETTINGCHANGE: if (A && A->theme == 0 && l && !lstrcmpW((LPCWSTR)l, L"ImmersiveColorSet") && windowsDark() != darkNow) applyTheme(); return 0;
    case WM_HOTKEY: command(ID_MIC); return 0;
    case WM_DPICHANGED: { RECT* r = (RECT*)l; SetWindowPos(w, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE); return 0; }
    case WM_TRAY:
        if (l == WM_LBUTTONUP) show();
        if (l == WM_RBUTTONUP) { HMENU k = CreatePopupMenu(); AppendMenuW(k, MF_STRING, ID_SHOW, L"Mikseri göster"); AppendMenuW(k, MF_STRING | (A->P.strip[MIC].mute ? MF_CHECKED : 0), ID_MIC, L"Mikrofonu sustur"); AppendMenuW(k, MF_STRING, ID_REC, A->rec.on ? L"Kaydı durdur" : L"Kaydı başlat"); AppendMenuW(k, MF_STRING | (A->power ? MF_CHECKED : 0), ID_POWER, L"Mikser açık"); AppendMenuW(k, MF_SEPARATOR, 0, nullptr); AppendMenuW(k, MF_STRING, ID_EXIT, L"Çıkış"); POINT p; GetCursorPos(&p); SetForegroundWindow(w); int id = TrackPopupMenu(k, TPM_RETURNCMD, p.x, p.y, 0, w, nullptr); DestroyMenu(k); if (id) command(id); }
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
    static App app; A = &app; if (!app.init()) { MessageBoxW(nullptr, L"Windows ses sistemine ulaşılamadı.", TITLE, MB_ICONERROR); return 1; } loadTabs(); build();
    WNDCLASSEXW c{}; c.cbSize = sizeof c; c.style = CS_DBLCLKS; c.lpfnWndProc = proc; c.hInstance = hi; c.lpszClassName = CLS; c.hIcon = (HICON)LoadImageW(hi, MAKEINTRESOURCEW(1), IMAGE_ICON, 0, 0, LR_DEFAULTSIZE); c.hIconSm = (HICON)LoadImageW(hi, MAKEINTRESOURCEW(1), IMAGE_ICON, 16, 16, 0); RegisterClassExW(&c);
    W = CreateWindowExW(0, CLS, TITLE, WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, 800, 600, nullptr, nullptr, hi, nullptr);
    applyTheme();
    { // ekrana sığan, oranı koruyan ilk boyut; sonraki açılışlarda son boyut
        MONITORINFO mi{}; mi.cbSize = sizeof mi; GetMonitorInfoW(MonitorFromWindow(W, MONITOR_DEFAULTTONEAREST), &mi); RECT wa = mi.rcWork, e{0, 0, 0, 0}; UINT dpi = GetDpiForWindow(W); AdjustWindowRectExForDpi(&e, WS_OVERLAPPEDWINDOW, FALSE, 0, dpi); int fx = e.right - e.left, fy = e.bottom - e.top, aw = wa.right - wa.left, ah = wa.bottom - wa.top;
        float k = std::min(dpi / 96.f, std::min((aw * .96f - fx) / MINW, (ah * .96f - fy) / MINH)); int ww = (int)(MINW * k) + fx, hh = (int)(MINH * k) + fy; if (app.winW >= 860 && app.winH >= 580 && app.winW <= aw && app.winH <= ah) { ww = app.winW; hh = app.winH; }
        SetWindowPos(W, nullptr, wa.left + (aw - ww) / 2, wa.top + (ah - hh) / 2, ww, hh, SWP_NOZORDER | SWP_NOACTIVATE); }
    tray(NIM_ADD); setHotkey(); app.en->RegisterEndpointNotificationCallback(&notify); SetTimer(W, T_METER, 33, nullptr); if (!wcsstr(args, L"/tepsi")) ShowWindow(W, SW_SHOW);
    MSG m; while (GetMessageW(&m, nullptr, 0, 0) > 0) { TranslateMessage(&m); DispatchMessageW(&m); }
    app.en->UnregisterEndpointNotificationCallback(&notify); app.shutdown(); ExitProcess(0);
}
