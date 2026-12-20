// Uygulama kanallarının kuralları: hangi süreç hangi satıra gider, akışlar nasıl birleşir
#include "apps.h"
#include <cmath>
#include <cstdio>
static int bad = 0;
static void check(const char* name, bool ok) { printf("%-72s %s\n", name, ok ? "tamam" : "HATA"); bad += !ok; }
typedef std::vector<unsigned> L;
// 1 explorer -> 10 discord (11 ses alt sureci), 20 chrome (21), 30 steam -> 31 oyun, 40 spotify, 99 Ses Masasi
static std::vector<Proc> pc() { return {{1, 0, 1, L"explorer.exe"}, {10, 1, 5, L"discord.exe"}, {11, 10, 6, L"discord.exe"}, {20, 1, 5, L"chrome.exe"}, {21, 20, 7, L"chrome.exe"}, {30, 1, 5, L"steam.exe"}, {31, 30, 9, L"oyun.exe"}, {40, 1, 8, L"spotify.exe"}, {99, 1, 20, L"sesmasasi.exe"}}; }
int main() {
    { auto p = planCapture(pc(), 99, {11, 21, 40}, {L"discord.exe", L"", L""}); check("Uygulama en ustteki sureciyle yakalanir", p.app[0] == L{10} && p.app[1].empty()); check("Kalan sesler tek tek toplanir", p.rest == L({21, 40}) && p.any && p.trapped.empty()); }
    { auto p = planCapture(pc(), 99, {11, 21}, {L"", L"", L""}); check("Hic satir yoksa ayirma yapilmaz", !p.any); }
    { auto p = planCapture(pc(), 99, {21}, {L"vlc.exe", L"", L""}); check("Uygulama acik degilse ayirma yapilmaz", !p.any && p.app[0].empty()); }
    { auto p = planCapture(pc(), 99, {11, 99, 0}, {L"discord.exe", L"", L""}); check("Kendi sesimiz ve sistem oturumu asla yakalanmaz", p.rest.empty() && p.any); }
    { auto p = planCapture(pc(), 99, {1, 11, 21}, {L"discord.exe", L"", L""}); check("Bizi baslatan surec yakalanmaz (yanki olur)", p.rest == L{21} && p.trapped.empty()); }
    { auto q = pc(); q.back().parent = 20; auto p = planCapture(q, 99, {11, 21}, {L"discord.exe", L"", L""}); check("Tarayicidan acildiysak tarayicinin yalnizca ses sureci alinir", p.any && p.rest == L{21} && p.trapped.empty());
      p = planCapture(q, 99, {11, 21}, {L"chrome.exe", L"", L""}); check("  tarayici satir olarak secilse de", p.any && p.app[0] == L{21} && p.rest == L{11});
      p = planCapture(q, 99, {11}, {L"chrome.exe", L"", L""}); check("  tarayici henuz ses calmiyorsa beklenir", !p.any && p.trapped.empty());
      p = planCapture(q, 99, {11, 20}, {L"discord.exe", L"", L""}); check("Bizi baslatan surecin kendisi caliyorsa ayirma yerine uyari verilir", !p.any && p.app[0].empty() && p.trapped == L"chrome.exe");
      p = planCapture(q, 99, {11, 20}, {L"chrome.exe", L"", L""}); check("  satir olarak secilse de", !p.any && p.trapped == L"chrome.exe"); }
    { auto p = planCapture(pc(), 99, {30, 31, 40}, {L"oyun.exe", L"", L""}); check("Satirdaki oyunu iceren Steam kalanlara eklenmez (cift ses olur)", p.app[0] == L{31} && p.rest == L{40}); }
    { auto p = planCapture(pc(), 99, {30, 31, 40}, {L"steam.exe", L"oyun.exe", L""}); check("Ic ice iki satirda oyun kendi satirinda kalir", p.app[0].empty() && p.app[1] == L{31}); }
    { auto p = planCapture(pc(), 99, {30, 31, 40}, {L"spotify.exe", L"", L""}); check("Kalanlarda ust surec altindakini kapsar", p.rest == L{30}); }
    { auto q = pc(); q.push_back({50, 0, 9, L"discord.exe"}); auto p = planCapture(q, 99, {11, 50}, {L"discord.exe", L"", L""}); check("Ayni uygulamanin iki kopyasi ayni satira gelir", p.app[0] == L({10, 50})); }
    { auto q = pc(); q[3].parent = 40; q[7].born = 30; auto p = planCapture(q, 99, {21, 40}, {L"discord.exe", L"", L""}); check("Yeniden kullanilan surec numarasi akraba sayilmaz", p.rest == L({21, 40})); }
    { auto q = pc(); q[0].parent = 10; q[0].born = q[1].born = 0; auto p = planCapture(q, 99, {21}, {L"discord.exe", L"", L""}); check("Dongulu surec agaci takilmaz", true); (void)p; }
    { auto q = pc(); q.push_back({60, 40, 9, L"msedgewebview2.exe"}); check("WebView2 alt sureci asil uygulamanin adiyla gorunur", ownerExe(q, 60) == L"spotify.exe" && ownerExe(q, 21) == L"chrome.exe"); }

    check("Yakalananlar ana cikisla tutuyorsa sorun yok", !missing(.5f, .5f) && !missing(.5f, .9f) && !missing(0, 0) && !missing(.002f, 0)); check("Ana cikista calan ses yakalanmiyorsa fark edilir", missing(.1f, 0) && missing(.5f, .1f));
    { Blend b; std::vector<float> x(960, .25f), y(960, .5f), o; int64_t t = 0; b.push(1, x.data(), 480, t); b.push(2, y.data(), 480, t); int n = b.pull(o, t); check("Iki akis ornek ornek toplanir", n == 480 && std::fabs(o[0] - .75f) < 1e-6 && std::fabs(o[959] - .75f) < 1e-6);
      b.push(1, x.data(), 480, t += 10000000); check("Digeri gelene kadar beklenir", b.pull(o, t) == 0); b.push(2, y.data(), 480, t); check("  gelince birlikte verilir", b.pull(o, t) == 480);
      int total = 0; for (int k = 0; k < 20; k++) { b.push(1, x.data(), 480, t += 10000000); total += b.pull(o, t); } check("Duran akis digerini kilitlemez", total >= 480 * 13 && std::fabs(o[0] - .25f) < 1e-6);
      b.drop(1); b.drop(2); total = 0; for (int k = 0; k < 100; k++) total += b.pull(o, t += 10000000); check("Hic akis yokken saatle sessizlik uretilir", std::abs(total - 48000) < 1500 && o[0] == 0); }
    { Blend b; std::vector<float> x(960 * 30, .1f), o; int64_t t = 0; b.push(1, x.data(), 480, t); b.push(2, x.data(), 480 * 20, t); b.pull(o, t); int worst = 0; for (int k = 0; k < 50; k++) { t += 10000000; b.push(1, x.data(), 480, t); b.push(2, x.data(), 480, t); b.pull(o, t); worst = b.backlog(); } check("Geride biriken ses gecikmeye donusmez", worst <= 4800); }
    { Blend b; std::vector<float> x(960, .1f), o; int64_t t = 0; long in = 0, out = 0; for (int k = 0; k < 6000; k++) { t += 10000000; for (int id = 1; id < 4; id++) if ((k + id) % 7 || id == 1) b.push(id, x.data(), 480, t); in += 480; out += b.pull(o, t); } check("Uzun calismada hiz korunur (60 sn)", std::labs(in - out) <= 4800); }
    printf(bad ? "\n%d test basarisiz\n" : "\nButun testler gecti\n", bad); return bad;
}
