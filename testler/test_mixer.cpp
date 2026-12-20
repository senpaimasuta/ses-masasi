// Karıştırma çekirdeğinin bilgisayarsız testi:  g++ -O2 -std=c++17 -Isrc testler/test_mixer.cpp && ./a.out
#include "mixer.h"
#include <cstdio>
#include <cstdlib>
#include <functional>
static int bad = 0;
static void check(const char* name, bool ok, double v) { printf("%-58s %10.3f  %s\n", name, v, ok ? "tamam" : "HATA"); bad += !ok; }
struct Rig {
    Params P; Source S[SOURCES]; BusMixer M; double tS = 0, tD = 0.005; int rate; uint64_t ph = 0;
    std::function<float(int, double)> sig = [](int, double) { return 0.f; }; std::function<bool(double)> feed = [](double) { return true; };
    Rig(int out, int route = 0) : M(route, out, 10), rate(out) { for (auto& s : S) { s.rate = 48000; s.epoch = 1; } }
    std::vector<float> run(double sec) {
        std::vector<float> o, b(rate / 100 * 2), a(960); double end = tD + sec;
        while (tD < end) {
            if (tS <= tD) { for (int i = 0; i < SOURCES; i++) { for (int k = 0; k < 480; k++) a[k*2] = a[k*2+1] = sig(i, (ph + k) / 48000.0); if (feed(tS)) S[i].ring.write(a.data(), 480, (int64_t)(tS * 1e9)); } ph += 480; tS += .01; }
            else { M.process(P, S, b.data(), rate / 100, (int64_t)(tD * 1e9)); o.insert(o.end(), b.begin(), b.end()); tD += .01; }
        } return o;
    }
};
static float amp(const std::vector<float>& x, double f, double fs, size_t from, int ch = 0) { double s = 0, c = 0; size_t n = 0; for (size_t i = from; i * 2 + 1 < x.size(); i++, n++) { double w = 2 * 3.14159265358979 * f * i / fs; s += x[i*2+ch] * sin(w); c += x[i*2+ch] * cos(w); } return (float)(2 * sqrt(s*s + c*c) / n); }
static float db(float v) { return 20 * log10(std::max(v, 1e-7f)); }
static float sn(double f, double t) { return (float)sin(2 * 3.14159265358979 * f * t); }
int main() {
    { Rig r(48000); r.sig = [](int i, double t) { return i == PC ? .25f * sn(1000, t) : i == MIC ? .25f * sn(500, t) : 0; }; r.P.strip[PC].route[0] = true;
      auto o = r.run(2); check("Yonlendirilen kanal birebir gecer (dB)", fabs(db(amp(o, 1000, 48000, 48000)) + 12.04) < .05, db(amp(o, 1000, 48000, 48000))); check("Yonlendirilmeyen kanal duyulmaz (dB)", db(amp(o, 500, 48000, 48000)) < -80, db(amp(o, 500, 48000, 48000)));
      r.P.strip[MIC].route[0] = true; r.P.strip[MIC].solo = true; o = r.run(2); check("Solo digerlerini susturur (dB)", db(amp(o, 1000, 48000, 48000)) < -80, db(amp(o, 1000, 48000, 48000)));
      r.P.strip[MIC].solo = false; r.P.strip[MIC].pan = 1; o = r.run(2); check("Denge saga: solda mikrofon yok (dB)", db(amp(o, 500, 48000, 48000, 0)) < -80, db(amp(o, 500, 48000, 48000, 0))); }
    { Rig r(48000); double f = 60; r.sig = [&](int i, double t) { return i == PC ? .1f * sn(f, t) : 0; }; r.P.strip[PC].route[0] = true; r.P.strip[PC].bass = 12; auto o = r.run(2); float v = db(amp(o, f, 48000, 48000)) + 20; check("Bas +12 dB, 60 Hz kazanci", fabs(v - 12) < 1.2, v);
      f = 4000; o = r.run(2); v = db(amp(o, f, 48000, 48000)) + 20; check("Bas dugmesi 4 kHz'e dokunmaz (dB)", fabs(v) < .2, v); r.P.strip[PC].bass = 0; r.P.strip[PC].treble = -12; f = 15000; o = r.run(2); v = db(amp(o, f, 48000, 48000)) + 20; check("Tiz -12 dB, 15 kHz", fabs(v + 12) < 1.2, v);
      r.P.strip[PC].treble = 0; r.P.strip[PC].mid = 6; f = 1200; o = r.run(2); v = db(amp(o, f, 48000, 48000)) + 20; check("Orta +6 dB, 1,2 kHz", fabs(v - 6) < .3, v); }
    { Rig r(44100); r.sig = [](int i, double t) { return .7f * sn(300 + 400 * i, t); }; for (auto& s : r.P.strip) { s.route[0] = true; s.gain = 12; } auto o = r.run(3); float m = 0; for (float v : o) m = std::max(m, fabsf(v)); check("Asiri yuklemede sinirlayici tavani (0,966)", m <= .9661f && m > .9f, m); }
    { Rig r(48000); float a = .004f; r.sig = [&](int i, double t) { return i == MIC ? a * sn(700, t) : 0; }; r.P.strip[MIC].route[0] = true; r.P.strip[MIC].gate = 5; r.run(2); auto o = r.run(1); check("Gurultu kapisi ugultuyu keser (dB)", db(amp(o, 700, 48000, 0)) < -80, db(amp(o, 700, 48000, 0))); a = .2f; r.run(.5); o = r.run(1); check("Gurultu kapisi konusmayi gecirir (dB)", fabs(db(amp(o, 700, 48000, 0)) + 13.98) < .1, db(amp(o, 700, 48000, 0))); }
    { Rig r(48000); float m = 0; r.sig = [&](int i, double t) { return i == PC ? .2f * sn(1000, t) : i == MIC ? m * sn(300, t) : 0; }; r.P.strip[PC].route[0] = true; r.P.strip[PC].duck = 12; auto o = r.run(2); float a = db(amp(o, 1000, 48000, 48000)); m = .3f; r.run(1); o = r.run(1); float b = db(amp(o, 1000, 48000, 0)); check("Konusunca kis: 12 dB duser", fabs(a - b - 12) < .3, a - b); m = 0; r.run(4); o = r.run(1); b = db(amp(o, 1000, 48000, 0)); check("Susunca geri gelir (fark dB)", fabs(a - b) < .2, a - b); }
    { Rig r(48000); float a = .5f; r.sig = [&](int i, double t) { return i == MIC ? a * sn(600, t) : 0; }; r.P.strip[MIC].route[0] = true; r.P.strip[MIC].comp = 8; r.run(2); auto o = r.run(1); float h = db(amp(o, 600, 48000, 0)); a = .05f; r.run(2); o = r.run(1); float l = db(amp(o, 600, 48000, 0)); check("Kompresor 20 dB farki daraltir", h - l < 13 && h - l > 3, h - l); }
    { Rig r(48000); r.sig = [](int i, double t) { return i == PC ? .5f * sn(1000, t) : 0; }; r.P.strip[PC].route[0] = true; r.run(1); double cut = r.tS + .5; r.feed = [=](double t) { return t < cut || t > cut + 1; }; auto o = r.run(4); double sil = 0, cur = 0, reps = 0; for (size_t i = 0; i < o.size(); i += 2) { if (fabsf(o[i]) < 1e-4f && fabsf(o[i + 1]) < 1e-4f) { cur++; sil = std::max(sil, cur); } else { if (cur > 480) reps++; cur = 0; } } check("Kaynak 1 sn kesilince tek ve temiz sessizlik (adet)", reps == 1, reps); check("  sessizlik suresi (sn)", sil / 48000 > .9 && sil / 48000 < 1.15, sil / 48000); }
    { auto hit = [](float ms) { Rig r(48000); r.P.strip[PC].route[0] = true; r.P.bus[0].delay = ms; r.sig = [](int i, double t) { return i == PC && t > 1 && t < 1.001 ? .5f : 0; }; auto o = r.run(2); for (size_t i = 0; i < o.size(); i += 2) if (fabsf(o[i]) > .2f) return i / 96.0; return 0.0; };
      double d = hit(150) - hit(0); check("150 ms geciktirme (ms)", fabs(d - 150) < .5, d); }
    { // Takilmadan sonra eklenen gecikme geri inmeli, inis yeni takilmalar uretmemeli
      Reader R(48000, 48000, 10); Ring g; double tS = 0, tD = .005; int owed = 0; std::vector<float> a(960 * 40, .1f), b(960);
      auto run = [&](double sec, std::function<bool(double)> late) { for (double end = tD + sec; tD < end;) { if (tS <= tD) { owed++; if (!late(tS)) { g.write(a.data(), 480 * owed, (int64_t)(tS * 1e9)); owed = 0; } tS += .01; } else { R.process(g, b.data(), 480, 0, (int64_t)(tD * 1e9)); tD += .01; } } };
      auto never = [](double) { return false; }; run(3, never); double base = R.lagMs; double t0 = tS;
      run(6, [&](double t) { double k = fmod(t - t0, 2); return k > 1 && k < 1.09; }); run(5, never); double high = R.lagMs; check("Takilinca gecikme payi artar (ms)", high > base + 12, high - base);
      run(120, never); check("Ses duzelince pay geri iner (fark ms)", fabs(R.lagMs - base) < 1.5, R.lagMs - base);
      uint64_t u = R.underruns; run(3600, [](double t) { double k = fmod(t, 5); return k > 1 && k < 1.05; }); check("Surekli titreyen kaynakta 1 saatte takilma (adet)", R.underruns - u < 12, (double)(R.underruns - u)); }
    { // Geciktir dugmesi hemen etki etmeli
      Rig r(48000); r.P.strip[PC].route[0] = true; r.sig = [](int i, double t) { return i == PC && fmod(t, 1) < .001 ? .5f : 0; }; r.run(2);
      auto when = [&] { double t0 = r.tD; auto o = r.run(1); for (size_t i = 0; i < o.size(); i += 2) if (fabsf(o[i]) > .2f) return fmod(t0 + i / 96000.0, 1) * 1000; return -1.0; }; double x = when(); r.P.bus[0].delay = 12; double y = when(); check("Calarken 12 ms geciktirme hemen islenir (ms)", fabs(y - x - 12) < .5, y - x);
      r.P.bus[0].delay = 2; y = when(); check("Calarken gecikmeyi azaltma (ms)", fabs(y - x - 2) < .5, y - x); }
    { // Esitleme: yalniz bilgisayar sesi, yalniz secilen cikislarda, fader ve EQ'dan bagimsiz
      Rig r(48000); r.sig = [](int i, double t) { return i == PC ? .25f * sn(1000, t) : i == MIC ? .25f * sn(500, t) : 0; }; r.P.strip[MIC].route[0] = true; r.P.strip[PC].gain = -60; r.P.strip[PC].mid = 12; r.P.strip[PC].mute = true; r.P.syncMask = 1; auto o = r.run(2);
      check("Esitlemede bilgisayar sesi birebir gelir (dB)", fabs(db(amp(o, 1000, 48000, 48000)) + 12.04) < .05, db(amp(o, 1000, 48000, 48000))); check("Esitlemede mikrofon duyulmaz (dB)", db(amp(o, 500, 48000, 48000)) < -80, db(amp(o, 500, 48000, 48000)));
      r.P.syncMask = 2; r.run(.5); o = r.run(1); check("Secilmeyen cikis susar (dB)", db(amp(o, 1000, 48000, 0)) < -80, db(amp(o, 1000, 48000, 0))); }
    { // Windows ses duzeyi yalniz bilgisayar sesini kisar, kayda islemez
      for (int route : {0, (int)REC}) { Rig r(48000, route); r.sig = [](int i, double t) { return i == PC ? .25f * sn(1000, t) : i == MIC ? .25f * sn(500, t) : 0; }; r.P.strip[PC].route[route] = r.P.strip[MIC].route[route] = true; r.P.system = -20; auto o = r.run(2); float a = db(amp(o, 1000, 48000, 48000)), want = route == REC ? -12.04f : -32.04f;
        check(route == REC ? "Windows sesi kaydi etkilemez (dB)" : "Windows sesi -20 dB bilgisayari kisar (dB)", fabs(a - want) < .05, a); check("  mikrofon ayni kalir (dB)", fabs(db(amp(o, 500, 48000, 48000)) + 12.04) < .05, db(amp(o, 500, 48000, 48000))); } }
    { // Farkli anlarda acilan iki cikis, kaynak duzensiz gelse de kisa surede ayni yeri calmali
      double worst = 0; for (int seed = 1; seed <= 20; seed++) { srand(seed); Ring g; Reader X(48000, 48000, 10), Y(48000, 48000, 10); std::vector<float> a(960), x(960), y(960); uint64_t ph = 0; double tS = 0, next = 0, sum = 0; int cnt = 0;
        for (int k = 0; k < 450; k++) { double tD = k * .01 + .005; while (next <= tD) { for (int i = 0; i < 480; i++) a[i*2] = a[i*2+1] = (float)((ph + i) / 1e6); ph += 480; g.write(a.data(), 480, (int64_t)(next * 1e9)); tS += .01; next = tS + .009 * rand() / RAND_MAX; }
          X.process(g, x.data(), 480, 0, (int64_t)(tD * 1e9)); if (k >= 103) { Y.process(g, y.data(), 480, 0, (int64_t)(tD * 1e9)); if (k >= 350) { sum += (x[400] - y[400]) * 1e6 / 48; cnt++; } } }
        worst = std::max(worst, fabs(sum / cnt)); }
      check("Acildiktan 3 sn sonra iki cikis arasi fark (ms)", worst < .6, worst); }
    { // Uygulama kanallari: PC kaynagi butun sesi, REST ise uygulamalar cikarilmis halini tasir
      Rig r(48000); r.sig = [](int i, double t) { return i == PC ? .1f * (sn(1000, t) + sn(2000, t)) : i == APP ? .1f * sn(2000, t) : i == REST ? .1f * sn(1000, t) : i == MIC ? .25f * sn(500, t) : 0; };
      auto lev = [&](double f) { r.run(.3); auto o = r.run(1.2); return db(amp(o, f, 48000, 9600)); };
      r.P.strip[PC].route[0] = r.P.strip[APP].route[0] = true; float a = lev(1000), b = lev(2000); check("Ayirma kapaliyken uygulama tek kez duyulur (dB)", fabs(b + 20) < .1 && fabs(a + 20) < .1, b);
      r.P.apps = true; a = lev(1000); b = lev(2000); check("Ayirma acilinca ses duzeyi degismez (dB)", fabs(a + 20) < .1 && fabs(b + 20) < .1, b);
      r.P.strip[APP].gain = -20; a = lev(1000); b = lev(2000); check("Uygulama tek basina kisilir (dB)", fabs(a + 20) < .1 && fabs(b + 40) < .1, b); r.P.strip[APP].gain = 0; r.P.strip[APP].route[0] = false; b = lev(2000); check("Uygulama bu kulakliktan cikarilir (dB)", b < -80, b); r.P.strip[APP].route[0] = true;
      r.P.system = -20; b = lev(2000); check("Windows ses tuslari uygulamayi da kisar (dB)", fabs(b + 40) < .1, b); r.P.system = 0;
      r.P.strip[APP].duck = 12; b = lev(2000); a = lev(1000); check("Konusurken yalnizca secilen uygulama kisilir (dB)", fabs(b + 32) < .2 && fabs(a + 20) < .1, b); r.P.strip[APP].duck = 0;
      r.P.syncMask = 1; a = lev(1000); b = lev(2000); check("Esitlemede yalnizca ham bilgisayar sesi (dB)", fabs(a + 20) < .1 && fabs(b + 20) < .1, b); }
    printf(bad ? "\n%d test basarisiz\n" : "\nButun testler gecti\n", bad); return bad;
}
